/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_board.h The stop board's hooks in the departures window. */

#ifndef PEEP_LINE_BOARD_H
#define PEEP_LINE_BOARD_H

#include "../departures_type.h"
#include "../core/geometry_type.hpp"
#include "../station_type.h"
#include "../vehicle_type.h"

#include <span>

/**
 * Swap the departures of line vehicles at @p station for the line timetable's runs.
 * @param departures The board's list, as JGR built it.
 * @param mode Live or the day's schedule.
 * @param station The board's station.
 * @param vehicles The vehicles the board lists.
 * @param types Departures, arrivals or both.
 */
void ApplyLineDepartures(DepartureList &departures, DeparturesSourceMode mode, StationID station, std::span<const Vehicle *> vehicles, DepartureTypes types);

/** Print the line rows a board at @p station shows, live or for the day, and open its departures window. */
void PrintLineBoard(StationID station, bool live);

#endif /* PEEP_LINE_BOARD_H */
