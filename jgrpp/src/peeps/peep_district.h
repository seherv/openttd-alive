/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_district.h A town's named districts and the road words a stop takes (DESIGN.md Station names, Districts). */

#ifndef PEEPS_PEEP_DISTRICT_H
#define PEEPS_PEEP_DISTRICT_H

#include "../strings_type.h"
#include "../tile_type.h"
#include "../tilearea_type.h"
#include "../town_type.h"

#include <string_view>
#include <vector>

struct TownSatellite;
enum class TownDistrictSource : uint8_t;

StringID DistrictNameString(uint8_t name);
std::string_view TownDistrictSourceName(TownDistrictSource source);
bool HasZoneDistrict(const Town *t, uint8_t level);
void NameZoneDistrict(Town *t, const TileArea &zone, uint8_t level);
void GrowSatelliteDistrict(Town *t, const TownSatellite &satellite);
void UpdateTownDistrictSigns(Town *t);
void RemoveTownDistrictSigns(const Town *t);

std::vector<uint16_t> StopDistricts(const Town *t, const TileArea &area);
bool IsStopOnRing(const Town *t, const TileArea &area);
std::vector<TownID> StopRoadNeighbours(const Town *t, const TileArea &area);

#endif /* PEEPS_PEEP_DISTRICT_H */
