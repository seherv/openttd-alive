/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file water_depth.cpp The water depth array beside the map (DESIGN.md Water depth). */

#include "stdafx.h"
#include "water_depth.h"
#include "pathfinder/water_regions.h"
#include "viewport_func.h"

#include <algorithm>

#include "water_depth_look.h"

#include "safeguards.h"

std::unique_ptr<uint8_t[]> _water_depth;

/** Sizes the array for a new map with every tile at full depth, which a save without depths keeps. */
void AllocateWaterDepth(size_t tiles)
{
	_water_depth.reset();
	if (tiles == 0) return;
	_water_depth = std::make_unique_for_overwrite<uint8_t[]>(tiles);
	std::fill_n(_water_depth.get(), tiles, WATER_DEPTH_MAX);
}

/** Sets the depth of water already on @p t, as dredging does, drops the water region paths that read it and redraws it. */
void ChangeWaterDepth(TileIndex t, uint8_t decimetres)
{
	/* New water keeps a depth it had before, yet its neighbours' corners still change. */
	MarkWaterCornersDirty(t);
	if (GetWaterDepth(t) == decimetres) return;
	SetWaterDepth(t, decimetres);
	InvalidateWaterRegion(t);
}
