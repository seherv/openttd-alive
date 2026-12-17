/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_route.cpp Where in the ledger's count each riding peep is, and the trip plan the person window, its route on the map and the people list read
 * (docs/ui/people-follow.md). It only reads game state, so every client shows the same.
 */

#include "../stdafx.h"
#include "peep_route.h"
#include "peep_car.h"
#include "peep_internal.h"
#include "peep_van.h"
#include "peep_walker.h"
#include "peep_world.h"
#include "../cargopacket.h"
#include "../cargoroute.h"
#include "../order_base.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../town.h"
#include "../vehicle_base.h"

#include <algorithm>
#include <span>

#include "../safeguards.h"

/** A vehicle carrying riders of one trip. */
struct TripCarrier {
	VehicleID vehicle;
	uint32_t count = 0;
	uint periods = 0; ///< The longest any of them rode.
};

/** Riders by trip and place, read from every station's and vehicle's cargo at most once a tick. */
struct SeenRiders {
	std::optional<ScaledTickCounter> tick;
	btree::btree_map<PeepTrip, std::vector<std::pair<StationID, uint32_t>>> waiting; ///< Each trip's stations with their waiting count, its from station first.
	btree::btree_map<std::pair<StationID, PeepTrip>, std::vector<std::pair<StationID, uint32_t>>> nexts; ///< The same count by station, then split by the stop they ride to next.
	btree::btree_map<PeepTrip, std::vector<TripCarrier>> carriers;                   ///< Each trip's vehicles, the longest carrier first.
};

static SeenRiders _seen_riders;

void ClearPeepRiders()
{
	_seen_riders = {};
}

static void SeeWaiting(SeenRiders &seen, CargoType cargo)
{
	for (const Station *st : Station::Iterate()) {
		const GoodsEntryData *data = st->goods[cargo].data.get();
		if (data == nullptr) continue;
		for (StationCargoList::ConstIterator it = data->cargo.Packets()->begin(); it != data->cargo.Packets()->end(); ++it) {
			const CargoPacket *cp = *it;
			const PeepTrip trip = cp->GetPeepTrip();
			if (!trip.IsValid()) continue;
			const auto add = [cp](std::vector<std::pair<StationID, uint32_t>> &counts, StationID station) {
				const auto found = std::ranges::find(counts, station, &std::pair<StationID, uint32_t>::first);
				if (found == counts.end()) counts.emplace_back(station, cp->Count());
				else found->second += cp->Count();
			};
			add(seen.waiting[trip], st->index);
			add(seen.nexts[{st->index, trip}], it.GetKey());
		}
	}
	for (auto &[trip, stations] : seen.waiting) {
		auto from = std::ranges::find(stations, trip.from, &std::pair<StationID, uint32_t>::first);
		if (from != stations.end()) std::rotate(stations.begin(), from, from + 1);
	}
}

static void SeeAboard(SeenRiders &seen)
{
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle()) continue;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			for (VehicleCargoList::ConstIterator it = u->cargo.Packets()->begin(); it != u->cargo.Packets()->end(); ++it) {
				const PeepTrip trip = (*it)->GetPeepTrip();
				if (!trip.IsValid()) continue;
				std::vector<TripCarrier> &carriers = seen.carriers[trip];
				if (carriers.empty() || carriers.back().vehicle != v->index) carriers.push_back({v->index});
				carriers.back().count += (*it)->Count();
				carriers.back().periods = std::max<uint>(carriers.back().periods, (*it)->GetPeriodsInTransit());
			}
		}
	}
	for (auto &[trip, carriers] : seen.carriers) std::ranges::stable_sort(carriers, std::ranges::greater{}, &TripCarrier::periods);
}

/** The riders by trip and place as the cargo holds them this tick. */
static const SeenRiders &SeeRiders()
{
	if (_seen_riders.tick == _scaled_tick_counter) return _seen_riders;
	_seen_riders = {};
	_seen_riders.tick = _scaled_tick_counter;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return _seen_riders;
	SeeWaiting(_seen_riders, cargo);
	SeeAboard(_seen_riders);
	return _seen_riders;
}

/**
 * The ranks of a trip's riders waiting at @p at, where the ledger lists them oldest first. The newest wait at the trip's from station and those before them
 * at the stations they change at, so the oldest are the ones aboard, as they boarded first.
 * @param stations The trip's stations with their waiting count, from station first.
 * @param total The trip's riders in the ledger.
 * @param at The station.
 * @return First and past-last rank.
 */
static std::pair<uint32_t, uint32_t> WaitingSlice(std::span<const std::pair<StationID, uint32_t>> stations, uint32_t total, StationID at)
{
	uint32_t end = total;
	for (const auto &[station, count] : stations) {
		const uint32_t start = end - std::min(count, end);
		if (station == at) return {start, end};
		end = start;
	}
	return {end, end};
}

void PeepsWaitingAt(const Station *st, std::vector<PeepWaiting> &peeps)
{
	peeps.clear();
	const SeenRiders &seen = SeeRiders();
	const PeepTrip lowest{StationID::Begin(), StationID::Begin()};
	for (auto it = seen.nexts.lower_bound({st->index, lowest}); it != seen.nexts.end() && it->first.first == st->index; ++it) {
		const PeepTrip &trip = it->first.second;
		const auto riders = _peep_world.ledger.find(trip);
		if (riders == _peep_world.ledger.end()) continue;
		const PeepRiders &list = riders->second;
		auto [rank, last] = WaitingSlice(seen.waiting.find(trip)->second, list.Count(), st->index);
		for (const auto &[next, count] : it->second) {
			for (const uint32_t end = std::min(last, rank + count); rank < end; rank++) peeps.push_back({list.peeps[list.head + rank], next});
		}
	}
}

void CollectPeepRiders(std::vector<PeepRider> &riders)
{
	riders.clear();
	const SeenRiders &seen = SeeRiders();
	for (const auto &[trip, list] : _peep_world.ledger) {
		const size_t first = riders.size();
		const uint32_t total = list.Count();
		for (uint32_t rank = 0; rank < total; rank++) riders.push_back({list.peeps[list.head + rank], trip, {}});
		if (const auto carriers = seen.carriers.find(trip); carriers != seen.carriers.end()) {
			uint32_t rank = 0;
			for (const TripCarrier &carrier : carriers->second) {
				for (uint32_t end = std::min(total, rank + carrier.count); rank < end; rank++) riders[first + rank].holder.vehicle = carrier.vehicle;
			}
		}
		const auto waiting = seen.waiting.find(trip);
		if (waiting == seen.waiting.end()) continue;
		for (const auto &[station, count] : waiting->second) {
			const auto [start, end] = WaitingSlice(waiting->second, total, station);
			for (uint32_t rank = start; rank < end; rank++) riders[first + rank].holder = {VehicleID::Invalid(), station};
		}
	}
}

/** A rider's trip and its place in the trip's list, oldest first. */
struct RiderRank {
	PeepTrip trip;
	uint32_t rank = 0;
	uint32_t total = 0; ///< The trip's riders, 0 when the ledger does not list the peep.
};

/** The trip rider @p index is on, whose from station is always the stop the peep last boarded at. */
static RiderRank FindRider(uint32_t index)
{
	const StationID board = _peep_world.peeps[index].board_at;
	for (auto it = _peep_world.ledger.lower_bound(PeepTrip{board, StationID::Begin()}); it != _peep_world.ledger.end() && it->first.from == board; ++it) {
		const PeepRiders &riders = it->second;
		const auto first = riders.peeps.begin() + riders.head;
		const auto found = std::find(first, riders.peeps.end(), index);
		if (found != riders.peeps.end()) return {it->first, static_cast<uint32_t>(found - first), riders.Count()};
	}
	return {};
}

/**
 * Where the rider at @p rider is. The ledger tells the riders waiting from those aboard, not which of a trip's vehicles holds whom, so the vehicle
 * in @p before stays while it still carries riders of the trip, and a peep last seen waiting boards the trip's vehicle that called at that station.
 */
static PeepHolder HolderOfRider(const RiderRank &rider, const PeepHolder &before)
{
	if (rider.total == 0) return {};
	const SeenRiders &seen = SeeRiders();
	if (const auto stations = seen.waiting.find(rider.trip); stations != seen.waiting.end()) {
		for (const auto &[station, count] : stations->second) {
			const auto [start, end] = WaitingSlice(stations->second, rider.total, station);
			if (rider.rank >= start && rider.rank < end) return {VehicleID::Invalid(), station};
		}
	}
	const auto found = seen.carriers.find(rider.trip);
	if (found == seen.carriers.end()) return {};
	const std::span<const TripCarrier> carriers = found->second;
	const auto aboard = [](VehicleID vehicle) { return PeepHolder{vehicle, StationID::Invalid()}; };
	if (std::ranges::find(carriers, before.vehicle, &TripCarrier::vehicle) != carriers.end()) return aboard(before.vehicle);
	if (before.station != StationID::Invalid()) {
		const Vehicle *called = nullptr;
		for (const TripCarrier &carrier : carriers) {
			const Vehicle *v = Vehicle::GetIfValid(carrier.vehicle);
			if (v == nullptr || v->last_station_visited != before.station) continue;
			if (called == nullptr || (v->current_order.IsType(OT_LOADING) && !called->current_order.IsType(OT_LOADING))) called = v;
		}
		if (called != nullptr) return aboard(called->index);
	}
	uint32_t boarded = 0;
	for (const TripCarrier &carrier : carriers) {
		boarded += carrier.count;
		if (rider.rank < boarded) return aboard(carrier.vehicle);
	}
	return {};
}

bool WaitsForPeepVan(const Peep &peep)
{
	return peep.state == PeepState::AtWork && peep.purpose == PeepPurpose::Van;
}

VehicleID PeepWorksAboard(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state == PeepState::Home) return peep.driver ? PeepVanDrivenBy(index) : VehicleID::Invalid();
	if (peep.state != PeepState::AtWork) return VehicleID::Invalid();
	if (peep.driver) {
		const auto driven = _peep_world.driver_aboard.find(index);
		return driven != _peep_world.driver_aboard.end() ? driven->second : VehicleID::Invalid();
	}
	const auto carries = [index](const std::vector<uint32_t> &riders) { return std::ranges::find(riders, index) != riders.end(); };
	for (const auto &[id, boat] : _peep_world.crew_boats) {
		if (carries(boat.riders)) return id;
	}
	for (const auto &[farm, boat] : _peep_world.workboats) {
		if (carries(boat.riders)) return boat.vehicle;
	}
	return VehicleID::Invalid();
}

PeepHolder FindPeepHolder(uint32_t index, const PeepHolder &before)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state == PeepState::Riding) return HolderOfRider(FindRider(index), before);
	if (peep.state == PeepState::InVan) return PeepHolder{PeepVanOf(index), StationID::Invalid()};
	if (peep.state == PeepState::InCar) {
		const PeepCar *car = FindPeepCar(index);
		return PeepHolder{car != nullptr ? car->vehicle : VehicleID::Invalid(), StationID::Invalid()};
	}
	return PeepHolder{PeepWorksAboard(index), StationID::Invalid()};
}

/** Whether the orders in @p orders call at @p station. */
template <class Torders>
static bool OrdersCallAt(Torders &&orders, StationID station)
{
	for (const Order *order : orders) {
		if ((order->IsType(OT_GOTO_STATION) || order->IsType(OT_IMPLICIT)) && order->GetDestination().ToStationID() == station) return true;
	}
	return false;
}

/** Whether a single order list calls at both @p a and @p b, so a rider can stay aboard through the stop between. */
static bool OneListCallsAt(StationID a, StationID b)
{
	for (const OrderList *list : OrderList::Iterate()) {
		if (OrdersCallAt(list->Orders(), a) && OrdersCallAt(list->Orders(), b)) return true;
	}
	return false;
}

/** A packet of @p trip in a cargo list, whose route its riders share, or nullptr. */
template <class Tlist>
static const CargoPacket *TripPacketIn(const Tlist &list, PeepTrip trip)
{
	for (typename Tlist::ConstIterator it = list.Packets()->begin(); it != list.Packets()->end(); ++it) {
		if ((*it)->GetPeepTrip() == trip) return *it;
	}
	return nullptr;
}

/** The packet that carries riders of @p trip where @p holder is, or nullptr. */
static const CargoPacket *HeldPacket(PeepTrip trip, const PeepHolder &holder)
{
	for (const Vehicle *u = Vehicle::GetIfValid(holder.vehicle); u != nullptr; u = u->Next()) {
		if (const CargoPacket *cp = TripPacketIn(u->cargo, trip); cp != nullptr) return cp;
	}
	const Station *st = Station::GetIfValid(holder.station);
	const CargoType cargo = PeepCargo();
	if (st == nullptr || !IsValidCargoType(cargo) || st->goods[cargo].data == nullptr) return nullptr;
	return TripPacketIn(st->goods[cargo].data->cargo, trip);
}

/** The stops of the route the riders of @p trip at @p holder follow, its origin first, up to where they get off. Empty when the route is gone. */
static std::vector<StationID> HeldRoute(PeepTrip trip, const PeepHolder &holder)
{
	const CargoPacket *cp = HeldPacket(trip, holder);
	const Station *origin = cp != nullptr ? Station::GetIfValid(cp->GetRouteStation()) : nullptr;
	const GoodsEntryData *data = origin != nullptr ? origin->goods[PeepCargo()].data.get() : nullptr;
	const CargoRoute *route = data != nullptr ? data->routes.Get(cp->GetRouteID()) : nullptr;
	if (route == nullptr) return {};
	std::vector<StationID> stops{origin->index};
	for (const StationID hop : route->hops) {
		stops.push_back(hop);
		if (hop == trip.to) break;
	}
	return stops;
}

/** A run of a line that takes a rider from one stop to another. */
struct LineRide {
	ScaledTickCounter boards;
	ScaledTickCounter alights;
};

/** How far ahead a rider looks for a run, past a night with no service. */
static constexpr int64_t LINE_RIDE_AHEAD_TICKS = 2 * PEEP_TICKS_PER_DAY;

/** The first run of @p line that calls at @p board from @p from on and at @p alight after it. */
static std::optional<LineRide> NextLineRide(const Line &line, StationID board, StationID alight, ScaledTickCounter from)
{
	const StateTicksDelta delta = PeepClockStateTicksDelta();
	const StateTicks earliest = StateTicks{static_cast<int64_t>(from)} + delta;
	std::optional<LineRide> first;
	for (uint8_t terminus = 0; terminus < line.Termini(); terminus++) {
		std::vector<LineCall> calls = LineRunCalls(line, terminus);
		if (line.shape == LineShape::Loop && !calls.empty()) {
			/* A rider stays aboard through a loop's terminus, so the round after counts too. */
			const Ticks round = calls.back().offset;
			const size_t count = calls.size();
			for (size_t i = 1; i < count; i++) calls.push_back({calls[i].station, calls[i].offset + round});
		}
		const auto on = std::ranges::find(calls, board, &LineCall::station);
		if (on == calls.end()) continue;
		const auto off = std::find_if(std::next(on), calls.end(), [alight](const LineCall &call) { return call.station == alight; });
		if (off == calls.end()) continue;
		const StateTicks leaves_from = earliest - on->offset;
		const std::vector<LineDeparture> runs = LineCoveredDepartures(line, terminus, leaves_from, leaves_from + LINE_RIDE_AHEAD_TICKS);
		if (runs.empty()) continue;
		const ScaledTickCounter leaves = static_cast<ScaledTickCounter>((runs.front().tick - delta).base());
		const LineRide ride{leaves + on->offset, leaves + off->offset};
		if (!first.has_value() || ride.boards < first->boards) first = ride;
	}
	return first;
}

/** Writes one peep's plan step by step. It keeps the time each step ends for the next to start at. */
class TripPlanner {
	const uint32_t index;
	const Peep &peep;
	PeepTripPlan plan;
	std::optional<ScaledTickCounter> clock; ///< When the step added next starts, none when no one knows.

	void Add(PeepStep &&step)
	{
		this->clock = step.end;
		this->plan.steps.push_back(std::move(step));
	}

	/** Add the walk under way to @p to, which ends at the peep's next event. */
	void AddWalkUnderWay(TileIndex to)
	{
		PeepStep step;
		step.to = to;
		if (const std::optional<WalkerWay> way = PeepWalkUnderWay(this->index); way.has_value()) {
			/* A zone walk names the stop's end last whichever way it goes. */
			const bool away_from_stop = way->stop != StationID::Invalid() && !way->to_stop;
			step.from = away_from_stop ? way->to : way->from;
			step.to = away_from_stop ? way->from : way->to;
			step.stop = way->stop;
			step.to_stop = way->to_stop;
			step.tiles = way->tiles;
		}
		step.end = this->peep.next_event;
		this->Add(std::move(step));
	}

	/** Add a walk between stop @p st and @p place, toward the stop when @p to_stop. */
	void AddStopWalk(const Station *st, TileIndex place, bool to_stop)
	{
		if (st->xy == place) return;
		PeepStep step;
		step.from = to_stop ? place : st->xy;
		step.to = to_stop ? st->xy : place;
		step.stop = st->index;
		step.to_stop = to_stop;
		step.start = this->clock;
		if (this->clock.has_value()) step.end = *this->clock + PeepStopWalkTicks(st, place);
		this->Add(std::move(step));
	}

	/** Add a ride to come along @p stops, all on one vehicle. */
	void AddRide(std::vector<StationID> &&stops)
	{
		const Station *board = Station::GetIfValid(stops.front());
		const Station *alight = Station::GetIfValid(stops.back());
		if (board == nullptr || alight == nullptr) return;
		PeepStep step;
		step.ride = true;
		step.from = board->xy;
		step.to = alight->xy;
		step.start = this->clock;
		std::optional<LineRide> ride;
		for (const Line *line : Line::Iterate()) {
			const bool calls_both = std::ranges::find(line->stops, board->index) != line->stops.end() && std::ranges::find(line->stops, alight->index) != line->stops.end();
			if (!calls_both || !LinePassengers(*line).Test(PeepCargo())) continue;
			if (step.line == LineID::Invalid()) step.line = line->index;
			if (!this->clock.has_value()) break;
			const std::optional<LineRide> next = NextLineRide(*line, board->index, alight->index, *this->clock);
			if (!next.has_value() || (ride.has_value() && ride->boards <= next->boards)) continue;
			ride = next;
			step.line = line->index;
		}
		if (ride.has_value()) {
			step.start = ride->boards;
			step.end = ride->alights;
		} else if (this->clock.has_value()) {
			step.end = *this->clock + PeepLegTicks(PeepRide{board, alight});
		}
		step.stops = std::move(stops);
		this->Add(std::move(step));
	}

	/** Add the rides along @p stops, one for each vehicle the rider takes. They change at a stop whose vehicle does not go on to the next one. */
	void AddRides(std::span<const StationID> stops)
	{
		size_t board = 0;
		for (size_t at = 1; at < stops.size(); at++) {
			const bool rides_on = at + 1 < stops.size() && OneListCallsAt(stops[board], stops[at + 1]);
			if (rides_on) continue;
			this->AddRide(std::vector<StationID>(stops.begin() + board, stops.begin() + at + 1));
			board = at;
		}
	}

	/** Add @p ride by its planned route. */
	void AddPlannedRide(const PeepRide &ride)
	{
		std::vector<StationID> stops = PeepRideHops(ride);
		stops.insert(stops.begin(), ride.board->index);
		this->AddRides(stops);
	}

	/** Add the ride under way on @p v, whose last call was the stop at @p at on @p stops, and the rides after it. */
	void AddRideUnderWay(const Vehicle *v, std::span<const StationID> stops, size_t at)
	{
		size_t first = at;
		size_t last = at;
		while (first > 0 && OrdersCallAt(v->Orders(), stops[first - 1])) first--;
		while (last + 1 < stops.size() && OrdersCallAt(v->Orders(), stops[last + 1])) last++;
		/* Orders changed under a rider can call at nothing ahead, but it is aboard to the next stop at least. */
		if (last == at && last + 1 < stops.size()) last++;
		PeepStep step;
		step.ride = true;
		step.vehicle = v->index;
		step.stops.assign(stops.begin() + first, stops.begin() + last + 1);
		step.passed = at - first;
		const Station *alight = Station::GetIfValid(stops[last]);
		if (const Station *board = Station::GetIfValid(stops[first]); board != nullptr) step.from = board->xy;
		if (alight != nullptr) {
			step.to = alight->xy;
			step.end = this->ArrivalOf(v, alight);
		}
		if (const Line *line = LineOfVehicle(v); line != nullptr) step.line = line->index;
		this->Add(std::move(step));
		this->AddRides(stops.subspan(last));
	}

	/** When @p v gets to @p st, by its line's run or by distance at its speed. None while it is stopped or crashed. */
	static std::optional<ScaledTickCounter> ArrivalOf(const Vehicle *v, const Station *st)
	{
		if (v->vehstatus.Any({VehState::Stopped, VehState::Crashed})) return std::nullopt;
		const Line *line = LineOfVehicle(v);
		const LineVehicle *member = line != nullptr ? line->FindVehicle(v->index) : nullptr;
		if (member != nullptr) {
			const std::optional<StateTicks> arrives = LineArrivalEstimate(*line, *member, v, st->index);
			if (arrives.has_value()) return std::max(_scaled_tick_counter, static_cast<ScaledTickCounter>((*arrives - PeepClockStateTicksDelta()).base()));
		}
		return _scaled_tick_counter + EstimateRideTicks(DistanceManhattan(PeepPlace(v), st->xy), v);
	}

	/** Add the walk between a car's kerb and a place, toward the car when @p to_car, nothing when no walk joins them. */
	void AddCarWalk(TileIndex from, TileIndex to, bool to_car)
	{
		const std::optional<PeepWalk> walk = PeekPeepKerbWalk(from, to);
		if (!walk.has_value()) return;
		PeepStep step;
		step.from = from;
		step.to = to;
		step.tiles = walk->tiles;
		step.car = to_car;
		step.start = this->clock;
		if (this->clock.has_value()) step.end = *this->clock + walk->ticks;
		this->Add(std::move(step));
	}

	/** Add a drive of @p way in the peep's own car, aboard @p vehicle once it is on the road, and the walk from it to @p place. */
	void AddDrive(const PeepCarWay &way, VehicleID vehicle, TileIndex place)
	{
		PeepStep step;
		step.ride = true;
		step.car = true;
		step.vehicle = vehicle;
		step.from = way.kerb;
		step.to = way.to;
		step.start = this->clock;
		if (this->clock.has_value()) step.end = *this->clock + way.drive;
		this->Add(std::move(step));
		this->AddCarWalk(way.to, place, false);
	}

	/** The way by the peep's own car from @p from to @p to, none when it has no car there or rides @p ride instead. */
	std::optional<PeepCarWay> CarWay(TileIndex from, TileIndex to, const std::optional<PeepRide> &ride) const
	{
		if (FindPeepCar(this->index) != nullptr) return PeekCarWay(this->index, from, to, std::nullopt);
		if (from != this->peep.home || !OwnsPeepCar(this->index)) return std::nullopt;
		const bool rides = ride.has_value() && (this->peep.night_shift || PeekPeepRide(this->peep, to, from).has_value());
		return PeekCarWay(this->index, from, to, rides ? std::optional<uint64_t>{PeepLegTicks(*ride)} : std::nullopt);
	}

	void AddPlaceWalk(TileIndex from, TileIndex to, const PeepWalk &walk)
	{
		PeepStep step;
		step.from = from;
		step.to = to;
		step.tiles = walk.tiles;
		step.start = this->clock;
		if (this->clock.has_value()) step.end = *this->clock + walk.ticks;
		this->Add(std::move(step));
	}

	void AddOwnCar(TileIndex from, TileIndex to, const PeepCarWay &way)
	{
		this->AddCarWalk(from, way.kerb, true);
		this->AddDrive(way, VehicleID::Invalid(), to);
	}

	void AddRideWithWalks(TileIndex from, TileIndex to, const PeepRide &ride)
	{
		this->AddStopWalk(ride.board, from, true);
		this->AddPlannedRide(ride);
		this->AddStopWalk(ride.alight, to, false);
	}

	/** Add the way from @p from to @p to as a peep setting off there now would take it, nothing when it has none. */
	void AddWay(TileIndex from, TileIndex to)
	{
		if (const std::optional<PeepWalk> walk = PeekPeepWalk(this->peep, from, to); walk.has_value()) return this->AddPlaceWalk(from, to, *walk);
		const std::optional<PeepRide> ride = PeekPeepRide(this->peep, from, to);
		if (const std::optional<PeepCarWay> way = this->CarWay(from, to, ride); way.has_value()) return this->AddOwnCar(from, to, *way);
		if (ride.has_value()) this->AddRideWithWalks(from, to, *ride);
	}

	/** Plan a trip from @p from to @p to that starts at @p leaves, none for a trip whose start is not known yet. */
	void PlanNext(TileIndex from, TileIndex to, std::optional<ScaledTickCounter> leaves)
	{
		if (from == INVALID_TILE || to == INVALID_TILE || from == to) return;
		this->plan.goal = to;
		this->clock = leaves;
		this->AddWay(from, to);
		if (!this->plan.steps.empty()) this->plan.there = this->clock;
	}

	/** Where a peep at home goes at its next event, invalid when it draws the place only on leaving. */
	TileIndex NextPlace() const
	{
		const uint64_t day = this->peep.next_event / PEEP_TICKS_PER_DAY;
		switch (this->peep.purpose) {
			case PeepPurpose::Work:
				if (AttendsClass(this->peep)) return IsPeepSchoolDay(day) ? this->ClassPlace() : INVALID_TILE;
				if (const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(this->index, day); duty.has_value()) {
					const Station *dock = duty->on_duty ? Station::GetIfValid(duty->dock) : nullptr;
					return dock != nullptr ? PeepCrewDockTile(dock) : INVALID_TILE;
				}
				return this->peep.work != INVALID_TILE && PeepBusyOn(this->peep, day) ? this->peep.work : INVALID_TILE;
			case PeepPurpose::Retry: return this->peep.work;
			case PeepPurpose::School: return this->ClassPlace();
			default: return INVALID_TILE;
		}
	}

	TileIndex ClassPlace() const
	{
		return this->peep.Age() == PeepAge::Student ? PeepUniversityFor(this->peep) : PeepSchoolFor(this->peep);
	}

	void PlanFromHome()
	{
		if (this->peep.work != INVALID_TILE && IsPeepRosterWorker(this->peep)) return this->PlanToDuty();
		this->PlanNext(this->peep.home, this->NextPlace(), this->peep.next_event);
		this->AddBoatToWork();
	}

	/** Plan the way of a roster worker at home to its next duty. */
	void PlanToDuty()
	{
		this->plan.duty = PeekPeepDutyWay(this->index);
		if (this->plan.duty == PeepDutyWay::None) return;
		const TileIndex home = this->peep.home;
		const TileIndex place = FindPeepSeat(this->index)->duty_place;
		this->clock = this->peep.next_event;
		switch (this->plan.duty) {
			case PeepDutyWay::Walk:
				if (const std::optional<PeepWalk> walk = PeekPeepWalk(this->peep, home, place); walk.has_value()) this->AddPlaceWalk(home, place, *walk);
				break;
			case PeepDutyWay::Ride:
				if (const std::optional<PeepRide> ride = PeekPeepRide(this->peep, home, place); ride.has_value()) this->AddRideWithWalks(home, place, *ride);
				break;
			case PeepDutyWay::Car:
				if (const std::optional<PeepCarWay> way = PeekCarWay(this->index, home, place, std::nullopt); way.has_value()) this->AddOwnCar(home, place, *way);
				break;
			case PeepDutyWay::Driven: {
				PeepStep step;
				step.ride = true;
				step.from = home;
				step.to = place;
				step.start = this->clock;
				this->Add(std::move(step));
				break;
			}
			default: break;
		}
		if (this->plan.steps.empty()) return;
		this->plan.goal = place;
		this->plan.there = this->clock;
	}

	/** Add the ride of @p crew's boat, out to their work at sea or back to the shore. */
	void AddBoat(const PeepSeaCrew &crew, bool out)
	{
		PeepStep step;
		step.ride = true;
		step.sea = crew.boat;
		step.vehicle = this->plan.holder.vehicle;
		step.from = out ? crew.shore : crew.site;
		step.to = out ? crew.site : crew.shore;
		this->Add(std::move(step));
	}

	/** Add the boat that goes on to sea, when the trip planned so far takes an offshore site's crew to the shore. Nobody knows when it gets there. */
	void AddBoatToWork()
	{
		if (this->plan.steps.empty()) return;
		const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(this->index);
		if (!crew.has_value() || crew->shore == INVALID_TILE || this->plan.goal != crew->shore || crew->site == INVALID_TILE) return;
		this->AddBoat(*crew, true);
		this->plan.goal = crew->site;
		this->plan.there.reset();
	}

	/** Plan the trip of an offshore site's @p crew out with their boat, at sea or waiting for it: on to the site, or back to the shore and home. */
	void PlanAtSea(const PeepSeaCrew &crew)
	{
		this->plan.holder.vehicle = PeepWorksAboard(this->index);
		this->plan.underway = crew.stage != PeepSeaStage::AtSea;
		if (crew.shore == INVALID_TILE || crew.site == INVALID_TILE) return;
		const bool out = crew.stage == PeepSeaStage::WaitsOut || crew.stage == PeepSeaStage::SailsOut;
		this->AddBoat(crew, out);
		this->plan.goal = out ? crew.site : PeepBase(this->index);
		if (!out && this->plan.goal != INVALID_TILE) this->AddWay(crew.shore, this->plan.goal);
	}

	/** Plan the ride home or to work of a peep waiting for its company van. */
	void PlanVanWait()
	{
		const std::optional<PeepVanRide> ride = FindPeepVanRide(this->index);
		if (!ride.has_value() || ride->to == INVALID_TILE) return;
		PeepStep step;
		step.ride = true;
		step.vehicle = ride->van;
		step.to = ride->to;
		this->Add(std::move(step));
		this->plan.underway = true;
		this->plan.goal = ride->to;
	}

	void PlanFromWork()
	{
		if (WaitsForPeepVan(this->peep)) return this->PlanVanWait();
		if (this->peep.driver) return;
		const PeepSeat *seat = IsPeepRosterWorker(this->peep) ? FindPeepSeat(this->index) : nullptr;
		const bool lunch = this->peep.target != INVALID_TILE;
		std::optional<ScaledTickCounter> leaves;
		if (seat != nullptr && seat->duty_end > _scaled_tick_counter) {
			leaves = seat->duty_end;
		} else if (!lunch) {
			leaves = this->peep.next_event;
		}
		this->PlanNext(this->peep.place, PeepBase(this->index), leaves);
	}

	void PlanFromVisit()
	{
		const bool to_work = this->peep.purpose == PeepPurpose::Lunch || this->peep.purpose == PeepPurpose::Escort;
		this->PlanNext(this->peep.place, to_work ? this->peep.work : PeepBase(this->index), this->peep.next_event);
	}

	/** Plan the rest of the trip of a peep waiting or aboard. */
	void PlanRiding(const PeepHolder &before)
	{
		const RiderRank rider = FindRider(this->index);
		this->plan.holder = HolderOfRider(rider, before);
		if (rider.total == 0) return;
		const Vehicle *v = Vehicle::GetIfValid(this->plan.holder.vehicle);
		const StationID at = v != nullptr ? v->last_station_visited : this->plan.holder.station;
		std::vector<StationID> stops = HeldRoute(rider.trip, this->plan.holder);
		auto called = std::ranges::find(stops, at);
		/* Still aboard where it gets off, as the doors open. */
		if (v != nullptr && stops.size() > 1 && called == std::prev(stops.end())) --called;
		if (called == stops.end() || std::next(called) == stops.end()) {
			/* A route gone or left behind still ends at the trip's own alight. */
			const bool changes = v == nullptr && Station::IsValidID(at) && at != rider.trip.to;
			stops = {changes ? at : rider.trip.from, rider.trip.to};
			called = stops.begin();
		}
		const size_t passed = called - stops.begin();
		if (v != nullptr) {
			this->AddRideUnderWay(v, stops, passed);
		} else {
			this->clock = _scaled_tick_counter;
			this->AddRides(std::span<const StationID>(stops).subspan(passed));
		}
		if (const Station *alight = Station::GetIfValid(rider.trip.to); alight != nullptr && this->peep.target != INVALID_TILE) this->AddStopWalk(alight, this->peep.target, false);
	}

	/** Plan the rest of the trip of a peep on its way to a stop to ride from. */
	void PlanToStop()
	{
		const Station *board = Station::GetIfValid(this->peep.board_at);
		if (board == nullptr) return;
		this->AddWalkUnderWay(board->xy);
		const Station *alight = PeekPeepAlight(this->peep);
		if (alight == nullptr) return;
		this->AddPlannedRide(PeepRide{board, alight});
		this->AddStopWalk(alight, this->peep.target, false);
	}

	/** Plan the rest of the trip of a peep in its own car, on foot to it, or at the kerb until there is room on the road. */
	void PlanInCar()
	{
		const PeepCar *car = FindPeepCar(this->index);
		if (car == nullptr || car->to == INVALID_TILE) return;
		const bool drives = car->phase == PeepCarPhase::Driving;
		if (!drives && car->since > _scaled_tick_counter) {
			this->AddWalkUnderWay(car->kerb);
			this->plan.steps.back().car = true;
		}
		/* Nobody knows how long the road stays full, or how late a car past its planned end gets there. */
		const bool timed = car->since + car->drive > _scaled_tick_counter && (drives || !this->plan.steps.empty());
		this->clock = timed ? std::optional<ScaledTickCounter>{car->since} : std::nullopt;
		this->AddDrive(PeepCarWay{car->kerb, car->to, car->drive}, car->vehicle, this->peep.target);
	}

	/** Plan the ride of a peep someone drives to its target, over by @p due. */
	void PlanDriven(VehicleID vehicle, std::optional<ScaledTickCounter> due)
	{
		PeepStep step;
		step.ride = true;
		step.vehicle = vehicle;
		step.to = this->peep.target;
		step.end = due;
		this->Add(std::move(step));
	}

	/** Add a step for the vehicle @p v the peep works aboard, then one for the stop it heads for or stands at. */
	void AddWorkAboard(const Vehicle *v)
	{
		PeepStep step;
		step.ride = true;
		step.vehicle = v->index;
		if (const Line *line = LineOfVehicle(v); line != nullptr) step.line = line->index;
		const PeepVan *van = GetPeepVan(v->index);
		if (van != nullptr && van->current < van->stops.size()) step.to = van->stops[van->current].tile;

		const bool calls = v->current_order.IsAnyLoadingType();
		const bool heads_for_stop = calls || v->current_order.IsType(OT_GOTO_STATION);
		const Station *st = heads_for_stop ? Station::GetIfValid(v->current_order.GetDestination().ToStationID()) : nullptr;
		if (st != nullptr) step.to = st->xy;
		this->Add(std::move(step));
		this->plan.underway = true;
		if (st == nullptr) return;

		PeepStep stop;
		stop.ride = true;
		stop.calls = calls;
		stop.stop = st->index;
		stop.to = st->xy;
		this->Add(std::move(stop));
	}

public:
	TripPlanner(uint32_t index) : index(index), peep(_peep_world.peeps[index]) {}

	PeepTripPlan Plan(const PeepHolder &before) &&
	{
		if (const std::optional<PeepSeaCrew> crew = PeepSeaCrewOf(this->index); crew.has_value() && crew->stage != PeepSeaStage::Ashore) {
			this->PlanAtSea(*crew);
			return std::move(this->plan);
		}
		if (const Vehicle *v = Vehicle::GetIfValid(PeepWorksAboard(this->index)); v != nullptr) {
			this->plan.holder.vehicle = v->index;
			this->AddWorkAboard(v);
			return std::move(this->plan);
		}
		switch (this->peep.state) {
			case PeepState::Home: this->PlanFromHome(); return std::move(this->plan);
			case PeepState::AtWork: this->PlanFromWork(); return std::move(this->plan);
			case PeepState::Visiting: this->PlanFromVisit(); return std::move(this->plan);
			case PeepState::Walking: this->AddWalkUnderWay(this->peep.target); break;
			case PeepState::ToStation: this->PlanToStop(); break;
			case PeepState::Riding: this->PlanRiding(before); break;
			case PeepState::Driven:
				this->PlanDriven(VehicleID::Invalid(), this->peep.next_event);
				this->plan.steps.back().car = FindPeepCar(this->index) != nullptr;
				break;
			case PeepState::InCar:
				this->plan.holder = FindPeepHolder(this->index, before);
				this->PlanInCar();
				break;
			case PeepState::InVan: {
				this->plan.holder = FindPeepHolder(this->index, before);
				const std::optional<PeepVanRide> ride = FindPeepVanRide(this->index);
				const bool timed = ride.has_value() && ride->due > _scaled_tick_counter;
				this->PlanDriven(this->plan.holder.vehicle, timed ? std::optional<ScaledTickCounter>{ride->due} : std::nullopt);
				break;
			}
			default: return std::move(this->plan);
		}
		this->plan.underway = true;
		this->plan.goal = this->peep.target;
		if (!this->plan.steps.empty()) this->plan.there = this->clock;
		this->AddBoatToWork();
		return std::move(this->plan);
	}
};

PeepTripPlan PlanPeepTrip(uint32_t index, const PeepHolder &before)
{
	return TripPlanner(index).Plan(before);
}
