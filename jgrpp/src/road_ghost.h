/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_ghost.h The road a held drag will build (docs/ui/road-drag-ghost.md). */

#ifndef ROAD_GHOST_H
#define ROAD_GHOST_H

#include "bridge.h"
#include "direction_type.h"
#include "road_type.h"
#include "tile_type.h"
#include "track_type.h"

#include <vector>

/** A road tool's drag, as the build command it posts on mouse up. */
struct RoadGhostDrag {
	TileIndex start = INVALID_TILE;
	TileIndex end = INVALID_TILE;
	RoadType roadtype = INVALID_ROADTYPE;
	Track track = INVALID_TRACK; ///< A half-tile track for a diagonal run, TRACK_X or TRACK_Y for a straight
	bool one_way = false;
	bool back = false; ///< A diagonal run's one-tile click toward its back end
	bool start_half = false; ///< A straight's start on the far half of its tile
	bool end_half = false; ///< A straight's end on the far half of its tile
	BridgeType bridge_type = 0; ///< The bridge a straight lays over a motorway
	DiagDirection flow = DiagDirection::Invalid; ///< The way a straight motorway side runs

	bool operator==(const RoadGhostDrag &) const = default;
};

std::vector<TileIndex> RoadGhostArea(const std::vector<TileIndex> &tiles);

#endif /* ROAD_GHOST_H */
