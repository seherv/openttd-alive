/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_modular.h Airports built piece by piece: the lists cached per airport and the entry points the station code calls. */

#ifndef AIRPORT_MODULAR_H
#define AIRPORT_MODULAR_H

#include "command_type_fwd_declare.h"
#include "core/geometry_type.hpp"
#include "company_type.h"
#include "direction_func.h"
#include "map_func.h"
#include "tile_map.h"
#include "engine_type.h"
#include "station_type.h"
#include "strings_type.h"
#include "tilearea_type.h"
#include "track_func.h"
#include "half_tile_run.h"
#include "industry_type.h"

#include <vector>

struct DrawTileSprites;
struct TileInfo;
struct Station;
struct Town;
struct TownStationCompanies;

/** The widest and deepest a modular airport's bounding box can get. The save keeps the two sizes in a byte each. */
static constexpr uint MODULAR_AIRPORT_MAX_SPAN = 64;

/** The shortest runway a plane lands on or takes off from. */
static constexpr uint8_t MODULAR_RUNWAY_MIN_LENGTH = 4;

/** Tiles an approach strip runs past a runway end. */
static constexpr int MODULAR_APPROACH_STRIP_LENGTH = 3;
/** Tiles each side of a runway's centreline its approach strips cover. */
static constexpr int MODULAR_APPROACH_STRIP_HALF_WIDTH = 1;

/** Tenths of a tile a diagonal runway piece counts for in a runway's length, its centre line running half a tile corner to corner. */
static constexpr uint DIAGONAL_PIECE_TENTHS = 7;

/**
 * The way a plane heads rolling down a runway. A roll is kept as a DiagDirection: along a straight runway the way itself, along a
 * diagonal one the compass point 45 degrees left of it, so reversing the DiagDirection still turns the plane round.
 * @param diagonal Whether the runway is diagonal.
 * @param roll The roll.
 * @return The heading.
 */
inline Direction RollHeading(bool diagonal, DiagDirection roll)
{
	const Direction dir = DiagDirToDir(roll);
	return diagonal ? ChangeDir(dir, DirDiff::Left45) : dir;
}

uint8_t RunwayPiecesFor(bool diagonal, uint8_t tiles);

/** A run of runway pieces: straight along an axis, or diagonal across tiles on alternating half-tile tracks, as rail lies. */
struct ModularRunway {
	TileIndex start; ///< The end Forward walks from: the lower tile index on a straight run, the west or north end on screen on a diagonal one.
	Track track;     ///< TRACK_X or TRACK_Y along a straight run, else the half-tile track of the piece at the start.
	uint8_t length;  ///< The run's length in pieces.

	bool IsDiagonal() const { return IsHalfTileTrack(this->track); }
	DiagDirection Forward() const;
	TileIndex Tile(uint index) const;
	int IndexOf(TileIndex tile) const;
	uint8_t Tiles() const;
	uint8_t PiecesFor(uint8_t tiles) const { return RunwayPiecesFor(this->IsDiagonal(), tiles); }
};

/** A modular airport's pieces by kind, each list in tile index order. Never saved, RebuildModularAirportPieces fills it. */
struct ModularAirportPieces {
	std::vector<ModularRunway> runways;
	std::vector<TileIndex> terminals;
	std::vector<TileIndex> stands;
	std::vector<TileIndex> hangars;
	std::vector<TileIndex> fuel_farms;
	uint8_t longest_runway = 0; ///< The length of the longest runway joined to a stand over the ground, 0 when none of the shortest length is.
	bool usable = false; ///< Whether a plane can land, reach a stand and leave: a long enough runway joined to a stand over the ground.
	uint8_t hangar_runway = 0; ///< The length of the longest runway joined to a hangar over the ground when a stand is joined too, else 0. Orders and servicing send only planes it is long enough for to a hangar.

	void Clear();
};

/** A modular airport whose approach strips pass over homes of one town. */
struct AirportNoise {
	StationID station;
	CompanyID owner;
	uint homes; ///< The town's houses under the strips, a house of several tiles once.
};

/**
 * Calls @p visit for each map tile of the approach strip past a runway end, where planes fly low on approach and climb-out.
 * Past a straight runway it is MODULAR_APPROACH_STRIP_LENGTH rows of tiles, each 2 * MODULAR_APPROACH_STRIP_HALF_WIDTH + 1 wide.
 * Past a diagonal one it is the tiles whose middles lie in a band about as long and wide, which makes 8 tiles.
 * @param end The middle of the runway's end piece, in map pixels.
 * @param out The way from the runway out past that end.
 * @param visit Called with each tile, row by row away from a straight end, in tile order past a diagonal one.
 */
template <typename F>
void ForEachApproachStripTile(Point end, Direction out, F &&visit)
{
	const auto visit_at = [&](int x, int y) {
		if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX() * TILE_SIZE) || y >= static_cast<int>(Map::SizeY() * TILE_SIZE)) return;
		const TileIndex tile = TileVirtXY(x, y);
		if (!IsTileType(tile, TileType::Void)) visit(tile);
	};
	const TileIndexDiffC ahead = TileIndexDiffCByDir(out);
	if (IsDiagonalDirection(out)) {
		const TileIndexDiffC side = TileIndexDiffCByDir(ChangeDir(out, DirDiff::Right90));
		for (int k = 1; k <= MODULAR_APPROACH_STRIP_LENGTH; k++) {
			for (int w = -MODULAR_APPROACH_STRIP_HALF_WIDTH; w <= MODULAR_APPROACH_STRIP_HALF_WIDTH; w++) {
				visit_at(end.x + (ahead.x * k + side.x * w) * static_cast<int>(TILE_SIZE), end.y + (ahead.y * k + side.y * w) * static_cast<int>(TILE_SIZE));
			}
		}
		return;
	}

	/* Along a heading of one step in x and one in y, the dot products count the distance times the square root of 2. */
	static constexpr int REACH = (2 * MODULAR_APPROACH_STRIP_LENGTH + 1) * static_cast<int>(TILE_SIZE) / 2;
	static constexpr int ALONG_MIN = 11;
	static constexpr int ALONG_MAX = REACH * 99 / 70;
	static constexpr int ACROSS_MAX = 25;
	const int tile_x = end.x / static_cast<int>(TILE_SIZE);
	const int tile_y = end.y / static_cast<int>(TILE_SIZE);
	const int span = MODULAR_APPROACH_STRIP_LENGTH + 1;
	for (int y = tile_y - span; y <= tile_y + span; y++) {
		for (int x = tile_x - span; x <= tile_x + span; x++) {
			const int dx = x * static_cast<int>(TILE_SIZE) + static_cast<int>(TILE_SIZE) / 2 - end.x;
			const int dy = y * static_cast<int>(TILE_SIZE) + static_cast<int>(TILE_SIZE) / 2 - end.y;
			const int along = dx * ahead.x + dy * ahead.y;
			const int across = dx * ahead.x - dy * ahead.y;
			if (along <= ALONG_MIN || along > ALONG_MAX || abs(across) > ACROSS_MAX) continue;
			visit_at(x * static_cast<int>(TILE_SIZE), y * static_cast<int>(TILE_SIZE));
		}
	}
}

/** The wind over the whole map. Each runway is used into it. */
struct AirportWind {
	Direction from = Direction::SW; ///< Where the wind blows from.
	uint32_t ticks_left = 0;        ///< The ticks until it turns.
};
extern AirportWind _airport_wind;

void ResetAirportWind();
void RunAirportWind();
void SetAirportWind(Direction from, uint32_t ticks_left);
DiagDirection GetRunwayWindRoll(const ModularRunway &runway);
uint8_t GetAircraftRunwayNeed(EngineID engine);
bool IsModularRunwayTooShort(EngineID engine, const Station *st);
bool CanAircraftUseHangar(EngineID engine, const Station *st);
bool CanLeaveModularHangar(const Station *st, TileIndex hangar, EngineID engine);

void RebuildModularAirportPieces(Station *st);
void AfterLoadModularAirports();

StringID GetAirportPieceName(AirportPiece kind);
const DrawTileSprites *GetAirportPieceLayout(TileIndex tile);
Point ModularAirportSignPoint(const Station *st, int half_width, int height);
Town *ModularAirportGetNearestTown(const Station *st, uint &mindist);
std::vector<AirportNoise> GetTownAirportNoise(const Town *town);
void AddTownAirportNoise(const Town *town, TownStationCompanies &companies);
bool IsRemoteStand(TileIndex tile);

CommandCost BuildAirportStationPart(Station **st, DoCommandFlags flags, bool reuse, TileArea area, IndustryID part_for, bool test_spread);
void AfterAirportStationPiecesChanged(Station *st);
CommandCost RemoveModularAirportPiece(TileIndex tile, DoCommandFlags flags);
DiagDirection PickTerminalStandSide(TileIndex start, TileIndex end);
bool AirportPieceHasEdge(TileIndex tile, DiagDirection edge);
TrackBits GetRunwayPieceTracks(TileIndex tile);
Point AirportPieceCentre(TileIndex tile);
Point AirportPieceCentre(TileIndex tile, Track track);

#endif /* AIRPORT_MODULAR_H */
