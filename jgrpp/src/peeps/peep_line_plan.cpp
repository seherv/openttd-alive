/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_plan.cpp The departures a day of a line gets from how busy each hour is (docs/design/line-periods.md). */

#include "../stdafx.h"
#include "../core/bitmath_func.hpp"
#include "../core/math_func.hpp"
#include "peep_line_plan.h"

#include <algorithm>
#include <climits>
#include <tuple>

#include "../safeguards.h"

/** Past this many minutes the interval of a period run by every vehicle is rounded up to 5 of them. */
static constexpr uint ROUND_INTERVAL_FROM = 10;
static constexpr uint ROUND_MINUTES = 5;

/** The frequencies riders are given, in minutes between departures. Nobody waits over an hour for the next one. */
static constexpr std::array<uint16_t, 8> DRAWN_FREQUENCIES{5, 6, 10, 12, 15, 20, 30, 60};
/** How much fuller than full, in percent, an hour gets before a new drawing replaces the old one. */
static constexpr uint DRAW_TOO_FULL_PERCENT = 115;
/** A new drawing also replaces the old one when it runs under this share of its departures. */
static constexpr uint DRAW_FEWER_RUNS_PERCENT = 85;

/**
 * The first end's departures with @p every_vehicle minutes between two where a period runs every vehicle. Each one leaves
 * as soon as its own hour's interval has passed since the last, the next day's first one too.
 */
static std::vector<uint16_t> FirstEndRuns(const LinePlanInput &input, uint every_vehicle)
{
	const auto interval_at = [&](uint offset) -> uint {
		const uint every = input.every[static_cast<size_t>(input.PeriodAt(input.open + offset))];
		return std::max(LINE_MIN_INTERVAL, every == LINE_EVERY_VEHICLE ? every_vehicle : every);
	};
	const uint last = input.minutes == LINE_DAY_MINUTES ? LINE_DAY_MINUTES - 1 : input.minutes;
	std::vector<uint16_t> runs{0};
	for (;;) {
		const uint before = runs.back();
		uint offset = before + LINE_MIN_INTERVAL;
		while (offset <= last && offset - before < interval_at(offset)) {
			const uint next_hour = offset + 60 - (input.open + offset) % 60;
			offset = std::min(before + interval_at(offset), next_hour);
		}
		if (offset > last) break;
		runs.push_back(static_cast<uint16_t>(offset));
	}
	while (runs.size() > 1 && LINE_DAY_MINUTES - runs.back() < interval_at(0)) runs.pop_back();
	return runs;
}

/** The far end's departures: the first end's @p shift minutes later, with one more at the opening when @p at_opening. */
static LineDayRuns BothEnds(const LinePlanInput &input, const std::vector<uint16_t> &first_end, uint shift, bool at_opening)
{
	LineDayRuns runs{first_end};
	if (input.loop) return runs;
	const uint last = input.minutes == LINE_DAY_MINUTES ? LINE_DAY_MINUTES - 1 : input.minutes;
	if (at_opening) runs[1].push_back(0);
	for (const uint16_t offset : first_end) {
		if (offset + shift <= last) runs[1].push_back(static_cast<uint16_t>(offset + shift));
	}
	const size_t pairs = std::min(runs[0].size(), runs[1].size());
	for (std::vector<uint16_t> &end : runs) end.resize(pairs);
	return runs;
}

/** Vehicles a day of @p runs takes when every day is alike: those each end must have at the opening, and those still under way then. */
static uint VehiclesFor(const LinePlanInput &input, const LineDayRuns &runs)
{
	uint vehicles = 0;
	static thread_local std::vector<uint16_t> arrivals;
	for (uint end = 0; end < input.Ends(); end++) {
		const uint from = input.loop ? 0 : 1 - end;
		arrivals.clear();
		size_t wrapped = 0;
		for (const uint16_t offset : runs[from]) {
			const uint arrival = offset + input.legs[from];
			vehicles += arrival / LINE_DAY_MINUTES;
			if (arrival >= LINE_DAY_MINUTES && wrapped == 0) wrapped = arrivals.size() + 1;
			arrivals.push_back(static_cast<uint16_t>(arrival % LINE_DAY_MINUTES));
		}
		if (wrapped > 0) std::ranges::sort(arrivals);
		uint lacking = 0;
		size_t arrived = 0;
		for (size_t left = 0; left < runs[end].size(); left++) {
			while (arrived < arrivals.size() && arrivals[arrived] <= runs[end][left]) arrived++;
			if (left + 1 > arrived + lacking) lacking = static_cast<uint>(left + 1 - arrived);
		}
		vehicles += lacking;
	}
	return vehicles;
}

/** How a day's far end is laid, best first. */
struct FarEnd {
	uint vehicles = UINT_MAX;
	bool no_opening = true;
	bool off_round = true;
	uint shift = 0;

	auto operator<=>(const FarEnd &other) const = default;
};

/** The cheapest day on @p every_vehicle minutes where a period runs every vehicle. */
static LinePlanDay LayDay(const LinePlanInput &input, uint every_vehicle)
{
	LinePlanDay day;
	const std::vector<uint16_t> first_end = FirstEndRuns(input, every_vehicle);
	if (input.loop) {
		day.runs = {first_end};
		day.vehicles = static_cast<uint16_t>(VehiclesFor(input, day.runs));
		return day;
	}
	uint longest = LINE_MIN_INTERVAL;
	for (size_t i = 1; i < first_end.size(); i++) longest = std::max<uint>(longest, first_end[i] - first_end[i - 1]);
	if (first_end.size() == 1) longest = std::min<uint>(input.legs[0], input.minutes);
	FarEnd best;
	for (uint shift = 0; shift <= longest; shift++) {
		for (const bool at_opening : {true, false}) {
			if (at_opening && shift < LINE_MIN_INTERVAL) continue;
			LineDayRuns runs = BothEnds(input, first_end, shift, at_opening);
			if (runs[1].empty()) continue;
			const FarEnd tried{VehiclesFor(input, runs), !at_opening && shift != 0, shift % ROUND_MINUTES != 0, shift};
			if (tried >= best) continue;
			best = tried;
			day.runs = std::move(runs);
		}
	}
	day.vehicles = static_cast<uint16_t>(best.vehicles);
	return day;
}

/** Minutes from @p minute to the start of the next hour. */
static uint MinutesToNextHour(uint minute)
{
	return 60 - minute % 60;
}

/** Vehicles each period's frequency takes kept up for a whole round, at most those the day takes, and none for a period with no hours. */
static std::array<uint16_t, LINE_PERIODS> VehiclesByPeriod(const LinePlanInput &input, const LinePlanDay &day)
{
	std::array<uint16_t, LINE_PERIODS> takes{};
	for (uint offset = 0; offset <= input.minutes; offset += MinutesToNextHour(input.open + offset)) {
		const size_t period = static_cast<size_t>(input.PeriodAt(input.open + offset));
		const uint every = input.every[period] == LINE_EVERY_VEHICLE ? day.every_vehicle : input.every[period];
		const uint round_takes = CeilDiv(std::max(input.Round(), 1U), std::max(every, LINE_MIN_INTERVAL));
		takes[period] = static_cast<uint16_t>(std::min<uint>(round_takes, day.vehicles));
	}
	return takes;
}

/**
 * The departures of a day of @p input. The first leaves at the opening, and the far end runs the same list some minutes
 * later, which costs the fewest vehicles. Where a period runs every vehicle its interval is the shortest the fleet can keep.
 */
LinePlanDay MakeDepartures(const LinePlanInput &input)
{
	const uint round = std::max(input.Round(), LINE_MIN_INTERVAL);
	const uint fleet = std::max<uint>(input.fleet, 1);
	bool runs_every_vehicle = false;
	for (uint offset = 0; offset <= input.minutes; offset += MinutesToNextHour(input.open + offset)) {
		runs_every_vehicle |= input.every[static_cast<size_t>(input.PeriodAt(input.open + offset))] == LINE_EVERY_VEHICLE;
	}

	const uint shortest = std::clamp(CeilDiv(round, fleet), LINE_MIN_INTERVAL, LINE_DAY_MINUTES);
	LinePlanDay day = LayDay(input, shortest);
	if (runs_every_vehicle) {
		day.every_vehicle = static_cast<uint16_t>(shortest);
		const uint longest = std::min(round, LINE_DAY_MINUTES);
		if (day.vehicles > fleet && longest > shortest) {
			LinePlanDay fits = LayDay(input, longest);
			/* Over the fleet even so, the set frequencies alone need more than the line has, and longer waits in this period mend nothing. */
			if (fits.vehicles <= fleet) {
				uint over = shortest;
				uint interval = longest;
				while (interval - over > 1) {
					const uint between = (over + interval) / 2;
					LinePlanDay tried = LayDay(input, between);
					if (tried.vehicles > fleet) {
						over = between;
						continue;
					}
					interval = between;
					fits = std::move(tried);
				}
				day = std::move(fits);
				day.every_vehicle = static_cast<uint16_t>(interval);
			}
		}
		const uint rounded = Ceil(day.every_vehicle, ROUND_MINUTES);
		if (day.every_vehicle > ROUND_INTERVAL_FROM && rounded != day.every_vehicle && day.vehicles <= fleet) {
			LinePlanDay even = LayDay(input, rounded);
			if (even.vehicles == day.vehicles) {
				day = std::move(even);
				day.every_vehicle = static_cast<uint16_t>(rounded);
			}
		}
	}
	day.takes = VehiclesByPeriod(input, day);
	return day;
}

std::array<size_t, 2> LineRunsKept(const LineDayRuns &runs, bool loop, uint until)
{
	std::array<size_t, 2> cut{};
	for (uint8_t end = 0; end < 2; end++) cut[end] = runs[end].end() - std::ranges::lower_bound(runs[end], until);
	/* As many at each end, so each end keeps the vehicles its next day starts with. */
	if (!loop) cut.fill(std::max(cut[0], cut[1]));
	std::array<size_t, 2> kept{};
	for (uint8_t end = 0; end < 2; end++) kept[end] = runs[end].size() - std::min(cut[end], runs[end].size());
	return kept;
}

/**
 * Run @p days in turn on a fleet that grows as departures need it, up to @p cap vehicles, so vehicles left at the wrong
 * end overnight show.
 * @param days The days, each opening after the one before.
 * @param legs Minutes from each end until the vehicle can leave the next one.
 * @param loop Every run comes back to its own end.
 * @param cap Most vehicles, or nothing for as many as it takes.
 * @return The vehicles it took and the departures without one.
 */
LineFleetRun RunFleet(std::span<const LineFleetDay> days, const std::array<uint16_t, 2> &legs, bool loop, std::optional<uint> cap)
{
	struct Departure {
		int32_t minute;
		uint8_t end;
		uint16_t offset;
		size_t day;
		auto operator<=>(const Departure &other) const = default;
	};
	std::vector<Departure> departures;
	for (size_t day = 0; day < days.size(); day++) {
		for (uint8_t end = 0; end < 2; end++) {
			for (const uint16_t offset : (*days[day].runs)[end]) departures.push_back({days[day].opens + offset, end, offset, day});
		}
	}
	std::ranges::sort(departures);

	struct Vehicle {
		uint8_t at;
		int32_t free_from;
	};
	std::vector<Vehicle> fleet;
	LineFleetRun run;
	run.missed.resize(days.size());
	for (const Departure &departure : departures) {
		Vehicle *pick = nullptr;
		/* The last one in leaves first, so one that stood the night is still there to run over to the other end. */
		for (Vehicle &vehicle : fleet) {
			if (vehicle.at != departure.end || vehicle.free_from > departure.minute) continue;
			if (pick == nullptr || vehicle.free_from > pick->free_from) pick = &vehicle;
		}
		/* None free here, so one idle at the other end runs over empty, as a line vehicle does (EmptyRunDeparture). */
		for (Vehicle &vehicle : fleet) {
			if (pick != nullptr || loop) break;
			if (vehicle.at == departure.end || vehicle.free_from + legs[vehicle.at] > departure.minute) continue;
			pick = &vehicle;
		}
		if (pick == nullptr && cap.has_value() && fleet.size() >= *cap) {
			run.missed[departure.day][departure.end].push_back(departure.offset);
			continue;
		}
		if (pick == nullptr) pick = &fleet.emplace_back(Vehicle{departure.end, departure.minute});
		pick->at = loop ? departure.end : 1 - departure.end;
		pick->free_from = departure.minute + legs[departure.end];
	}
	run.vehicles = static_cast<uint>(fleet.size());
	return run;
}

/** The minutes of each clock hour a day opening at @p open is open, @p minutes in all. */
static std::array<uint, 24> MinutesOpen(uint open, uint minutes)
{
	std::array<uint, 24> hours{};
	uint chunk;
	for (uint offset = 0; offset < minutes; offset += chunk) {
		const uint clock = (open + offset) % LINE_DAY_MINUTES;
		chunk = std::min(60 - clock % 60, minutes - offset);
		hours[clock / 60] += chunk;
	}
	return hours;
}

/** Departures @p minutes of an hour have at one every @p every minutes, in hundredths. Part of an hour has one at least, the day's first or last. */
static uint RunsIn(uint minutes, uint every)
{
	const uint runs = minutes * 100 / every;
	return minutes < 60 ? std::max(runs, 100U) : runs;
}

namespace {

/** Lays a day's hours on three frequencies. */
class PeriodDrawing {
public:
	explicit PeriodDrawing(const LineDrawInput &input) : input(input), open(MinutesOpen(input.open, input.minutes)) {}

	/** How good a drawing is, best first. */
	struct Cost {
		uint64_t left_over = UINT64_MAX; ///< Departures its riders fill past those it has, in hundredths.
		uint runs = 0;                   ///< Departures in the hours whose riders are known, in hundredths.
		size_t periods = 0;              ///< Periods of the hours it lays.
		uint names = 0;                  ///< One level is off-peak and two are peak and off-peak: 2 without off-peak, 1 with low traffic.

		auto operator<=>(const Cost &other) const = default;
	};

	bool Open(uint hour) const { return this->open[hour] > 0; }
	bool Seen(uint hour) const { return this->Open(hour) && HasBit(this->input.seen, hour); }
	bool Free(uint hour) const { return this->Seen(hour) && !HasBit(this->input.hours_by_hand, hour); }

	/** The hours on @p every: each free one takes the longest frequency that carries its riders, or else the shortest. */
	LinePeriods Lay(const std::array<uint16_t, LINE_PERIODS> &every) const
	{
		LinePeriods laid{this->input.now.hours, every};
		for (uint hour = 0; hour < 24; hour++) {
			if (!this->Free(hour)) continue;
			std::tuple<bool, int, int> best{true, INT_MAX, 0};
			for (const LinePeriod period : {LinePeriod::OffPeak, LinePeriod::Peak, LinePeriod::Low}) {
				const uint minutes = every[static_cast<size_t>(period)];
				const int runs = static_cast<int>(RunsIn(this->open[hour], minutes));
				const bool full = runs < static_cast<int>(this->input.need[hour]);
				const std::tuple<bool, int, int> tried{full, full ? -runs : runs, -static_cast<int>(minutes)};
				if (tried >= best) continue;
				best = tried;
				laid.hours[hour] = period;
			}
		}
		return laid;
	}

	Cost CostOf(const LinePeriods &laid) const
	{
		Cost cost{.left_over = 0};
		std::array<bool, LINE_PERIODS> used{};
		for (uint hour = 0; hour < 24; hour++) {
			if (!this->Seen(hour)) continue;
			const uint runs = this->RunsAt(laid, hour);
			cost.runs += runs;
			if (this->input.need[hour] > runs) cost.left_over += this->input.need[hour] - runs;
			if (this->Free(hour)) used[static_cast<size_t>(laid.hours[hour])] = true;
		}
		cost.periods = std::ranges::count(used, true);
		cost.names = (used[static_cast<size_t>(LinePeriod::OffPeak)] ? 0 : 2) + (used[static_cast<size_t>(LinePeriod::Low)] ? 1 : 0);
		return cost;
	}

	/** Whether an open hour of @p laid whose riders are known, or else one whose riders are not, is in @p period. */
	bool Uses(const LinePeriods &laid, LinePeriod period, bool seen) const
	{
		for (uint hour = 0; hour < 24; hour++) {
			if (this->Open(hour) && this->Seen(hour) == seen && laid.hours[hour] == period) return true;
		}
		return false;
	}

	uint RunsAt(const LinePeriods &laid, uint hour) const
	{
		return RunsIn(this->open[hour], laid.every[static_cast<size_t>(laid.hours[hour])]);
	}

	/** Join each hour that stands alone under two busier ones of one period to them. */
	void FillDips(LinePeriods &laid) const
	{
		const std::array<LinePeriod, 24> drawn = laid.hours;
		for (uint hour = 0; hour < 24; hour++) {
			const uint before = (hour + 23) % 24;
			const uint after = (hour + 1) % 24;
			if (!this->Free(hour) || !this->Open(before) || !this->Open(after) || drawn[before] != drawn[after]) continue;
			const uint busier = laid.every[static_cast<size_t>(drawn[before])];
			if (busier < laid.every[static_cast<size_t>(drawn[hour])]) laid.hours[hour] = drawn[before];
		}
	}

private:
	const LineDrawInput &input;
	const std::array<uint, 24> open;
};

} // namespace

/**
 * The periods that carry every hour's riders on the fewest departures. Of the 120 ways to pick three frequencies the one
 * that leaves the fewest people behind wins, then the one with the fewest departures, then the one with the fewest periods.
 */
LinePeriods DrawPeriods(const LineDrawInput &input)
{
	const PeriodDrawing drawing(input);
	std::array<std::vector<uint16_t>, LINE_PERIODS> choices;
	for (size_t period = 0; period < LINE_PERIODS; period++) {
		std::vector<uint16_t> &choice = choices[period];
		if (HasBit(input.every_by_hand, period)) {
			choice.push_back(input.now.every[period]);
			continue;
		}
		choice.assign(DRAWN_FREQUENCIES.begin(), DRAWN_FREQUENCIES.end());
		/* A free one can equal a set one that is no frequency of the list. */
		for (const uint8_t set : SetBitIterator(input.every_by_hand)) choice.push_back(input.now.every[set]);
	}
	/* Two set by hand can be out of order, and off-peak between two such has no place that keeps the order. */
	const auto by_hand = [&](LinePeriod period) { return HasBit(input.every_by_hand, static_cast<size_t>(period)); };
	const bool set_out_of_order = by_hand(LinePeriod::Peak) && by_hand(LinePeriod::Low)
			&& input.now.every[static_cast<size_t>(LinePeriod::Peak)] > input.now.every[static_cast<size_t>(LinePeriod::Low)];
	const auto in_order = [&](size_t a, uint16_t every_a, size_t b, uint16_t every_b) {
		return set_out_of_order || every_a <= every_b || (HasBit(input.every_by_hand, a) && HasBit(input.every_by_hand, b));
	};
	LinePeriods best = input.now;
	PeriodDrawing::Cost best_cost;
	for (const uint16_t peak : choices[0]) {
		for (const uint16_t off_peak : choices[1]) {
			if (!in_order(0, peak, 1, off_peak)) continue;
			for (const uint16_t low : choices[2]) {
				if (!in_order(1, off_peak, 2, low) || !in_order(0, peak, 2, low)) continue;
				LinePeriods laid = drawing.Lay({peak, off_peak, low});
				const PeriodDrawing::Cost cost = drawing.CostOf(laid);
				if (cost >= best_cost) continue;
				best_cost = cost;
				best = std::move(laid);
			}
		}
	}
	if (best_cost.left_over == UINT64_MAX) return best;
	drawing.FillDips(best);
	/* A period no rider asks for keeps its frequency for the hours nobody knows yet, or else takes the off-peak one. */
	const uint16_t off_peak = best.every[static_cast<size_t>(LinePeriod::OffPeak)];
	for (const LinePeriod period : {LinePeriod::Peak, LinePeriod::Low}) {
		const size_t index = static_cast<size_t>(period);
		if (HasBit(input.every_by_hand, index) || drawing.Uses(best, period, true)) continue;
		const uint16_t before = drawing.Uses(best, period, false) ? input.now.every[index] : off_peak;
		best.every[index] = period == LinePeriod::Peak ? std::min(before, off_peak) : std::max(before, off_peak);
	}
	return best;
}

/** Whether @p drawn is worth a new timetable: an hour of the old one is too full, or it runs far more than the riders need. */
bool DrawingPays(const LineDrawInput &input, const LinePeriods &drawn)
{
	if (drawn == input.now) return false;
	if (std::ranges::find(input.now.every, LINE_EVERY_VEHICLE) != input.now.every.end()) return true;
	const PeriodDrawing drawing(input);
	for (uint hour = 0; hour < 24; hour++) {
		if (drawing.Seen(hour) && input.need[hour] * 100 > drawing.RunsAt(input.now, hour) * DRAW_TOO_FULL_PERCENT) return true;
	}
	return drawing.CostOf(drawn).runs * 100 < drawing.CostOf(input.now).runs * DRAW_FEWER_RUNS_PERCENT;
}
