/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rivers.h The land pass's rivers stage: main rivers ships sail, and streams (DESIGN.md World generation). */

#ifndef WORLDGEN_RIVERS_H
#define WORLDGEN_RIVERS_H

#include "ranges.h"

namespace worldgen {

/** What the rivers stage planned. */
struct RiverReport {
	int rivers = 0;     ///< Main rivers, wide at sea level from the mouth to the range foot.
	int fords = 0;
	int floodplain = 0; ///< Flat cells each side of a main river.
	int streams = 0;    ///< Stream tiles, one wide.
};

RiverReport ShapeRivers(LandField &field, const Valleys &valleys, Grid &pin);
/** The planned river tiles towns are placed by. */
struct RiverCells {
	std::vector<uint32_t> channel; ///< Main rivers' tiles.
	std::vector<uint32_t> stream;
	std::vector<uint32_t> mouths;  ///< Where a main river meets the sea.
};

RiverCells PlannedRiverCells();
void ClearRiverPlan();
bool PlaceRiverPlan();

} // namespace worldgen

#endif /* WORLDGEN_RIVERS_H */
