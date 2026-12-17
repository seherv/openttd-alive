/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_console.cpp The hidden peeps_line test command: builds and inspects lines through the real line commands. */

#include "../stdafx.h"
#include "peep_console.h"
#include "peep_freight_wait.h"
#include "peep_line.h"
#include "peep_line_badge.h"
#include "peep_line_gui.h"
#include "peep_line_list_gui.h"
#include "peep_line_board.h"
#include "peep_line_cmd.h"
#include "peep_line_day.h"
#include "peep_line_name.h"
#include "peep_line_service.h"
#include "peep_loading.h"
#include "peep.h"
#include "../command_func.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../ai/ai.hpp"
#include "../autoreplace_cmd.h"
#include "../core/backup_type.hpp"
#include "../date_func.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../group.h"
#include "../group_cmd.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../network/network_type.h"
#include "../news_gui.h"
#include "../news_type.h"
#include "../palette_func.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../order_serialisation.h"
#include "../rail_cmd.h"
#include "../rail_map.h"
#include "../road_cmd.h"
#include "../roadveh.h"
#include "../schdispatch.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../strings_func.h"
#include "../timetable.h"
#include "../timetable_cmd.h"
#include "../town.h"
#include "../town_cmd.h"
#include "../train.h"
#include "../train_cmd.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../waypoint_base.h"
#include "../vehicle_func.h"
#include "../vehiclelist.h"
#include "../gui.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/order_widget.h"
#include "../widgets/toolbar_widget.h"
#include "../widgets/vehicle_widget.h"
#include "../3rdparty/fmt/ranges.h"

#include <cmath>

#include "table/strings.h"

#include <map>
#include <set>

#include "../safeguards.h"

/** Lets a company lay @p rail for one test action, since new games sell no plain rail but old saves still run on it. */
struct LineGrantRailType {
	AutoRestoreBackup<RailTypes> avail;

	LineGrantRailType(CompanyID company, RailType rail) : avail(Company::Get(company)->avail_railtypes, Company::Get(company)->avail_railtypes | RailTypes{rail}) {}
};

/** A peep clock time given as HH:MM, or nothing. */
static std::optional<uint16_t> ParseClock(std::string_view arg)
{
	const size_t colon = arg.find(':');
	if (colon == std::string_view::npos) return std::nullopt;
	const std::optional<uint> hours = ParseArg<uint>(arg.substr(0, colon));
	const std::optional<uint> minutes = ParseArg<uint>(arg.substr(colon + 1));
	if (!hours.has_value() || !minutes.has_value() || *hours >= 24 || *minutes >= 60) return std::nullopt;
	return static_cast<uint16_t>(*hours * 60 + *minutes);
}

/** A state tick as peep day and HH:MM. */
static std::string TickText(StateTicks tick)
{
	if (tick == INVALID_STATE_TICKS) return "-";
	const int64_t peep = (tick - PeepClockStateTicksDelta()).base();
	const int64_t day = DivTowardsNegativeInf<int64_t>(peep, PEEP_TICKS_PER_DAY);
	const int64_t into = peep - day * PEEP_TICKS_PER_DAY;
	return fmt::format("d{} {}", day, LineClockText(static_cast<uint>(into / PEEP_TICKS_PER_MINUTE)));
}

/** Prints a refusal and returns false when @p ret failed. */
static bool Report(std::string_view what, const CommandCost &ret)
{
	if (ret.Succeeded()) return true;
	IConsolePrint(CC_ERROR, "line,{} failed: {}", what, ErrorText(ret));
	return false;
}

static Line *LineArgument(std::string_view arg)
{
	const std::optional<uint> number = ParseArg<uint>(arg);
	return number.has_value() ? Line::GetIfValid(*number) : nullptr;
}

static std::string_view IdleName(LineIdle idle)
{
	static constexpr std::string_view NAMES[] = {"running", "unloading for depot", "leaving for depot", "to depot", "in depot", "empty run"};
	static_assert(std::size(NAMES) == to_underlying(LineIdle::End));
	return NAMES[to_underlying(idle)];
}

static std::string StationText(StationID station)
{
	if (!Station::IsValidID(station)) return fmt::format("{}?", station);
	return fmt::format("{} {}", station, GetString(STR_STATION_NAME, station));
}

/** The line's shape as the console names it. */
static std::string_view ShapeText(const Line &line)
{
	if (line.shape == LineShape::ThereAndBack) return "there and back";
	if (!line.both_ways) return "loop";
	return line.RunsBothWays() ? "loop both ways" : "loop both ways asleep";
}

/** Each way of a loop both ways with its name, as the GUI shows it. */
static std::string WayNamesText(const Line &line)
{
	static constexpr std::string_view TURNS[] = {"no turn", "clockwise", "anticlockwise"};
	std::string text;
	for (uint8_t way = 0; way < 2; way++) {
		const LineWayName name = LineWayNameOf(line, way);
		text += fmt::format(",way {} {} via {}", way, TURNS[to_underlying(name.turn)], StationText(name.via));
	}
	return text;
}

static constexpr std::string_view DAY_KINDS[] = {"weekdays", "weekend", "festival", "all"};

/** How many times brighter @p a is than @p b, as WCAG counts it. */
static double ColourContrast(Colour a, Colour b)
{
	const auto brightness = [](Colour colour) {
		const auto linear = [](uint8_t value) {
			const double part = value / 255.0;
			return part <= 0.04045 ? part / 12.92 : std::pow((part + 0.055) / 1.055, 2.4);
		};
		return 0.2126 * linear(colour.r) + 0.7152 * linear(colour.g) + 0.0722 * linear(colour.b) + 0.05;
	};
	const auto [low, high] = std::minmax({brightness(a), brightness(b)});
	return high / low;
}

/** The three grounds each company colour gives, with the contrast of the hours' gray and of white text on each. */
static void PrintPeriodGrounds()
{
	const Colour white = _cur_palette.palette[PC_WHITE.p];
	const Colour gray = _cur_palette.palette[GREY_SCALE(12).p];
	for (uint8_t c = 0; c < to_underlying(Colours::End); c++) {
		std::string text;
		for (uint8_t p = 0; p < LINE_PERIODS; p++) {
			const Colour ground = LinePeriodColour(static_cast<Colours>(c), static_cast<LinePeriod>(p));
			text += fmt::format(",{:02x}{:02x}{:02x} white {:.1f} gray {:.1f}", ground.r, ground.g, ground.b, ColourContrast(white, ground), ColourContrast(gray, ground));
		}
		IConsolePrint(CC_INFO, "grounds,{}{}", c, text);
	}
}

/** @p runs from each terminus of @p line on the clock, with `!` behind one no vehicle takes and `x` behind one with no driver. */
static std::string RunsText(const Line &line, const LineRuns &runs, uint16_t open)
{
	static constexpr std::string_view MARKS[] = {"", "!", "x"};
	std::string text;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		text += fmt::format(",from {}:", t);
		for (size_t i = 0; i < runs.minutes[t].size(); i++) {
			text += fmt::format(" {}{}", LineClockText(static_cast<uint16_t>((open + runs.minutes[t][i]) % LINE_DAY_MINUTES)), MARKS[to_underlying(runs.marks[t][i])]);
		}
	}
	return text;
}

/** Print who got on @p line by way and hour, as counted and as the records have it in tenths. */
static void PrintLineRiders(const Line &line)
{
	const auto print = [&](std::string_view label, const std::array<std::array<uint32_t, 24>, 2> &riders, uint32_t seen, std::string_view rest) {
		std::string ways;
		for (uint8_t way = 0; way < line.Termini(); way++) ways += fmt::format(",from {}: {}", way, fmt::join(riders[way], " "));
		IConsolePrint(CC_INFO, "riders,{},{},seen {:x}{}{}", line.index, label, seen, rest, ways);
	};
	for (const auto &[label, day] : {std::pair<std::string_view, const LineServiceDay &>{"today", line.today}, {"yesterday", line.yesterday}}) {
		if (day.number == LINE_NO_DAY) continue;
		const LineRiderCount &count = day.count;
		print(label, count.riders, count.seen, fmt::format(",aboard {}/{} of {}/{}{}", count.aboard[0], count.aboard[1], count.boarded[0], count.boarded[1], day.closed ? " closed" : ""));
	}
	print("early", line.early.riders, line.early.seen, "");
	for (size_t i = 0; i < LINE_PLANS; i++) {
		const LineRiderRecord &record = line.records[i];
		if (record.seen != 0) print(fmt::format("usual {}", DAY_KINDS[i]), record.tenths, record.seen, fmt::format(",aboard {}%/{}%", record.aboard[0], record.aboard[1]));
	}
}

/** Print the plans of @p line, what they are made for, the days it runs them on and the kinds of the next ones. */
static void PrintLineDays(const Line &line)
{
	static constexpr std::string_view MODES[] = {"fleet", "headway", "times"};
	static constexpr char PERIODS[] = {'P', 'o', '.'};
	for (size_t i = 0; i < LINE_PLANS; i++) {
		const LinePlan &plan = line.plans[i];
		std::string hours;
		for (const LinePeriod period : plan.hours) hours += PERIODS[to_underlying(period)];
		std::string text = fmt::format("line,{},plan {},{}{},{}-{},hours {} hand {:x},every {}/{}/{} hand {:x} runs {}/{}/{},takes {} by period {}/{}/{} max {}", line.index, DAY_KINDS[i], MODES[to_underlying(LinePlanMode(plan))],
				plan.mirror ? " mirror" : "", LineClockText(plan.open), LineClockText(plan.close), hours, plan.hours_by_hand, plan.every[0], plan.every[1], plan.every[2], plan.every_by_hand, plan.fitted[0], plan.fitted[1], plan.fitted[2],
				plan.vehicles, plan.takes[0], plan.takes[1], plan.takes[2], plan.every_vehicle);
		IConsolePrint(CC_INFO, "{}{}", text, RunsText(line, plan.runs, plan.open));
	}
	const LineMadeFor &made = line.made_for;
	std::string ahead;
	for (const LineDays days : line.ahead) ahead += fmt::format(" {}", DAY_KINDS[to_underlying(days)]);
	IConsolePrint(CC_INFO, "line,{},made for,legs {}/{},fleet {}/{},running {}/{},freight {},ahead{}", line.index, made.legs[0], made.legs[1], made.fleet[0], made.fleet[1], made.running[0], made.running[1],
			line.freight ? 1 : 0, ahead);
	for (const auto &[label, day] : {std::pair<std::string_view, const LineServiceDay &>{"today", line.today}, {"yesterday", line.yesterday}}) {
		if (day.number == LINE_NO_DAY) {
			IConsolePrint(CC_INFO, "line,{},{} none", line.index, label);
			continue;
		}
		IConsolePrint(CC_INFO, "line,{},{},day {} {},opens {} for {}min{}", line.index, label, day.number, DAY_KINDS[to_underlying(day.kind)], LineClockText(day.open), day.minutes, RunsText(line, day.runs, day.open));
	}
	PrintLineRiders(line);
	for (size_t i = 0; i < LINE_PLANS; i++) {
		if (LineEditWaits(line, static_cast<LineDays>(i))) IConsolePrint(CC_INFO, "line,{},edit of plan {} waits", line.index, i);
	}
	if (line.today.number == LINE_NO_DAY) return;
	for (int64_t day = line.today.number - 1; day <= line.today.number + static_cast<int64_t>(LINE_DAYS_AHEAD); day++) {
		const LineDayView view = TimetableOfDay(line, day);
		std::string ends;
		for (uint8_t t = 0; t < line.Termini(); t++) {
			const std::vector<uint16_t> &minutes = view.runs->minutes[t];
			ends += fmt::format(",from {} {} of {}", t, view.kept[t], minutes.size());
			if (view.kept[t] > 0) ends += fmt::format(" to {}", TickText(view.opens + static_cast<Ticks>(minutes[view.kept[t] - 1] * PEEP_TICKS_PER_MINUTE)));
		}
		IConsolePrint(CC_INFO, "lineday,{},{} {},opens {}{}", line.index, day, DAY_KINDS[to_underlying(LineKindOf(line, day))], TickText(view.opens), ends);
	}
}

static void PrintLine(const Line &line)
{
	const Group *g = Group::Get(line.group);
	std::string stops;
	for (StationID station : line.stops) stops += fmt::format("{}[{}]", stops.empty() ? "" : " > ", StationText(station));
	const std::optional<uint> needed = LineVehiclesNeeded(line);
	std::string legs;
	std::string waits;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		const std::optional<Ticks> leg = LineLegTicks(line, t);
		legs += fmt::format(" {}{}", leg.has_value() ? fmt::format("{}min", *leg / PEEP_TICKS_PER_MINUTE) : "-", line.leg_ticks[t] > 0 ? "" : "(est)");
		std::string leg_waits;
		for (Ticks wait : line.wait_ticks[t]) leg_waits += fmt::format("{}{}", leg_waits.empty() ? "" : "/", wait / PEEP_TICKS_PER_MINUTE);
		waits += fmt::format(" {}min", leg_waits);
	}
	IConsolePrint(CC_INFO, "line,{},group {} number {},company {},{},stops {},vehicles {},needs {},legs{},track waits{},code {}{}", line.index, g->index, g->number,
			line.GetOwner() + 1, ShapeText(line), stops, line.vehicles.size(), needed.has_value() ? fmt::format("{}", *needed) : "-", legs,
			waits, LineCodeText(line), line.orders_stale ? ",orders edited" : "");
	if (line.RunsBothWays()) IConsolePrint(CC_INFO, "line,{},ways{}", line.index, WayNamesText(line));
	PrintLineDays(line);
	for (const LineVehicle &lv : line.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v == nullptr) continue;
		const bool in_depot = v->IsChainInDepot();
		const std::string blocked = v->type == VehicleType::Road ? fmt::format(",blocked {}", RoadVehicle::From(v)->blocked_ctr) : "";
		const bool calling = v->current_order.IsType(OT_GOTO_STATION) || v->current_order.IsAnyLoadingType();
		std::string calls;
		if (calling && v->current_order.GetUnloadType() != OrderUnloadType::UnloadIfPossible) calls += fmt::format(",unload {}", to_underlying(v->current_order.GetUnloadType()));
		if (calling && v->current_order.IsWaitTimetabled()) calls += fmt::format(",wait {}", v->current_order.GetWaitTime());
		IConsolePrint(CC_INFO, "linev,{},{} unit {} no {},{},way {},held {}@{},departed {}@{},order {} of {} type {},{},speed {}{}{}{}{}", line.index, v->index, v->unitnumber, lv.number, IdleName(lv.idle),
				LineVehicleWay(line, v),
				lv.held.IsValid() ? fmt::format("{}", lv.held.terminus) : "-", TickText(lv.held.tick), lv.departed.IsValid() ? fmt::format("{}", lv.departed.terminus) : "-",
				TickText(lv.departed.tick), v->cur_real_order_index, v->GetNumOrders(), v->current_order.GetType(), fmt::format("{} {} {}", in_depot ? "in depot" : "at", TileX(v->tile), TileY(v->tile)), v->GetDisplaySpeed(), blocked,
				v->vehstatus.Test(VehState::Stopped) ? ",stopped" : "", lv.depot_leave != INVALID_STATE_TICKS ? fmt::format(",leaves depot {}", TickText(lv.depot_leave)) : "", calls);
	}
}

/** Each departure in the last @p hours and the vehicle that took it, so a missed one shows. */
static void PrintCover(const Line &line, uint hours)
{
	const StateTicks to = _state_ticks - LINE_LATE_TICKS;
	const StateTicks from = to - static_cast<int64_t>(hours) * 60 * PEEP_TICKS_PER_MINUTE;
	uint covered = 0;
	uint stayed_in = 0;
	uint missed = 0;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		for (const LineDeparture &departure : LineDepartures(line, t, from, to)) {
			auto it = std::ranges::find(line.taken, departure, &LineTaken::departure);
			if (it == line.taken.end()) {
				missed++;
				IConsolePrint(CC_INFO, "cover,{},{},{},missed", line.index, t, TickText(departure.tick));
				continue;
			}
			if (it->stayed_in) {
				stayed_in++;
				IConsolePrint(CC_INFO, "cover,{},{},{},vehicle {},stayed in", line.index, t, TickText(departure.tick), it->vehicle);
				continue;
			}
			covered++;
			IConsolePrint(CC_INFO, "cover,{},{},{},vehicle {},left {} late {}min,riders {},load {}kg", line.index, t, TickText(departure.tick), it->vehicle, TickText(it->left),
					(it->left - departure.tick).base() / PEEP_TICKS_PER_MINUTE, it->riders, it->load);
		}
	}
	IConsolePrint(CC_INFO, "cover,{},covered {},stayed in {},missed {}", line.index, covered, stayed_in, missed);
}

/** Where @p v, without a line, is on its wait, in words. */
static std::string_view WaitStateName(const Vehicle *v)
{
	static constexpr std::array<std::string_view, to_underlying(FreightWaitState::End)> NAMES{"leaving its stop", "on its way to a depot", "in its depot", "no depot in reach"};
	const std::optional<FreightWaitState> state = FreightWaitOf(v);
	return state.has_value() ? NAMES[to_underlying(*state)] : "running";
}

/** The freight aboard @p v, by the stops it was loaded at and is bound for. */
static void PrintFreightAboard(const Vehicle *v)
{
	std::map<std::tuple<CargoType, StationID, StationID>, uint> batches;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (!IsCargoInClass(u->cargo_type, CargoClass::Passengers) && u->cargo_cap > 0) {
			for (const CargoPacket *cp : *u->cargo.Packets()) batches[{u->cargo_type, cp->GetFirstStation(), cp->GetDestination()}] += cp->Count();
		}
	}
	for (const auto &[batch, units] : batches) {
		const auto &[cargo, from, to] = batch;
		const std::string bound = to != StationID::Invalid() ? fmt::format("{}", to) : "any stop";
		IConsolePrint(CC_INFO, "aboard,{},{} {},from {} to {}", v->index, units, CargoSpec::Get(cargo)->label.AsString(), from, bound);
	}
}

/** The call @p v would ask now, each cargo's parts and the verdict (DESIGN.md Freight departures on call, Freight waits off a line). */
static void PrintCall(const Vehicle *v)
{
	const Line *line = LineOfVehicle(v);
	const LineVehicle *lv = line != nullptr ? line->FindVehicle(v->index) : nullptr;
	const bool on_call = lv != nullptr ? LineOnCall(*line) : IsFreightOnCall(v);
	const FreightCall call = AskFreightCall(v);
	for (const LineCallCargo &part : call.parts) {
		const FreightDraft &lap = part.open_doors;
		const std::string shut = part.shut != IT_INVALID ? fmt::format(",shut type {}", part.shut) : std::string{};
		/* Without a line no cargo runs alone, so each says only whether its space counts in the whole vehicle. */
		const std::string_view part_verdict = call.whole ? (part.no_buyer || !part.supplied ? "not counted" : "counted") : part.Runs() ? "runs" : part.ShutOut() ? "stays for a shut door" : "stays";
		IConsolePrint(CC_INFO, "call,{},cargo {},aboard {} of {},fetch {} of {},full {},low {},running out {},idle day {},waited a day {}{},{}", v->index,
				CargoSpec::Get(part.cargo)->label.AsString(), lap.aboard, part.aboard, lap.fetched, lap.supply, part.full,
				lap.low ? "yes" : "no", lap.running_out ? "yes" : "no", lap.idle_day ? "yes" : "no", part.waited_day ? "yes" : "no", shut, part_verdict);
	}
	for (const std::string &plan : FreightPlanLines(v)) IConsolePrint(CC_INFO, "plan,{},{}", v->index, plan);
	PrintFreightAboard(v);
	const bool runs = call.Runs(lv != nullptr && lv->let_go);
	const std::string_view verdict = !on_call ? "not on call" : runs ? "runs" : call.ShutOut() ? "stays in for a shut door" : "stays in";
	if (lv != nullptr) {
		IConsolePrint(CC_INFO, "call,{},line {},{},stayed in {},load {}kg", v->index, line->index, verdict, lv->stayed_in ? "yes" : "no", lv->load);
	} else {
		const FreightFill fill = call.Fill();
		IConsolePrint(CC_INFO, "call,{},no line,{},{},whole {} of {} tenths,{}", v->index, verdict, WaitStateName(v), fill.loaded, fill.needed, call.full_loads.empty() ? "share rule" : "full load");
	}
	for (VehicleOrderID row = 0; row < v->GetNumOrders(); row++) {
		const Order *order = v->GetOrder(row);
		if (!order->IsType(OT_GOTO_STATION)) continue;
		CargoTypes full{};
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_cap > 0 && IsFullLoadFor(*order, u->cargo_type)) full.Set(u->cargo_type);
		}
		if (full.None()) continue;
		IConsolePrint(CC_INFO, "call,{},full load at row {},{}", v->index, row, LineFullLoadHolds(v, row, full) ? "holds" : "holds nothing");
	}
}

/** A company's vehicles of one type with their order stations, to find a line fixture in a save. */
static void PrintRoutes(CompanyID company, VehicleType vt)
{
	for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
		if (v->owner != company || v->type != vt || !v->IsPrimaryVehicle()) continue;
		std::string stations;
		for (const Order *order : v->Orders()) {
			if (!order->IsType(OT_GOTO_STATION)) continue;
			const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
			if (st != nullptr) stations += fmt::format(" {}@{},{}", st->index, TileX(st->xy), TileY(st->xy));
		}
		IConsolePrint(CC_INFO, "route,{},{}km/h,{} {},orders{},group {},at {} {}", v->index, v->GetDisplayMaxSpeed(), v->cargo_cap, CargoSpec::Get(v->cargo_type)->label.AsString(),
				stations, v->group_id, TileX(v->tile), TileY(v->tile));
	}
}

/** The line's shared order list row by row: typed or made by the line, and which rows are its ends. */
static void PrintLineOrders(const Line &line)
{
	const Vehicle *v = FirstLineMember(line);
	if (v == nullptr) {
		std::string stops;
		for (StationID station : line.stops) stops += fmt::format(" {}", station);
		IConsolePrint(CC_INFO, "orders,{},no vehicle,kept stops{}", line.index, stops);
		return;
	}
	const VehicleOrderID typed = LineTypedOrders(line, v);
	std::array<std::optional<VehicleOrderID>, 2> ends{};
	for (uint8_t t = 0; t < line.Termini(); t++) ends[t] = LineEndOrder(line, v, t);
	for (VehicleOrderID i = 0; i < v->GetNumOrders(); i++) {
		const Order *order = v->GetOrder(i);
		std::string_view kind = "other";
		std::string destination = "-";
		switch (order->GetType()) {
			case OT_GOTO_STATION: kind = "station"; destination = StationText(order->GetDestination().ToStationID()); break;
			case OT_GOTO_WAYPOINT: kind = "waypoint"; destination = fmt::format("{}", order->GetDestination().ToStationID()); break;
			case OT_GOTO_DEPOT: kind = "depot"; break;
			case OT_CONDITIONAL: kind = "conditional"; destination = fmt::format("skip to {}", order->GetConditionSkipToOrder()); break;
			default: break;
		}
		std::string marks;
		for (uint8_t t = 0; t < 2; t++) {
			if (ends[t] == i) marks += fmt::format(",end {}", t);
		}
		const int schedule = order->GetDispatchScheduleIndex();
		if (schedule >= 0) marks += fmt::format(",dispatch {}", schedule);
		if (order->IsGotoOrder() && order->GetNonStopType() != ONSF_STOP_EVERYWHERE) marks += fmt::format(",non-stop {}", to_underlying(order->GetNonStopType()));
		if (order->IsWaitTimetabled() && order->GetWaitTime() != 0) marks += fmt::format(",wait {}", order->GetWaitTime());
		if (order->IsType(OT_GOTO_STATION) && order->GetUnloadType() != OrderUnloadType::UnloadIfPossible) marks += fmt::format(",unload {}", to_underlying(order->GetUnloadType()));
		if (order->IsType(OT_GOTO_STATION) && order->GetLoadType() != OrderLoadType::LoadIfPossible) marks += fmt::format(",load {}", to_underlying(order->GetLoadType()));
		if (order->IsType(OT_GOTO_STATION) && order->GetLoadType() == OrderLoadType::CargoTypeLoad) {
			for (CargoType c{}; c < NUM_CARGO; c++) {
				if (IsFullLoadOrderLoadType(order->GetCargoLoadTypeRaw(c))) marks += fmt::format(" full {}", to_underlying(c));
			}
		}
		if (order->IsRefit()) marks += fmt::format(",refit {}", order->GetRefitCargo());
		if (order->GetTravelTime() != 0) marks += fmt::format(",travel {}", order->GetTravelTime());
		IConsolePrint(CC_INFO, "orders,{},{},{},{},{}{}", line.index, i, i < typed ? "typed" : (line.both_ways ? "other way" : "way back"), kind, destination, marks);
	}
	IConsolePrint(CC_INFO, "orders,{},{},typed {},way back {},shared by {},stops {}", line.index, ShapeText(line), typed, v->GetNumOrders() - typed,
			v->orders != nullptr ? v->orders->GetNumVehicles() : 0, line.stops.size());
}

/**
 * Build @p count clones of @p source at its nearest depot, sharing or copying its orders, and start them unless told not to.
 * A valid @p engine builds that model instead and shares @p source's orders, to run two models on one line.
 */
static void CloneOntoLine(Line &line, Vehicle *source, uint count, bool start, bool share, EngineID engine)
{
	const ClosestDepot depot = source->FindClosestDepot();
	if (!depot.found) {
		IConsolePrint(CC_ERROR, "line,clone failed: no depot");
		return;
	}
	for (uint n = 0; n < count; n++) {
		const CommandCost built = engine == EngineID::Invalid() ?
				Command<Commands::CloneVehicle>::Do(DoCommandFlag::Execute, depot.location, source->index, share) :
				Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot.location, engine, true, INVALID_CARGO, ClientID::Invalid);
		const std::optional<VehicleID> copy = built.GetResultData<VehicleID>();
		if (!Report("clone", built) || !copy.has_value()) return;
		if (engine != EngineID::Invalid() && !Report("share", Command<Commands::CloneOrder>::Do(DoCommandFlag::Execute, CO_SHARE, *copy, source->index))) {
			const Vehicle *orphan = Vehicle::Get(*copy);
			Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, orphan->tile, orphan->index, SellVehicleFlags::SellChain, ClientID::Invalid);
			return;
		}
		/* A clone of a line vehicle joins its line, stopped until started. */
		if (start) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, *copy, false);
		IConsolePrint(CC_INFO, "line,{},cloned {},on line {}", line.index, *copy, LineOfVehicle(Vehicle::Get(*copy)) == &line ? "yes" : "no");
	}
}

/** The depots 'passdepot' laid, which 'passcheck' reports on. */
struct PassDepotLayout {
	TileIndex start;   ///< Plain depot the train starts in, whose exit curves away from the target.
	TileIndex turn;    ///< Plain depot ahead, the only place the train can turn.
	TileIndex target;  ///< Wired depot the train is sent to, behind it.
	TileIndex junction;
};
static std::optional<PassDepotLayout> _pass_depot;

/**
 * Lays a layout where a train sent to a wired depot can only reach it by turning in a plain one, builds @p engine there
 * and sends it, with @p replacement set to replace it. A plain depot cannot build an electric replacement, so a renewal
 * tried where it only turns will post a failed renewal.
 */
static void RunPassDepot(CompanyID company, EngineID engine, EngineID replacement)
{
	ActAs act(company);
	Company::Get(company)->money = 1'000'000'000;
	LineGrantRailType grant(company, RAILTYPE_RAIL);
	/* A retired engine is built as if still sold, the way an old save keeps running it. */
	Engine *e = Engine::Get(engine);
	CompanyMask avail_with = e->company_avail;
	avail_with.Set(company);
	AutoRestoreBackup avail(e->company_avail, avail_with);
	AutoRestoreBackup climates(e->info.climates, e->info.climates | LandscapeTypes{_settings_game.game_creation.landscape});
	const TileIndex centre = TileXY(Map::SizeX() / 2, Map::SizeY() / 2);
	const TileIndex origin = FindFlatClearArea(centre, 3, 2, 64);
	if (origin == INVALID_TILE) {
		IConsolePrint(CC_ERROR, "passdepot,failed: no flat clear 3 by 2 area near the centre");
		return;
	}
	/* Row 0: the start depot over the junction. Row 1: the target, the junction and the turn depot. */
	const PassDepotLayout layout{TileAddXY(origin, 1, 0), TileAddXY(origin, 2, 1), TileAddXY(origin, 0, 1), TileAddXY(origin, 1, 1)};
	const RailType wired = TestRailType(company);
	const bool laid = Report("passdepot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, layout.start, RAILTYPE_RAIL, DiagDirection::SE)) &&
			Report("passdepot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, layout.turn, RAILTYPE_RAIL, DiagDirection::NE)) &&
			Report("passdepot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, layout.target, wired, DiagDirection::SW)) &&
			Report("passdepot", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, layout.junction, RAILTYPE_RAIL, TRACK_X, BuildRailTrackFlags::None)) &&
			Report("passdepot", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, layout.junction, RAILTYPE_RAIL, TRACK_LEFT, BuildRailTrackFlags::None));
	if (!laid) return;
	_pass_depot = layout;
	const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, layout.start, engine, true, INVALID_CARGO, ClientID::Invalid);
	const std::optional<VehicleID> train = built.GetResultData<VehicleID>();
	if (!Report("passdepot", built) || !train.has_value()) return;
	if (!Report("passdepot", Command<Commands::SetAutoreplace>::Do(DoCommandFlag::Execute, ALL_GROUP, engine, replacement, false))) return;
	/* A train stopped in a depot cannot be sent, so it starts first and is sent before it moves. */
	if (!Report("passdepot", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, *train, false))) return;
	if (!Report("passdepot", Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, *train, DepotCommandFlag::Specific, layout.target))) return;
	IConsolePrint(CC_INFO, "passdepot,vehicle {},engine {},start {} {},turn {} {},target {} {}", *train, engine, TileX(layout.start), TileY(layout.start), TileX(layout.turn), TileY(layout.turn),
			TileX(layout.target), TileY(layout.target));
}

/** Prints each train on the 'passdepot' layout, where it stands, and every failed renewal news item still listed. */
static void PrintPassDepot()
{
	if (!_pass_depot.has_value()) {
		IConsolePrint(CC_ERROR, "passcheck,no layout: run passdepot first");
		return;
	}
	const PassDepotLayout &layout = *_pass_depot;
	auto place = [&](TileIndex tile) -> std::string_view {
		if (tile == layout.start) return "start";
		if (tile == layout.turn) return "turn";
		if (tile == layout.target) return "target";
		if (tile == layout.junction) return "junction";
		return "";
	};
	for (const Train *t : Train::IterateFrontOnly()) {
		const std::string_view at = place(t->tile);
		if (at.empty() || !t->IsPrimaryVehicle()) continue;
		IConsolePrint(CC_INFO, "passcheck,vehicle {},engine {},at {},{},{}", t->index, t->engine_type, at, t->IsChainInDepot() ? "in depot" : "on track", t->vehstatus.Test(VehState::Stopped) ? "stopped" : "running");
	}
	uint failed = 0;
	for (const NewsItem &news : GetNews()) {
		if (news.advice_type != AdviceType::AutorenewFailed) continue;
		failed++;
		IConsolePrint(CC_INFO, "passcheck,failed renewal news: {}", news.headline.GetDecodedString());
	}
	IConsolePrint(CC_INFO, "passcheck,failed renewal news {},local company {}", failed, _local_company);
}

/** Do @p act to @p v as a button of its owner's does, on a line or off, with @p arg for a cargo label or an engine. @return Whether it knows the act. */
static bool OwnerActs(const Vehicle *v, std::string_view act, std::string_view arg)
{
	ActAs owner(v->owner);
	const DoCommandFlags exec = DoCommandFlag::Execute;
	const VehicleID id = v->index;
	if (act == "stopall" || act == "startall") {
		const VehicleListIdentifier in_depot(VehicleListType::Depot, v->type, v->owner);
		Report(act, Command<Commands::MassStartStop>::Do(exec, v->tile, act == "startall", false, in_depot, INVALID_CARGO));
	} else if (act == "depot") {
		Report(act, Command<Commands::SendVehicleToDepot>::Do(exec, id, DepotCommandFlags{}, INVALID_TILE));
	} else if (act == "sell") {
		Report(act, Command<Commands::SellVehicle>::Do(exec, v->tile, id, SellVehicleFlags::SellChain, ClientID::Invalid));
	} else if (act == "dispatch") {
		Report(act, Command<Commands::SchDispatchSetEnabled>::Do(exec, id, arg != "off"));
	} else if (act == "refit" && CargoOfLabel(arg) != INVALID_CARGO) {
		Report(act, Command<Commands::RefitVehicle>::Do(exec, id, CargoOfLabel(arg), 0, false, false, 0));
	} else if (act == "replace") {
		const std::optional<uint> engine = ParseArg<uint>(arg);
		if (!engine.has_value() || !Engine::IsValidID(*engine)) return false;
		if (Report(act, Command<Commands::SetAutoreplace>::Do(exec, ALL_GROUP, v->engine_type, EngineID(*engine), false))) {
			Report(act, Command<Commands::DepotMassAutoreplace>::Do(exec, v->tile, v->type));
		}
	} else if (act == "unhook" && v->type == VehicleType::Train) {
		const Vehicle *wagon = Train::From(v)->GetNextUnit();
		if (wagon == nullptr) return false;
		IConsolePrint(CC_INFO, "line,unhook,wagon {}", wagon->index);
		Report(act, Command<Commands::MoveRailVehicle>::Do(exec, wagon->index, VehicleID::Invalid(), MoveRailVehicleFlags::MoveChain));
	} else if (act == "hook" && v->type == VehicleType::Train) {
		const std::optional<uint> wagon = ParseArg<uint>(arg);
		if (!wagon.has_value() || Train::GetIfValid(*wagon) == nullptr) return false;
		Report(act, Command<Commands::MoveRailVehicle>::Do(exec, VehicleID(*wagon), Train::Get(id)->GetLastUnit()->index, MoveRailVehicleFlags::MoveChain));
	} else if (act == "newhead" && v->type == VehicleType::Train) {
		/* One more of its model is hung right behind it, and takes over the train once the old head moves to the back or is sold. */
		const CommandCost built = Command<Commands::BuildVehicle>::Do(exec, v->tile, v->engine_type, true, Engine::Get(v->engine_type)->GetDefaultCargoType(), ClientID::Invalid);
		const std::optional<VehicleID> other = built.GetResultData<VehicleID>();
		if (!Report(act, built) || !other.has_value()) return true;
		if (!Report(act, Command<Commands::MoveRailVehicle>::Do(exec, *other, id, MoveRailVehicleFlags::None))) return true;
		if (arg == "sold") {
			Report(act, Command<Commands::SellVehicle>::Do(exec, v->tile, id, SellVehicleFlags::None, ClientID::Invalid));
		} else {
			Report(act, Command<Commands::MoveRailVehicle>::Do(exec, id, Train::Get(id)->GetLastUnit()->index, MoveRailVehicleFlags::None));
		}
		IConsolePrint(CC_INFO, "line,newhead,{},{} leads", id, Vehicle::Get(*other)->First()->index);
	} else if (act == "cleardepot") {
		const TileIndex depot = v->current_order.IsType(OT_GOTO_DEPOT) ? v->dest_tile : INVALID_TILE;
		if (depot == INVALID_TILE) return false;
		Report(act, Command<Commands::LandscapeClear>::Do(exec, depot));
	} else if (act == "depots") {
		/* Every depot of its owner for its type, with the engines on sale there that carry its cargo. */
		for (const Depot *depot : Depot::Iterate()) {
			if (IsTileOwner(depot->xy, v->owner) && GetDepotVehicleType(depot->xy) == v->type) IConsolePrint(CC_INFO, "line,depot,{},{}x{}", depot->index, TileX(depot->xy), TileY(depot->xy));
		}
		for (const Engine *e : Engine::IterateType(v->type)) {
			if (!IsEngineBuildable(e->index, v->type, v->owner) || e->GetDefaultCargoType() == INVALID_CARGO) continue;
			IConsolePrint(CC_INFO, "line,engine,{},{}", e->index, GetString(STR_ENGINE_NAME, PackEngineNameDParam(e->index, EngineNameContext::Generic)));
		}
	} else {
		return false;
	}
	return true;
}

/** Print what @p line is called everywhere it shows, and what its names are made from. */
static void PrintLineName(const Line &line)
{
	const Vehicle *first = FirstLineMember(line);
	const std::string vehicle = first == nullptr ? std::string{"none"} : GetString(STR_VEHICLE_NAME, first->index);
	const std::string home = Town::IsValidID(line.home) ? GetString(STR_TOWN_NAME, line.home) : std::string{"none"};
	IConsolePrint(CC_INFO, "name,{},company {},{}|{}|{},vehicle {},home {},for '{}',colour {}{}", line.index, line.GetOwner() + 1, LineCodeText(line), LineShortName(line), PeepLineName(line),
			vehicle, home, line.named_for, LineColour(line), line.own_letters ? ",own letters" : "");
}

/** Print the badges beside @p station's map sign from left to right, each with its pixels from the sign's right edge. */
static void PrintSignBadges(StationID station)
{
	const SignBadges *row = BadgesOfSign(station);
	const TileIndex at = Station::Get(station)->xy;
	if (row == nullptr) {
		IConsolePrint(CC_INFO, "sign,{},none,at {} {}", station, TileX(at), TileY(at));
		return;
	}
	for (const SignBadge &sign : row->badges) {
		IConsolePrint(CC_INFO, "sign,{},line {},{} {:02},{},{} to {}", station, sign.line, sign.badge.text, sign.badge.stop, sign.badge.ours ? "ours" : "theirs", sign.left, sign.right);
	}
	IConsolePrint(CC_INFO, "sign,{},{} more,{} wide,at {} {}", station, row->more, row->width, TileX(at), TileY(at));
}

/** Print the letters the first line of each of @p towns gets when one company makes them in this order. */
static void PrintTownLetters(std::span<std::string_view> towns, bool rail)
{
	std::set<std::string> taken;
	for (std::string_view argument : towns) {
		const std::optional<uint> id = ParseArg<uint>(argument);
		const std::string town = id.has_value() && Town::IsValidID(*id) ? GetString(STR_TOWN_NAME, *id) : std::string{argument};
		const std::vector<std::string> choices = rail ? LineRailLetterChoices(town) : LineRouteLetterChoices(town);
		const auto free = std::ranges::find_if(choices, [&](const std::string &letters) { return !taken.contains(letters); });
		const std::string letters = free == choices.end() ? std::string{"none"} : *free;
		taken.insert(letters);
		IConsolePrint(CC_INFO, "letters,{},{}", letters, town);
	}
}

static bool ConPeepsLine(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Build and inspect lines through the line commands. Usage: 'peeps_line make <vehicle>' (its shared list becomes a loop line) | 'ordwin <vehicle>' (opens its view and orders windows, prints the line buttons' centres and the toolbar menu's) | 'ordrows <vehicle> [row <n> | skipto | both | bothlabel | loop | back | delete | editstops | leave]' (opens its orders window, presses that and prints the rows shown) | 'ttrows <vehicle> [row <n>]' (the same for its timetable) | "
				"'orders <line>' (the shared list, typed and way back rows, ends, dispatch, non-stop and a load type other than plain, with the cargoes a per cargo load fills) | 'dep <line> <terminus> <add | del> <HH:MM>...' | 'every <line> <terminus> <HH:MM> <HH:MM> <minutes>' | "
				"'window <line> <HH:MM> <HH:MM>' | 'mode <line> <fleet | headway <minutes> | times> [mirror]' | 'copy <line>' (Times from what runs) | 'freq <line> <peak | offpeak | low> <minutes | max | riders>' | 'hours <line> <hour> <hour> <peak | offpeak | low | riders>' (which period the hours from the first up to the second are) | '<weekdays | weekend | festival> <dep | every | window | mode | copy | freq | hours> ...' (that plan alone, where those edits change all three) | 'route <line> <back | loop | both>' (both runs a loop both ways) | 'gui <line>' (opens its window, prints widget centres, every departure on its page and the diagram's stops and vehicles) | 'stops <line> [row <n> | both | loop | back | delete]' (opens its window, presses that on its order half and prints the order rows, then what gui prints) | 'press <line> <x> <y> [ctrl]' (a click in its open window at that screen point) | 'drag <line> <x1> <y1> <x2> <y2>' (a press there let go of here) | 'wheel <line> <turns> [<x> <y>]' (over that point or its board, up when negative) | 'scroll <line> <row>' (its window's stops) | 'stopname <line> <stop> <name>' (renames the station of that stop) | 'list <company> <type>' | "
				"'names' (what each line is called) | 'grounds [colour]' (the hour grounds each company colour gives and how far white and gray text stand out on them, or shows this company in another colour on this screen only) | 'signs <check | station>' (counts map signs whose line badges are out of date, or prints the badges of one) | 'letters <route | rail> <town or name>...' (the letters a company's first line from each gets, in order) | 'rename <line> <letters> <number> <keep | default | own> [name]' | 'town <town> <name>' (renames a town) | 'join <line> <vehicle>...' | 'leave <line> <vehicle>...' | 'clone <line> <vehicle> <count> [stopped] [copy] [engine <id>]' (copy is the plain Clone button, engine builds that model sharing the vehicle's orders, unrefitted) | 'start | stop <vehicle>' | 'owner <vehicle> <stopall | startall | depot | sell | dispatch [off] | refit <cargo label> | replace <engine id> | unhook | hook <wagon> | newhead [sold] | cleardepot | depots>' (its owner's button, on a line or off: stopall, startall and replace act on every vehicle in its depot, unhook takes a train's wagons off and prints the first for hook, newhead puts a new engine at the front and hangs the old one at the back, or sells it, cleardepot removes the depot it heads for, depots lists its owner's depots and engines of its type) | 'sell <line> <vehicle>' (in a depot) | 'show <line> <vehicle>' (its view and dispatch windows, the main view following it) | 'delete <line>' | "
				"'veh <vehicle>' (its group, orders, dispatch and engine) | 'riders <line>' (each vehicle's runs and riders over the two peep days kept, each one's latest run left out until it counts riders or load) | 'retire <engine name>' (off sale for every company, as at its end of sale) | 'arrive <vehicle> [start]' (puts it under way on its way's end row and runs the timetable's arrival there, as one reaching that stop does in the tick; start first sets a timetable start, which an arrival at the first row clears) | 'regroup <vehicle> <group | line<line> | 0 for ungrouped>' (a group move, which joins a line's group's line) | 'order <vehicle> <add <station or waypoint> [position] | depot <x> <y> [position] | insertfrom <vehicle> [position] | del <order> | skip <order> | move <from> <to> | cond [position] | reimport | reverse | share <vehicle> | copy <vehicle> | unshare | stops | nonstop | wait <order> <ticks> | unload <order> <none | normal | all | transfer> | load <order> <full | any | normal> | cargoload <order> <cargo label> <full | normal> | refit <order> <cargo | none | auto> | retarget <from> <to>>' (an order window edit: depot inserts a go-via-depot row, insertfrom is Insert orders from vehicle, cond inserts an always-skip conditional, reimport exports its list and imports it back with replace, printing the dispatch schedule and departure record counts before and after, stops and nonstop turn non-stop off and on for each go-to row, wait sets a row's timetabled wait, unload sets a row to no unloading, unload all or back, load sets its full load, cargoload makes it load per cargo and sets one cargo's, refit sets a row's refit, retarget is the vehicle list's change orders for its owner's vehicles of its type) | 'depot <company> <road | tram | rail | plainrail> <x> <y>' (builds one facing NE, rail electrified when sold) | 'convert <company> <rail | plainrail> [depots | firstplatform]' (its rail, only its depots, or one platform tile of each of its stations, converted tile by tile) |'human <company>' (stops its AI, so its line vehicles are kept) | 'play <company>' (plays it, so its line windows offer the owner's fixes) | 'info [line]' (orders edited marks an order edit the next tick takes in, which drops the measured legs) | 'cover <line> <hours>' (each departure's vehicle, riders and load, or stayed in) | 'call <vehicle>' (its call now, on a line or not: per cargo how much has room of what is aboard and of what waits, a full load, a low taker, a day without a run, a day waited, the industry type whose door would be shut on arrival, and whether it runs, then its plans in the freight book, what is aboard from which stop to which, and the verdict, with its stayed in mark and its load since its terminus on a line) | 'routes <company> [rail | road | ship | air]' | 'waypoints' | 'status <line>' (the strip's rows) | 'shifts <line>' (the shifts its runs keep workers from, a plan each) | 'fix <line> <row | fix name>' (the row's button) | 'replace <line>' | 'late <line> <vehicle> <minutes>' (a vehicle waiting in a depot starts up to 2880 min later, so it reaches its departure late) | 'wagons <train> <wagon | last> <count>' (bought in the depot it stands in and hung behind it, last for its last unit's model) | 'headmove <line> <engine | away | sold> [sell]' (stops a member train in a depot and opens the line window on it, then buys one more of its model and either hangs it behind and moves the head to the back, or moves the head behind it, selling the old head when asked, or hangs it behind and sells the head off the front, printing the new head, whether it is a member, the vehicle the window edits through and the line's records) | 'buy <line> [engine] [x y] [with <wagon> <count>]' (from the depot whose buy window is open for it, else the depot at x y or the one nearest its first vehicle, joined and started, by default the first vehicle's model, with the wagons hung behind it) | 'passdepot <company> <engine> <replacement>' (lays a plain depot a train must turn in to reach the wired one it is sent to, with the replacement set) | 'passcheck' (the trains on that layout and the failed renewal news) | 'board <station> [live | day]' (the line rows of its departures board). Prints the peep clock, JGR's minute clock and each line with its vehicles.");
		return true;
	}
	/* Which plan an edit is for, all of them without it. */
	LineDays plan_days = LineDays::End;
	for (size_t i = 0; i < LINE_PLANS; i++) {
		if (argv[1] == DAY_KINDS[i]) plan_days = static_cast<LineDays>(i);
	}
	if (plan_days != LineDays::End) argv = argv.subspan(1);
	if (argv.size() < 2) return false;
	const std::string_view action = argv[1];
	if (action == "wagons" && argv.size() == 5) {
		/* As a player hangs wagons behind a train standing in its depot. */
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint> count = ParseArg<uint>(argv[4]);
		Train *train = id.has_value() ? Train::GetIfValid(VehicleID{*id}) : nullptr;
		const std::optional<uint> wagon = argv[3] == "last" && train != nullptr ? std::optional<uint>{train->GetLastUnit()->engine_type.base()} : ParseArg<uint>(argv[3]);
		if (train == nullptr || !train->IsFrontEngine() || !train->IsChainInDepot() || !wagon.has_value() || !Engine::IsValidID(*wagon) || !count.has_value() || *count == 0 || *count > 16) return false;
		AutoRestoreBackup cur_company(_current_company, train->owner);
		for (uint n = 0; n < *count; n++) {
			const CommandCost wagon_built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, train->tile, EngineID(*wagon), true, Engine::Get(*wagon)->GetDefaultCargoType(), ClientID::Invalid);
			const std::optional<VehicleID> wagon_id = wagon_built.GetResultData<VehicleID>();
			if (!Report("wagons", wagon_built) || !wagon_id.has_value()) return true;
			const CommandCost wagon_moved = Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *wagon_id, train->GetLastUnit()->index, MoveRailVehicleFlags::None);
			if (Report("wagons", wagon_moved)) continue;
			/* A wagon that cannot join is sold, so the depot keeps no stray wagon. */
			const Vehicle *stray = Vehicle::Get(*wagon_id);
			Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, stray->tile, stray->index, SellVehicleFlags::None, ClientID::Invalid);
			return true;
		}
		IConsolePrint(CC_INFO, "line,wagons,{},{} wagons,crew needs {}", train->index, *count, PeepCrewNeed(train));
		return true;
	}
	if (action == "info") {
		const TickMinutes jgr = _settings_time.NowInTickMinutes();
		IConsolePrint(CC_INFO, "clock,peep {},jgr {},tick {}", LineClockText(PeepClockMinute()), LineClockText(jgr.ClockHour() * 60 + jgr.ClockMinute()), _state_ticks.base());
		for (const Line *line : Line::Iterate()) {
			if (argv.size() > 2 && LineArgument(argv[2]) != line) continue;
			PrintLine(*line);
		}
		return true;
	}
	if (action == "names" && argv.size() == 2) {
		for (const Line *line : Line::Iterate()) PrintLineName(*line);
		return true;
	}
	if (action == "grounds" && argv.size() <= 3) {
		if (argv.size() == 2) {
			PrintPeriodGrounds();
			return true;
		}
		const std::optional<uint> colour = ParseArg<uint>(argv[2]);
		if (!colour.has_value() || *colour >= to_underlying(Colours::End) || !Company::IsValidID(_local_company)) return false;
		_company_colours[_local_company] = static_cast<Colours>(*colour);
		MarkWholeScreenDirty();
		return true;
	}
	if (action == "signs" && argv.size() == 3) {
		if (argv[2] == "check") {
			const uint stale = CountStaleSignBadges();
			PrepareSignBadges();
			IConsolePrint(stale == 0 ? CC_INFO : CC_ERROR, "Sign badges {}: {} stale, widest {}", stale == 0 ? "ok" : "failed", stale, WidestSignBadges());
			return true;
		}
		const std::optional<uint> station = ParseArg<uint>(argv[2]);
		if (!station.has_value() || !Station::IsValidID(*station)) return false;
		PrepareSignBadges();
		PrintSignBadges(StationID(*station));
		return true;
	}
	if (action == "letters" && argv.size() > 3 && (argv[2] == "route" || argv[2] == "rail")) {
		PrintTownLetters(argv.subspan(3), argv[2] == "rail");
		return true;
	}
	if (action == "town" && argv.size() == 4) {
		const std::optional<uint> town = ParseArg<uint>(argv[2]);
		if (!town.has_value() || !Town::IsValidID(*town)) return false;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		Report("town", Command<Commands::RenameTown>::Do(DoCommandFlag::Execute, TownID(*town), std::string{argv[3]}));
		return true;
	}
	if (action == "retire" && argv.size() == 3) {
		for (Engine *e : Engine::Iterate()) {
			const std::string name = GetString(STR_ENGINE_NAME, PackEngineNameDParam(e->index, EngineNameContext::Generic));
			if (name != argv[2] || e->company_avail.None()) continue;
			e->company_avail = {};
			IConsolePrint(CC_INFO, "retire,{},{}", e->index, name);
		}
		return true;
	}
	if (action == "waypoints") {
		for (const Waypoint *wp : Waypoint::Iterate()) {
			IConsolePrint(CC_INFO, "waypoint,{},{},at {} {},owner {}", wp->index, wp->facilities.Test(StationFacility::Train) ? "rail" : "road", TileX(wp->xy), TileY(wp->xy), wp->owner.base() + 1);
		}
		return true;
	}
	if (action == "routes" && argv.size() >= 3) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<VehicleType> vt = argv.size() > 3 ? VehicleTypeArgument(argv[3]) : VehicleType::Road;
		if (!company.has_value() || !vt.has_value()) return false;
		PrintRoutes(*company, *vt);
		return true;
	}
	if (action == "list" && argv.size() == 4) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<VehicleType> vt = VehicleTypeArgument(argv[3]);
		if (!company.has_value() || !vt.has_value()) return false;
		ShowLineListWindow(*company, *vt);
		PrintLineListWidgets(*company, *vt);
		return true;
	}
	if ((action == "veh" && argv.size() == 3) || (action == "regroup" && argv.size() == 4)) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		if (action == "regroup") {
			const Line *to_line = argv[3].starts_with("line") ? LineArgument(argv[3].substr(4)) : nullptr;
			const std::optional<uint> group = ParseArg<uint>(argv[3]);
			if (to_line == nullptr && !group.has_value()) return false;
			const GroupID to = to_line != nullptr ? to_line->group : *group == 0 ? DEFAULT_GROUP : GroupID(*group);
			ActAs act(v->owner);
			if (Report("regroup", Command<Commands::AddVehicleToGroup>::Do(DoCommandFlag::Execute, to, v->index, false))) IConsolePrint(CC_INFO, "regroup,{},group {}", v->index, v->group_id);
			return true;
		}
		const uint sharing = v->orders != nullptr ? v->orders->GetNumVehicles() : 0;
		const Line *on = LineOfVehicle(v);
		IConsolePrint(CC_INFO, "veh,{},group {},line {},orders {},shared by {},dispatch {},engine {}", v->index, v->group_id, on != nullptr ? fmt::format("{}", on->index) : "-",
				v->GetNumOrders(), sharing, v->vehicle_flags.Test(VehicleFlag::ScheduledDispatch) ? "on" : "off", v->engine_type);
		return true;
	}
	if (action == "arrive" && (argv.size() == 3 || (argv.size() == 4 && argv[3] == "start"))) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		const Line *on = v != nullptr ? LineOfVehicle(v) : nullptr;
		if (on == nullptr || !v->IsPrimaryVehicle()) return false;
		const LineVehicle *lv = on->FindVehicle(v->index);
		const uint8_t way = LineVehicleWay(*on, v);
		const std::optional<VehicleOrderID> end = LineEndOrder(*on, v, way);
		if (!end.has_value() || v->current_order.IsAnyLoadingType() || v->IsChainInDepot() || v->current_order.IsType(OT_GOTO_DEPOT)) {
			IConsolePrint(CC_ERROR, "arrive,{},not under way to a stop on a line that has an end", v->index);
			return true;
		}
		/* Bound for its way's end, as if it drove there. UpdateVehicleTimetable then times the arrival when it gets in. */
		if (v->cur_real_order_index != *end || !v->current_order.IsType(OT_GOTO_STATION)) v->current_order = *v->GetOrder(*end);
		v->cur_implicit_order_index = *end;
		v->cur_real_order_index = *end;
		v->cur_timetable_order_index = *end;
		if (argv.size() == 4) v->timetable_start = _state_ticks - 1;
		UpdateVehicleTimetable(v, true);
		std::string records;
		for (const auto &[schedule, record] : v->dispatch_records) records += fmt::format(" {}", schedule);
		IConsolePrint(CC_INFO, "arrive,{},reached way {} row {},now way {} row {},timetable start {},held {}@{},dispatch records{}", v->index, way, *end, LineVehicleWay(*on, v),
				v->cur_real_order_index, v->timetable_start == StateTicks{0} ? "clear" : "set", lv->held.IsValid() ? fmt::format("{}", lv->held.terminus) : "-", TickText(lv->held.tick),
				records.empty() ? " none" : records);
		return true;
	}
	if (action == "call" && argv.size() == 3) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		PrintCall(v);
		return true;
	}
	if ((action == "start" || action == "stop") && argv.size() == 3) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		const bool stop = action == "stop";
		if (v == nullptr || !v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Stopped) == stop) return false;
		ActAs act(v->owner);
		Report(action, Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false));
		return true;
	}
	if (action == "owner" && argv.size() >= 4) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		return OwnerActs(v, argv[3], argv.size() > 4 ? argv[4] : std::string_view{});
	}
	if (action == "order" && argv.size() >= 4) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		ActAs act(v->owner);
		const std::optional<uint> arg = argv.size() >= 5 ? ParseArg<uint>(argv[4]) : std::nullopt;
		const std::optional<uint> arg2 = argv.size() >= 6 ? ParseArg<uint>(argv[5]) : std::nullopt;
		const DoCommandFlags exec{DoCommandFlag::Execute};
		const VehicleOrderID end = v->GetNumOrders();
		if (argv[3] == "add" && arg.has_value() && BaseStation::IsValidID(*arg)) {
			Order order;
			if (Waypoint::IsValidID(*arg)) {
				order.MakeGoToWaypoint(StationID(*arg));
			} else {
				order.MakeGoToStation(StationID(*arg));
				order.SetStopLocation(OrderStopLocation::FarEnd);
			}
			if (v->IsGroundVehicle()) order.SetNonStopType(ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS);
			const VehicleOrderID position = static_cast<VehicleOrderID>(arg2.value_or(end));
			Report("order", CmdInsertOrder(exec, InsertOrderCmdData(v->index, position, order)));
		} else if (argv[3] == "depot" && argv.size() >= 6) {
			const std::optional<uint> x = arg;
			const std::optional<uint> y = arg2;
			if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
			const TileIndex tile = TileXY(*x, *y);
			if (!IsDepotTypeTile(tile, static_cast<TransportType>(static_cast<uint>(v->type)))) return false;
			const std::optional<uint> position = argv.size() >= 7 ? ParseArg<uint>(argv[6]) : std::nullopt;
			Order order;
			const OrderNonStopFlags non_stop = v->IsGroundVehicle() ? ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS : ONSF_STOP_EVERYWHERE;
			order.MakeGoToDepot(GetDepotDestinationIndex(tile), {OrderDepotTypeFlag::PartOfOrders}, non_stop);
			const InsertOrderCmdData data(v->index, static_cast<VehicleOrderID>(position.value_or(end)), order);
			Report("order", CmdInsertOrder(exec, data));
		} else if (argv[3] == "insertfrom" && arg.has_value()) {
			const VehicleOrderID position = static_cast<VehicleOrderID>(arg2.value_or(end));
			Report("order", Command<Commands::InsertOrdersFromVeh>::Do(exec, v->index, VehicleID(*arg), position));
		} else if (argv[3] == "cond") {
			Order order;
			order.MakeConditional(0);
			const VehicleOrderID position = static_cast<VehicleOrderID>(arg.value_or(end));
			Report("order", CmdInsertOrder(exec, InsertOrderCmdData(v->index, position, order)));
		} else if (argv[3] == "skip" && arg.has_value()) {
			Report("order", Command<Commands::SkipToOrder>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg)));
		} else if (argv[3] == "del" && arg.has_value()) {
			Report("order", Command<Commands::DeleteOrder>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg)));
		} else if (argv[3] == "move" && arg.has_value() && arg2.has_value()) {
			Report("order", Command<Commands::MoveOrder>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg), static_cast<VehicleOrderID>(*arg2), 1));
		} else if (argv[3] == "reimport") {
			/* As the orders window's Manage list does on import with replace, fed the vehicle's own list. */
			const std::string exported = OrderListToJSONString(v->orders);
			/* The departure records of the list's vehicles, which a cleared schedule takes with it. */
			const auto records = [&]() {
				size_t count = 0;
				for (const Vehicle *u = v->FirstShared(); u != nullptr; u = u->NextShared()) count += u->dispatch_records.size();
				return count;
			};
			const uint schedules_before = v->orders != nullptr ? v->orders->GetScheduledDispatchScheduleCount() : 0;
			const size_t records_before = records();
			ImportJsonOrderList(v, exported);
			const uint schedules_after = v->orders != nullptr ? v->orders->GetScheduledDispatchScheduleCount() : 0;
			IConsolePrint(CC_INFO, "order,reimport,{},orders {},schedules {} to {},departure records {} to {}", v->index, v->GetNumOrders(), schedules_before, schedules_after, records_before, records());
		} else if (argv[3] == "reverse") {
			Report("order", Command<Commands::ReverseOrderList>::Do(exec, v->index, ReverseOrderOperation::Reverse));
		} else if ((argv[3] == "share" || argv[3] == "copy") && arg.has_value()) {
			Report("order", Command<Commands::CloneOrder>::Do(exec, argv[3] == "share" ? CO_SHARE : CO_COPY, v->index, VehicleID(*arg)));
		} else if (argv[3] == "unshare") {
			Report("order", Command<Commands::CloneOrder>::Do(exec, CO_UNSHARE, v->index, VehicleID::Invalid()));
		} else if (argv[3] == "wait" && arg.has_value() && arg2.has_value()) {
			Report("order", Command<Commands::ChangeTimetable>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg), MTF_WAIT_TIME, *arg2, {}));
		} else if (argv[3] == "retarget" && arg.has_value() && arg2.has_value() && BaseStation::IsValidID(*arg) && BaseStation::IsValidID(*arg2)) {
			const OrderType type = Waypoint::IsValidID(*arg) ? OT_GOTO_WAYPOINT : OT_GOTO_STATION;
			Report("order", Command<Commands::MassChangeOrder>::Do(exec, StationID(*arg), v->type, type, CargoFilterCriteria::CF_ANY, StationID(*arg2)));
		} else if (argv[3] == "unload" && arg.has_value() && argv.size() == 6 && (argv[5] == "none" || argv[5] == "normal" || argv[5] == "all" || argv[5] == "transfer")) {
			const OrderUnloadType unload = argv[5] == "none" ? OrderUnloadType::NoUnload : argv[5] == "all" ? OrderUnloadType::Unload :
					argv[5] == "transfer" ? OrderUnloadType::Transfer : OrderUnloadType::UnloadIfPossible;
			Report("order", Command<Commands::ModifyOrder>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg), MOF_UNLOAD, static_cast<uint16_t>(unload), INVALID_CARGO, {}));
		} else if (argv[3] == "refit" && arg.has_value() && argv.size() == 6) {
			const std::optional<uint> cargo_arg = argv[5] == "none" || argv[5] == "auto" ? std::nullopt : ParseArg<uint>(argv[5]);
			if (argv[5] != "none" && argv[5] != "auto" && (!cargo_arg.has_value() || *cargo_arg >= NUM_CARGO)) return false;
			const CargoType cargo = argv[5] == "none" ? CARGO_NO_REFIT : argv[5] == "auto" ? CARGO_AUTO_REFIT : static_cast<CargoType>(*cargo_arg);
			Report("order", Command<Commands::OrderRefit>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg), cargo));
		} else if (argv[3] == "load" && arg.has_value() && argv.size() == 6 && (argv[5] == "full" || argv[5] == "any" || argv[5] == "normal")) {
			const OrderLoadType load = argv[5] == "full" ? OrderLoadType::FullLoad : argv[5] == "any" ? OrderLoadType::FullLoadAny : OrderLoadType::LoadIfPossible;
			Report("order", Command<Commands::ModifyOrder>::Do(exec, v->index, static_cast<VehicleOrderID>(*arg), MOF_LOAD, to_underlying(load), INVALID_CARGO, {}));
		} else if (argv[3] == "cargoload" && argv.size() == 7 && arg.has_value() && CargoOfLabel(argv[5]) != INVALID_CARGO && (argv[6] == "full" || argv[6] == "normal")) {
			const VehicleOrderID row = static_cast<VehicleOrderID>(*arg);
			const OrderLoadType load = argv[6] == "full" ? OrderLoadType::FullLoad : OrderLoadType::LoadIfPossible;
			Report("order", Command<Commands::ModifyOrder>::Do(exec, v->index, row, MOF_LOAD, to_underlying(OrderLoadType::CargoTypeLoad), INVALID_CARGO, {}));
			Report("order", Command<Commands::ModifyOrder>::Do(exec, v->index, row, MOF_CARGO_TYPE_LOAD, to_underlying(load), CargoOfLabel(argv[5]), {}));
		} else if (argv[3] == "stops" || argv[3] == "nonstop") {
			const OrderNonStopFlags non_stop = argv[3] == "stops" ? ONSF_STOP_EVERYWHERE : ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS;
			for (VehicleOrderID n = 0; n < v->GetNumOrders(); n++) {
				if (!v->GetOrder(n)->IsGotoOrder()) continue;
				if (!Report("order", Command<Commands::ModifyOrder>::Do(DoCommandFlag::Execute, v->index, n, MOF_NON_STOP, non_stop, INVALID_CARGO, {}))) break;
			}
		} else {
			return false;
		}
		const Line *on = LineOfVehicle(v);
		IConsolePrint(CC_INFO, "order,{},orders {},line {}", v->index, v->GetNumOrders(), on != nullptr ? fmt::format("{}", on->index) : "-");
		return true;
	}
	if (action == "depot" && argv.size() == 6) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<TileIndex> at = ConsoleTileArgument(argv[4], argv[5]);
		if (!company.has_value() || !at.has_value()) return false;
		const TileIndex tile = *at;
		ActAs act(*company);
		if (argv[3] == "rail" || argv[3] == "plainrail") {
			const RailType rail = argv[3] == "plainrail" ? RAILTYPE_RAIL : TestRailType(_current_company);
			LineGrantRailType grant(_current_company, rail);
			Report("depot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, tile, rail, DiagDirection::NE));
		} else if (argv[3] == "road" || argv[3] == "tram") {
			Report("depot", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, tile, argv[3] == "tram" ? ROADTYPE_TRAM : ROADTYPE_ROAD, DiagDirection::NE));
		} else {
			return false;
		}
		return true;
	}
	if (action == "passdepot" && argv.size() == 5) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<uint> engine = ParseArg<uint>(argv[3]);
		const std::optional<uint> replacement = ParseArg<uint>(argv[4]);
		if (!company.has_value()) return false;
		if (!engine.has_value() || !Engine::IsValidID(*engine) || !replacement.has_value() || !Engine::IsValidID(*replacement)) return false;
		RunPassDepot(*company, EngineID(*engine), EngineID(*replacement));
		return true;
	}
	if (action == "passcheck") {
		PrintPassDepot();
		return true;
	}
	if (action == "convert" && (argv.size() == 4 || (argv.size() == 5 && (argv[4] == "depots" || argv[4] == "firstplatform")))) {
		const std::optional<uint> number = ParseArg<uint>(argv[2]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1) || (argv[3] != "rail" && argv[3] != "plainrail")) return false;
		const CompanyID company = CompanyID(*number - 1);
		const std::string_view only = argv.size() == 5 ? argv[4] : "all";
		ActAs act(company);
		const RailType to = argv[3] == "plainrail" ? RAILTYPE_RAIL : TestRailType(company);
		LineGrantRailType grant(company, to);
		std::vector<TileIndex> tiles;
		if (only == "firstplatform") {
			for (const Station *st : Station::Iterate()) {
				if (st->owner != company) continue;
				for (const TileIndex tile : st->train_station) {
					if (!IsRailStationTile(tile) || GetStationIndex(tile) != st->index || GetRailType(tile) == to) continue;
					tiles.push_back(tile);
					break;
				}
			}
		} else {
			for (TileIndex tile(0); tile < Map::Size(); ++tile) {
				const RailType from = GetTileRailType(tile);
				if (from == INVALID_RAILTYPE || from == to || GetTileOwner(tile) != company || (only == "depots" && !IsRailDepotTile(tile))) continue;
				tiles.push_back(tile);
			}
		}
		uint converted = 0;
		uint failed = 0;
		for (const TileIndex tile : tiles) {
			const CommandCost done = Command<Commands::ConvertRail>::Do(DoCommandFlag::Execute, tile, tile, to, false);
			if (done.Succeeded()) {
				converted++;
			} else {
				failed++;
			}
		}
		IConsolePrint(CC_INFO, "convert,company {},to {},{},converted {},failed {}", *number, argv[3], only, converted, failed);
		return true;
	}
	if (action == "human" && argv.size() == 3) {
		const std::optional<uint> number = ParseArg<uint>(argv[2]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
		Company *c = Company::Get(CompanyID(*number - 1));
		/* An AI sells line vehicles waiting stopped in a depot, so a test takes its company over. */
		if (c->is_ai) AI::Stop(c->index);
		c->is_ai = false;
		IConsolePrint(CC_INFO, "line,company {} runs without its AI", *number);
		return true;
	}
	if (action == "board" && argv.size() >= 3) {
		const std::optional<uint> station = ParseArg<uint>(argv[2]);
		if (!station.has_value() || !Station::IsValidID(*station)) return false;
		PrintLineBoard(StationID(*station), argv.size() < 4 || argv[3] != "day");
		return true;
	}
	if (action == "play" && argv.size() == 3) {
		const std::optional<uint> number = ParseArg<uint>(argv[2]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
		SetLocalCompany(CompanyID(*number - 1));
		IConsolePrint(CC_INFO, "line,playing company {}", *number);
		return true;
	}
	if ((action == "ordrows" || action == "ttrows") && argv.size() >= 3) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		const std::string_view press = argv.size() > 3 ? argv[3] : std::string_view{};
		const std::optional<uint> row = argv.size() > 4 ? ParseArg<uint>(argv[4]) : std::nullopt;
		if (press == "row" && !row.has_value()) return false;
		extern void TestOrdersWindow(const Vehicle *v, std::string_view action, int row);
		extern void TestTimetableWindow(const Vehicle *v, int row);
		if (action == "ordrows") {
			TestOrdersWindow(v, press, row.value_or(0));
		} else {
			TestTimetableWindow(v, press == "row" ? static_cast<int>(*row) : -1);
		}
		return true;
	}
	if (action == "ordwin" && argv.size() == 3) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		ShowVehicleViewWindow(v);
		ShowOrdersWindow(v);
		auto print_widget = [](WindowClass cls, WindowNumber number, WidgetID widget, std::string_view name) {
			const Window *w = FindWindowById(cls, number);
			const NWidgetBase *nw = w != nullptr ? w->GetWidget<NWidgetBase>(widget) : nullptr;
			if (nw == nullptr || nw->current_x == 0 || !w->IsWidgetActiveInLayout(widget)) return;
			IConsolePrint(CC_INFO, "ordwin,{},{},{},{}x{}", name, w->left + nw->pos_x + static_cast<int>(nw->current_x) / 2, w->top + nw->pos_y + static_cast<int>(nw->current_y) / 2, nw->current_x, nw->current_y);
		};
		const Window *orders = FindWindowById(WindowClass::VehicleOrders, v->index);
		if (orders != nullptr) IConsolePrint(CC_INFO, "ordwin,window,{},{},{}x{}", orders->left, orders->top, orders->width, orders->height);
		static constexpr std::pair<WidgetID, std::string_view> ORDER_WIDGETS[] = {
			{WID_O_MAKE_LINE, "makeline"}, {WID_O_LINE, "line"}, {WID_O_ORDER_LIST, "list"},
			{WID_O_FULL_LOAD, "fullload"}, {WID_O_LINE_EDIT_STOPS, "editstops"}, {WID_O_LINE_LEAVE, "leave"},
		};
		for (const auto &[widget, name] : ORDER_WIDGETS) {
			print_widget(WindowClass::VehicleOrders, v->index, widget, name);
		}
		const Window *view = FindWindowById(WindowClass::VehicleView, v->index);
		if (view != nullptr) IConsolePrint(CC_INFO, "ordwin,view,{},{},{}x{}", view->left, view->top, view->width, view->height);
		print_widget(WindowClass::VehicleView, v->index, WID_VV_LINE, "badge");
		print_widget(WindowClass::MainToolbar, 0, WID_TN_VEHICLE_START + to_underlying(v->type), "toolbar");
		return true;
	}
	if (action == "make" && argv.size() == 3) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		ActAs act(v->owner);
		/* Posted as the GUI will, so the callback names the group and opens the line window. */
		const bool made_now = Command<Commands::MakeLine>::Post(STR_ERROR_LINE_CAN_T_CREATE, CommandCallback::MakeLine, v->index);
		const Line *made = LineOfVehicle(v);
		if (!made_now || made == nullptr) {
			IConsolePrint(CC_INFO, "line,make {} for {}", made_now ? "sent" : "refused", v->index);
			return true;
		}
		IConsolePrint(CC_INFO, "line,{},made,group {}", made->index, made->group);
		return true;
	}

	if (argv.size() < 3) return false;
	Line *line = LineArgument(argv[2]);
	if (line == nullptr || line->GetOwner() == INVALID_OWNER) {
		IConsolePrint(CC_ERROR, "line,no line {}", argv[2]);
		return true;
	}
	ActAs act(line->GetOwner());
	const LineID id = line->index;

	if (action == "rename" && argv.size() >= 6) {
		static constexpr std::string_view CHOICES[] = {"keep", "default", "own"};
		const std::optional<uint> number = ParseArg<uint>(argv[4]);
		const auto choice = std::ranges::find(CHOICES, argv[5]);
		if (!number.has_value() || choice == std::end(CHOICES)) return false;
		const std::string name{argv.size() > 6 ? argv[6] : std::string_view{}};
		if (Report("rename", Command<Commands::RenameLine>::Do(DoCommandFlag::Execute, id, std::string{argv[3]}, static_cast<uint16_t>(*number), static_cast<LineNameChoice>(choice - CHOICES), name))) PrintLineName(*line);
		return true;
	}
	if (action == "headmove" && argv.size() >= 4 && (argv[3] == "engine" || argv[3] == "away" || argv[3] == "sold")) {
		/* A depot move or sale that takes a member train's front engine off the front, with a moved head sold in the same tick when asked. */
		Train *head = nullptr;
		for (const LineVehicle &lv : line->vehicles) {
			Train *t = Train::GetIfValid(lv.vehicle);
			if (t == nullptr || !t->IsFrontEngine() || !t->IsChainInDepot()) continue;
			head = t;
			break;
		}
		if (head == nullptr) {
			IConsolePrint(CC_INFO, "line,headmove,{},no train in a depot", id);
			return true;
		}
		if (!head->vehstatus.Test(VehState::Stopped) && !Report("stop", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, head->index, false))) return true;
		CloseLineWindows(id);
		NewLineStopsWindow(*line, *head);
		/* One more of its model. Hung behind it, it takes the orders when the head moves to the back. With away, the head joins it and leaves nothing to take them. */
		const bool away = argv[3] == "away";
		const bool sold = argv[3] == "sold";
		const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, head->tile, head->engine_type, true, Engine::Get(head->engine_type)->GetDefaultCargoType(), ClientID::Invalid);
		const std::optional<VehicleID> other = built.GetResultData<VehicleID>();
		if (!Report("build", built) || !other.has_value()) return true;
		if (!away && !Report("hang", Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *other, head->GetLastUnit()->index, MoveRailVehicleFlags::None))) return true;
		const VehicleID old_head = head->index;
		const Train *next = head->GetNextUnit();
		const VehicleID dest = away ? Train::Get(*other)->GetLastUnit()->index : head->GetLastUnit()->index;
		if (!sold && !Report("move", Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, old_head, dest, MoveRailVehicleFlags::None))) return true;
		if (sold || (argv.size() > 4 && argv[4] == "sell")) {
			Report("sell", Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, head->tile, old_head, SellVehicleFlags::None, ClientID::Invalid));
		}
		const bool next_leads = next != nullptr && next->IsFrontEngine();
		const VehicleID new_head = next_leads ? next->index : VehicleID::Invalid();
		const Vehicle *shown = LineStopsVehicle(id);
		std::string records;
		for (const LineVehicle &lv : line->vehicles) records += fmt::format(" {}", lv.vehicle);
		IConsolePrint(CC_INFO, "line,headmove,{},old head {},new head {},member {},edits through {},records{}", id, old_head,
				next_leads ? fmt::format("{}", new_head) : std::string{"none"}, next_leads && IsLineMember(*line, new_head) ? "yes" : "no",
				shown == nullptr ? std::string{"closed"} : fmt::format("{}", shown->index), records);
		return true;
	}

	/* dep and every type times, so a line on another mode or mirrored switches to unmirrored Times first. */
	auto type_times = [&]() {
		const LinePlan &plan = line->Plan(plan_days == LineDays::End ? LineDays::Weekdays : plan_days);
		if (plan.typed && !plan.mirror) return;
		Report("mode times", Command<Commands::SetLineTimetable>::Do(DoCommandFlag::Execute, id, plan_days, LineTimetableMode::Times, LinePlanHeadway(plan), false, false));
	};
	if (action == "mode" && argv.size() >= 4) {
		LineTimetableMode mode = LineTimetableMode::End;
		uint16_t headway = LinePlanHeadway(line->Plan(LineDays::Weekdays));
		size_t next = 4;
		if (argv[3] == "fleet") mode = LineTimetableMode::Fleet;
		if (argv[3] == "times") mode = LineTimetableMode::Times;
		if (argv[3] == "headway" && argv.size() >= 5) {
			const std::optional<uint16_t> minutes = ParseArg<uint16_t>(argv[4]);
			if (!minutes.has_value()) return false;
			mode = LineTimetableMode::Headway;
			headway = *minutes;
			next = 5;
		}
		if (mode == LineTimetableMode::End) return false;
		const bool mirror = argv.size() > next && argv[next] == "mirror";
		Report("mode", Command<Commands::SetLineTimetable>::Do(DoCommandFlag::Execute, id, plan_days, mode, headway, mirror, false));
		return true;
	}
	if (action == "copy") {
		Report("copy", Command<Commands::SetLineTimetable>::Do(DoCommandFlag::Execute, id, plan_days, LineTimetableMode::Times, LinePlanHeadway(line->Plan(LineDays::Weekdays)), false, true));
		return true;
	}
	if (action == "route" && argv.size() == 4) {
		if (argv[3] != "loop" && argv[3] != "back" && argv[3] != "both") return false;
		const LineShape shape = argv[3] == "back" ? LineShape::ThereAndBack : LineShape::Loop;
		Report("route", Command<Commands::SetLineRoute>::Do(DoCommandFlag::Execute, id, shape, argv[3] == "both"));
		return true;
	}
	if (action == "orders") {
		PrintLineOrders(*line);
		return true;
	}
	if (action == "gui") {
		ShowLineWindow(id);
		PrintLineWindowWidgets(id);
		return true;
	}
	if (action == "stops") {
		const std::string_view press = argv.size() > 3 ? argv[3] : std::string_view{};
		const std::optional<uint> row = argv.size() > 4 ? ParseArg<uint>(argv[4]) : std::nullopt;
		if (press == "row" && !row.has_value()) return false;
		extern void TestLineStopsWindow(LineID line, std::string_view action, int row);
		TestLineStopsWindow(id, press, row.value_or(0));
		return true;
	}
	if (action == "press" && argv.size() >= 5) {
		const std::optional<int> x = ParseArg<int>(argv[3]);
		const std::optional<int> y = ParseArg<int>(argv[4]);
		if (!x.has_value() || !y.has_value()) return false;
		DragLineWindow(id, {*x, *y}, {*x, *y}, argv.size() > 5 && argv[5] == "ctrl");
		return true;
	}
	if (action == "drag" && argv.size() == 7) {
		std::array<int, 4> at{};
		for (size_t i = 0; i < at.size(); i++) {
			const std::optional<int> value = ParseArg<int>(argv[3 + i]);
			if (!value.has_value()) return false;
			at[i] = *value;
		}
		DragLineWindow(id, {at[0], at[1]}, {at[2], at[3]}, false);
		return true;
	}
	if (action == "wheel" && (argv.size() == 4 || argv.size() == 6)) {
		const std::optional<int> turns = ParseInteger<int>(argv[3]);
		if (!turns.has_value()) return false;
		if (argv.size() == 4) {
			WheelLineWindow(id, *turns);
			return true;
		}
		const std::optional<int> x = ParseArg<int>(argv[4]);
		const std::optional<int> y = ParseArg<int>(argv[5]);
		if (!x.has_value() || !y.has_value()) return false;
		WheelLineWindow(id, *turns, Point{*x, *y});
		return true;
	}
	if (action == "stopname" && argv.size() == 5) {
		const std::optional<uint> row = ParseArg<uint>(argv[3]);
		if (!row.has_value() || *row >= line->stops.size()) return false;
		const Station *st = Station::GetIfValid(line->stops[*row]);
		if (st == nullptr) return false;
		ActAs act(st->owner);
		Report("stopname", Command<Commands::RenameStation>::Do(DoCommandFlag::Execute, st->index, false, std::string{argv[4]}));
		return true;
	}
	if (action == "scroll" && argv.size() == 4) {
		const std::optional<int> row = ParseArg<int>(argv[3]);
		if (!row.has_value()) return false;
		ScrollLineStops(id, *row);
		return true;
	}
	if (action == "dep" && argv.size() >= 6) {
		type_times();
		const std::optional<uint> terminus = ParseArg<uint>(argv[3]);
		if (!terminus.has_value()) return false;
		const bool add = argv[4] == "add";
		for (size_t i = 5; i < argv.size(); i++) {
			const std::optional<uint16_t> minute = ParseClock(argv[i]);
			if (!minute.has_value()) return false;
			Report(fmt::format("dep {}", argv[i]), Command<Commands::EditLineDeparture>::Do(DoCommandFlag::Execute, id, plan_days, static_cast<uint8_t>(*terminus), add, *minute));
		}
		return true;
	}
	if (action == "every" && argv.size() == 7) {
		const std::optional<uint> terminus = ParseArg<uint>(argv[3]);
		const std::optional<uint16_t> first = ParseClock(argv[4]);
		const std::optional<uint16_t> last = ParseClock(argv[5]);
		const std::optional<uint> step = ParseArg<uint>(argv[6]);
		if (!terminus.has_value() || !first.has_value() || !last.has_value() || !step.has_value() || *step == 0) return false;
		type_times();
		const uint span = (*last + LINE_DAY_MINUTES - *first) % LINE_DAY_MINUTES;
		for (uint offset = 0; offset <= span; offset += *step) {
			const uint16_t minute = static_cast<uint16_t>((*first + offset) % LINE_DAY_MINUTES);
			Report(fmt::format("dep {}", LineClockText(minute)), Command<Commands::EditLineDeparture>::Do(DoCommandFlag::Execute, id, plan_days, static_cast<uint8_t>(*terminus), true, minute));
		}
		return true;
	}
	auto parse_period = [](std::string_view name) -> std::optional<LinePeriod> {
		if (name == "peak") return LinePeriod::Peak;
		if (name == "offpeak") return LinePeriod::OffPeak;
		if (name == "low") return LinePeriod::Low;
		if (name == "riders") return LinePeriod::End;
		return std::nullopt;
	};
	if (action == "freq" && argv.size() == 5) {
		const std::optional<LinePeriod> period = parse_period(argv[3]);
		const std::optional<uint16_t> minutes = argv[4] == "riders" ? LINE_BY_RIDERS : argv[4] == "max" ? LINE_EVERY_VEHICLE : ParseArg<uint16_t>(argv[4]);
		if (!period.has_value() || !minutes.has_value()) return false;
		Report("freq", Command<Commands::SetLineFrequency>::Do(DoCommandFlag::Execute, id, plan_days, *period, *minutes));
		return true;
	}
	if (action == "hours" && argv.size() == 6) {
		const std::optional<uint> from = ParseArg<uint>(argv[3]);
		const std::optional<uint> to = ParseArg<uint>(argv[4]);
		const std::optional<LinePeriod> period = parse_period(argv[5]);
		if (!from.has_value() || !to.has_value() || !period.has_value()) return false;
		uint32_t hours = 0;
		for (uint hour = *from; hour < *to; hour++) SetBit(hours, hour % 24);
		Report("hours", Command<Commands::SetLineHours>::Do(DoCommandFlag::Execute, id, plan_days, hours, *period));
		return true;
	}
	if (action == "window" && argv.size() == 5) {
		const std::optional<uint16_t> open = ParseClock(argv[3]);
		const std::optional<uint16_t> close = ParseClock(argv[4]);
		if (!open.has_value() || !close.has_value()) return false;
		Report("window", Command<Commands::SetLineWindow>::Do(DoCommandFlag::Execute, id, plan_days, *open, *close));
		return true;
	}
	if ((action == "join" || action == "leave") && argv.size() >= 4) {
		for (size_t i = 3; i < argv.size(); i++) {
			const std::optional<uint> vehicle = ParseArg<uint>(argv[i]);
			if (!vehicle.has_value()) return false;
			Report(action, Command<Commands::LineVehicle>::Do(DoCommandFlag::Execute, id, VehicleID(*vehicle), action == "join"));
		}
		return true;
	}
	if (action == "sell" && argv.size() == 4) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[3]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		/* Clones start at once, so stop one still in its depot to sell it. */
		if (v->IsInDepot() && !v->IsStoppedInDepot()) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
		Report("sell", Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, v->tile, v->index, SellVehicleFlags::None, ClientID::Invalid));
		return true;
	}
	if (action == "show" && argv.size() == 4) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[3]);
		const Vehicle *v = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		/* A dedicated server has no main window, where GetMainWindow stops the game. */
		Window *main = FindWindowById(WindowClass::MainWindow, 0);
		if (main == nullptr) return false;
		ShowVehicleViewWindow(v);
		ShowSchdispatchWindow(v);
		main->viewport->follow_vehicle = v->index;
		return true;
	}
	if (action == "clone" && argv.size() >= 5) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[3]);
		const std::optional<uint> count = ParseArg<uint>(argv[4]);
		Vehicle *source = vehicle.has_value() ? Vehicle::GetIfValid(*vehicle) : nullptr;
		if (source == nullptr || !source->IsPrimaryVehicle() || !count.has_value()) return false;
		const auto flags = argv.subspan(5);
		EngineID engine = EngineID::Invalid();
		const auto engine_flag = std::ranges::find(flags, "engine");
		if (engine_flag != flags.end()) {
			if (engine_flag + 1 == flags.end()) return false;
			const std::optional<uint> engine_id = ParseArg<uint>(*(engine_flag + 1));
			if (!engine_id.has_value() || !Engine::IsValidID(*engine_id) || Engine::Get(*engine_id)->type != source->type) return false;
			engine = EngineID(*engine_id);
		}
		const bool stopped = std::ranges::find(flags, "stopped") != flags.end();
		const bool copy = std::ranges::find(flags, "copy") != flags.end();
		/* A built model shares the source's orders, so copy goes with engine only as a mistake. */
		if (copy && engine != EngineID::Invalid()) return false;
		if (flags.size() != size_t{stopped} + size_t{copy} + (engine != EngineID::Invalid() ? 2 : 0)) return false;
		CloneOntoLine(*line, source, *count, !stopped, !copy, engine);
		return true;
	}
	if (action == "status") {
		PrintLineStatus(id);
		return true;
	}
	if (action == "shifts") {
		for (const LineShiftMiss &miss : LineShiftMisses(*line)) {
			std::string minutes;
			for (const uint16_t minute : miss.minutes) minutes += fmt::format(" {}", LineClockText(minute));
			IConsolePrint(CC_INFO, "line,{},shift {},{},{}{},{} workers,fix {}", id, DAY_KINDS[to_underlying(miss.days)], StationText(miss.stop), miss.home ? "ends" : "starts", minutes, miss.workers,
					miss.fix.has_value() ? fmt::format("{}-{}", LineClockText(miss.fix->open), LineClockText(miss.fix->close)) : "none");
		}
		return true;
	}
	if (action == "riders") {
		/* The runs the line keeps, two peep days, summed by vehicle, so two models on one line compare. A vehicle's
		 * latest run that counted nothing is left out, since riders and load count once it reaches the next terminus. */
		std::map<VehicleID, StateTicks> latest;
		for (const LineTaken &taken : line->taken) {
			if (taken.stayed_in) continue;
			auto [it, added] = latest.try_emplace(taken.vehicle, taken.left);
			if (!added) it->second = std::max(it->second, taken.left);
		}
		std::map<VehicleID, std::pair<uint, uint32_t>> by_vehicle;
		for (const LineTaken &taken : line->taken) {
			if (taken.stayed_in || (taken.riders == 0 && taken.load == 0 && taken.left == latest[taken.vehicle])) continue;
			auto &[runs, riders] = by_vehicle[taken.vehicle];
			runs++;
			riders += taken.riders;
		}
		for (const auto &[vehicle, totals] : by_vehicle) {
			const Vehicle *v = Vehicle::GetIfValid(vehicle);
			const std::string engine = v != nullptr ? fmt::format("engine {}", v->engine_type.base()) : "sold";
			IConsolePrint(CC_INFO, "riders,{},{},{},runs {},riders {}", id, vehicle, engine, totals.first, totals.second);
		}
		return true;
	}
	if (action == "fix" && argv.size() == 4) {
		if (!RunLineStatusFix(id, argv[3])) IConsolePrint(CC_ERROR, "line,{},no fix on row {}", id, argv[3]);
		return true;
	}
	if (action == "replace") {
		if (Report("replace", Command<Commands::ReplaceLineFleet>::Do(DoCommandFlag::Execute, id))) IConsolePrint(CC_INFO, "line,{},replace set", id);
		return true;
	}
	if (action == "late" && argv.size() == 5) {
		const std::optional<uint> vehicle = ParseArg<uint>(argv[3]);
		const std::optional<uint> minutes = ParseArg<uint>(argv[4]);
		LineVehicle *lv = vehicle.has_value() ? line->FindVehicle(VehicleID(*vehicle)) : nullptr;
		if (lv == nullptr || !minutes.has_value() || *minutes > 2 * LINE_DAY_MINUTES) return false;
		if (lv->idle != LineIdle::InDepot || lv->depot_leave == INVALID_STATE_TICKS) {
			IConsolePrint(CC_ERROR, "line,{},vehicle {} is not waiting in a depot for a departure", id, *vehicle);
			return true;
		}
		lv->depot_leave = lv->depot_leave + static_cast<Ticks>(*minutes * PEEP_TICKS_PER_MINUTE);
		IConsolePrint(CC_INFO, "line,{},vehicle {} now starts from its depot at {}", id, *vehicle, TickText(lv->depot_leave));
		return true;
	}
	if (action == "buy") {
		/* A trailing 'with <wagon> <count>' hangs that many wagons behind the engine before it joins. */
		const bool with_wagons = argv.size() >= 6 && argv[argv.size() - 3] == "with";
		const std::optional<uint> wagon = with_wagons ? ParseArg<uint>(argv[argv.size() - 2]) : std::nullopt;
		const std::optional<uint> wagons = with_wagons ? ParseArg<uint>(argv.back()) : std::nullopt;
		if (with_wagons && (!wagon.has_value() || !Engine::IsValidID(*wagon) || !wagons.has_value() || *wagons == 0 || *wagons > 16)) return false;
		if (with_wagons) argv = argv.first(argv.size() - 3);
		const Vehicle *member = FirstLineMember(*line);
		const std::optional<uint> engine = argv.size() > 3 ? ParseArg<uint>(argv[3]) : (member != nullptr ? std::optional<uint>{member->engine_type.base()} : std::nullopt);
		if (!engine.has_value() || !Engine::IsValidID(*engine) || argv.size() == 5 || argv.size() > 6) return false;
		const CargoType cargo = Engine::Get(*engine)->GetDefaultCargoType();
		const TileIndex window_depot = LineBuyDepot(id);
		if (argv.size() < 6 && window_depot != INVALID_TILE && !with_wagons) {
			Command<Commands::BuildVehicle>::Post(STR_ERROR_CAN_T_BUY_ROAD_VEHICLE, CommandCallback::BuildPrimaryVehicle, window_depot, EngineID(*engine), true, cargo, ClientID::Invalid);
			return true;
		}
		/* A headless game has no buy window, so the vehicle comes from the depot given or the one nearest the first vehicle. */
		const std::optional<uint> x = argv.size() == 6 ? ParseArg<uint>(argv[4]) : std::nullopt;
		const std::optional<uint> y = argv.size() == 6 ? ParseArg<uint>(argv[5]) : std::nullopt;
		if (argv.size() == 6 && (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY())) return false;
		const ClosestDepot nearest = argv.size() < 6 && member != nullptr ? member->FindClosestDepot() : ClosestDepot{};
		const TileIndex depot = argv.size() == 6 ? TileXY(*x, *y) : nearest.found ? nearest.location : INVALID_TILE;
		if (depot == INVALID_TILE) {
			IConsolePrint(CC_ERROR, "line,{},no buy window open and no depot near its first vehicle", id);
			return true;
		}
		const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, EngineID(*engine), true, cargo, ClientID::Invalid);
		const std::optional<VehicleID> bought = built.GetResultData<VehicleID>();
		if (!Report("buy", built) || !bought.has_value()) return true;
		for (uint n = 0; with_wagons && n < *wagons; n++) {
			const CommandCost wagon_built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, EngineID(*wagon), true, Engine::Get(*wagon)->GetDefaultCargoType(), ClientID::Invalid);
			const std::optional<VehicleID> wagon_id = wagon_built.GetResultData<VehicleID>();
			if (!Report("buy", wagon_built) || !wagon_id.has_value()) return true;
			if (!Report("buy", Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *wagon_id, *bought, MoveRailVehicleFlags::None))) return true;
		}
		if (!Report("join",Command<Commands::LineVehicle>::Do(DoCommandFlag::Execute, id, *bought, true))) return true;
		Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, *bought, false);
		IConsolePrint(CC_INFO, "line,{},bought {},engine {}", id, *bought, *engine);
		return true;
	}
	if (action == "delete") {
		Report("delete", Command<Commands::DeleteLine>::Do(DoCommandFlag::Execute, id));
		return true;
	}
	if (action == "cover" && argv.size() == 4) {
		const std::optional<uint> hours = ParseArg<uint>(argv[3]);
		if (!hours.has_value()) return false;
		PrintCover(*line, *hours);
		return true;
	}
	return false;
}

void RegisterPeepLineCommands()
{
	IConsole::CmdRegister("peeps_line", ConPeepsLine, ConHookPeepsTest);
}
