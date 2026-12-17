/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file depth.h World generation's water depth (DESIGN.md Water depth). */

#ifndef WORLDGEN_DEPTH_H
#define WORLDGEN_DEPTH_H

#include <array>
#include <cstdint>

namespace worldgen {

/** The depth model's measures, as tools/worldgen/depth_model.py prints them. */
struct DepthStats {
	uint64_t water = 0;              ///< Water tiles, the map's edge counting as the tile inside it.
	uint64_t coast = 0;              ///< Land tiles beside water.
	std::array<uint64_t, 4> band{};  ///< Water tiles in flats, shallow, medium and deep.
	std::array<uint64_t, 3> reach{}; ///< Coast tiles with shallow, medium and deep water within 3 tiles.
};

void ShapeWaterDepth();
DepthStats MeasureWaterDepth();

} // namespace worldgen

#endif /* WORLDGEN_DEPTH_H */
