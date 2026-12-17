/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_service.cpp The plans of a line, the days it runs them on and the turn from one day to the next (docs/design/line-periods.md). */

#include "../stdafx.h"
#include "peep_line_service.h"
#include "peep_internal.h"
#include "peep_line_gui.h"
#include "peep.h"
#include "../core/container_func.hpp"
#include "../core/math_func.hpp"
#include "../station_base.h"
#include "../town.h"

#include <algorithm>
#include <ranges>

#include "../safeguards.h"

/** How far ahead a vehicle looks for a departure to hold, on a line that runs every day. */
static constexpr int64_t CLAIM_HORIZON_TICKS = 2 * LINE_DAY_TICKS;
/** Minutes a measured leg can shrink before the departures made from it are made again. Any growth remakes them. */
static constexpr uint LINE_LEG_SLACK_MINUTES = 2;
/** Minutes between departures of the two quieter periods until the player or the riders set them. */
static constexpr uint16_t LINE_QUIET_MINUTES = 60;

/* Plans. */

std::array<uint16_t, LINE_PERIODS> DefaultLineFrequencies()
{
	return {LINE_EVERY_VEHICLE, LINE_QUIET_MINUTES, LINE_QUIET_MINUTES};
}

LinePlan DefaultLinePlan(LineDays days)
{
	LinePlan plan;
	plan.every = DefaultLineFrequencies();
	plan.hours.fill(LinePeriod::Low);
	const auto set = [&plan](uint from, uint to, LinePeriod period) { std::fill(plan.hours.begin() + from, plan.hours.begin() + to, period); };
	if (days == LineDays::Weekend) {
		set(10, 21, LinePeriod::OffPeak);
		return plan;
	}
	set(6, 21, LinePeriod::OffPeak);
	set(6, 9, LinePeriod::Peak);
	set(16, 19, LinePeriod::Peak);
	if (days == LineDays::Festival) set(19, 23, LinePeriod::Peak);
	return plan;
}

uint LineWindowOffset(const LinePlan &plan, uint16_t minute)
{
	return (minute + LINE_DAY_MINUTES - plan.open) % LINE_DAY_MINUTES;
}

bool LineWindowHolds(const LinePlan &plan, uint16_t minute)
{
	const uint window = plan.WindowMinutes();
	return window == LINE_DAY_MINUTES || LineWindowOffset(plan, minute) <= window;
}

LineTimetableMode LinePlanMode(const LinePlan &plan)
{
	if (plan.typed) return LineTimetableMode::Times;
	const bool by_hand = plan.every_by_hand == (1U << LINE_PERIODS) - 1;
	const bool even = plan.every.front() != LINE_EVERY_VEHICLE && std::ranges::all_of(plan.every, [&](uint16_t every) { return every == plan.every.front(); });
	return by_hand && even ? LineTimetableMode::Headway : LineTimetableMode::Fleet;
}

uint16_t LinePlanHeadway(const LinePlan &plan)
{
	return LinePlanMode(plan) == LineTimetableMode::Headway ? plan.every.front() : 60;
}

std::vector<uint16_t> LinePlanMinutes(const Line &line, const LinePlan &plan, uint8_t terminus)
{
	if (terminus >= line.Termini()) return {};
	if (plan.typed) return plan.lists[plan.mirror ? 0 : terminus];
	std::vector<uint16_t> minutes = plan.runs.minutes[terminus];
	for (uint16_t &minute : minutes) minute = static_cast<uint16_t>((minute + plan.open) % LINE_DAY_MINUTES);
	std::ranges::sort(minutes);
	return minutes;
}

bool LineRunsFrom(const Line &line, uint8_t terminus)
{
	return !line.today.runs.minutes[terminus].empty() || std::ranges::any_of(line.PlansRun(), [&](const LinePlan &plan) { return !plan.runs.minutes[terminus].empty(); });
}

std::optional<uint> LineVehiclesNeeded(const Line &line)
{
	if (line.stops.size() < 2) return std::nullopt;
	return std::ranges::max(line.PlansRun(), {}, &LinePlan::vehicles).vehicles;
}

/** The peep clock minutes of @p plan's runs marked as @p wanted says, sorted, by terminus. */
template <typename F>
static std::array<std::vector<uint16_t>, 2> MinutesMarked(const LinePlan &plan, F wanted)
{
	std::array<std::vector<uint16_t>, 2> minutes;
	for (uint8_t end = 0; end < 2; end++) {
		for (size_t i = 0; i < plan.runs.minutes[end].size(); i++) {
			if (wanted(plan.runs.marks[end][i])) minutes[end].push_back(static_cast<uint16_t>((plan.runs.minutes[end][i] + plan.open) % LINE_DAY_MINUTES));
		}
		std::ranges::sort(minutes[end]);
	}
	return minutes;
}

std::vector<LineUncovered> LineUncoveredDepartures(const LinePlan &plan)
{
	std::vector<LineUncovered> uncovered;
	for (const LineRunMark missing : {LineRunMark::NoVehicle, LineRunMark::NoDrivers}) {
		const std::array<std::vector<uint16_t>, 2> minutes = MinutesMarked(plan, [&](LineRunMark mark) { return mark == missing; });
		for (uint8_t end = 0; end < 2; end++) {
			for (const uint16_t minute : minutes[end]) uncovered.push_back({end, minute, missing == LineRunMark::NoDrivers});
		}
	}
	return uncovered;
}

std::array<std::vector<uint16_t>, 2> LineCoveredMinutes(const LinePlan &plan)
{
	return MinutesMarked(plan, [](LineRunMark mark) { return mark == LineRunMark::Taken; });
}

/** Call @p f with the runs each of @p line's fleets makes and its way: each way of a loop both ways runs on its own vehicles. */
template <typename F>
static void ForEachFleet(const Line &line, const LineDayRuns &runs, F f)
{
	if (!line.RunsBothWays()) {
		f(runs, 0);
		return;
	}
	for (uint8_t way = 0; way < 2; way++) {
		LineDayRuns alone;
		alone[way] = runs[way];
		f(alone, way);
	}
}

/** Whole days until a vehicle of @p line can leave at the same time again. */
static size_t RoundDays(const Line &line)
{
	const std::array<uint16_t, 2> &legs = line.made_for.legs;
	const uint round = line.shape == LineShape::Loop ? std::max(legs[0], legs[1]) : legs[0] + legs[1];
	return std::max(CeilDiv(round, LINE_DAY_MINUTES), 1U);
}

/** Run days of @p runs one after the other: the first, then those of one round, each starting where a night left the vehicles, and one more. */
static LineFleetRun RunAlikeDays(const Line &line, const LineDayRuns &runs, std::optional<uint> cap)
{
	std::vector<LineFleetDay> days;
	for (size_t day = 0; day < RoundDays(line) + 2; day++) days.push_back({static_cast<int32_t>(day * LINE_DAY_MINUTES), &runs});
	return RunFleet(days, line.made_for.legs, line.shape == LineShape::Loop, cap);
}

/** The departures of @p plan's typed times inside its hours. */
static LinePlanDay TypedDay(const Line &line, const LinePlan &plan)
{
	LinePlanDay day;
	for (uint8_t end = 0; end < line.Termini(); end++) {
		for (const uint16_t minute : plan.lists[plan.mirror ? 0 : end]) {
			if (LineWindowHolds(plan, minute)) day.runs[end].push_back(static_cast<uint16_t>(LineWindowOffset(plan, minute)));
		}
		std::ranges::sort(day.runs[end]);
	}
	ForEachFleet(line, day.runs, [&](const LineDayRuns &runs, uint8_t) { day.vehicles += static_cast<uint16_t>(RunAlikeDays(line, runs, std::nullopt).vehicles); });
	return day;
}

/** A day of a plan, the frequencies its periods run at, and whether the line has the vehicles for it. */
struct PeriodsDay {
	LinePlanDay day;
	std::array<uint16_t, LINE_PERIODS> every{};
	bool fits = true;
};

/** The departures @p plan gives @p line with its periods at @p every. */
static PeriodsDay DayAtFrequencies(const Line &line, const LinePlan &plan, const std::array<uint16_t, LINE_PERIODS> &every)
{
	const LineMadeFor &made = line.made_for;
	PeriodsDay made_day;
	made_day.every = every;
	LinePlanDay &day = made_day.day;
	LinePlanInput input{.open = plan.open, .minutes = static_cast<uint16_t>(plan.WindowMinutes()), .hours = plan.hours, .every = every, .loop = line.shape == LineShape::Loop, .legs = made.legs, .fleet = made.fleet[0]};
	if (line.freight) input.hours.fill(LinePeriod::Peak);
	if (!line.RunsBothWays()) {
		day = MakeDepartures(input);
		made_day.fits = day.vehicles <= std::max<uint>(made.fleet[0], 1);
		return made_day;
	}
	for (uint8_t way = 0; way < 2; way++) {
		/* The only vehicle of the line runs the other way, and nobody asked for this one by hand. */
		if (made.fleet[way] == 0 && made.fleet[1 - way] > 0 && plan.every_by_hand == 0) continue;
		input.legs = {made.legs[way], 0};
		input.fleet = made.fleet[way];
		LinePlanDay one = MakeDepartures(input);
		made_day.fits &= one.vehicles <= std::max<uint>(made.fleet[way], 1);
		day.runs[way] = std::move(one.runs[0]);
		day.vehicles += one.vehicles;
		day.every_vehicle = std::max(day.every_vehicle, one.every_vehicle);
		for (size_t period = 0; period < LINE_PERIODS; period++) day.takes[period] += one.takes[period];
	}
	return made_day;
}

/**
 * The departures @p plan gives @p line for what its plans are made for. Frequencies nobody set by hand that take more
 * vehicles than it has run as often as those can instead, the busiest first, and the vehicles stay those it should have.
 */
static PeriodsDay DayOfPlan(const Line &line, const LinePlan &plan)
{
	if (line.stops.size() < 2) return {};
	if (plan.typed) return {.day = TypedDay(line, plan), .every = plan.every};
	PeriodsDay fitted = DayAtFrequencies(line, plan, plan.every);
	const bool has_vehicles = line.made_for.fleet[0] + line.made_for.fleet[1] > 0;
	if (line.freight || !has_vehicles) return fitted;
	const uint16_t wanted_vehicles = fitted.day.vehicles;
	for (size_t period = 0; period < LINE_PERIODS; period++) {
		if (HasBit(plan.every_by_hand, period) || fitted.every[period] == LINE_EVERY_VEHICLE) continue;
		/* A quieter period never leaves more often than the busier ones can. */
		if (fitted.fits && fitted.every[period] >= fitted.day.every_vehicle) continue;
		std::array<uint16_t, LINE_PERIODS> every = fitted.every;
		every[period] = LINE_EVERY_VEHICLE;
		fitted = DayAtFrequencies(line, plan, every);
	}
	fitted.day.vehicles = wanted_vehicles;
	return fitted;
}

/** Mark which of @p runs leave, on a day of kind @p days that opens at @p open. */
static void MarkRuns(const Line &line, LineRuns &runs, uint16_t open, LineDays days)
{
	for (uint8_t end = 0; end < 2; end++) runs.marks[end].assign(runs.minutes[end].size(), LineRunMark::Taken);
	if (!runs.Any()) return;
	/* Festival hours hire nobody (LinePeepHours), so a run outside the other plans' has no driver and takes no vehicle. */
	LineDayRuns driven = runs.minutes;
	if (days == LineDays::Festival) {
		const PeepHours drivers = LinePeepHours(line);
		for (uint8_t end = 0; end < 2; end++) {
			driven[end].clear();
			for (size_t i = 0; i < runs.minutes[end].size(); i++) {
				const uint16_t offset = runs.minutes[end][i];
				const bool has_driver = (open + offset + LINE_DAY_MINUTES - drivers.open) % LINE_DAY_MINUTES <= drivers.minutes;
				if (has_driver) driven[end].push_back(offset);
				if (!has_driver) runs.marks[end][i] = LineRunMark::NoDrivers;
			}
		}
	}
	ForEachFleet(line, driven, [&](const LineDayRuns &way_runs, uint8_t way) {
		const LineFleetRun run = RunAlikeDays(line, way_runs, line.made_for.running[way]);
		/* Over a round longer than a day, a vehicle leaves at each time on some days only, and a run any of them takes is one to ride. */
		const auto never_left = [&](uint8_t end, uint16_t offset) {
			for (size_t day = 2; day <= RoundDays(line); day++) {
				if (!std::ranges::binary_search(run.missed[day][end], offset)) return false;
			}
			return true;
		};
		for (uint8_t end = 0; end < 2; end++) {
			for (const uint16_t offset : run.missed[1][end]) {
				if (!never_left(end, offset)) continue;
				runs.marks[end][std::ranges::lower_bound(runs.minutes[end], offset) - runs.minutes[end].begin()] = LineRunMark::NoVehicle;
			}
		}
	});
}

std::array<std::vector<uint16_t>, 2> LineMinutesOfPlan(const Line &line, const LinePlan &plan)
{
	LineDayRuns runs = DayOfPlan(line, plan).day.runs;
	for (std::vector<uint16_t> &minutes : runs) {
		for (uint16_t &minute : minutes) minute = static_cast<uint16_t>((minute + plan.open) % LINE_DAY_MINUTES);
	}
	return runs;
}

/* Days. */

static std::vector<TownID> LineTowns(const Line &line)
{
	std::vector<TownID> towns;
	for (const StationID stop : line.stops) {
		const Station *st = Station::GetIfValid(stop);
		if (st != nullptr && st->town != nullptr) include(towns, st->town->index);
	}
	return towns;
}

LineDriverHours LineDriverHoursOf(const Line &line)
{
	const PeepHours hours = LinePeepHours(line);
	return {hours.open, hours.minutes};
}

std::optional<LineFestival> NextLineFestival(const Line &line)
{
	std::optional<LineFestival> next;
	for (const TownID town : LineTowns(line)) {
		const std::optional<uint64_t> day = NextPeepFestival(town);
		if (day.has_value() && (!next.has_value() || *day < next->day)) next = {town, *day, *day <= PeepToday()};
	}
	return next;
}

uint LineWeekday(int64_t day)
{
	return PeepWeekday(static_cast<uint64_t>(day));
}

/** The kind of peep day @p day on a line with stops in @p towns. */
static LineDays AskLineDays(const Line &line, const std::vector<TownID> &towns, int64_t day)
{
	if (line.freight || day < 0) return LineDays::Weekdays;
	const uint64_t peep_day = static_cast<uint64_t>(day);
	if (std::ranges::any_of(towns, [peep_day](TownID town) { return IsPeepFestivalDay(town, peep_day); })) return LineDays::Festival;
	return IsPeepWorkday(peep_day) ? LineDays::Weekdays : LineDays::Weekend;
}

static std::array<LineDays, LINE_DAYS_AHEAD> AskDaysAhead(const Line &line)
{
	const std::vector<TownID> towns = LineTowns(line);
	std::array<LineDays, LINE_DAYS_AHEAD> ahead;
	for (size_t i = 0; i < LINE_DAYS_AHEAD; i++) ahead[i] = AskLineDays(line, towns, line.today.number + 1 + static_cast<int64_t>(i));
	return ahead;
}

LineDays LineKindOf(const Line &line, int64_t day)
{
	const int64_t today = line.today.number;
	if (today != LINE_NO_DAY) {
		if (day == today) return line.today.kind;
		if (day == line.yesterday.number) return line.yesterday.kind;
		if (day > today && day - today <= static_cast<int64_t>(LINE_DAYS_AHEAD)) return line.ahead[day - today - 1];
	}
	return AskLineDays(line, LineTowns(line), day);
}

/** The tick @p minute minutes into the peep clock of day @p day. */
static StateTicks TickOfDay(int64_t day, uint minute)
{
	return StateTicksOfPeep(day * LINE_DAY_TICKS + static_cast<int64_t>(minute) * LINE_MINUTE_TICKS);
}

StateTicks LineDayStart(const Line &line, int64_t day)
{
	if (day == line.today.number) return TickOfDay(day, line.today.open);
	if (day == line.yesterday.number) return TickOfDay(day, line.yesterday.open);
	return TickOfDay(day, line.Plan(LineKindOf(line, day)).open);
}

int64_t LineDayOf(const Line &line, StateTicks tick)
{
	const int64_t day = DivTowardsNegativeInf<int64_t>(PeepTicksOf(tick), LINE_DAY_TICKS);
	return tick < LineDayStart(line, day) ? day - 1 : day;
}

StateTicks LineMidnight(StateTicks tick)
{
	return TickOfDay(DivTowardsNegativeInf<int64_t>(PeepTicksOf(tick), LINE_DAY_TICKS), 0);
}

uint16_t LineMinuteOf(StateTicks tick)
{
	const int64_t into_day = PeepTicksOf(tick) - DivTowardsNegativeInf<int64_t>(PeepTicksOf(tick), LINE_DAY_TICKS) * LINE_DAY_TICKS;
	return static_cast<uint16_t>(into_day / LINE_MINUTE_TICKS);
}

LineDayView TimetableOfDay(const Line &line, int64_t day)
{
	static const LineRuns NO_RUNS;
	LineDayView view{.opens = LineDayStart(line, day), .runs = &NO_RUNS};
	if (day == line.today.number || day == line.yesterday.number) {
		const LineServiceDay &service = day == line.today.number ? line.today : line.yesterday;
		view.minutes = service.minutes;
		view.runs = &service.runs;
	} else if (day > line.today.number) {
		const LinePlan &plan = line.Plan(LineKindOf(line, day));
		view.minutes = plan.WindowMinutes();
		view.runs = &plan.runs;
	}
	const uint until = static_cast<uint>((LineDayStart(line, day + 1) - view.opens).base() / LINE_MINUTE_TICKS);
	view.kept = LineRunsKept(view.runs->minutes, line.shape == LineShape::Loop, until);
	return view;
}

/** The departures from @p terminus between @p from and @p to that @p wanted says, earliest first. */
template <typename F>
static std::vector<LineDeparture> DeparturesMarked(const Line &line, uint8_t terminus, StateTicks from, StateTicks to, F wanted)
{
	std::vector<LineDeparture> departures;
	if (terminus >= line.Termini()) return departures;
	for (int64_t day = LineDayOf(line, from);; day++) {
		const LineDayView view = TimetableOfDay(line, day);
		if (view.opens > to) return departures;
		const std::vector<uint16_t> &minutes = view.runs->minutes[terminus];
		const auto tick_of = [&](uint16_t offset) { return view.opens + static_cast<Ticks>(offset * LINE_MINUTE_TICKS); };
		const auto kept_end = minutes.begin() + view.kept[terminus];
		for (auto it = std::ranges::lower_bound(minutes.begin(), kept_end, from, {}, tick_of); it != kept_end && tick_of(*it) <= to; ++it) {
			if (wanted(view.runs->marks[terminus][it - minutes.begin()])) departures.push_back({tick_of(*it), terminus});
		}
	}
}

std::vector<LineDeparture> LineDepartures(const Line &line, uint8_t terminus, StateTicks from, StateTicks to)
{
	return DeparturesMarked(line, terminus, from, to, [](LineRunMark) { return true; });
}

std::vector<LineDeparture> LineCoveredDepartures(const Line &line, uint8_t terminus, StateTicks from, StateTicks to)
{
	return DeparturesMarked(line, terminus, from, to, [](LineRunMark mark) { return mark == LineRunMark::Taken; });
}

bool LineRunsAtMinute(const Line &line, uint16_t minute)
{
	const StateTicks tick = LineMidnight(_state_ticks) + static_cast<Ticks>(minute * LINE_MINUTE_TICKS);
	const LineDayView view = TimetableOfDay(line, LineDayOf(line, tick));
	return tick <= view.opens + static_cast<Ticks>(view.minutes * LINE_MINUTE_TICKS);
}

bool LineEditWaits(const Line &line, LineDays days)
{
	const LinePlan &plan = line.Plan(days);
	if (!plan.edited || line.today.kind != days) return plan.edited;
	/* An edit taken back leaves nothing to wait for. */
	if (line.today.open != plan.open || line.today.minutes != plan.WindowMinutes()) return true;
	/* Runs already past differ on a day begun late, which no edit did. */
	const int64_t into = std::max<int64_t>(0, (_state_ticks - LineDayStart(line, line.today.number)).base() / LINE_MINUTE_TICKS);
	for (uint8_t end = 0; end < 2; end++) {
		const std::vector<uint16_t> &runs_today = line.today.runs.minutes[end];
		const std::vector<uint16_t> &runs_planned = plan.runs.minutes[end];
		const auto left_today = std::ranges::subrange(std::ranges::upper_bound(runs_today, into), runs_today.end());
		const auto left_planned = std::ranges::subrange(std::ranges::upper_bound(runs_planned, into), runs_planned.end());
		if (!std::ranges::equal(left_today, left_planned)) return true;
	}
	return false;
}

StateTicks LineClaimUntil(const Line &line, uint8_t terminus, StateTicks now)
{
	const StateTicks until = now + CLAIM_HORIZON_TICKS;
	const int64_t days_known = line.today.number + static_cast<int64_t>(LINE_DAYS_AHEAD);
	for (int64_t day = line.today.number + 1; line.today.number != LINE_NO_DAY && day <= days_known; day++) {
		if (TimetableOfDay(line, day).kept[terminus] > 0) return std::max(until, LineDayStart(line, day + 1));
	}
	return until;
}

bool LineShutBefore(const Line &line, StateTicks now, StateTicks until)
{
	const int64_t day = LineDayOf(line, until);
	const LineDayView view = TimetableOfDay(line, day);
	if (!view.Any()) return false;
	const auto edge = [](const LineDayView &view, bool last) {
		uint minute = last ? 0 : UINT_MAX;
		for (uint8_t end = 0; end < 2; end++) {
			if (view.kept[end] == 0) continue;
			const uint offset = view.runs->minutes[end][last ? view.kept[end] - 1 : 0];
			minute = last ? std::max(minute, offset) : std::min(minute, offset);
		}
		return view.opens + static_cast<Ticks>(minute * LINE_MINUTE_TICKS);
	};
	const StateTicks first = edge(view, false);
	if (now >= first) return false;
	for (int64_t before = day - 1; line.yesterday.number != LINE_NO_DAY && before >= line.yesterday.number; before--) {
		const LineDayView view_before = TimetableOfDay(line, before);
		if (view_before.Any()) return first - edge(view_before, true) > LINE_IDLE_TICKS;
	}
	return true;
}

/* Keeping them. */

/** What @p line's departures are made for when they are made now. The legs the plans have stay while they still fit. */
static LineMadeFor MadeForNow(const Line &line)
{
	const LineMadeFor &made = line.made_for;
	LineMadeFor now;
	const std::array<uint, 2> fleets = LineWayFleets(line);
	const std::array<uint, 2> running = LineWayFleets(line, true);
	for (uint8_t t = 0; t < line.Termini() && line.stops.size() >= 2; t++) {
		const std::optional<Ticks> measured = LineLegBudget(line, t);
		if (!measured.has_value() && made.legs[t] > 0) {
			now.legs[t] = made.legs[t];
			continue;
		}
		const Ticks leg = measured.has_value() ? *measured : LineLegGuess(line, t);
		now.legs[t] = ClampTo<uint16_t>(std::max<int64_t>(1, CeilDivT<int64_t>(leg + LINE_TURNAROUND_TICKS, LINE_MINUTE_TICKS)));
	}
	const auto fits = [&](size_t t) { return now.legs[t] <= made.legs[t] && made.legs[t] <= now.legs[t] + LINE_LEG_SLACK_MINUTES; };
	if (fits(0) && fits(1)) now.legs = made.legs;
	for (size_t way = 0; way < 2; way++) {
		now.fleet[way] = ClampTo<uint16_t>(fleets[way]);
		now.running[way] = ClampTo<uint16_t>(running[way]);
	}
	return now;
}

/** Whether @p line carries no people, as it was while no vehicle tells. */
static bool CarriesFreight(const Line &line)
{
	return FirstLineMember(line) == nullptr ? line.freight : LinePassengers(line).None();
}

/** Make every plan's departures, the marks of today's and the kinds of the days ahead. @return Whether any of them changed. */
static bool MakePlans(Line &line, const LineMadeFor &made_for)
{
	line.freight = CarriesFreight(line);
	line.made_for = made_for;
	bool changed = false;
	for (size_t i = 0; i < LINE_PLANS; i++) {
		LinePlan &plan = line.plans[i];
		PeriodsDay fitted = DayOfPlan(line, plan);
		const LinePlanDay &day = fitted.day;
		plan.fitted = fitted.every;
		LineRuns runs{std::move(fitted.day.runs), {}};
		std::swap(plan.runs, runs);
		MarkRuns(line, plan.runs, plan.open, static_cast<LineDays>(i));
		changed |= runs != plan.runs || plan.vehicles != day.vehicles;
		plan.vehicles = day.vehicles;
		plan.every_vehicle = day.every_vehicle;
		plan.takes = day.takes;
	}
	if (line.today.number == LINE_NO_DAY) return true;
	const std::array<std::vector<LineRunMark>, 2> marks = line.today.runs.marks;
	MarkRuns(line, line.today.runs, line.today.open, line.today.kind);
	const std::array<LineDays, LINE_DAYS_AHEAD> ahead = AskDaysAhead(line);
	changed |= marks != line.today.runs.marks || ahead != line.ahead;
	line.ahead = ahead;
	return changed;
}

/** Day @p number as the plan of @p kind has it now, without the runs already past. */
static LineServiceDay BeginDay(const Line &line, LineDays kind, int64_t number)
{
	const LinePlan &plan = line.Plan(kind);
	LineServiceDay day{.number = number, .kind = kind, .open = plan.open, .minutes = static_cast<uint16_t>(plan.WindowMinutes()), .runs = plan.runs};
	const int64_t late = (_state_ticks - TickOfDay(number, plan.open)).base();
	for (uint8_t end = 0; end < 2; end++) {
		std::vector<uint16_t> &minutes = day.runs.minutes[end];
		const ptrdiff_t past = std::ranges::lower_bound(minutes, late, {}, [](uint16_t offset) { return offset * LINE_MINUTE_TICKS; }) - minutes.begin();
		minutes.erase(minutes.begin(), minutes.begin() + past);
		day.runs.marks[end].erase(day.runs.marks[end].begin(), day.runs.marks[end].begin() + past);
	}
	return day;
}

/** Begin the running day again as its plan has it now. */
static void RestartDay(Line &line)
{
	LineServiceDay yesterday = std::move(line.yesterday);
	line.today = {};
	line.yesterday = {};
	const int64_t day = LineDayOf(line, _state_ticks);
	line.today = BeginDay(line, LineKindOf(line, day), day);
	line.Plan(line.today.kind).edited = false;
	line.early = {};
	line.ahead = AskDaysAhead(line);
	if (yesterday.number == day - 1) line.yesterday = std::move(yesterday);
}

/** Put the line's vehicles, sites and windows on departures just made. */
static void SettlePlans(Line &line, bool restart)
{
	/* Nobody plans on a day without a run, so it takes the new plan at once. */
	const bool today_empty = !line.today.runs.Any() && !line.Plan(line.today.kind).typed;
	if (restart || line.today.number == LINE_NO_DAY || line.vehicles.empty() || today_empty) RestartDay(line);
	/* The hours are those of the line's stops and depots. */
	MarkPeepCompanyJobs({PeepCompanyMark::Depots, PeepCompanyMark::Stations});
	DropStaleHolds(line);
	ProjectSchedules(line);
	InvalidateLineWindows(line.index);
}

void LinePlansChanged(Line &line, bool restart)
{
	PurgeLineVehicles(line);
	MakePlans(line, MadeForNow(line));
	SettlePlans(line, restart);
}

void CheckLinePlans(Line &line)
{
	const LineMadeFor now = MadeForNow(line);
	if (now == line.made_for && CarriesFreight(line) == line.freight) return;
	if (MakePlans(line, now)) SettlePlans(line, false);
}

void TickLineDay(Line &line)
{
	if (line.today.number == LINE_NO_DAY) {
		LinePlansChanged(line);
		return;
	}
	const int64_t day = LineDayOf(line, _state_ticks);
	if (day == line.today.number) return;
	if (day != line.today.number + 1) {
		/* The clock jumped. */
		LinePlansChanged(line, true);
		return;
	}
	const std::array<size_t, 2> kept = TimetableOfDay(line, line.today.number).kept;
	LineServiceDay began = BeginDay(line, line.ahead.front(), day);
	line.Plan(began.kind).edited = false;
	began.count = std::exchange(line.early, {});
	line.yesterday = std::exchange(line.today, std::move(began));
	for (uint8_t end = 0; end < 2; end++) {
		line.yesterday.runs.minutes[end].resize(kept[end]);
		line.yesterday.runs.marks[end].resize(kept[end]);
	}
	line.ahead = AskDaysAhead(line);
	DropStaleHolds(line);
	ProjectSchedules(line);
	InvalidateLineWindows(line.index);
}
