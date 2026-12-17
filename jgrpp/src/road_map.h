/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_map.h Map accessors for roads. */

#ifndef ROAD_MAP_H
#define ROAD_MAP_H

#include "track_func.h"
#include "depot_type.h"
#include "rail_type.h"
#include "road_func.h"
#include "tile_map.h"

#include <array>
#include <optional>
#include <vector>


/** The different types of road tiles. */
enum class RoadTileType : uint8_t {
	Normal   = 0, ///< Normal road
	Crossing = 1, ///< Level crossing
	Depot    = 2, ///< Depot (one entrance)
};

/**
 * Test whether a tile can have road/tram types.
 * @param t Tile to query.
 * @return true if tile can be queried about road/tram types.
 */
inline bool MayHaveRoad(TileIndex t)
{
	switch (GetTileType(t)) {
		case TileType::Road:
			return true;

		case TileType::Station: {
			return GB(_me[t].m6, 3, 4) == 2 || GB(_me[t].m6, 3, 4) == 3 || GB(_me[t].m6, 3, 4) == 8; // IsAnyRoadStop
		}

		case TileType::TunnelBridge:
			return GB(_m[t].m5, 2, 2) == 1;

		default:
			return false;
	}
}

/**
 * Test whether a tile type can have road/tram types.
 * @param type Tile type.
 * @return true if tile type can have road/tram types.
 */
inline bool MayTileTypeHaveRoad(TileType type)
{
	switch (type) {
		case TileType::Road:
		case TileType::Station:
		case TileType::TunnelBridge:
			return true;

		default:
			return false;
	}
}

/**
 * Get the type of the road tile.
 * @param t Tile to query.
 * @pre IsTileType(t, TileType::Road)
 * @return The road tile type.
 */
[[debug_inline]] inline static RoadTileType GetRoadTileType(TileIndex t)
{
	dbg_assert_tile(IsTileType(t, TileType::Road), t);
	return static_cast<RoadTileType>(GB(_m[t].m5, 6, 2));
}

/**
 * Return whether a tile is a normal road.
 * @param t Tile to query.
 * @pre IsTileType(t, TileType::Road)
 * @return True if normal road.
 */
[[debug_inline]] inline static bool IsNormalRoad(TileIndex t)
{
	return GetRoadTileType(t) == RoadTileType::Normal;
}

/**
 * Return whether a tile is a normal road tile.
 * @param t Tile to query.
 * @return True if normal road tile.
 */
[[debug_inline]] inline static bool IsNormalRoadTile(TileIndex t)
{
	return IsTileType(t, TileType::Road) && IsNormalRoad(t);
}

/**
 * Return whether a tile is a level crossing.
 * @param t Tile to query.
 * @pre IsTileType(t, TileType::Road)
 * @return True if level crossing.
 */
inline bool IsLevelCrossing(TileIndex t)
{
	return GetRoadTileType(t) == RoadTileType::Crossing;
}

/**
 * Return whether a tile is a level crossing tile.
 * @param t Tile to query.
 * @return True if level crossing tile.
 */
inline bool IsLevelCrossingTile(TileIndex t)
{
	return IsTileType(t, TileType::Road) && IsLevelCrossing(t);
}

/**
 * Return whether a tile is a road depot.
 * @param t Tile to query.
 * @pre IsTileType(t, TileType::Road)
 * @return True if road depot.
 */
[[debug_inline]] inline static bool IsRoadDepot(TileIndex t)
{
	return GetRoadTileType(t) == RoadTileType::Depot;
}

/**
 * Return whether a tile is a road depot tile.
 * @param t Tile to query.
 * @return True if road depot tile.
 */
[[debug_inline]] inline static bool IsRoadDepotTile(TileIndex t)
{
	return IsTileType(t, TileType::Road) && IsRoadDepot(t);
}

/**
 * Get the present road bits for a specific road type.
 * @param t  The tile to query.
 * @param rtt Road type.
 * @pre IsNormalRoad(t)
 * @return The present road bits for the road type.
 */
inline RoadBits GetRoadBits(TileIndex t, RoadTramType rtt)
{
	dbg_assert_tile(IsNormalRoad(t), t);
	if (rtt == RoadTramType::Tram) return (RoadBits)GB(_m[t].m3, 0, 4);
	return (RoadBits)GB(_m[t].m5, 0, 4);
}

/**
 * Get all set RoadBits on the given tile
 *
 * @param tile The tile from which we want to get the RoadBits
 * @return all set RoadBits of the tile
 */
inline RoadBits GetAllRoadBits(TileIndex tile)
{
	return GetRoadBits(tile, RoadTramType::Road) | GetRoadBits(tile, RoadTramType::Tram);
}

/**
 * Set the present road bits for a specific road type.
 * @param t  The tile to change.
 * @param r  The new road bits.
 * @param rtt Road type.
 * @pre IsNormalRoad(t)
 */
inline void SetRoadBits(TileIndex t, RoadBits r, RoadTramType rtt)
{
	assert_tile(IsNormalRoad(t), t); // XXX incomplete
	if (_walk_zone_marking && GetRoadBits(t, rtt) != r) MarkWalkTile(t);
	if (rtt == RoadTramType::Tram) {
		SB(_m[t].m3, 0, 4, r.base());
	} else {
		SB(_m[t].m5, 0, 4, r.base());
	}
}

/**
 * The half-tile road pieces of a normal road tile (DESIGN.md Diagonal roads): one of the four corner tracks, or a
 * parallel pair, held in m8 bits 0..3. A tile without them is an ordinary road tile.
 * @param t The tile to query.
 * @return Some of TRACK_BIT_UPPER, TRACK_BIT_LOWER, TRACK_BIT_LEFT and TRACK_BIT_RIGHT, or TRACK_BIT_NONE.
 * @pre IsNormalRoad(t)
 */
inline TrackBits GetRoadHalfPieces(TileIndex t)
{
	dbg_assert_tile(IsNormalRoad(t), t);
	return static_cast<TrackBits>(GB(_me[t].m8, 0, 4) << TRACK_UPPER);
}

/**
 * Whether a normal road tile carries half-tile road pieces.
 * @param t The tile to query.
 * @pre IsNormalRoad(t)
 */
inline bool HasRoadHalfPieces(TileIndex t)
{
	return GetRoadHalfPieces(t) != TRACK_BIT_NONE;
}

/**
 * Whether a road tile of any kind carries half-tile road pieces.
 * @param t The tile to query.
 */
inline bool IsRoadHalfPieceTile(TileIndex t)
{
	return IsNormalRoadTile(t) && HasRoadHalfPieces(t);
}

/**
 * The halo of half-tile road pieces, one bit a tile: set where a tile within one tile may hold pieces, so a clear bit
 * means no diagonal road scene reaches the tile. Only drawing reads it, it is never saved and errs toward set.
 */
extern std::vector<uint64_t> _half_piece_halo;

void MarkHalfPieceHalo(TileIndex t);
void ResetHalfPieceHalo();
void RebuildHalfPieceHalo();

/** Whether tile @p t lies in the halo of half-tile road pieces, so a diagonal road scene may reach it. */
inline bool InHalfPieceHalo(TileIndex t)
{
	return HasBit(_half_piece_halo[t.base() / 64], t.base() % 64);
}

/**
 * Set the half-tile road pieces of a normal road tile.
 * @param t The tile to change.
 * @param pieces Some of TRACK_BIT_UPPER, TRACK_BIT_LOWER, TRACK_BIT_LEFT and TRACK_BIT_RIGHT.
 * @pre IsNormalRoad(t)
 */
inline void SetRoadHalfPieces(TileIndex t, TrackBits pieces)
{
	assert_tile(IsNormalRoad(t), t);
	assert((pieces & ~TRACK_BIT_HORZ & ~TRACK_BIT_VERT) == TRACK_BIT_NONE);
	if (_walk_zone_marking && GetRoadHalfPieces(t) != pieces) MarkWalkTile(t);
	if (pieces != TRACK_BIT_NONE) MarkHalfPieceHalo(t);
	SB(_me[t].m8, 0, 4, pieces >> TRACK_UPPER);
}

/**
 * The road bits a set of half-tile road pieces stands for: each piece meets the two edges of its corner.
 * @param pieces Some of the four corner tracks.
 * @return The union of each piece's corner road bits.
 */
inline RoadBits RoadHalfPiecesToRoadBits(TrackBits pieces)
{
	RoadBits bits = ROAD_NONE;
	if (HasBit(pieces, TRACK_UPPER)) bits |= ROAD_N;
	if (HasBit(pieces, TRACK_LOWER)) bits |= ROAD_S;
	if (HasBit(pieces, TRACK_LEFT)) bits |= ROAD_W;
	if (HasBit(pieces, TRACK_RIGHT)) bits |= ROAD_E;
	return bits;
}

/**
 * The half-tile road pieces that meet any of some road bits' edges, so removing one bit of a piece takes the whole piece.
 * @param bits The road bits.
 * @return Each corner track one of whose two edges is in @p bits.
 */
inline TrackBits RoadHalfPiecesMeeting(RoadBits bits)
{
	TrackBits pieces = TRACK_BIT_NONE;
	if (bits.Any(ROAD_N)) pieces |= TRACK_BIT_UPPER;
	if (bits.Any(ROAD_S)) pieces |= TRACK_BIT_LOWER;
	if (bits.Any(ROAD_W)) pieces |= TRACK_BIT_LEFT;
	if (bits.Any(ROAD_E)) pieces |= TRACK_BIT_RIGHT;
	return pieces;
}

/**
 * Whether a tile carries a parallel pair of half-tile road pieces, a dual carriageway whose pieces each carry one way.
 * @param t The tile to query.
 */
inline bool IsRoadHalfPiecePairTile(TileIndex t)
{
	if (!IsRoadHalfPieceTile(t)) return false;
	const TrackBits pieces = GetRoadHalfPieces(t);
	return pieces == TRACK_BIT_HORZ || pieces == TRACK_BIT_VERT;
}

/**
 * The straight of a mixed junction tile (DESIGN.md Diagonal roads, Junctions): the road bits beyond its piece's edges
 * name it.
 * @param t A tile with half-tile road pieces.
 * @return ROAD_X or ROAD_Y, or ROAD_NONE where the tile holds pieces only.
 */
inline RoadBits GetRoadHalfPieceStraight(TileIndex t)
{
	const RoadBits beyond = GetRoadBits(t, RoadTramType::Road).Reset(RoadHalfPiecesToRoadBits(GetRoadHalfPieces(t)));
	if (beyond == ROAD_NONE) return ROAD_NONE;
	return beyond.Any(ROAD_X) ? ROAD_X : ROAD_Y;
}

/**
 * The road bits of a normal road tile's X and Y road, its half-tile pieces left out: all of them on a tile without
 * pieces, a mixed tile's straight, else none, since a pair is two diagonal roads and never a crossroads.
 * @param t A normal road tile.
 */
inline RoadBits GetRoadGridBits(TileIndex t)
{
	if (!HasRoadHalfPieces(t)) return GetRoadBits(t, RoadTramType::Road);
	return GetRoadHalfPieceStraight(t);
}

/** Whether @p t is a V tile: two pieces at a right angle sharing one edge. */
inline bool IsRoadHalfPieceVTile(TileIndex t)
{
	if (!IsRoadHalfPieceTile(t)) return false;
	const TrackBits pieces = GetRoadHalfPieces(t);
	return CountBits(pieces) == 2 && pieces != TRACK_BIT_HORZ && pieces != TRACK_BIT_VERT;
}

/** Whether @p t is a mixed tile: one whole straight and one piece sharing one of its edges. */
inline bool IsRoadHalfPieceMixedTile(TileIndex t)
{
	return IsRoadHalfPieceTile(t) && GetRoadHalfPieceStraight(t) != ROAD_NONE;
}

/**
 * The way set on a lone piece run's tile (DESIGN.md Diagonal roads, One-way runs), held in m8 bits 4..5 in a straight's
 * encoding: DRD_SOUTHBOUND leaves the piece trackdir 8 to 13, DRD_NORTHBOUND the one 0 to 5. A pair holds its own there,
 * which GetRoadHalfPiecePairWay reads, so this gives none on a pair.
 * @param t A tile with half-tile road pieces.
 */
inline DisallowedRoadDirections GetRoadHalfPieceWay(TileIndex t)
{
	dbg_assert_tile(IsNormalRoad(t), t);
	if (IsRoadHalfPiecePairTile(t)) return DRD_NONE;
	return static_cast<DisallowedRoadDirections>(GB(_me[t].m8, 4, 2));
}

/**
 * The way a diagonal motorway pair stored for its upper or left piece when laid, in GetRoadHalfPieceWay's encoding, so a
 * road side change turns none of its carriageways. DRD_NONE on any other pair, which runs by the driver's side.
 * @param t A pair tile.
 */
inline DisallowedRoadDirections GetRoadHalfPiecePairWay(TileIndex t)
{
	dbg_assert_tile(IsRoadHalfPiecePairTile(t), t);
	return static_cast<DisallowedRoadDirections>(GB(_me[t].m8, 4, 2));
}

/**
 * The piece GetRoadHalfPieceWay is read against: the tile's one piece, or on a V tile its upper or lower piece. A V
 * tile is one run turning a corner, so its other piece runs the same way on, out of the joint where this one runs in.
 * @param t A tile with half-tile road pieces.
 * @return The piece, or INVALID_TRACK on a pair.
 */
inline Track GetRoadHalfPieceWayTrack(TileIndex t)
{
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (HasExactlyOneBit(pieces)) return FindFirstTrack(pieces);
	if (!IsRoadHalfPieceVTile(t)) return INVALID_TRACK;
	return FindFirstTrack(pieces & TRACK_BIT_HORZ);
}

/** Set the way of @p t, against the piece GetRoadHalfPieceWayTrack names or a pair's upper or left one, DRD_NONE to clear it. */
inline void SetRoadHalfPieceWay(TileIndex t, DisallowedRoadDirections way)
{
	assert_tile(IsNormalRoad(t), t);
	SB(_me[t].m8, 4, 2, way.base());
}

/** Whether @p t is a junction tile on a diagonal, a mixed or V tile, whose two elements meet at its joint edge. */
inline bool IsRoadHalfPieceJunctionTile(TileIndex t)
{
	return IsRoadHalfPieceVTile(t) || IsRoadHalfPieceMixedTile(t);
}

/**
 * The joint of a junction tile: the edge its two elements share.
 * @param t A junction tile, as IsRoadHalfPieceJunctionTile.
 */
inline DiagDirection GetRoadHalfPieceJoint(TileIndex t)
{
	const TrackBits pieces = GetRoadHalfPieces(t);
	RoadBits shared = RoadHalfPiecesToRoadBits(pieces);
	if (HasExactlyOneBit(pieces)) {
		shared &= GetRoadHalfPieceStraight(t);
	} else {
		shared = RoadHalfPiecesToRoadBits(TrackToTrackBits(FindFirstTrack(pieces))) & RoadHalfPiecesToRoadBits(KillFirstBit(pieces));
	}
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		if (shared.Any(DiagDirToRoadBits(edge))) return edge;
	}
	NOT_REACHED();
}

/**
 * Whether edge @p side of @p t is the joint of a junction, on @p t or on the tile across, where every piece ends
 * straight to the edge (DESIGN.md Diagonal roads, Junctions).
 * @param t A tile with half-tile road pieces.
 * @param side The edge of @p t.
 */
inline bool IsRoadHalfPieceJunctionJoint(TileIndex t, DiagDirection side)
{
	if (IsRoadHalfPieceJunctionTile(t) && GetRoadHalfPieceJoint(t) == side) return true;
	const TileIndex beyond = TileAddByDiagDir(t, side);
	return IsValidTile(beyond) && IsRoadHalfPieceJunctionTile(beyond) && GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(side);
}

/**
 * The opposite parallel piece of each of @p pieces, upper and lower, left and right: the piece that carries a line on
 * across an edge.
 * @param pieces Some of the four corner tracks.
 * @return Each one's opposite parallel piece.
 */
inline TrackBits RoadHalfPiecesOpposite(TrackBits pieces)
{
	return static_cast<TrackBits>(((pieces & (TRACK_BIT_UPPER | TRACK_BIT_LEFT)) << 1) | ((pieces & (TRACK_BIT_LOWER | TRACK_BIT_RIGHT)) >> 1));
}

/**
 * Whether piece @p track of @p t runs on across its edge @p side, into the opposite parallel piece on the tile beyond, so
 * its line goes on straight (DESIGN.md Diagonal roads, Map). Every reader of a piece's run on asks this.
 * @param t A tile with half-tile road pieces.
 * @param track One of its pieces.
 * @param side An edge @p track meets.
 */
inline bool RoadHalfPieceRunsOnAcross(TileIndex t, Track track, DiagDirection side)
{
	const TileIndex beyond = TileAddByDiagDir(t, side);
	if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) return false;
	return (GetRoadHalfPieces(beyond) & RoadHalfPiecesOpposite(TrackToTrackBits(track))) != TRACK_BIT_NONE;
}

/**
 * Whether any piece of @p t meeting edge @p side runs on across it (RoadHalfPieceRunsOnAcross), so the tile's line goes
 * on there. Both pieces of a V tile meet its joint, so either running on makes it true for the joint.
 * @param t A tile with half-tile road pieces.
 * @param side The edge of @p t.
 */
inline bool RoadHalfPieceContinuesAcross(TileIndex t, DiagDirection side)
{
	const TrackBits here = GetRoadHalfPieces(t) & RoadHalfPiecesMeeting(DiagDirToRoadBits(side));
	for (Track track : SetTrackBitIterator(here)) {
		if (RoadHalfPieceRunsOnAcross(t, track, side)) return true;
	}
	return false;
}

/**
 * Whether a piece on the tile across edge @p side of @p t meets that edge at a right angle to the piece of @p t there.
 * @param t A tile with half-tile road pieces.
 * @param side The edge of @p t.
 */
inline bool RoadHalfPieceTurnsAcross(TileIndex t, DiagDirection side)
{
	const TileIndex beyond = TileAddByDiagDir(t, side);
	if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) return false;
	const TrackBits meeting = GetRoadHalfPieces(beyond) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(side)));
	return meeting != TRACK_BIT_NONE && !RoadHalfPieceContinuesAcross(t, side);
}

/**
 * How one end of a half-tile road piece meets its edge (DESIGN.md Diagonal roads, Map), computed once from the map by
 * GetRoadPieceEnds. Drawing, the drive tables, casts, caps and bends read only this.
 */
enum class RoadPieceEnd : uint8_t {
	RunOn, ///< Runs on into the opposite parallel piece across the edge (RoadHalfPieceRunsOnAcross).
	Diagonal, ///< Runs straight to the edge without running on: a piece meets it diagonal there, or its line goes nowhere.
	Taper, ///< Tapers square to the edge, where nothing diagonal meets it and its other end runs on, stops open or caps.
	Open, ///< Stops capped short of the edge, since no road or tram across meets it.
	IntoStraight, ///< Spreads its bend across the edge into a flat plain straight road.
	IntoV, ///< Spreads its bend across the edge into a piece at a right angle whose other end runs on.
	Capped, ///< Capped square at its junction tile's joint, carrying no line across.
	CappedThrough, ///< Capped square at its V tile's joint, across which the other piece runs on.
	StockCorner, ///< An end of a lone piece or a lone pair's piece, drawn and driven as the stock corner.
	End,
};

std::array<RoadPieceEnd, 2> GetRoadPieceEnds(TileIndex t, Track track);

/** The end kinds the drive tables hold for a piece end (table/road_half_piece_lanes.h). */
enum class RoadPieceDriveEnd : uint8_t {
	Diagonal, ///< The line carries on across the edge.
	Square, ///< A lone pair's stock corner.
	IntoStraight, ///< Spread into a straight.
	IntoV, ///< Spread into a V.
	Fallback, ///< Diagonal to the edge without running on, eased onto the stock lane there.
	Open, ///< Stops inside the drawn cap and turns back there.
	End,
};

/** The drive table end of a piece end of kind @p end. A lone piece drives the stock corner's own table instead. */
inline RoadPieceDriveEnd GetRoadPieceDriveEnd(RoadPieceEnd end)
{
	switch (end) {
		case RoadPieceEnd::RunOn:
		case RoadPieceEnd::CappedThrough: return RoadPieceDriveEnd::Diagonal;
		case RoadPieceEnd::StockCorner: return RoadPieceDriveEnd::Square;
		case RoadPieceEnd::IntoStraight: return RoadPieceDriveEnd::IntoStraight;
		case RoadPieceEnd::IntoV: return RoadPieceDriveEnd::IntoV;
		case RoadPieceEnd::Open: return RoadPieceDriveEnd::Open;
		default: return RoadPieceDriveEnd::Fallback;
	}
}

/** The two edges each piece meets, by corner track less TRACK_UPPER, first then second. */
static constexpr DiagDirection ROAD_HALF_PIECE_EDGES[4][2] = {
	{DiagDirection::NE, DiagDirection::NW}, {DiagDirection::SE, DiagDirection::SW},
	{DiagDirection::SW, DiagDirection::NW}, {DiagDirection::NE, DiagDirection::SE},
};
/** A point inside each half, from TRACK_UPPER. A piece draws at the ground height there, since its half lies level. */
static constexpr std::array<std::pair<int, int>, 4> HALF_PIECE_MIDDLES = {{{4, 4}, {12, 12}, {12, 4}, {4, 12}}};

/**
 * Whether piece @p track of @p t runs on at either end into the opposite parallel piece across it.
 * @param t A tile with half-tile road pieces.
 * @param track One of its corner tracks.
 */
inline bool RoadHalfPieceRunsOn(TileIndex t, Track track)
{
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER];
	return RoadHalfPieceRunsOnAcross(t, track, edges[0]) || RoadHalfPieceRunsOnAcross(t, track, edges[1]);
}

uint RoadHalfPieceOpenEnds(TileIndex t, Track track);
bool RoadHalfPieceDragSkipsEnd(TileIndex t, Track track, DiagDirection inner);

/**
 * Whether @p t holds a lone piece, one piece whose line runs on at neither end, which draws and drives as a stock
 * corner, or beside a straight as a stock T. A single piece with one end nothing meets draws and drives as a run's open
 * end there instead (DESIGN.md Diagonal roads).
 */
inline bool IsLoneRoadHalfPieceTile(TileIndex t)
{
	if (!IsRoadHalfPieceTile(t)) return false;
	const TrackBits pieces = GetRoadHalfPieces(t);
	if (!HasExactlyOneBit(pieces)) return false;
	const Track track = FindFirstTrack(pieces);
	if (RoadHalfPieceRunsOn(t, track)) return false;
	return IsRoadHalfPieceMixedTile(t) || RoadHalfPieceOpenEnds(t, track) != 1;
}

/** Whether @p t has diagonal road pieces that draw and drive unlike a stock road: any but a lone mixed tile's, which is the stock T. */
inline bool HasUnstockRoadHalfPieces(TileIndex t)
{
	return HasRoadHalfPieces(t) && !(IsRoadHalfPieceMixedTile(t) && IsLoneRoadHalfPieceTile(t));
}

/** Whether @p t holds a lone pair, a parallel pair neither of whose pieces runs on at either end. */
inline bool IsLoneRoadHalfPiecePairTile(TileIndex t)
{
	if (!IsRoadHalfPiecePairTile(t)) return false;
	const TrackBits pieces = GetRoadHalfPieces(t);
	const Track first = FindFirstTrack(pieces);
	return !RoadHalfPieceRunsOn(t, first) && !RoadHalfPieceRunsOn(t, static_cast<Track>(first ^ 1));
}

/**
 * Whether @p track is the extra track of a junction tile, linking its elements' far edges through a turn at the joint:
 * neither a piece nor a mixed tile's straight.
 * @param t Any tile.
 * @param track A track, or a reversing road trackdir's track.
 */
inline bool IsRoadHalfPieceJunctionTurn(TileIndex t, Track track)
{
	if (track >= TRACK_END || !IsRoadHalfPieceJunctionTile(t) || HasBit(GetRoadHalfPieces(t), track)) return false;
	/* The extra track links the elements' far edges, so it reaches both and never the joint. */
	const RoadBits track_bits = track == TRACK_X ? ROAD_X : (track == TRACK_Y ? ROAD_Y : RoadHalfPiecesToRoadBits(TrackToTrackBits(track)));
	if (!GetRoadBits(t, RoadTramType::Road).All(track_bits) || track_bits.Any(DiagDirToRoadBits(GetRoadHalfPieceJoint(t)))) return false;
	/* A lone piece beside a straight draws and drives as a stock T. */
	return !IsLoneRoadHalfPieceTile(t);
}

/** A straight road tile's bent halves, by its edge: the piece across that edge spreading its bend into the tile, else INVALID_TRACK. */
using RoadStraightBends = std::array<Track, to_underlying(DiagDirection::End)>;

RoadStraightBends GetRoadStraightBends(TileIndex t);
bool RoadHalfPiecePairTurnsAt(TileIndex t, DiagDirection edge);
/** No joined cap on a tile (PairCapIndex). */
static constexpr uint NO_PAIR_CAP = UINT_MAX;
uint PairCapIndex(TileIndex t);
bool IsOnRoadHalfPieceAsphalt(TileIndex t, int x, int y);

/**
 * The direction a vehicle heads after turning at edge @p exitdir of pair tile @p t, across the median onto the way of
 * the other piece, which enters by the edge sharing a corner with @p exitdir.
 * @param t A tile with a parallel pair of pieces.
 * @param exitdir The edge the turning vehicle reached.
 */
inline DiagDirection RoadHalfPieceUTurnDir(TileIndex t, DiagDirection exitdir)
{
	const TrackBits here = GetRoadHalfPieces(t) & RoadHalfPiecesMeeting(DiagDirToRoadBits(exitdir));
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[FindFirstTrack(RoadHalfPiecesOpposite(here)) - TRACK_UPPER];
	return ReverseDiagDir(edges[0] == ReverseDiagDir(exitdir) ? edges[1] : edges[0]);
}

/**
 * The piece of V tile @p t that runs on across its joint into the opposite piece there, so the tile is a diagonal T and
 * its other piece a branch (DESIGN.md Diagonal roads, One-way runs).
 * @param t A V tile.
 * @return The piece, or INVALID_TRACK on a corner or where two diagonals cross.
 */
inline Track GetRoadHalfPieceTRun(TileIndex t)
{
	const TileIndex beyond = TileAddByDiagDir(t, GetRoadHalfPieceJoint(t));
	if (!IsValidTile(beyond) || !IsRoadHalfPieceTile(beyond)) return INVALID_TRACK;
	const TrackBits run = GetRoadHalfPieces(t) & RoadHalfPiecesOpposite(GetRoadHalfPieces(beyond));
	return HasExactlyOneBit(run) ? FindFirstTrack(run) : INVALID_TRACK;
}

/** Whether @p t is a diagonal T: a V tile one of whose pieces runs on across its joint. */
inline bool IsRoadHalfPieceTTile(TileIndex t)
{
	return IsRoadHalfPieceVTile(t) && GetRoadHalfPieceTRun(t) != INVALID_TRACK;
}

DisallowedRoadDirections GetRoadHalfPieceTrackWay(TileIndex t, Track track);
std::optional<TrackdirBits> GetRoadHalfPieceOneWayTrackdirs(TileIndex t);
std::optional<TrackdirBits> GetRoadHalfPieceTurnBackTrackdirs(TileIndex t, Trackdir td);

/**
 * Get the road type for RoadTramType being RoadTramType::Road.
 * @param t The tile to query.
 * @return The road type.
 */
inline RoadType GetRoadTypeRoad(TileIndex t)
{
	dbg_assert(MayHaveRoad(t));
	return (RoadType)GB(_m[t].m4, 0, 6);
}

/**
 * Get the road type for RoadTramType being RoadTramType::Tram.
 * @param t The tile to query.
 * @return The road (tram) type.
 */
inline RoadType GetRoadTypeTram(TileIndex t)
{
	dbg_assert(MayHaveRoad(t));
	return (RoadType)GB(_me[t].m8, 6, 6);
}

/**
 * Get the road type for the given RoadTramType.
 * @param t The tile to query.
 * @param rtt The sub type to check for.
 * @return The road type.
 */
inline RoadType GetRoadType(TileIndex t, RoadTramType rtt)
{
	return (rtt == RoadTramType::Tram) ? GetRoadTypeTram(t) : GetRoadTypeRoad(t);
}

/**
 * Get the present road types of a tile.
 * @param t The tile to query.
 * @return Present road types.
 */
inline RoadTypes GetPresentRoadTypes(TileIndex t)
{
	RoadTypes result{};
	if (MayHaveRoad(t)) {
		if (GetRoadTypeRoad(t) != INVALID_ROADTYPE) result.Set(GetRoadTypeRoad(t));
		if (GetRoadTypeTram(t) != INVALID_ROADTYPE) result.Set(GetRoadTypeTram(t));
	}
	return result;
}

/**
 * Check if a tile has a road type when RoadTramType is RoadTramType::Road.
 * @param t  The tile to check.
 * @return True if the tile has a road type.
 */
inline bool HasRoadTypeRoad(TileIndex t)
{
	return GetRoadTypeRoad(t) != INVALID_ROADTYPE;
}

/**
 * Check if a tile has a road type when RoadTramType is RoadTramType::Tram.
 * @param t  The tile to check.
 * @return True if the tile has a (tram) road type.
 */
inline bool HasRoadTypeTram(TileIndex t)
{
	return GetRoadTypeTram(t) != INVALID_ROADTYPE;
}

/**
 * Get the present road types of a tile.
 * @param t The tile to query.
 * @return Present road types.
 */
inline RoadTramTypes GetPresentRoadTramTypes(TileIndex t)
{
	RoadTramTypes result{};
	if (MayHaveRoad(t)) {
		if (GetRoadTypeRoad(t) != INVALID_ROADTYPE) result.Set(RoadTramType::Road);
		if (GetRoadTypeTram(t) != INVALID_ROADTYPE) result.Set(RoadTramType::Tram);
	}
	return result;
}

/**
 * Check if a tile has a road or a tram road type.
 * @param t  The tile to check.
 * @param rtt The road type.
 * @return True if the tile has the specified road type.
 */
inline bool HasTileRoadType(TileIndex t, RoadTramType rtt)
{
	return GetRoadType(t, rtt) != INVALID_ROADTYPE;
}

/**
 * Check if a tile has one of the specified road types.
 * @param t  The tile to check.
 * @param rts Allowed road types.
 * @return True if the tile has one of the specified road types.
 */
inline bool HasTileAnyRoadType(TileIndex t, RoadTypes rts)
{
	if (!MayHaveRoad(t)) return false;
	return GetPresentRoadTypes(t).Any(rts);
}

/**
 * Get the owner of a specific road type.
 * @param t  The tile to query.
 * @param rtt RoadTramType.
 * @return Owner of the given road type.
 */
inline Owner GetRoadOwner(TileIndex t, RoadTramType rtt)
{
	dbg_assert(MayHaveRoad(t));
	if (rtt == RoadTramType::Road) return (Owner)GB(IsNormalRoadTile(t) ? _m[t].m1 : _me[t].m7, 0, 5);

	/* Trams don't need OWNER_TOWN, and remapping OWNER_NONE
	 * to OWNER_TOWN makes it use one bit less */
	Owner o = (Owner)GB(_m[t].m3, 4, 4);
	return o == OWNER_TOWN ? OWNER_NONE : o;
}

/**
 * Set the owner of a specific road type.
 * @param t  The tile to change.
 * @param rtt RoadTramType.
 * @param o  New owner of the given road type.
 */
inline void SetRoadOwner(TileIndex t, RoadTramType rtt, Owner o)
{
	if (rtt == RoadTramType::Road) {
		SB(IsNormalRoadTile(t) ? _m[t].m1 : _me[t].m7, 0, 5, o.base());
	} else {
		SB(_m[t].m3, 4, 4, (o == OWNER_NONE ? OWNER_TOWN : o).base());
	}
}

/**
 * Check if a specific road type is owned by an owner.
 * @param t  The tile to query.
 * @param rtt Road type to check.
 * @param o  Owner to compare with.
 * @pre HasTileRoadType(t, rt)
 * @return True if the road type is owned by the given owner.
 */
inline bool IsRoadOwner(TileIndex t, RoadTramType rtt, Owner o)
{
	dbg_assert_tile(HasTileRoadType(t, rtt), t);
	return (GetRoadOwner(t, rtt) == o);
}

/**
 * Checks if given tile has town owned road
 * @param t tile to check
 * @pre IsTileType(t, TileType::Road)
 * @return true iff tile has road and the road is owned by a town
 */
inline bool HasTownOwnedRoad(TileIndex t)
{
	return HasTileRoadType(t, RoadTramType::Road) && IsRoadOwner(t, RoadTramType::Road, OWNER_TOWN);
}

/**
 * Checks if a DisallowedRoadDirections is valid.
 *
 * @param drt The value to check
 * @return true if the given value is a valid DisallowedRoadDirections.
 */
inline bool IsValidDisallowedRoadDirections(DisallowedRoadDirections drt)
{
	return drt.Reset({DisallowedRoadDirection::Northbound, DisallowedRoadDirection::Southbound}).None();
}

/**
 * Gets the disallowed directions
 * @param t the tile to get the directions from
 * @return the disallowed directions
 */
inline DisallowedRoadDirections GetDisallowedRoadDirections(TileIndex t)
{
	dbg_assert_tile(IsNormalRoad(t), t);
	return static_cast<DisallowedRoadDirections>(GB(_m[t].m5, 4, 2));
}

/**
 * Sets the disallowed directions
 * @param t   the tile to set the directions for
 * @param drd the disallowed directions
 */
inline void SetDisallowedRoadDirections(TileIndex t, DisallowedRoadDirections drd)
{
	assert_tile(IsNormalRoad(t), t);
	assert(drd < DRD_END);
	SB(_m[t].m5, 4, 2, drd.base());
}

enum RoadCachedOneWayState {
	RCOWS_NORMAL = 0,             ///< Road is not one-way
	RCOWS_NON_JUNCTION_A,         ///< Road is one-way in 'A' direction (Trackdir 8-13 is allowed, same as DRD_SOUTHBOUND for straight road pieces)
	RCOWS_NON_JUNCTION_B,         ///< Road is one-way in 'B' direction (Trackdir 0-5 is allowed, same as DRD_NORTHBOUND for straight road pieces)
	RCOWS_NO_ACCESS,              ///< Road is disallowed in both directions
	RCOWS_SIDE_JUNCTION,          ///< Road is a one-way side junction
	RCOWS_SIDE_JUNCTION_NO_EXIT,  ///< Road is a one-way side junction, with no side exit
	RCOWS_SIDE_JUNCTION_FAR,         ///< Motorway or town one-way road is a one-way side junction on the side away from the kerb, the fast lane's (DESIGN.md Highways, Avenues)
	RCOWS_SIDE_JUNCTION_FAR_NO_EXIT, ///< Motorway or town one-way road is a one-way side junction on the side away from the kerb, with no side exit
};

/**
 * Get the road cached one-way state
 * @param t tile to get the state from
 * @pre MayHaveRoad(t)
 * @return road cached one way state
 */
inline RoadCachedOneWayState GetRoadCachedOneWayState(TileIndex t)
{
	dbg_assert(MayHaveRoad(t));
	return (RoadCachedOneWayState)GB(_me[t].m8, 12, 3);
}

/**
 * Set the road cached one-way state
 * @param t tile to set the state of
 * @param rcows road cached one way state
 * @pre MayHaveRoad(t)
 */
inline void SetRoadCachedOneWayState(TileIndex t, RoadCachedOneWayState rcows)
{
	assert(MayHaveRoad(t));
	SB(_me[t].m8, 12, 3, rcows);
}

/**
 * Get the road axis of a level crossing.
 * @param t The tile to query.
 * @pre IsLevelCrossing(t)
 * @return The axis of the road.
 */
inline Axis GetCrossingRoadAxis(TileIndex t)
{
	dbg_assert_tile(IsLevelCrossing(t), t);
	return static_cast<Axis>(GB(_m[t].m5, 0, 1));
}

/**
 * Get the rail axis of a level crossing.
 * @param t The tile to query.
 * @pre IsLevelCrossing(t)
 * @return The axis of the rail.
 */
inline Axis GetCrossingRailAxis(TileIndex t)
{
	dbg_assert_tile(IsLevelCrossing(t), t);
	return OtherAxis(GetCrossingRoadAxis(t));
}

/**
 * Get the road bits of a level crossing.
 * @param tile The tile to query.
 * @return The present road bits.
 */
inline RoadBits GetCrossingRoadBits(TileIndex tile)
{
	return AxisToRoadBits(GetCrossingRoadAxis(tile));
}

/**
 * Get the rail track of a level crossing.
 * @param tile The tile to query.
 * @return The rail track.
 */
inline Track GetCrossingRailTrack(TileIndex tile)
{
	return AxisToTrack(GetCrossingRailAxis(tile));
}

/**
 * Get the rail track bits of a level crossing.
 * @param tile The tile to query.
 * @return The rail track bits.
 */
inline TrackBits GetCrossingRailBits(TileIndex tile)
{
	return AxisToTrackBits(GetCrossingRailAxis(tile));
}


/**
 * Get the reservation state of the rail crossing
 * @param t the crossing tile
 * @return reservation state
 * @pre IsLevelCrossingTile(t)
 */
inline bool HasCrossingReservation(TileIndex t)
{
	dbg_assert_tile(IsLevelCrossingTile(t), t);
	return HasBit(_m[t].m5, 4);
}

/**
 * Set the reservation state of the rail crossing
 * @note Works for both waypoints and rail depots
 * @param t the crossing tile
 * @param b the reservation state
 * @pre IsLevelCrossingTile(t)
 */
inline void SetCrossingReservation(TileIndex t, bool b)
{
	assert_tile(IsLevelCrossingTile(t), t);
	AssignBit(_m[t].m5, 4, b);
}

/**
 * Get the reserved track bits for a rail crossing
 * @param t the tile
 * @pre IsLevelCrossingTile(t)
 * @return reserved track bits
 */
inline TrackBits GetCrossingReservationTrackBits(TileIndex t)
{
	return HasCrossingReservation(t) ? GetCrossingRailBits(t) : TRACK_BIT_NONE;
}

/**
 * Check if the level crossing is barred.
 * @param t The tile to query.
 * @pre IsLevelCrossing(t)
 * @return True if the level crossing is barred.
 */
inline bool IsCrossingBarred(TileIndex t)
{
	dbg_assert_tile(IsLevelCrossing(t), t);
	return HasBit(_m[t].m5, 5);
}

/**
 * Set the bar state of a level crossing.
 * @param t The tile to modify.
 * @param barred True if the crossing should be barred, false otherwise.
 * @pre IsLevelCrossing(t)
 */
inline void SetCrossingBarred(TileIndex t, bool barred)
{
	assert_tile(IsLevelCrossing(t), t);
	AssignBit(_m[t].m5, 5, barred);
}

/**
 * Check if the level crossing is possibly occupied by road vehicle(s).
 * @param t The tile to query.
 * @pre IsLevelCrossing(t)
 * @return True if the level crossing is marked as occupied. This may return false positives.
 */
inline bool IsCrossingPossiblyOccupiedByRoadVehicle(TileIndex t)
{
	dbg_assert_tile(IsLevelCrossing(t), t);
	return HasBit(_m[t].m5, 1);
}

/**
 * Set whether the level crossing is occupied by road vehicle(s).
 * @param t The tile to modify.
 * @param barred True if the crossing should be marked as occupied, false otherwise.
 * @pre IsLevelCrossing(t)
 */
inline void SetCrossingOccupiedByRoadVehicle(TileIndex t, bool occupied)
{
	assert_tile(IsLevelCrossing(t), t);
	AssignBit(_m[t].m5, 1, occupied);
}

/**
 * Check if a road tile has snow/desert.
 * @param t The tile to query.
 * @return True if the tile has snow/desert.
 */
inline bool IsOnSnowOrDesert(TileIndex t)
{
	return HasBit(_me[t].m7, 5);
}

/**
 * Toggle the snow/desert state of a road tile.
 * @param t The tile to change.
 */
inline void ToggleSnowOrDesert(TileIndex t)
{
	/* Snow takes a junction's crosswalks away. */
	if (_walk_zone_marking) MarkWalkTile(t);
	ToggleBit(_me[t].m7, 5);
}


/** The possible road side decorations. */
enum class Roadside : uint8_t {
	Barren         = 0, ///< Road on barren land
	Grass          = 1, ///< Road on grass
	Paved          = 2, ///< Road with paved sidewalks
	StreetLights   = 3, ///< Road with street lights on paved sidewalks
	/* 4 is unused for historical reasons */
	Trees          = 5, ///< Road with trees on paved sidewalks
	GrassRoadWorks = 6, ///< Road on grass with road works
	PavedRoadWorks = 7, ///< Road with sidewalks and road works
};

/**
 * Get the decorations of a road.
 * @param tile The tile to query.
 * @return The road decoration of the tile.
 */
inline Roadside GetRoadside(TileIndex tile)
{
	return static_cast<Roadside>(GB(_me[tile].m6, 3, 3));
}

/**
 * Set the decorations of a road.
 * @param tile The tile to change.
 * @param s    The new road decoration of the tile.
 */
inline void SetRoadside(TileIndex tile, Roadside s)
{
	if (_walk_zone_marking && GetRoadside(tile) != s) MarkWalkTile(tile);
	SB(_me[tile].m6, 3, 3, to_underlying(s));
}

/**
 * Check if a tile has road works.
 * @param t The tile to check.
 * @return True if the tile has road works in progress.
 */
inline bool HasRoadWorks(TileIndex t)
{
	return GetRoadside(t) >= Roadside::GrassRoadWorks;
}

/**
 * Increase the progress counter of road works.
 * @param t The tile to modify.
 * @return True if the road works are in the last stage.
 */
inline bool IncreaseRoadWorksCounter(TileIndex t)
{
	AB(_me[t].m7, 0, 4, 1);

	return GB(_me[t].m7, 0, 4) == 15;
}

/**
 * Start road works on a tile.
 * @param t The tile to start the work on.
 * @pre !HasRoadWorks(t)
 */
inline void StartRoadWorks(TileIndex t)
{
	assert_tile(!HasRoadWorks(t), t);
	/* Remove any trees or lamps in case or roadwork */
	switch (GetRoadside(t)) {
		case Roadside::Barren:
		case Roadside::Grass:
			SetRoadside(t, Roadside::GrassRoadWorks);
			break;

		default:
			SetRoadside(t, Roadside::PavedRoadWorks);
			break;
	}
}

/**
 * Terminate road works on a tile.
 * @param t Tile to stop the road works on.
 * @pre HasRoadWorks(t)
 */
inline void TerminateRoadWorks(TileIndex t)
{
	assert_tile(HasRoadWorks(t), t);
	SetRoadside(t, GetRoadside(t) == Roadside::GrassRoadWorks ? Roadside::Grass : Roadside::Paved);
	/* Stop the counter */
	SB(_me[t].m7, 0, 4, 0);
}


/**
 * Get the direction of the exit of a road depot.
 * @param t The tile to query.
 * @return Diagonal direction of the depot exit.
 */
inline DiagDirection GetRoadDepotDirection(TileIndex t)
{
	dbg_assert_tile(IsRoadDepot(t), t);
	return static_cast<DiagDirection>(GB(_m[t].m5, 0, 2));
}


RoadBits GetAnyRoadBits(TileIndex tile, RoadTramType rtt, bool straight_tunnel_bridge_entrance = false);

/**
 * Set the road road type of a tile.
 * @param t The tile to change.
 * @param rt The road type to set.
 */
inline void SetRoadTypeRoad(TileIndex t, RoadType rt)
{
	assert(MayHaveRoad(t));
	assert(rt == INVALID_ROADTYPE || RoadTypeIsRoad(rt));
	if (_walk_zone_marking && GB(_m[t].m4, 0, 6) != rt) MarkWalkTile(t);
	SB(_m[t].m4, 0, 6, rt);
}

/**
 * Set the tram road type of a tile.
 * @param t The tile to change.
 * @param rt The road type to set.
 */
inline void SetRoadTypeTram(TileIndex t, RoadType rt)
{
	assert(MayHaveRoad(t));
	assert(rt == INVALID_ROADTYPE || RoadTypeIsTram(rt));
	if (_walk_zone_marking && GB(_me[t].m8, 6, 6) != rt) MarkWalkTile(t);
	SB(_me[t].m8, 6, 6, rt);
}

/**
 * Set the road type of a tile.
 * @param t The tile to change.
 * @param rtt Set road or tram type.
 * @param rt The road type to set.
 */
inline void SetRoadType(TileIndex t, RoadTramType rtt, RoadType rt)
{
	if (rtt == RoadTramType::Tram) {
		SetRoadTypeTram(t, rt);
	} else {
		SetRoadTypeRoad(t, rt);
	}
}

/**
 * Set the present road types of a tile.
 * @param t  The tile to change.
 * @param road_rt The road roadtype to set for the tile.
 * @param tram_rt The tram roadtype to set for the tile.
 */
inline void SetRoadTypes(TileIndex t, RoadType road_rt, RoadType tram_rt)
{
	SetRoadTypeRoad(t, road_rt);
	SetRoadTypeTram(t, tram_rt);
}

/**
 * Make a normal road tile.
 * @param t       Tile to make a normal road.
 * @param bits    Road bits to set for all present road types.
 * @param road_rt The road roadtype to set for the tile.
 * @param tram_rt The tram roadtype to set for the tile.
 * @param town    Town ID if the road is a town-owned road.
 * @param road    New owner of road.
 * @param tram    New owner of tram tracks.
 */
inline void MakeRoadNormal(TileIndex t, RoadBits bits, RoadType road_rt, RoadType tram_rt, TownID town, Owner road, Owner tram)
{
	SetTileType(t, TileType::Road);
	SetTileOwner(t, road);
	_m[t].m2 = town.base();
	_m[t].m3 = (tram_rt != INVALID_ROADTYPE ? bits.base() : 0);
	_m[t].m5 = (road_rt != INVALID_ROADTYPE ? bits.base() : 0) | to_underlying(RoadTileType::Normal) << 6;
	_me[t].m6 = 0;
	_me[t].m7 = 0;
	_me[t].m8 = 0;
	SetRoadTypes(t, road_rt, tram_rt);
	SetRoadOwner(t, RoadTramType::Tram, tram);
}

/**
 * Make a level crossing.
 * @param t       Tile to make a level crossing.
 * @param road    New owner of road.
 * @param tram    New owner of tram tracks.
 * @param rail    New owner of the rail track.
 * @param roaddir Axis of the road.
 * @param rat     New rail type.
 * @param road_rt The road roadtype to set for the tile.
 * @param tram_rt The tram roadtype to set for the tile.
 * @param town    Town ID if the road is a town-owned road.
 */
inline void MakeRoadCrossing(TileIndex t, Owner road, Owner tram, Owner rail, Axis roaddir, RailType rat, RoadType road_rt, RoadType tram_rt, TownID town)
{
	SetTileType(t, TileType::Road);
	SetTileOwner(t, rail);
	_m[t].m2 = town.base();
	_m[t].m3 = 0;
	_m[t].m4 = INVALID_ROADTYPE;
	_m[t].m5 = to_underlying(RoadTileType::Crossing) << 6 | to_underlying(roaddir);
	_me[t].m6 = 0;
	_me[t].m7 = road.base();
	_me[t].m8 = INVALID_ROADTYPE << 6 | rat;
	SetRoadTypes(t, road_rt, tram_rt);
	SetRoadOwner(t, RoadTramType::Tram, tram);
}

/**
 * Sets the exit direction of a road depot.
 * @param tile Tile of the depot.
 * @param dir  Direction of the depot exit.
 */
static inline void SetRoadDepotExitDirection(TileIndex tile, DiagDirection dir)
{
	assert(IsRoadDepotTile(tile));
	SB(_m[tile].m5, 0, 2, to_underlying(dir));
}

/**
 * Make a road depot.
 * @param t     Tile to make a level crossing.
 * @param owner New owner of the depot.
 * @param did   New depot ID.
 * @param dir   Direction of the depot exit.*
 * @param rt    Road type of the depot.
 */
inline void MakeRoadDepot(TileIndex t, Owner owner, DepotID did, DiagDirection dir, RoadType rt)
{
	SetTileType(t, TileType::Road);
	SetTileOwner(t, owner);
	_m[t].m2 = did.base();
	_m[t].m3 = 0;
	_m[t].m4 = INVALID_ROADTYPE;
	_m[t].m5 = to_underlying(RoadTileType::Depot) << 6 | to_underlying(dir);
	_me[t].m6 = 0;
	_me[t].m7 = owner.base();
	_me[t].m8 = INVALID_ROADTYPE << 6;
	SetRoadType(t, GetRoadTramType(rt), rt);
	SetRoadOwner(t, RoadTramType::Tram, owner);
}

#endif /* ROAD_MAP_H */
