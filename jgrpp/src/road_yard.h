/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_yard.h Yards: a dead-end bus or truck stop off the street, 1 to 4 tiles deep, where vehicles load nose to tail and turn at its head. */

#ifndef ROAD_YARD_H
#define ROAD_YARD_H

#include "command_type.h"
#include "direction_type.h"
#include "road_type.h"
#include "station_type.h"
#include "strings_type.h"
#include "tile_type.h"
#include "tilearea_type.h"

#include <array>
#include <cstdint>

struct DrawTileSprites;
struct RoadVehicle;

/** Tiles a yard reaches from the street at most. */
static constexpr uint YARD_MAX_DEPTH = 4;

/** Where a yard tile lies along its bay, from the street to the head. */
enum class YardDepth : uint8_t {
	Single, ///< A bay of one tile.
	Entry,  ///< The tile on the street.
	Middle, ///< Between the entry and the head.
	Head,   ///< The dead end, farthest from the street.
};

/** What a yard tile's look depends on. */
struct YardTilePlace {
	YardDepth depth;      ///< Where along its bay the tile lies.
	DiagDirection facing; ///< The direction from the yard toward the street.
	uint8_t from_entry;   ///< Tiles between it and its bay's entry.
	uint8_t bay_depth;    ///< Tiles in its bay.
	bool rightmost;       ///< No bay of the stop beside its bay's entry on the right, looking in from the street, where a truck yard's shed stands.
	bool leftmost;        ///< No bay of the stop beside its bay's entry on the left, where the fence runs.
};

/** Yard events counted for the test console. Not saved, and no game state reads them. */
struct YardStats {
	std::array<uint64_t, YARD_MAX_DEPTH> turns{};  ///< Front vehicles that turned in a yard, by tiles from the bay's entry.
	uint64_t head_turns = 0;                       ///< Of those, ones that turned on their bay's head.
	uint64_t queued_loads = 0;                     ///< Vehicles that began loading behind another in a yard.
};
extern YardStats _yard_stats;

bool SameYardNext(TileIndex tile, TileIndex next);
YardTilePlace GetYardTilePlace(TileIndex tile);
bool IsYardInbound(const RoadVehicle *front);
bool YardTileTaken(TileIndex tile, const RoadVehicle *front);
bool RoadLeadsToward(TileIndex tile, DiagDirection dir);
StringID YardHeadMeetError(TileIndex tile, RoadBits pieces);
uint DeepestDraggedYardBay(const TileArea &area, DiagDirection facing, StationType type);
bool DraggedYardMeetsStreet(const TileArea &area, DiagDirection facing, StationType type);
CommandCost CheckYardArea(const TileArea &area, DiagDirection facing, StationID station, StationType type);
const DrawTileSprites *YardLayout(TileIndex tile);
void DrawYardPicture(int x, int y, StationType type, RoadType rt, DiagDirection facing);

#endif /* ROAD_YARD_H */
