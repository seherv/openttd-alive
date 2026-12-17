/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_messages.cpp The messages at the foot of a line window: what keeps the line from running as timetabled, each with its fix. */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_line_cmd.h"
#include "peep_line_day.h"
#include "peep_line_field.h"
#include "peep_line_gui.h"
#include "peep_line_messages.h"
#include "peep_line_name.h"
#include "peep_loading.h"
#include "peep.h"
#include "../aircraft.h"
#include "../cargotype.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/geometry_func.hpp"
#include "../core/string_consumer.hpp"
#include "../date_func.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../dock_gui.h"
#include "../gfx_func.h"
#include "../group_cmd.h"
#include "../gui.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../palette_func.h"
#include "../rail.h"
#include "../rail_gui.h"
#include "../rail_map.h"
#include "../road.h"
#include "../road_gui.h"
#include "../road_map.h"
#include "../roadveh.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../toolbar_gui.h"
#include "../town.h"
#include "../train.h"
#include "../vehicle_base.h"
#include "../vehicle_func.h"
#include "../vehicle_gui.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
#include "../widgets/airport_widget.h"
#include "../widgets/dock_widget.h"
#include "../widgets/peep_line_widget.h"
#include "../widgets/rail_widget.h"
#include "../widgets/road_widget.h"
#include "../table/sprites.h"
#include "../table/strings.h"

#include <algorithm>
#include <optional>
#include <span>

#include "../safeguards.h"

/** How far from a terminus a depot counts as near enough to buy at, in tiles. */
static constexpr uint LINE_DEPOT_REACH = 64;
/** Messages on show at once. */
static constexpr int LINE_MESSAGE_ROWS = 3;

/** The button face of @p fix, a buy naming the line's vehicles as @p noun. */
static std::string LineFixLabel(LineFix fix, LineNoun noun)
{
	static constexpr StringID LABELS[] = {STR_NULL, STR_LINE_FIX_BUY, STR_LINE_FIX_BUILD_DEPOT, STR_LINE_FIX_ADD_DEPARTURE, STR_LINE_FIX_SHORTER_HEADWAY,
			STR_LINE_FIX_REMOVE_STOP, STR_LINE_FIX_SHOW, STR_LINE_FIX_SHOW, STR_LINE_REPLACE, STR_LINE_FIX_FIT_SUPPLY, STR_LINE_FIX_HOURS};
	static_assert(std::size(LABELS) == to_underlying(LineFix::End));
	if (fix == LineFix::Buy) return GetString(STR_LINE_FIX_BUY, LineNounText(noun, false));
	return GetString(LABELS[to_underlying(fix)]);
}

/** How messages name terminus @p t: its station, or on a loop run both ways the way, since both ways start at one stop. */
static std::string LineEndName(const Line &line, const LineStopNames &names, uint8_t t)
{
	return line.RunsBothWays() ? LineWayText(line, t, names) : names.Of(line.TerminusStation(t));
}

/** A wait as minutes under an hour, else hours. */
static std::string WaitText(int64_t minutes)
{
	if (minutes < 60) return GetString(STR_LINE_WAIT_MINUTES, minutes);
	return GetString(STR_LINE_WAIT_HOURS, (minutes + 30) / 60);
}

/** The cargoes the line's vehicles carry that their shared order at @p terminus loads, or with @p full those it waits to fill. */
static CargoTypes EndFreight(const Line &line, uint8_t terminus, bool full)
{
	CargoTypes freight{};
	const Vehicle *first = FirstLineMember(line);
	if (first == nullptr) return freight;
	const std::optional<VehicleOrderID> end = LineEndOrder(line, first, terminus);
	if (!end.has_value()) return freight;
	const Order &order = *first->GetOrder(*end);
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		for (const Vehicle *u = Vehicle::Get(lv.vehicle); u != nullptr; u = u->Next()) {
			if (u->cargo_cap == 0) continue;
			const bool loads = full ? IsFullLoadFor(order, u->cargo_type) : order.GetCargoLoadType(u->cargo_type) != OrderLoadType::NoLoad;
			if (loads) freight.Set(u->cargo_type);
		}
	}
	return freight;
}

/** A cargo a freight line loads at one end, and how its stop keeps up with the line. */
struct EndCargo {
	uint8_t terminus;
	CargoType cargo;
	uint64_t departures; ///< Departures a day that carry what reaches the stop for the line, 0 when none does.
	uint waiting;        ///< What waits there for the line's next stops now.
	uint load;           ///< What a departure carries: the fleet's mean, since whichever vehicle stands at the end takes it.
};

/** The cargoes the line's vehicles load at @p terminus. */
static std::vector<EndCargo> EndCargoes(const Line &line, uint8_t terminus)
{
	std::vector<EndCargo> cargoes;
	const Station *st = Station::GetIfValid(line.TerminusStation(terminus));
	const Vehicle *first = FirstLineMember(line);
	if (st == nullptr || first == nullptr) return cargoes;
	const std::optional<VehicleOrderID> end = LineEndOrder(line, first, terminus);
	const CargoTypes loaded = EndFreight(line, terminus, false);
	if (!end.has_value() || loaded.None()) return cargoes;
	CargoArray capacity{};
	uint members = 0;
	for (const LineVehicle &lv : line.vehicles) {
		if (!IsLineMember(line, lv.vehicle)) continue;
		members++;
		for (const Vehicle *u = Vehicle::Get(lv.vehicle); u != nullptr; u = u->Next()) {
			if (loaded.Test(u->cargo_type)) capacity[u->cargo_type] += u->cargo_cap;
		}
	}
	for (CargoType cargo : loaded) {
		const std::vector<StationID> next = LineNextCalls(first, *end, cargo);
		const uint64_t daily = StopDailyArrivals(st, cargo, next);
		const uint64_t departures = CeilDivT<uint64_t>(daily * members, capacity[cargo]);
		cargoes.push_back({terminus, cargo, departures, StopWaitingFor(st, cargo, next), CeilDivT<uint>(capacity[cargo], members)});
	}
	return cargoes;
}

/** What a freight line's ends load and wait to fill, worked out once per status build, since several rows read it. */
struct LineFreight {
	std::array<std::vector<EndCargo>, 2> cargoes;
	std::array<CargoTypes, 2> full{}; ///< The cargoes each end waits to fill.
};

/** What @p line's ends load, none on a line that carries passengers, since riders keep their timetable. */
static std::optional<LineFreight> LineFreightOf(const Line &line)
{
	if (LinePassengers(line).Any()) return std::nullopt;
	LineFreight freight;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		freight.cargoes[t] = EndCargoes(line, t);
		freight.full[t] = EndFreight(line, t, true);
	}
	return freight;
}

/** The cargo that needs the most departures a day at any end of @p line, @p terminus's on a tie, or none when nothing reaches its stops. */
static std::optional<EndCargo> MostNeeded(const Line &line, const LineFreight &freight, uint8_t terminus)
{
	std::optional<EndCargo> most;
	for (uint8_t i = 0; i < line.Termini(); i++) {
		for (const EndCargo &cargo : freight.cargoes[(terminus + i) % line.Termini()]) {
			if (cargo.departures > 0 && (!most.has_value() || cargo.departures > most->departures)) most = cargo;
		}
	}
	return most;
}

/** Width of the picture a message starts with, a square as tall as the row. */
static int MessagePictureWidth()
{
	return LineButtonHeight();
}

/** Width of every fix button, the widest one's, so the rows keep their columns whichever problems show. */
static int FixButtonWidth(LineNoun noun)
{
	uint width = 0;
	for (uint8_t fix = to_underlying(LineFix::None) + 1; fix < to_underlying(LineFix::End); fix++) {
		width = std::max(width, GetStringBoundingBox(LineFixLabel(static_cast<LineFix>(fix), noun)).width);
	}
	return width + WidgetDimensions::scaled.framerect.Horizontal() * 2;
}

static std::string_view LineFixName(LineFix fix)
{
	static constexpr std::string_view NAMES[] = {"none", "buy", "builddepot", "adddeparture", "shorterheadway", "removestop", "show", "showvehicle", "replace", "fitsupply", "hours"};
	static_assert(std::size(NAMES) == to_underlying(LineFix::End));
	return NAMES[to_underlying(fix)];
}

static EncodedString LineFixTooltip(const LineProblem &problem)
{
	switch (problem.fix) {
		case LineFix::Buy: return GetEncodedString(STR_LINE_FIX_BUY_TOOLTIP);
		case LineFix::BuildDepot: return GetEncodedString(STR_LINE_FIX_BUILD_DEPOT_TOOLTIP);
		case LineFix::AddDeparture: return GetEncodedString(STR_LINE_FIX_ADD_DEPARTURE_TOOLTIP, LineClockText(problem.minute));
		case LineFix::ShorterHeadway: return GetEncodedString(STR_LINE_FIX_SHORTER_HEADWAY_TOOLTIP, problem.minute);
		case LineFix::RemoveStop: return GetEncodedString(STR_LINE_FIX_REMOVE_STOP_TOOLTIP);
		case LineFix::Show: return GetEncodedString(STR_LINE_FIX_SHOW_TOOLTIP);
		case LineFix::ShowVehicle: return GetEncodedString(STR_LINE_FIX_SHOW_VEHICLE_TOOLTIP);
		case LineFix::Replace: return GetEncodedString(STR_LINE_REPLACE_TOOLTIP);
		case LineFix::FitSupply: return GetEncodedString(problem.full_load ? STR_LINE_FIX_FIT_SUPPLY_TOOLTIP : STR_LINE_FIX_FIT_SUPPLY_TIMES_TOOLTIP, problem.departures);
		case LineFix::Hours: return GetEncodedString(STR_LINE_FIX_HOURS_TOOLTIP, LineClockText(problem.hours.open), LineClockText(problem.hours.close));
		default: return GetEncodedString(STR_LINE_STATUS_TOOLTIP);
	}
}

/** Whether a depot at @p depot takes the line's vehicles: @p member's track or road type, else the line's. */
static bool DepotSuits(TileIndex depot, const Line &line, const Vehicle *member)
{
	if (member != nullptr) {
		switch (member->type) {
			case VehicleType::Train: return Train::From(member)->compatible_railtypes.Test(GetRailType(depot));
			case VehicleType::Road: return HasTileAnyRoadType(depot, RoadVehicle::From(member)->compatible_roadtypes);
			default: return true;
		}
	}
	switch (GetDepotVehicleType(depot)) {
		case VehicleType::Train: return line.rail_type == INVALID_RAILTYPE || GetRailTypeInfo(line.rail_type)->compatible_railtypes.Test(GetRailType(depot));
		/* Road or tram is what an empty line can tell, since a motorway type powers no depot's road. */
		case VehicleType::Road: return line.road_type == INVALID_ROADTYPE || GetRoadType(depot, GetRoadTramType(line.road_type)) != INVALID_ROADTYPE;
		default: return true;
	}
}

/** The line owner's depot or hangar nearest @p close_by that takes the line's vehicles, INVALID_TILE with none in reach. */
static TileIndex LineDepotNear(const Line &line, TileIndex close_by)
{
	const VehicleType vt = LineVehicleType(line);
	const Owner owner = line.GetOwner();
	const Vehicle *member = FirstLineMember(line);
	TileIndex best = INVALID_TILE;
	uint best_distance = LINE_DEPOT_REACH + 1;
	const auto consider = [&](TileIndex tile) {
		const uint distance = DistanceManhattan(tile, close_by);
		if (distance >= best_distance) return;
		best = tile;
		best_distance = distance;
	};
	if (vt == VehicleType::Aircraft) {
		for (const Station *st : Station::Iterate()) {
			if (st->owner != owner || !st->airport.HasHangar()) continue;
			if (!st->airport.IsModular()) {
				consider(st->airport.GetHangarTile(0));
				continue;
			}
			for (TileIndex hangar : st->airport.modular.hangars) {
				if (member == nullptr || CanLeaveModularHangar(st, hangar, member->engine_type)) consider(hangar);
			}
		}
		return best;
	}
	for (const Depot *d : Depot::Iterate()) {
		if (!IsTileOwner(d->xy, owner) || GetDepotVehicleType(d->xy) != vt) continue;
		if (!DepotSuits(d->xy, line, member)) continue;
		consider(d->xy);
	}
	return best;
}

/** Point @p problem at the depot nearest @p terminus to buy at, or at the terminus to build one. */
static void SetBuyFix(LineProblem &problem, const Line &line, uint8_t terminus)
{
	const Station *st = Station::GetIfValid(line.TerminusStation(terminus));
	if (st == nullptr) return;
	const TileIndex depot = LineDepotNear(line, st->xy);
	problem.terminus = terminus;
	problem.fix = depot != INVALID_TILE ? LineFix::Buy : LineFix::BuildDepot;
	problem.tile = depot != INVALID_TILE ? depot : st->xy;
}

/** What the last finished day of one kind carried. */
struct LineLastDay {
	uint runs = 0;
	uint32_t riders = 0;
	bool known = true; ///< The line has run such a day.
};

static LineLastDay LineLastDayOf(const Line &line, LineDays days)
{
	LineLastDay last;
	if (!line.freight && line.yesterday.kind != days) {
		const std::vector<LineKeptRun> &kept = line.kept_runs[to_underlying(days)];
		for (const LineKeptRun &run : kept) last.riders += run.riders;
		last.runs = static_cast<uint>(kept.size());
		last.known = !kept.empty();
		return last;
	}
	const int64_t yesterday = LineDayOf(line, _state_ticks) - 1;
	for (const LineTaken &entry : line.taken) {
		if (entry.stayed_in || LineDayOf(line, entry.departure.tick) != yesterday) continue;
		last.runs++;
		last.riders += entry.riders;
	}
	return last;
}

/** Whether @p entry left within the last peep day. */
static bool InLastLineDay(const LineTaken &entry)
{
	return entry.left != INVALID_STATE_TICKS && (_state_ticks - entry.left).AsTicks() <= static_cast<Ticks>(PEEP_TICKS_PER_DAY);
}

/** The busiest hour of departures from @p terminus over the last peep day, when it holds at least half the demand. */
static std::optional<uint16_t> BusiestHour(const Line &line, uint8_t terminus)
{
	std::vector<std::pair<uint16_t, uint32_t>> demand;
	uint32_t total = 0;
	for (const LineTaken &entry : line.taken) {
		if (entry.departure.terminus != terminus || !InLastLineDay(entry)) continue;
		const uint32_t wanted = entry.riders + entry.left_behind;
		demand.emplace_back(LineMinuteOf(entry.departure.tick), wanted);
		total += wanted;
	}
	if (total == 0) return std::nullopt;
	uint32_t best = 0;
	uint16_t best_start = 0;
	for (const auto &[start, unused] : demand) {
		uint32_t sum = 0;
		for (const auto &[minute, wanted] : demand) {
			if ((minute + LINE_DAY_MINUTES - start) % LINE_DAY_MINUTES < 60) sum += wanted;
		}
		if (sum <= best) continue;
		best = sum;
		best_start = start;
	}
	if (best * 2 < total) return std::nullopt;
	return best_start;
}

/** Add a departure after @p minute's from @p terminus, halfway to the one the left behind riders wait for, or to the close. */
static void SetAddDepartureFix(LineProblem &problem, const LinePlan &plan, uint8_t terminus, uint16_t minute)
{
	const uint8_t column = plan.mirror ? 0 : terminus;
	const std::vector<uint16_t> &times = plan.lists[column];
	if (times.empty()) return;
	const auto next = std::ranges::upper_bound(times, minute);
	const uint16_t following = next != times.end() ? *next : times.front();
	const uint window = plan.WindowMinutes();
	const uint offset = LineWindowOffset(plan, minute);
	const uint following_offset = LineWindowOffset(plan, following);
	uint end = window;
	if (window == LINE_DAY_MINUTES) end = following_offset > offset ? following_offset : following_offset + LINE_DAY_MINUTES;
	if (window != LINE_DAY_MINUTES && following_offset > offset && following_offset <= window) end = following_offset;
	if (end < offset + 10) return;
	problem.fix = LineFix::AddDeparture;
	problem.terminus = column;
	problem.minute = static_cast<uint16_t>((plan.open + offset + (end - offset) / 2 / 5 * 5) % LINE_DAY_MINUTES);
}

/** The fix for riders left behind @p minute's departure from @p terminus: run that period more often while the vehicles can. */
static void SetLeftBehindFix(LineProblem &problem, const Line &line, uint8_t terminus, uint16_t minute)
{
	const LinePlan &plan = line.Plan(problem.days);
	if (plan.typed) {
		SetAddDepartureFix(problem, plan, terminus, minute);
		return;
	}
	const LinePeriod period = plan.PeriodAt(minute);
	const uint16_t every = plan.fitted[to_underlying(period)];
	if (every == LINE_EVERY_VEHICLE || every <= LINE_MIN_INTERVAL) {
		SetBuyFix(problem, line, terminus);
		return;
	}
	problem.fix = LineFix::ShorterHeadway;
	problem.period = period;
	problem.minute = StepLineField(LineFieldKind::Frequency, every, -1);
}

/** Make @p problem's fix run @p fit departures a day from @p terminus. */
static void SetFitFix(LineProblem &problem, const LineFreight &freight, uint8_t terminus, uint64_t fit)
{
	problem.fix = LineFix::FitSupply;
	problem.terminus = terminus;
	problem.departures = static_cast<uint16_t>(fit);
	problem.full_load = std::ranges::any_of(freight.full, [](CargoTypes full) { return full.Any(); });
}

/**
 * The row for a terminus whose departures @p late shows left late on a full load of freight, when fewer departures a
 * day would carry what reaches the stops: the line's own rate of departures is then what keeps its vehicles waiting.
 * Its fix runs as many as the end and cargo that fill fastest need, since it stops the waiting at every end.
 */
static std::optional<LineProblem> SupplyProblem(const Line &line, const LineStopNames &names, const LineFreight &freight, uint8_t terminus, const LineTaken &late)
{
	if (freight.full[terminus].None()) return std::nullopt;
	const std::optional<EndCargo> most = MostNeeded(line, freight, terminus);
	if (!most.has_value()) return std::nullopt;
	const uint64_t fit = std::min<uint64_t>(most->departures, LINE_MAX_DAY_DEPARTURES);
	if (fit >= line.Plan(LineDays::Weekdays).runs.minutes[terminus].size()) return std::nullopt;
	const int64_t late_minutes = (late.left - late.departure.tick).AsTicks() / PEEP_TICKS_PER_MINUTE;
	const std::string end = LineEndName(line, names, terminus);
	const std::string vehicles = LineNounText(LineNounOf(line), true);
	const std::string wait = WaitText(late_minutes);
	std::string text;
	if (most->terminus == terminus) {
		text = GetString(STR_LINE_STATUS_SUPPLY, end, vehicles, wait, fit, CargoWord(most->cargo));
	} else if (line.RunsBothWays()) {
		/* Both ways start at one stop, so the other end is the other way. */
		text = GetString(STR_LINE_STATUS_SUPPLY_OTHER_WAY, end, vehicles, wait, fit, CargoWord(most->cargo));
	} else {
		text = GetString(STR_LINE_STATUS_SUPPLY_OTHER_END, end, vehicles, wait, fit, CargoWord(most->cargo), names.Of(line.TerminusStation(most->terminus)));
	}
	LineProblem problem{CargoSpec::Get(most->cargo)->GetCargoIcon(), std::move(text)};
	SetFitFix(problem, freight, terminus, fit);
	return problem;
}

/**
 * The row for a terminus of a freight line where a cargo needs more departures a day than run, once more of it waits
 * there than a departure carries. A fleet line runs what its vehicles can, so its fix buys one.
 */
static std::optional<LineProblem> PilingProblem(const Line &line, const LineStopNames &names, const LineFreight &freight, uint8_t terminus)
{
	const size_t run = line.Plan(LineDays::Weekdays).runs.minutes[terminus].size();
	/* Up to a departure's load gathers between departures that keep up. */
	std::optional<EndCargo> piling;
	for (const EndCargo &cargo : freight.cargoes[terminus]) {
		if (std::min<uint64_t>(cargo.departures, LINE_MAX_DAY_DEPARTURES) <= run || cargo.waiting <= cargo.load) continue;
		const bool more_loads = !piling.has_value() || static_cast<uint64_t>(cargo.waiting) * piling->load > static_cast<uint64_t>(piling->waiting) * cargo.load;
		if (more_loads) piling = cargo;
	}
	if (!piling.has_value()) return std::nullopt;
	const uint64_t fit = std::min<uint64_t>(piling->departures, LINE_MAX_DAY_DEPARTURES);
	const std::string end = LineEndName(line, names, terminus);
	LineProblem problem{CargoSpec::Get(piling->cargo)->GetCargoIcon(), GetString(STR_LINE_STATUS_PILING, end, piling->cargo, piling->waiting, fit)};
	if (LinePlanMode(line.Plan(LineDays::Weekdays)) == LineTimetableMode::Fleet) {
		SetBuyFix(problem, line, terminus);
	} else {
		SetFitFix(problem, freight, terminus, fit);
	}
	return problem;
}

/** The clock times @p minutes as a list, "06:00, 14:00 or 22:00". */
static std::string LineClocksText(std::span<const uint16_t> minutes)
{
	std::string times = LineClockText(minutes.front());
	for (const uint16_t minute : minutes.subspan(1)) {
		const bool last = minute == minutes.back();
		times = GetString(last ? STR_LINE_STATUS_TIMES_OR : STR_LINE_STATUS_TIMES, times, LineClockText(minute));
	}
	return times;
}

/** Let @p problem's button run @p line by @p hours, or add a departure alone when the line's own hours hold it. */
static void SetHoursFix(LineProblem &problem, const Line &line, const LineHours &hours)
{
	const LinePlan &plan = line.Plan(problem.days);
	problem.hours = hours;
	problem.terminus = plan.mirror ? 0 : hours.terminus;
	problem.minute = hours.departure.value_or(0);
	const bool same_hours = hours.open == plan.open && hours.close == plan.close;
	problem.fix = same_hours ? LineFix::AddDeparture : LineFix::Hours;
}

std::vector<LineUncovered> LineUncoveredOn(const Line &line, LineDays days)
{
	if (LineMemberCount(line) == 0) return {};
	return LineUncoveredDepartures(line.Plan(days));
}

/** Whether what @p line's @p days cannot run is worth a message while the window shows @p tab: a festival far off is not. */
static bool ShowsPlanProblems(const Line &line, LineDays days, LineDays tab)
{
	if (line.freight) return days == LineDays::Weekdays;
	if (days != LineDays::Festival || days == tab || days == line.today.kind) return true;
	return std::ranges::find(line.ahead, days) != line.ahead.end();
}

/** When an edit of @p line's @p days starts running, as "Timetable changes run from Saturday". */
static std::string EditWaitsText(const Line &line, LineDays days)
{
	if (line.freight || line.ahead.front() == days) return GetString(STR_LINE_FROM_TOMORROW);
	const auto next = std::ranges::find(line.ahead, days);
	if (next == line.ahead.end()) {
		/* Festivals can take all of the week ahead's weekend. */
		static constexpr StringID FAR_OFF[] = {STR_LINE_FROM_FREE_WEEKDAY, STR_LINE_FROM_FREE_WEEKEND, STR_LINE_FROM_FESTIVAL};
		return GetString(FAR_OFF[to_underlying(days)]);
	}
	const int64_t day = line.today.number + 1 + (next - line.ahead.begin());
	return GetString(STR_LINE_FROM_WEEKDAY, STR_LINE_WEEKDAY_MON + LineWeekday(day));
}

/** Add the rows about the plan of @p tab itself: an edit that waits for its day, and when the next festival comes. */
static void AddPlanNews(std::vector<LineProblem> &problems, const Line &line, LineDays tab)
{
	if (LineEditWaits(line, tab)) {
		LineProblem &waits = problems.emplace_back(SPR_LINE_CLOCK, EditWaitsText(line, tab));
		waits.news = true;
		waits.days = tab;
	}
	if (tab != LineDays::Festival) return;
	const std::optional<LineFestival> festival = NextLineFestival(line);
	if (!festival.has_value()) return;
	std::string text = festival->running ? GetString(STR_LINE_FESTIVAL_NOW, festival->town) : GetString(STR_LINE_FESTIVAL_NEXT, festival->town, FestivalDayText(festival->day));
	LineProblem &comes = problems.emplace_back(SPR_LINE_CLOCK, std::move(text));
	comes.news = true;
	comes.days = tab;
}

/** Add the departures of @p days the line has no vehicle for, a message an end, and those no driver works at. */
static void AddUncovered(std::vector<LineProblem> &problems, const Line &line, const LineStopNames &names, LineDays days)
{
	const std::vector<LineUncovered> uncovered = LineUncoveredOn(line, days);
	if (uncovered.empty()) return;
	const LinePlan &plan = line.Plan(days);
	const LineNoun noun = LineNounOf(line);
	const LineLastDay last = LineLastDayOf(line, days);
	const uint32_t per_run = std::max<uint32_t>(1, last.runs == 0 ? 0 : last.riders / last.runs);
	for (uint8_t t = 0; t < line.Termini(); t++) {
		std::vector<uint16_t> minutes;
		for (const LineUncovered &u : uncovered) {
			if (u.terminus == t && !u.no_drivers) minutes.push_back(u.minute);
		}
		if (minutes.empty()) continue;
		const uint16_t first = *std::ranges::min_element(minutes, {}, [&](uint16_t minute) { return LineWindowOffset(plan, minute); });
		const std::string end = LineEndName(line, names, t);
		std::string text = minutes.size() == 1
				? GetString(STR_LINE_STATUS_UNCOVERED_ONE, end, LineClockText(first), LineNounText(noun, false))
				: GetString(STR_LINE_STATUS_UNCOVERED, end, LineClockText(first), minutes.size() - 1, LineNounText(noun, false));
		LineProblem &problem = problems.emplace_back(VehicleTypePicture(SPR_LINE_BUY_TRAIN, LineVehicleType(line)), std::move(text), per_run * static_cast<uint32_t>(minutes.size()));
		problem.days = days;
		SetBuyFix(problem, line, t);
	}

	const LineDriverHours drivers = LineDriverHoursOf(line);
	const bool opens_before = (plan.open + LINE_DAY_MINUTES - drivers.open) % LINE_DAY_MINUTES >= drivers.minutes;
	std::array<uint32_t, 2> driverless{}; ///< Departures before the drivers start, and after they stop.
	for (const LineUncovered &u : uncovered) {
		if (!u.no_drivers) continue;
		const bool before = opens_before && LineWindowOffset(plan, u.minute) < LineWindowOffset(plan, drivers.open);
		driverless[before ? 0 : 1]++;
	}
	const std::array<std::string, 2> texts = {
		GetString(STR_LINE_STATUS_NO_DRIVERS_BEFORE, LineClockText(drivers.open)),
		GetString(STR_LINE_STATUS_NO_DRIVERS_AFTER, LineClockText(drivers.open + drivers.minutes)),
	};
	for (size_t i = 0; i < driverless.size(); i++) {
		if (driverless[i] == 0) continue;
		LineProblem &problem = problems.emplace_back(SPR_LINE_CLOCK_LATE, texts[i], per_run * driverless[i]);
		problem.days = days;
	}
}

static StringID LineDaysName(LineDays days)
{
	return STR_LINE_DAYS_WEEKDAYS + to_underlying(days);
}

/**
 * What keeps @p line from running as timetabled, worst first, from coverage, demand, route and running. Each is about
 * one of its plans or the whole line, and those of the plan @p tab come before the other plans'.
 */
static LineStatus BuildLineStatus(const Line &line, const LineStopNames &names, LineDays tab)
{
	LineStatus status;
	if (line.stops.size() < 2) {
		status.empty = GetString(STR_LINE_STATUS_NO_STOPS);
		return status;
	}
	const VehicleType vt = LineVehicleType(line);
	const uint members = LineMemberCount(line);
	std::vector<LineProblem> &problems = status.problems;
	const LineNoun noun = LineNounOf(line);
	const SpriteID buy_picture = VehicleTypePicture(SPR_LINE_BUY_TRAIN, vt);
	const CargoTypes passengers = LinePassengers(line);
	const SpriteID riders_picture = passengers.Any() ? CargoSpec::Get(*passengers.begin())->GetCargoIcon() : SPR_CARGO_PASSENGERS;

	for (size_t i = 0; i < line.stops.size(); i++) {
		const Station *st = Station::GetIfValid(line.stops[i]);
		if (st == nullptr || LineStopServesType(st->index, vt)) continue;
		if (std::find(line.stops.begin(), line.stops.begin() + i, line.stops[i]) != line.stops.begin() + i) continue;
		LineProblem &problem = problems.emplace_back(SPR_WARNING_SIGN, GetString(STR_LINE_STATUS_NO_STOP, names.Of(st->index)));
		problem.severe = true;
		problem.fix = LineFix::Show;
		problem.tile = st->xy;
	}

	if (members == 0) {
		LineProblem &problem = problems.emplace_back(buy_picture, GetString(STR_LINE_STATUS_NO_VEHICLES, LineNounText(noun, true)));
		problem.severe = true;
		SetBuyFix(problem, line, 0);
	} else {
		for (LineDays days : {LineDays::Weekdays, LineDays::Weekend, LineDays::Festival}) {
			if (ShowsPlanProblems(line, days, tab)) AddUncovered(problems, line, names, days);
		}
	}
	AddPlanNews(problems, line, tab);

	/* A vehicle lost between two of the line's stops says which leg has no way. One lost elsewhere is shown itself. */
	std::vector<std::pair<StationID, StationID>> no_way;
	for (const LineVehicle &lv : line.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v == nullptr || !IsLineMember(line, lv.vehicle) || !v->vehicle_flags.Test(VehicleFlag::PathfinderLost)) continue;
		const StationID heading = v->current_order.IsType(OT_GOTO_STATION) ? v->current_order.GetDestination().ToStationID() : StationID::Invalid();
		const StationID from = v->last_station_visited;
		const bool on_leg = Station::IsValidID(heading) && Station::IsValidID(from) && from != heading && std::ranges::find(line.stops, heading) != std::ranges::end(line.stops) && std::ranges::find(line.stops, from) != std::ranges::end(line.stops);
		if (!on_leg) {
			LineProblem &problem = problems.emplace_back(SPR_WARNING_SIGN, GetString(STR_LINE_STATUS_LOST, v->index));
			problem.fix = LineFix::ShowVehicle;
			problem.vehicle = v->index;
			continue;
		}
		if (std::ranges::find(no_way, std::pair{from, heading}) != std::ranges::end(no_way)) continue;
		no_way.emplace_back(from, heading);
		LineProblem &problem = problems.emplace_back(SPR_WARNING_SIGN, GetString(STR_LINE_STATUS_NO_WAY, names.Of(from), names.Of(heading)));
		problem.severe = true;
		problem.fix = LineFix::Show;
		problem.tile = Station::Get(heading)->xy;
	}

	const std::optional<LineFreight> freight = LineFreightOf(line);
	for (uint8_t t = 0; t < line.Termini(); t++) {
		const LineTaken *worst_behind = nullptr;
		const LineTaken *worst_late = nullptr;
		for (const LineTaken &entry : line.taken) {
			if (entry.departure.terminus != t || !InLastLineDay(entry)) continue;
			if (entry.left_behind >= LINE_SHOWN_LEFT_BEHIND && (worst_behind == nullptr || entry.left_behind > worst_behind->left_behind)) worst_behind = &entry;
			if (entry.cause != LineLateCause::None && (worst_late == nullptr || entry.left - entry.departure.tick > worst_late->left - worst_late->departure.tick)) worst_late = &entry;
		}
		const std::string end = LineEndName(line, names, t);
		if (worst_behind != nullptr) {
			const uint16_t minute = LineMinuteOf(worst_behind->departure.tick);
			const std::optional<uint16_t> hour = BusiestHour(line, t);
			const uint32_t left_behind = worst_behind->left_behind;
			std::string text;
			if (line.RunsBothWays()) {
				text = hour.has_value()
						? GetString(STR_LINE_STATUS_LEFT_BEHIND_WAY_HINT, left_behind, LineClockText(minute), end, LineClockText(*hour), LineClockText((*hour + 60) % LINE_DAY_MINUTES))
						: GetString(STR_LINE_STATUS_LEFT_BEHIND_WAY, left_behind, LineClockText(minute), end);
			} else {
				text = hour.has_value()
						? GetString(STR_LINE_STATUS_LEFT_BEHIND_HINT, left_behind, end, LineClockText(minute), LineClockText(*hour), LineClockText((*hour + 60) % LINE_DAY_MINUTES))
						: GetString(STR_LINE_STATUS_LEFT_BEHIND, left_behind, end, LineClockText(minute));
			}
			LineProblem &problem = problems.emplace_back(riders_picture, std::move(text), worst_behind->left_behind);
			problem.days = LineKindOf(line, LineDayOf(line, worst_behind->departure.tick));
			SetLeftBehindFix(problem, line, t, minute);
		}
		const bool loading_late = worst_late != nullptr && worst_late->cause == LineLateCause::Loading;
		std::optional<LineProblem> supply = loading_late && freight.has_value() ? SupplyProblem(line, names, *freight, t, *worst_late) : std::nullopt;
		if (supply.has_value()) {
			problems.push_back(std::move(*supply));
		} else if (worst_late != nullptr) {
			const int64_t late_minutes = (worst_late->left - worst_late->departure.tick).AsTicks() / PEEP_TICKS_PER_MINUTE;
			const StringID text = worst_late->cause == LineLateCause::ArrivedLate ? STR_LINE_STATUS_LATE_ARRIVED : STR_LINE_STATUS_LATE_LOADING;
			LineProblem &problem = problems.emplace_back(SPR_LINE_CLOCK_LATE, GetString(text, end, LineClockText(LineMinuteOf(worst_late->departure.tick)), late_minutes));
			problem.days = LineKindOf(line, LineDayOf(line, worst_late->departure.tick));
			if (IsLineMember(line, worst_late->vehicle)) {
				problem.fix = LineFix::ShowVehicle;
				problem.vehicle = worst_late->vehicle;
			}
		}
		std::optional<LineProblem> piling = freight.has_value() ? PilingProblem(line, names, *freight, t) : std::nullopt;
		if (piling.has_value()) problems.push_back(std::move(*piling));
	}

	if (members > 0 && passengers.Any()) {
		for (const LineShiftMiss &miss : LineShiftMisses(line)) {
			const StringID text = miss.home ? STR_LINE_STATUS_SHIFT_NO_WAY_HOME : STR_LINE_STATUS_SHIFT_MISSED;
			LineProblem &problem = problems.emplace_back(SPR_LINE_CLOCK_LATE, GetString(text, miss.workers, names.Of(miss.stop), LineClocksText(miss.minutes)), miss.workers);
			problem.days = miss.days;
			if (miss.fix.has_value()) SetHoursFix(problem, line, *miss.fix);
		}
	}

	/* A stop's boardings count only passengers. */
	if (members > 0 && line.stops.size() > 2 && passengers.Any()) {
		const int64_t unused_ticks = static_cast<int64_t>(LINE_UNUSED_STOP_DAYS) * PEEP_TICKS_PER_DAY;
		for (const LineBoarded &boarded : line.boarded) {
			if (boarded.tick == INVALID_STATE_TICKS || (_state_ticks - boarded.tick).AsTicks() < unused_ticks) continue;
			if (std::ranges::find(line.stops, boarded.station) == line.stops.end()) continue;
			LineProblem &problem = problems.emplace_back(riders_picture, GetString(STR_LINE_STATUS_UNUSED_STOP, names.Of(boarded.station)));
			problem.fix = LineFix::RemoveStop;
			problem.station = boarded.station;
		}
	}

	uint old = 0;
	for (const LineVehicle &lv : line.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(lv.vehicle);
		if (v != nullptr && IsLineMember(line, lv.vehicle) && v->age > v->max_age) old++;
	}
	if (old > 0) {
		LineProblem &problem = problems.emplace_back(VehicleTypePicture(SPR_REPLACE_TRAIN, vt), GetString(STR_LINE_STATUS_OLD, old));
		problem.fix = LineFix::Replace;
	}

	if (problems.empty()) {
		const LineLastDay last = LineLastDayOf(line, tab);
		const bool counts_riders = !freight.has_value() && last.known;
		status.empty = counts_riders ? GetString(STR_LINE_STATUS_ALL_COVERED, last.riders, LineLastDayText(line, tab)) : GetString(STR_LINE_STATUS_ALL_COVERED_FREIGHT);
		return status;
	}
	const auto other_days = [&](const LineProblem &problem) { return problem.days != LineDays::End && problem.days != tab; };
	std::ranges::stable_sort(problems, [&](const LineProblem &a, const LineProblem &b) {
		if (a.news != b.news) return a.news;
		if (a.severe != b.severe) return a.severe;
		if (other_days(a) != other_days(b)) return other_days(b);
		return a.lost > b.lost;
	});
	for (LineProblem &problem : problems) {
		if (other_days(problem)) problem.text = GetString(STR_LINE_STATUS_OTHER_DAYS, LineDaysName(problem.days), problem.text);
	}
	return status;
}

/** Open the depot tool of the line's vehicle type over @p tile, on the member's track or road type. */
static void ShowLineDepotTool(const Line &line, TileIndex tile)
{
	const Vehicle *member = FirstLineMember(line);
	Window *toolbar = nullptr;
	WidgetID depot_widget = -1;
	switch (LineVehicleType(line)) {
		case VehicleType::Train:
			toolbar = ShowBuildRailToolbar(member != nullptr ? *Train::From(member)->railtypes.begin() : line.rail_type != INVALID_RAILTYPE ? line.rail_type : _last_built_railtype);
			depot_widget = WID_RAT_BUILD_DEPOT;
			break;
		case VehicleType::Road:
			toolbar = ShowBuildRoadToolbar(member != nullptr ? RoadVehicle::From(member)->roadtype : line.road_type != INVALID_ROADTYPE ? line.road_type : _last_built_roadtype);
			depot_widget = WID_ROT_DEPOT;
			break;
		case VehicleType::Ship:
			toolbar = ShowBuildDocksToolbar();
			depot_widget = WID_DT_DEPOT;
			break;
		case VehicleType::Aircraft:
			toolbar = ShowBuildAirToolbar();
			depot_widget = WID_AT_HANGAR;
			break;
		default:
			return;
	}
	ScrollMainWindowToTile(tile);
	if (toolbar != nullptr && !toolbar->IsWidgetLowered(depot_widget)) toolbar->OnHotkey(depot_widget);
}

void BuyForLine(const Line &line, uint8_t terminus)
{
	LineProblem problem;
	SetBuyFix(problem, line, terminus);
	if (problem.fix == LineFix::Buy) ShowBuildVehicleWindowForLine(problem.tile, LineVehicleType(line), line.index);
	if (problem.fix == LineFix::BuildDepot) ShowLineDepotTool(line, problem.tile);
}

static void RunLineFix(const Line &line, const LineProblem &problem)
{
	switch (problem.fix) {
		case LineFix::Buy:
			if (IsDepotTile(problem.tile) && GetTileOwner(problem.tile) == line.GetOwner()) {
				ShowBuildVehicleWindowForLine(problem.tile, LineVehicleType(line), line.index);
			} else {
				ShowLineDepotTool(line, problem.tile);
			}
			break;
		case LineFix::BuildDepot:
			ShowLineDepotTool(line, problem.tile);
			break;
		case LineFix::AddDeparture:
			Command<Commands::EditLineDeparture>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, problem.days, problem.terminus, true, problem.minute);
			break;
		case LineFix::Hours:
			Command<Commands::SetLineWindow>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, problem.days, problem.hours.open, problem.hours.close);
			if (problem.hours.departure.has_value()) {
				Command<Commands::EditLineDeparture>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, problem.days, problem.terminus, true, problem.minute);
			}
			break;
		case LineFix::ShorterHeadway:
			Command<Commands::SetLineFrequency>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, problem.days, problem.period, problem.minute);
			break;
		case LineFix::RemoveStop:
			RemoveLineStop(line, problem.station, 0);
			break;
		case LineFix::Show:
			ScrollMainWindowToTile(problem.tile);
			break;
		case LineFix::ShowVehicle: {
			const Vehicle *v = Vehicle::GetIfValid(problem.vehicle);
			if (v != nullptr) ScrollMainWindowTo(v->x_pos, v->y_pos, v->z_pos);
			break;
		}
		case LineFix::Replace:
			Command<Commands::ReplaceLineFleet>::Post(STR_ERROR_LINE_CAN_T_REPLACE, line.index);
			break;
		case LineFix::FitSupply:
			Command<Commands::FitLineDepartures>::Post(STR_ERROR_LINE_CAN_T_CHANGE_TIMETABLE, line.index, problem.terminus, problem.departures);
			break;
		default:
			break;
	}
}

/** Whether a fix changes the line, so only its owner gets the button. */
static bool LineFixEdits(LineFix fix)
{
	return fix != LineFix::Show && fix != LineFix::ShowVehicle;
}

/* The rows. */

int LineMessages::Height()
{
	return LINE_MESSAGE_ROWS * LineButtonHeight() + (LINE_MESSAGE_ROWS - 1) * WidgetDimensions::scaled.bevel.top + WidgetDimensions::scaled.bevel.Vertical();
}

/** Row @p i of those on show in @p r, with a rule's width between two. */
static Rect MessageRow(const Rect &r, int i)
{
	const Rect area = r.Shrink(WidgetDimensions::scaled.bevel);
	const int top = area.top + i * (LineButtonHeight() + WidgetDimensions::scaled.bevel.top);
	return area.WithY(top, top + LineButtonHeight() - 1);
}

static Rect FixButton(const Rect &row, const Line &line)
{
	return row.WithWidth(FixButtonWidth(LineNounOf(line)), _current_text_dir != TD_RTL);
}

void LineMessages::Build(const Line &line, const LineStopNames &names, LineDays tab)
{
	this->status = BuildLineStatus(line, names, tab);
	Scrollbar &bar = *this->host.GetScrollbar(WID_LP_MESSAGES_SCROLLBAR);
	bar.SetCapacity(LINE_MESSAGE_ROWS);
	bar.SetCount(this->status.problems.size());
	this->host.SetWidgetDirty(WID_LP_MESSAGES_SCROLLBAR);
}

int LineMessages::First() const
{
	return static_cast<int>(this->host.GetScrollbar(WID_LP_MESSAGES_SCROLLBAR)->GetPosition());
}

/** Whether @p problem gets its button: a view fix for anyone, an edit only for the owner. */
bool LineMessages::ShowsFix(const LineProblem &problem, const Line &line) const
{
	return problem.fix != LineFix::None && (line.GetOwner() == _local_company || !LineFixEdits(problem.fix));
}

/** The message under window point @p pt in @p r, -1 for none. */
int LineMessages::AtPoint(Point pt, const Rect &r) const
{
	for (int i = 0; i < LINE_MESSAGE_ROWS; i++) {
		const int at = this->First() + i;
		if (at < static_cast<int>(this->status.problems.size()) && MessageRow(r, i).Contains(pt)) return at;
	}
	return -1;
}

void LineMessages::Draw(const Rect &r, const Line &line) const
{
	DrawFrameRect(r, Colours::Grey, {FrameFlag::Lowered, FrameFlag::Darkened});
	GfxFillRect(r.Shrink(WidgetDimensions::scaled.bevel), BOARD_GROUND);
	const bool rtl = _current_text_dir == TD_RTL;
	const int text_height = GetCharacterHeight(FontSize::Normal);
	const int gap = WidgetDimensions::scaled.hsep_wide;
	const auto picture_box = [&](const Rect &row) { return row.Indent(gap / 2, rtl).WithWidth(MessagePictureWidth(), rtl); };
	const auto text_box = [&](const Rect &row) { return row.Indent(gap / 2 + MessagePictureWidth() + gap, rtl).Indent(gap, !rtl).CentreToHeight(text_height); };
	for (int i = 1; i < LINE_MESSAGE_ROWS; i++) {
		const Rect row = MessageRow(r, i);
		GfxFillRect(row.left, row.top - WidgetDimensions::scaled.bevel.top, row.right, row.top - 1, BOARD_RULE);
	}
	if (this->status.problems.empty()) {
		const Rect row = MessageRow(r, 0);
		const Rect box = picture_box(row);
		const int mark = ScaleGUITrad(5);
		const int mark_left = CentreBounds(box.left, box.right, mark);
		if (line.stops.size() >= 2) GfxFillRect(box.CentreToHeight(mark).WithX(mark_left, mark_left + mark - 1), PC_GREEN);
		DrawString(text_box(row), this->status.empty, BOARD_TEXT);
		return;
	}
	for (int i = 0; i < LINE_MESSAGE_ROWS; i++) {
		const int at = this->First() + i;
		if (at >= static_cast<int>(this->status.problems.size())) break;
		const LineProblem &problem = this->status.problems[at];
		const Rect row = MessageRow(r, i);
		Rect text = text_box(row);
		if (this->ShowsFix(problem, line)) {
			const Rect button = FixButton(row, line);
			DrawFrameRect(button, Colours::Grey, at == this->pressed ? FrameFlags{FrameFlag::Lowered} : FrameFlags{});
			DrawString(button.Shrink(WidgetDimensions::scaled.framerect).CentreToHeight(text_height), LineFixLabel(problem.fix, LineNounOf(line)), TextColour::Black, AlignmentH::Centre);
			text = text.Indent(button.Width(), !rtl);
		}
		DrawLinePicture(problem.picture, PAL_NONE, picture_box(row));
		DrawString(text, problem.text, problem.severe ? BOARD_WHITE : BOARD_TEXT);
	}
}

void LineMessages::Click(Point pt, const Line &line)
{
	const Rect r = this->host.GetWidget<NWidgetBase>(WID_LP_MESSAGES)->GetCurrentRect();
	const int at = this->AtPoint(pt, r);
	if (at < 0) return;
	const LineProblem problem = this->status.problems[at];
	if (!this->ShowsFix(problem, line) || !FixButton(MessageRow(r, at - this->First()), line).Contains(pt)) return;
	this->pressed = at;
	this->host.SetWidgetDirty(WID_LP_MESSAGES);
	this->host.SetTimeout();
	RunLineFix(line, problem);
}

void LineMessages::Timeout()
{
	if (this->pressed < 0) return;
	this->pressed = -1;
	this->host.SetWidgetDirty(WID_LP_MESSAGES);
}

EncodedString LineMessages::Tooltip(Point pt, const Line &line) const
{
	const Rect r = this->host.GetWidget<NWidgetBase>(WID_LP_MESSAGES)->GetCurrentRect();
	const int at = this->AtPoint(pt, r);
	if (at < 0) return GetEncodedString(STR_LINE_STATUS_TOOLTIP);
	const LineProblem &problem = this->status.problems[at];
	const bool on_button = this->ShowsFix(problem, line) && FixButton(MessageRow(r, at - this->First()), line).Contains(pt);
	return on_button ? LineFixTooltip(problem) : GetEncodedString(STR_LINE_STATUS_ROW_TOOLTIP, problem.text);
}

void LineMessages::Print(const Line &line) const
{
	if (this->status.problems.empty()) IConsolePrint(CC_INFO, "lineempty,status,{}", this->status.empty);
	const Rect r = this->host.GetWidget<NWidgetBase>(WID_LP_MESSAGES)->GetCurrentRect();
	for (int i = 0; i < static_cast<int>(this->status.problems.size()); i++) {
		const LineProblem &problem = this->status.problems[i];
		const int row = i - this->First();
		const bool shown = row >= 0 && row < LINE_MESSAGE_ROWS && this->ShowsFix(problem, line);
		const Rect button = FixButton(MessageRow(r, row), line);
		const Point at = shown ? Point{this->host.left + (button.left + button.right) / 2, this->host.top + (button.top + button.bottom) / 2} : Point{-1, -1};
		IConsolePrint(CC_INFO, "linefix,{},{},{},{},{},lost {},{}", i, at.x, at.y, LineFixName(problem.fix), problem.severe ? "severe" : "warn", problem.lost, problem.text);
	}
}

std::unique_ptr<NWidgetBase> MakeLineMessages()
{
	static constexpr std::initializer_list<NWidgetPart> parts = {
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_PANEL, Colours::Grey, WID_LP_MESSAGES), SetFill(1, 0), SetResize(1, 0), SetScrollbar(WID_LP_MESSAGES_SCROLLBAR), EndContainer(),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LP_MESSAGES_SCROLLBAR),
				NWidget(WWT_RESIZEBOX, Colours::Grey),
			EndContainer(),
		EndContainer(),
	};
	return MakeNWidgets(parts, nullptr);
}

void PrintLineStatus(LineID line_id)
{
	const Line *line = Line::GetIfValid(line_id);
	if (line == nullptr) return;
	const LineStatus status = BuildLineStatus(*line, LineStopNames(*line), line->today.kind);
	if (status.problems.empty()) IConsolePrint(CC_INFO, "linestatus,{},empty,{}", line_id, status.empty);
	for (size_t i = 0; i < status.problems.size(); i++) {
		const LineProblem &problem = status.problems[i];
		std::string at = problem.fix == LineFix::AddDeparture ? " " + LineClockText(problem.minute) : std::string{};
		if (problem.fix == LineFix::Hours) at = " " + LineClockText(problem.hours.open) + " " + LineClockText(problem.hours.close);
		IConsolePrint(CC_INFO, "linestatus,{},{},{},lost {},fix {}{},{}", line_id, i, problem.severe ? "severe" : "warn", problem.lost, LineFixName(problem.fix), at, problem.text);
	}
}

/** Run the fix of message @p row_arg of @p line_id, a row number or the first row with that fix name, as the local company would, for the test console. */
bool RunLineStatusFix(LineID line_id, std::string_view row_arg)
{
	const Line *line = Line::GetIfValid(line_id);
	if (line == nullptr) return false;
	const LineStatus status = BuildLineStatus(*line, LineStopNames(*line), line->today.kind);
	const auto named = std::ranges::find(status.problems, row_arg, [](const LineProblem &problem) { return LineFixName(problem.fix); });
	const std::optional<uint> number = ParseInteger<uint>(row_arg);
	const size_t row = number.has_value() ? *number : named - status.problems.begin();
	if (row >= status.problems.size() || status.problems[row].fix == LineFix::None) return false;
	RunLineFix(*line, status.problems[row]);
	return true;
}
