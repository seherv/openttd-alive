/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_shift.cpp The shifts whose workers a line's hours keep at home, and the hours that would take them, for the line window. Display only. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "../core/math_func.hpp"
#include "../station_base.h"
#include <algorithm>
#include <span>
#include <vector>

#include "../safeguards.h"

/** The steps a line's hours grow by until a shift has a run. */
static constexpr uint HOURS_STEP_MINUTES = 30;

/** @p ticks, which can be below 0, as ticks past midnight. */
static int64_t PastMidnight(int64_t ticks)
{
	constexpr int64_t day = PEEP_TICKS_PER_DAY;
	return (ticks % day + day) % day;
}

/** A run workers need from one stop to another: one that gets there by a tick of the peep day, or with @c home one they can board from it on. */
struct ShiftRun {
	StationID board;
	StationID alight;
	int64_t tick;
	bool home;
	bool plant; ///< An industry's shift, at a fixed hour. A company site's shifts move with the hours of the lines there, so no longer day mends one.
};

/** When a run calls at the two stops of a #ShiftRun, in ticks from its departure at @c terminus. */
struct ShiftCall {
	uint8_t terminus;
	int64_t boards;
	int64_t alights;
};

static std::vector<ShiftCall> ShiftCalls(const Line &line, StationID board, StationID alight)
{
	std::vector<ShiftCall> found;
	for (uint8_t t = 0; t < line.Termini(); t++) {
		const std::vector<LineCall> calls = LineRunCalls(line, t, PeepCargo());
		const auto on = std::ranges::find_if(calls, [board](const LineCall &call) { return call.station == board && call.loads; });
		if (on == calls.end()) continue;
		const auto off = std::ranges::find_if(std::next(on), calls.end(), [alight](const LineCall &call) { return call.station == alight && call.unloads; });
		if (off != calls.end()) found.push_back({t, on->offset, off->offset});
	}
	return found;
}

/**
 * How long the workers of @p run wait at the stop or come in early when they take a departure at @p minute, in ticks.
 * @return None when it does not get them there in time, or they would leave home more than #ROSTER_PLAN_TICKS before, or get there as long after.
 */
static std::optional<int64_t> DepartureWait(uint16_t minute, const ShiftCall &call, const ShiftRun &run)
{
	const int64_t boards = minute * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE) + call.boards;
	const int64_t ride = call.alights - call.boards;
	const int64_t wait = run.home ? PastMidnight(boards - run.tick) : PastMidnight(run.tick - boards) - ride;
	if (wait < 0 || wait + ride > static_cast<int64_t>(ROSTER_PLAN_TICKS)) return std::nullopt;
	return wait;
}

/** The least #DepartureWait for @p run among @p departures, the runs of a line with the hours of @p plan. None when none serves it. */
static std::optional<int64_t> TimetableWait(const LinePlan &plan, const std::array<std::vector<uint16_t>, 2> &departures, std::span<const ShiftCall> calls, const ShiftRun &run)
{
	std::optional<int64_t> least;
	for (const ShiftCall &call : calls) {
		for (const uint16_t minute : departures[call.terminus]) {
			if (!LineWindowHolds(plan, minute)) continue;
			const std::optional<int64_t> wait = DepartureWait(minute, call, run);
			if (wait.has_value() && (!least.has_value() || *wait < *least)) least = wait;
		}
	}
	return least;
}

/**
 * The departure on the 5 minute marks that serves one of @p runs a line at set times misses, with the hours to hold it, the least longer ones.
 * @return None when every ride takes longer than workers plan ahead.
 */
static std::optional<LineHours> HoursWithDeparture(const LinePlan &plan, std::span<const ShiftCall> calls, std::span<const ShiftRun> runs, const std::vector<bool> &served)
{
	std::optional<LineHours> nearest;
	uint least = UINT_MAX;
	for (size_t i = 0; i < runs.size(); i++) {
		const ShiftRun &run = runs[i];
		if (served[i] || !run.plant) continue;
		for (const ShiftCall &call : calls) {
			const int64_t leaves = PastMidnight(run.tick - (run.home ? call.boards : call.alights)) / static_cast<int64_t>(PEEP_TICKS_PER_MINUTE);
			/* Before the minute that just gets there, and after the one they can first board at. */
			const uint16_t minute = static_cast<uint16_t>((run.home ? leaves / 5 * 5 + 5 : leaves / 5 * 5) % LINE_DAY_MINUTES);
			if (!DepartureWait(minute, call, run).has_value()) continue;
			LineHours hours{plan.open, plan.close, call.terminus, minute};
			uint longer = 0;
			if (!LineWindowHolds(plan, minute)) {
				const uint earlier = (plan.open + LINE_DAY_MINUTES - minute) % LINE_DAY_MINUTES;
				const uint later = (minute + LINE_DAY_MINUTES - plan.close) % LINE_DAY_MINUTES;
				longer = std::min(earlier, later);
				(earlier <= later ? hours.open : hours.close) = minute;
			}
			if (longer >= least) continue;
			least = longer;
			nearest = hours;
		}
	}
	return nearest;
}

/** Whether the departure @p run needs is nearer the close of @p plan than its opening, so a later close reaches it first. */
static bool NearerClose(const LinePlan &plan, std::span<const ShiftCall> calls, const ShiftRun &run)
{
	uint to_open = UINT_MAX;
	uint to_close = UINT_MAX;
	for (const ShiftCall &call : calls) {
		const uint minute = static_cast<uint>(PastMidnight(run.tick - (run.home ? call.boards : call.alights)) / static_cast<int64_t>(PEEP_TICKS_PER_MINUTE));
		to_open = std::min(to_open, (plan.open + LINE_DAY_MINUTES - minute) % LINE_DAY_MINUTES);
		to_close = std::min(to_close, (minute + LINE_DAY_MINUTES - plan.close) % LINE_DAY_MINUTES);
	}
	return to_close < to_open;
}

/** The least wait for a run in @p wanted that @p line serves with the hours of @p trial. None when it serves none of them, or loses one it serves now. */
static std::optional<int64_t> MendedWait(const Line &line, const LinePlan &trial, std::span<const ShiftCall> calls, std::span<const ShiftRun> runs, const std::vector<bool> &served, const std::vector<bool> &wanted)
{
	const std::array<std::vector<uint16_t>, 2> departures = LineMinutesOfPlan(line, trial);
	std::optional<int64_t> least;
	for (size_t i = 0; i < runs.size(); i++) {
		const std::optional<int64_t> wait = TimetableWait(trial, departures, calls, runs[i]);
		if (served[i] && !wait.has_value()) return std::nullopt;
		if (wanted[i] && wait.has_value() && (!least.has_value() || *wait < *least)) least = wait;
	}
	return least;
}

/**
 * The hours that serve one more plant's run of @p runs, all of the same stops and way, at the least longer day and wait for its workers together, and
 * every run @p line serves now. Longer hours move the departures in between, so a run served now can lose its own.
 * @return None when no longer day does.
 */
static std::optional<LineHours> HoursFor(const Line &line, const LinePlan &plan, std::span<const ShiftCall> calls, std::span<const ShiftRun> runs, const std::vector<bool> &served)
{
	if (plan.typed) return HoursWithDeparture(plan, calls, runs, served);
	/* The runs to mend by an earlier opening, by a later close, and by either. */
	std::array<std::vector<bool>, 2> by_end;
	std::vector<bool> missed;
	for (size_t i = 0; i < runs.size(); i++) {
		missed.push_back(!served[i] && runs[i].plant);
		const bool nearer_close = NearerClose(plan, calls, runs[i]);
		by_end[0].push_back(missed[i] && !nearer_close);
		by_end[1].push_back(missed[i] && nearer_close);
	}
	const uint window = plan.WindowMinutes();
	std::optional<LineHours> nearest;
	int64_t least = INT64_MAX;
	for (const bool either_end : {false, true}) {
		for (uint longer = HOURS_STEP_MINUTES; window + longer <= LINE_DAY_MINUTES; longer += HOURS_STEP_MINUTES) {
			const int64_t added = longer * static_cast<int64_t>(PEEP_TICKS_PER_MINUTE);
			if (added >= least) break;
			for (const bool closes_later : {false, true}) {
				const std::vector<bool> &wanted = either_end ? missed : by_end[closes_later ? 1 : 0];
				if (std::ranges::find(wanted, true) == wanted.end()) continue;
				LinePlan trial = plan;
				if (closes_later) {
					trial.close = static_cast<uint16_t>((plan.close + longer) % LINE_DAY_MINUTES);
				} else {
					trial.open = static_cast<uint16_t>((plan.open + LINE_DAY_MINUTES - longer) % LINE_DAY_MINUTES);
				}
				const std::optional<int64_t> wait = MendedWait(line, trial, calls, runs, served, wanted);
				if (!wait.has_value() || added + *wait >= least) continue;
				least = added + *wait;
				nearest = LineHours{trial.open, trial.close, 0, std::nullopt};
			}
		}
		if (nearest.has_value()) return nearest;
	}
	return std::nullopt;
}

/** The rides missed between a stop at work and the one at home that most of its workers use. */
struct StopMisses {
	uint64_t total = 0;
	uint32_t most = 0;
	StationID home_stop;
};

/** Whether some worker of the site at @p tile stayed home from its last shift for want of a ride. */
static bool SiteMissesRides(TileIndex tile)
{
	const auto site = _peep_world.buildings.find(tile);
	if (site == _peep_world.buildings.end()) return false;
	for (uint32_t index = site->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		if (_peep_world.peeps[index].skipped_days > 0) return true;
	}
	return false;
}

/** Whether a line other than @p line serves @p run on days of kind @p days, so nobody misses it for want of @p line's. */
static bool OtherLineServes(const Line &line, LineDays days, const ShiftRun &run)
{
	for (const Line *other : Line::Iterate()) {
		if (other->index == line.index || LineMemberCount(*other) == 0 || !LinePassengers(*other).Test(PeepCargo())) continue;
		const std::vector<ShiftCall> calls = ShiftCalls(*other, run.board, run.alight);
		if (!calls.empty() && TimetableWait(other->Plan(days), LineCoveredMinutes(other->Plan(days)), calls, run).has_value()) return true;
	}
	return false;
}

/** Each shift of the sites with a roster that @p stop takes workers to. A company site counts only while its workers miss rides, since its company drives in those it can. */
static std::vector<PeepDutyTime> ShiftsNear(StationID stop)
{
	std::vector<PeepDutyTime> shifts;
	static std::vector<const Station *> stations;
	for (const auto &[key, roster] : _peep_world.rosters) {
		if (key.staff != PeepStaff::Site || DistanceManhattan(key.tile, Station::Get(stop)->xy) > PEEP_WALK_TILES) continue;
		CollectPeepStations(key.tile, PeepCargo(), true, stations);
		if (std::ranges::find(stations, stop, &Station::index) == stations.end()) continue;
		if (!IsTileType(key.tile, TileType::Industry) && !SiteMissesRides(key.tile)) continue;
		const std::vector<PeepDutyTime> site = PeepSiteShifts(key.tile);
		shifts.insert(shifts.end(), site.begin(), site.end());
	}
	return shifts;
}

/** The shifts at @p minutes whose @p runs the plan for @p days of @p line lacks, and the hours that mend one. */
static std::optional<LineShiftMiss> PlanMiss(const Line &line, LineDays days, std::span<const ShiftCall> calls, std::span<const ShiftRun> runs, std::span<const uint16_t> minutes)
{
	const LinePlan &plan = line.Plan(days);
	const std::array<std::vector<uint16_t>, 2> planned{LinePlanMinutes(line, plan, 0), LinePlanMinutes(line, plan, 1)};
	const std::array<std::vector<uint16_t>, 2> covered = LineCoveredMinutes(plan);
	LineShiftMiss miss;
	miss.days = days;
	std::vector<ShiftRun> own;
	/* Longer hours do not help with a departure that only lacks a vehicle. */
	std::vector<bool> timetabled;
	for (size_t i = 0; i < runs.size(); i++) {
		if (OtherLineServes(line, days, runs[i])) continue;
		own.push_back(runs[i]);
		timetabled.push_back(TimetableWait(plan, planned, calls, runs[i]).has_value());
		if (!TimetableWait(plan, covered, calls, runs[i]).has_value()) miss.minutes.push_back(minutes[i]);
	}
	if (miss.minutes.empty()) return std::nullopt;
	std::ranges::sort(miss.minutes);
	const auto repeated = std::ranges::unique(miss.minutes);
	miss.minutes.erase(repeated.begin(), repeated.end());
	miss.fix = HoursFor(line, plan, calls, own, timetabled);
	return miss;
}

std::vector<LineShiftMiss> LineShiftMisses(const Line &line)
{
	const auto calls_at = [&](StationID stop) { return std::ranges::find(line.stops, stop) != line.stops.end(); };
	btree::btree_map<std::pair<StationID, bool>, StopMisses> stops;
	for (const auto &[key, amount] : _peep_world.misses) {
		const auto &[town, kind, miss, subject, from, to] = key;
		if (kind != PeepRideKind::Work || (miss != PeepMiss::NoRideByStart && miss != PeepMiss::NoRideAfterEnd) || !from.IsStop() || !to.IsStop()) continue;
		if (!calls_at(from.GetStop()) || !calls_at(to.GetStop())) continue;
		const bool home = miss == PeepMiss::NoRideAfterEnd;
		StopMisses &stop = stops[{home ? from.GetStop() : to.GetStop(), home}];
		stop.total += amount;
		if (amount <= stop.most) continue;
		stop.most = amount;
		stop.home_stop = home ? to.GetStop() : from.GetStop();
	}

	std::vector<LineShiftMiss> misses;
	for (const auto &[key, missed] : stops) {
		const auto [stop, home] = key;
		const std::vector<ShiftCall> calls = home ? ShiftCalls(line, stop, missed.home_stop) : ShiftCalls(line, missed.home_stop, stop);
		/* A skipped shift counts as both its rides. */
		const uint workers = static_cast<uint>(FadedPerDayMilli(missed.total) / 2000);
		if (calls.empty() || workers == 0) continue;
		std::vector<ShiftRun> runs;
		std::vector<uint16_t> minutes;
		for (const PeepDutyTime &shift : ShiftsNear(stop)) {
			const int64_t walk = DistanceManhattan(Station::Get(stop)->xy, shift.place) * static_cast<int64_t>(PEEP_WALK_TICKS_PER_TILE);
			const ScaledTickCounter at = home ? shift.end : shift.start;
			const bool plant = IsTileType(shift.place, TileType::Industry);
			runs.push_back(home ? ShiftRun{stop, missed.home_stop, static_cast<int64_t>(at) + walk, true, plant} : ShiftRun{missed.home_stop, stop, static_cast<int64_t>(at) - walk, false, plant});
			minutes.push_back(static_cast<uint16_t>(at % PEEP_TICKS_PER_DAY / PEEP_TICKS_PER_MINUTE));
		}
		/* Sites with shifts work every day of the week, so each plan needs the runs. */
		for (const LineDays days : {LineDays::Weekdays, LineDays::Weekend, LineDays::Festival}) {
			if (line.today.kind != days && std::ranges::find(line.ahead, days) == line.ahead.end()) continue;
			std::optional<LineShiftMiss> miss = PlanMiss(line, days, calls, runs, minutes);
			if (!miss.has_value()) continue;
			miss->stop = stop;
			miss->home = home;
			miss->workers = workers;
			misses.push_back(std::move(*miss));
		}
	}
	return misses;
}
