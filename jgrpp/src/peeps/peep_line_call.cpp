/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_call.cpp The call a freight line's departure asks before its vehicle moves for it (DESIGN.md Freight departures on call). */

#include "../stdafx.h"
#include "peep_freight_book.h"
#include "peep_freight_wait.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_loading.h"
#include "peep.h"
#include "../cargotype.h"
#include "../date_func.h"
#include "../economy_func.h"
#include "../industry.h"
#include "../order_base.h"
#include "../station_base.h"
#include "../vehicle_base.h"

#include <algorithm>
#include <ranges>
#include <vector>

#include "../safeguards.h"

/** A vehicle without a line leaves with this share of its whole space loaded, in percent, since no departures space its runs. */
static constexpr uint WHOLE_LOAD_PERCENT = 80;
/** It leaves earlier for a buyer about to run out with one part in this many of its whole space. */
static constexpr uint EARLY_LOAD_PART = 4;

CargoType LineVehicleMainCargo(const Vehicle *v)
{
	CargoArray capacity{};
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0) capacity[u->cargo_type] += u->cargo_cap;
	}
	CargoType main = INVALID_CARGO;
	uint64_t main_weight = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0) continue;
		const uint64_t weight = CargoSpec::Get(u->cargo_type)->WeightOfNUnits(capacity[u->cargo_type]);
		if (main != INVALID_CARGO && weight <= main_weight) continue;
		main = u->cargo_type;
		main_weight = weight;
	}
	return main;
}

bool LineOnCall(const Line &line)
{
	bool members = false;
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		members = true;
		const CargoType main = LineVehicleMainCargo(Vehicle::Get(lv.vehicle));
		if (main != INVALID_CARGO && !IsFreightCargo(main)) return false;
	}
	return members;
}

/**
 * Whether input @p input of @p ind holds under #TAKER_LOW_DAYS peep days of its flow (DESIGN.md One demand rule, Stock plan). A store's shelf answers in its
 * own parts (#PeepShelfLow), so the founding draw's keep sits on its line. A taker with no flow is never low.
 */
bool IsPeepTakerLow(const Industry *ind, size_t input)
{
	const CargoType cargo = ind->Accepted()[input].cargo;
	if (const std::optional<bool> shelf_low = PeepShelfLow(ind, cargo); shelf_low.has_value()) return *shelf_low;
	const uint64_t flow = PeepIndustryFlow(ind, input);
	if (flow == 0) return false;
	return static_cast<uint64_t>(ind->Accepted()[input].waiting) * PEEP_PACE_ONE < TAKER_LOW_DAYS * flow;
}

/** When the run of @p line from @p terminus leaving at @p start reaches @p station, by its measured leg, else nothing. */
static std::optional<StateTicks> MeasuredCall(const Line &line, uint8_t terminus, StateTicks start, StationID station)
{
	if (terminus >= line.Termini() || line.leg_ticks[terminus] == 0) return std::nullopt;
	for (const LineCall &call : LineRunCalls(line, terminus)) {
		if (call.station == station) return start + call.offset;
	}
	return std::nullopt;
}

/**
 * When @p v would reach @p station on the departure it holds: the later of that departure and now, plus the measured run to the stop, on this run
 * or the run after it. A vehicle standing at the stop, or one with no departure or no measured run, reaches it now.
 */
static StateTicks CallArrival(const Line &line, const Vehicle *v, StationID station)
{
	const StateTicks now = _state_ticks;
	if (v->current_order.IsType(OT_LOADING) && v->last_station_visited == station) return now;
	const LineVehicle *lv = line.FindVehicle(v->index);
	if (lv == nullptr || !lv->held.IsValid()) return now;
	const StateTicks start = std::max(now, lv->held.tick);
	const uint8_t terminus = lv->held.terminus;
	if (const std::optional<StateTicks> on_run = MeasuredCall(line, terminus, start, station); on_run.has_value()) return *on_run;
	if (terminus >= line.Termini() || line.leg_ticks[terminus] == 0) return now;
	const std::optional<Ticks> leg = LineLegTicks(line, terminus);
	if (!leg.has_value()) return now;
	return MeasuredCall(line, line.NextTerminus(terminus), start + *leg, station).value_or(now);
}

/** When @p v, without a line, would reach @p station if it left now: its orders ahead at top speed in straight lines. The stop it stands at comes a lap later. */
static StateTicks RoundArrival(const Vehicle *v, StationID station)
{
	const std::span<const Order> rows = v->orders->GetOrderVector();
	const size_t at = v->cur_real_order_index < rows.size() ? v->cur_real_order_index : 0;
	const bool stands = v->current_order.IsType(OT_LOADING) && IsCallOrder(rows[at]) && rows[at].GetDestination() == v->last_station_visited;
	const size_t first = stands ? at + 1 : at;
	TileIndex from = PeepPlace(v);
	uint tiles = 0;
	for (size_t step = 0; step < rows.size(); step++) {
		const Order &order = rows[(first + step) % rows.size()];
		const Station *st = IsCallOrder(order) ? Station::GetIfValid(order.GetDestination().ToStationID()) : nullptr;
		if (st == nullptr) continue;
		tiles += DistanceManhattan(from, st->xy);
		if (st->index == station) break;
		from = st->xy;
	}
	return _state_ticks + EstimateRideTicks(tiles, v);
}

/** The rows where @p cargo loaded at @p row next gets off. */
static std::vector<const Order *> NextUnloadRows(const OrderList &orders, VehicleOrderID row, CargoType cargo)
{
	const Order &loaded = orders.GetOrderVector()[row];
	std::vector<const Order *> unloads;
	WalkCallsAhead(orders, row, loaded.GetDestination().ToStationID(), cargo, true, [&](const Order &next) {
		if (!IsCallOrder(next) || next.GetCargoUnloadType(cargo) == OrderUnloadType::NoUnload) return true;
		unloads.push_back(&next);
		return false;
	});
	return unloads;
}

bool LineFullLoadHolds(const Vehicle *v, VehicleOrderID row, CargoTypes cargoes)
{
	const Line *line = LineOfVehicle(v);
	/* One with no depot in reach has only its stop to wait at. */
	const bool on_call = line != nullptr ? LineOnCall(*line) : IsFreightOnCall(v) && FreightWaitOf(v) != FreightWaitState::NoDepot;
	if (!on_call) return true;
	if (v->orders == nullptr || row >= v->GetNumOrders()) return false;
	const Order &loading = v->orders->GetOrderVector()[row];
	if (!IsCallOrder(loading)) return false;
	CargoTypes seen{};
	bool feeds = false;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		const CargoType cargo = u->cargo_type;
		if (u->cargo_cap == 0 || !IsFreightCargo(cargo) || !cargoes.Test(cargo) || seen.Test(cargo)) continue;
		seen.Set(cargo);
		if (loading.GetCargoLoadType(cargo) == OrderLoadType::NoLoad) continue;
		for (const Order *unload : NextUnloadRows(*v->orders, row, cargo)) {
			/* A buyer down the line can run low, and then the call has to send a part load. */
			if (unload->GetCargoUnloadType(cargo) != OrderUnloadType::Transfer) return false;
			feeds = true;
		}
	}
	return feeds;
}

/** Whether a row of @p v's orders loads @p cargo at a stop other than @p passed that gives it, freight already there or a producer feeding it. */
static bool HasGivingPickup(const Vehicle *v, CargoType cargo, StationID passed)
{
	if (v->orders == nullptr) return false;
	return std::ranges::any_of(v->orders->GetOrderVector(), [&](const Order &order) {
		const Station *st = IsCallOrder(order) ? Station::GetIfValid(order.GetDestination().ToStationID()) : nullptr;
		return st != nullptr && st->index != passed && StopGivesFreight(st, order, cargo);
	});
}

/** The full load orders at the pickups of @p v, over the cargoes of @p parts loaded there that somebody buys. */
static std::vector<FreightFullLoad> FullLoadsOf(const Vehicle *v, std::span<const LineCallCargo> parts)
{
	std::vector<FreightFullLoad> full_loads;
	for (const Order &order : v->orders->GetOrderVector()) {
		const Station *st = IsCallOrder(order) ? Station::GetIfValid(order.GetDestination().ToStationID()) : nullptr;
		if (st == nullptr) continue;
		FreightFullLoad &found = full_loads.emplace_back();
		found.any = order.GetLoadType() == OrderLoadType::FullLoadAny;
		for (const LineCallCargo &part : parts) {
			if (!part.no_buyer && IsFullLoadFor(order, part.cargo) && StopGivesFreight(st, order, part.cargo)) found.cargoes.Set(part.cargo);
		}
		if (found.cargoes.None()) full_loads.pop_back();
	}
	return full_loads;
}

FreightCall AskFreightCall(const Vehicle *v, StationID passed)
{
	const Line *line = LineOfVehicle(v);
	const auto arrival = [&](StationID station) { return line != nullptr ? CallArrival(*line, v, station) : RoundArrival(v, station); };
	FreightCall call;
	call.whole = line == nullptr;
	const bool yard = VehicleDropsInYard(v);
	for (CargoType cargo : FreightCargoesOf(v)) {
		FreightLap lap(v, cargo, FreightPickups(v, cargo, passed));
		LineCallCargo &part = call.parts.emplace_back();
		part.cargo = cargo;
		part.aboard = lap.Aboard();
		part.full = lap.Full();
		part.waited_day = FreightWaitedDay(v, cargo);
		part.no_buyer = lap.NobodyBuys();
		part.supplied = call.whole && (part.aboard > 0 || HasGivingPickup(v, cargo, passed));
		part.any_door = lap.Draft();
		if (!yard) part.shut = lap.ShutDoors(arrival);
		part.open_doors = part.shut == IT_INVALID ? part.any_door : lap.Draft();
	}
	if (call.whole && v->orders != nullptr) call.full_loads = FullLoadsOf(v, call.parts);
	return call;
}

/** @p units of @p cargo in tenths of a whole unit. */
static uint64_t TenthsOf(CargoType cargo, uint64_t units)
{
	return units * 10 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
}

bool FreightCall::FullLoadDone(const FreightFullLoad &order, FreightDraft LineCallCargo::*doors) const
{
	const auto done = [&](const LineCallCargo &part) { return !order.cargoes.Test(part.cargo) || (part.*doors).Total() >= part.full; };
	if (!order.any) return std::ranges::all_of(this->parts, done);
	return std::ranges::any_of(this->parts, [&](const LineCallCargo &part) { return order.cargoes.Test(part.cargo) && done(part); });
}

bool FreightCall::WholeRuns(FreightDraft LineCallCargo::*doors) const
{
	uint64_t load = 0;
	uint64_t whole = 0;
	bool running_out = false;
	for (const LineCallCargo &part : this->parts) {
		if (part.no_buyer || !part.supplied) continue;
		const FreightDraft &lap = part.*doors;
		load += TenthsOf(part.cargo, lap.Total());
		whole += TenthsOf(part.cargo, part.full);
		running_out |= lap.running_out;
	}
	if (load == 0) return false;
	if (!this->full_loads.empty()) return std::ranges::all_of(this->full_loads, [&](const FreightFullLoad &order) { return this->FullLoadDone(order, doors); });
	if (load * 100 >= whole * WHOLE_LOAD_PERCENT) return true;
	return running_out && load * EARLY_LOAD_PART >= whole;
}

bool FreightCall::Runs(bool let_go) const
{
	if (this->parts.empty()) return true;
	if (this->whole) return this->WholeRuns(&LineCallCargo::open_doors);
	return std::ranges::any_of(this->parts, [let_go](const LineCallCargo &part) { return part.Runs() || (let_go && !part.no_buyer && part.open_doors.Total() > 0); });
}

bool FreightCall::ShutOut() const
{
	if (!this->whole) return std::ranges::any_of(this->parts, &LineCallCargo::ShutOut);
	const bool shut = std::ranges::any_of(this->parts, [](const LineCallCargo &part) { return part.shut != IT_INVALID; });
	return shut && !this->WholeRuns(&LineCallCargo::open_doors) && this->WholeRuns(&LineCallCargo::any_door);
}

FreightFill FreightCall::Fill() const
{
	FreightFill fill;
	const auto add = [&](const LineCallCargo &part, uint64_t loaded, uint64_t needed) {
		fill.loaded += TenthsOf(part.cargo, loaded);
		fill.needed += TenthsOf(part.cargo, needed);
		fill.tenths |= CargoSpec::Get(part.cargo)->ShowsTenths();
	};
	const auto waiting = std::ranges::find_if(this->full_loads, [&](const FreightFullLoad &order) { return !this->FullLoadDone(order, &LineCallCargo::any_door); });
	if (waiting != this->full_loads.end()) {
		auto ordered = this->parts | std::views::filter([&](const LineCallCargo &part) { return waiting->cargoes.Test(part.cargo); });
		if (!waiting->any) {
			for (const LineCallCargo &part : ordered) add(part, std::min(part.any_door.Total(), part.full), part.full);
			return fill;
		}
		/* One full cargo is enough, so the one closest to full shows. */
		const auto fuller = [](const LineCallCargo &a, const LineCallCargo &b) { return static_cast<uint64_t>(a.any_door.Total()) * b.full < static_cast<uint64_t>(b.any_door.Total()) * a.full; };
		const auto closest = std::ranges::max_element(ordered, fuller);
		add(*closest, closest->any_door.Total(), closest->full);
		return fill;
	}
	for (const LineCallCargo &part : this->parts) {
		if (!part.no_buyer && part.supplied) add(part, part.any_door.Total(), part.full);
	}
	fill.needed = CeilDivT<uint64_t>(fill.needed * WHOLE_LOAD_PERCENT, 100);
	return fill;
}

std::string FreightCallText(const FreightCall &call)
{
	std::string text;
	for (const LineCallCargo &part : call.parts) {
		const FreightDraft &lap = part.open_doors;
		text += fmt::format(" {} aboard {} of {} fetch {} of {} full {}{}{}{}{}{}", CargoSpec::Get(part.cargo)->label.AsString(), lap.aboard, part.aboard, lap.fetched, lap.supply, part.full,
				lap.low ? " low" : "", lap.running_out ? " running out" : "", lap.idle_day ? " idle day" : "", part.waited_day ? " waited a day" : "", part.no_buyer ? " no buyer" : "");
	}
	if (!call.whole) return text;
	const FreightFill fill = call.Fill();
	return text + fmt::format(" whole {} of {}{}", fill.loaded, fill.needed, call.full_loads.empty() ? "" : " full load");
}

/** The departure @p v stayed in for on its line. */
static std::optional<StateTicks> StayedInFor(const Line &line, const Vehicle *v)
{
	const LineVehicle *lv = line.FindVehicle(v->index);
	if (lv == nullptr || !lv->stayed_in || !lv->held.IsValid()) return std::nullopt;
	return lv->held.tick;
}

/** Why @p call keeps its vehicle in, or that it no longer does. */
static FreightStay WhyStays(const FreightCall &call, bool let_go)
{
	if (call.Runs(let_go)) return {FreightStayReason::Leaves};
	if (call.ShutOut()) {
		const auto shut = std::ranges::find_if(call.parts, [&](const LineCallCargo &part) { return call.whole ? part.shut != IT_INVALID : part.ShutOut(); });
		return {.reason = FreightStayReason::DoorShut, .taker = shut->shut};
	}

	auto sold = call.parts | std::views::filter([](const LineCallCargo &part) { return !part.no_buyer; });
	if (sold.empty()) return {.reason = FreightStayReason::NoBuyer, .cargo = call.parts.front().cargo};

	const auto no_room = [](const LineCallCargo &part) { return part.aboard - std::min(part.aboard, part.any_door.aboard); };
	const auto held = std::ranges::max_element(sold, {}, no_room);
	if (no_room(*held) > 0) return {.reason = FreightStayReason::HoldsAboard, .cargo = held->cargo, .amount = no_room(*held)};

	if (std::ranges::any_of(sold, [](const LineCallCargo &part) { return part.any_door.Total() > 0; })) {
		if (!call.whole) return {FreightStayReason::SmallLoad};
		const FreightStayReason reason = call.full_loads.empty() ? FreightStayReason::SmallLoad : FreightStayReason::FullLoad;
		return {.reason = reason, .fill = call.Fill()};
	}
	if (std::ranges::any_of(sold, [](const LineCallCargo &part) { return part.any_door.supply > 0; })) return {FreightStayReason::NoRoom};
	if (std::ranges::any_of(sold, [](const LineCallCargo &part) { return part.any_door.claimed; })) return {FreightStayReason::LeftToOther};
	return {FreightStayReason::NoFreight};
}

std::optional<FreightStay> FreightStayOf(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	const std::optional<StateTicks> departure = line != nullptr ? StayedInFor(*line, v) : std::nullopt;
	if (!departure.has_value() && FreightWaitOf(v) != FreightWaitState::InDepot) return std::nullopt;
	const FreightCall call = AskFreightCall(v);
	if (call.parts.empty()) return std::nullopt;
	FreightStay stay = WhyStays(call, line != nullptr && line->FindVehicle(v->index)->let_go);
	stay.departure = departure;
	return stay;
}
