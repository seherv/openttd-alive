/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file motorway.cpp Motorways: the drag that lays one side, the rules on motorway tiles, ramps, merges, splits and bridges. */

#include "stdafx.h"
#include "motorway.h"
#include "bridge.h"
#include "bridge_map.h"
#include "command_func.h"
#include "core/backup_type.hpp"
#include "landscape.h"
#include "map_func.h"
#include "road.h"
#include "road_cmd.h"
#include "road_func.h"
#include "road_light.h"
#include "road_map.h"
#include "roadveh.h"
#include "settings_type.h"
#include "station_map.h"
#include "tile_cmd.h"
#include "tilearea_type.h"
#include "town.h"
#include "transparency.h"
#include "tunnelbridge.h"
#include "tunnelbridge_cmd.h"
#include "tunnelbridge_map.h"
#include "viewport_func.h"

#include "table/sprites.h"
#include "table/strings.h"

#include <algorithm>
#include <array>
#include <optional>

#include "safeguards.h"

bool _motorway_command = false; ///< Set while a motorway command lays its own tiles, which other road commands refuse.
bool _motorway_ramp_hint = false; ///< Set while the ramp tool is in use, so motorway tiles that can take a ramp light up.

/** The client's outline of the motorway drag in progress. */
struct MotorwayPreview {
	std::vector<MotorwayTile> tiles; ///< Sorted by tile.
	bool ok = false;
	bool remove = false;
};
static MotorwayPreview _motorway_preview;

/** How many tiles of plain motorway a bridge head or tunnel mouth keeps from a ramp, merge, split, bend or road end, for the head's own transition. */
static constexpr int MOTORWAY_HEAD_CLEARANCE = 2;

Foundation GetRoadFoundation(Slope tileh, RoadBits bits);

/**
 * The one-way bits that let traffic run only one way on a straight tile.
 * @param flow The way traffic runs.
 * @return The disallowed directions.
 */
DisallowedRoadDirections MotorwayDisallowedDirections(DiagDirection flow)
{
	/* DRD_SOUTHBOUND leaves trackdirs 8 to 13 open, which run south-west on X and north-west on Y. */
	return (flow == DiagDirection::SW || flow == DiagDirection::NW) ? DRD_SOUTHBOUND : DRD_NORTHBOUND;
}

static DiagDirection FlowOfDirections(Axis axis, DisallowedRoadDirections drd)
{
	if (drd == DRD_SOUTHBOUND) return axis == Axis::X ? DiagDirection::SW : DiagDirection::NW;
	if (drd == DRD_NORTHBOUND) return axis == Axis::X ? DiagDirection::NE : DiagDirection::SE;
	return DiagDirection::Invalid;
}

static DiagDirection RoadBitToDiagDir(RoadBits bit)
{
	for (DiagDirection dir : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
		if (DiagDirToRoadBits(dir) == bit) return dir;
	}
	return DiagDirection::Invalid;
}

/** Step a number of tiles along a direction, or INVALID_TILE off the map. */
static TileIndex StepTile(TileIndex tile, DiagDirection dir, int count)
{
	if (tile == INVALID_TILE) return INVALID_TILE;
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	return TileAddWrap(tile, diff.x * count, diff.y * count);
}

/** The two directions across an axis, which are a straight tile's long edges. */
static std::array<DiagDirection, 2> EdgesOf(Axis axis)
{
	const DiagDirection edge = AxisToDiagDir(OtherAxis(axis));
	return {edge, ReverseDiagDir(edge)};
}

/**
 * Whether a tile carries motorway, on plain road, a bridge, a tunnel or anything else that holds road.
 * @param tile The tile.
 * @return True iff the tile's road is the motorway.
 */
bool IsMotorwayRoadTile(TileIndex tile)
{
	return tile != INVALID_TILE && MayHaveRoad(tile) && IsMotorwayRoadType(GetRoadTypeRoad(tile));
}

/** Whether a tile is plain motorway on the grid: a straight, bend, ramp, merge or split, never a diagonal side's pieces. */
static bool IsMotorwayNormalTile(TileIndex tile)
{
	return tile != INVALID_TILE && IsNormalRoadTile(tile) && !HasRoadHalfPieces(tile) && IsMotorwayRoadType(GetRoadTypeRoad(tile));
}

/** Whether a tile holds a diagonal motorway side's pieces (DESIGN.md Diagonal roads, step 7). */
bool IsDiagonalMotorwayTile(TileIndex tile)
{
	return tile != INVALID_TILE && IsNormalRoadTile(tile) && HasRoadHalfPieces(tile) && IsMotorwayRoadType(GetRoadTypeRoad(tile));
}

/**
 * Whether traffic on the diagonal motorway piece of @p tile meeting @p edge runs into the tile there, or out.
 * @param tile A tile with diagonal motorway.
 * @param edge An edge one of its pieces meets.
 * @param inbound Whether the traffic must enter by @p edge, else leave by it.
 * @return True iff the piece runs that way, or both ways.
 */
bool DiagonalMotorwayRunsOn(TileIndex tile, DiagDirection edge, bool inbound)
{
	const std::optional<TrackdirBits> allowed = GetRoadHalfPieceOneWayTrackdirs(tile);
	if (!allowed.has_value()) return true;
	const TrackBits meeting = GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
	for (Track track : SetTrackBitIterator(meeting)) {
		for (const Trackdir td : {TrackToTrackdir(track), ReverseTrackdir(TrackToTrackdir(track))}) {
			if (HasTrackdir(*allowed, td) && (TrackdirToExitdir(td) != edge) == inbound) return true;
		}
	}
	return false;
}

/** Whether the next tile along @p dir holds diagonal motorway with a piece meeting the edge back toward @p tile. */
bool MeetsDiagonalMotorway(TileIndex tile, DiagDirection dir)
{
	const TileIndex next = StepTile(tile, dir, 1);
	if (!IsDiagonalMotorwayTile(next)) return false;
	return RoadHalfPiecesToRoadBits(GetRoadHalfPieces(next)).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

static bool IsMotorwayWaypointTile(TileIndex tile)
{
	return tile != INVALID_TILE && IsRoadWaypointTile(tile) && IsMotorwayRoadType(GetRoadTypeRoad(tile));
}

/** A motorway tile's road bits on plain road or through a waypoint, else none. */
static RoadBits MotorwayTileBits(TileIndex tile)
{
	if (IsMotorwayNormalTile(tile)) return GetRoadBits(tile, RoadTramType::Road);
	if (IsMotorwayWaypointTile(tile)) return AxisToRoadBits(GetDriveThroughStopAxis(tile));
	return ROAD_NONE;
}

static DisallowedRoadDirections MotorwayTileDirections(TileIndex tile)
{
	return IsMotorwayWaypointTile(tile) ? GetDriveThroughStopDisallowedRoadDirections(tile) : GetDisallowedRoadDirections(tile);
}

/** Whether a road bits value is a bend, two bits at a corner. */
static bool IsMotorwayBend(RoadBits bits)
{
	return bits.Count() == 2 && !IsStraightRoad(bits);
}

/** Whether a tile is a motorway bridge head or tunnel mouth whose span runs on in a direction, its approach behind it. */
static bool IsMotorwayHead(TileIndex tile, DiagDirection toward)
{
	return IsMotorwayRoadTile(tile) && IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == toward;
}

/** Whether a town, a game script or JGR's public roads lays the road, which never joins a motorway (DESIGN.md Highways). */
static bool IsGameRoadBuilder()
{
	return _current_company == OWNER_TOWN || _current_company == OWNER_DEITY;
}

/** The way traffic runs on a straight one-way motorway tile, else DiagDirection::Invalid. */
static DiagDirection StraightMotorwayFlow(TileIndex tile)
{
	if (!IsMotorwayNormalTile(tile)) return DiagDirection::Invalid;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (bits != ROAD_X && bits != ROAD_Y) return DiagDirection::Invalid;
	return FlowOfDirections(bits == ROAD_X ? Axis::X : Axis::Y, GetDisallowedRoadDirections(tile));
}

/** The way traffic runs on a straight or a waypoint. Its neighbours read it as a straight, though no drag reshapes it. */
static DiagDirection LaneMotorwayFlow(TileIndex tile)
{
	if (!IsMotorwayWaypointTile(tile)) return StraightMotorwayFlow(tile);
	return FlowOfDirections(GetDriveThroughStopAxis(tile), GetDriveThroughStopDisallowedRoadDirections(tile));
}

/** Whether a motorway tile is a ramp, merge or split: a straight with one side road, run as JGR's one-way side junction. */
static bool IsMotorwayRampTile(TileIndex tile)
{
	return IsMotorwayNormalTile(tile) && GetRoadBits(tile, RoadTramType::Road).Count() == 3;
}

/**
 * The edge a ramp, merge or split's side road leaves by, opposite its one missing bit.
 * @param tile A motorway tile.
 * @return The edge, or DiagDirection::Invalid if the tile has no side road.
 */
DiagDirection MotorwayJoinSide(TileIndex tile)
{
	if (!IsMotorwayRampTile(tile)) return DiagDirection::Invalid;
	return ReverseDiagDir(RoadBitToDiagDir(GetRoadBits(tile, RoadTramType::Road) ^ ROAD_ALL));
}

/** The way traffic runs past a ramp, read from the straight one-way tiles either side, since a junction has no one-way bits. */
static DiagDirection MotorwayRampFlow(TileIndex tile)
{
	const Axis axis = OtherAxis(DiagDirToAxis(MotorwayJoinSide(tile)));
	for (const DiagDirection along : {AxisToDiagDir(axis), ReverseDiagDir(AxisToDiagDir(axis))}) {
		const DiagDirection flow = LaneMotorwayFlow(StepTile(tile, along, 1));
		if (flow != DiagDirection::Invalid && DiagDirToAxis(flow) == axis) return flow;
	}
	return DiagDirection::Invalid;
}

/** Whether the next tile along a direction is motorway with a road bit facing back. */
static bool ConnectsMotorway(TileIndex tile, DiagDirection dir)
{
	const TileIndex next = StepTile(tile, dir, 1);
	return IsMotorwayRoadTile(next) && GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/** Whether the next tile along a direction is road of another type with a road bit facing back, where a motorway ending there meets it. */
static bool MeetsOrdinaryRoad(TileIndex tile, DiagDirection dir)
{
	const TileIndex next = StepTile(tile, dir, 1);
	if (next == INVALID_TILE || !MayHaveRoad(next) || IsMotorwayRoadTile(next)) return false;
	return GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/**
 * Whether a motorway tile off the diagonals holds a straight along the axis of @p edge, so a diagonal drag that starts
 * or ends there and runs on across @p edge leaves the tile alone and joins it from the next one
 * (docs/roads-diagonal-motorway-joins.md).
 */
bool IsMotorwayStraightAlong(TileIndex tile, DiagDirection edge)
{
	if (!IsMotorwayRoadTile(tile) || IsDiagonalMotorwayTile(tile)) return false;
	return GetAnyRoadBits(tile, RoadTramType::Road, true) == AxisToRoadBits(DiagDirToAxis(edge));
}

/**
 * Whether @p tile is the last tile of a straight motorway side that comes in across @p joined and stops open at its
 * other end. A diagonal drag whose end piece meets @p joined takes the tile over, so the side turns one tile sooner
 * (docs/roads-diagonal-motorway-joins.md).
 */
bool IsMotorwayStraightEnd(TileIndex tile, DiagDirection joined)
{
	if (!IsMotorwayNormalTile(tile) || GetRoadBits(tile, RoadTramType::Road) != AxisToRoadBits(DiagDirToAxis(joined))) return false;
	const DiagDirection open = ReverseDiagDir(joined);
	return ConnectsMotorway(tile, joined) && !ConnectsMotorway(tile, open) && !MeetsOrdinaryRoad(tile, open);
}

/** How a straight drag treats its first or last tile where that lies on a diagonal side's last piece. */
enum class PieceEndJoin : uint8_t {
	None, ///< The drag does not carry the side on.
	Skip, ///< The piece stops open toward the drag, which leaves it alone and joins it from the next tile.
	Take, ///< The side comes in from behind along the drag, whose straight takes the piece's place.
};

/**
 * How a straight drag carries on the diagonal side whose last piece lies on its first or last tile
 * (docs/roads-diagonal-motorway-joins.md).
 * @param tile The drag's first or last tile.
 * @param toward The direction from the tile to the rest of the drag.
 * @return The join, None on a pair and where the drag turns back on the side.
 */
static PieceEndJoin StraightDragPieceEndJoin(TileIndex tile, DiagDirection toward)
{
	if (!IsDiagonalMotorwayTile(tile) || !HasExactlyOneBit(GetRoadHalfPieces(tile))) return PieceEndJoin::None;
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(GetRoadHalfPieces(tile)) - TRACK_UPPER];
	const auto is_open = [&](DiagDirection edge) { return !ConnectsMotorway(tile, edge) && !MeetsOrdinaryRoad(tile, edge); };
	for (uint i = 0; i < 2; i++) {
		const DiagDirection along = edges[i];
		const DiagDirection side = edges[1 - i];
		if (along == toward && is_open(along)) return PieceEndJoin::Skip;
		if (along == ReverseDiagDir(toward) && ConnectsMotorway(tile, along) && is_open(side)) return PieceEndJoin::Take;
	}
	return PieceEndJoin::None;
}

/** The way traffic runs through a motorway bridge or tunnel head, from a bridge's one-way bits or the one-way state a tunnel takes from its approaches, else DiagDirection::Invalid. */
static DiagDirection MotorwayTunnelBridgeFlow(TileIndex head)
{
	if (head == INVALID_TILE || !IsTileType(head, TileType::TunnelBridge) || !IsMotorwayRoadTile(head)) return DiagDirection::Invalid;
	const Axis axis = DiagDirToAxis(GetTunnelBridgeDirection(head));
	if (IsBridge(head) && GetBridgeDisallowedRoadDirections(head).Any()) return FlowOfDirections(axis, GetBridgeDisallowedRoadDirections(head));
	switch (GetRoadCachedOneWayState(head)) {
		case RCOWS_NON_JUNCTION_A: return FlowOfDirections(axis, DRD_SOUTHBOUND);
		case RCOWS_NON_JUNCTION_B: return FlowOfDirections(axis, DRD_NORTHBOUND);
		default: return DiagDirection::Invalid;
	}
}

/**
 * The way traffic runs along a motorway tile: a straight, a waypoint, a ramp, merge or split, or a bridge or tunnel head.
 * @param tile The tile.
 * @return The flow, or DiagDirection::Invalid on a bend or a tile without motorway.
 */
DiagDirection MotorwayFlow(TileIndex tile)
{
	if (IsMotorwayRampTile(tile)) return MotorwayRampFlow(tile);
	if (IsMotorwayNormalTile(tile) || IsMotorwayWaypointTile(tile)) return LaneMotorwayFlow(tile);
	return MotorwayTunnelBridgeFlow(tile);
}

/**
 * The way traffic moves along an axis on a motorway tile, where a bend moves along both its axes. Matches motion() in
 * tools/roadset/motorway_tiles.py, so the engine and the art pick the same median edges.
 * @param tile The tile.
 * @param axis The axis.
 * @return The direction, or DiagDirection::Invalid if traffic does not move along the axis there.
 */
static DiagDirection MotorwayMotion(TileIndex tile, Axis axis)
{
	const DiagDirection flow = MotorwayFlow(tile);
	if (flow != DiagDirection::Invalid) return DiagDirToAxis(flow) == axis ? flow : DiagDirection::Invalid;
	if (!IsMotorwayNormalTile(tile)) return DiagDirection::Invalid;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (!IsMotorwayBend(bits)) return DiagDirection::Invalid;
	/* A bend has no one-way bits, so its traffic runs as the tiles at its arms take it in or out. */
	const DiagDirection first = RoadBitToDiagDir(RoadBits{static_cast<RoadBit>(FindFirstBit(bits.base()))});
	const DiagDirection last = RoadBitToDiagDir(RoadBits{static_cast<RoadBit>(FindLastBit(bits.base()))});
	for (const auto &[arm, other] : {std::pair{first, last}, std::pair{last, first}}) {
		const DiagDirection beyond = MotorwayFlow(StepTile(tile, arm, 1));
		if (beyond == DiagDirection::Invalid || DiagDirToAxis(beyond) != DiagDirToAxis(arm)) continue;
		const DiagDirection exit = beyond == arm ? arm : other;
		const DiagDirection entry = beyond == arm ? other : arm;
		return DiagDirToAxis(exit) == axis ? exit : ReverseDiagDir(entry);
	}
	return DiagDirection::Invalid;
}

/**
 * Whether a long edge of a motorway tile is a median, where motorway moving the other way along it lies across, rather
 * than a shoulder (DESIGN.md Highways). A bend's edges count by its motion as a straight's do.
 * @param tile The tile.
 * @param edge The edge.
 * @return True iff the edge is a median.
 */
bool IsMotorwayMedianEdge(TileIndex tile, DiagDirection edge)
{
	const Axis parallel = OtherAxis(DiagDirToAxis(edge));
	const DiagDirection mine = MotorwayMotion(tile, parallel);
	return mine != DiagDirection::Invalid && MotorwayMotion(StepTile(tile, edge, 1), parallel) == ReverseDiagDir(mine);
}

/**
 * The way traffic runs on the motorway a bridge or tunnel joins at one end, so the bridge continues it.
 * @param head The head tile.
 * @param outward The direction from the head away from the span.
 * @return The flow along the axis, or DiagDirection::Invalid if no motorway joins there.
 */
static DiagDirection AdjoiningMotorwayFlow(TileIndex head, DiagDirection outward)
{
	const TileIndex next = StepTile(head, outward, 1);
	const DiagDirection flow = LaneMotorwayFlow(next);
	if (flow != DiagDirection::Invalid && DiagDirToAxis(flow) == DiagDirToAxis(outward)) return flow;
	const DiagDirection through = MotorwayTunnelBridgeFlow(next);
	return (through != DiagDirection::Invalid && DiagDirToAxis(through) == DiagDirToAxis(outward)) ? through : DiagDirection::Invalid;
}

static void AddUnique(std::vector<MotorwayTile> &tiles, const MotorwayTile &add)
{
	if (std::ranges::find(tiles, add.tile, &MotorwayTile::tile) == tiles.end()) tiles.push_back(add);
}

/** Motorway flows as they will be once a plan is laid, its tiles over the map's. */
class PlannedFlows {
	std::vector<std::pair<TileIndex, DiagDirection>> planned; ///< Sorted by tile.

public:
	explicit PlannedFlows(const MotorwayPlan &plan)
	{
		for (const MotorwayTile &t : plan.tiles) this->planned.emplace_back(t.tile, t.flow);
		std::ranges::sort(this->planned);
	}

	bool Has(TileIndex tile) const
	{
		const auto it = std::ranges::lower_bound(this->planned, tile, {}, &std::pair<TileIndex, DiagDirection>::first);
		return it != this->planned.end() && it->first == tile;
	}

	DiagDirection operator()(TileIndex tile) const
	{
		const auto it = std::ranges::lower_bound(this->planned, tile, {}, &std::pair<TileIndex, DiagDirection>::first);
		return (it != this->planned.end() && it->first == tile) ? it->second : MotorwayFlow(tile);
	}

	/** The way traffic moves along an axis, where a bend on the map moves along both its axes. */
	DiagDirection Motion(TileIndex tile, Axis axis) const
	{
		if (!this->Has(tile)) return MotorwayMotion(tile, axis);
		const DiagDirection flow = (*this)(tile);
		return (flow != DiagDirection::Invalid && DiagDirToAxis(flow) == axis) ? flow : DiagDirection::Invalid;
	}
};

/**
 * Whether a straight motorway tile on a slope would show the swing where its sides part, a shoulder edge next to a median
 * one, which only flat tiles draw.
 * @param flows The flows once the plan is laid.
 * @param tile The tile.
 * @return True iff the tile parts on a slope.
 */
static bool PartsOnSlope(const PlannedFlows &flows, TileIndex tile)
{
	if (tile == INVALID_TILE || IsTileType(tile, TileType::TunnelBridge) || GetTileSlope(tile) == SLOPE_FLAT) return false;
	const DiagDirection flow = flows(tile);
	if (flow == DiagDirection::Invalid) return false;
	const Axis axis = DiagDirToAxis(flow);
	auto median = [&](TileIndex t, DiagDirection edge) {
		if (t == INVALID_TILE || IsTileType(t, TileType::TunnelBridge) || flows.Motion(t, axis) != flow) return false;
		return flows.Motion(StepTile(t, edge, 1), axis) == ReverseDiagDir(flow);
	};
	for (const DiagDirection edge : EdgesOf(axis)) {
		if (median(tile, edge)) continue;
		for (const DiagDirection along : {flow, ReverseDiagDir(flow)}) {
			if (median(StepTile(tile, along, 1), edge)) return true;
		}
	}
	return false;
}

static MotorwayPlan PlanMotorwayRemoval(TileIndex start, DiagDirection dir, uint length)
{
	MotorwayPlan plan;
	for (uint i = 0; i <= length; i++) {
		const TileIndex tile = StepTile(start, dir, i);
		if (tile != INVALID_TILE && IsTileType(tile, TileType::TunnelBridge) && IsMotorwayRoadTile(tile) && DiagDirToAxis(GetTunnelBridgeDirection(tile)) == DiagDirToAxis(dir)) {
			/* Clearing one head takes the whole bridge or tunnel, so the drag goes on past its far end. */
			AddUnique(plan.tiles, {tile, ROAD_NONE, DiagDirection::Invalid, MotorwayStep::Remove});
			if (GetTunnelBridgeDirection(tile) == dir) i += GetTunnelBridgeLength(tile, GetOtherTunnelBridgeEnd(tile)) + 1;
			continue;
		}
		if (IsMotorwayWaypointTile(tile)) {
			plan.error = STR_ERROR_MOTORWAY_WAYPOINT_IN_THE_WAY;
			return plan;
		}
		if (IsMotorwayNormalTile(tile)) AddUnique(plan.tiles, {tile, GetRoadBits(tile, RoadTramType::Road), DiagDirection::Invalid, MotorwayStep::Remove});
	}
	if (plan.tiles.empty()) {
		plan.error = STR_ERROR_MOTORWAY_NONE_HERE;
		return plan;
	}
	/* A merge or split whose joining side goes runs straight on again. */
	const size_t removed = plan.tiles.size();
	for (size_t i = 0; i < removed; i++) {
		for (const DiagDirection d : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
			const TileIndex next = StepTile(plan.tiles[i].tile, d, 1);
			if (MotorwayJoinSide(next) != ReverseDiagDir(d)) continue;
			if (std::ranges::find(plan.tiles, next, &MotorwayTile::tile) != plan.tiles.end()) continue;
			plan.tiles.push_back({next, AxisToRoadBits(OtherAxis(DiagDirToAxis(d))), MotorwayRampFlow(next), MotorwayStep::Reshape});
		}
	}
	return plan;
}

/**
 * Decide what a drag does to one straight tile.
 * @param plan The plan to add to, or set the error of.
 * @param tile The tile, or INVALID_TILE off the map.
 * @param bits The road bits the tile should have.
 * @param flow The way traffic runs.
 */
static void PlanMotorwayTile(MotorwayPlan &plan, TileIndex tile, RoadBits bits, DiagDirection flow)
{
	if (plan.error != INVALID_STRING_ID) return;
	if (tile == INVALID_TILE) {
		plan.error = STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP;
		return;
	}
	if (IsDiagonalMotorwayTile(tile)) {
		plan.error = STR_ERROR_MOTORWAY_DIAGONAL_MERGE;
		return;
	}
	if (IsMotorwayNormalTile(tile)) {
		const RoadBits present = GetRoadBits(tile, RoadTramType::Road);
		if (present == bits && GetDisallowedRoadDirections(tile) == MotorwayDisallowedDirections(flow)) {
			plan.tiles.push_back({tile, bits, flow, MotorwayStep::Keep});
		} else if (IsMotorwayRampTile(tile) && present.All(bits) && MotorwayRampFlow(tile) == flow) {
			plan.tiles.push_back({tile, bits, flow, MotorwayStep::Keep});
		} else {
			plan.error = present.All(bits) ? STR_ERROR_MOTORWAY_FLOW : STR_ERROR_MOTORWAY_IN_THE_WAY;
		}
		return;
	}
	if (IsMotorwayWaypointTile(tile)) {
		if (MotorwayTileBits(tile) != bits) {
			plan.error = STR_ERROR_MOTORWAY_IN_THE_WAY;
		} else if (LaneMotorwayFlow(tile) != flow) {
			plan.error = STR_ERROR_MOTORWAY_FLOW;
		} else {
			plan.tiles.push_back({tile, bits, flow, MotorwayStep::Keep});
		}
		return;
	}
	if (IsMotorwayRoadTile(tile)) {
		const bool along = IsTileType(tile, TileType::TunnelBridge) && DiagDirToAxis(GetTunnelBridgeDirection(tile)) == DiagDirToAxis(flow);
		const DiagDirection through = along ? MotorwayTunnelBridgeFlow(tile) : DiagDirection::Invalid;
		if (!along) {
			plan.error = STR_ERROR_MOTORWAY_IN_THE_WAY;
		} else if (through != DiagDirection::Invalid && through != flow) {
			plan.error = STR_ERROR_MOTORWAY_FLOW;
		} else {
			plan.tiles.push_back({tile, bits, flow, MotorwayStep::Keep});
		}
		return;
	}
	if (MayHaveRoad(tile) && GetRoadTypeRoad(tile) != INVALID_ROADTYPE) {
		plan.error = STR_ERROR_MOTORWAY_ROAD_IN_THE_WAY;
		return;
	}
	if (MayHaveRoad(tile) && GetRoadTypeTram(tile) != INVALID_ROADTYPE) {
		plan.error = STR_ERROR_MOTORWAY_NO_TRAMS;
		return;
	}
	plan.tiles.push_back({tile, bits, flow, MotorwayStep::Build});
}

/**
 * Why a ramp, merge or split cannot join a straight motorway tile from one side.
 * @param tile The motorway tile.
 * @param flow The way its traffic runs.
 * @param side The side the joining road comes from.
 * @return The error, or INVALID_STRING_ID if the junction fits.
 */
static StringID MotorwayRampError(TileIndex tile, DiagDirection flow, DiagDirection side)
{
	if (IsMotorwayMedianEdge(tile, side)) return STR_ERROR_MOTORWAY_RAMP_SHOULDER;
	if (GetTileSlope(tile) != SLOPE_FLAT) return STR_ERROR_MOTORWAY_RAMP_FLAT;
	/* A joint to a diagonal side is a bend, which keeps ramps 3 tiles away and none on its straight. */
	for (const DiagDirection along : {flow, ReverseDiagDir(flow)}) {
		if (MeetsDiagonalMotorway(tile, along)) return STR_ERROR_MOTORWAY_DIAGONAL_RAMP;
		for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
			if (MeetsDiagonalMotorway(StepTile(tile, along, k), along)) return STR_ERROR_MOTORWAY_RAMP_TOO_CLOSE;
		}
	}
	for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
		for (const DiagDirection away : {flow, ReverseDiagDir(flow), side}) {
			if (IsMotorwayHead(StepTile(tile, away, k), away)) return STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
		}
	}
	for (const DiagDirection along : {flow, ReverseDiagDir(flow)}) {
		/* The tiles either side carry the junction's tapers. */
		if (LaneMotorwayFlow(StepTile(tile, along, 1)) != flow) return STR_ERROR_MOTORWAY_RAMP_STRAIGHT;
		const TileIndex two = StepTile(tile, along, 2);
		if (IsMotorwayNormalTile(two) && !IsStraightRoad(GetRoadBits(two, RoadTramType::Road))) return STR_ERROR_MOTORWAY_RAMP_TOO_CLOSE;
		if (IsMotorwayRampTile(StepTile(tile, along, 3))) return STR_ERROR_MOTORWAY_RAMP_TOO_CLOSE;
	}
	return INVALID_STRING_ID;
}

/**
 * Plan the first or last tile of a drag where it lies on a straight motorway side running across the drag: a bend on that
 * side's open end, else a split or merge joining it square on.
 * @param plan The plan to add to.
 * @param tile The tile, on the side running across.
 * @param across The way that side's traffic runs.
 * @param toward The direction from the tile to the rest of the drag.
 * @param leaving Whether the drag's traffic leaves the tile, at the drag's start, rather than arrives, at its end.
 */
static void PlanMotorwayJoin(MotorwayPlan &plan, TileIndex tile, DiagDirection across, DiagDirection toward, bool leaving)
{
	/* Traffic leaving by the drag turns off where the side's traffic leaves it, and traffic arriving turns in where it enters. */
	const DiagDirection open = leaving ? across : ReverseDiagDir(across);
	if (!ConnectsMotorway(tile, open)) {
		/* The bend gives up the bit at the open end, which would leave a road joined there cut off. */
		if (MeetsOrdinaryRoad(tile, open)) {
			plan.error = STR_ERROR_MOTORWAY_END_JOINED;
			return;
		}
		plan.tiles.push_back({tile, DiagDirToRoadBits(ReverseDiagDir(open)) | DiagDirToRoadBits(toward), DiagDirection::Invalid, MotorwayStep::Reshape});
		return;
	}
	if (!ConnectsMotorway(tile, ReverseDiagDir(open))) {
		plan.error = STR_ERROR_MOTORWAY_FLOW;
		return;
	}
	plan.error = MotorwayRampError(tile, across, toward);
	if (plan.error == STR_ERROR_MOTORWAY_DIAGONAL_RAMP) plan.error = STR_ERROR_MOTORWAY_DIAGONAL_MERGE;
	if (plan.error != INVALID_STRING_ID) return;
	plan.tiles.push_back({tile, GetRoadBits(tile, RoadTramType::Road) | DiagDirToRoadBits(toward), across, MotorwayStep::Reshape});
}

/** Whether a ramp tile's side road is another motorway side, a merge or split. */
static bool IsMotorwayMergeTile(TileIndex tile)
{
	const DiagDirection side = MotorwayJoinSide(tile);
	return side != DiagDirection::Invalid && IsMotorwayRoadTile(StepTile(tile, side, 1));
}

/**
 * Whether a planned bend's arm runs straight into the split or merge whose side road it is, so the split-first order
 * builds like the bend-first one. DESIGN.md Highways: interchanges.
 * @param flows The planned flows, for the tiles between.
 * @param bend The bend tile.
 * @param arm The arm toward the join.
 * @param k How far along the arm the join lies.
 * @return Whether the join at that distance is the bend's own.
 */
static bool LeadsIntoOwnJoin(const PlannedFlows &flows, TileIndex bend, DiagDirection arm, int k)
{
	const TileIndex join = StepTile(bend, arm, k);
	if (MotorwayJoinSide(join) != ReverseDiagDir(arm) || !IsMotorwayMergeTile(join)) return false;
	for (int i = 1; i < k; i++) {
		const DiagDirection between = flows(StepTile(bend, arm, i));
		if (between == DiagDirection::Invalid || DiagDirToAxis(between) != DiagDirToAxis(arm)) return false;
	}
	return true;
}

/** Whether a straight motorway ends at edge @p edge of piece tile @p t, so the piece there bends out of it. */
bool MeetsStraightMotorway(TileIndex t, DiagDirection edge)
{
	const TileIndex beyond = TileAddByDiagDir(t, edge);
	if (!IsValidTile(beyond) || !IsNormalRoadTile(beyond) || HasRoadHalfPieces(beyond)) return false;
	return IsMotorwayRoadTile(beyond) && GetRoadBits(beyond, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(edge)));
}

/**
 * Whether a diagonal motorway piece on @p piece_tile meeting its edge @p back runs straight to a straight motorway at its
 * other end, so it is its run's only piece: a run of one has room for one joint only (docs/roads-diagonal-motorway.md).
 */
static bool MeetsStraightAtOtherEnd(TileIndex piece_tile, DiagDirection back)
{
	const TrackBits meeting = GetRoadHalfPieces(piece_tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(back));
	for (Track track : SetTrackBitIterator(meeting)) {
		for (DiagDirection edge : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
			if (edge != back && MeetsStraightMotorway(piece_tile, edge)) return true;
		}
	}
	return false;
}

/**
 * Why a straight motorway side on @p tile cannot end at the diagonal motorway on the next tile past @p end: a piece
 * meeting it must run on its way, and no bridge or tunnel head meets a piece (DESIGN.md Diagonal roads). An end at a
 * lone piece's bare half waits for the other side's piece, whose own build checks its way.
 * @param tile The side's end tile.
 * @param end The way out of the side's end.
 * @param outbound Whether the side's traffic leaves by @p end, else comes in by it.
 * @return The error, or INVALID_STRING_ID.
 */
static StringID StraightIntoDiagonalError(TileIndex tile, DiagDirection end, bool outbound)
{
	if (!MeetsDiagonalMotorway(tile, end)) return INVALID_STRING_ID;
	if (IsTileType(tile, TileType::TunnelBridge)) return IsBridgeTile(tile) ? STR_ERROR_MOTORWAY_DIAGONAL_BRIDGE : STR_ERROR_MOTORWAY_DIAGONAL_TUNNEL;
	const TileIndex piece_tile = StepTile(tile, end, 1);
	if (!DiagonalMotorwayRunsOn(piece_tile, ReverseDiagDir(end), outbound)) return STR_ERROR_MOTORWAY_DIAGONAL_FLOW;
	if (MeetsStraightAtOtherEnd(piece_tile, ReverseDiagDir(end))) return STR_ERROR_MOTORWAY_DIAGONAL_SHORT;
	const TrackBits meeting = GetRoadHalfPieces(piece_tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(end)));
	for (Track track : SetTrackBitIterator(meeting)) {
		if (PartsMotorwaySides(piece_tile, track, ReverseDiagDir(end))) return STR_ERROR_MOTORWAY_DIAGONAL_APART;
	}
	return MotorwayJointError(tile, ReverseDiagDir(end));
}

/**
 * Why a straight motorway side ending on @p straight at a diagonal side's piece cannot be a joint there. The piece's cut
 * copies the straight's flat art up to the bend, so the straight lies on flat land, and a straight bent into at its other
 * end too (a jog) leaves its two bends no art between them. The joint is a bend, so bridge heads, tunnel mouths, ramps,
 * merges and splits keep 3 tiles from the straight's end as they do from a bend tile (DESIGN.md Diagonal roads, step 7).
 * @param straight The straight's end tile, next to the piece.
 * @param away The direction from the piece back along the straight.
 * @return The error, or INVALID_STRING_ID.
 */
StringID MotorwayJointError(TileIndex straight, DiagDirection away)
{
	if (GetTileSlope(straight) != SLOPE_FLAT) return STR_ERROR_MOTORWAY_DIAGONAL_JOINT_SLOPE;
	if (MeetsDiagonalMotorway(straight, away)) return STR_ERROR_MOTORWAY_DIAGONAL_JOG;
	for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
		const TileIndex close_by = StepTile(straight, away, k);
		if (IsMotorwayHead(close_by, away)) return STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
		if (IsMotorwayRampTile(close_by)) return STR_ERROR_MOTORWAY_RAMP_TOO_CLOSE;
	}
	return INVALID_STRING_ID;
}

/**
 * The refusals that depend on a planned drag and the map around it together: a bend straight onto road, road ends and bends
 * near bridge heads, a road end or a parting on a slope.
 * @param plan The plan, which gets the error.
 */
static void CheckMotorwayPlan(MotorwayPlan &plan)
{
	const PlannedFlows flows(plan);
	std::vector<TileIndex> partings;
	for (const MotorwayTile &t : plan.tiles) {
		if (IsMotorwayBend(t.bits)) {
			for (const DiagDirection arm : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
				if (!t.bits.Any(DiagDirToRoadBits(arm))) continue;
				if (!flows.Has(StepTile(t.tile, arm, 1)) && MeetsDiagonalMotorway(t.tile, arm)) {
					plan.error = STR_ERROR_MOTORWAY_DIAGONAL_TURN;
					return;
				}
				if (!flows.Has(StepTile(t.tile, arm, 1)) && MeetsOrdinaryRoad(t.tile, arm)) {
					plan.error = STR_ERROR_MOTORWAY_BEND_ROAD;
					return;
				}
				for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
					const TileIndex close_by = StepTile(t.tile, arm, k);
					if (IsMotorwayHead(close_by, arm)) plan.error = STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
					if (IsMotorwayRampTile(close_by) && !LeadsIntoOwnJoin(flows, t.tile, arm, k)) plan.error = STR_ERROR_MOTORWAY_RAMP_TOO_CLOSE;
					if (plan.error != INVALID_STRING_ID) return;
				}
			}
			continue;
		}
		if (t.flow == DiagDirection::Invalid || !IsStraightRoad(t.bits)) continue;
		const Axis axis = DiagDirToAxis(t.flow);
		const bool head = IsTileType(t.tile, TileType::TunnelBridge);
		for (const DiagDirection end : {t.flow, ReverseDiagDir(t.flow)}) {
			if (head && end == GetTunnelBridgeDirection(t.tile)) continue;
			const TileIndex next = StepTile(t.tile, end, 1);
			if (flows.Has(next)) continue;
			if (IsDiagonalMotorwayTile(next)) {
				plan.error = StraightIntoDiagonalError(t.tile, end, end == t.flow);
				if (plan.error != INVALID_STRING_ID) return;
				continue;
			}
			const DiagDirection next_flow = MotorwayMotion(next, axis);
			if (ConnectsMotorway(t.tile, end) && next_flow != DiagDirection::Invalid && next_flow != t.flow) {
				plan.error = STR_ERROR_MOTORWAY_FLOW;
				return;
			}
			if (!MeetsOrdinaryRoad(t.tile, end)) continue;
			if (head) {
				plan.error = IsBridgeTile(t.tile) ? STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE : STR_ERROR_MOTORWAY_TUNNEL_ROAD;
			} else if (GetTileSlope(t.tile) != SLOPE_FLAT) {
				plan.error = STR_ERROR_MOTORWAY_END_FLAT;
			} else {
				for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
					if (IsMotorwayHead(StepTile(t.tile, ReverseDiagDir(end), k), ReverseDiagDir(end))) plan.error = STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
				}
			}
			if (plan.error != INVALID_STRING_ID) return;
		}
		/* Laying a tile changes the edges of the tiles beside it and so where their sides part. */
		for (const DiagDirection along : {t.flow, ReverseDiagDir(t.flow)}) partings.push_back(StepTile(t.tile, along, 1));
		partings.push_back(t.tile);
		for (const DiagDirection edge : EdgesOf(axis)) {
			const TileIndex beside = StepTile(t.tile, edge, 1);
			partings.push_back(beside);
			for (const DiagDirection along : {t.flow, ReverseDiagDir(t.flow)}) partings.push_back(StepTile(beside, along, 1));
		}
	}
	for (const TileIndex tile : partings) {
		if (PartsOnSlope(flows, tile)) {
			plan.error = STR_ERROR_MOTORWAY_PARTING_FLAT;
			return;
		}
	}
}

/**
 * Plan a motorway drag, which lays one side one-way along the drag. Where its first or last tile lies on a side running
 * across it, it turns that side's open end into a bend, or else joins it square on as a split or a merge.
 * @param start The first tile of the drag.
 * @param end The last tile of the drag, in line with the first.
 * @param dir The direction of the drag, which a one-tile drag needs.
 * @param remove Whether the drag takes motorway up instead.
 * @return The tiles, or the reason the drag cannot be made.
 */
MotorwayPlan PlanMotorway(TileIndex start, TileIndex end, DiagDirection dir, bool remove)
{
	MotorwayPlan plan;
	if (!IsValidDiagDirection(dir) || (start != end && DiagdirBetweenTiles(start, end) != dir)) {
		plan.error = STR_ERROR_MOTORWAY_ALONG_A_LINE;
		return plan;
	}
	const int length = DistanceManhattan(start, end);
	if (remove) return PlanMotorwayRemoval(start, dir, length);

	const RoadBits straight = AxisToRoadBits(DiagDirToAxis(dir));
	for (int pos = 0; pos <= length && plan.error == INVALID_STRING_ID; pos++) {
		const TileIndex tile = StepTile(start, dir, pos);
		const DiagDirection across = StraightMotorwayFlow(tile);
		const DiagDirection toward = pos == 0 ? dir : ReverseDiagDir(dir);
		const DiagDirection join_side = MotorwayJoinSide(tile);
		if ((pos == 0 || pos == length) && join_side != DiagDirection::Invalid && DiagDirToAxis(join_side) == DiagDirToAxis(dir) && join_side != toward) {
			plan.error = STR_ERROR_MOTORWAY_ONE_EDGE;
			continue;
		}
		if ((pos == 0 || pos == length) && across != DiagDirection::Invalid && DiagDirToAxis(across) != DiagDirToAxis(dir)) {
			if (length == 0) {
				plan.error = STR_ERROR_MOTORWAY_DRAG_ON;
			} else {
				PlanMotorwayJoin(plan, tile, across, toward, pos == 0);
			}
			continue;
		}
		const PieceEndJoin piece_end = (pos == 0 || pos == length) && length > 0 ? StraightDragPieceEndJoin(tile, toward) : PieceEndJoin::None;
		if (piece_end == PieceEndJoin::Skip) continue;
		if (piece_end == PieceEndJoin::Take) {
			plan.tiles.push_back({tile, straight, dir, MotorwayStep::Reshape});
			continue;
		}
		PlanMotorwayTile(plan, tile, straight, dir);
		/* A drag runs over a motorway bridge or tunnel on to its far end. */
		if (plan.error == INVALID_STRING_ID && IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir) {
			const TileIndex far_end = GetOtherTunnelBridgeEnd(tile);
			pos += GetTunnelBridgeLength(tile, far_end) + 1;
			if (pos <= length) PlanMotorwayTile(plan, far_end, straight, dir);
		}
	}
	if (plan.error == INVALID_STRING_ID) CheckMotorwayPlan(plan);
	return plan;
}

/**
 * Why road or tram pieces of another type cannot be built on a motorway tile. Only a ramp joins one.
 * @param tile A tile with motorway on it.
 * @param pieces The pieces to build.
 * @param rtt Road or tram.
 * @param toggle_drd The one-way bits to toggle.
 * @return The error, or INVALID_STRING_ID if the pieces are there already or make a ramp.
 */
StringID MotorwayJoinError(TileIndex tile, RoadBits pieces, RoadTramType rtt, DisallowedRoadDirections toggle_drd)
{
	if (IsDiagonalMotorwayTile(tile)) return rtt == RoadTramType::Tram ? STR_ERROR_MOTORWAY_DIAGONAL_TRAM : STR_ERROR_MOTORWAY_DIAGONAL_RAMP;
	if (rtt == RoadTramType::Tram) return STR_ERROR_MOTORWAY_NO_TRAMS;
	if (toggle_drd.Any()) return STR_ERROR_MOTORWAY_ONE_WAY_FIXED;
	const RoadBits added = pieces & ~GetAnyRoadBits(tile, RoadTramType::Road);
	if (added.None()) return INVALID_STRING_ID;
	if (IsGameRoadBuilder()) return STR_ERROR_MOTORWAY_TOWN_JOIN;
	const DiagDirection join_side = MotorwayJoinSide(tile);
	if (join_side != DiagDirection::Invalid && added == DiagDirToRoadBits(ReverseDiagDir(join_side))) return STR_ERROR_MOTORWAY_ONE_EDGE;
	const DiagDirection flow = StraightMotorwayFlow(tile);
	if (flow == DiagDirection::Invalid) return STR_ERROR_MOTORWAY_JOIN_AT_RAMP;
	if (added == AxisToRoadBits(OtherAxis(DiagDirToAxis(flow)))) return STR_ERROR_MOTORWAY_CROSSING;
	if (added.Count() != 1) return STR_ERROR_MOTORWAY_JOIN_AT_RAMP;
	if (IsMotorwayRoadTile(StepTile(tile, RoadBitToDiagDir(added), 1))) return STR_ERROR_MOTORWAY_SIDES_JOIN;
	return MotorwayRampError(tile, flow, RoadBitToDiagDir(added));
}

/**
 * Why ordinary road pieces added to a tile cannot meet the motorway next to it: where they would make a motorway's road
 * end on a slope, straight off a bend or near a bridge head. Joining across a motorway's edge is a ramp, which
 * MotorwayJoinError judges.
 * @param tile A tile without motorway.
 * @param pieces The road pieces added.
 * @return The error, or INVALID_STRING_ID.
 */
StringID MotorwayRoadMeetError(TileIndex tile, RoadBits pieces)
{
	for (const DiagDirection dir : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
		if (!pieces.Any(DiagDirToRoadBits(dir))) continue;
		const TileIndex next = StepTile(tile, dir, 1);
		/* A diagonal side's piece is judged where every build passes, RoadJunctionShapeError. */
		if (!IsMotorwayRoadTile(next) || IsDiagonalMotorwayTile(next)) continue;
		if (IsGameRoadBuilder() && GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) return STR_ERROR_MOTORWAY_TOWN_JOIN;
		if (IsTileType(next, TileType::TunnelBridge)) {
			if (GetTunnelBridgeDirection(next) == dir) return IsBridge(next) ? STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE : STR_ERROR_MOTORWAY_TUNNEL_ROAD;
			continue;
		}
		if (!IsNormalRoadTile(next)) continue;
		const RoadBits bits = GetRoadBits(next, RoadTramType::Road);
		if (!bits.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
		if (IsMotorwayBend(bits)) return STR_ERROR_MOTORWAY_BEND_ROAD;
		/* Anything else that meets back is a ramp's side road. */
		if (!IsStraightRoad(bits)) continue;
		if (GetTileSlope(next) != SLOPE_FLAT) return STR_ERROR_MOTORWAY_END_FLAT;
		for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE; k++) {
			if (IsMotorwayHead(StepTile(next, dir, k), dir)) return STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
		}
	}
	return INVALID_STRING_ID;
}

/**
 * Whether removing pieces from a motorway tile takes away just a ramp's side road, which the ordinary remove tool may do.
 * A merge or split's joining side goes with the motorway tool.
 * @param tile A motorway tile.
 * @param pieces The pieces to remove.
 * @return True iff the tile is a ramp and the pieces present are its side bit.
 */
bool IsMotorwayRampBit(TileIndex tile, RoadBits pieces)
{
	const DiagDirection side = MotorwayJoinSide(tile);
	if (side == DiagDirection::Invalid || IsMotorwayRoadTile(StepTile(tile, side, 1))) return false;
	return (pieces & GetRoadBits(tile, RoadTramType::Road)) == DiagDirToRoadBits(side);
}

/**
 * The one-way bits a ramp tile runs with once its side road goes, read while it is still a ramp.
 * @param tile The tile.
 * @return The ramp's one-way bits, or DRD_NONE if it is no ramp or has no one-way neighbour left.
 */
DisallowedRoadDirections MotorwayRampDirections(TileIndex tile)
{
	if (!IsMotorwayRampTile(tile)) return DRD_NONE;
	const DiagDirection flow = MotorwayRampFlow(tile);
	return flow == DiagDirection::Invalid ? DRD_NONE : MotorwayDisallowedDirections(flow);
}

/**
 * Whether a road built up to either long edge of a motorway tile would make a ramp there, for the road tool's hint.
 * @param tile The tile.
 * @return True iff the tile can take a ramp.
 */
bool CanTakeMotorwayRamp(TileIndex tile)
{
	const DiagDirection flow = StraightMotorwayFlow(tile);
	if (flow == DiagDirection::Invalid) return false;
	const std::array<DiagDirection, 2> edges = EdgesOf(DiagDirToAxis(flow));
	return std::ranges::any_of(edges, [&](DiagDirection edge) {
		if (IsMotorwayRoadTile(StepTile(tile, edge, 1))) return false;
		return MotorwayRampError(tile, flow, edge) == INVALID_STRING_ID;
	});
}

/** Which of an axis' two slopes a straight climbs, in the art's order, or -1 when it lies flat. */
static int MotorwaySlopeIndex(Slope tileh, Axis axis)
{
	if (axis == Axis::X && (tileh == SLOPE_NE || tileh == SLOPE_SW)) return tileh == SLOPE_NE ? 0 : 1;
	if (axis == Axis::Y && (tileh == SLOPE_NW || tileh == SLOPE_SE)) return tileh == SLOPE_NW ? 0 : 1;
	return -1;
}

/**
 * Whether a one-way motorway tile's road runs straight along an axis where motorway.grf has arrows for it: level, up a slope or on a bridge head's
 * deck. A tunnel mouth's road type draws it, so it takes none.
 */
static bool CanDrawMotorwayArrow(TileIndex tile, Axis axis)
{
	if (IsMotorwayRoadTile(tile) && IsBridgeTile(tile) && DiagDirToAxis(GetTunnelBridgeDirection(tile)) == axis) {
		return GetBridgeDisallowedRoadDirections(tile).Any();
	}
	const RoadBits bits = MotorwayTileBits(tile);
	if (!bits.All(AxisToRoadBits(axis)) || MotorwayTileDirections(tile).None()) return false;
	Slope ground = GetTileSlope(tile);
	ApplyFoundationToSlope(GetRoadFoundation(ground, bits), ground);
	return ground == SLOPE_FLAT || MotorwaySlopeIndex(ground, axis) >= 0;
}

/** Whether a motorway tile along an axis cannot take the arrows it is due, so a flat tile beside it takes them. */
static bool MovesMotorwayArrow(TileIndex tile, Axis axis)
{
	if (!IsMotorwayRoadTile(tile) || CanDrawMotorwayArrow(tile, axis)) return false;
	if (IsTileType(tile, TileType::TunnelBridge)) return DiagDirToAxis(GetTunnelBridgeDirection(tile)) == axis;
	return MotorwayTileBits(tile).All(AxisToRoadBits(axis));
}

/**
 * Whether a motorway tile draws its one-way arrows. They go on every 4th tile along a side by map coordinate. When that tile is a tunnel mouth or a
 * ramp, merge or split, the nearest one-way tile that can take them does, the one with the higher coordinate before the lower.
 * @param tile The tile.
 * @param axis The axis of the road.
 * @return True iff the arrows are drawn.
 */
bool DrawsMotorwayArrow(TileIndex tile, Axis axis)
{
	if (!CanDrawMotorwayArrow(tile, axis)) return false;
	const DiagDirection up = axis == Axis::X ? DiagDirection::SW : DiagDirection::SE;
	switch ((axis == Axis::X ? TileX(tile) : TileY(tile)) & 3) {
		case 0: return true;
		case 1: return MovesMotorwayArrow(StepTile(tile, ReverseDiagDir(up), 1), axis);
		case 3: return MovesMotorwayArrow(StepTile(tile, up, 1), axis) && !CanDrawMotorwayArrow(StepTile(tile, up, 2), axis);
		default: return false;
	}
}

/* Drawing from motorway.grf: each tile's pieces picked from its neighbours as tile_pieces() in
 * tools/roadset/motorway_tiles.py picks them, in the slots tools/roadset/motorway_grf.py lays out. */

/** A long edge's band: half the median or a shoulder with its guardrail. */
enum class MotorwayBand : uint8_t {
	Median,
	Shoulder,
	None, ///< The neighbour shows no band on that side.
};

/** What one end of a straight's long edge meets, in the art's slot order after the plain band. */
enum class MotorwayEndFeature : uint8_t {
	None,
	Median,     ///< A shoulder whose neighbour shows the median there, so its rail swings out from the median's.
	Taper,      ///< A ramp next along on this edge.
	MergeTaper, ///< A merge or split next along on this edge.
	Bridge,     ///< A bridge head next along, its bridge leading on.
	RoadEnd,    ///< An ordinary road the motorway ends on.
	DeadEnd,    ///< No motorway, road or bridge beyond this end, so an end rail closes it.
};

static constexpr uint MOTORWAY_LANES_PER_AXIS = 18;
static constexpr uint MOTORWAY_FLAT_LANES = 12;
/** How many end features, Median to RoadEnd, a flat band has a piece for at one end while its other end is plain. */
static constexpr uint MOTORWAY_BAND_FEATURES = 5;
/** A flat band's pieces: plain, each feature at either end, the 3 dead ends, a dead end with each feature at the other end. */
static constexpr uint MOTORWAY_BAND_SLOTS = 1 + 2 * MOTORWAY_BAND_FEATURES + 3 + 2 * MOTORWAY_BAND_FEATURES;
/** A long edge's pieces: both bands, then a ramp's and a merge's opening. */
static constexpr uint MOTORWAY_EDGE_SLOTS = 2 * MOTORWAY_BAND_SLOTS + 2;
static constexpr uint MOTORWAY_SLOPED_BAND_SLOTS = 5;
static constexpr uint MOTORWAY_BEND_SLOTS = 7;

/** A straight's ends in the art's order, the north facing one first, which the art calls low. */
static std::array<DiagDirection, 2> ArtEndsOf(Axis axis)
{
	if (axis == Axis::X) return {DiagDirection::NE, DiagDirection::SW};
	return {DiagDirection::NW, DiagDirection::SE};
}

/** A straight's long edges in the art's order, the north facing one first. */
static std::array<DiagDirection, 2> ArtEdgesOf(Axis axis)
{
	if (axis == Axis::X) return {DiagDirection::NW, DiagDirection::SE};
	return {DiagDirection::NE, DiagDirection::SW};
}

/** Whether a motorway tile runs straight through, a ramp, merge, split or waypoint included. */
static bool IsStraightMotorwayTile(TileIndex tile)
{
	const RoadBits bits = MotorwayTileBits(tile);
	return bits.All(ROAD_X) || bits.All(ROAD_Y);
}

static Axis StraightMotorwayAxis(TileIndex tile)
{
	return MotorwayTileBits(tile).All(ROAD_X) ? Axis::X : Axis::Y;
}

/** Whether the tile past an end is a motorway bridge head or tunnel mouth whose crossing leads away from the tile, so the tile narrows to it. */
static bool MotorwayBridgeBeyond(TileIndex tile, DiagDirection end)
{
	return IsMotorwayHead(StepTile(tile, end, 1), end);
}

static MotorwayBand MotorwayBandOf(TileIndex tile, DiagDirection edge)
{
	return IsMotorwayMedianEdge(tile, edge) ? MotorwayBand::Median : MotorwayBand::Shoulder;
}

/** A bend's outer arc where it meets an arm: a median if the bend's own edge there is one, or if the straight beyond that arm has one on that edge. */
static MotorwayBand MotorwayArcEnd(TileIndex tile, DiagDirection arm, DiagDirection other)
{
	const DiagDirection edge = ReverseDiagDir(other);
	if (IsMotorwayMedianEdge(tile, edge)) return MotorwayBand::Median;
	const TileIndex next = StepTile(tile, arm, 1);
	return IsStraightMotorwayTile(next) && IsMotorwayMedianEdge(next, edge) ? MotorwayBand::Median : MotorwayBand::Shoulder;
}

/** A bend's inside corner: half a median where either straight it joins has one on that side, or the tile across the corner runs the other way. */
static MotorwayBand MotorwayBendInside(TileIndex tile, DiagDirection a, DiagDirection b)
{
	for (const auto &[arm, other] : {std::pair{a, b}, std::pair{b, a}}) {
		const TileIndex next = StepTile(tile, arm, 1);
		if (IsStraightMotorwayTile(next) && IsMotorwayMedianEdge(next, other)) return MotorwayBand::Median;
	}
	const TileIndex diagonal = StepTile(StepTile(tile, a, 1), b, 1);
	for (const Axis axis : {Axis::X, Axis::Y}) {
		const DiagDirection mine = MotorwayMotion(tile, axis);
		if (mine != DiagDirection::Invalid && MotorwayMotion(diagonal, axis) == ReverseDiagDir(mine)) return MotorwayBand::Median;
	}
	return MotorwayBand::Shoulder;
}

/** A bend's two arms in DiagDirection order, as the art names them. */
static std::pair<DiagDirection, DiagDirection> MotorwayBendArms(RoadBits bits)
{
	std::array<DiagDirection, 2> arms{};
	uint found = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
		if (bits.Any(DiagDirToRoadBits(dir)) && found < 2) arms[found++] = dir;
	}
	return {arms[0], arms[1]};
}

/**
 * The band a motorway tile shows on a side where one of its arms meets the tile it is seen from.
 * @param tile The motorway tile.
 * @param side The edge the band runs along.
 * @param arm The tile's arm facing back.
 * @return The band, or MotorwayBand::None.
 */
static MotorwayBand MotorwayFacingBand(TileIndex tile, DiagDirection side, DiagDirection arm)
{
	const RoadBits bits = MotorwayTileBits(tile);
	if (!bits.Any(DiagDirToRoadBits(arm))) return MotorwayBand::None;
	if (IsStraightMotorwayTile(tile)) {
		if (DiagDirToAxis(arm) != StraightMotorwayAxis(tile) || MotorwayJoinSide(tile) == side) return MotorwayBand::None;
		return MotorwayBandOf(tile, side);
	}
	if (!IsMotorwayBend(bits)) return MotorwayBand::None;
	const auto [a, b] = MotorwayBendArms(bits);
	const DiagDirection other = arm == a ? b : a;
	return side == other ? MotorwayBendInside(tile, a, b) : MotorwayArcEnd(tile, arm, other);
}

/* Long peels (DESIGN.md Motorway interchanges): a slip that turns alongside its carriageway right after the join draws as
 * a lane leaving over LONG_PEEL_TILES tiles. The rule is peel_end() in tools/roadset/motorway_tiles.py, read from map
 * state alone, so every client draws the same. */
static constexpr int LONG_PEEL_TILES = 4;
static constexpr int LONG_PEEL_LANE_TILES = LONG_PEEL_TILES - 1;

/** A slip that peels off or into its carriageway at a ramp, merge or split tile, along the edge its slip leaves by, and runs on alongside toward @c out. */
struct MotorwayPeel {
	TileIndex join;
	DiagDirection side;
	DiagDirection out;
	bool merge; ///< The slip is another motorway side, else an ordinary road.

	/** The carriageway tile @p k along from the join, which draws the peel on its @c side edge. */
	TileIndex Lane(int k) const { return StepTile(this->join, this->out, k); }
	/** The slip's tile @p k along from its first, beside the join. */
	TileIndex Slip(int k) const { return StepTile(StepTile(this->join, this->side, 1), this->out, k); }
};

static bool IsFlatGround(TileIndex tile)
{
	return tile != INVALID_TILE && GetTileSlope(tile) == SLOPE_FLAT;
}

/** Whether a motorway tile's lanes run on past an end at full width, into no road end or bridge, as runs_on() reads it. */
static bool MotorwayRunsOn(TileIndex tile, DiagDirection end)
{
	return !MeetsOrdinaryRoad(tile, end) && !MotorwayBridgeBeyond(tile, end);
}

/** Whether a tile is a flat straight or ramp of the carriageway flowing @p flow whose lanes run on plain at both ends, so a peel's band piece fits beside them. */
static bool IsPlainMotorwayLane(TileIndex tile, DiagDirection flow)
{
	if (!IsMotorwayNormalTile(tile) || !IsFlatGround(tile) || !IsStraightMotorwayTile(tile) || MotorwayFlow(tile) != flow) return false;
	return std::ranges::all_of(ArtEndsOf(DiagDirToAxis(flow)), [&](DiagDirection end) { return MotorwayRunsOn(tile, end); });
}

/** A flat tile of plain road a slip can run on: motorway for a @p merge slip, else ordinary road with no tram and no lights, whose own look the peel replaces. */
static bool IsPeelSlipRoad(TileIndex tile, bool merge)
{
	if (!IsFlatGround(tile)) return false;
	if (merge) return IsMotorwayNormalTile(tile);
	if (!IsNormalRoadTile(tile) || GetRoadTypeRoad(tile) == INVALID_ROADTYPE || IsMotorwayRoadType(GetRoadTypeRoad(tile))) return false;
	return GetRoadTypeTram(tile) == INVALID_ROADTYPE && !IsRoadLightTile(tile);
}

/**
 * Whether a slip's straight tile runs alongside toward @p out with its traffic moving the carriageway's @p flow. A road
 * slip must be one-way that way, away from the motorway on an exit and toward it on an entry.
 * @param tile The slip tile.
 * @param merge Whether the slip is motorway.
 * @param out The way the slip runs on alongside.
 * @param flow The carriageway's flow.
 * @param two_way_too Whether a two-way road slip counts too, as the one-way a drag sets would make it peel.
 * @return Whether the tile runs alongside.
 */
static bool RunsAlongside(TileIndex tile, bool merge, DiagDirection out, DiagDirection flow, bool two_way_too)
{
	if (!IsPeelSlipRoad(tile, merge) || GetRoadBits(tile, RoadTramType::Road) != AxisToRoadBits(DiagDirToAxis(out))) return false;
	if (merge) return StraightMotorwayFlow(tile) == flow;
	const DisallowedRoadDirections drd = GetDisallowedRoadDirections(tile);
	return drd == MotorwayDisallowedDirections(flow) || (two_way_too && drd.None());
}

/**
 * The peel of the ramp, merge or split at a tile taken alone, as lone_peel_end() reads it: its slip's first tile is a flat
 * bend that turns alongside and it runs straight alongside for LONG_PEEL_TILES - 1 more flat tiles, beside plain carriageway
 * until the gore closes.
 * @param join The tile.
 * @param two_way_too Whether a two-way road slip counts too.
 * @return The peel, or std::nullopt for a slip that meets square on.
 */
static std::optional<MotorwayPeel> LoneMotorwayPeel(TileIndex join, bool two_way_too = false)
{
	const DiagDirection side = MotorwayJoinSide(join);
	if (side == DiagDirection::Invalid) return std::nullopt;
	const DiagDirection flow = MotorwayRampFlow(join);
	if (flow == DiagDirection::Invalid || !IsPlainMotorwayLane(join, flow)) return std::nullopt;
	const TileIndex first = StepTile(join, side, 1);
	const bool merge = IsMotorwayRoadTile(first);
	if (!IsPeelSlipRoad(first, merge)) return std::nullopt;
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(side));
	const RoadBits bits = GetRoadBits(first, RoadTramType::Road);
	if (bits.Count() != 2 || !bits.Any(back)) return std::nullopt;
	const DiagDirection out = RoadBitToDiagDir(bits ^ back);
	if (DiagDirToAxis(out) != DiagDirToAxis(flow)) return std::nullopt;
	const MotorwayPeel peel{join, side, out, merge};
	for (int k = 1; k < LONG_PEEL_TILES; k++) {
		if (!RunsAlongside(peel.Slip(k), merge, out, flow, two_way_too)) return std::nullopt;
	}
	/* A motorway slip's last tile widens to a whole carriageway, which a road end or bridge past it would cut off. */
	if (merge && !MotorwayRunsOn(peel.Slip(LONG_PEEL_TILES - 1), out)) return std::nullopt;
	for (int k = 1; k < LONG_PEEL_LANE_TILES; k++) {
		const TileIndex lane = peel.Lane(k);
		if (!IsPlainMotorwayLane(lane, flow) || IsMotorwayRampTile(lane)) return std::nullopt;
	}
	return peel;
}

/** Whether two peels draw on the same tile edge, as their peel_claims() meet: a slip tile claims all its edges, a carriageway tile only the peel's side. */
static bool MotorwayPeelsClash(const MotorwayPeel &a, const MotorwayPeel &b)
{
	for (int i = 0; i < LONG_PEEL_TILES; i++) {
		for (int j = 0; j < LONG_PEEL_TILES; j++) {
			if (a.Slip(i) == b.Slip(j)) return true;
		}
		for (int j = 0; j < LONG_PEEL_LANE_TILES; j++) {
			if (a.Slip(i) == b.Lane(j) || b.Slip(i) == a.Lane(j)) return true;
			if (i < LONG_PEEL_LANE_TILES && a.side == b.side && a.Lane(i) == b.Lane(j)) return true;
		}
	}
	return false;
}

/** Calls @p visit once on each tile less than @p along tiles away along either axis and at most @p across off it, as nearby() lists them. */
template <typename F>
static void ForNearbyTiles(TileIndex tile, int along, int across, F visit)
{
	const int x = TileX(tile);
	const int y = TileY(tile);
	for (const bool along_x : {true, false}) {
		for (int a = 1 - along; a < along; a++) {
			for (int b = -across; b <= across; b++) {
				/* The square where the arms cross was visited along X. */
				if (!along_x && std::abs(a) <= across) continue;
				const int nx = x + (along_x ? a : b);
				const int ny = y + (along_x ? b : a);
				if (nx < 0 || ny < 0 || nx >= static_cast<int>(Map::SizeX()) || ny >= static_cast<int>(Map::SizeY())) continue;
				visit(TileXY(nx, ny));
			}
		}
	}
}

/**
 * The peel of the ramp, merge or split at a tile, as peel_end() reads it: its lone peel, unless another peel draws on
 * one of its tiles' edges, since two gores can't share one and both slips then meet square on.
 * @param join The tile.
 * @param two_way_too Whether a two-way road slip counts too, its own and the clashing peels'.
 * @return The peel, or std::nullopt.
 */
static std::optional<MotorwayPeel> MotorwayPeelAt(TileIndex join, bool two_way_too = false)
{
	const std::optional<MotorwayPeel> peel = LoneMotorwayPeel(join, two_way_too);
	if (!peel.has_value()) return std::nullopt;
	bool clash = false;
	ForNearbyTiles(join, 2 * LONG_PEEL_TILES, 2, [&](TileIndex other) {
		if (clash || other == join) return;
		const std::optional<MotorwayPeel> other_peel = LoneMotorwayPeel(other, two_way_too);
		clash = other_peel.has_value() && MotorwayPeelsClash(*peel, *other_peel);
	});
	return clash ? std::nullopt : peel;
}

/**
 * The way the slip of the ramp, merge or split at a tile runs on alongside where it draws as a long peel.
 * @param join The tile.
 * @return The direction, or DiagDirection::Invalid where the slip meets square on.
 */
DiagDirection MotorwayPeelOut(TileIndex join)
{
	const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join);
	return peel.has_value() ? peel->out : DiagDirection::Invalid;
}

/** The long peel whose slip turns alongside on a bend tile. */
static std::optional<MotorwayPeel> PeelOfBend(TileIndex tile, RoadBits bits)
{
	const auto [a, b] = MotorwayBendArms(bits);
	for (const DiagDirection arm : {a, b}) {
		const TileIndex join = StepTile(tile, arm, 1);
		if (MotorwayJoinSide(join) != ReverseDiagDir(arm)) continue;
		const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join);
		if (peel.has_value()) return peel;
	}
	return std::nullopt;
}

/**
 * Whether a road vehicle turning on a tile turns through a long peel, at its join or its slip's first bend. A peel counts
 * as a lane change, so it takes no corner brake, and a square T keeps it. DESIGN.md Highways: interchanges.
 */
bool IsMotorwayPeelTurn(TileIndex tile)
{
	if (tile == INVALID_TILE || !IsNormalRoadTile(tile)) return false;
	if (IsMotorwayRampTile(tile)) return MotorwayPeelAt(tile).has_value();
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	return IsMotorwayBend(bits) && PeelOfBend(tile, bits).has_value();
}

/**
 * The long peel whose taper a road vehicle on a tile drifts across: its join while turning off or on there, its slip's bend,
 * or one of the slip's straights the taper spans.
 * @param tile The vehicle's tile.
 * @param turning Whether the vehicle turns on the tile.
 * @return The peel, or std::nullopt.
 */
static std::optional<MotorwayPeel> DriftPeelAt(TileIndex tile, bool turning)
{
	if (!IsNormalRoadTile(tile) || GetTileSlope(tile) != SLOPE_FLAT) return std::nullopt;
	if (IsMotorwayRampTile(tile)) return turning ? MotorwayPeelAt(tile) : std::nullopt;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (IsMotorwayBend(bits)) return PeelOfBend(tile, bits);
	if (!IsStraightRoad(bits)) return std::nullopt;
	/* A road slip's straights are one-way, which rules out most town roads before the scan. */
	if (!IsMotorwayRoadTile(tile) && GetDisallowedRoadDirections(tile).None()) return std::nullopt;
	const Axis axis = bits == ROAD_X ? Axis::X : Axis::Y;
	for (const DiagDirection toward : EdgesOf(axis)) {
		for (const DiagDirection back : {AxisToDiagDir(axis), ReverseDiagDir(AxisToDiagDir(axis))}) {
			for (int k = 1; k < LONG_PEEL_LANE_TILES; k++) {
				const TileIndex join = StepTile(StepTile(tile, toward, 1), back, k);
				if (MotorwayJoinSide(join) != ReverseDiagDir(toward)) continue;
				const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join);
				if (peel.has_value() && peel->out == ReverseDiagDir(back)) return peel;
			}
		}
	}
	return std::nullopt;
}

/** Whether moving toward @p dir raises the world coordinate along its axis. */
static bool RaisesCoordinate(DiagDirection dir)
{
	return dir == DiagDirection::SW || dir == DiagDirection::SE;
}

/** How far world coordinate @p coord lies past the edge of tile row @p tile_coord that faces away from @p dir, counted toward @p dir. */
static int PeelFrameDistance(DiagDirection dir, uint tile_coord, int coord)
{
	const int base = static_cast<int>(tile_coord * TILE_SIZE);
	return RaisesCoordinate(dir) ? coord - base : base + static_cast<int>(TILE_SIZE) - coord;
}

/**
 * How far to draw a road vehicle off its place on a long peel, so it drifts across the taper's three tiles as
 * long_peel_point() lays it, while its logic keeps the stock turn. Drawing only. DESIGN.md Highways: interchanges.
 * @param tile The vehicle's tile.
 * @param x The vehicle's world x.
 * @param y The vehicle's world y.
 * @param turning Whether the vehicle turns on its tile, which on a join means it takes the slip.
 * @param lane_across Where a straight road's lane runs across its tile, 0 to 15, for traffic moving a direction.
 * @return The shift in world units, zero off a peel.
 */
Point MotorwayPeelDrift(TileIndex tile, int x, int y, bool turning, int (*lane_across)(DiagDirection))
{
	const std::optional<MotorwayPeel> peel = DriftPeelAt(tile, turning);
	if (!peel.has_value()) return {0, 0};
	const bool along_x = DiagDirToAxis(peel->out) == Axis::X;
	const uint join_along = along_x ? TileX(peel->join) : TileY(peel->join);
	const uint join_across = along_x ? TileY(peel->join) : TileX(peel->join);
	/* The frame: s along the slip from the join's back edge, w across from the carriageway's far edge toward the slip. */
	const int s = PeelFrameDistance(peel->out, join_along, along_x ? x : y);
	const int w = PeelFrameDistance(peel->side, join_across, along_x ? y : x);
	const int lane_coord = static_cast<int>(join_across * TILE_SIZE) + lane_across(MotorwayRampFlow(peel->join));
	const int w_lane = PeelFrameDistance(peel->side, join_across, lane_coord);
	/* The stock turn's path, sideways included, maps onto the taper's length, so the drawn car keeps moving. */
	const int sideways = Clamp(w - w_lane, 0, static_cast<int>(TILE_SIZE));
	const int taper = LONG_PEEL_LANE_TILES * TILE_SIZE;
	const int s_drawn = Clamp((s + sideways) * taper / (taper + static_cast<int>(TILE_SIZE)), 0, taper);
	/* smooth(t) = t * t * (3 - 2t) with t = s_drawn / taper, as car_w() in the peel sketch. */
	const int w_drawn = w_lane + static_cast<int>(TILE_SIZE) * s_drawn * s_drawn * (3 * taper - 2 * s_drawn) / (taper * taper * taper);
	const int shift_along = (RaisesCoordinate(peel->out) ? 1 : -1) * (s_drawn - s);
	const int shift_across = (RaisesCoordinate(peel->side) ? 1 : -1) * (w_drawn - w);
	return along_x ? Point{shift_along, shift_across} : Point{shift_across, shift_along};
}

/* The most road slip tiles a drag sets one-way, counted from the ramp's slip. */
static constexpr int PEEL_ONE_WAY_TILES = 16;
/* The most the ramp tool does, past the longest slip it lays. */
static constexpr int RAMP_ONE_WAY_TILES = 160;

/** A road slip as a walk out from its ramp meets it. */
struct PeelSlipWalk {
	std::vector<TileIndex> tiles; ///< Every tile from the slip's first straight on, the one it ends at included.
	std::vector<PeelOneWay> straights; ///< Its straights in that order. Bends stay two-way, since one-way takes only straights.
	bool ends = false; ///< Whether it ends in reach: at a junction, at another owner's road or at the tile asked for.
};

/**
 * Walks a road slip out from its ramp.
 * @param peel The slip's peel.
 * @param stop The road tile it leads to, or INVALID_TILE to go on to its first junction.
 * @param reach The most tiles to walk.
 * @return What the walk met.
 */
static PeelSlipWalk WalkPeelSlip(const MotorwayPeel &peel, TileIndex stop, int reach)
{
	const bool exit = peel.out == MotorwayRampFlow(peel.join);
	PeelSlipWalk walk;
	DiagDirection heading = peel.out;
	TileIndex tile = peel.Slip(1);
	for (int i = 0; i < reach; i++) {
		if (tile == INVALID_TILE || !IsNormalRoadTile(tile) || IsMotorwayRoadTile(tile)) break;
		const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
		if (!bits.Any(DiagDirToRoadBits(ReverseDiagDir(heading)))) break;
		walk.tiles.push_back(tile);
		const bool past_lane = i >= LONG_PEEL_LANE_TILES;
		const bool others_road = GetRoadOwner(tile, RoadTramType::Road) != _current_company;
		if (bits.Count() >= 3 || (past_lane && (tile == stop || others_road))) {
			walk.ends = true;
			break;
		}
		if (bits.Count() < 2) break;
		if (IsStraightRoad(bits)) {
			/* An exit's traffic runs out along the walk, an entry's back toward the ramp. */
			walk.straights.push_back({tile, MotorwayDisallowedDirections(exit ? heading : ReverseDiagDir(heading))});
		} else {
			const auto [a, b] = MotorwayBendArms(bits);
			heading = a == ReverseDiagDir(heading) ? b : a;
		}
		tile = StepTile(tile, heading, 1);
	}
	return walk;
}

/**
 * The straights of one road slip peel that a drag sets one-way, from the ramp out to its end, or the peel's own where it
 * ends nowhere in reach. A slip that peels already keeps its one-way where the drag lays none of its straights, so a
 * side road off the road the ramp tool led it to leaves that road two-way.
 * @param peel The peel, of a road slip.
 * @param drag The drag's tiles.
 * @return The straights in order from the ramp, or none where the drag touches neither the slip nor its join.
 */
static std::vector<PeelOneWay> PeelSlipOneWays(const MotorwayPeel &peel, const TileArea &drag)
{
	PeelSlipWalk walk = WalkPeelSlip(peel, INVALID_TILE, PEEL_ONE_WAY_TILES);
	const bool lays_straights = std::ranges::any_of(walk.straights, [&](const PeelOneWay &way) { return drag.Contains(way.tile); });
	if (MotorwayPeelOut(peel.join) != DiagDirection::Invalid && !lays_straights) return {};
	const bool touched = drag.Contains(peel.join) || drag.Contains(peel.Slip(0)) || std::ranges::any_of(walk.tiles, [&](TileIndex tile) { return drag.Contains(tile); });
	if (!touched) return {};
	if (!walk.ends && walk.straights.size() > static_cast<size_t>(LONG_PEEL_LANE_TILES)) walk.straights.resize(LONG_PEEL_LANE_TILES);
	return std::move(walk.straights);
}

/**
 * The straights the ramp tool sets one-way on the slip it laid: up to the road it leads to, which stays two-way.
 * @param join The ramp's motorway tile.
 * @param end The road tile the slip leads to.
 * @return The straights in order from the ramp with the one-way each takes, or none where the slip cannot peel.
 */
std::vector<PeelOneWay> RampOneWays(TileIndex join, TileIndex end)
{
	const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join, true);
	if (!peel.has_value()) return {};
	return WalkPeelSlip(*peel, end, RAMP_ONE_WAY_TILES).straights;
}

/**
 * The road slip straights a player's road drag sets one-way with the carriageway's flow, for each ramp whose slip would
 * peel but for its one-way. DESIGN.md Highways: interchanges.
 * @param start One end of the drag.
 * @param end The other end.
 * @return Per peel, its straights in order from the ramp with the one-way each takes.
 */
std::vector<std::vector<PeelOneWay>> PeelOneWaysAfterDrag(TileIndex start, TileIndex end)
{
	const TileArea drag(start, end);
	TileArea reach = drag;
	reach.Expand(PEEL_ONE_WAY_TILES + 2);
	std::vector<std::vector<PeelOneWay>> result;
	for (const TileIndex join : reach) {
		if (!IsMotorwayRampTile(join) || IsMotorwayMergeTile(join)) continue;
		const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join, true);
		if (!peel.has_value()) continue;
		std::vector<PeelOneWay> ways = PeelSlipOneWays(*peel, drag);
		if (!ways.empty()) result.push_back(std::move(ways));
	}
	return result;
}

/* How far a change to one tile reaches: the lone peels that read it, the peels those clash with, and the tiles those draw on. */
static constexpr int MOTORWAY_PEEL_REACH = 16;

/**
 * Marks for redraw every tile whose long peel can look different after a change to a tile near a motorway. A peel reads
 * tiles a few away and clashes with peels further on, so the changed tile alone is not enough. Drawing only.
 * @param tile The changed tile, marked before a removal so a ramp it held still counts.
 */
void MarkMotorwayPeelsDirty(TileIndex tile)
{
	if (IsHeadless()) return;
	bool close_by = false;
	ForNearbyTiles(tile, LONG_PEEL_TILES + 1, 1, [&](TileIndex t) { close_by = close_by || IsMotorwayRampTile(t); });
	if (!close_by && !IsMotorwayRoadTile(tile)) return;
	ForNearbyTiles(tile, MOTORWAY_PEEL_REACH, LONG_PEEL_TILES, [](TileIndex t) { MarkTileDirtyByTile(t); });
}

/**
 * Re-seats the vehicles on pieces beside every slip tile whose peel a change to @p tile can turn on or off, since a
 * piece end spreads into no peel (DESIGN.md Diagonal roads). Called after the change: a removed ramp's carriageway
 * still lies beside it.
 */
void ReseatRoadVehiclesNearMotorwayPeels(TileIndex tile)
{
	bool close_by = false;
	ForNearbyTiles(tile, LONG_PEEL_TILES + 1, 1, [&](TileIndex t) { close_by = close_by || IsMotorwayRampTile(t) || IsMotorwayRoadTile(t); });
	if (!close_by) return;
	ForNearbyTiles(tile, MOTORWAY_PEEL_REACH + 1, LONG_PEEL_TILES + 1, [](TileIndex t) { ReseatRoadVehiclesOnHalfPieces(t); });
}

/** The long peel sprites a tile draws: the whole slip tile's, or a carriageway tile's in place of each edge's band, by ArtEdgesOf() index. 0 where none. */
struct MotorwayPeelSprites {
	SpriteID slip = 0;
	std::array<SpriteID, 2> edges{};
};

/** A long peel piece's sprite, in the order of long_peel_pieces() in tools/roadset/motorway_tiles.py. */
static SpriteID MotorwayPeelSprite(const MotorwayPeel &peel, bool slip, int k)
{
	const Axis axis = DiagDirToAxis(peel.out);
	const uint side_index = ArtEdgesOf(axis)[0] == peel.side ? 0 : 1;
	const uint out_index = ArtEndsOf(axis)[0] == peel.out ? 0 : 1;
	const uint per_slip = LONG_PEEL_LANE_TILES + LONG_PEEL_TILES;
	const uint slip_index = ((to_underlying(axis) * 2 + side_index) * 2 + out_index) * 2 + (peel.merge ? 1 : 0);
	return SPR_MOTORWAY_LONG_PEELS + slip_index * per_slip + static_cast<uint>(slip ? LONG_PEEL_LANE_TILES + k : k);
}

/** The long peel pieces a tile draws, from every peeling ramp, merge or split within a peel's reach, as long_peels() finds them. */
static MotorwayPeelSprites MotorwayPeelSpritesAt(TileIndex tile)
{
	MotorwayPeelSprites sprites;
	ForNearbyTiles(tile, LONG_PEEL_TILES, 1, [&](TileIndex join) {
		if (MotorwayJoinSide(join) == DiagDirection::Invalid) return;
		const std::optional<MotorwayPeel> peel = MotorwayPeelAt(join);
		if (!peel.has_value()) return;
		for (int k = 0; k < LONG_PEEL_TILES; k++) {
			if (peel->Slip(k) == tile) sprites.slip = MotorwayPeelSprite(*peel, true, k);
		}
		for (int k = 0; k < LONG_PEEL_LANE_TILES; k++) {
			if (peel->Lane(k) != tile) continue;
			const uint edge_index = ArtEdgesOf(DiagDirToAxis(peel->out))[0] == peel->side ? 0 : 1;
			sprites.edges[edge_index] = MotorwayPeelSprite(*peel, false, k);
		}
	});
	return sprites;
}

/**
 * Whether a straight's end at @p end is a dead end: no straight motorway, diagonal piece, ordinary road or bridge
 * lies beyond it, so an end rail closes it (docs/roads-diagonal-motorway-look.md K14). A ramp's own edge and
 * a peel's lane edge have no dead end piece, so their tile's end stays open.
 */
static bool IsMotorwayDeadEnd(TileIndex tile, DiagDirection end)
{
	if (ConnectsMotorway(tile, end) || MeetsDiagonalMotorway(tile, end)) return false;
	if (MeetsOrdinaryRoad(tile, end) || MotorwayBridgeBeyond(tile, end)) return false;
	if (MotorwayJoinSide(tile) != DiagDirection::Invalid) return false;
	const MotorwayPeelSprites peel = MotorwayPeelSpritesAt(tile);
	return peel.edges[0] == 0 && peel.edges[1] == 0;
}

/** What one end of a straight's long edge meets, as straight_band() reads it. A peel's taper starts on its own ramp tile, so the tile before keeps its plain shoulder. */
static MotorwayEndFeature MotorwayEdgeEnd(TileIndex tile, DiagDirection edge, DiagDirection end, MotorwayBand band)
{
	if (MotorwayBridgeBeyond(tile, end)) return MotorwayEndFeature::Bridge;
	if (MeetsOrdinaryRoad(tile, end)) return MotorwayEndFeature::RoadEnd;
	if (IsMotorwayDeadEnd(tile, end)) return MotorwayEndFeature::DeadEnd;
	const TileIndex next = StepTile(tile, end, 1);
	if (IsStraightMotorwayTile(next) && MotorwayJoinSide(next) == edge) {
		if (MotorwayPeelAt(next).has_value()) return MotorwayEndFeature::None;
		return IsMotorwayMergeTile(next) ? MotorwayEndFeature::MergeTaper : MotorwayEndFeature::Taper;
	}
	if (band == MotorwayBand::Shoulder && MotorwayFacingBand(next, edge, ReverseDiagDir(end)) == MotorwayBand::Median) return MotorwayEndFeature::Median;
	return MotorwayEndFeature::None;
}

/**
 * One long edge of a flat straight. A ramp's own edge opens. A dead end has a piece with each feature at the other
 * end, as dead_end_bands() in tools/roadset/motorway_tiles.py orders them. Any other two features at once take the
 * plain band, since no piece draws both.
 */
static SpriteID MotorwayFlatEdgeSprite(TileIndex tile, Axis axis, uint edge_index)
{
	const DiagDirection edge = ArtEdgesOf(axis)[edge_index];
	const SpriteID base = SPR_MOTORWAY_EDGES + (to_underlying(axis) * 2 + edge_index) * MOTORWAY_EDGE_SLOTS;
	if (MotorwayJoinSide(tile) == edge) return base + 2 * MOTORWAY_BAND_SLOTS + (IsMotorwayMergeTile(tile) ? 1 : 0);
	const MotorwayBand band = MotorwayBandOf(tile, edge);
	const SpriteID band_base = base + to_underlying(band) * MOTORWAY_BAND_SLOTS;
	const std::array<DiagDirection, 2> ends = ArtEndsOf(axis);
	const MotorwayEndFeature low = MotorwayEdgeEnd(tile, edge, ends[0], band);
	const MotorwayEndFeature high = MotorwayEdgeEnd(tile, edge, ends[1], band);
	const bool dead_low = low == MotorwayEndFeature::DeadEnd;
	const bool dead_high = high == MotorwayEndFeature::DeadEnd;
	if (dead_low || dead_high) {
		const SpriteID dead_base = band_base + 1 + 2 * MOTORWAY_BAND_FEATURES;
		if (dead_low && dead_high) return dead_base + 2;
		if (dead_high) return low == MotorwayEndFeature::None ? dead_base + 1 : dead_base + 2 + to_underlying(low);
		return high == MotorwayEndFeature::None ? dead_base : dead_base + 2 + MOTORWAY_BAND_FEATURES + to_underlying(high);
	}
	if (low != MotorwayEndFeature::None && high != MotorwayEndFeature::None) return band_base;
	if (low != MotorwayEndFeature::None) return band_base + to_underlying(low);
	if (high != MotorwayEndFeature::None) return band_base + MOTORWAY_BAND_FEATURES + to_underlying(high);
	return band_base;
}

/**
 * A flat straight's lanes: fading into an ordinary road or narrowing to a bridge at one end, else plain. A dead end
 * closes one end or both, with a road or bridge at the other, as dead_end_lanes() in motorway_tiles.py orders them.
 */
static SpriteID MotorwayFlatLanesSprite(TileIndex tile, Axis axis)
{
	const std::array<DiagDirection, 2> ends = ArtEndsOf(axis);
	const std::array<bool, 4> features = {MeetsOrdinaryRoad(tile, ends[0]), MeetsOrdinaryRoad(tile, ends[1]), MotorwayBridgeBeyond(tile, ends[0]), MotorwayBridgeBeyond(tile, ends[1])};
	const SpriteID base = SPR_MOTORWAY_LANES + to_underlying(axis) * MOTORWAY_LANES_PER_AXIS;
	const bool dead_low = IsMotorwayDeadEnd(tile, ends[0]);
	const bool dead_high = IsMotorwayDeadEnd(tile, ends[1]);
	if (dead_low || dead_high) {
		const SpriteID dead_base = base + 1 + static_cast<uint>(features.size());
		if (dead_low && dead_high) return dead_base + 2;
		if (dead_high) return features[0] ? dead_base + 3 : features[2] ? dead_base + 4 : dead_base + 1;
		return features[1] ? dead_base + 5 : features[3] ? dead_base + 6 : dead_base;
	}
	if (std::ranges::count(features, true) != 1) return base;
	return base + 1 + static_cast<uint>(std::ranges::find(features, true) - features.begin());
}

/** A sloped straight's lanes: narrowing to a bridge at one end, else plain, since a slope never meets an ordinary road. */
static SpriteID MotorwaySlopedLanesSprite(TileIndex tile, Axis axis, int slope)
{
	const std::array<DiagDirection, 2> ends = ArtEndsOf(axis);
	const bool low = MotorwayBridgeBeyond(tile, ends[0]);
	const bool high = MotorwayBridgeBeyond(tile, ends[1]);
	const SpriteID base = SPR_MOTORWAY_LANES + to_underlying(axis) * MOTORWAY_LANES_PER_AXIS + MOTORWAY_FLAT_LANES + slope * 3;
	if (low == high) return base;
	return base + (low ? 1 : 2);
}

/** The slot of a sloped band end feature after the plain band, or 0 for one that runs on plain: only a ramp's taper and a bridge's narrowing have pieces, since their rails break. */
static uint MotorwaySlopedFeatureSlot(MotorwayEndFeature feature)
{
	if (feature == MotorwayEndFeature::Taper) return 1;
	if (feature == MotorwayEndFeature::Bridge) return 2;
	return 0;
}

/** One long edge of a sloped straight: plain unless one end tapers beside a ramp or narrows to a bridge. */
static SpriteID MotorwaySlopedEdgeSprite(TileIndex tile, Axis axis, int slope, uint edge_index)
{
	const DiagDirection edge = ArtEdgesOf(axis)[edge_index];
	const MotorwayBand band = MotorwayJoinSide(tile) == edge ? MotorwayBand::Shoulder : MotorwayBandOf(tile, edge);
	const SpriteID band_base = SPR_MOTORWAY_SLOPED_EDGES + ((to_underlying(axis) * 2 + slope) * 2 + edge_index) * 2 * MOTORWAY_SLOPED_BAND_SLOTS + to_underlying(band) * MOTORWAY_SLOPED_BAND_SLOTS;
	if (MotorwayJoinSide(tile) == edge) return band_base;
	const std::array<DiagDirection, 2> ends = ArtEndsOf(axis);
	/* A slope draws no dead end, so its end counts as plain. */
	const auto feature_at = [&](DiagDirection end) {
		const MotorwayEndFeature feature = MotorwayEdgeEnd(tile, edge, end, band);
		return feature == MotorwayEndFeature::DeadEnd ? MotorwayEndFeature::None : feature;
	};
	const MotorwayEndFeature low = feature_at(ends[0]);
	const MotorwayEndFeature high = feature_at(ends[1]);
	if (low != MotorwayEndFeature::None && high != MotorwayEndFeature::None) return band_base;
	if (low != MotorwayEndFeature::None) return band_base + MotorwaySlopedFeatureSlot(low);
	const uint high_slot = MotorwaySlopedFeatureSlot(high);
	return high_slot == 0 ? band_base : band_base + 2 + high_slot;
}

static void DrawMotorwayBend(TileIndex tile, RoadBits bits)
{
	static constexpr std::array<uint8_t, 4> BEND_ORDER = {3, 6, 9, 12}; // NW|SW, SW|SE, NW|NE, SE|NE
	const auto [a, b] = MotorwayBendArms(bits);
	const SpriteID base = SPR_MOTORWAY_BENDS + static_cast<uint>(std::ranges::find(BEND_ORDER, bits.base()) - BEND_ORDER.begin()) * MOTORWAY_BEND_SLOTS;
	const uint arc = 1 + to_underlying(MotorwayArcEnd(tile, a, b)) * 2 + to_underlying(MotorwayArcEnd(tile, b, a));
	DrawGroundSprite(base, PAL_NONE);
	DrawGroundSprite(base + arc, PAL_NONE);
	DrawGroundSprite(base + 5 + to_underlying(MotorwayBendInside(tile, a, b)), PAL_NONE);
}

/** Whether motorway road tile @p tile has a shape the art draws, a straight or a bend, so DrawMotorwayTile draws it. */
bool DrawsMotorwayShape(TileIndex tile)
{
	return IsStraightMotorwayTile(tile) || IsMotorwayBend(MotorwayTileBits(tile));
}

/**
 * Draw a motorway tile on plain road or under a waypoint from motorway.grf over the bare ground, with the one-way arrows where
 * DrawsMotorwayArrow() puts them. The foundation is drawn already.
 * @param ti The tile, its slope the one above the foundation.
 * @param snow_or_desert Whether the ground is snow or desert.
 * @return False if the tile has no motorway shape the art draws, so the caller draws ordinary road.
 */
bool DrawMotorwayTile(const TileInfo *ti, bool snow_or_desert)
{
	const TileIndex tile = ti->tile;
	const RoadBits bits = MotorwayTileBits(tile);
	const bool straight = IsStraightMotorwayTile(tile);
	if (!DrawsMotorwayShape(tile)) return false;
	const SpriteID ground = snow_or_desert ? SPR_FLAT_SNOW_DESERT_TILE : SPR_FLAT_GRASS_TILE;
	DrawGroundSprite(ground + SlopeToSpriteOffset(ti->tileh), PAL_NONE);
	/* The lanes then cover what of it falls on them, under a gantry too. */
	DrawRoadCasts(ti, RoadCastPhase::Ground);
	DrawRoadCasts(ti, RoadCastPhase::Road);
	const MotorwayPeelSprites peel = MotorwayPeelSpritesAt(tile);
	if (peel.slip != 0) {
		DrawGroundSprite(peel.slip, PAL_NONE);
		DrawMotorwayPieceCasts(ti);
		return true;
	}
	if (!straight) {
		DrawMotorwayBend(tile, bits);
		DrawMotorwayPieceCasts(ti);
		return true;
	}

	const Axis axis = StraightMotorwayAxis(tile);
	const int slope = MotorwaySlopeIndex(ti->tileh, axis);
	if (slope < 0) {
		/* A joint's cut draws the straight's art up to its bend. */
		if (!IsMotorwayJoint(tile)) {
			DrawGroundSprite(MotorwayFlatLanesSprite(tile, axis), PAL_NONE);
			for (uint edge_index = 0; edge_index < 2; edge_index++) {
				const SpriteID edge = peel.edges[edge_index];
				DrawGroundSprite(edge != 0 ? edge : MotorwayFlatEdgeSprite(tile, axis, edge_index), PAL_NONE);
			}
		}
	} else {
		DrawGroundSprite(MotorwaySlopedLanesSprite(tile, axis, slope), PAL_NONE);
		for (uint edge_index = 0; edge_index < 2; edge_index++) DrawGroundSprite(MotorwaySlopedEdgeSprite(tile, axis, slope, edge_index), PAL_NONE);
	}
	/* A joint's bend lies over the straight it turns out of. */
	DrawMotorwayPieceCasts(ti);

	const DisallowedRoadDirections drd = MotorwayTileDirections(tile);
	if (drd.None() || !DrawsMotorwayArrow(tile, axis)) return true;
	if (slope < 0) {
		DrawGroundSpriteAt(MotorwayArrowSprite(axis, drd, false), PAL_NONE, 8, 8, 0);
	} else {
		DrawGroundSpriteAt(MotorwaySlopedArrowSprite(axis, slope == 0, drd, false), PAL_NONE, 8, 8, TILE_HEIGHT / 2);
	}
	return true;
}

/** The long peel piece ordinary road tile @p tile draws as a slip of a motorway, else 0. */
static SpriteID MotorwayPeelRoadSprite(TileIndex tile)
{
	if (!IsFlatGround(tile) || !IsNormalRoadTile(tile)) return 0;
	/* A peel's straights are one-way and its bend meets the ramp, which rules out most town roads before the scan. */
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (bits.Count() != 2) return 0;
	if (IsStraightRoad(bits)) {
		if (GetDisallowedRoadDirections(tile).None()) return 0;
	} else {
		const auto [a, b] = MotorwayBendArms(bits);
		if (!IsMotorwayRampTile(StepTile(tile, a, 1)) && !IsMotorwayRampTile(StepTile(tile, b, 1))) return 0;
	}
	if (!IsPeelSlipRoad(tile, false)) return 0;
	return MotorwayPeelSpritesAt(tile).slip;
}

/** Whether ordinary road tile @p tile draws as a slip's long peel piece in place of its own look. */
bool DrawsMotorwayPeelRoad(TileIndex tile)
{
	return MotorwayPeelRoadSprite(tile) != 0;
}

/**
 * Draw an ordinary road tile of a slip that peels off or into a motorway as its long peel piece over grass.
 * The road's own look no longer shows.
 * @param ti The tile, flat.
 * @param snow_or_desert Whether the ground is snow or desert.
 * @return False if no peel draws on the tile, so the caller draws the road.
 */
bool DrawMotorwayPeelRoad(const TileInfo *ti, bool snow_or_desert)
{
	if (ti->tileh != SLOPE_FLAT) return false;
	const SpriteID slip = MotorwayPeelRoadSprite(ti->tile);
	if (slip == 0) return false;
	DrawGroundSprite(snow_or_desert ? SPR_FLAT_SNOW_DESERT_TILE : SPR_FLAT_GRASS_TILE, PAL_NONE);
	DrawRoadCasts(ti, RoadCastPhase::Ground);
	DrawRoadCasts(ti, RoadCastPhase::Road);
	DrawGroundSprite(slip, PAL_NONE);
	return true;
}

/**
 * Draw a waypoint's sign gantry over its motorway tile in three parts, each in its own box: the back post behind the
 * lanes, the beam above them and the front post in front, so vehicles pass between the posts and under the beam.
 * @param ti The waypoint tile, flat.
 */
void DrawMotorwayGantry(const TileInfo *ti)
{
	const DiagDirection flow = LaneMotorwayFlow(ti->tile);
	if (flow == DiagDirection::Invalid) return;
	const bool along_x = DiagDirToAxis(flow) == Axis::X;
	/* Each part's box as its corner then its size, along, across and up. The beam is lifted clear of any vehicle. */
	static constexpr std::array<std::array<int8_t, 6>, 3> parts = {{
		{7, 0, 0, 2, 1, 22},
		{7, 0, 17, 2, 16, 5},
		{7, 15, 0, 2, 1, 22},
	}};
	const bool transparent = IsTransparencySet(TransparencyOption::Buildings);
	const SpriteID first = SPR_MOTORWAY_GANTRIES + to_underlying(flow) * 3;
	for (uint part = 0; part < parts.size(); part++) {
		const auto &[along, across, z, along_size, across_size, height] = parts[part];
		const Coord3D<int8_t> origin = along_x ? Coord3D<int8_t>{along, across, z} : Coord3D<int8_t>{across, along, z};
		const Coord3D<uint8_t> extent = along_x ? Coord3D<uint8_t>(along_size, across_size, height) : Coord3D<uint8_t>(across_size, along_size, height);
		const Coord3D<int8_t> offset{static_cast<int8_t>(-origin.x), static_cast<int8_t>(-origin.y), static_cast<int8_t>(-origin.z)};
		AddSortableSpriteToDraw(first + part, PAL_NONE, ti->x, ti->y, ti->z, {origin, extent, offset}, transparent);
	}
}

/**
 * Why a road waypoint cannot stand on a motorway tile, since only a straight flat one carries its gantry.
 * @param tile A tile with motorway on it.
 * @return The error, or INVALID_STRING_ID if the waypoint fits or stands there already.
 */
StringID MotorwayWaypointError(TileIndex tile)
{
	if (IsMotorwayWaypointTile(tile)) return INVALID_STRING_ID;
	if (IsDiagonalMotorwayTile(tile)) return STR_ERROR_MOTORWAY_DIAGONAL_GANTRY;
	if (StraightMotorwayFlow(tile) == DiagDirection::Invalid || GetTileSlope(tile) != SLOPE_FLAT) return STR_ERROR_MOTORWAY_WAYPOINT_STRAIGHT;
	return INVALID_STRING_ID;
}

/**
 * Motorway.grf's one-way arrows for a level motorway tile along an axis: one sprite with an arrow in each lane, drawn at the tile's middle.
 * @param axis The road's axis.
 * @param drd The one-way bits.
 * @param on_deck Whether they lie on a bridge head's deck, whose lanes are narrower than the road's.
 * @return The sprite.
 */
SpriteID MotorwayArrowSprite(Axis axis, DisallowedRoadDirections drd, bool on_deck)
{
	dbg_assert(drd == DRD_SOUTHBOUND || drd == DRD_NORTHBOUND);
	return SPR_MOTORWAY_ARROWS + (on_deck ? 12 : 0) + to_underlying(axis) * 6 + drd.base() - 1;
}

/**
 * Motorway.grf's one-way arrows for a motorway that climbs a slope or a bridge head's ramp along an axis. Each lane has an arrow like the level ones,
 * drawn at the tile's middle half way up.
 * @param axis The road's axis.
 * @param north_raised Whether the slope rises to the north end: north-east along X, north-west along Y.
 * @param drd The one-way bits.
 * @param on_deck Whether they lie on a bridge head's ramp, whose lanes are narrower than the road's.
 * @return The sprite.
 */
SpriteID MotorwaySlopedArrowSprite(Axis axis, bool north_raised, DisallowedRoadDirections drd, bool on_deck)
{
	dbg_assert(drd == DRD_SOUTHBOUND || drd == DRD_NORTHBOUND);
	return SPR_MOTORWAY_ARROWS + (on_deck ? 12 : 0) + to_underlying(axis) * 6 + (north_raised ? 2 : 4) + drd.base() - 1;
}

/**
 * The arrows a motorway drag's outline shows on a tile it would lay along an axis: the ones the built tile will draw, on the foundation it will
 * stand on.
 * @param tileh The tile's slope.
 * @param axis The road's axis.
 * @param drd The one-way bits.
 * @param[out] z The arrows' height above the tile's lowest corner, half way up a slope.
 * @return The sprite.
 */
SpriteID MotorwayPlannedArrowSprite(Slope tileh, Axis axis, DisallowedRoadDirections drd, int &z)
{
	Slope ground = tileh;
	z = ApplyPixelFoundationToSlope(GetRoadFoundation(tileh, AxisToRoadBits(axis)), ground);
	const int slope = MotorwaySlopeIndex(ground, axis);
	if (slope < 0) return MotorwayArrowSprite(axis, drd, false);
	z += TILE_HEIGHT / 2;
	return MotorwaySlopedArrowSprite(axis, slope == 0, drd, false);
}

/**
 * The piece a motorway bridge draws in place of the road type's deck.
 * @param offset The road bridge sprite offset: 0 and 1 a level deck along Y then X, 2 to 5 a head's ramp by its direction.
 * @return The sprite.
 */
SpriteID MotorwayBridgeSprite(uint offset)
{
	if (offset >= 2) return SPR_MOTORWAY_BRIDGE_RAMPS + (offset - 2);
	return SPR_MOTORWAY_BRIDGE_DECKS + (offset == 1 ? 0 : 1);
}

/**
 * Lay one motorway side along a drag, with a bend, merge or split where it starts or ends on another side, or take motorway up.
 * @param flags Operation to perform.
 * @param end_tile The last tile of the drag.
 * @param start_tile The first tile of the drag.
 * @param rt The motorway road type.
 * @param dir The direction of the drag, which a one-tile drag needs.
 * @param remove Whether to take motorway up instead.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildMotorway(DoCommandFlags flags, TileIndex end_tile, TileIndex start_tile, RoadType rt, DiagDirection dir, bool remove)
{
	if (start_tile >= Map::Size() || end_tile >= Map::Size()) return CMD_ERROR;
	if (!ValParamRoadType(rt) || !IsMotorwayRoadType(rt) || !IsValidDiagDirection(dir)) return CMD_ERROR;

	/* A nested Do with Execute skips the test pass, and a half-built drag would stay, so test the whole drag first. */
	if (flags.Test(DoCommandFlag::Execute)) {
		SetTownRatingTestMode(true);
		CommandCost test = CmdBuildMotorway(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), end_tile, start_tile, rt, dir, remove);
		SetTownRatingTestMode(false);
		if (test.Failed()) return test;
	}

	const MotorwayPlan plan = PlanMotorway(start_tile, end_tile, dir, remove);
	if (plan.error != INVALID_STRING_ID) return CommandCost(plan.error);

	AutoRestoreBackup building(_motorway_command, true);
	CommandCost cost(ExpensesType::Construction);
	bool any = false;
	for (const MotorwayTile &step : plan.tiles) {
		const bool one_way = step.flow != DiagDirection::Invalid && IsStraightRoad(step.bits);
		const DisallowedRoadDirections drd = one_way ? MotorwayDisallowedDirections(step.flow) : DRD_NONE;
		CommandCost ret;
		switch (step.step) {
			case MotorwayStep::Keep: continue;
			case MotorwayStep::Build: ret = Command<Commands::BuildRoad>::Do(flags, step.tile, step.bits, rt, drd, TownID::Invalid(), BuildRoadFlags::None); break;
			case MotorwayStep::Reshape: ret = ReshapeMotorwayTile(step.tile, flags, step.bits, drd); break;
			case MotorwayStep::Remove: ret = RemoveMotorwayTile(step.tile, flags); break;
		}
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());
		any = true;
	}
	if (!any) return CommandCost(STR_ERROR_ALREADY_BUILT);
	return cost;
}

/**
 * The way traffic runs through a bridge laid from one head to the other. It runs as through the bridge already there,
 * else as on the motorway either end, else the way it was laid.
 * @param start The head it was laid from.
 * @param end The far head.
 * @param dir The direction from start to end.
 * @return The flow.
 */
static DiagDirection MotorwayCrossingFlow(TileIndex start, TileIndex end, DiagDirection dir)
{
	for (const DiagDirection flow : {MotorwayTunnelBridgeFlow(start), AdjoiningMotorwayFlow(start, ReverseDiagDir(dir)), AdjoiningMotorwayFlow(end, dir)}) {
		if (flow != DiagDirection::Invalid && DiagDirToAxis(flow) == DiagDirToAxis(dir)) return flow;
	}
	return dir;
}

/** The way traffic moves along the axis on motorway joining a bridge or tunnel head from beyond, a bend or ramp included. */
static DiagDirection MotorwayMotionBeyond(TileIndex head, DiagDirection outward)
{
	if (!ConnectsMotorway(head, outward)) return DiagDirection::Invalid;
	return MotorwayMotion(StepTile(head, outward, 1), DiagDirToAxis(outward));
}

/** Why a bridge or tunnel cannot link the motorway beyond its two ends: where that motorway runs opposite ways. */
static StringID MotorwayCrossingFlowsError(TileIndex start, TileIndex end, DiagDirection dir)
{
	const DiagDirection flow_start = MotorwayMotionBeyond(start, ReverseDiagDir(dir));
	const DiagDirection flow_end = MotorwayMotionBeyond(end, dir);
	if (flow_start == DiagDirection::Invalid || flow_end == DiagDirection::Invalid || flow_start == flow_end) return INVALID_STRING_ID;
	return STR_ERROR_MOTORWAY_FLOWS_MEET;
}

/**
 * Why a motorway bridge head or tunnel mouth cannot stand where a ramp, merge, split, bend or road end lies too close beyond it.
 * @param head The head tile.
 * @param outward The direction from the head away from the span.
 * @return The error, or INVALID_STRING_ID.
 */
static StringID MotorwayHeadClearanceError(TileIndex head, DiagDirection outward)
{
	const RoadBits straight = AxisToRoadBits(DiagDirToAxis(outward));
	TileIndex last = head;
	for (int k = 1; k <= MOTORWAY_HEAD_CLEARANCE + 1; k++) {
		const TileIndex tile = StepTile(head, outward, k);
		if (tile == INVALID_TILE) break;
		if (!IsMotorwayRoadTile(tile)) return MeetsOrdinaryRoad(last, outward) ? STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE : INVALID_STRING_ID;
		if (k > MOTORWAY_HEAD_CLEARANCE || !IsNormalRoadTile(tile)) break;
		const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
		if (!bits.Any(DiagDirToRoadBits(ReverseDiagDir(outward)))) break;
		/* A straight's end at a diagonal side's piece is a bend. */
		if (bits != straight || MeetsDiagonalMotorway(tile, outward)) return STR_ERROR_MOTORWAY_HEAD_TOO_CLOSE;
		last = tile;
	}
	return INVALID_STRING_ID;
}

/**
 * Why a motorway tunnel cannot be dug: a mouth would open onto ordinary road, join motorway running opposite ways, or
 * stand too close to a ramp, merge, split, bend or road end.
 * @param start The mouth it is dug from.
 * @param end The far mouth.
 * @param dir The direction from start to end.
 * @return The error, or INVALID_STRING_ID.
 */
StringID MotorwayTunnelError(TileIndex start, TileIndex end, DiagDirection dir)
{
	if (MeetsDiagonalMotorway(start, ReverseDiagDir(dir)) || MeetsDiagonalMotorway(end, dir)) return STR_ERROR_MOTORWAY_DIAGONAL_TUNNEL;
	if (MeetsOrdinaryRoad(start, ReverseDiagDir(dir)) || MeetsOrdinaryRoad(end, dir)) return STR_ERROR_MOTORWAY_TUNNEL_ROAD;
	const StringID flows_error = MotorwayCrossingFlowsError(start, end, dir);
	if (flows_error != INVALID_STRING_ID) return flows_error;
	for (const auto &[mouth, outward] : {std::pair{start, ReverseDiagDir(dir)}, std::pair{end, dir}}) {
		const StringID error = MotorwayHeadClearanceError(mouth, outward);
		if (error != INVALID_STRING_ID) return error;
	}
	return INVALID_STRING_ID;
}

/**
 * Build a motorway bridge for one side, one-way, continuing the motorway at either end.
 * @param flags Operation to perform.
 * @param tile_end The far end of the bridge.
 * @param tile_start The start of the bridge.
 * @param bridge_type The bridge type.
 * @param rt The motorway road type.
 * @param build_flags The bridge build flags.
 * @return The cost of the bridge or an error.
 */
CommandCost BuildMotorwayBridge(DoCommandFlags flags, TileIndex tile_end, TileIndex tile_start, BridgeType bridge_type, RoadType rt, BuildBridgeFlags build_flags)
{
	const DiagDirection dir = DiagdirBetweenTiles(tile_start, tile_end);
	if (dir == DiagDirection::Invalid) return CommandCost(tile_start == tile_end ? STR_ERROR_CAN_T_START_AND_END_ON : STR_ERROR_START_AND_END_MUST_BE_IN);
	if (MeetsDiagonalMotorway(tile_start, ReverseDiagDir(dir)) || MeetsDiagonalMotorway(tile_end, dir)) return CommandCost(STR_ERROR_MOTORWAY_DIAGONAL_BRIDGE);
	const DiagDirection flow = MotorwayCrossingFlow(tile_start, tile_end, dir);
	const StringID flows_error = MotorwayCrossingFlowsError(tile_start, tile_end, dir);
	if (flows_error != INVALID_STRING_ID) return CommandCost(flows_error);
	for (const auto &[head, outward] : {std::pair{tile_start, ReverseDiagDir(dir)}, std::pair{tile_end, dir}}) {
		/* A bridge head built on road keeps the road's bits, which would join other road to the motorway. */
		if (IsNormalRoadTile(head) && StraightMotorwayFlow(head) != flow) return CommandCost(STR_ERROR_MOTORWAY_ROAD_IN_THE_WAY);
		const StringID error = MotorwayHeadClearanceError(head, outward);
		if (error != INVALID_STRING_ID) return CommandCost(error);
	}

	AutoRestoreBackup building(_motorway_command, true);
	CommandCost cost = Command<Commands::BuildBridge>::Do(flags, tile_end, tile_start, TransportType::Road, bridge_type, rt, build_flags);
	if (cost.Failed() || !flags.Test(DoCommandFlag::Execute)) return cost;
	const RoadBits axial = AxisToRoadBits(DiagDirToAxis(dir));
	if (GetCustomBridgeHeadRoadBits(tile_start, RoadTramType::Road) != axial || GetCustomBridgeHeadRoadBits(tile_end, RoadTramType::Road) != axial) return cost;
	for (const TileIndex head : {tile_start, tile_end}) {
		SetBridgeDisallowedRoadDirections(head, MotorwayDisallowedDirections(flow));
		MarkTileDirtyByTile(head);
		UpdateRoadCachedOneWayStatesAroundTile(head);
	}
	return cost;
}

/**
 * Clear a motorway tile on plain road as a one-tile remove drag does, so a merge or split it fed runs straight on again.
 * @param tile The tile.
 * @param flags Operation to perform.
 * @return The cost or an error.
 */
CommandCost ClearMotorwayTile(TileIndex tile, DoCommandFlags flags)
{
	const Axis axis = GetRoadBits(tile, RoadTramType::Road).Any(ROAD_X) ? Axis::X : Axis::Y;
	return CmdBuildMotorway(flags, tile, tile, GetRoadTypeRoad(tile), AxisToDiagDir(axis), true);
}

static void MarkMotorwayPreviewDirty()
{
	for (const MotorwayTile &t : _motorway_preview.tiles) MarkTileDirtyByTile(t.tile, VMDF_NOT_MAP_MODE);
}

/**
 * Show a motorway drag's outline on this client, the drawing only.
 * @param plan The planned tiles.
 * @param ok Whether the command would succeed.
 * @param remove Whether the drag takes motorway up.
 */
void SetMotorwayPreview(MotorwayPlan &&plan, bool ok, bool remove)
{
	MarkMotorwayPreviewDirty();
	_motorway_preview.tiles = std::move(plan.tiles);
	std::ranges::sort(_motorway_preview.tiles, {}, &MotorwayTile::tile);
	_motorway_preview.ok = ok;
	_motorway_preview.remove = remove;
	MarkMotorwayPreviewDirty();
}

void ClearMotorwayPreview()
{
	MarkMotorwayPreviewDirty();
	_motorway_preview.tiles.clear();
}

bool IsMotorwayPreviewActive()
{
	return !_motorway_preview.tiles.empty();
}

/**
 * Find a tile in the motorway drag outline.
 * @param tile The tile being drawn.
 * @param[out] red Whether the outline draws red, for an error or a removal.
 * @return The tile's plan, or nullptr if the outline leaves it out.
 */
const MotorwayTile *FindMotorwayPreviewTile(TileIndex tile, bool *red)
{
	const auto it = std::ranges::lower_bound(_motorway_preview.tiles, tile, {}, &MotorwayTile::tile);
	if (it == _motorway_preview.tiles.end() || it->tile != tile) return nullptr;
	*red = !_motorway_preview.ok || _motorway_preview.remove;
	return &*it;
}
