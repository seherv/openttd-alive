/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_problems_gui.h The Problems window, why peeps miss trips (REDESIGN.md Problems window). */

#ifndef PEEPS_PEEP_PROBLEMS_GUI_H
#define PEEPS_PEEP_PROBLEMS_GUI_H

#include "peep_problems.h"
#include "../town_type.h"

#include <cstddef>
#include <string>

void ShowProblemsWindow(TownID town, ProblemNeed need);
bool ProblemsWindowLists(TownID town, ProblemNeed need);
std::string ProblemsWindowState();
bool ClickProblemRow(size_t nth);

#endif /* PEEPS_PEEP_PROBLEMS_GUI_H */
