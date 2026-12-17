/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_plan_cases.cpp The hidden peeps_plan test command: the rows of docs/design/line-periods.md the departures come from, and random days. */

#include "../stdafx.h"
#include "peep_cases.h"
#include "peep_line_plan.h"
#include "../console_func.h"
#include "../core/math_func.hpp"
#include "../core/random_func.hpp"
#include "../3rdparty/fmt/ranges.h"

#include <algorithm>
#include <chrono>

#include "../safeguards.h"

static constexpr uint16_t CLOSES_NEVER = LINE_DAY_MINUTES;

static std::string ClockOf(const LinePlanInput &input, uint offset)
{
	const uint minute = (input.open + offset) % LINE_DAY_MINUTES;
	return fmt::format("{:02}:{:02}", minute / 60, minute % 60);
}

static std::string RunsText(const LinePlanInput &input, const std::vector<uint16_t> &runs)
{
	static constexpr size_t FIRST = 14;
	std::string text;
	for (size_t i = 0; i < runs.size(); i++) {
		if (i < FIRST || i + 2 >= runs.size()) text += " " + ClockOf(input, runs[i]);
		if (i == FIRST && i + 2 < runs.size()) text += " ...";
	}
	return text;
}

/** The hours of a new line's weekday, low traffic outside 06:00 to 21:00. */
static std::array<LinePeriod, 24> UsualHours()
{
	std::array<LinePeriod, 24> hours;
	hours.fill(LinePeriod::Low);
	std::fill(hours.begin() + 6, hours.begin() + 21, LinePeriod::OffPeak);
	for (const uint from : {6, 16}) std::fill_n(hours.begin() + from, 3, LinePeriod::Peak);
	return hours;
}

/** A there-and-back line open from 05:00 to 00:00 whose legs take @p leg minutes. */
static LinePlanInput UsualLine(uint16_t leg, uint16_t fleet, std::array<uint16_t, LINE_PERIODS> every)
{
	LinePlanInput input;
	input.minutes = 19 * 60;
	input.hours = UsualHours();
	input.every = every;
	input.legs = {leg, leg};
	input.fleet = fleet;
	return input;
}

static bool RunsAt(const LinePlanInput &input, const std::vector<uint16_t> &runs, std::string_view clock)
{
	return std::ranges::any_of(runs, [&](uint16_t offset) { return ClockOf(input, offset) == clock; });
}

struct PlanCase {
	std::string_view row;
	LinePlanInput input;
	std::array<std::string_view, 3> first;  ///< Runs the first end must have.
	std::array<std::string_view, 3> far;    ///< Runs the far end must have.
	uint16_t every_vehicle;                 ///< Interval of a period run by every vehicle.
	uint16_t vehicles;
};

static std::vector<PlanCase> PlanCases()
{
	static constexpr std::array<uint16_t, LINE_PERIODS> ALL_MAX{};
	std::vector<PlanCase> cases;
	LinePlanInput half_past = UsualLine(30, 8, {10, 30, 60});
	half_past.open = 5 * 60 + 30;
	half_past.minutes -= 30;
	cases.push_back({"16", half_past, {"05:30", "06:00", "06:10"}, {"05:30", "06:00", "06:10"}, 0, 6});
	cases.push_back({"17", UsualLine(30, 8, {10, 30, 60}), {"08:50", "09:20", "09:50"}, {"08:50", "09:20", "09:50"}, 0, 6});
	cases.push_back({"18", half_past, {"05:30", "07:00", "23:50"}, {}, 0, 6});
	cases.push_back({"19", UsualLine(60, 8, {60, 60, 60}), {"05:00", "23:00", "00:00"}, {"05:00", "23:00", "00:00"}, 0, 2});
	cases.push_back({"21", UsualLine(60, 1, ALL_MAX), {"05:00", "07:00", "09:00"}, {"06:00", "08:00", "10:00"}, 120, 1});
	cases.push_back({"22", UsualLine(60, 3, ALL_MAX), {"05:00", "05:40", "06:20"}, {"05:20", "06:00", "06:40"}, 40, 3});
	LinePlanInput loop = UsualLine(120, 2, ALL_MAX);
	loop.loop = true;
	cases.push_back({"24", loop, {"05:00", "06:00", "07:00"}, {}, 60, 2});
	cases.push_back({"25", UsualLine(64, 8, {LINE_EVERY_VEHICLE, 30, 60}), {"05:00", "06:00", "06:16"}, {"06:00", "06:16", "06:32"}, 16, 8});
	cases.push_back({"26", UsualLine(64, 2, {LINE_EVERY_VEHICLE, 30, 60}), {"05:00", "09:00", "09:30"}, {}, 64, 5});
	cases.push_back({"27", UsualLine(120, 1, {30, 30, 30}), {"05:00", "05:30", "06:00"}, {"05:00", "05:30", "06:00"}, 0, 8});
	cases.push_back({"28", UsualLine(900, 1, ALL_MAX), {"05:00"}, {"05:00"}, LINE_DAY_MINUTES, 2});
	cases.push_back({"32", UsualLine(30, 4, {1440, 1440, 1440}), {"05:00"}, {"05:30"}, 0, 1});
	LinePlanInput round_the_clock = UsualLine(60, 2, ALL_MAX);
	round_the_clock.minutes = CLOSES_NEVER;
	cases.push_back({"4", round_the_clock, {"05:00", "06:00", "04:00"}, {"05:00", "06:00", "04:00"}, 60, 2});
	LinePlanInput last_minutes = UsualLine(60, 2, {LINE_EVERY_VEHICLE, 30, 60});
	last_minutes.loop = true;
	last_minutes.open = 5 * 60 + 30;
	last_minutes.minutes = 18 * 60 + 40;
	last_minutes.hours.fill(LinePeriod::Low);
	last_minutes.hours[0] = LinePeriod::Peak;
	cases.push_back({"54b", last_minutes, {"05:30", "23:30", "00:00"}, {}, 30, 2});
	return cases;
}

static CaseResult TryPlanCase(const PlanCase &row)
{
	const LinePlanDay day = MakeDepartures(row.input);
	Checks checks;
	checks.Expect(day.every_vehicle == row.every_vehicle, fmt::format("max is {}, not {}", day.every_vehicle, row.every_vehicle));
	checks.Expect(day.vehicles == row.vehicles, fmt::format("needs {}, not {}", day.vehicles, row.vehicles));
	for (uint end = 0; end < 2; end++) {
		for (const std::string_view clock : end == 0 ? row.first : row.far) {
			if (!clock.empty()) checks.Expect(RunsAt(row.input, day.runs[end], clock), fmt::format("no {} from end {}", clock, end));
		}
		if (end < row.input.Ends()) checks.Note(fmt::format("{} runs:{}", day.runs[end].size(), RunsText(row.input, day.runs[end])));
	}
	checks.Note(fmt::format("by period {} {} {}", day.takes[0], day.takes[1], day.takes[2]));
	return checks.Result();
}

/** A day's periods as letters, one an hour: peak, off-peak and low traffic, with a dash while the line is closed. */
static std::string HoursText(const LineDrawInput &input, const LinePeriods &drawn)
{
	std::string text;
	for (uint hour = 0; hour < 24; hour++) {
		const uint after = (hour * 60 + 59 + LINE_DAY_MINUTES - input.open) % LINE_DAY_MINUTES;
		text += after < input.minutes + 59U ? "POL"[static_cast<size_t>(drawn.hours[hour])] : '-';
	}
	return text;
}

struct DrawCase {
	std::string_view row;
	LineDrawInput input;
	std::string_view hours;                    ///< As HoursText has them, or empty for any.
	std::array<uint16_t, LINE_PERIODS> every;
	bool pays = true;                          ///< Whether the drawing replaces what the day ran on.
};

/** A line open from 05:00 to 00:00 that was never drawn, with every hour's riders known and the same. */
static LineDrawInput UsualRiders(uint32_t need)
{
	LineDrawInput input;
	input.minutes = 19 * 60;
	input.need.fill(need);
	input.seen = (1U << 24) - 1;
	input.now = {UsualHours(), {LINE_EVERY_VEHICLE, 30, 60}};
	return input;
}

static void SetNeed(LineDrawInput &input, std::initializer_list<uint> hours, uint32_t need)
{
	for (const uint hour : hours) input.need[hour] = need;
}

static std::vector<DrawCase> DrawCases()
{
	std::vector<DrawCase> cases;
	cases.push_back({"47", UsualRiders(150), "-----OOOOOOOOOOOOOOOOOOO", {30, 30, 30}});
	LineDrawInput two_levels = UsualRiders(150);
	SetNeed(two_levels, {7, 8, 17, 18}, 500);
	cases.push_back({"48", two_levels, "-----OOPPOOOOOOOOPPOOOOO", {12, 30, 30}});
	LineDrawInput three_levels = two_levels;
	SetNeed(three_levels, {5, 21, 22, 23}, 80);
	cases.push_back({"48 three levels", three_levels, "-----LOPPOOOOOOOOPPOOLLL", {12, 30, 60}});
	LineDrawInput too_many = UsualRiders(150);
	SetNeed(too_many, {7, 8}, 3000);
	cases.push_back({"49 more than 12 runs an hour", too_many, "-----OOPPOOOOOOOOOOOOOOO", {5, 30, 30}});
	LineDrawInput dip = UsualRiders(150);
	SetNeed(dip, {7, 9}, 500);
	cases.push_back({"50", dip, "-----OOPPPOOOOOOOOOOOOOO", {12, 30, 30}});
	LineDrawInput steady = two_levels;
	for (uint32_t &need : steady.need) need = need * 9 / 10;
	steady.now = {UsualHours(), {12, 30, 30}};
	steady.now.hours.fill(LinePeriod::OffPeak);
	for (const uint hour : {7, 8, 17, 18}) steady.now.hours[hour] = LinePeriod::Peak;
	cases.push_back({"51", steady, "", {12, 30, 30}, false});
	LineDrawInput fewer = steady;
	for (uint32_t &need : fewer.need) need /= 2;
	cases.push_back({"51 half the riders", fewer, "-----OOPPOOOOOOOOPPOOOOO", {20, 60, 60}});
	LineDrawInput fuller = steady;
	fuller.need[12] = 240;
	cases.push_back({"51 one hour a fifth too full", fuller, "-----LLPPLLLOLLLLPPLLLLL", {12, 20, 30}});
	LineDrawInput by_hand = UsualRiders(150);
	by_hand.hours_by_hand = 1U << 7 | 1U << 8;
	by_hand.now.hours[7] = by_hand.now.hours[8] = LinePeriod::Peak;
	cases.push_back({"52", by_hand, "-----OOPPOOOOOOOOOOOOOOO", {30, 30, 30}});
	LineDrawInput set_frequency = two_levels;
	set_frequency.every_by_hand = 1U << 1;
	set_frequency.now.every[1] = 20;
	cases.push_back({"53", set_frequency, "-----LLPPLLLLLLLLPPLLLLL", {12, 20, 30}});
	LineDrawInput out_of_order = UsualRiders(100);
	SetNeed(out_of_order, {7, 8, 17, 18}, 500);
	out_of_order.every_by_hand = 1U << 0 | 1U << 2;
	out_of_order.now.every = {90, 30, 60};
	cases.push_back({"54a", out_of_order, "-----LLOOLLLLLLLLOOLLLLL", {90, 12, 60}});
	LineDrawInput all_set = two_levels;
	all_set.every_by_hand = (1U << LINE_PERIODS) - 1;
	all_set.hours_by_hand = (1U << 24) - 1;
	all_set.now.every = {15, 20, 30};
	cases.push_back({"54", all_set, "-----LPPPOOOOOOOPPPOOLLL", {15, 20, 30}, false});
	LineDrawInput unseen = UsualRiders(150);
	unseen.seen &= ~((1U << 12) - 1);
	cases.push_back({"37", unseen, "-----LPPPOOOOOOOOOOOOOOO", {LINE_EVERY_VEHICLE, 30, 60}});
	return cases;
}

static CaseResult TryDrawCase(const DrawCase &row)
{
	const LinePeriods drawn = DrawPeriods(row.input);
	const std::string hours = HoursText(row.input, drawn);
	Checks checks;
	checks.Expect(row.hours.empty() || hours == row.hours, fmt::format("hours are not {}", row.hours));
	checks.Expect(drawn.every == row.every, fmt::format("frequencies are not {}", fmt::join(row.every, "/")));
	checks.Expect(DrawingPays(row.input, drawn) == row.pays, row.pays ? "it keeps the old one" : "it replaces the old one");
	checks.Note(fmt::format("hours {} every {}", hours, fmt::join(drawn.every, "/")));
	return checks.Result();
}

/** A day of riders with a morning and an evening rush, one hour at random with another number, some of it set by hand. */
static LineDrawInput RandomRiders(Randomizer &random)
{
	LineDrawInput input;
	input.open = static_cast<uint16_t>(random.Next(48) * 30);
	input.minutes = random.Next(5) == 0 ? CLOSES_NEVER : static_cast<uint16_t>(60 + random.Next(46) * 30);
	const uint32_t most = 1 + random.Next(random.Next(4) == 0 ? 3000 : 600);
	for (uint32_t &need : input.need) need = random.Next(most);
	input.seen = random.Next(3) == 0 ? random.Next(1U << 24) : (1U << 24) - 1;
	for (LinePeriod &period : input.now.hours) period = static_cast<LinePeriod>(random.Next(static_cast<uint32_t>(LINE_PERIODS)));
	for (uint16_t &every : input.now.every) every = static_cast<uint16_t>(LINE_MIN_INTERVAL + random.Next(120));
	if (random.Next(3) == 0) input.hours_by_hand = random.Next(1U << 24);
	if (random.Next(3) == 0) input.every_by_hand = static_cast<uint8_t>(random.Next(1U << LINE_PERIODS));
	return input;
}

/** What a drawing must never do, whatever the riders. */
static std::string_view BrokenDrawing(const LineDrawInput &input, const LinePeriods &drawn)
{
	for (uint hour = 0; hour < 24; hour++) {
		if ((HasBit(input.hours_by_hand, hour) || !HasBit(input.seen, hour)) && drawn.hours[hour] != input.now.hours[hour]) return "an hour set by hand or never seen moved";
	}
	for (size_t period = 0; period < LINE_PERIODS; period++) {
		if (HasBit(input.every_by_hand, period) && drawn.every[period] != input.now.every[period]) return "a frequency set by hand moved";
	}
	if (input.every_by_hand == 0 && !std::ranges::is_sorted(drawn.every)) return "a busier period leaves less often";
	LineDrawInput again = input;
	again.now = drawn;
	const LinePeriods redrawn = DrawPeriods(again);
	if (input.hours_by_hand == 0 && input.seen == (1U << 24) - 1 && redrawn != drawn && DrawingPays(again, redrawn)) return "the same riders drawn again change it";
	return {};
}

static void TryRandomDrawings(uint count, uint32_t seed)
{
	Randomizer random;
	random.SetSeed(seed);
	uint broken = 0;
	std::string first;
	std::chrono::duration<double, std::micro> total{};
	std::chrono::duration<double, std::micro> worst{};
	for (uint i = 0; i < count; i++) {
		const LineDrawInput input = RandomRiders(random);
		const auto start = std::chrono::steady_clock::now();
		const LinePeriods drawn = DrawPeriods(input);
		const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
		total += took;
		worst = std::max(worst, took);
		const std::string_view rule = BrokenDrawing(input, drawn);
		if (rule.empty() || broken++ > 0) continue;
		first = fmt::format("{}: need {} seen {:x} by hand {:x}/{:x} drawn {} every {}", rule, fmt::join(input.need, " "), input.seen, input.hours_by_hand, input.every_by_hand, HoursText(input, drawn), fmt::join(drawn.every, "/"));
	}
	IConsolePrint(broken == 0 ? CC_INFO : CC_ERROR, "plan,random drawings,{},{} of {} broken,{:.0f} us each,{:.0f} us worst {}", broken == 0 ? "ok" : "fail", broken, count, total.count() / count, worst.count(), first);
}

/** How a random day is drawn: anything a player can paint, or what a line gets from its riders. */
enum class RandomKind : uint8_t {
	Wild,
	Ordinary, ///< Periods of 2 hours or more, an opening from 04:00 to 08:00 and legs of 3 hours at most.
};

/** A day of random hours, frequencies, legs and fleet. */
static LinePlanInput RandomPlan(Randomizer &random, RandomKind kind)
{
	static constexpr std::array<uint16_t, 11> STEPS{5, 6, 10, 12, 15, 20, 30, 40, 60, 90, 120};
	LinePlanInput input;
	const bool ordinary = kind == RandomKind::Ordinary;
	input.open = static_cast<uint16_t>(ordinary ? 4 * 60 + random.Next(9) * 30 : random.Next(48) * 30);
	input.minutes = random.Next(5) == 0 ? CLOSES_NEVER : static_cast<uint16_t>(6 * 60 + random.Next(36) * 30);
	const bool blocks = random.Next(2) == 0;
	for (size_t hour = 0; hour < input.hours.size(); hour++) {
		const bool as_before = ordinary ? hour % 2 != 0 : blocks && hour > 0 && random.Next(3) != 0;
		input.hours[hour] = as_before ? input.hours[hour - 1] : static_cast<LinePeriod>(random.Next(static_cast<uint32_t>(LINE_PERIODS)));
	}
	for (uint16_t &every : input.every) every = random.Next(3) == 0 ? LINE_EVERY_VEHICLE : STEPS[random.Next(static_cast<uint32_t>(STEPS.size()))];
	input.loop = random.Next(4) == 0;
	const uint32_t longest_leg = !ordinary && random.Next(10) == 0 ? 900 : 180;
	input.legs[0] = static_cast<uint16_t>(5 + random.Next(longest_leg));
	input.legs[1] = random.Next(2) == 0 ? input.legs[0] : static_cast<uint16_t>(5 + random.Next(longest_leg));
	if (input.loop) input.legs[1] = 0;
	input.fleet = static_cast<uint16_t>(1 + random.Next(random.Next(3) == 0 ? 60 : 12));
	return input;
}

static std::string PlanText(const LinePlanInput &input, const LinePlanDay &day)
{
	std::string hours;
	for (const LinePeriod period : input.hours) hours += "POL"[static_cast<size_t>(period)];
	return fmt::format("open {} for {} min, every {} {} {}, legs {} {}{}, fleet {}, hours {}: max {}, vehicles {}", ClockOf(input, 0), input.minutes,
		input.every[0], input.every[1], input.every[2], input.legs[0], input.legs[1], input.loop ? " loop" : "", input.fleet, hours, day.every_vehicle, day.vehicles);
}

/** What random days broke, each with how often and the first plan that did. */
struct RandomDays {
	struct Broken {
		std::string_view rule;
		uint count;
		std::string first;
	};
	std::vector<Broken> broken;

	void Expect(bool holds, std::string_view rule, const LinePlanInput &input, const LinePlanDay &day)
	{
		if (holds) return;
		const auto found = std::ranges::find(this->broken, rule, &Broken::rule);
		if (found != this->broken.end()) {
			found->count++;
			return;
		}
		this->broken.push_back({rule, 1, PlanText(input, day)});
	}
};

static uint MissedRuns(const std::array<std::vector<uint16_t>, 2> &missed)
{
	return static_cast<uint>(missed[0].size() + missed[1].size());
}

/** The rules that hold for every day, for one @p input. */
static void CheckDay(RandomDays &days, const LinePlanInput &input, const LinePlanDay &day)
{
	if (!input.loop) days.Expect(day.runs[0].size() == day.runs[1].size(), "both ends run as often", input, day);
	for (uint end = 0; end < input.Ends(); end++) {
		const std::vector<uint16_t> &runs = day.runs[end];
		days.Expect(!runs.empty() && runs.back() <= input.minutes && runs.back() < LINE_DAY_MINUTES, "all runs inside the hours", input, day);
		for (size_t i = 1; i < runs.size(); i++) days.Expect(runs[i] >= runs[i - 1] + LINE_MIN_INTERVAL, "5 minutes apart", input, day);
	}
	for (size_t i = 1; i < day.runs[0].size(); i++) {
		const uint before = day.runs[0][i - 1];
		const uint after = day.runs[0][i];
		const LinePeriod period = input.PeriodAt(input.open + before);
		const bool same_hour = (input.open + before) / 60 == (input.open + after) / 60;
		const uint every = input.every[static_cast<size_t>(period)] == LINE_EVERY_VEHICLE ? day.every_vehicle : input.every[static_cast<size_t>(period)];
		days.Expect(!same_hour || after - before == std::max(every, LINE_MIN_INTERVAL), "the period's own frequency inside an hour", input, day);
	}
	const std::array<LineFleetDay, 4> same_days{{{0, &day.runs}, {LINE_DAY_MINUTES, &day.runs}, {2 * LINE_DAY_MINUTES, &day.runs}, {3 * LINE_DAY_MINUTES, &day.runs}}};
	days.Expect(RunFleet(same_days, input.legs, input.loop, std::nullopt).vehicles <= day.vehicles, "the count is enough", input, day);
	const LineFleetRun capped = RunFleet(same_days, input.legs, input.loop, day.vehicles);
	days.Expect(MissedRuns(capped.missed[1]) == 0, "no run without a vehicle at the count", input, day);
	days.Expect(std::ranges::max(day.takes) <= day.vehicles, "no period over the count", input, day);
	const bool one_period = std::ranges::count_if(day.takes, [](uint16_t takes) { return takes > 0; }) == 1;
	if (one_period && day.runs[0].size() > day.vehicles) days.Expect(std::ranges::max(day.takes) == day.vehicles, "a day of one period shows its count", input, day);
	const bool all_every_vehicle = std::ranges::all_of(input.every, [](uint16_t every) { return every == LINE_EVERY_VEHICLE; });
	/* A leg longer than the hours open leaves each end its own vehicle. */
	const bool one_vehicle_fits = input.Round() <= LINE_DAY_MINUTES && (input.loop || input.legs[0] <= input.minutes);
	if (all_every_vehicle && one_vehicle_fits) days.Expect(day.vehicles <= input.fleet || day.every_vehicle == LINE_MIN_INTERVAL, "max fits the fleet", input, day);
}

/** Departures no vehicle takes as the days of one plan turn into those of @p next, on the fleet the larger one needs. */
static uint PairMisses(const LinePlanInput &input, const LinePlanDay &day, const LinePlanInput &next_input, const LinePlanDay &next)
{
	static constexpr int32_t DAY = LINE_DAY_MINUTES;
	const int32_t opens_later = static_cast<int32_t>(next_input.open) - input.open;
	LineDayRuns last = day.runs;
	const std::array<size_t, 2> kept = LineRunsKept(day.runs, input.loop, DAY + opens_later);
	for (uint end = 0; end < input.Ends(); end++) last[end].resize(kept[end]);
	const std::array<LineFleetDay, 4> days{{{0, &day.runs}, {DAY, &last}, {2 * DAY + opens_later, &next.runs}, {3 * DAY + opens_later, &next.runs}}};
	const LineFleetRun run = RunFleet(days, input.legs, input.loop, std::max(day.vehicles, next.vehicles));
	return MissedRuns(run.missed[1]) + MissedRuns(run.missed[2]);
}

/** Days of two plans of one line back to back, as a Friday and a Saturday. A night of two legs or more between them mends every one. */
static void TryPairs(uint count, Randomizer &random, RandomKind kind)
{
	struct Pairs {
		uint tried = 0;
		uint missed = 0;
		uint runs = 0;
	};
	Pairs short_night;
	Pairs long_night;
	for (uint i = 0; i < count; i++) {
		const LinePlanInput input = RandomPlan(random, kind);
		LinePlanInput next_input = RandomPlan(random, kind);
		next_input.loop = input.loop;
		next_input.legs = input.legs;
		next_input.fleet = input.fleet;
		const int night = static_cast<int>(LINE_DAY_MINUTES + next_input.open) - input.open - input.minutes;
		Pairs &pairs = night >= 2 * std::max(input.legs[0], input.legs[1]) ? long_night : short_night;
		const uint missed = PairMisses(input, MakeDepartures(input), next_input, MakeDepartures(next_input));
		pairs.tried++;
		if (missed > 0) pairs.missed++;
		pairs.runs += missed;
	}
	const bool ordinary = kind == RandomKind::Ordinary;
	const bool holds = long_night.missed == 0 && (!ordinary || short_night.missed * 20 < count);
	IConsolePrint(holds ? CC_INFO : CC_ERROR, "plan,{} pairs,{},{} of {} with a night between and {} of {} without leave {} runs with no vehicle", ordinary ? "ordinary" : "wild", holds ? "ok" : "fail",
			long_night.missed, long_night.tried, short_night.missed, short_night.tried, long_night.runs + short_night.runs);
}

static void TryRandomDays(uint count, uint32_t seed)
{
	Randomizer random;
	random.SetSeed(seed);
	RandomDays days;
	std::chrono::duration<double, std::micro> total{};
	std::chrono::duration<double, std::micro> worst{};
	for (uint i = 0; i < count; i++) {
		const LinePlanInput input = RandomPlan(random, RandomKind::Wild);
		const auto start = std::chrono::steady_clock::now();
		const LinePlanDay day = MakeDepartures(input);
		const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
		total += took;
		worst = std::max(worst, took);
		CheckDay(days, input, day);
	}
	for (const RandomDays::Broken &rule : days.broken) IConsolePrint(CC_ERROR, "plan,random,fail,{},{} of {},{}", rule.rule, rule.count, count, rule.first);
	IConsolePrint(days.broken.empty() ? CC_INFO : CC_ERROR, "plan,random,{},{} days,{:.0f} us each,{:.0f} us worst", days.broken.empty() ? "ok" : "fail", count, total.count() / count, worst.count());
	TryPairs(count, random, RandomKind::Ordinary);
	TryPairs(count, random, RandomKind::Wild);
}

static bool ConPeepsPlan(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Try the departures a line gets from its periods. Usage: 'peeps_plan [days] [seed]'. Prints each case of the line periods blueprint with its runs, then lays [days] random days (10000 without a number) and checks them against a run of the fleet.");
		return true;
	}
	const std::optional<uint> count = argv.size() > 1 ? ParseArg<uint>(argv[1]) : 10000;
	const std::optional<uint32_t> seed = argv.size() > 2 ? ParseArg<uint32_t>(argv[2]) : 1;
	if (!count.has_value() || *count == 0 || !seed.has_value()) return false;
	for (const PlanCase &row : PlanCases()) {
		const CaseResult result = TryPlanCase(row);
		const bool holds = result.state == CaseState::Ok;
		IConsolePrint(holds ? CC_INFO : CC_ERROR, "plan,row {},{},{}", row.row, holds ? "ok" : "fail", result.detail);
	}
	for (const DrawCase &row : DrawCases()) {
		const CaseResult result = TryDrawCase(row);
		const bool holds = result.state == CaseState::Ok;
		IConsolePrint(holds ? CC_INFO : CC_ERROR, "plan,row {},{},{}", row.row, holds ? "ok" : "fail", result.detail);
	}
	TryRandomDays(*count, *seed);
	TryRandomDrawings(*count, *seed);
	return true;
}

void RegisterPeepPlanCommands()
{
	IConsole::CmdRegister("peeps_plan", ConPeepsPlan, ConHookPeepsTest);
}
