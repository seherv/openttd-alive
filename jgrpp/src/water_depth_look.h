/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file water_depth_look.h How water shows its depth on the map: brightness running across each tile from its corners'
 * depths, and the tidal flats' sand (docs/water-depth-code.md Look).
 */

#ifndef WATER_DEPTH_LOOK_H
#define WATER_DEPTH_LOOK_H

#include "gfx_type.h"
#include "tile_type.h"
#include "water_depth.h"

#include <array>

/** Which pixels of a ground sprite the depth shading lights. */
enum class WaterShadeKind : uint8_t {
	None,     ///< Drawn as it is.
	Shore,    ///< Water among land: the gradient lights only its water pixels, and a blitter without it leaves it plain.
	AllWater, ///< Only water: a blitter without the gradient lights the whole sprite by its corners' mean.
	OverWater, ///< Not lit, drawn only over the water already drawn, as the flats over a shore.
};

/** Depths in decimetres at a water tile's corners, each the mean of the water tiles round it. */
struct WaterCorners {
	std::array<uint8_t, 4> depth{}; ///< At the N, E, S and W corners, the order of the flats mask bits.
};

static constexpr uint WATER_SHADE_LEVELS = 1024; ///< Brightness table entries, by depth in quarter decimetres.
/** A corner shallower than this shows sand. Streams and flooded land sit at exactly this depth, so they stay clear away from shallower water. */
static constexpr uint8_t WATER_SAND_DEPTH = WATER_DEPTH_FLOODED;

WaterCorners GetWaterCorners(int x, int y);
void MarkWaterCornersDirty(TileIndex tile);
const std::array<uint8_t, WATER_SHADE_LEVELS> &WaterShadeBrightnessTable();
uint WaterSandMask(const WaterCorners &corners);
SpriteID WaterFlatsSprite(int x, int y, const WaterCorners &corners);

extern bool _water_shade_off;

void QueueWaterShadeBench(uint redraws);
void RunPendingWaterShadeBench();

#endif /* WATER_DEPTH_LOOK_H */
