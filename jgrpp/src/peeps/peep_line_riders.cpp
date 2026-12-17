/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_riders.cpp The riders a line counts by the hour they wanted to leave, and the periods drawn from them (docs/design/line-periods.md). */

#include "../stdafx.h"
#include "peep_line.h"
#include "peep_line_service.h"
#include "../cargotype.h"
#include "../core/bitmath_func.hpp"
#include "../core/math_func.hpp"
#include "../date_func.h"
#include "../debug.h"
#include "../vehicle_base.h"

#include <algorithm>
#include <numeric>
#include <optional>

#include "../safeguards.h"

/** A day's count goes to its record once the next day ran this long, when its last runs are in. */
static constexpr int64_t COUNT_CLOSES_AFTER_TICKS = 12 * 60 * LINE_MINUTE_TICKS;
/** Or this long before the day after that, so its drawing still comes before anyone plans on it. */
static constexpr int64_t COUNT_CLOSES_BEFORE_TICKS = 5 * 60 * LINE_MINUTE_TICKS;
/** Percent of its seats a run is planned to fill at its fullest point. */
static constexpr uint64_t SEATS_FILLED_PERCENT = 70;
/** Most of a run's riders aboard at once in percent: on a loop those who stay on past its end fill a seat in two runs. */
static constexpr uint32_t MAX_ABOARD_PERCENT = 200;
/** A day's riders by hour and by run can differ by this many, or by one in #RIDERS_APART_PART, before the check fails. */
static constexpr uint64_t RIDERS_APART = 20;
static constexpr uint64_t RIDERS_APART_PART = 20;

/** People time themselves to come about this many minutes before the run they want. Anyone who came earlier just came when they did. */
static constexpr uint CAME_FOR_RUN_MINUTES = 15;

/** Where the riders of line day @p day are counted, or nullptr once its count is closed or on a day further off. */
static LineRiderCount *CountOfDay(Line &line, int64_t day)
{
	if (line.today.number == LINE_NO_DAY) return nullptr;
	if (day == line.today.number) return &line.today.count;
	if (day == line.today.number + 1) return &line.early;
	return day == line.yesterday.number && !line.yesterday.closed ? &line.yesterday.count : nullptr;
}

/**
 * The peep clock hour someone wanted to leave in: that of the first run after they came, as if they had waited where it
 * starts, or the hour they came when that run was over #CAME_FOR_RUN_MINUTES off.
 * @param day The line day of their run.
 * @param way The end or way it left from.
 * @param offset Minutes after the opening it was due.
 * @param waited Minutes they waited for it.
 */
static uint HourWanted(const LineDayView &day, uint8_t way, uint offset, uint waited)
{
	const std::vector<uint16_t> &runs = day.runs->minutes[way];
	const uint came = offset - std::min(offset, waited);
	const auto next = std::ranges::lower_bound(runs, came);
	uint wanted = next == runs.end() ? offset : std::min<uint>(offset, *next);
	if (came > 0 && wanted - came > CAME_FOR_RUN_MINUTES) wanted = came;
	return (LineMinuteOf(day.opens) + wanted) / 60 % 24;
}

/**
 * @p count people who waited @p waited minutes got on line vehicle @p front. Those who get on at its terminus count once it leaves, since it can put
 * them off again (GiveWay in peep_line.cpp). One on no departure runs outside the timetable and counts nobody.
 */
void OnLineRidersBoarded(const Vehicle *front, uint count, uint waited)
{
	Line *line = LineOfVehicle(front);
	if (line == nullptr) return;
	LineVehicle *lv = line->FindVehicle(front->index);
	if (lv == nullptr) return;
	const bool under_way = lv->departed_at != INVALID_STATE_TICKS;
	const LineDeparture &run = under_way ? lv->departed : lv->held;
	if (!run.IsValid()) return;
	const int64_t number = LineDayOf(*line, run.tick);
	LineRiderCount *riders = CountOfDay(*line, number);
	if (riders == nullptr) return;
	const LineDayView day = TimetableOfDay(*line, number);
	const uint offset = static_cast<uint>((run.tick - day.opens).base() / LINE_MINUTE_TICKS);
	const uint hour = HourWanted(day, run.terminus, offset, waited);
	if (under_way) {
		riders->riders[run.terminus][hour] += count;
	} else {
		lv->boarding[hour] = ClampTo<uint16_t>(lv->boarding[hour] + count);
	}
	Debug(misc, 4, "line,{},vehicle {} takes {} who waited {}min for the {} of day {} from {}, count at {}", line->index, front->index, count, waited, DebugClock(run.tick), number, run.terminus, hour);
}

/**
 * @p front gave back @p count people who had a seat reserved. One still at its terminus counts them no more, so the next vehicle does.
 * @return Whether the run @p front is on counts them.
 */
bool OnLineRidersReturned(const Vehicle *front, uint count)
{
	Line *line = LineOfVehicle(front);
	LineVehicle *lv = line != nullptr ? line->FindVehicle(front->index) : nullptr;
	if (lv == nullptr) return false;
	if (lv->departed_at != INVALID_STATE_TICKS) return lv->departed.IsValid();
	while (count > 0) {
		uint16_t &fullest = *std::ranges::max_element(lv->boarding);
		if (fullest == 0) break;
		const uint taken = std::min<uint>(count, fullest);
		fullest -= taken;
		count -= taken;
	}
	return false;
}

/** Everyone aboard @p front got off again at the stop it stands at. At its terminus they count on the vehicle that takes them. */
void OnLineRidersPutOff(const Vehicle *front)
{
	Line *line = LineOfVehicle(front);
	LineVehicle *lv = line != nullptr ? line->FindVehicle(front->index) : nullptr;
	if (lv == nullptr || lv->departed_at != INVALID_STATE_TICKS) return;
	lv->riders = 0;
	lv->boarding.fill(0);
}

void CountLineBoarding(Line &line, LineVehicle &lv)
{
	LineRiderCount *count = CountOfDay(line, LineDayOf(line, lv.departed.tick));
	const std::array<uint16_t, 24> boarding = std::exchange(lv.boarding, {});
	if (count == nullptr) return;
	for (size_t hour = 0; hour < boarding.size(); hour++) count->riders[lv.departed.terminus][hour] += boarding[hour];
}

void CountLineAboard(LineVehicle &lv, const Vehicle *front)
{
	uint aboard = 0;
	for (const Vehicle *u = front; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || !IsCargoInClass(u->cargo_type, CargoClass::Passengers)) continue;
		aboard += u->cargo.StoredCount() / CargoSpec::Get(u->cargo_type)->UnitsPerBaseUnit();
	}
	lv.fullest = std::max(lv.fullest, aboard);
}

void CountLineRun(Line &line, const LineDeparture &run, uint32_t riders, uint32_t fullest)
{
	LineRiderCount *count = CountOfDay(line, LineDayOf(line, run.tick));
	if (count == nullptr) return;
	count->boarded[run.terminus] += riders;
	count->aboard[run.terminus] += fullest;
}

/** Passenger seats of @p line's vehicles on average. */
static uint LineSeats(const Line &line)
{
	uint seats = 0;
	uint vehicles = 0;
	for (const LineVehicle &lv : line.vehicles) {
		uint own = 0;
		for (const Vehicle *u = Vehicle::GetIfValid(lv.vehicle); u != nullptr; u = u->Next()) {
			if (u->cargo_cap > 0 && IsCargoInClass(u->cargo_type, CargoClass::Passengers)) own += u->cargo_cap / CargoSpec::Get(u->cargo_type)->UnitsPerBaseUnit();
		}
		if (own == 0) continue;
		seats += own;
		vehicles++;
	}
	return vehicles == 0 ? 0 : CeilDiv(seats, vehicles);
}

/** Move @p record half way to @p count in the hours the line had a vehicle, or all the way in one never seen. */
static void AddDay(LineRiderRecord &record, const LineRiderCount &count)
{
	const auto blend = [](uint32_t before, uint32_t now, bool known) { return known ? (before + now + 1) / 2 : now; };
	for (uint8_t way = 0; way < 2; way++) {
		for (const uint8_t hour : SetBitIterator(count.seen)) {
			uint32_t &tenths = record.tenths[way][hour];
			tenths = blend(tenths, count.riders[way][hour] * 10, HasBit(record.seen, hour));
		}
		if (count.boarded[way] == 0) continue;
		const uint32_t percent = ClampTo<uint32_t>(static_cast<uint64_t>(count.aboard[way]) * 100 / count.boarded[way]);
		record.aboard[way] = static_cast<uint16_t>(blend(record.aboard[way], std::clamp(percent, 1U, MAX_ABOARD_PERCENT), record.aboard[way] != 0));
	}
	record.seen |= count.seen;
}

/** The departures @p hour's riders fill, in hundredths: the busier way's, as many as sit in the bus at its fullest point. */
static uint32_t NeedOfHour(const LineRiderRecord &record, uint hour, uint seats)
{
	uint64_t most = 0;
	for (uint8_t way = 0; way < 2; way++) {
		const uint64_t percent = record.aboard[way] == 0 ? 100 : record.aboard[way];
		most = std::max(most, record.tenths[way][hour] * percent);
	}
	return ClampTo<uint32_t>(CeilDivT<uint64_t>(most * 10, SEATS_FILLED_PERCENT * seats));
}

/**
 * Draw what nobody set by hand in @p line's plan for @p days from its riders.
 * @param line The line.
 * @param days The plan.
 * @param at_once Whatever the old one is worth.
 * @return Whether the plan changed.
 */
static bool DrawPlan(Line &line, LineDays days, bool at_once)
{
	LinePlan &plan = line.Plan(days);
	const LineRiderRecord &record = line.records[static_cast<size_t>(days)];
	const uint seats = LineSeats(line);
	if (line.freight || seats == 0 || record.seen == 0) return false;
	LineDrawInput input{
		.open = plan.open,
		.minutes = static_cast<uint16_t>(plan.WindowMinutes()),
		.seen = record.seen,
		.now = {plan.hours, plan.every},
		.hours_by_hand = plan.hours_by_hand,
		.every_by_hand = plan.every_by_hand,
	};
	for (const uint8_t hour : SetBitIterator(record.seen)) input.need[hour] = NeedOfHour(record, hour, seats);
	for (const uint8_t period : SetBitIterator(plan.every_by_hand)) {
		if (plan.every[period] == LINE_EVERY_VEHICLE) input.now.every[period] = std::max<uint16_t>(plan.every_vehicle, LINE_MIN_INTERVAL);
	}
	const LinePeriods drawn = DrawPeriods(input);
	if (!at_once && !DrawingPays(input, drawn)) return false;
	LinePeriods laid{drawn.hours, plan.every};
	for (size_t period = 0; period < LINE_PERIODS; period++) {
		if (!HasBit(plan.every_by_hand, period)) laid.every[period] = drawn.every[period];
	}
	if (laid == LinePeriods{plan.hours, plan.every}) return false;
	plan.hours = laid.hours;
	plan.every = laid.every;
	return true;
}

void RedrawLinePlan(Line &line, LineDays days)
{
	LinePlan &plan = line.Plan(days);
	const LinePlan unseen = DefaultLinePlan(days);
	for (size_t hour = 0; hour < plan.hours.size(); hour++) {
		if (!HasBit(plan.hours_by_hand, hour)) plan.hours[hour] = unseen.hours[hour];
	}
	for (size_t period = 0; period < LINE_PERIODS; period++) {
		if (!HasBit(plan.every_by_hand, period)) plan.every[period] = unseen.every[period];
	}
	DrawPlan(line, days, true);
}

/** Riders of yesterday's runs by the records of those runs, the ones still under way included. */
static uint64_t RidersByRun(const Line &line)
{
	uint64_t riders = 0;
	for (const LineTaken &taken : line.taken) {
		if (LineDayOf(line, taken.departure.tick) == line.yesterday.number) riders += taken.riders;
	}
	for (const LineVehicle &lv : line.vehicles) {
		if (lv.departed_at != INVALID_STATE_TICKS && LineDayOf(line, lv.departed.tick) == line.yesterday.number) riders += lv.riders;
	}
	return riders;
}

LineRiderSums YesterdayRiders(const Line &line)
{
	LineRiderSums sums;
	for (const std::array<uint32_t, 24> &way : line.yesterday.count.riders) sums.by_hour = std::accumulate(way.begin(), way.end(), sums.by_hour);
	sums.by_run = RidersByRun(line);
	const uint64_t apart = std::max(sums.by_hour, sums.by_run) - std::min(sums.by_hour, sums.by_run);
	/* A day begun again, or one the line had no vehicle for a while, has fewer by the hour. */
	const bool counted_all_day = static_cast<int>(CountBits(line.yesterday.count.seen)) * 60 >= line.yesterday.minutes;
	sums.agree = !counted_all_day || apart <= std::max(RIDERS_APART, sums.by_run / RIDERS_APART_PART);
	return sums;
}

/** Keep what each of yesterday's departures carried as the last day of its kind. */
static void KeepRuns(Line &line)
{
	std::vector<LineKeptRun> &kept = line.kept_runs[static_cast<size_t>(line.yesterday.kind)];
	kept.clear();
	if (line.freight) return;
	for (const LineTaken &entry : line.taken) {
		if (LineDayOf(line, entry.departure.tick) != line.yesterday.number) continue;
		kept.push_back({entry.departure.terminus, LineMinuteOf(entry.departure.tick), entry.riders, entry.left_behind});
	}
}

/** Put yesterday's count in the record of its kind, and draw that plan again. */
static void CloseYesterday(Line &line)
{
	LineServiceDay &day = line.yesterday;
	const LineRiderSums sums = YesterdayRiders(line);
	Debug(misc, 3, "line,{},closes day {},{} riders by hour,{} by run", line.index, day.number, sums.by_hour, sums.by_run);
	day.closed = true;
	KeepRuns(line);
	if (line.freight || day.count.seen == 0) return;
	AddDay(line.records[static_cast<size_t>(day.kind)], day.count);
	if (!line.Plan(day.kind).typed && DrawPlan(line, day.kind, false)) LinePlansChanged(line);
}

void TickLineRiders(Line &line)
{
	if (line.today.number == LINE_NO_DAY) return;
	const StateTicks now = _state_ticks;
	const StateTicks opened = LineDayStart(line, line.today.number);
	const int64_t into_day = (now - opened).base();
	const uint minute = LineMinuteOf(now);
	const bool hour_begins = std::min<int64_t>(into_day, minute % 60 * LINE_MINUTE_TICKS) < LINE_CHECK_TICKS;
	const bool running = line.today.runs.Any() && line.made_for.running[0] + line.made_for.running[1] > 0;
	if (hour_begins && running && into_day < line.today.minutes * LINE_MINUTE_TICKS) SetBit(line.today.count.seen, minute / 60);
	if (line.yesterday.number == LINE_NO_DAY || line.yesterday.closed) return;
	const StateTicks closes = std::min(opened + COUNT_CLOSES_AFTER_TICKS, LineDayStart(line, line.today.number + 1) - COUNT_CLOSES_BEFORE_TICKS);
	if (now >= closes) CloseYesterday(line);
}

uint LineRiderGap(const Line &line, LineDays days, uint8_t terminus)
{
	const LinePlan &plan = line.Plan(days);
	const LineRiderRecord &record = line.records[static_cast<size_t>(days)];
	const uint window = plan.WindowMinutes();
	std::vector<uint> taken;
	for (size_t i = 0; i < plan.runs.minutes[terminus].size(); i++) {
		if (plan.runs.marks[terminus][i] == LineRunMark::Taken) taken.push_back(plan.runs.minutes[terminus][i]);
	}
	if (taken.empty()) return 0;
	/* Riders by the hour they come, or any hour alike before the first count. */
	const uint64_t known = std::accumulate(record.tenths[terminus].begin(), record.tenths[terminus].end(), uint64_t{0});
	uint64_t riders = 0;
	uint64_t waits = 0;
	uint part;
	for (uint offset = 0; offset < window; offset += part) {
		part = std::min(60 - (plan.open + offset) % 60, window - offset);
		const uint64_t weight = known == 0 ? part : record.tenths[terminus][(plan.open + offset) / 60 % 24];
		const auto after = std::ranges::upper_bound(taken, offset + part / 2);
		const uint next = after == taken.end() ? window : *after;
		const uint before = after == taken.begin() ? 0 : *std::prev(after);
		riders += weight;
		waits += weight * (next - before);
	}
	return riders == 0 ? window : static_cast<uint>(std::max<uint64_t>(1, waits / riders));
}
