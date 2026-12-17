/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_plan.h The departures a day of a line gets from how busy each hour is (docs/design/line-periods.md). Reads no game state. */

#ifndef PEEPS_PEEP_LINE_PLAN_H
#define PEEPS_PEEP_LINE_PLAN_H

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/** Minutes in a peep day, the bound of every timetable minute. */
static constexpr uint LINE_DAY_MINUTES = 24 * 60;
/** The shortest time between two departures from one end. */
static constexpr uint LINE_MIN_INTERVAL = 5;

/** How busy an hour of a passenger line is. */
enum class LinePeriod : uint8_t {
	Peak,
	OffPeak,
	Low,
	End,
};
static constexpr size_t LINE_PERIODS = static_cast<size_t>(LinePeriod::End);

/** The frequency of a period that runs as often as the fleet can. */
static constexpr uint16_t LINE_EVERY_VEHICLE = 0;

/** What a day's departures are laid from. */
struct LinePlanInput {
	uint16_t open = 5 * 60;                        ///< First departure on the peep clock.
	uint16_t minutes = LINE_DAY_MINUTES;           ///< How long after it the last one can leave. A whole day runs round the clock.
	std::array<LinePeriod, 24> hours{};            ///< By hour of the peep clock.
	std::array<uint16_t, LINE_PERIODS> every{};    ///< Minutes between departures in each period, or #LINE_EVERY_VEHICLE.
	bool loop = false;                             ///< One end, which each run comes back to. Else two, with the far end's departures too.
	std::array<uint16_t, 2> legs{};                ///< Minutes from each end until the vehicle can leave the next one.
	uint16_t fleet = 1;                            ///< Vehicles the line has for it.

	LinePeriod PeriodAt(uint minute) const { return this->hours[minute / 60 % 24]; }
	uint Round() const { return this->loop ? this->legs[0] : this->legs[0] + this->legs[1]; }
	uint Ends() const { return this->loop ? 1 : 2; }
};

/** Departures of one day by end, in minutes after the opening, sorted. */
using LineDayRuns = std::array<std::vector<uint16_t>, 2>;

/** A day's departures and what they take. */
struct LinePlanDay {
	LineDayRuns runs;
	uint16_t every_vehicle = 0;                 ///< Minutes between departures where a period runs as often as the fleet can, 0 with no such period.
	uint16_t vehicles = 0;                      ///< Vehicles the day takes, night and the next morning included.
	std::array<uint16_t, LINE_PERIODS> takes{}; ///< Vehicles each period's frequency takes by itself.
};

LinePlanDay MakeDepartures(const LinePlanInput &input);
/** How many of a day's departures each end still runs when the next day begins @p until minutes after its opening. */
std::array<size_t, 2> LineRunsKept(const LineDayRuns &runs, bool loop, uint until);

/** A day to run on a fleet: when it opens, in minutes from any one start, and its departures. */
struct LineFleetDay {
	int32_t opens;
	const LineDayRuns *runs;
};
/** What a fleet did with days of departures. */
struct LineFleetRun {
	uint vehicles = 0;                          ///< Vehicles it took, at most the cap.
	std::vector<std::array<std::vector<uint16_t>, 2>> missed; ///< By day and end, the departures no vehicle took.
};
LineFleetRun RunFleet(std::span<const LineFleetDay> days, const std::array<uint16_t, 2> &legs, bool loop, std::optional<uint> cap);

/** How busy each hour of a day is and how often each period leaves, in minutes. */
struct LinePeriods {
	std::array<LinePeriod, 24> hours{};
	std::array<uint16_t, LINE_PERIODS> every{};

	bool operator==(const LinePeriods &other) const = default;
};

/** What a day's periods are drawn from. */
struct LineDrawInput {
	uint16_t open = 5 * 60;                ///< First departure on the peep clock.
	uint16_t minutes = LINE_DAY_MINUTES;   ///< How long after it the last one can leave.
	std::array<uint32_t, 24> need{};       ///< Departures each hour's riders fill, in hundredths.
	uint32_t seen = 0;                     ///< A bit for each hour whose riders are known. Any other keeps its period.
	LinePeriods now;                       ///< What the day runs on. A frequency of #LINE_EVERY_VEHICLE was never drawn.
	uint32_t hours_by_hand = 0;            ///< A bit for each hour the drawing leaves alone.
	uint8_t every_by_hand = 0;             ///< A bit for each frequency it leaves alone.
};

LinePeriods DrawPeriods(const LineDrawInput &input);
bool DrawingPays(const LineDrawInput &input, const LinePeriods &drawn);

#endif /* PEEPS_PEEP_LINE_PLAN_H */
