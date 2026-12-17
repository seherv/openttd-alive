/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_freight_wait.cpp The wait in a depot of freight vehicles without a line (DESIGN.md Freight waits off a line). */

#include "../stdafx.h"
#include "peep_freight_wait.h"
#include "peep.h"
#include "peep_freight_book.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_world.h"
/* Before checksum_func.hpp, whose inline functions read _networking. */
#include "../network/network.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../core/checksum_func.hpp"
#include "../date_func.h"
#include "../debug.h"
#include "../economy_func.h"
#include "../industry.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../order_func.h"
#include "../station_base.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../window_func.h"
#include "../widgets/vehicle_widget.h"

#include <algorithm>
#include <array>

#include "../safeguards.h"

/** A vehicle in a depot asks its call once in this many ticks, 10 peep minutes. */
static constexpr uint WAIT_ASK_TICKS = 10 * PEEP_TICKS_PER_MINUTE;
/** A depot this near is in reach of any stop, one further off only within half the lap of the vehicle's orders. */
static constexpr uint WAIT_DEPOT_TILES = 64;

static FreightWaits &Waits()
{
	return _peep_world.freight_waits;
}

/** The station row @p row of @p v calls at, or nullptr. */
static const Station *CallAt(const Order &row)
{
	return IsCallOrder(row) ? Station::GetIfValid(row.GetDestination().ToStationID()) : nullptr;
}

/** Whether the orders of @p v call at two stations or more. */
static bool HasRound(const Vehicle *v)
{
	if (v->orders == nullptr) return false;
	const Station *first = nullptr;
	for (const Order &order : v->orders->GetOrderVector()) {
		const Station *st = CallAt(order);
		if (st == nullptr || st == first) continue;
		if (first != nullptr) return true;
		first = st;
	}
	return false;
}

bool IsFreightOnCall(const Vehicle *v)
{
	if (!v->IsPrimaryVehicle() || v->IsCompanyVan() || !Company::IsValidID(v->owner) || !HasRound(v)) return false;
	if (v->vehicle_flags.Test(VehicleFlag::ScheduledDispatch) || LineOfVehicle(v) != nullptr) return false;
	const CargoType main = LineVehicleMainCargo(v);
	if (main == INVALID_CARGO || !IsFreightCargo(main)) return false;
	/* One that changes its cargo on the way has no lap of one freight to ask about. */
	return std::ranges::none_of(v->orders->GetOrderVector(), &Order::IsRefit);
}

std::optional<FreightWaitState> FreightWaitOf(const Vehicle *v)
{
	const auto found = Waits().find(v->index);
	return found != Waits().end() ? std::make_optional(found->second.state) : std::nullopt;
}

std::optional<FreightWaitState> EndFreightWait(VehicleID vehicle)
{
	const auto found = Waits().find(vehicle);
	if (found == Waits().end()) return std::nullopt;
	const FreightWaitState state = found->second.state;
	Waits().erase(found);
	return state;
}

bool VehicleWaitsInDepot(const Vehicle *v)
{
	return LineVehicleWaitsInDepot(v) || FreightWaitOf(v) == FreightWaitState::InDepot;
}

void KeepWaitingLinks(Vehicle *v)
{
	RefreshLinksAtFullCapacity(v);
}

/** Repaint the status and orders windows of @p v, which show its wait. */
static void RepaintWait(const Vehicle *v)
{
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
	SetWindowDirty(WindowClass::VehicleOrders, v->index);
}

static void SetState(const Vehicle *v, FreightWaitState state)
{
	Waits()[v->index] = {state, _scaled_tick_counter};
	RepaintWait(v);
}

/**
 * Whether @p v, done at its stop, ends a round there: it sets freight down, and the way ahead comes to a pickup before
 * any stop with room for what is still aboard, or to neither. Where freight only changes vehicles, a load for a taker
 * of its own is still on its way, whatever it picks up before.
 */
static bool EndsRound(const Vehicle *v)
{
	const std::span<const Order> rows = v->orders->GetOrderVector();
	const Station *here = Station::GetIfValid(v->last_station_visited);
	if (here == nullptr || v->cur_implicit_order_index >= rows.size()) return false;
	const VehicleOrderID at = v->cur_implicit_order_index;
	const std::vector<CargoType> cargoes = FreightCargoesOf(v);
	if (CallAt(rows[at]) != here) return false;

	std::vector<FreightLap> laps;
	for (CargoType cargo : cargoes) laps.emplace_back(v, cargo, std::span<const StationID>{});
	FreightSetDown set_down = FreightSetDown::None;
	for (const FreightLap &lap : laps) set_down = std::max(set_down, lap.SetDownAt(here, rows[at]));
	/* With nobody to take any of its freight every stop is as good an end. */
	if (set_down == FreightSetDown::None && !std::ranges::all_of(laps, &FreightLap::NobodyBuys)) return false;

	std::vector<FreightDraft> drafts;
	for (const FreightLap &lap : laps) drafts.push_back(lap.Draft());
	const auto is_in = [&](std::vector<StationID> FreightDraft::*stops, StationID station) {
		return std::ranges::any_of(drafts, [&](const FreightDraft &draft) { return std::ranges::find(draft.*stops, station) != (draft.*stops).end(); });
	};
	bool pickup_ahead = false;
	const VehicleOrderID count = static_cast<VehicleOrderID>(rows.size());
	std::vector<bool> seen(count, false);
	for (VehicleOrderID row = (at + 1) % count; !seen[row];) {
		seen[row] = true;
		const Order &order = rows[row];
		const VehicleOrderID jump = order.IsType(OT_CONDITIONAL) ? ProcessConditionalOrder(&order, v, PCO_DRY_RUN) : INVALID_VEH_ORDER_ID;
		row = jump < count ? jump : (row + 1) % count;
		const Station *st = CallAt(order);
		if (st == nullptr || st == here) continue;
		if (is_in(&FreightDraft::drop_stops, st->index) || (!pickup_ahead && is_in(&FreightDraft::hubs, st->index))) return false;
		pickup_ahead |= std::ranges::any_of(cargoes, [&](CargoType cargo) { return StopGivesFreight(st, order, cargo); });
		if (pickup_ahead && set_down != FreightSetDown::GoesOn) return true;
	}
	return true;
}

/** The tiles of one lap of the orders of @p v, in straight lines. */
static uint LapTiles(const Vehicle *v)
{
	std::vector<TileIndex> stops;
	for (const Order &order : v->orders->GetOrderVector()) {
		if (const Station *st = CallAt(order); st != nullptr) stops.push_back(st->xy);
	}
	uint tiles = 0;
	for (size_t i = 0; i < stops.size(); i++) tiles += DistanceManhattan(stops[i], stops[(i + 1) % stops.size()]);
	return tiles;
}

/** The depot @p v will wait in, when one is in reach. */
static std::optional<TileIndex> WaitDepot(const Vehicle *v)
{
	const ClosestDepot depot = IdleDepot(v);
	if (!depot.found || DistanceManhattan(PeepPlace(v), depot.location) > std::max(WAIT_DEPOT_TILES, LapTiles(v) / 2)) return std::nullopt;
	return depot.location;
}

bool FreightHoldForDepot(Vehicle *v)
{
	if (!IsFreightOnCall(v)) return false;
	const auto wait = Waits().find(v->index);
	if (wait != Waits().end() && wait->second.state == FreightWaitState::Leaving) return true;
	if (!EndsRound(v)) return false;

	const StationID here = v->last_station_visited;
	const FreightCall call = AskFreightCall(v, here);
	const bool runs = call.Runs(false);
	Debug(misc, 3, "wait,vehicle {} asks at stop {} at {}: {},{}", v->index, here, DebugClock(_state_ticks), runs ? "runs" : "stays", FreightCallText(call));
	if (runs) {
		Waits().erase(v->index);
		PlanFreightRun(v, here);
		return false;
	}
	/* A depot the search finds but the send cannot use will ask again every tick. */
	const bool just_failed = wait != Waits().end() && wait->second.state == FreightWaitState::NoDepot && _scaled_tick_counter - wait->second.since < WAIT_ASK_TICKS;
	if (just_failed || !WaitDepot(v).has_value()) {
		if (!just_failed) SetState(v, FreightWaitState::NoDepot);
		PlanFreightRun(v, here);
		return false;
	}
	/* The tick sends it, since a train sent from inside its controller can reverse mid-move. */
	SetState(v, FreightWaitState::Leaving);
	UpdateFreightPlans(v);
	return true;
}

/** Send @p v to wait in a depot, past the stop it stands at. @return Whether it is on its way. */
static bool SendToWait(Vehicle *v)
{
	const Order *row = v->GetOrder(v->cur_implicit_order_index);
	const bool done_here = v->current_order.IsType(OT_LOADING) && row != nullptr && (row->IsType(OT_IMPLICIT) || row->IsType(OT_GOTO_STATION)) && row->GetDestination() == v->last_station_visited;
	if (!SendToIdleDepot(v)) return false;
	if (done_here) {
		v->IncrementImplicitOrderIndex();
		v->cur_timetable_order_index = INVALID_VEH_ORDER_ID;
	}
	SetState(v, FreightWaitState::ToDepot);
	Debug(misc, 3, "wait,vehicle {} sent to its depot {} {} at {}", v->index, TileX(v->dest_tile), TileY(v->dest_tile), DebugClock(_state_ticks));
	return true;
}

bool OnFreightWaitEnterDepot(Vehicle *v)
{
	if (FreightWaitOf(v) != FreightWaitState::ToDepot || !IsFreightOnCall(v)) return false;
	/* The owner's stop or sale order, given the tick it arrives, wins over the wait. */
	if ((v->current_order.GetDepotActionType() & (ODATFB_HALT | ODATFB_SELL)) != 0) return false;
	SetState(v, FreightWaitState::InDepot);
	/* The stop before the depot and the one after are not neighbours on a run, so no link joins them. */
	v->last_loading_station = StationID::Invalid();
	v->vehicle_flags.Reset(VehicleFlag::LastLoadStationSeparate);
	Debug(misc, 3, "wait,vehicle {} reached its depot {} {} at {}", v->index, TileX(v->tile), TileY(v->tile), DebugClock(_state_ticks));
	return true;
}

void OnFreightWaitStarted(const Vehicle *v)
{
	Waits().erase(v->index);
	if (LineOfVehicle(v) == nullptr) PlanFreightRun(v);
}

void OnWaitingVehicleStopped(const Vehicle *v)
{
	Waits().erase(v->index);
	/* The line's tick lets its departure go. */
	if (Line *line = LineOfVehicle(v); line != nullptr) line->FindVehicle(v->index)->idle = LineIdle::None;
	UpdateFreightPlans(v);
}

void OnFreightWaitReplaced(VehicleID from, VehicleID to)
{
	const auto found = Waits().find(from);
	if (found == Waits().end()) return;
	const FreightWait wait = found->second;
	Waits().erase(found);
	Waits()[to] = wait;
}

void OnFreightWaitDeleted(VehicleID vehicle)
{
	Waits().erase(vehicle);
}

/** Move @p v, just started, on past the stops where @p call has nothing for it, up to a conditional order, which picks its own way. */
static void SkipIdleStops(Vehicle *v, const FreightCall &call)
{
	const auto is_busy = [&](StationID station) {
		return std::ranges::any_of(call.parts, [&](const LineCallCargo &part) {
			const FreightDraft &lap = part.any_door;
			const auto is_in = [&](const std::vector<StationID> &stops) { return std::ranges::find(stops, station) != stops.end(); };
			return is_in(lap.stops) || (lap.aboard > 0 && (is_in(lap.drop_stops) || is_in(lap.hubs)));
		});
	};
	const std::span<const Order> rows = v->orders->GetOrderVector();
	const uint count = static_cast<uint>(rows.size());
	const uint first = v->cur_real_order_index < count ? v->cur_real_order_index : 0;
	uint skip_to = first;
	for (uint step = 0; step < count; step++) {
		const uint row = (first + step) % count;
		if (rows[row].IsType(OT_CONDITIONAL)) break;
		const Station *st = CallAt(rows[row]);
		if (st == nullptr) continue;
		if (is_busy(st->index)) break;
		skip_to = (row + 1) % count;
	}
	if (skip_to != first) Command<Commands::SkipToOrder>::Do(DoCommandFlag::Execute, v->index, static_cast<VehicleOrderID>(skip_to));
}

/** Ask the call of @p v, waiting in a depot, and start it when it runs. */
static void AskInDepot(Vehicle *v)
{
	const FreightCall call = AskFreightCall(v);
	RepaintWait(v);
	if (!call.Runs(false)) {
		KeepWaitingLinks(v);
		return;
	}
	const CommandCost started = Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
	if (started.Succeeded()) {
		SkipIdleStops(v, call);
	} else {
		OnFreightStartRefused(v);
	}
	Debug(misc, 3, "wait,vehicle {} {} at {}:{}", v->index, started.Failed() ? "cannot start from its depot" : "starts from its depot", DebugClock(_state_ticks), FreightCallText(call));
}

/** Its depot fell out of reach after the send, and it parks only there, so @p v takes another one or drives on. */
static void LeaveLostDepot(Vehicle *v)
{
	const TileIndex lost = v->dest_tile;
	Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, DepotCommandFlags{DepotCommandFlag::Cancel}, INVALID_TILE);
	/* The same depot again means the search finds a way the vehicle's own path does not, which will only get it lost again. */
	const std::optional<TileIndex> depot = WaitDepot(v);
	if (depot.has_value() && *depot != lost && SendToWait(v)) return;
	SetState(v, FreightWaitState::NoDepot);
	PlanFreightRun(v);
}

/** Take @p v one tick on with its wait in state @p state. */
static void TickWait(Vehicle *v, FreightWaitState state)
{
	AutoRestoreBackup cur_company(_current_company, v->owner);
	const bool stopped = v->vehstatus.Test(VehState::Stopped);
	if (state == FreightWaitState::InDepot) {
		if (!stopped || !v->IsChainInDepot() || LineOfVehicle(v) != nullptr) {
			Waits().erase(v->index);
		} else if (IsFreightOnCall(v)) {
			AskInDepot(v);
		} else if (HasRound(v) && LineVehicleMainCargo(v) != INVALID_CARGO) {
			/* Its owner gave it a timetable or another cargo, so it runs by its orders alone. One with its orders half made or no wagons stays. */
			Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
		}
		return;
	}
	if (!IsFreightOnCall(v)) {
		Waits().erase(v->index);
		return;
	}
	if (state == FreightWaitState::NoDepot) return;

	const bool to_depot = v->current_order.IsType(OT_GOTO_DEPOT);
	const bool halting = to_depot && (v->current_order.GetDepotActionType() & ODATFB_HALT) != 0;
	const bool on_its_way = state == FreightWaitState::ToDepot ? to_depot : v->current_order.IsType(OT_LOADING);
	if (stopped || halting || !on_its_way) {
		/* Its owner stopped it, sent it to stop in a depot or moved it on. */
		Waits().erase(v->index);
		UpdateFreightPlans(v);
	} else if (state == FreightWaitState::Leaving) {
		if (!SendToWait(v)) SetState(v, FreightWaitState::NoDepot);
	} else if (v->vehicle_flags.Test(VehicleFlag::PathfinderLost)) {
		LeaveLostDepot(v);
	}
}

void OnTick_FreightWaits()
{
	/* Starting or sending a vehicle changes the waits, so the ones due this tick are picked first. */
	std::vector<std::pair<VehicleID, FreightWaitState>> due;
	uint64_t digest = Waits().size();
	for (auto it = Waits().begin(); it != Waits().end();) {
		const auto &[vehicle, wait] = *it;
		const Vehicle *v = Vehicle::GetIfValid(vehicle);
		if (v == nullptr || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed)) {
			it = Waits().erase(it);
			continue;
		}
		digest = MixDigest(MixDigest(digest, vehicle.base()), wait.since * to_underlying(FreightWaitState::End) + to_underlying(wait.state));
		const bool asks = wait.state == FreightWaitState::InDepot || wait.state == FreightWaitState::NoDepot;
		if (!asks || (_scaled_tick_counter + vehicle.base()) % WAIT_ASK_TICKS == 0) due.emplace_back(vehicle, wait.state);
		++it;
	}
	UpdateStateChecksum(digest);
	for (const auto &[vehicle, state] : due) TickWait(Vehicle::Get(vehicle), state);
}

std::vector<std::string> FreightWaitBreaks()
{
	std::vector<std::string> breaks;
	for (const auto &[vehicle, wait] : Waits()) {
		const Vehicle *v = Vehicle::GetIfValid(vehicle);
		if (v == nullptr || !v->IsPrimaryVehicle()) {
			breaks.push_back(fmt::format("wait of vehicle {}, which is gone", vehicle));
			continue;
		}
		if (LineOfVehicle(v) != nullptr) breaks.push_back(fmt::format("wait of vehicle {}, which is on a line", vehicle));
		if (wait.state == FreightWaitState::InDepot && !v->IsStoppedInDepot()) breaks.push_back(fmt::format("vehicle {} waits in a depot but is not stopped in one", vehicle));
	}
	return breaks;
}
