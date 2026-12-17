/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_roadruns.h The bus sampler's tick hook, armed only by the peeps_roadruns test command. */

#ifndef PEEPS_PEEP_ROADRUNS_H
#define PEEPS_PEEP_ROADRUNS_H

#include <cstdint>

/** Ticks the bus sampler has left, 0 while it is not armed. */
extern uint32_t _road_runs_sample_ticks;

/** Samples every bus once its interval comes round, and disarms when the ticks run out. Reads only. */
void SampleRoadRunBuses();

void RegisterPeepRoadRunsCommands();

#endif /* PEEPS_PEEP_ROADRUNS_H */
