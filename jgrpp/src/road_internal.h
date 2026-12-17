/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_internal.h Functions used internally by the roads. */

#ifndef ROAD_INTERNAL_H
#define ROAD_INTERNAL_H

#include "command_type_fwd_declare.h"
#include "road_type.h"
#include "direction_type.h"
#include "tile_type.h"
#include "sprite_id_type.h"

#include <optional>

struct TileInfo;
class RoadTypeInfo;

RoadBits CleanUpRoadBits(const TileIndex tile, RoadBits org_rb);

CommandCost CheckAllowRemoveRoad(TileIndex tile, RoadBits remove, Owner owner, RoadTramType rtt, DoCommandFlags flags, bool town_check = true);

void DrawRoadCatenary(const TileInfo *ti);
SpriteID CobbledRoadGround(TileIndex tile, SpriteID image, const RoadTypeInfo *road_rti);
void DrawCobbleBorders(const TileInfo *ti, SpriteID ground, RoadBits road, RoadBits arms);

std::optional<uint> RoadChainTilesToOneWay(TileIndex tile, DiagDirection dir, uint reach);
/** Most tiles a town's one-way check follows a chain of corners along a one-way road. */
inline constexpr uint ONE_WAY_CHAIN_REACH = 32;

/** What a road tile is to the junctions on a diagonal and to a diagonal motorway's pieces beside it. */
enum class RoadTileFeature : uint8_t {
	Road, ///< Plain road, with or without half-tile pieces.
	Crossing, ///< A level crossing.
	Depot, ///< A road depot.
	Stop, ///< A bus or lorry stop.
	Waypoint, ///< A road waypoint, a motorway's gantry.
	Bridge, ///< A bridge head.
	Tunnel, ///< A tunnel mouth.
};

CommandCost CheckRoadJunctionTakesFeature(TileIndex tile, RoadTramType rtt, RoadBits feature_bits, RoadTileFeature feature);
void HalfPieceNeighboursChanged(TileIndex tile, bool road_changed = true);
void TakeUpDeadRoadHalfPieces();
void ForgetDeadRoadHalfPieceChecks();
/** Whether dead pieces stay on the map, for a test that shoots a junction's open stub. Never set in a game, since it is not saved or sent to clients. */
extern bool _road_keep_dead_half_pieces;
bool IsRoadHalfPieceSceneTile(TileIndex t);

#endif /* ROAD_INTERNAL_H */
