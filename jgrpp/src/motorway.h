/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file motorway.h Motorways: the MWAY road type, each one-way side laid by a drag of its own and met by other roads only at ramps. */

#ifndef MOTORWAY_H
#define MOTORWAY_H

#include "command_type.h"
#include "direction_type.h"
#include "gfx_type.h"
#include "slope_type.h"
#include "road_type.h"
#include "strings_type.h"
#include "tile_type.h"
#include "track_type.h"
#include "tunnelbridge_cmd.h"

#include <utility>
#include <vector>

struct TileInfo;

/** What a motorway drag does to one tile. */
enum class MotorwayStep : uint8_t {
	Build,   ///< Lay new motorway where there is no road.
	Reshape, ///< Change the bits of a motorway tile: a bend, a merge or split, or a junction whose joining side goes.
	Keep,    ///< The tile already is what the drag lays.
	Remove,  ///< Take the motorway up.
};

/** One tile of a motorway drag. */
struct MotorwayTile {
	TileIndex tile;
	RoadBits bits;
	DiagDirection flow; ///< The way traffic runs, or DiagDirection::Invalid on a bend or a removal.
	MotorwayStep step;
};

/** The tiles a motorway drag lays or takes up, or why it cannot. */
struct MotorwayPlan {
	std::vector<MotorwayTile> tiles;
	StringID error = INVALID_STRING_ID;
};

/** A road slip straight a drag sets one-way, and the one-way it takes. */
struct PeelOneWay {
	TileIndex tile;
	DisallowedRoadDirections drd;
};

extern bool _motorway_command;
extern bool _motorway_ramp_hint;

DisallowedRoadDirections MotorwayDisallowedDirections(DiagDirection flow);
bool IsMotorwayRoadTile(TileIndex tile);
bool IsDiagonalMotorwayTile(TileIndex tile);
bool MeetsDiagonalMotorway(TileIndex tile, DiagDirection dir);
bool MeetsStraightMotorway(TileIndex t, DiagDirection edge);
bool IsMotorwayStraightAlong(TileIndex tile, DiagDirection edge);
bool IsMotorwayStraightEnd(TileIndex tile, DiagDirection joined);
bool PartsMotorwaySides(TileIndex t, Track track, DiagDirection edge);
std::pair<uint, uint> GetMotorwayPieceVariant(TileIndex t, Track track);
bool DiagonalMotorwayRunsOn(TileIndex tile, DiagDirection edge, bool inbound);
DiagDirection MotorwayFlow(TileIndex tile);
DiagDirection MotorwayJoinSide(TileIndex tile);
bool IsMotorwayMedianEdge(TileIndex tile, DiagDirection edge);
MotorwayPlan PlanMotorway(TileIndex start, TileIndex end, DiagDirection dir, bool remove);
StringID MotorwayJoinError(TileIndex tile, RoadBits pieces, RoadTramType rtt, DisallowedRoadDirections toggle_drd);
StringID MotorwayRoadMeetError(TileIndex tile, RoadBits pieces);
StringID MotorwayJointError(TileIndex straight, DiagDirection away);
StringID MotorwayTunnelError(TileIndex start, TileIndex end, DiagDirection dir);
CommandCost ClearMotorwayTile(TileIndex tile, DoCommandFlags flags);
bool IsMotorwayRampBit(TileIndex tile, RoadBits pieces);
DisallowedRoadDirections MotorwayRampDirections(TileIndex tile);
bool CanTakeMotorwayRamp(TileIndex tile);
bool DrawsMotorwayArrow(TileIndex tile, Axis axis);
DiagDirection MotorwayPeelOut(TileIndex join);
bool IsMotorwayPeelTurn(TileIndex tile);
Point MotorwayPeelDrift(TileIndex tile, int x, int y, bool turning, int (*lane_across)(DiagDirection));
void MarkMotorwayPeelsDirty(TileIndex tile);
void ReseatRoadVehiclesNearMotorwayPeels(TileIndex tile);
std::vector<std::vector<PeelOneWay>> PeelOneWaysAfterDrag(TileIndex start, TileIndex end);
std::vector<PeelOneWay> RampOneWays(TileIndex join, TileIndex end);
bool DrawsMotorwayShape(TileIndex tile);
bool DrawMotorwayTile(const TileInfo *ti, bool snow_or_desert);
bool DrawsMotorwayPeelRoad(TileIndex tile);
bool DrawMotorwayPeelRoad(const TileInfo *ti, bool snow_or_desert);
void DrawMotorwayGantry(const TileInfo *ti);
StringID MotorwayWaypointError(TileIndex tile);
SpriteID MotorwayArrowSprite(Axis axis, DisallowedRoadDirections drd, bool on_deck);
SpriteID MotorwaySlopedArrowSprite(Axis axis, bool north_raised, DisallowedRoadDirections drd, bool on_deck);
SpriteID MotorwayPlannedArrowSprite(Slope tileh, Axis axis, DisallowedRoadDirections drd, int &z);
SpriteID MotorwayBridgeSprite(uint offset);
CommandCost BuildMotorwayBridge(DoCommandFlags flags, TileIndex tile_end, TileIndex tile_start, BridgeType bridge_type, RoadType rt, BuildBridgeFlags build_flags);

CommandCost ReshapeMotorwayTile(TileIndex tile, DoCommandFlags flags, RoadBits bits, DisallowedRoadDirections drd);
CommandCost RemoveMotorwayTile(TileIndex tile, DoCommandFlags flags);
CommandCost CutRoad(TileIndex tile, DoCommandFlags flags, RoadBits bits);
CommandCost SetPeelOneWays(const std::vector<PeelOneWay> &ways, DoCommandFlags flags);

void SetMotorwayPreview(MotorwayPlan &&plan, bool ok, bool remove);
void ClearMotorwayPreview();
bool IsMotorwayPreviewActive();
const MotorwayTile *FindMotorwayPreviewTile(TileIndex tile, bool *red);

#endif /* MOTORWAY_H */
