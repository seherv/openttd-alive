/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_view.h The person window (docs/ui/people-follow.md). None of it is game state. */

#ifndef PEEP_VIEW_H
#define PEEP_VIEW_H

#include "peep_route.h"

#include <cstdint>

void ShowPeepWindow(uint32_t index);
/** The vehicle or stop the open window of peep @p index follows it at, neither with no window open. Two vehicles can carry the same trip, so the list asks for the same one. */
PeepHolder ShownPeepHolder(uint32_t index);
void PrintPeepWindowInfo();
bool ClickPeepWindowFollow();

#endif /* PEEP_VIEW_H */
