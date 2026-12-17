/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_service.h What the line code shares with its plans and days (docs/design/line-periods.md). */

#ifndef PEEP_LINE_SERVICE_H
#define PEEP_LINE_SERVICE_H

#include "peep_line.h"
#include "../settings_type.h"

static constexpr int64_t LINE_DAY_TICKS = PEEP_TICKS_PER_DAY;
static constexpr int64_t LINE_MINUTE_TICKS = PEEP_TICKS_PER_MINUTE;
/** How often a line checks its plans and its count of riders, each line on its own tick. */
static constexpr int64_t LINE_CHECK_TICKS = 256;

inline int64_t PeepTicksOf(StateTicks tick)
{
	return (tick - PeepClockStateTicksDelta()).base();
}

inline StateTicks StateTicksOfPeep(int64_t peep_ticks)
{
	return StateTicks{peep_ticks} + PeepClockStateTicksDelta();
}

/** A line day as it runs: yesterday and today as they began, a later day by the plan of its kind. */
struct LineDayView {
	StateTicks opens = INVALID_STATE_TICKS;
	uint minutes = 0;                     ///< Minutes its hours are open.
	const LineRuns *runs = nullptr;
	std::array<size_t, 2> kept{};         ///< How many of each end's runs leave before the next day begins.

	bool Any() const { return this->kept[0] > 0 || this->kept[1] > 0; }
};

LineDayView TimetableOfDay(const Line &line, int64_t day);
/** How far ahead a vehicle at @p terminus looks for a departure: two days, or to the end of the first day with one. */
StateTicks LineClaimUntil(const Line &line, uint8_t terminus, StateTicks now);
/** Whether @p line shuts for over an hour before its run at @p until, with none of that day's runs gone yet. */
bool LineShutBefore(const Line &line, StateTicks now, StateTicks until);

/**
 * Make @p line's departures again after an edit, and settle its vehicles on them. Today keeps its own.
 * @param line The line.
 * @param restart Begin today again with what is left of it, since its departures no longer fit the line.
 */
void LinePlansChanged(Line &line, bool restart = false);
/** Make the departures again when the fleet or the measured legs no longer fit them. */
void CheckLinePlans(Line &line);
/** Begin the next line day once its opening comes. */
void TickLineDay(Line &line);

/* In peep_line_riders.cpp. */

/** Count those who got on at the terminus @p lv leaves now, on the departure it takes. */
void CountLineBoarding(Line &line, LineVehicle &lv);
/** Note how many people are aboard as @p front leaves a stop. */
void CountLineAboard(LineVehicle &lv, const Vehicle *front);
/** A vehicle finished @p run with @p riders, of whom @p fullest at most were aboard at once. */
void CountLineRun(Line &line, const LineDeparture &run, uint32_t riders, uint32_t fullest);
/** Note the hours @p line had a vehicle, and close yesterday's count when it is due. */
void TickLineRiders(Line &line);
/** Let the riders set whatever of @p line's plan for @p days nobody set by hand, the hours and frequencies of a new line before any were counted. */
void RedrawLinePlan(Line &line, LineDays days);
/** Minutes between two runs @p line makes from @p terminus on @p days, averaged over its riders by the hour they come. 0 without a run. */
uint LineRiderGap(const Line &line, LineDays days, uint8_t terminus);

/* In peep_line.cpp. */

void PurgeLineVehicles(Line &line);
/** Let go of held departures no day has any more, so their vehicles claim again. */
void DropStaleHolds(Line &line);
/** Point each terminus's dispatch schedule at today's departures, so timetables and departure boards show them. */
void ProjectSchedules(const Line &line);
std::optional<Ticks> LineLegBudget(const Line &line, uint8_t terminus);
/** The leg from @p terminus by distance at a usual speed, for a line no vehicle ran yet. */
Ticks LineLegGuess(const Line &line, uint8_t terminus);

#endif /* PEEP_LINE_SERVICE_H */
