/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_loading.cpp The loading status of a vehicle at a stop, read from saved state only, and the arrival record it reads. */

#include "../stdafx.h"
#include "peep_loading.h"
#include "peep.h"
#include "peep_line.h"
#include "../cargotype.h"
#include "../date_func.h"
#include "../economy_func.h"
#include "../gfx_func.h"
#include "../industry.h"
#include "../industrytype.h"
#include "../openttd.h"
#include "../order_base.h"
#include "../station_base.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../vehicle_base.h"
#include "../texteff.hpp"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../vehicle_func.h"

#include <algorithm>
#include <array>

#include "table/strings.h"

#include "../safeguards.h"

static uint32_t ArrivalHourNow()
{
	return static_cast<uint32_t>(_scaled_tick_counter / PEEP_TICKS_PER_HOUR);
}

/** Move @p hop's hours on to @p now and drop those older than the record keeps. */
static void RollArrivalHop(StationArrivals::Hop &hop, uint32_t now)
{
	if (now <= hop.hour) return;
	const uint32_t shift = now - hop.hour;
	hop.hour = now;
	if (shift >= StationArrivals::HOURS) {
		hop.amounts.fill(0);
		return;
	}
	for (uint i = StationArrivals::HOURS - 1; i >= shift; i--) hop.amounts[i] = hop.amounts[i - shift];
	for (uint i = 0; i < shift; i++) hop.amounts[i] = 0;
}

/** Count @p amount that reaches the station for @p next, unless it is directed cargo still waiting for a route, which no vehicle loads. */
void StationArrivals::Add(StationID next, uint amount, bool has_destination)
{
	if (amount == 0 || (next == StationID::Invalid() && has_destination)) return;
	this->Prune();
	const uint32_t now = ArrivalHourNow();
	auto it = std::ranges::find(this->hops, next, &Hop::next);
	if (it == this->hops.end()) it = this->hops.insert(it, Hop{next, now, {}});
	RollArrivalHop(*it, now);
	it->amounts[0] += amount;
}

/** Drop the hops nothing reached within the hours the record keeps. */
void StationArrivals::Prune()
{
	const uint32_t now = ArrivalHourNow();
	std::erase_if(this->hops, [now](const Hop &hop) { return now >= hop.hour + HOURS; });
}

/**
 * What reached the station for a next hop in one peep hour.
 * @param next The next hop.
 * @param ago Hours before the current one, 0 for the current hour.
 * @return The amount that arrived.
 */
uint StationArrivals::In(StationID next, uint ago) const
{
	auto it = std::ranges::find(this->hops, next, &Hop::next);
	if (it == this->hops.end()) return 0;
	const uint32_t now = ArrivalHourNow();
	if (now < it->hour) return 0;
	const uint32_t age = now - it->hour;
	if (ago < age || ago - age >= HOURS) return 0;
	return it->amounts[ago - age];
}

/** One cargo of a consist at a stop, summed over its parts. */
struct CargoTally {
	uint room = 0;      ///< Capacity left in parts that can load the cargo here.
	uint reserved = 0;  ///< Cargo reserved for those parts.
	uint unloading = 0; ///< Cargo still to unload here.
	uint held = 0;      ///< Freight bound here that the takers refused, held aboard.
	uint held_unloading = 0; ///< The part of #held in parts still unloading.
};

using HopList = std::vector<StationID>;

/** The real stations a vehicle can stop at next with @p cargo, each once, since a conditional order can reach one station twice. */
static HopList NextHops(const CargoStationIDVectorSet &next, CargoType cargo)
{
	HopList hops;
	for (StationID hop : next.Get(cargo)) {
		if (hop != StationID::Invalid() && std::ranges::find(hops, hop) == hops.end()) hops.push_back(hop);
	}
	return hops;
}

/** Cargo waiting at the station with no destination, which any vehicle loads. */
static uint UndirectedIn(const StationCargoList &list)
{
	uint count = 0;
	const StationCargoPacketMap &packets = *list.Packets();
	const auto undirected = packets.find(StationID::Invalid());
	if (undirected == packets.end()) return count;
	for (const CargoPacket *cp : undirected->second) {
		if (!cp->HasDestination()) count += cp->Count();
	}
	return count;
}

/** Cargo waiting at the station that a vehicle bound for @p hops can load: cargo for those hops, and cargo with no destination. */
static uint AvailableFor(const StationCargoList &list, const HopList &hops)
{
	uint count = UndirectedIn(list);
	for (StationID hop : hops) count += list.AvailableViaCount(hop);
	return count;
}

/** What reached the station @p ago peep hours back for @p hops, or with no destination, which any vehicle loads. */
static uint ArrivedFor(const GoodsEntryData &ged, const HopList &hops, uint ago)
{
	uint sum = ged.arrivals.In(StationID::Invalid(), ago);
	for (StationID hop : hops) sum += ged.arrivals.In(hop, ago);
	return sum;
}

/** The next hop other than @p hops that holds the most cargo waiting at the station, and that amount. */
static std::pair<StationID, uint> BiggestOtherHop(const StationCargoList &list, const HopList &hops)
{
	std::pair<StationID, uint> biggest{StationID::Invalid(), 0};
	for (StationCargoPacketMap::ConstMapIterator it(list.Packets()->begin()); it != list.Packets()->end(); ++it) {
		const StationID next = it->first;
		if (next == StationID::Invalid() || std::ranges::find(hops, next) != hops.end()) continue;
		uint amount = 0;
		for (const CargoPacket *cp : it->second) amount += cp->Count();
		if (amount > biggest.second) biggest = {next, amount};
	}
	return biggest;
}

/** Freight on @p v kept aboard at @p st bound here (no destination, or this station) since before its loading here, which a refusing taker left there. */
static uint HeldAboard(const Vehicle *v, const Station *st)
{
	const uint start = v->cargo.ActionCount(VehicleCargoList::MoveToAction::Transfer) + v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver);
	const uint end = start + v->KeptFromBefore();
	uint sum = 0;
	uint held = 0;
	for (const CargoPacket *cp : *v->cargo.Packets()) {
		if (sum >= end) break;
		const bool bound_here = !cp->HasDestination() || cp->GetDestination() == st->index;
		if (sum >= start && bound_here && cp->GetFirstStation() != st->index) held += cp->Count();
		sum += cp->Count();
	}
	return held;
}

/** The type of the industry by @p st that refuses @p cargo, else of one that takes it, whose room ran out. A taker the station switched off is neither. */
static IndustryType FullTaker(const Station *st, CargoType cargo)
{
	for (const IndustryListEntry &entry : st->industries_near) {
		if (IsPeepTakerOff(st->index, cargo, entry.industry->index)) continue;
		if (PeepIndustryRefusals(entry.industry).Test(cargo)) return entry.industry->type;
	}
	for (const IndustryListEntry &entry : st->industries_near) {
		if (IsPeepTakerOff(st->index, cargo, entry.industry->index)) continue;
		if (entry.industry->IsCargoAccepted(cargo)) return entry.industry->type;
	}
	return IT_INVALID;
}

/** A station order on a vehicle's list, and its station. */
struct CallStop {
	const Order *order = nullptr;
	const Station *st = nullptr;
};

/** Whether @p order makes the vehicle stop at a station, rather than pass it as a via. */
static bool IsStopOrder(const Order *order)
{
	return order->IsType(OT_GOTO_STATION) && (order->GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION) == 0;
}

/**
 * The type of the industry whose closed intake keeps @p cargo aboard at @p call, else none. At a closed intake an unload order keeps the freight aboard as a
 * plain order does, while a transfer or no-unload order never offers it to the taker. A stop that still accepts it has another taker in reach.
 */
static IndustryType HoldingTaker(const CallStop &call, CargoType cargo)
{
	const OrderUnloadType unload = call.order->GetCargoUnloadType(cargo);
	if (unload != OrderUnloadType::UnloadIfPossible && unload != OrderUnloadType::Unload) return IT_INVALID;
	/* PeepIntakesWithhold's catchment scan is too slow for a repaint, so a taker with a closed intake whose tiles fall short of acceptance still counts here. */
	if (call.st->goods[cargo].status.Test(GoodsEntry::State::Acceptance)) return IT_INVALID;
	for (const IndustryListEntry &entry : call.st->industries_near) {
		if (PeepIndustryRefusals(entry.industry).Test(cargo)) return entry.industry->type;
	}
	return IT_INVALID;
}

/** The row @p front runs after row @p row: a jump that always jumps goes to its target, as the jumps closing each way of a loop both ways do. */
static VehicleOrderID NextRunRow(const Vehicle *front, VehicleOrderID row)
{
	const Order *order = front->GetOrder(row);
	const bool jumps = order != nullptr && order->IsType(OT_CONDITIONAL) && order->GetConditionVariable() == OrderConditionVariable::Unconditionally;
	if (jumps && order->GetConditionSkipToOrder() < front->GetNumOrders()) return order->GetConditionSkipToOrder();
	return (row + 1) % front->GetNumOrders();
}

/**
 * The first stop other than @p here on @p front's orders from order @p from on that takes @p cargo off it: one that unloads it outright, or one that
 * accepts it or has an industry for it near. Nothing when a transfer or a conditional order comes first, since the cargo may then never reach a taker.
 * Freight never gets off at the stop it loaded at, so @p here's own orders are passed.
 */
static CallStop NextTakingStop(const Vehicle *front, const Station *here, CargoType cargo, VehicleOrderID from)
{
	const VehicleOrderID count = front->GetNumOrders();
	for (VehicleOrderID i = 0, row = from % std::max<VehicleOrderID>(count, 1); i < count; i++, row = NextRunRow(front, row)) {
		const Order *order = front->GetOrder(row);
		if (order == nullptr) continue;
		if (order->IsType(OT_CONDITIONAL) && order->GetConditionVariable() == OrderConditionVariable::Unconditionally) continue;
		if (order->IsType(OT_CONDITIONAL)) return {};
		if (!IsStopOrder(order)) continue;
		const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
		if (st == nullptr || st == here) continue;
		const OrderUnloadType unload = order->GetCargoUnloadType(cargo);
		if (unload == OrderUnloadType::NoUnload) continue;
		if (unload == OrderUnloadType::Transfer) return {};
		if (unload == OrderUnloadType::Unload || st->goods[cargo].status.Test(GoodsEntry::State::Acceptance)) return {order, st};
		const bool takes = std::ranges::any_of(st->industries_near, [&](const IndustryListEntry &entry) {
			return entry.industry->IsCargoAccepted(cargo) || PeepIndustryRefusals(entry.industry).Test(cargo);
		});
		if (takes) return {order, st};
	}
	return {};
}

/** The first stop other than @p here that @p front calls at on its orders from order @p from on. */
static CallStop NextCallStop(const Vehicle *front, const Station *here, VehicleOrderID from)
{
	const VehicleOrderID count = front->GetNumOrders();
	for (VehicleOrderID i = 0, row = from % std::max<VehicleOrderID>(count, 1); i < count; i++, row = NextRunRow(front, row)) {
		const Order *order = front->GetOrder(row);
		if (order == nullptr || !IsStopOrder(order)) continue;
		const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
		if (st != nullptr && st != here) return {order, st};
	}
	return {};
}

/**
 * Freight staying aboard @p front bound for a stop other than @p here whose taker's intake is closed: a packet's destination when it is the vehicle's
 * next call, else the next stop on the orders from order @p from that takes its cargo. Sets @p status to holding the cargo with the most of it, and
 * leaves it alone when none is.
 */
static void FindHeldOnward(const Vehicle *front, const Station *here, VehicleOrderID from, LoadingStatus &status)
{
	/* A directed packet bound further than the next call can change vehicle on the way, since its route decides there. */
	const CallStop next_call = NextCallStop(front, here, from);
	std::array<uint, NUM_CARGO> held{};
	/* Each cargo's packets go to at most two stops, so the intake check runs once per stop rather than once per packet. */
	std::array<std::optional<IndustryType>, NUM_CARGO> plain_takers{};
	std::array<std::optional<IndustryType>, NUM_CARGO> call_takers{};
	std::array<IndustryType, NUM_CARGO> takers;
	takers.fill(IT_INVALID);
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		const CargoType cargo = v->cargo_type;
		if (v->cargo_cap == 0 || v->cargo.StoredCount() == 0 || IsCargoInClass(cargo, CargoClass::Passengers)) continue;
		/* Packets run transfer, deliver, keep, load. The first two leave the vehicle at this stop. */
		const uint leaving = here == nullptr ? 0 : v->cargo.ActionCount(VehicleCargoList::MoveToAction::Transfer) + v->cargo.ActionCount(VehicleCargoList::MoveToAction::Deliver);
		uint sum = 0;
		for (const CargoPacket *cp : *v->cargo.Packets()) {
			const bool leaves = sum < leaving;
			sum += cp->Count();
			if (leaves) continue;
			std::optional<IndustryType> *taker;
			if (cp->HasDestination()) {
				if (next_call.st == nullptr || cp->GetDestination() != next_call.st->index) continue;
				if (!call_takers[cargo].has_value()) call_takers[cargo] = HoldingTaker(next_call, cargo);
				taker = &call_takers[cargo];
			} else {
				if (!plain_takers[cargo].has_value()) {
					const CallStop bound = NextTakingStop(front, here, cargo, from);
					plain_takers[cargo] = bound.st == nullptr ? IT_INVALID : HoldingTaker(bound, cargo);
				}
				taker = &plain_takers[cargo];
			}
			if (**taker == IT_INVALID) continue;
			held[cargo] += cp->Count();
			takers[cargo] = **taker;
		}
	}
	uint most = 0;
	for (CargoType cargo{}; cargo < NUM_CARGO; cargo++) {
		if (held[cargo] <= most) continue;
		most = held[cargo];
		status.state = LoadingState::Holding;
		status.cargo = cargo;
		status.amount = held[cargo];
		status.taker = takers[cargo];
	}
}

LoadingStatus GetHeldOnTheMove(const Vehicle *front)
{
	LoadingStatus status;
	if (!front->current_order.IsType(OT_GOTO_STATION)) return status;
	FindHeldOnward(front, nullptr, front->cur_real_order_index, status);
	return status;
}

bool IsFullLoadFor(const Order &order, CargoType cargo)
{
	if (order.IsFullLoadOrder()) return true;
	return order.GetLoadType() == OrderLoadType::CargoTypeLoad && IsFullLoadOrderLoadType(order.GetCargoLoadTypeRaw(cargo));
}

/** Room for @p cargo not yet reserved in the vehicles loading at @p st before @p front that share one of @p hops, which fill first. */
static uint RoomAhead(const Vehicle *front, const Station *st, CargoType cargo, const HopList &hops)
{
	uint room = 0;
	for (const Vehicle *u : st->loading_vehicles) {
		if (u == front) break;
		if (!u->current_order.IsType(OT_LOADING) || u->vehicle_flags.Any({VehicleFlag::LoadingFinished, VehicleFlag::StopLoading})) continue;
		if (u->current_order.GetLoadType() == OrderLoadType::NoLoad) continue;
		if (u->current_order.GetCargoLoadType(cargo) == OrderLoadType::NoLoad) continue;
		const HopList hops_ahead = NextHops(u->GetNextStoppingStation(), cargo);
		/* With no next stop either one loads only cargo with no destination, which both compete for. */
		const bool shares_hop = hops.empty() || hops_ahead.empty() ||
				std::ranges::any_of(hops_ahead, [&](StationID hop) { return std::ranges::find(hops, hop) != hops.end(); });
		if (!shares_hop) continue;
		for (const Vehicle *part = u; part != nullptr; part = part->Next()) {
			if (part->cargo_type != cargo) continue;
			const uint filled = part->cargo.StoredCount() + part->cargo.ActionCount(VehicleCargoList::MoveToAction::Load);
			if (part->cargo_cap > filled) room += part->cargo_cap - filled;
		}
	}
	return room;
}

/** What reached the station per peep hour lately for @p hops, the pace a full load fills at. */
static uint ArrivalRate(const GoodsEntryData &ged, const HopList &hops)
{
	const uint now = ArrivedFor(ged, hops, 0);
	const uint last = ArrivedFor(ged, hops, 1);
	const uint before = ArrivedFor(ged, hops, 2);
	/* A stop that started receiving an hour ago has no hour before it. The current hour is only starting, so it counts only after two empty hours. */
	return std::max({(last + before + 1) / 2, before == 0 ? last : 0U, (last == 0 && before == 0) ? now : 0U});
}

uint64_t StopDailyArrivals(const Station *st, CargoType cargo, const std::vector<StationID> &next)
{
	const GoodsEntryData *ged = st->goods[cargo].data.get();
	if (ged == nullptr) return 0;
	return static_cast<uint64_t>(ArrivalRate(*ged, next)) * 24;
}

uint StopWaitingFor(const Station *st, CargoType cargo, const std::vector<StationID> &next)
{
	const GoodsEntryData *ged = st->goods[cargo].data.get();
	return ged == nullptr ? 0 : AvailableFor(ged->cargo, next);
}

uint StopWaitingVia(const Station *st, CargoType cargo, StationID next)
{
	const GoodsEntryData *ged = st->goods[cargo].data.get();
	if (ged == nullptr) return 0;
	return next == StationID::Invalid() ? UndirectedIn(ged->cargo) : ged->cargo.AvailableViaCount(next);
}

/**
 * Sets @p status's hours until @p front fills with @p cargo on a full load order: its room and that of the vehicles loading the cargo ahead of it, less
 * what waits for them, over the cargo that reached the stop per hour lately. Leaves them unset when the order does not wait for a full load or nothing
 * arrives. 0 hours is under one.
 */
static void FillPace(const Vehicle *front, const Station *st, CargoType cargo, const CargoTally &tally, const HopList &hops, LoadingStatus &status)
{
	if (!IsFullLoadFor(front->current_order, cargo) || !LineFullLoadHolds(front, front->cur_real_order_index, CargoTypes{cargo})) return;
	const GoodsEntryData *ged = st->goods[cargo].data.get();
	if (ged == nullptr) return;
	const uint rate = ArrivalRate(*ged, hops);
	if (rate == 0) return;
	status.room = tally.room > tally.reserved ? tally.room - tally.reserved : 0;
	status.room_ahead = RoomAhead(front, st, cargo, hops);
	status.stop_daily = static_cast<uint64_t>(rate) * 24;
	const uint want = status.room + status.room_ahead;
	const uint waiting = AvailableFor(ged->cargo, hops);
	const uint need = want > waiting ? want - waiting : 0;
	status.fill_hours = need < rate ? 0 : (need + rate / 2) / rate;
}

/**
 * Sets @p status's producers of its cargo that feed @p st, what they make, and the input they are all out of, for the status bar and its tooltip.
 * The station's industries_near lists only industries that accept cargo, so a farm is found from the catchment, as the catchment code finds its stops.
 */
static void FindProducers(const Station *st, LoadingStatus &status)
{
	std::vector<const Industry *> feeding;
	BitmapTileIterator it(st->catchment_tiles);
	for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
		if (!IsTileType(tile, TileType::Industry)) continue;
		const Industry *industry = Industry::GetByTile(tile);
		if (std::ranges::find(feeding, industry) != feeding.end()) continue;
		/* A neutral station's industry feeds that station alone. */
		if (IndustryFeedsStation(industry, status.cargo, st)) feeding.push_back(industry);
	}
	uint64_t biggest = 0;
	bool all_out = true;
	CargoType missing = INVALID_CARGO;
	for (const Industry *industry : feeding) {
		const int slot = industry->GetCargoProducedIndex(status.cargo);
		if (slot < 0) continue;
		const uint64_t daily = PeepDayOfLastMonth(industry->GetProduced(slot).history[LAST_MONTH].production);
		status.producers++;
		status.made_daily += daily;
		if (status.producer == IndustryID::Invalid() || daily > biggest) {
			status.producer = industry->index;
			biggest = daily;
		}
		const CargoType out = PeepMissingInput(industry, status.cargo);
		all_out &= IsValidCargoType(out);
		if (!IsValidCargoType(missing)) missing = out;
	}
	if (status.producers > 0 && all_out) status.missing = missing;
}

LoadingStatus GetLoadingStatus(const Vehicle *front, LoadingDetail detail)
{
	LoadingStatus status;
	status.percent = CalcPercentVehicleFilled(front);
	const Station *st = Station::GetIfValid(front->last_station_visited);
	const Order &order = front->current_order;
	if (st == nullptr || !(order.IsType(OT_LOADING) || order.IsType(OT_LOADING_ADVANCE))) return status;

	const bool loads = order.GetLoadType() != OrderLoadType::NoLoad &&
			!front->vehicle_flags.Test(VehicleFlag::StopLoading) && !front->vehicle_flags.Test(VehicleFlag::LoadingFinished);
	std::array<CargoTally, NUM_CARGO> tallies{};
	CargoTypes present{};
	for (const Vehicle *v = front; v != nullptr; v = v->Next()) {
		if (v->cargo_cap == 0) continue;
		const CargoType cargo = v->cargo_type;
		CargoTally &tally = tallies[cargo];
		if (!IsValidCargoType(status.cargo)) status.cargo = cargo;
		present.Set(cargo);
		const OrderUnloadType unload = order.GetCargoUnloadType(cargo);
		if (v->vehicle_flags.Test(VehicleFlag::CargoUnloading) && unload != OrderUnloadType::NoUnload) tally.unloading += v->cargo.UnloadCount();
		if (loads && order.GetCargoLoadType(cargo) != OrderLoadType::NoLoad) {
			tally.room += v->cargo_cap - std::min<uint>(v->cargo_cap, v->cargo.StoredCount());
			tally.reserved += v->cargo.ActionCount(VehicleCargoList::MoveToAction::Load);
		}
		if (unload != OrderUnloadType::NoUnload && unload != OrderUnloadType::Transfer && !IsCargoInClass(cargo, CargoClass::Passengers)) {
			const uint held = HeldAboard(v, st);
			tally.held += held;
			if (v->vehicle_flags.Test(VehicleFlag::CargoUnloading)) tally.held_unloading += held;
		}
	}

	if (const std::optional<DoorWait> door = VehicleDoorWait(front); door.has_value()) {
		status.state = LoadingState::AtDoor;
		status.taker = door->taker->type;
		status.departs_minute = LineMinuteOf(door->opens);
		return status;
	}

	/* Held aboard: freight bound here that a full taker refuses at its intake, or whose room ran out mid-unload. With the intake open only
	 * parts still unloading count, since a part done unloading also keeps freight its own industry would get back. */
	CargoType held = INVALID_CARGO;
	uint held_amount = 0;
	for (CargoType cargo : present) {
		const CargoTally &tally = tallies[cargo];
		if (tally.held <= held_amount) continue;
		const bool intake_closed = std::ranges::any_of(st->industries_near, [&](const IndustryListEntry &entry) { return PeepIndustryRefusals(entry.industry).Test(cargo); });
		/* Freight kept for a taker shut by the hour waits for its door, so it never reads as held by a full one. */
		const bool room_ran_out = st->goods[cargo].status.Test(GoodsEntry::State::Acceptance) && tally.held_unloading > held_amount &&
				(VehicleDropsInYard(front) || StationShutTaker(st, cargo, _state_ticks) == nullptr);
		if (!intake_closed && !room_ran_out) continue;
		held = cargo;
		held_amount = intake_closed ? tally.held : tally.held_unloading;
	}
	if (IsValidCargoType(held)) {
		status.state = LoadingState::Holding;
		status.cargo = held;
		status.amount = held_amount;
		status.taker = FullTaker(st, held);
		return status;
	}
	/* Freight a closed intake further on refused, or will refuse, holds the vehicle at every stop until it unloads (docs/ui/loading-status.md Held on the move). */
	FindHeldOnward(front, st, front->cur_real_order_index, status);
	if (status.state == LoadingState::Holding) return status;

	/* A full load of any cargo is met once one cargo fills, and the vehicle leaves at its next loading round. */
	if (order.GetLoadType() == OrderLoadType::FullLoadAny) {
		bool one_full = false;
		for (CargoType cargo : present) one_full |= order.GetCargoLoadType(cargo) != OrderLoadType::NoLoad && tallies[cargo].room == 0;
		if (one_full) {
			for (CargoType cargo : present) tallies[cargo].room = 0;
		}
	}

	/* Order code says the GUI must not call this since it can draw a random number, but in this tree it draws none. */
	const CargoStationIDVectorSet next = front->GetNextStoppingStation();
	CargoType up = INVALID_CARGO;
	CargoType down = INVALID_CARGO;
	for (CargoType cargo : present) {
		const CargoTally &tally = tallies[cargo];
		if (tally.unloading > 0 && (!IsValidCargoType(down) || tally.unloading > tallies[down].unloading)) down = cargo;
		if (tally.room == 0 || (IsValidCargoType(up) && tally.room <= tallies[up].room)) continue;
		const GoodsEntryData *ged = st->goods[cargo].data.get();
		if (tally.reserved > 0 || (ged != nullptr && AvailableFor(ged->cargo, NextHops(next, cargo)) > 0)) up = cargo;
	}
	if (IsValidCargoType(up) || IsValidCargoType(down)) {
		status.up = IsValidCargoType(up);
		status.down = IsValidCargoType(down);
		if (status.up && status.down) {
			status.state = LoadingState::Both;
			status.cargo = up;
			status.unload_cargo = down;
		} else if (status.up) {
			status.state = LoadingState::Loading;
			status.cargo = up;
			if (detail == LoadingDetail::Full) {
				FillPace(front, st, up, tallies[up], NextHops(next, up), status);
				if (status.fill_hours.has_value()) FindProducers(st, status);
			}
		} else {
			status.state = LoadingState::Unloading;
			status.cargo = down;
		}
		return status;
	}

	if (const std::optional<StateTicks> departs = LineDepartureWaited(front); departs.has_value()) {
		status.state = LoadingState::Departs;
		status.departs_minute = LineMinuteOf(*departs);
		status.stay = FreightStayOf(front);
		if (status.stay.has_value() && status.stay->reason == FreightStayReason::HoldsAboard) {
			status.state = LoadingState::Holding;
			status.cargo = status.stay->cargo;
			status.amount = status.stay->amount;
		}
		return status;
	}

	/* The waiting cargo with the most room, which the rest of the states name. */
	CargoType waiting = INVALID_CARGO;
	CargoType arriving = INVALID_CARGO;
	for (CargoType cargo : present) {
		const CargoTally &tally = tallies[cargo];
		if (tally.room == 0) continue;
		if (!IsValidCargoType(waiting) || tally.room > tallies[waiting].room) waiting = cargo;
		const GoodsEntryData *ged = st->goods[cargo].data.get();
		if (ged == nullptr) continue;
		const HopList hops = NextHops(next, cargo);
		const uint recent = ArrivedFor(*ged, hops, 0) + ArrivedFor(*ged, hops, 1);
		if (recent > 0 && (!IsValidCargoType(arriving) || tally.room > tallies[arriving].room)) arriving = cargo;
	}
	if (IsValidCargoType(arriving)) {
		status.state = LoadingState::Loading;
		status.cargo = arriving;
		status.up = true;
		if (detail == LoadingDetail::Full) {
			FillPace(front, st, arriving, tallies[arriving], NextHops(next, arriving), status);
			if (status.fill_hours.has_value()) FindProducers(st, status);
		}
		return status;
	}
	if (!IsValidCargoType(waiting)) return status;

	status.cargo = waiting;
	status.state = LoadingState::NoneHere;
	if (detail == LoadingDetail::Tag) return status;
	for (CargoType cargo : present) {
		const GoodsEntryData *ged = st->goods[cargo].data.get();
		if (tallies[cargo].room == 0 || ged == nullptr) continue;
		const auto [via, amount] = BiggestOtherHop(ged->cargo, NextHops(next, cargo));
		if (amount <= status.amount) continue;
		status.state = LoadingState::GoesVia;
		status.cargo = cargo;
		status.via = via;
		status.amount = amount;
	}
	if (status.state == LoadingState::NoneHere) FindProducers(st, status);
	return status;
}

std::string CargoWord(CargoType cargo)
{
	if (!IsValidCargoType(cargo)) return {};
	std::string word = GetString(CargoSpec::Get(cargo)->name);
	strtolower(word);
	return word;
}

/** Fill times this long or longer read in days. */
static constexpr uint FILL_HOURS_IN_DAYS = 48;

TextColour LoadingStatus::Colour() const
{
	if (this->stay.has_value() && this->stay->reason == FreightStayReason::NoBuyer) return TextColour::Orange;
	switch (this->state) {
		case LoadingState::Loading:
		case LoadingState::Unloading:
		case LoadingState::Both:
			return TextColour::White;

		case LoadingState::Holding:
			return TextColour::Orange;

		default:
			return TextColour::Grey;
	}
}

std::string LoadingStatus::StatusText(int max_width) const
{
	switch (this->state) {
		case LoadingState::Loading:
			if (!this->fill_hours.has_value()) return GetString(STR_LOADING_STATUS_LOADING, CargoWord(this->cargo));
			if (*this->fill_hours == 0) return GetString(STR_LOADING_STATUS_LOADING_FULL_SOON, CargoWord(this->cargo));
			if (*this->fill_hours >= FILL_HOURS_IN_DAYS) return GetString(STR_LOADING_STATUS_LOADING_FULL_IN_DAYS, CargoWord(this->cargo), (*this->fill_hours + 12) / 24);
			return GetString(STR_LOADING_STATUS_LOADING_FULL_IN, CargoWord(this->cargo), *this->fill_hours);

		case LoadingState::Unloading:
			return GetString(STR_LOADING_STATUS_UNLOADING, CargoWord(this->cargo));

		case LoadingState::Both:
			if (this->cargo == this->unload_cargo) return GetString(STR_LOADING_STATUS_BOTH_SAME, CargoWord(this->cargo));
			return GetString(STR_LOADING_STATUS_BOTH, CargoWord(this->cargo), CargoWord(this->unload_cargo));

		case LoadingState::NoneHere: {
			if (!IsValidCargoType(this->missing)) return GetString(STR_LOADING_STATUS_NONE_HERE, CargoWord(this->cargo));
			std::string text = GetString(STR_LOADING_STATUS_NO_INPUT, CargoWord(this->cargo), CargoWord(this->missing));
			/* Long cargo names would cut off the cause, which the row's shorter text keeps. */
			if (static_cast<int>(GetStringBoundingBox(text).width) > max_width) text = this->RowText();
			return text;
		}

		case LoadingState::GoesVia:
			return GetString(STR_LOADING_STATUS_GOES_VIA, CargoWord(this->cargo), this->via);

		case LoadingState::Departs:
			if (this->stay.has_value()) return FreightStayText(*this->stay, true);
			return GetString(STR_LOADING_STATUS_DEPARTS, PeepMinuteHHMM(this->departs_minute));

		case LoadingState::AtDoor:
			return GetString(STR_LOADING_STATUS_AT_DOOR, GetIndustrySpec(this->taker)->name, PeepMinuteHHMM(this->departs_minute));

		case LoadingState::Holding:
			if (this->stay.has_value()) return FreightStayText(*this->stay, true);
			/* The amount would push the taker, the part the player acts on, past the status bar's default width. */
			return GetString(STR_LOADING_STATUS_HOLDING, CargoWord(this->cargo), GetIndustrySpec(this->taker)->name);

		default:
			return GetString(STR_LOADING_STATUS_LEAVING);
	}
}

/** @p text with how full a vehicle without a line is against what it waits for, in whole units unless a cargo shows tenths. */
static std::string FreightFillText(StringID text, const FreightFill &fill)
{
	if (fill.tenths) return GetString(text, fill.loaded, 1, fill.needed, 1);
	return GetString(text, fill.loaded / 10, 0, CeilDivT<uint64_t>(fill.needed, 10), 0);
}

std::string FreightStayText(const FreightStay &stay, bool with_departure)
{
	const uint departs = stay.departure.has_value() ? PeepMinuteHHMM(LineMinuteOf(*stay.departure)) : 0;
	std::string why;
	switch (stay.reason) {
		case FreightStayReason::NoBuyer: return GetString(STR_FREIGHT_STAY_NO_BUYER, CargoWord(stay.cargo));
		case FreightStayReason::DoorShut: why = GetString(STR_FREIGHT_STAY_DOOR_SHUT, GetIndustrySpec(stay.taker)->name); break;
		/* The text with the departure time is wider than the default status bar. */
		case FreightStayReason::HoldsAboard: return GetString(STR_FREIGHT_STAY_HOLDS_ABOARD, CargoWord(stay.cargo));
		case FreightStayReason::NoFreight: why = GetString(STR_FREIGHT_STAY_NO_FREIGHT); break;
		case FreightStayReason::LeftToOther: why = GetString(STR_FREIGHT_STAY_LEFT_TO_OTHER); break;
		case FreightStayReason::NoRoom: why = GetString(STR_FREIGHT_STAY_NO_ROOM); break;
		case FreightStayReason::SmallLoad:
			if (stay.fill.has_value()) return FreightFillText(STR_FREIGHT_STAY_SMALL_LOAD_OF, *stay.fill);
			why = GetString(STR_FREIGHT_STAY_SMALL_LOAD);
			break;
		case FreightStayReason::FullLoad: return FreightFillText(STR_FREIGHT_STAY_FULL_LOAD_OF, *stay.fill);
		default: return stay.departure.has_value() ? GetString(STR_LOADING_STATUS_DEPARTS, departs) : GetString(STR_LOADING_STATUS_LEAVING);
	}
	if (!with_departure || !stay.departure.has_value()) return why;
	return GetString(STR_FREIGHT_STAY_NEXT_DEPARTURE, why, departs);
}

std::string LoadingStatus::WhyText() const
{
	if (this->producer == IndustryID::Invalid()) return {};
	if (this->state != LoadingState::NoneHere && !this->fill_hours.has_value()) return {};
	std::string why;
	if (IsValidCargoType(this->missing)) {
		why = GetString(STR_LOADING_WHY_NO_INPUT, this->producer, CargoWord(this->missing), CargoWord(this->cargo));
	} else if (this->producers == 1) {
		why = GetString(STR_LOADING_WHY_MAKES, this->producer, this->cargo, this->made_daily);
	} else {
		why = GetString(STR_LOADING_WHY_MAKE_SEVERAL, this->producer, this->producers - 1, this->cargo, this->made_daily);
	}
	if (!this->fill_hours.has_value()) return why;
	/* The stop's share shows only when it explains the wait: other stops or other next stops take a good part of the output. */
	if (this->stop_daily * 4 < this->made_daily * 3) why += " " + GetString(STR_LOADING_WHY_STOP_GETS, this->cargo, this->stop_daily);
	why += " " + GetString(STR_LOADING_WHY_ROOM, this->cargo, this->room);
	if (this->room_ahead > 0) why += " " + GetString(STR_LOADING_WHY_ROOM_AHEAD, this->cargo, this->room_ahead);
	return why;
}

std::string LoadingStatus::HeldOnwardText(StationID heading) const
{
	return GetString(STR_LOADING_STATUS_HEADING_HOLDING, heading, CargoWord(this->cargo), GetIndustrySpec(this->taker)->name);
}

std::string LoadingStatus::RowText() const
{
	switch (this->state) {
		case LoadingState::Loading:
			if (!this->fill_hours.has_value()) return GetString(STR_LOADING_ROW_LOADING);
			if (*this->fill_hours == 0) return GetString(STR_LOADING_ROW_LOADING_FULL_SOON);
			if (*this->fill_hours >= FILL_HOURS_IN_DAYS) return GetString(STR_LOADING_ROW_LOADING_FULL_IN_DAYS, (*this->fill_hours + 12) / 24);
			return GetString(STR_LOADING_ROW_LOADING_FULL_IN, *this->fill_hours);

		case LoadingState::Unloading:
			return GetString(STR_LOADING_ROW_UNLOADING);

		case LoadingState::Both:
			if (this->cargo == this->unload_cargo) return GetString(STR_LOADING_ROW_BOTH_SAME);
			return GetString(STR_LOADING_ROW_BOTH, CargoWord(this->unload_cargo));

		case LoadingState::NoneHere:
			if (IsValidCargoType(this->missing)) return GetString(STR_LOADING_ROW_NO_INPUT, CargoWord(this->missing));
			return GetString(STR_LOADING_ROW_NONE_HERE);

		case LoadingState::GoesVia:
			return GetString(STR_LOADING_ROW_GOES_VIA, this->via);

		case LoadingState::Departs:
			if (this->stay.has_value()) return FreightStayText(*this->stay, true);
			return GetString(STR_LOADING_STATUS_DEPARTS, PeepMinuteHHMM(this->departs_minute));

		case LoadingState::AtDoor:
			return GetString(STR_LOADING_STATUS_AT_DOOR, GetIndustrySpec(this->taker)->name, PeepMinuteHHMM(this->departs_minute));

		case LoadingState::Holding:
			if (this->stay.has_value()) return GetString(STR_LOADING_ROW_HOLDING_ABOARD);
			return GetString(STR_LOADING_ROW_HOLDING, GetIndustrySpec(this->taker)->name);

		default:
			return GetString(STR_LOADING_STATUS_LEAVING);
	}
}

StringID LoadingStatus::TagString() const
{
	switch (this->state) {
		case LoadingState::Loading:
		case LoadingState::Unloading:
		case LoadingState::Both:
			if (this->up && this->down) return STR_PERCENT_UP_DOWN;
			if (this->up) return STR_PERCENT_UP;
			if (this->down) return STR_PERCENT_DOWN;
			return STR_PERCENT_NONE;

		case LoadingState::Departs:
			return STR_LOADING_TAG_DEPARTS;

		case LoadingState::Holding:
			return STR_PERCENT_NONE_ORANGE;

		default:
			return STR_PERCENT_NONE_GREY;
	}
}

uint64_t LoadingStatus::TagValue() const
{
	return this->state == LoadingState::Departs ? PeepMinuteHHMM(this->departs_minute) : this->percent;
}

/** Brings each loading tag on screen to its vehicle's status, so the game loop never works one out. A tag off screen catches up once scrolled to. */
static void RefreshLoadingTags()
{
	if (IsHeadless() || _game_mode == GameMode::Menu) return;
	for (const Station *st : Station::Iterate()) {
		for (const Vehicle *v : st->loading_vehicles) {
			if (v->fill_percent_te_id == INVALID_TE_ID || !IsTextEffectOnScreen(v->fill_percent_te_id)) continue;
			const LoadingStatus status = GetLoadingStatus(v, LoadingDetail::Tag);
			UpdateFillingPercent(v->fill_percent_te_id, status.TagValue(), status.TagString());
		}
	}
}

static IntervalTimer<TimerWindow> _loading_tag_interval = {TimeType::Milliseconds(250), [](auto) { RefreshLoadingTags(); }};
