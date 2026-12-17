/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file road_stair.h The staircase walk the road runs census counts and town growth refuses (DESIGN.md Diagonal roads,
 * step 6). One walk serves both, so growth refuses exactly the stairs the census counts.
 */

#ifndef ROAD_STAIR_H
#define ROAD_STAIR_H

#include "direction_type.h"
#include "road_type.h"
#include "tile_type.h"

#include <array>
#include <span>
#include <vector>

/** Tiles along a road within which a corner that turns back the other way makes a staircase. */
inline constexpr uint STAIR_REACH = 2;

/** Road bits a town step plans for a tile, before it lays them. */
struct PlannedRoadBits {
	TileIndex tile;
	RoadBits bits;
};

RoadBits RoadRunBits(TileIndex tile);
TileIndex RoadRunStep(TileIndex tile, DiagDirection dir);
bool RoadRunsAlong(TileIndex tile, Axis axis, std::span<const PlannedRoadBits> planned = {});
std::array<RoadBits, 2> RoadCornersOf(TileIndex tile, std::span<const PlannedRoadBits> planned = {});
std::array<DiagDirection, 2> CornerArms(RoadBits bits);

/** The corners within STAIR_REACH tiles along each arm of a corner. */
struct CornerPartners {
	std::array<TileIndex, 2> zigzag{INVALID_TILE, INVALID_TILE}; ///< By arm, the corner that turns back the other way, as in a staircase.
	bool loop = false; ///< A corner that turns the same way, so the road doubles back.

	bool Zigzags() const { return this->zigzag[0] != INVALID_TILE || this->zigzag[1] != INVALID_TILE; }
};

CornerPartners FindCornerPartners(TileIndex tile, RoadBits corner, std::span<const PlannedRoadBits> planned = {});

/** A staircase the road runs census counts: a corner and the corner that turns back within STAIR_REACH tiles along one of its arms. */
struct StairPair {
	TileIndex corner;
	TileIndex partner;
};

std::vector<StairPair> NewStairs(std::span<const PlannedRoadBits> planned);
bool IsTownMainRoadTile(TileIndex tile);

#endif /* ROAD_STAIR_H */
