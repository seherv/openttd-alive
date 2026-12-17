/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file water_depth.h Each tile's water depth in decimetres (DESIGN.md Water depth), kept beside the map so it survives
 * docks, quays, buoys and platforms built on the water.
 */

#ifndef WATER_DEPTH_H
#define WATER_DEPTH_H

#include "tile_type.h"

#include <memory>

/** Depths in decimetres. */
static constexpr uint8_t WATER_DEPTH_MAX = 255;     ///< 25.5 m and deeper, deeper than any draft.
static constexpr uint8_t WATER_DEPTH_FLOODED = 20;  ///< Land flooded at sea level, and sea built with the water tool.
static constexpr uint8_t WATER_DEPTH_CANAL = 40;
static constexpr uint8_t WATER_DEPTH_RIVER = 45;    ///< A river built after world generation.
static constexpr uint8_t WATER_DEPTH_MEDIUM = 70;   ///< Shallowest medium water, which sand banks, fishing grounds and fish farms need.
static constexpr uint8_t WATER_DEPTH_DEEP = 120;    ///< Shallowest deep water, which offshore platforms need.

extern std::unique_ptr<uint8_t[]> _water_depth;

/** The depth of the water on tile @p t in decimetres, meaningful only where the tile has water ground. */
inline uint8_t GetWaterDepth(TileIndex t)
{
	return _water_depth[t.base()];
}

inline void SetWaterDepth(TileIndex t, uint8_t decimetres)
{
	_water_depth[t.base()] = decimetres;
}

void AllocateWaterDepth(size_t tiles);
void ChangeWaterDepth(TileIndex t, uint8_t decimetres);

#endif /* WATER_DEPTH_H */
