/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_stair.cpp The staircase walk the road runs census counts and town growth refuses. */

#include "stdafx.h"
#include "road_stair.h"
#include "direction_func.h"
#include "map_func.h"
#include "road_func.h"
#include "road_map.h"
#include "station_map.h"
#include "town.h"
#include "tile_map.h"
#include "track_func.h"
#include "tunnelbridge_map.h"

#include <algorithm>

#include "safeguards.h"

/** The road bits a road vehicle drives on @p tile, or none. A stop, crossing or bridge head counts as straight. */
RoadBits RoadRunBits(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::Road:
			if (!HasTileRoadType(tile, RoadTramType::Road)) return ROAD_NONE;
			if (IsNormalRoadTile(tile)) return GetRoadBits(tile, RoadTramType::Road);
			if (IsLevelCrossingTile(tile)) return AxisToRoadBits(GetCrossingRoadAxis(tile));
			return ROAD_NONE;
		case TileType::Station:
			if (!IsDriveThroughStopTile(tile) || !HasTileRoadType(tile, RoadTramType::Road)) return ROAD_NONE;
			return AxisToRoadBits(GetDriveThroughStopAxis(tile));
		case TileType::TunnelBridge:
			if (GetTunnelBridgeTransportType(tile) != TransportType::Road || !HasTileRoadType(tile, RoadTramType::Road)) return ROAD_NONE;
			if (IsRoadCustomBridgeHeadTile(tile)) return GetCustomBridgeHeadRoadBits(tile, RoadTramType::Road);
			return AxisToRoadBits(DiagDirToAxis(GetTunnelBridgeDirection(tile)));
		default:
			return ROAD_NONE;
	}
}

/** The next tile a vehicle reaches from @p tile toward @p dir, across a bridge or tunnel, or INVALID_TILE off the map. */
TileIndex RoadRunStep(TileIndex tile, DiagDirection dir)
{
	if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir) return GetOtherTunnelBridgeEnd(tile);
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	const TileIndex next = TileAddWrap(tile, diff.x, diff.y);
	if (next == INVALID_TILE || IsTileType(next, TileType::Void)) return INVALID_TILE;
	return next;
}

/**
 * The bits @p planned holds for @p tile, read in place of the map on a plain road tile or a tile with no road yet. A piece
 * tile, bridge head or stop reads as it is, since a town step adds no road bits there.
 */
static const PlannedRoadBits *PlanOn(TileIndex tile, std::span<const PlannedRoadBits> planned)
{
	const auto plan = std::ranges::find(planned, tile, &PlannedRoadBits::tile);
	if (plan == planned.end()) return nullptr;
	const bool reads_map = IsNormalRoadTile(tile) ? HasRoadHalfPieces(tile) : MayHaveRoad(tile);
	return reads_map ? nullptr : &*plan;
}

/** The road bits a vehicle drives straight along X or Y on @p tile. A piece tile gives only a mixed tile's straight, since its pieces run diagonally (DESIGN.md Diagonal roads). */
static RoadBits RoadStraightRunBits(TileIndex tile)
{
	if (IsRoadHalfPieceTile(tile)) return GetRoadHalfPieceStraight(tile);
	return RoadRunBits(tile);
}

/** Whether a road runs straight along @p axis across @p tile once @p planned is laid. */
bool RoadRunsAlong(TileIndex tile, Axis axis, std::span<const PlannedRoadBits> planned)
{
	if (tile == INVALID_TILE) return false;
	const PlannedRoadBits *plan = PlanOn(tile, planned);
	const RoadBits straight = plan != nullptr ? plan->bits : RoadStraightRunBits(tile);
	return straight.All(AxisToRoadBits(axis));
}

static bool IsCornerBits(RoadBits bits)
{
	return bits.Count() == 2 && bits != ROAD_X && bits != ROAD_Y;
}

/**
 * The stock corners on @p tile once @p planned is laid, each as its road bits, ROAD_NONE past the last: a plain corner, a
 * lone piece, or each piece of a lone pair, which draw and drive as stock corners.
 */
std::array<RoadBits, 2> RoadCornersOf(TileIndex tile, std::span<const PlannedRoadBits> planned)
{
	if (const PlannedRoadBits *plan = PlanOn(tile, planned); plan != nullptr) return {IsCornerBits(plan->bits) ? plan->bits : ROAD_NONE, ROAD_NONE};
	if (!IsNormalRoadTile(tile)) return {};
	const RoadBits bits = RoadRunBits(tile);
	if (!HasRoadHalfPieces(tile)) return {IsCornerBits(bits) ? bits : ROAD_NONE, ROAD_NONE};
	const TrackBits pieces = GetRoadHalfPieces(tile);
	if (IsLoneRoadHalfPiecePairTile(tile)) {
		return {RoadHalfPiecesToRoadBits(TrackToTrackBits(FindFirstTrack(pieces))), RoadHalfPiecesToRoadBits(KillFirstBit(pieces))};
	}
	/* A lone piece beside a straight is a stock T, no corner. */
	if (IsLoneRoadHalfPieceTile(tile) && !IsRoadHalfPieceMixedTile(tile)) return {bits, ROAD_NONE};
	return {};
}

std::array<DiagDirection, 2> CornerArms(RoadBits bits)
{
	std::array<DiagDirection, 2> arms{};
	size_t n = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (bits.Any(DiagDirToRoadBits(dir))) arms[n++] = dir;
	}
	return arms;
}

/** The corners within STAIR_REACH tiles along either arm of the corner @p corner on @p tile, once @p planned is laid. */
CornerPartners FindCornerPartners(TileIndex tile, RoadBits corner, std::span<const PlannedRoadBits> planned)
{
	CornerPartners partners;
	const std::array<DiagDirection, 2> arms = CornerArms(corner);
	for (size_t i = 0; i < 2; i++) {
		const DiagDirection arm = arms[i];
		const DiagDirection other = arms[1 - i];
		const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(arm));
		TileIndex next = RoadRunStep(tile, arm);
		for (uint step = 0; step < STAIR_REACH && next != INVALID_TILE; step++) {
			const std::array<RoadBits, 2> corners = RoadCornersOf(next, planned);
			const auto meets = std::ranges::find_if(corners, [back](RoadBits c) { return c.Any(back); });
			if (meets != corners.end()) {
				RoadBits turn = *meets;
				turn.Reset(back);
				if (turn == DiagDirToRoadBits(ReverseDiagDir(other))) partners.zigzag[i] = next;
				if (turn == DiagDirToRoadBits(other)) partners.loop = true;
				break;
			}
			if (!RoadRunsAlong(next, DiagDirToAxis(arm), planned)) break;
			next = RoadRunStep(next, arm);
		}
	}
	return partners;
}

/**
 * The staircases @p planned adds when laid, as the road runs census walks them (DESIGN.md Diagonal roads, step 6): pairs on
 * a planned tile, or on a corner whose walk crosses one, that the map without the plan lacks.
 */
std::vector<StairPair> NewStairs(std::span<const PlannedRoadBits> planned)
{
	std::vector<TileIndex> corners;
	for (const PlannedRoadBits &plan : planned) {
		corners.push_back(plan.tile);
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			TileIndex next = RoadRunStep(plan.tile, dir);
			for (uint step = 0; step < STAIR_REACH && next != INVALID_TILE; step++) {
				if (RoadCornersOf(next, planned)[0] != ROAD_NONE) {
					corners.push_back(next);
					break;
				}
				if (!RoadRunsAlong(next, DiagDirToAxis(dir), planned)) break;
				next = RoadRunStep(next, dir);
			}
		}
	}
	std::ranges::sort(corners);
	corners.erase(std::ranges::unique(corners).begin(), corners.end());
	std::vector<StairPair> stairs;
	for (TileIndex tile : corners) {
		const std::array<RoadBits, 2> before = RoadCornersOf(tile);
		for (RoadBits corner : RoadCornersOf(tile, planned)) {
			if (corner == ROAD_NONE) break;
			const CornerPartners now = FindCornerPartners(tile, corner, planned);
			const CornerPartners was = std::ranges::find(before, corner) != before.end() ? FindCornerPartners(tile, corner) : CornerPartners{};
			for (size_t i = 0; i < now.zigzag.size(); i++) {
				if (now.zigzag[i] != INVALID_TILE && now.zigzag[i] != was.zigzag[i]) stairs.push_back({tile, now.zigzag[i]});
			}
		}
	}
	return stairs;
}

/** Whether @p tile carries a town's main road, as the road runs census classes it. */
bool IsTownMainRoadTile(TileIndex tile)
{
	return MayHaveRoad(tile) && GetRoadOwner(tile, RoadTramType::Road) == OWNER_TOWN && GetRoadTypeRoad(tile) == GetTownMainRoadType();
}
