/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_list_gui.h The People list window and the button that opens it from a place's window. */

#ifndef PEEPS_PEEP_LIST_GUI_H
#define PEEPS_PEEP_LIST_GUI_H

#include "../station_type.h"
#include "../tile_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"

#include <optional>
#include <variant>

struct Industry;

/** Whose people a list shows: the whole map's, a town's residents, those aboard a vehicle, those at a station, or those of the building at a tile. */
using PeepListPlace = std::variant<std::monostate, TownID, VehicleID, StationID, TileIndex>;

/** Open the People list on @p place, or bring it there. */
void ShowPeepListWindow(const PeepListPlace &place);
/** Take @p place, which goes away now, out of the People list. A new vehicle or stop can take the same index before the list looks again. */
void ForgetPeepListPlace(const PeepListPlace &place);
/** The building at @p tile as a place people live in, work at or visit. */
std::optional<PeepListPlace> PeepBuildingPlace(TileIndex tile);
/** @p industry as the place its workers go. */
PeepListPlace IndustryPeoplePlace(const Industry *industry);
void PrintPeepListInfo();

#endif /* PEEPS_PEEP_LIST_GUI_H */
