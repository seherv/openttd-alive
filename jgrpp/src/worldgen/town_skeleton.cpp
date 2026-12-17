/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file town_skeleton.cpp The main roads generation lays for its planned towns before they grow (DESIGN.md Town generation).
 * Each town's shape comes from the roads laid here: a port's waterfront, a river town's bridge, a valley town's valley road,
 * a plain city's ring, a mountain village's one street. Then every pair of neighbours the main road rule joins gets a road
 * along the valleys and passes between them. The fill grows the towns from these by the normal rules.
 */

#include "../stdafx.h"
#include "town_skeleton.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../core/random_func.hpp"
#include "../core/backup_type.hpp"
#include "../debug.h"
#include "../half_tile_run.h"
#include "../landscape.h"
#include "../landscape_cmd.h"
#include "../road_light.h"
#include "../clear_map.h"
#include "../map_func.h"
#include "../motorway.h"
#include "../peeps/peep_town.h"
#include "../road_cmd.h"
#include "../road_func.h"
#include "../road_internal.h"
#include "../road_map.h"
#include "../road_stair.h"
#include "../settings_type.h"
#include "../slope_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../tunnelbridge_map.h"
#include "../tree_cmd.h"
#include "../tree_map.h"
#include "../water_map.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <numbers>
#include <optional>
#include <queue>
#include <ranges>
#include <tuple>

#include "../safeguards.h"

extern void RecalculateRoadCachedOneWayStates();

namespace {

/** Path costs, in tenths of a plain tile's step. */
constexpr int STEP_COST = 10;
constexpr int ROAD_STEP_COST = 4;      ///< Along a road already there, so roads share their way.
constexpr int INCLINE_COST = 8;        ///< Up or down a slope along the road.
constexpr int FOUNDATION_COST = 14;    ///< A slope the road needs a foundation on.
constexpr int LEVEL_COST = 16;         ///< Each height level climbed or descended.
constexpr int ALTITUDE_COST = 24;      ///< Each level above the ceiling, so a road keeps to the valleys and crosses at passes.
constexpr int TURN_COST = 6;           ///< A turn, so roads run in long straights.
constexpr int BRIDGE_COST = 120;       ///< A bridge, so a road crosses water once and where it is narrow.
constexpr int BRIDGE_TILE_COST = 14;
/** Water tiles a laid bridge spans at most. */
constexpr int MAX_BRIDGE_WATER = 10;
/** Levels above the higher end a road between towns may climb before it pays ALTITUDE_COST. */
constexpr int ROAD_CEILING_SLACK = 2;
/** Tiles a path search expands at most, so a way to an island that cannot be reached ends soon. */
constexpr int MAX_EXPANSIONS = 400000;
/** Manhattan tiles a town with no neighbour by the main road rule looks for its nearest town within. */
constexpr uint FALLBACK_REACH = 256;
/** Tiles from the sea a waterfront runs at, and its cost per tile off that line. */
constexpr int WATERFRONT_DISTANCE = 2;
constexpr int WATERFRONT_COST = 8;
constexpr int SEA_DISTANCE_CAP = 8;
/** Headings a valley or mountain street's direction is picked from. */
constexpr int HEADINGS = 16;
/** The fewest tiles a closed ring holds. */
constexpr size_t RING_MIN_TILES = 16;
/** What a ring's fallback way pays per tile off the planned octagon. */
constexpr int RING_COST = 5;
/** Times a ring stretch with no fallback way grows a place at each end and looks again. */
constexpr int RING_FALLBACK_ROUNDS = 20;
/** Hops of a found way one Straighten run replaces at most, unless a stair runs on past them. */
constexpr size_t STRAIGHT_REACH = 64;
/**
 * A Straighten run replaces the hops it spans while it costs at most this percentage of their steps plus STRAIGHT_SLACK,
 * plus what their stair corners would pay in a shape way (StairCredit).
 */
constexpr int STRAIGHT_PERCENT = 130;
constexpr int STRAIGHT_SLACK = 30;
/** A green strip's sizes across and along its road, the largest that fits taken. */
constexpr uint STRIP_WIDTH_MIN = 3;
constexpr uint STRIP_WIDTH_MAX = 5;
constexpr uint STRIP_LENGTH_MIN = 8;
constexpr uint STRIP_LENGTH_MAX = 12;
/** The fewest tiles between the centre and a strip, so the centre keeps its houses. */
constexpr int STRIP_CENTRE_GAP = 6;

/** A tile a way reaches, after a bridge from the tile before when @p bridged, laid as a diagonal piece on @c piece unless INVALID_TRACK. */
struct Hop {
	TileIndex tile;
	bool bridged;
	Track piece = INVALID_TRACK;
};

/** A road end a way joins end-on: the end's tile and the heading the way arrives in. */
struct EndOnJoin {
	TileIndex tile = INVALID_TILE;
	DiagDirection arrive = DiagDirection::Invalid;
};

/** What one path search looks for. */
struct WayRequest {
	TileIndex start;
	TileIndex aim;                          ///< Where the heuristic aims.
	std::function<bool(TileIndex)> goal;
	std::function<bool(TileIndex)> allowed; ///< Tiles the way may use, beyond the box.
	std::function<int(TileIndex)> extra;    ///< A shape's cost per tile, or none.
	std::array<TownID, 2> towns;            ///< Whose roads the way can run along, or TownID::Invalid() for any town's.
	int ceiling;                            ///< Height above which a tile pays ALTITUDE_COST.
	int margin;                             ///< Tiles the box reaches past the start and the aim.
	bool straighten = false;                ///< Whether open stretches become straights and diagonal runs (Straighten), for main roads, since a town's grid meets a staircase badly.
	EndOnJoin end_on;                       ///< The road end the way must join end-on, in place of the goal, or none.
};

/** Counts for the log. */
struct SkeletonStats {
	uint ways = 0;
	uint failed = 0;
	uint broken = 0;
	uint bridges = 0;
	uint tiles = 0;
};

SkeletonStats _stats;

/**
 * A ring's octagon round (@c cx, @c cy): its four straights' distances from the centre, from the north-west one at -y
 * round through +x, +y and -x, and its four diagonals' distances in |dx| + |dy|, from the one after the first straight.
 */
struct RingShape {
	int cx;
	int cy;
	std::array<int, 4> reach;
	std::array<int, 4> cut;

	/** Whether every straight keeps a tile either side of its middle and every diagonal a step. */
	bool Fits() const
	{
		for (int k = 0; k < 4; k++) {
			const int before = this->cut[(k + 3) % 4] - this->reach[k] - 1;
			const int after = this->cut[k] - this->reach[k] - 1;
			if (before < 1 || after < 1 || this->reach[k] + this->reach[(k + 1) % 4] - this->cut[k] < 2) return false;
		}
		const int most = *std::ranges::max_element(this->reach);
		return this->cx - most >= 3 && this->cy - most >= 3 && this->cx + most < static_cast<int>(Map::SizeX()) - 3 && this->cy + most < static_cast<int>(Map::SizeY()) - 3;
	}
};

/** A city's ring as LayRing laid it, its tiles in order round with a bridge's span included, for the ring boulevard (DESIGN.md Ring boulevards). */
struct LaidRing {
	TownID town;
	std::vector<TileIndex> tiles;
	bool closed = true;    ///< Every way round was laid and the tiles close into one loop.
	bool enclosed = false; ///< Its inside is marked in _ring_inside.
	RingShape shape{};     ///< The octagon it was planned on.
};

/** The rings LayRing laid, kept until the ring step lays their boulevards. */
std::vector<LaidRing> _rings;
/** Per tile, the number of the ring on it in _rings shifted up 16 bits and its place along that ring, else NO_RING. */
std::vector<uint32_t> _ring_slot;
constexpr uint32_t NO_RING = UINT32_MAX;
/** Per tile, whether it lies inside a closed ring, where no avenue goes. */
std::vector<bool> _ring_inside;
/** Ring places either side of an arm's aim where it can join the ring. */
constexpr uint RING_ARM_REACH = 4;
/** Per tile, whether it lies 1 to RING_BAND_REACH tiles off a ring, where the median and the second ring will run, and the tile beside them. */
std::vector<bool> _ring_band;
/** How far off a ring its band reaches: the second ring runs 2 tiles off, and a road beside it runs alongside. */
constexpr uint RING_BAND_REACH = 3;
/** What a road pays to turn in a ring's band, so it meets the ring square on and crosses the median straight. */
constexpr int RING_BAND_TURN_COST = 40;
/** What a road pays to step from one band tile to another, so it crosses the band rather than run along beside the ring. */
constexpr int RING_BAND_STEP_COST = STEP_COST;

/**
 * The path search's tables per node, kept between searches and freed after the pass. A search puts back only the nodes it
 * wrote, since `Straighten` runs many short searches over boxes far larger than they visit.
 */
struct SearchTables {
	std::vector<int32_t> cost;
	std::vector<int32_t> parent;
	std::vector<uint8_t> bridged;
	std::vector<int32_t> written;
	/** Per map tile and piece track for `FindShapeWay`: 0 untested, 1 builds, 2 refused. */
	std::vector<uint8_t> piece_tested;
	std::vector<uint32_t> pieces_written;
	/** Whether the searches share their piece tests, while no road is laid between them. */
	bool pieces_held = false;

	/** Clean tables for a search of @p nodes nodes. */
	void Reset(size_t nodes)
	{
		for (int32_t node : this->written) {
			this->cost[node] = INT32_MAX;
			this->parent[node] = -1;
			this->bridged[node] = 0;
		}
		this->written.clear();
		if (!this->pieces_held) this->ForgetPieces();
		if (this->cost.size() < nodes) {
			this->cost.resize(nodes, INT32_MAX);
			this->parent.resize(nodes, -1);
			this->bridged.resize(nodes, 0);
		}
	}

	/** Drops the piece tests, since a road laid after them may change their answer. */
	void ForgetPieces()
	{
		for (uint32_t piece : this->pieces_written) this->piece_tested[piece] = 0;
		this->pieces_written.clear();
		if (this->piece_tested.size() < Map::Size() * 4) this->piece_tested.resize(Map::Size() * 4, 0);
	}

	/** Sets @p node's cost, noting it for the next reset. */
	void SetCost(int32_t node, int32_t cost)
	{
		if (this->cost[node] == INT32_MAX) this->written.push_back(node);
		this->cost[node] = cost;
	}
};

SearchTables _tables;

DiagDirection DirectionTo(TileIndex from, TileIndex to)
{
	const int dx = static_cast<int>(TileX(to)) - static_cast<int>(TileX(from));
	const int dy = static_cast<int>(TileY(to)) - static_cast<int>(TileY(from));
	if (dx > 0) return DiagDirection::SW;
	if (dx < 0) return DiagDirection::NE;
	return dy > 0 ? DiagDirection::SE : DiagDirection::NW;
}

bool IsOpenLand(TileIndex tile)
{
	return (IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees)) && !IsSteepSlope(GetTileSlope(tile));
}

bool IsSeaSide(TileIndex tile)
{
	return IsTileType(tile, TileType::Water) && (IsCoast(tile) || GetWaterClass(tile) == WaterClass::Sea);
}

/** The tile @p offset places along @p ring from place @p i, round a closed ring, INVALID_TILE past an open one's ends. */
TileIndex RingTile(const LaidRing &ring, size_t i, int offset)
{
	const int count = static_cast<int>(ring.tiles.size());
	int at = static_cast<int>(i) + offset;
	if (ring.closed) {
		at = (at % count + count) % count;
	} else if (at < 0 || at >= count) {
		return INVALID_TILE;
	}
	return ring.tiles[at];
}

/** Places along @p ring between @p a and @p b, the shorter way round on a closed ring. */
uint RingGap(const LaidRing &ring, size_t a, size_t b)
{
	const uint gap = static_cast<uint>(a > b ? a - b : b - a);
	return ring.closed ? std::min<uint>(gap, static_cast<uint>(ring.tiles.size()) - gap) : gap;
}

/**
 * Whether tiles @p at(-2) to @p at(2) run in one line, the middle one flat and its neighbours plain straight road, so a
 * boulevard link there leaves the tiles beyond those neighbours their one-way state (DESIGN.md Ring boulevards).
 */
bool InStraightOfFive(const std::function<TileIndex(int)> &at)
{
	std::array<TileIndex, 5> run;
	for (int k = 0; k < 5; k++) {
		run[k] = at(k - 2);
		if (run[k] == INVALID_TILE) return false;
	}
	for (int k = 0; k < 4; k++) {
		if (DistanceManhattan(run[k], run[k + 1]) != 1 || DirectionTo(run[k], run[k + 1]) != DirectionTo(run[0], run[1])) return false;
	}
	const RoadBits straight = AxisToRoadBits(DiagDirToAxis(DirectionTo(run[0], run[1])));
	for (int k : {1, 3}) {
		if (!IsNormalRoadTile(run[k]) || HasRoadHalfPieces(run[k]) || GetRoadBits(run[k], RoadTramType::Road) != straight) return false;
	}
	return IsNormalRoadTile(run[2]) && GetTileSlope(run[2]) == SLOPE_FLAT;
}

/** The tiles as `x,y` pairs for the map checks' logs. */
std::string TileList(const std::vector<TileIndex> &tiles)
{
	std::string text;
	for (TileIndex tile : tiles) text += fmt::format("{}{},{}", text.empty() ? "" : " ", TileX(tile), TileY(tile));
	return text;
}

/** What a way pays to turn on @p tile, more in a ring's band (DESIGN.md Ring boulevards). */
int TurnCost(TileIndex tile)
{
	return !_ring_band.empty() && _ring_band[tile.base()] ? TURN_COST + RING_BAND_TURN_COST : TURN_COST;
}

/** Whether a way can turn on @p tile: on flat land, as a road turns on a slope only where its slope allows, and never on a diagonal piece. */
bool TurnsOn(TileIndex tile)
{
	return GetTileSlope(tile) == SLOPE_FLAT && !IsRoadHalfPieceTile(tile);
}

/**
 * Whether the lone piece tile @p tile takes a junction whose joint is its edge @p joint, as its art draws it
 * (roads-diagonal-junctions.md Shape across the joint): across the joint the run carries on as a lone piece or no road
 * meets it, and no junction tile meets its other edges.
 */
bool TakesPieceJunction(TileIndex tile, DiagDirection joint)
{
	for (DiagDirection edge : EnumRange(DiagDirection::End)) {
		const TileIndex beyond = TileAddByDiagDir(tile, edge);
		if (!IsValidTile(beyond) || !MayHaveRoad(beyond) || !GetAnyRoadBits(beyond, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(edge)))) continue;
		const bool piece = IsRoadHalfPieceTile(beyond);
		if (piece && IsRoadHalfPieceJunctionTile(beyond)) return false;
		if (edge == joint && (!piece || !HasExactlyOneBit(GetRoadHalfPieces(beyond)))) return false;
	}
	return true;
}

/**
 * Whether a way can step from @p from onto the diagonal piece tile @p to toward @p dir (DESIGN.md Diagonal rings). It
 * meets a lone flat piece square on through its open side, to end there as a T or go on across the run as a crossing,
 * whose second tile it enters through the piece's own end.
 */
bool StepsOntoPiece(TileIndex from, TileIndex to, DiagDirection dir, const WayRequest &req)
{
	const TrackBits pieces = GetRoadHalfPieces(to);
	if (!HasExactlyOneBit(pieces) || IsRoadHalfPieceJunctionTile(to) || GetTileSlope(to) != SLOPE_FLAT) return false;
	const bool through_end = RoadHalfPiecesToRoadBits(pieces).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
	if (!through_end) return TakesPieceJunction(to, dir);
	return IsRoadHalfPieceTile(from) && from != req.start && RoadHalfPiecesToRoadBits(GetRoadHalfPieces(from)).Any(DiagDirToRoadBits(dir)) && TakesPieceJunction(to, ReverseDiagDir(dir));
}

/** Whether a way may run along the road on @p tile: a town's of @p towns, or nobody's. */
bool MayReuseRoad(TileIndex tile, const WayRequest &req)
{
	const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
	if (owner == OWNER_NONE) return true;
	if (owner != OWNER_TOWN) return false;
	if (!IsTileType(tile, TileType::Road) || req.towns[0] == TownID::Invalid()) return true;
	const TownID town = GetTownIndex(tile);
	return town == req.towns[0] || town == req.towns[1];
}

/** Whether a way may use the @p side of @p tile: a road on a slope takes no new junction, so only a side it already has. */
bool KeepsSlopedRoad(TileIndex tile, DiagDirection side)
{
	if (!IsNormalRoadTile(tile) || GetTileSlope(tile) == SLOPE_FLAT) return true;
	return (GetRoadBits(tile, RoadTramType::Road) & DiagDirToRoadBits(side)).Any();
}

/**
 * Whether a road on a tile beside @p tile has a road bit pointing into one of the two sides the piece @p track does not
 * meet. A piece laid there leaves that road a dead end, since a piece's free side takes no road (DESIGN.md Diagonal
 * roads, step 6).
 */
bool RoadMeetsPieceSide(TileIndex tile, Track track)
{
	const RoadBits meets = RoadHalfPiecesToRoadBits(TrackToTrackBits(track));
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		if (meets.Any(DiagDirToRoadBits(side))) continue;
		const TileIndex beside = TileAddByDiagDir(tile, side);
		if (IsValidTile(beside) && GetAnyRoadBits(beside, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(side)))) return true;
	}
	return false;
}

/** The cost of a way stepping from @p from onto @p to toward @p dir, or -1 when it cannot. */
int StepCost(TileIndex from, TileIndex to, DiagDirection dir, const WayRequest &req)
{
	if (!IsValidTile(to) || DistanceFromEdge(to) < 2 || !req.allowed(to)) return -1;
	if (!KeepsSlopedRoad(from, dir) || !KeepsSlopedRoad(to, ReverseDiagDir(dir))) return -1;
	if (IsRoadHalfPieceTile(to) && !StepsOntoPiece(from, to, dir, req)) return -1;
	int cost;
	if (IsTileType(to, TileType::Clear) || IsTileType(to, TileType::Trees)) {
		cost = STEP_COST;
	} else if (IsNormalRoadTile(to) && MayReuseRoad(to, req)) {
		cost = ROAD_STEP_COST;
	} else {
		return -1;
	}
	const Slope slope = GetTileSlope(to);
	if (IsSteepSlope(slope)) return -1;
	if (slope != SLOPE_FLAT) {
		const bool along = IsInclinedSlope(slope) && DiagDirToAxis(GetInclinedSlopeDirection(slope)) == DiagDirToAxis(dir);
		cost += along ? INCLINE_COST : FOUNDATION_COST;
	}
	const int z = GetTileMaxZ(to);
	cost += std::abs(z - GetTileMaxZ(from)) * LEVEL_COST;
	cost += std::max(0, z - req.ceiling) * ALTITUDE_COST;
	if (req.extra) cost += req.extra(to);
	if (!_ring_band.empty() && _ring_band[from.base()] && _ring_band[to.base()]) cost += RING_BAND_STEP_COST;
	return cost;
}

/** A crossing from @p from over the water or along the bridge ahead toward @p dir: its landing tile and its cost. */
struct Span {
	TileIndex landing = INVALID_TILE;
	int cost = 0;
};

Span FindSpan(TileIndex from, DiagDirection dir, const WayRequest &req)
{
	const TileIndex head = TileAddByDiagDir(from, dir);
	if (!IsValidTile(head) || head == req.aim || DistanceFromEdge(head) < 2) return {};
	const bool bridge_head = IsTileType(head, TileType::TunnelBridge);
	/* Most heads lead to no water, so these map reads go before the request's own tests. */
	if (!bridge_head && (!IsOpenLand(head) || !IsTileType(TileAddByDiagDir(head, dir), TileType::Water))) return {};
	if (!req.allowed(head) || !KeepsSlopedRoad(from, dir)) return {};
	if (bridge_head) {
		if (GetTunnelBridgeTransportType(head) != TransportType::Road || GetTunnelBridgeDirection(head) != dir || !MayReuseRoad(head, req)) return {};
		const TileIndex end = GetOtherTunnelBridgeEnd(head);
		const TileIndex landing = TileAddByDiagDir(end, dir);
		const int step = StepCost(end, landing, dir, req);
		if (step < 0) return {};
		return {landing, static_cast<int>(DistanceManhattan(head, end)) * ROAD_STEP_COST + step};
	}
	TileIndex end = TileAddByDiagDir(head, dir);
	int water = 0;
	while (IsValidTile(end) && DistanceFromEdge(end) >= 2 && IsTileType(end, TileType::Water) && req.allowed(end) && water <= MAX_BRIDGE_WATER) {
		end = TileAddByDiagDir(end, dir);
		water++;
	}
	if (water == 0 || water > MAX_BRIDGE_WATER || !IsValidTile(end) || DistanceFromEdge(end) < 2 || !IsOpenLand(end) || end == req.aim || !req.allowed(end)) return {};
	const TileIndex landing = TileAddByDiagDir(end, dir);
	const int step = StepCost(end, landing, dir, req);
	if (step < 0) return {};
	if (!CanBuildTownBridge(head, end, GetTownMainRoadType())) return {};
	return {landing, BRIDGE_COST + (water + 2) * BRIDGE_TILE_COST + step};
}

std::vector<Hop> Straighten(const std::vector<Hop> &way, const WayRequest &req);

/** The cheapest way from the request's start to a tile its goal accepts, as hops, empty when none is found. */
std::vector<Hop> FindWay(const WayRequest &req)
{
	const int sx = TileX(req.start);
	const int sy = TileY(req.start);
	const int ax = TileX(req.aim);
	const int ay = TileY(req.aim);
	const int x0 = std::max(1, std::min(sx, ax) - req.margin);
	const int y0 = std::max(1, std::min(sy, ay) - req.margin);
	const int x1 = std::min<int>(Map::SizeX() - 2, std::max(sx, ax) + req.margin);
	const int y1 = std::min<int>(Map::SizeY() - 2, std::max(sy, ay) + req.margin);
	const int w = x1 - x0 + 1;
	const int h = y1 - y0 + 1;
	const auto in_box = [&](TileIndex tile) {
		const int x = TileX(tile);
		const int y = TileY(tile);
		return x >= x0 && x <= x1 && y >= y0 && y <= y1;
	};
	const auto node_of = [&](TileIndex tile, DiagDirection dir) {
		return ((static_cast<int>(TileY(tile)) - y0) * w + static_cast<int>(TileX(tile)) - x0) * 4 + to_underlying(dir);
	};
	const auto tile_of = [&](int node) { return TileXY(static_cast<uint>(x0 + node / 4 % w), static_cast<uint>(y0 + node / 4 / w)); };
	const bool end_on = req.end_on.tile != INVALID_TILE;
	const TileIndex guess_aim = end_on ? req.end_on.tile : req.aim;
	const auto guess = [&](TileIndex tile) { return static_cast<int>(DistanceManhattan(tile, guess_aim)) * ROAD_STEP_COST * 2; };

	std::vector<int32_t> &cost = _tables.cost;
	std::vector<int32_t> &parent = _tables.parent;
	std::vector<uint8_t> &bridged = _tables.bridged;
	_tables.Reset(static_cast<size_t>(w) * h * 4);
	WayRequest boxed = req;
	boxed.allowed = [&](TileIndex tile) { return in_box(tile) && req.allowed(tile); };

	using Entry = std::tuple<int32_t, int32_t, int32_t>; // f, g, node
	std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const int node = node_of(req.start, dir);
		_tables.SetCost(node, 0);
		open.emplace(guess(req.start), 0, node);
	}
	const auto relax = [&](TileIndex tile, DiagDirection dir, int32_t g, int32_t from, bool bridge) {
		const int node = node_of(tile, dir);
		if (g >= cost[node]) return;
		_tables.SetCost(node, g);
		parent[node] = from;
		bridged[node] = bridge;
		open.emplace(g + guess(tile), g, node);
	};
	/* Refuses a turn on a roadless tile where the census would count a stair. It reads the way's last tiles and the tile
	 * the turn steps onto as laid (DESIGN.md Diagonal roads, step 6), since a road end the way leaves or meets only runs
	 * on once the way is built. */
	const auto turn_makes_stair = [&](int node, DiagDirection out) {
		const TileIndex tile = tile_of(node);
		if (MayHaveRoad(tile)) return false;
		const RoadBits corner = DiagDirToRoadBits(ReverseDiagDir(static_cast<DiagDirection>(node % 4))) | DiagDirToRoadBits(out);
		std::array<PlannedRoadBits, STAIR_REACH + 2> planned{};
		size_t count = 0;
		planned[count++] = {tile, corner};
		const TileIndex onto = TileAddByDiagDir(tile, out);
		const RoadBits onto_road = IsNormalRoadTile(onto) ? GetRoadBits(onto, RoadTramType::Road) : ROAD_NONE;
		planned[count++] = {onto, onto_road | DiagDirToRoadBits(ReverseDiagDir(out))};
		/* The census walk stops at a roadless tile the way does not turn on, so with no road or turn of the way in reach it finds no corner. */
		bool may_meet = MayHaveRoad(onto);
		int child = node;
		for (; count <= STAIR_REACH + 1 && !bridged[child] && parent[child] >= 0; child = parent[child]) {
			const int at = parent[child];
			const TileIndex at_tile = tile_of(at);
			RoadBits bits = DiagDirToRoadBits(static_cast<DiagDirection>(child % 4));
			if (IsNormalRoadTile(at_tile)) bits |= GetRoadBits(at_tile, RoadTramType::Road);
			if (at_tile != req.start) bits |= DiagDirToRoadBits(ReverseDiagDir(static_cast<DiagDirection>(at % 4)));
			planned[count++] = {at_tile, bits};
			may_meet |= MayHaveRoad(at_tile) || (at_tile != req.start && at % 4 != child % 4);
		}
		if (count <= STAIR_REACH + 1) may_meet = true;
		if (!may_meet) return false;
		return FindCornerPartners(tile, corner, std::span(planned.data(), count)).Zigzags();
	};
	int expansions = 0;
	int found = -1;
	while (!open.empty()) {
		const auto [f, g, node] = open.top();
		open.pop();
		if (g != cost[node]) continue;
		const TileIndex tile = tile_of(node);
		const DiagDirection came = static_cast<DiagDirection>(node % 4);
		if (end_on && tile == req.end_on.tile) {
			if (came != req.end_on.arrive) continue;
			found = node;
			break;
		}
		if (!end_on && tile != req.start && req.goal(tile)) {
			found = node;
			break;
		}
		if (++expansions > MAX_EXPANSIONS) break;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (dir == ReverseDiagDir(came)) continue;
			if (dir != came && tile != req.start && (!TurnsOn(tile) || turn_makes_stair(node, dir))) continue;
			const int turn = dir == came ? 0 : TurnCost(tile);
			const TileIndex next = TileAddByDiagDir(tile, dir);
			const int step = StepCost(tile, next, dir, boxed);
			if (step >= 0) relax(next, dir, g + step + turn, node, false);
			const Span span = FindSpan(tile, dir, boxed);
			if (span.landing != INVALID_TILE) relax(span.landing, dir, g + span.cost + turn, node, true);
		}
	}
	std::vector<Hop> way;
	if (found < 0) return way;
	for (int node = found; node >= 0; node = parent[node]) way.push_back({tile_of(node), bridged[node] != 0});
	std::ranges::reverse(way);
	return req.straighten ? Straighten(way, boxed) : way;
}

/**
 * The first junction tile of @p way whose shape breaks the rule its build checks (roads-diagonal-junctions.md Shape
 * across the joint), with the way's own tiles laid, else INVALID_TILE. TakesPieceJunction reads only the map before it.
 */
TileIndex BrokenJunction(const std::vector<Hop> &way)
{
	std::vector<std::pair<size_t, DiagDirection>> junctions;
	const size_t last = way.size() - 1;
	for (size_t h = 1; h < way.size(); h++) {
		const TileIndex tile = way[h].tile;
		if (way[h].bridged || !IsRoadHalfPieceTile(tile)) continue;
		const DiagDirection joint = DirectionTo(way[h - 1].tile, tile);
		if (RoadHalfPiecesToRoadBits(GetRoadHalfPieces(tile)).Any(DiagDirToRoadBits(ReverseDiagDir(joint)))) continue;
		junctions.emplace_back(h, joint);
		if (h == last) continue;
		/* Across the joint the way's next tile is a piece, as a crossing, or a flat plain straight of the joint's axis. */
		const TileIndex across = way[h + 1].tile;
		if (way[h + 1].bridged) return tile;
		if (IsRoadHalfPieceTile(across)) continue;
		if (h + 1 == last || GetTileSlope(across) != SLOPE_FLAT || DirectionTo(across, way[h + 2].tile) != joint) return tile;
		if (!IsOpenLand(across) && (!IsNormalRoadTile(across) || GetRoadBits(across, RoadTramType::Road).Reset(AxisToRoadBits(DiagDirToAxis(joint))).Any())) return tile;
	}
	for (size_t a = 0; a < junctions.size(); a++) {
		for (size_t b = a + 1; b < junctions.size(); b++) {
			const TileIndex ta = way[junctions[a].first].tile;
			const TileIndex tb = way[junctions[b].first].tile;
			if (DistanceManhattan(ta, tb) != 1) continue;
			const DiagDirection edge = DirectionTo(ta, tb);
			if (edge != junctions[a].second && ReverseDiagDir(edge) != junctions[b].second) return ta;
		}
	}
	return INVALID_TILE;
}

/** A plain road end a way starts from or joins: the heading its road carries on in, and its straight stretch. */
struct RoadEnd {
	DiagDirection heading = DiagDirection::Invalid;
	int run = 0;
};

RoadEnd RoadEndOn(TileIndex tile);

/**
 * The road bits @p way lays on its tiles, as LayWay builds them, for the stair test. A piece in a run is left out, since
 * it is neither a corner nor a straight, and a lone piece reads as the stock corner it draws.
 */
std::vector<PlannedRoadBits> PlannedWayBits(const std::vector<Hop> &way)
{
	std::vector<PlannedRoadBits> planned;
	const size_t last = way.size() - 1;
	const auto is_piece = [&](size_t h) { return way[h].piece != INVALID_TRACK; };
	for (size_t h = 0; h < way.size(); h++) {
		const TileIndex tile = way[h].tile;
		if (is_piece(h)) {
			const bool lone = (h == 0 || !is_piece(h - 1)) && (h == last || !is_piece(h + 1));
			if (lone) planned.push_back({tile, RoadHalfPiecesToRoadBits(TrackToTrackBits(way[h].piece))});
			continue;
		}
		RoadBits bits = IsNormalRoadTile(tile) ? GetRoadBits(tile, RoadTramType::Road) : ROAD_NONE;
		if (h > 0) bits |= DiagDirToRoadBits(DirectionTo(tile, way[h - 1].tile));
		if (h < last) bits |= DiagDirToRoadBits(DirectionTo(tile, way[h + 1].tile));
		planned.push_back({tile, bits});
	}
	return planned;
}

/**
 * The tiles a search keeps off when @p way, once laid, leaves a main road stair the road runs census counts (DESIGN.md
 * Diagonal roads, step 6), else none. Two stairs count, as growth's MainStepMakesStair reads a step: a new
 * staircase with a corner on a main road, and a street staircase already there whose corner the way makes main. The
 * tiles a search may keep off are the stair's corners on the way, the way's second tile standing in for the start.
 * When neither corner is on the way, it is the way's straight tile between them.
 */
std::vector<TileIndex> WayStairTiles(const std::vector<Hop> &way)
{
	if (way.size() < 2) return {};
	const std::vector<PlannedRoadBits> planned = PlannedWayBits(way);
	const auto on_way = [&way](TileIndex tile) { return std::ranges::any_of(way, [tile](const Hop &hop) { return hop.tile == tile; }); };
	const auto keep_off = [&](const StairPair &stair) {
		std::vector<TileIndex> tiles;
		for (const Hop &hop : way) {
			if (hop.tile == stair.corner || hop.tile == stair.partner) tiles.push_back(hop.tile == way[0].tile ? way[1].tile : hop.tile);
		}
		if (!tiles.empty()) return tiles;
		const TileArea between(stair.corner, stair.partner);
		const auto inside = std::ranges::find_if(way, [&between](const Hop &hop) { return between.Contains(hop.tile); });
		return std::vector<TileIndex>{inside != way.end() && inside != way.begin() ? inside->tile : way[1].tile};
	};
	for (const StairPair &stair : NewStairs(planned)) {
		if (on_way(stair.corner) || on_way(stair.partner) || IsTownMainRoadTile(stair.corner) || IsTownMainRoadTile(stair.partner)) return keep_off(stair);
	}
	for (const PlannedRoadBits &plan : planned) {
		if (IsTownMainRoadTile(plan.tile)) continue;
		for (RoadBits corner : RoadCornersOf(plan.tile, planned)) {
			if (corner == ROAD_NONE) break;
			for (TileIndex partner : FindCornerPartners(plan.tile, corner, planned).zigzag) {
				if (partner != INVALID_TILE) return keep_off({plan.tile, partner});
			}
		}
	}
	return {};
}

/** Times FindStairlessWay looks again with a stair tile kept off. */
constexpr int STAIR_RETRIES = 2;

/**
 * @p find for @p request. When the found way leaves a main road stair, the search runs again with that stair's tile
 * kept off (WayStairTiles). When both of the stair's corners are on the way, the retry keeps off the corner
 * whose search finds a way with no stair, else the corner whose search finds the shorter way. The found way is the
 * test, since a turn's stair depends on the path behind it, which the search's states do not hold. A way whose first
 * goal is a plain road end looks again only for that end, entered end-on, so dodging the stair never leaves the end
 * it was meant to join as a dead end.
 * When every look still leaves one, the first way found is laid, since a missing main road costs more than a stair.
 */
std::vector<Hop> FindStairlessWay(const WayRequest &request, const std::function<std::vector<Hop>(const WayRequest &)> &find)
{
	std::set<TileIndex> refused;
	WayRequest req = request;
	req.allowed = [&](TileIndex tile) { return !refused.contains(tile) && request.allowed(tile); };
	std::vector<Hop> first;
	std::vector<Hop> found;
	TileIndex entry = INVALID_TILE;
	for (int round = 0; round <= STAIR_RETRIES; round++) {
		std::vector<Hop> way = found.empty() ? find(req) : std::move(found);
		found.clear();
		std::vector<TileIndex> stairs = WayStairTiles(way);
		if (stairs.empty()) return way.empty() ? first : way;
		/* A refused goal tile leaves the next search nothing to reach, so the tile before it is kept off. */
		for (TileIndex &stair : stairs) {
			if (stair == way.back().tile) stair = way[way.size() - 2].tile;
		}
		if (first.empty()) {
			first = std::move(way);
			const TileIndex end = first.back().tile;
			const DiagDirection heading = RoadEndOn(end).heading;
			const TileIndexDiffC ahead = heading == DiagDirection::Invalid ? TileIndexDiffC{0, 0} : TileIndexDiffCByDiagDir(heading);
			const TileIndex front = heading == DiagDirection::Invalid ? INVALID_TILE : TileAddWrap(end, ahead.x, ahead.y);
			/* A way along the end's road never leaves it a stub.
			 * An end whose front tile refuses the step in cannot be joined end-on. */
			const bool from_side = front != INVALID_TILE && DiagdirBetweenTiles(first[first.size() - 2].tile, end) != heading;
			if (from_side && StepCost(front, end, ReverseDiagDir(heading), req) >= 0) {
				req.end_on = {end, ReverseDiagDir(heading)};
				entry = front;
			}
		}
		/* An end entered end-on is entered from one tile, so a stair there cannot be dodged. */
		std::erase_if(stairs, [&](TileIndex stair) { return stair == first.front().tile || stair == entry || refused.contains(stair); });
		if (stairs.empty() || round == STAIR_RETRIES) break;
		TileIndex stair = stairs[0];
		if (stairs.size() > 1 && stairs[0] != stairs[1]) {
			refused.insert(stairs[0]);
			std::vector<Hop> way_a = find(req);
			refused.erase(stairs[0]);
			refused.insert(stairs[1]);
			std::vector<Hop> way_b = find(req);
			refused.erase(stairs[1]);
			const bool clean_a = !way_a.empty() && WayStairTiles(way_a).empty();
			const bool clean_b = !way_b.empty() && WayStairTiles(way_b).empty();
			const bool shorter_b = way_a.empty() || way_b.size() < way_a.size();
			const bool take_b = !way_b.empty() && (clean_b != clean_a ? clean_b : shorter_b);
			stair = take_b ? stairs[1] : stairs[0];
			found = take_b ? std::move(way_b) : std::move(way_a);
			if (found.empty()) break;
		}
		refused.insert(stair);
	}
	return first;
}

/** Times FindShapedWay looks again with a broken junction tile kept off. */
constexpr int JUNCTION_RETRIES = 4;

/** Adds the road bit toward @p dir on @p tile for @p town, in the main road type. */
bool AddMainRoadBit(TileIndex tile, DiagDirection dir, TownID town)
{
	const RoadBits bits = DiagDirToRoadBits(dir);
	if (IsTileType(tile, TileType::TunnelBridge)) return true;
	if ((GetAnyRoadBits(tile, RoadTramType::Road, true) & bits).Any()) {
		MakeMainRoadTile(tile);
		return true;
	}
	const DoCommandFlags flags{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	if (Command<Commands::BuildRoad>::Do(flags, tile, bits, GetTownMainRoadType(), {}, town, BuildRoadFlags::None).Failed()) return false;
	MakeMainRoadTile(tile);
	return true;
}

/** Lays @p hop's diagonal piece as the town, false where it is refused, so the way takes plain road there. */
bool LayHopPiece(const Hop &hop)
{
	const DoCommandFlags execute{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	if (Command<Commands::BuildDiagonalRoad>::Do(execute, hop.tile, hop.tile, GetTownMainRoadType(), hop.piece, false, false, false).Succeeded()) return true;
	Debug(map, 2, "Town way: piece at {},{} refused, laid as plain road", TileX(hop.tile), TileY(hop.tile));
	return false;
}

/** Whether a way stepping toward @p dir onto @p tile ends there as a T on a diagonal run: a lone piece entered by its open side. */
bool EndsOnRun(TileIndex tile, DiagDirection dir)
{
	if (!IsRoadHalfPieceTile(tile) || IsRoadHalfPieceJunctionTile(tile) || !HasExactlyOneBit(GetRoadHalfPieces(tile))) return false;
	return !RoadHalfPiecesToRoadBits(GetRoadHalfPieces(tile)).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/** The tiles where a laid way ends as a T on a run, which LayTeeStubs turns into 90 degree stubs once links are laid. */
std::vector<TileIndex> _run_tees;

/**
 * Builds the way @p way in order as main road, its tiles owned by @p owner's pick. Stops where a piece will not build,
 * so nothing past a break is laid. A way ending as a T on a run notes it in _run_tees.
 * @param lay_piece Lays a hop's diagonal piece as the way reaches it, false where it is refused and takes plain road.
 * @return Whether the whole way was built.
 */
bool LayWay(const std::vector<Hop> &way, const std::function<TownID(TileIndex)> &owner, const std::function<bool(const Hop &)> &lay_piece = LayHopPiece)
{
	_stats.ways++;
	if (way.empty()) {
		_stats.failed++;
		return false;
	}
	std::vector<int8_t> piece_laid(way.size(), -1);
	const auto is_piece = [&](size_t h) {
		if (!lay_piece || way[h].piece == INVALID_TRACK) return false;
		if (piece_laid[h] < 0) piece_laid[h] = lay_piece(way[h]) ? 1 : 0;
		return piece_laid[h] == 1;
	};
	for (size_t i = 1; i < way.size(); i++) {
		const TileIndex from = way[i - 1].tile;
		const TileIndex to = way[i].tile;
		const DiagDirection dir = DirectionTo(from, to);
		if (way[i].bridged) {
			const TileIndex head = TileAddByDiagDir(from, dir);
			const TileIndex end = TileAddByDiagDir(to, ReverseDiagDir(dir));
			if (!IsTileType(head, TileType::TunnelBridge)) {
				if (!BuildTownBridge(head, end, GetTownMainRoadType())) {
					Debug(map, 2, "Way broken off: bridge {},{} to {},{} refused", TileX(head), TileY(head), TileX(end), TileY(end));
					_stats.broken++;
					return false;
				}
				_stats.bridges++;
			}
		}
		const bool from_laid = is_piece(i - 1) || AddMainRoadBit(from, dir, owner(from));
		const bool tee = i + 1 == way.size() && !way[i].bridged && EndsOnRun(to, dir);
		if (!from_laid || !(is_piece(i) || AddMainRoadBit(to, ReverseDiagDir(dir), owner(to)))) {
			Debug(map, 2, "Way broken off: {},{} to {},{} refused", TileX(from), TileY(from), TileX(to), TileY(to));
			_stats.broken++;
			return false;
		}
		if (tee) _run_tees.push_back(to);
		_stats.tiles++;
	}
	return true;
}

/** FindWay for @p request, or @p find, looking again off each junction tile whose shape the found way would break. */
std::vector<Hop> FindShapedWay(const WayRequest &request, const std::function<std::vector<Hop>(const WayRequest &)> &find = FindWay)
{
	std::set<TileIndex> refused;
	WayRequest req = request;
	req.allowed = [&](TileIndex tile) { return !refused.contains(tile) && request.allowed(tile); };
	for (int round = 0; round < JUNCTION_RETRIES; round++) {
		std::vector<Hop> way = find(req);
		if (way.empty()) return way;
		const TileIndex broken = BrokenJunction(way);
		if (broken == INVALID_TILE) return way;
		refused.insert(broken);
	}
	return {};
}

/** The half-tile track whose piece meets the edges @p a and @p b of a tile, two edges at one corner. */
Track PieceMeeting(DiagDirection a, DiagDirection b)
{
	const TrackBits both = RoadHalfPiecesMeeting(DiagDirToRoadBits(a)) & RoadHalfPiecesMeeting(DiagDirToRoadBits(b));
	return FindFirstTrack(both);
}

/** The edge of the piece on @p piece other than @p edge. */
DiagDirection OtherPieceEdge(Track piece, DiagDirection edge)
{
	const RoadBits bits = RoadHalfPiecesToRoadBits(TrackToTrackBits(piece));
	for (DiagDirection other : EnumRange(DiagDirection::End)) {
		if (other != edge && bits.Any(DiagDirToRoadBits(other))) return other;
	}
	return DiagDirection::Invalid;
}

/** Ring way costs (DESIGN.md Diagonal rings), in tenths of a plain tile's step. */
constexpr int RING_BEND_COST = 20;    ///< A 45 degree bend, where a diagonal piece run spreads into a straight.
constexpr int RING_CORNER_COST = 200; ///< A grid corner, so a ring way turns one only where no bend fits.
constexpr int RING_SHORT_COST = 80;   ///< Each tile a stretch between two turns falls short of RING_STRETCH_MIN.
constexpr int RING_STRETCH_MIN = 3;

/** How a ring way crosses a tile: plain straight road, a diagonal piece, or a plain grid corner. */
enum class RingForm : uint8_t { Straight, Piece, Corner };

/** A ring way on a tile: its step in, its step out, its form and the tiles of its stretch so far, up to RING_STRETCH_MIN. */
struct RingStep {
	DiagDirection in;
	DiagDirection out;
	RingForm form;
	int run;
};

/** Search states per tile: step in, step out, corner or not, and the stretch so far. */
constexpr int RING_STATES = 4 * 4 * 2 * RING_STRETCH_MIN;

int RingStateOf(const RingStep &step)
{
	return ((to_underlying(step.in) * 4 + to_underlying(step.out)) * 2 + (step.form == RingForm::Corner)) * RING_STRETCH_MIN + step.run - 1;
}

RingStep RingStepOf(int state)
{
	const int run = state % RING_STRETCH_MIN + 1;
	state /= RING_STRETCH_MIN;
	const bool corner = state % 2 != 0;
	state /= 2;
	const DiagDirection out = static_cast<DiagDirection>(state % 4);
	const DiagDirection in = static_cast<DiagDirection>(state / 4);
	return {in, out, corner ? RingForm::Corner : in == out ? RingForm::Straight : RingForm::Piece, run};
}

/**
 * The joint from @p from onto the next tile in @p form, leaving it toward @p out (DESIGN.md Diagonal rings): a diagonal
 * run goes on or spreads into a straight, a straight bends into a run or turns a grid corner.
 * @return The joint's cost and the next tile's stretch, the cost -1 where the joint would kink.
 */
std::pair<int, int> RingJoint(const RingStep &from, RingForm form, DiagDirection out)
{
	const DiagDirection in = from.out;
	if (out == ReverseDiagDir(in) || (form == RingForm::Straight) != (out == in)) return {-1, 0};
	int turn = 0;
	if (from.form == RingForm::Piece) {
		if (form == RingForm::Piece && out != from.in) return {-1, 0};
		/* A grid corner on a run's end kinks, so it is the last resort of all. */
		if (form == RingForm::Corner) turn = 2 * RING_CORNER_COST;
		if (form == RingForm::Straight) turn = RING_BEND_COST;
	} else if (form == RingForm::Piece) {
		turn = RING_BEND_COST;
	} else if (form == RingForm::Corner) {
		turn = RING_CORNER_COST;
	}
	if (turn == 0) return {0, std::min(from.run + 1, RING_STRETCH_MIN)};
	return {turn + std::max(0, RING_STRETCH_MIN - from.run) * RING_SHORT_COST, 1};
}

/**
 * A shape way's ends. The start's step in, DiagDirection::Invalid for any, and out when it is a piece or fixed. The
 * goal's step out, DiagDirection::Invalid for any, and in when it is a piece, with run the stretch from it on.
 */
struct ShapeWayEnds {
	RingStep start;
	RingStep goal;
	bool open_goal = false;  ///< Whether the goal is open land the way goes straight on from: it pays its step and takes no grid corner.
	int32_t cap = INT32_MAX; ///< The cost past which no way is wanted, so a search that cannot beat it stops early.
};

/**
 * Tiles the stretch round @p goal falls short of RING_STRETCH_MIN, the way arriving in @p form with @p run tiles. A turn
 * at the goal leaves the ring's stretch beyond it. A way that goes on through it joins that stretch, and a short run of
 * pieces there between two bends is an S, as after a bridge a row off the ring's.
 */
int GoalShortTiles(int run, RingForm form, const RingStep &goal)
{
	if (goal.run >= RING_STRETCH_MIN) return 0;
	if (run == 1 || form == RingForm::Corner) return RING_STRETCH_MIN - goal.run;
	return std::max(0, RING_STRETCH_MIN - (run + goal.run - 1));
}

/**
 * The cheapest way from the request's start to its aim over straights and diagonal piece runs (DESIGN.md Diagonal
 * rings), for ring fallbacks and Straighten. It turns 45 degrees at a time where a run meets a straight, and a grid
 * corner only where nothing else fits. Each piece is tested as the town lays it, so a found way lays whole.
 * @param req The request, its extra cost per tile included.
 * @param ends The steps fixed at the start and the aim.
 * @param[out] found_cost The found way's cost, when not null.
 * @return The way, empty when none is found.
 */
std::vector<Hop> FindShapeWay(const WayRequest &req, const ShapeWayEnds &ends, int32_t *found_cost = nullptr)
{
	const int sx = TileX(req.start);
	const int sy = TileY(req.start);
	const int ax = TileX(req.aim);
	const int ay = TileY(req.aim);
	const int x0 = std::max(1, std::min(sx, ax) - req.margin);
	const int y0 = std::max(1, std::min(sy, ay) - req.margin);
	const int x1 = std::min<int>(Map::SizeX() - 2, std::max(sx, ax) + req.margin);
	const int y1 = std::min<int>(Map::SizeY() - 2, std::max(sy, ay) + req.margin);
	const int w = x1 - x0 + 1;
	const int h = y1 - y0 + 1;
	const auto in_box = [&](TileIndex tile) {
		const int x = TileX(tile);
		const int y = TileY(tile);
		return x >= x0 && x <= x1 && y >= y0 && y <= y1;
	};
	const auto cell_of = [&](TileIndex tile) { return (static_cast<int>(TileY(tile)) - y0) * w + static_cast<int>(TileX(tile)) - x0; };
	const auto node_of = [&](TileIndex tile, const RingStep &step) { return cell_of(tile) * RING_STATES + RingStateOf(step); };
	const auto tile_of = [&](int node) { return TileXY(static_cast<uint>(x0 + node / RING_STATES % w), static_cast<uint>(y0 + node / RING_STATES / w)); };
	const auto guess = [&](TileIndex tile) { return static_cast<int>(DistanceManhattan(tile, req.aim)) * ROAD_STEP_COST * 2; };

	std::vector<int32_t> &cost = _tables.cost;
	std::vector<int32_t> &parent = _tables.parent;
	std::vector<uint8_t> &bridged = _tables.bridged;
	_tables.Reset(static_cast<size_t>(w) * h * RING_STATES);
	WayRequest boxed = req;
	boxed.allowed = [&](TileIndex tile) { return in_box(tile) && req.allowed(tile); };

	const RoadType rt = GetTownMainRoadType();
	const auto piece_builds = [&](TileIndex tile, Track track) {
		const uint32_t piece = tile.base() * 4 + (track - TRACK_UPPER);
		uint8_t &tested = _tables.piece_tested[piece];
		if (tested == 0) {
			const DoCommandFlags test{DoCommandFlag::Auto, DoCommandFlag::NoWater};
			tested = !RoadMeetsPieceSide(tile, track) && Command<Commands::BuildDiagonalRoad>::Do(test, tile, tile, rt, track, false, false, false).Succeeded() ? 1 : 2;
			_tables.pieces_written.push_back(piece);
		}
		return tested == 1;
	};
	/* The cost of a piece on @p to, stepped onto from @p from toward @p dir, before its own track is tested, or -1 when refused. */
	const auto piece_cost = [&](TileIndex from, TileIndex to, DiagDirection dir) {
		if (!IsValidTile(to) || DistanceFromEdge(to) < 2 || !boxed.allowed(to) || !IsOpenLand(to) || !KeepsSlopedRoad(from, dir)) return -1;
		const int z = GetTileMaxZ(to);
		int step = STEP_COST + (GetTileSlope(to) == SLOPE_FLAT ? 0 : FOUNDATION_COST);
		step += std::abs(z - GetTileMaxZ(from)) * LEVEL_COST + std::max(0, z - req.ceiling) * ALTITUDE_COST;
		if (req.extra) step += req.extra(to);
		return step;
	};

	using Entry = std::tuple<int32_t, int32_t, int32_t>; // f, g, node
	std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
	const auto relax = [&](TileIndex tile, const RingStep &step, int32_t g, int32_t from, bool bridge) {
		const int node = node_of(tile, step);
		if (g >= cost[node] || g + static_cast<int32_t>(DistanceManhattan(tile, req.aim)) * ROAD_STEP_COST > ends.cap) return;
		_tables.SetCost(node, g);
		parent[node] = from;
		bridged[node] = bridge;
		open.emplace(g + guess(tile), g, node);
	};
	const RingStep &start = ends.start;
	const RingStep &goal = ends.goal;
	for (DiagDirection out : EnumRange(DiagDirection::End)) {
		if (start.out != DiagDirection::Invalid && out != start.out) continue;
		const DiagDirection in = start.in == DiagDirection::Invalid ? out : start.in;
		if (out == ReverseDiagDir(in) || (out != in && start.form != RingForm::Piece && !TurnsOn(req.start))) continue;
		const RingForm form = start.form == RingForm::Piece ? RingForm::Piece : out == in ? RingForm::Straight : RingForm::Corner;
		const int behind = form == RingForm::Corner ? RING_CORNER_COST + std::max(0, RING_STRETCH_MIN - start.run) * RING_SHORT_COST : 0;
		relax(req.start, {in, out, form, form == RingForm::Corner ? 1 : start.run}, behind, -1, false);
	}
	int expansions = 0;
	int found = -1;
	while (!open.empty()) {
		const auto [f, g, node] = open.top();
		open.pop();
		if (g != cost[node]) continue;
		const TileIndex tile = tile_of(node);
		if (tile == req.aim) {
			found = node;
			break;
		}
		if (++expansions > MAX_EXPANSIONS) break;
		const RingStep step = RingStepOf(node % RING_STATES);
		const TileIndex next = TileAddByDiagDir(tile, step.out);
		if (next == req.aim) {
			/* The goal's form is set by the way beyond it, and a turn onto it shortens the stretch from it on. */
			const DiagDirection goal_out = goal.out == DiagDirection::Invalid ? step.out : goal.out;
			const RingForm form = goal.form == RingForm::Piece ? RingForm::Piece : step.out == goal_out ? RingForm::Straight : RingForm::Corner;
			const bool fits = KeepsSlopedRoad(tile, step.out) && (goal.form == RingForm::Piece ? step.out == goal.in : form != RingForm::Corner || TurnsOn(next));
			const auto [turn, run] = RingJoint(step, form, goal_out);
			const int enter = ends.open_goal ? StepCost(tile, next, step.out, boxed) : ROAD_STEP_COST;
			if (fits && turn >= 0 && enter >= 0 && !(ends.open_goal && form == RingForm::Corner)) {
				relax(next, {step.out, goal_out, form, run}, g + enter + turn + GoalShortTiles(run, form, goal) * RING_SHORT_COST, node, false);
			}
		} else if (next != req.start) {
			/* Stepping onto next costs the same whatever way on it takes, so each kind of step is worked out once. */
			std::optional<int> plain;
			std::optional<int> piece;
			for (DiagDirection out : EnumRange(DiagDirection::End)) {
				for (RingForm form : {RingForm::Straight, RingForm::Piece, RingForm::Corner}) {
					const auto [turn, run] = RingJoint(step, form, out);
					if (turn < 0) continue;
					int enter;
					if (form == RingForm::Piece) {
						if (!piece.has_value()) piece = piece_cost(tile, next, step.out);
						if (*piece < 0 || !piece_builds(next, PieceMeeting(ReverseDiagDir(step.out), out))) continue;
						enter = *piece;
					} else {
						if (form == RingForm::Corner && !TurnsOn(next)) continue;
						if (!plain.has_value()) plain = StepCost(tile, next, step.out, boxed);
						enter = *plain;
					}
					if (enter < 0) continue;
					relax(next, {step.out, out, form, run}, g + enter + turn, node, false);
				}
			}
		}
		if (step.form == RingForm::Piece) continue;
		const Span span = FindSpan(tile, step.out, boxed);
		if (span.landing == INVALID_TILE || span.landing == req.aim || span.landing == req.start) continue;
		for (DiagDirection out : EnumRange(DiagDirection::End)) {
			if (out == ReverseDiagDir(step.out) || (out != step.out && !TurnsOn(span.landing))) continue;
			const bool corner = out != step.out;
			relax(span.landing, {step.out, out, corner ? RingForm::Corner : RingForm::Straight, corner ? 1 : RING_STRETCH_MIN}, g + span.cost + (corner ? RING_CORNER_COST : 0), node, true);
		}
	}
	std::vector<Hop> way;
	if (found < 0) return way;
	if (found_cost != nullptr) *found_cost = cost[found];
	for (int node = found; node >= 0; node = parent[node]) {
		const RingStep step = RingStepOf(node % RING_STATES);
		const bool end = node == found || parent[node] < 0;
		const Track piece = step.form == RingForm::Piece && !end ? PieceMeeting(ReverseDiagDir(step.in), step.out) : INVALID_TRACK;
		way.push_back({tile_of(node), bridged[node] != 0, piece});
	}
	std::ranges::reverse(way);
	return way;
}

/** A run of a way: its hops, both ends included, and its cost. */
struct Run {
	std::vector<Hop> hops;
	int cost = -1;
};

/**
 * The cheapest way from @p from to @p to over straights and diagonal piece runs in the box between them, for
 * Straighten: a 45 degree stretch comes out as a run, a near 45 one as a straight and a run with one bend.
 * @param ends The straights the way leaves @p from on and goes on from @p to on, each with its stretch.
 * @param req The way's request.
 * @return The run, its cost -1 when none is found.
 */
Run ShapeRun(TileIndex from, TileIndex to, const ShapeWayEnds &ends, const WayRequest &req)
{
	WayRequest box = req;
	box.start = from;
	box.aim = to;
	box.margin = 1;
	Run run;
	int32_t cost = -1;
	run.hops = FindShapeWay(box, ends, &cost);
	if (!run.hops.empty()) run.cost = cost;
	return run;
}

/** How many tiles of plain way run straight toward @p dir into hop @p end of @p way from behind, at most RING_STRETCH_MIN. */
int StraightBehind(const std::vector<Hop> &way, size_t end, DiagDirection dir)
{
	int run = 1;
	for (size_t k = end; k > 0 && run < RING_STRETCH_MIN; k--, run++) {
		/* A bridge's ramp holds the road straight, as FindShapeWay counts a landing. */
		if (way[k].bridged) return RING_STRETCH_MIN;
		if (way[k - 1].piece != INVALID_TRACK || DirectionTo(way[k - 1].tile, way[k].tile) != dir) break;
	}
	return run;
}

/** Whether the run @p line past its start steps onto a tile of the laid way @p laid or of @p way past hop @p j. */
bool RevisitsWay(const std::vector<Hop> &line, const std::vector<Hop> &laid, const std::vector<Hop> &way, size_t j)
{
	std::set<TileIndex> taken;
	for (const Hop &hop : laid) taken.insert(hop.tile);
	for (size_t k = j + 1; k < way.size(); k++) taken.insert(way[k].tile);
	for (size_t k = 1; k < line.size(); k++) {
		if (!taken.insert(line[k].tile).second) return true;
	}
	return false;
}

/**
 * Per hop of @p way, what its grid corner pays in a shape way when the stretch before it is short, as RingJoint prices
 * it, else 0. A stair's corners after its first pay, so a run of pieces replaces a stair (DESIGN.md Diagonal roads, step
 * 6), while a lone corner between long stretches pays nothing and a run must still win on its steps there.
 */
std::vector<int> StairCredit(const std::vector<Hop> &way)
{
	std::vector<int> credit(way.size(), 0);
	int run = RING_STRETCH_MIN;
	for (size_t k = 1; k + 1 < way.size(); k++) {
		if (way[k].bridged) {
			run = RING_STRETCH_MIN;
			continue;
		}
		if (DirectionTo(way[k - 1].tile, way[k].tile) == DirectionTo(way[k].tile, way[k + 1].tile)) {
			run = std::min(run + 1, RING_STRETCH_MIN);
			continue;
		}
		if (run < RING_STRETCH_MIN) credit[k] = RING_CORNER_COST + (RING_STRETCH_MIN - run) * RING_SHORT_COST;
		run = 1;
	}
	return credit;
}

/** Whether the run @p line lays a piece in a ring's band, where the ring's median and second ring go. */
bool PiecesInRingBand(const std::vector<Hop> &line)
{
	if (_ring_band.empty()) return false;
	return std::ranges::any_of(line, [](const Hop &hop) { return hop.piece != INVALID_TRACK && _ring_band[hop.tile.base()]; });
}

/**
 * Whether the run @p line, laid after a way arriving toward @p came and going on toward @p leave, turns a grid corner on
 * a ring's band, where the arm crosses the median and the second ring at an angle.
 */
bool BendsInRingBand(const std::vector<Hop> &line, DiagDirection came, DiagDirection leave)
{
	if (_ring_band.empty()) return false;
	for (size_t k = 0; k < line.size(); k++) {
		const DiagDirection in = k > 0 ? DirectionTo(line[k - 1].tile, line[k].tile) : came;
		const DiagDirection out = k + 1 < line.size() ? DirectionTo(line[k].tile, line[k + 1].tile) : leave;
		if (in == DiagDirection::Invalid || out == DiagDirection::Invalid || in == out || line[k].piece != INVALID_TRACK) continue;
		if (_ring_band[line[k].tile.base()]) return true;
	}
	return false;
}

/**
 * The plain road end on @p tile, a road tile with one road bit and no piece, heading away from that bit, with the
 * straight road behind it up to RING_STRETCH_MIN tiles. No heading when the tile is anything else.
 */
RoadEnd RoadEndOn(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || HasRoadHalfPieces(tile)) return {};
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (!HasExactlyOneBit(bits.base())) return {};
	DiagDirection back = DiagDirection::Invalid;
	for (DiagDirection side : EnumRange(DiagDirection::End)) {
		if (bits == DiagDirToRoadBits(side)) back = side;
	}
	const RoadBits straight = AxisToRoadBits(DiagDirToAxis(back));
	int run = 1;
	for (TileIndex next = TileAddByDiagDir(tile, back); run < RING_STRETCH_MIN && IsValidTile(next) && IsNormalRoadTile(next) &&
			!HasRoadHalfPieces(next) && GetRoadBits(next, RoadTramType::Road) == straight; next = TileAddByDiagDir(next, back)) {
		run++;
	}
	return {ReverseDiagDir(back), run};
}

/**
 * The way @p way with its bends between bridges pulled into straights and diagonal piece runs (ShapeRun), so a road
 * crosses open land at an angle on a run rather than in an L or a staircase. A run stays only where it costs little
 * more than the bends, so roads still keep to the valleys.
 */
std::vector<Hop> Straighten(const std::vector<Hop> &way, const WayRequest &req)
{
	if (way.size() < 3) return way;
	/* No road is laid while a way is straightened, so its runs share their piece tests. */
	_tables.ForgetPieces();
	_tables.pieces_held = true;
	struct LetPiecesGo {
		~LetPiecesGo() { _tables.pieces_held = false; }
	} let_pieces_go;
	std::vector<int> spent(way.size(), 0);
	for (size_t k = 1; k < way.size(); k++) {
		const int step = way[k].bridged ? 0 : StepCost(way[k - 1].tile, way[k].tile, DirectionTo(way[k - 1].tile, way[k].tile), req);
		spent[k] = spent[k - 1] + std::max(0, step);
	}
	const size_t last = way.size() - 1;
	/* A way from or onto a plain road end carries that road on, so a lane shift at the joint is a stair like any other. */
	RoadEnd lead = way[1].bridged ? RoadEnd{} : RoadEndOn(way[0].tile);
	RoadEnd tail = way[last].bridged ? RoadEnd{} : RoadEndOn(way[last].tile);
	if (tail.heading != DiagDirection::Invalid) tail.heading = ReverseDiagDir(tail.heading);
	/* A way running back along the road it leaves or comes in on has no joint there. */
	if (lead.heading == ReverseDiagDir(DirectionTo(way[0].tile, way[1].tile))) lead = {};
	if (tail.heading == ReverseDiagDir(DirectionTo(way[last - 1].tile, way[last].tile))) tail = {};
	std::vector<Hop> carried;
	if (lead.heading != DiagDirection::Invalid) carried.push_back({TileAddByDiagDir(way[0].tile, ReverseDiagDir(lead.heading)), false});
	const size_t offset = carried.size();
	carried.insert(carried.end(), way.begin(), way.end());
	if (tail.heading != DiagDirection::Invalid) carried.push_back({TileAddByDiagDir(way[last].tile, tail.heading), false});
	const std::vector<int> carried_credit = StairCredit(carried);
	const std::vector<int> credit(carried_credit.begin() + offset, carried_credit.begin() + offset + way.size());
	/* A run turning at a joint pays the whole grid corner, so the old way's turn there counts the same. */
	const int lead_joint = lead.heading != DiagDirection::Invalid && DirectionTo(way[0].tile, way[1].tile) != lead.heading ?
			RING_CORNER_COST + std::max(0, RING_STRETCH_MIN - lead.run) * RING_SHORT_COST : 0;
	const int tail_joint = tail.heading != DiagDirection::Invalid && DirectionTo(way[last - 1].tile, way[last].tile) != tail.heading ?
			std::max(credit[last], RING_CORNER_COST) : 0;
	std::vector<int> credited(way.size(), 0);
	for (size_t k = 1; k < way.size(); k++) credited[k] = credited[k - 1] + credit[k - 1];
	/* Stair credit of the hops strictly between a run's ends, and the joint at a plain road end. */
	const auto stairs_between = [&](size_t a, size_t b) {
		return credited[b] - credited[a + 1] + (a == 0 ? lead_joint : 0) + (b == last ? tail_joint : 0);
	};
	/* A run ending 1 or 2 hops before a stair corner leaves that stair to the next run, which starts there already turning. */
	const auto in_stair = [&](size_t k) { return (k + 1 < way.size() && credit[k + 1] > 0) || (k + 2 < way.size() && credit[k + 2] > 0); };
	const auto leaving = [&](size_t k) { return k + 1 < way.size() ? DirectionTo(way[k].tile, way[k + 1].tile) : tail.heading; };
	/* The old way's straight on from hop k, which the next run may still bend, so it counts at most as laid. */
	const auto ahead = [&](size_t k) {
		int run = 1;
		while (k + run < way.size() && run < RING_STRETCH_MIN && !way[k + run].bridged && leaving(k + run) == leaving(k)) run++;
		if (k + 1 < way.size()) return run;
		return tail.heading != DiagDirection::Invalid ? tail.run : RING_STRETCH_MIN;
	};
	std::vector<Hop> straight{way[0]};
	size_t i = 0;
	while (i + 1 < way.size()) {
		size_t reach = i;
		while (reach + 1 < way.size() && !way[reach + 1].bridged && reach + 1 - i <= STRAIGHT_REACH) reach++;
		/* No run ends inside a stair, so a stair longer than the reach would never find an end. */
		while (reach + 1 < way.size() && !way[reach + 1].bridged && in_stair(reach)) reach++;
		size_t to = i + 1;
		std::vector<Hop> line;
		const bool from_end = straight.size() < 2 && lead.heading != DiagDirection::Invalid;
		const DiagDirection go = from_end ? DiagDirection::Invalid : leaving(i);
		/* Behind the start the laid way runs straight on toward go, or the start is a corner. */
		const bool came_straight = straight.size() < 2 || DirectionTo(straight[straight.size() - 2].tile, straight.back().tile) == go;
		const int behind = from_end ? lead.run : straight.size() < 2 ? RING_STRETCH_MIN : came_straight ? StraightBehind(straight, straight.size() - 1, go) : 1;
		for (size_t j = reach; j > i + 1; j -= std::max<size_t>(1, (j - i) / 6)) {
			if (in_stair(j)) continue;
			ShapeWayEnds ends{{from_end ? lead.heading : DiagDirection::Invalid, go, RingForm::Straight, behind}, {DiagDirection::Invalid, leaving(j), RingForm::Straight, ahead(j)}, true};
			ends.cap = ((spent[j] - spent[i]) * STRAIGHT_PERCENT + STRAIGHT_SLACK * 100) / 100 + stairs_between(i, j);
			if (static_cast<int32_t>(DistanceManhattan(way[i].tile, way[j].tile)) * ROAD_STEP_COST > ends.cap) continue;
			Run run = ShapeRun(way[i].tile, way[j].tile, ends, req);
			/* A run of one tile means the way came back to where it was, which a run cannot replace. */
			if (run.cost < 0 || run.hops.size() < 2) continue;
			if (RevisitsWay(run.hops, straight, way, j) || PiecesInRingBand(run.hops)) continue;
			const DiagDirection came = straight.size() < 2 ? lead.heading : DirectionTo(straight[straight.size() - 2].tile, straight.back().tile);
			if (BendsInRingBand(run.hops, came, leaving(j))) continue;
			to = j;
			line = std::move(run.hops);
			break;
		}
		if (line.empty()) {
			straight.push_back(way[to]);
		} else {
			straight.insert(straight.end(), line.begin() + 1, line.end());
		}
		i = to;
	}
	return straight;
}

/** The stretches of the found ring way @p way between @p ends shorter than RING_STRETCH_MIN between two turns, and its grid corners on a run's end. */
int RingShortStretches(const std::vector<Hop> &way, const ShapeWayEnds &ends)
{
	const size_t last = way.size() - 1;
	const auto form_of = [&](size_t h, DiagDirection in, DiagDirection out) {
		if ((h == 0 && ends.start.form == RingForm::Piece) || (h == last && ends.goal.form == RingForm::Piece) || way[h].piece != INVALID_TRACK) return RingForm::Piece;
		return in == out ? RingForm::Straight : RingForm::Corner;
	};
	RingStep step = ends.start;
	step.out = DirectionTo(way[0].tile, way[1].tile);
	step.form = form_of(0, step.in, step.out);
	int shorts = step.form == RingForm::Corner && step.run < RING_STRETCH_MIN ? 1 : 0;
	if (step.form == RingForm::Corner) step.run = 1;
	for (size_t h = 1; h <= last; h++) {
		const DiagDirection in = DirectionTo(way[h - 1].tile, way[h].tile);
		const DiagDirection out = h < last ? DirectionTo(way[h].tile, way[h + 1].tile) : ends.goal.out;
		const RingForm form = form_of(h, in, out);
		if (way[h].bridged) {
			step = {in, out, form, form == RingForm::Corner ? 1 : RING_STRETCH_MIN};
			continue;
		}
		const auto [turn, run] = RingJoint(step, form, out);
		/* A grid corner on a run's end kinks however long the run, so the way grows to find room as for a short stretch. */
		if (turn > 0 && (step.run < RING_STRETCH_MIN || (step.form == RingForm::Piece && form == RingForm::Corner))) shorts++;
		step = {in, out, form, run};
	}
	if (GoalShortTiles(step.run, step.form, ends.goal) > 0) shorts++;
	return shorts;
}

/**
 * Tiles as they were before a ring lay, whole with the four beside each, so a lay that breaks is put back to the byte:
 * a piece's joint and a crossing write the tile beside, and a one-way way lives in bits a field list would miss.
 */
class TileSnapshot {
public:
	/** Notes @p tile and the four tiles beside it, each once. */
	void Note(TileIndex tile)
	{
		this->NoteOne(tile);
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex beside = TileAddByDiagDir(tile, dir);
			if (IsValidTile(beside)) this->NoteOne(beside);
		}
	}

	/** Puts every noted tile back. A bridge built since goes first, since its spans lie past the noted tiles. */
	void Restore() const
	{
		for (const Noted &noted : this->tiles) {
			if (noted.bridge || !IsTileType(noted.tile, TileType::TunnelBridge)) continue;
			/* Written-back heads over spans still marked bridged would break the map, and nothing owns a town bridge yet. */
			[[maybe_unused]] const CommandCost cleared = Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute, DoCommandFlag::NoWater}, noted.tile);
			assert(cleared.Succeeded());
		}
		for (const Noted &noted : this->tiles) {
			_m[noted.tile] = noted.base;
			_me[noted.tile] = noted.extended;
		}
		DropRoadLightArmsCache();
	}

	/** The noted tiles in the order noted. */
	std::vector<TileIndex> Tiles() const
	{
		std::vector<TileIndex> tiles;
		for (const Noted &noted : this->tiles) tiles.push_back(noted.tile);
		return tiles;
	}

private:
	struct Noted {
		TileIndex tile;
		Tile base;
		TileExtended extended;
		bool bridge; ///< A bridge or tunnel stood there.
	};
	std::vector<Noted> tiles;
	std::set<TileIndex> noted;

	void NoteOne(TileIndex tile)
	{
		if (!this->noted.insert(tile).second) return;
		this->tiles.push_back({tile, _m[tile], _me[tile], IsTileType(tile, TileType::TunnelBridge)});
	}
};

/** Notes each tile way @p way lays on, its bridge heads too, into @p before. */
void NoteWay(const std::vector<Hop> &way, TileSnapshot &before)
{
	for (size_t h = 0; h < way.size(); h++) {
		if (h > 0 && way[h].bridged) {
			const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
			before.Note(TileAddByDiagDir(way[h - 1].tile, dir));
			before.Note(TileAddByDiagDir(way[h].tile, ReverseDiagDir(dir)));
		}
		before.Note(way[h].tile);
	}
}

/** Lays the ring way @p way as @p town in order, its pieces through BuildDiagonalRoad. @return Whether it was laid whole, and its pieces. */
std::pair<bool, uint> LayRingWay(const std::vector<Hop> &way, TownID town)
{
	uint pieces = 0;
	const auto lay_piece = [&](const Hop &hop) {
		if (!LayHopPiece(hop)) return false;
		pieces++;
		return true;
	};
	/* A way that breaks off takes back what it laid, so no spur remains. */
	TileSnapshot before;
	NoteWay(way, before);
	const uint bridges_before = _stats.bridges;
	const uint tiles_before = _stats.tiles;
	const bool whole = LayWay(way, [town](TileIndex) { return town; }, lay_piece);
	if (!whole) {
		before.Restore();
		_stats.bridges = bridges_before;
		_stats.tiles = tiles_before;
	}
	return {whole, pieces};
}

/** The road tile nearest @p tile within a few tiles, a flat one first, since a sloped one takes no junction. INVALID_TILE when none. */
TileIndex RoadNear(TileIndex tile)
{
	TileIndex sloped = INVALID_TILE;
	for (TileIndex close_by : SpiralTileSequence(tile, 7)) {
		if (!IsNormalRoadTile(close_by)) continue;
		if (GetTileSlope(close_by) == SLOPE_FLAT) return close_by;
		if (sloped == INVALID_TILE) sloped = close_by;
	}
	return sloped;
}

/** The tile @p distance tiles from @p centre toward @p angle, kept inside the map. */
TileIndex TileToward(TileIndex centre, float angle, float distance)
{
	const int x = static_cast<int>(std::lround(TileX(centre) + distance * std::cos(angle)));
	const int y = static_cast<int>(std::lround(TileY(centre) + distance * std::sin(angle)));
	return TileXY(Clamp(x, 3, static_cast<int>(Map::SizeX()) - 4), Clamp(y, 3, static_cast<int>(Map::SizeY()) - 4));
}

float HeadingAngle(int heading)
{
	return heading * 2.0f * std::numbers::pi_v<float> / HEADINGS;
}

/** Residents' square root, which a town's reach on the map follows. */
float Reach(const PlannedTown &plan, float factor, float least, float most)
{
	return std::clamp(factor * std::sqrt(static_cast<float>(plan.target)), least, most);
}

/** A request for a shape road of @p town from @p start toward @p aim, kept within a box round them. */
WayRequest ShapeRequest(const Town *town, TileIndex start, TileIndex aim, int ceiling)
{
	WayRequest req;
	req.start = start;
	req.aim = aim;
	req.allowed = [](TileIndex) { return true; };
	req.towns = {town->index, town->index};
	req.ceiling = ceiling;
	req.margin = 10;
	return req;
}

/**
 * Cuts the plain hops of @p way past its last grid corner when fewer than RING_STRETCH_MIN cross open land, so a way
 * that only has to come near its aim ends on its straight instead of stepping aside onto the aim.
 */
void EndOnStraight(std::vector<Hop> &way)
{
	if (way.size() < 4) return;
	const size_t last = way.size() - 1;
	const DiagDirection arriving = DirectionTo(way[last - 1].tile, way[last].tile);
	size_t corner = last - 1;
	while (corner > 0 && DirectionTo(way[corner - 1].tile, way[corner].tile) == arriving) corner--;
	if (corner < 2 || last - corner >= RING_STRETCH_MIN || way[corner].bridged || way[corner].piece != INVALID_TRACK) return;
	for (size_t k = corner + 1; k <= last; k++) {
		if (way[k].bridged || way[k].piece != INVALID_TRACK || IsTileType(way[k].tile, TileType::Road)) return;
	}
	way.resize(corner + 1);
}

/** Lays a road from the centre of @p town to within @p slack tiles of @p aim. */
bool LayShapeRoad(const Town *town, TileIndex start, TileIndex aim, int ceiling, uint slack, std::function<int(TileIndex)> extra = {})
{
	WayRequest req = ShapeRequest(town, start, aim, ceiling);
	req.goal = [aim, slack](TileIndex tile) { return DistanceManhattan(tile, aim) <= slack; };
	req.extra = std::move(extra);
	req.straighten = true;
	const std::vector<Hop> way = FindStairlessWay(req, [slack](const WayRequest &request) {
		std::vector<Hop> found = FindWay(request);
		if (slack > 0) EndOnStraight(found);
		return found;
	});
	return LayWay(way, [town](TileIndex) { return town->index; });
}

/** How far each heading from @p centre strays from its height over @p reach tiles: the valley floor or the contour scores low. */
std::array<int, HEADINGS> HeadingStrays(TileIndex centre, int reach)
{
	const int z = GetTileMaxZ(centre);
	std::array<int, HEADINGS> strays{};
	for (int heading = 0; heading < HEADINGS; heading++) {
		for (int s = 2; s <= reach; s++) {
			const TileIndex tile = TileToward(centre, HeadingAngle(heading), static_cast<float>(s));
			if (IsTileType(tile, TileType::Water)) {
				strays[heading] += 40;
				continue;
			}
			strays[heading] += std::abs(GetTileMaxZ(tile) - z) * 4 + (IsSteepSlope(GetTileSlope(tile)) ? 10 : 0);
		}
	}
	return strays;
}

/** Lays a street both ways from @p town's centre along the headings that keep closest to its height, @p reach tiles each. */
void LayLevelStreet(const Town *town, TileIndex start, int reach)
{
	const std::array<int, HEADINGS> strays = HeadingStrays(town->xy, reach);
	const int first = static_cast<int>(std::ranges::min_element(strays) - strays.begin());
	int second = -1;
	for (int heading = 0; heading < HEADINGS; heading++) {
		const int apart = std::abs(heading - first);
		if (std::min(apart, HEADINGS - apart) < HEADINGS * 3 / 8) continue;
		if (second < 0 || strays[heading] < strays[second]) second = heading;
	}
	const int ceiling = GetTileMaxZ(town->xy) + 1;
	for (int heading : {first, second}) {
		const TileIndex aim = TileToward(town->xy, HeadingAngle(heading), static_cast<float>(reach));
		LayShapeRoad(town, start, aim, ceiling, 3);
	}
}

/** Tiles from each tile of a box round @p centre to the nearest sea or coast tile, up to SEA_DISTANCE_CAP. */
struct SeaDistance {
	int x0, y0, w, h;
	std::vector<uint8_t> dist;

	SeaDistance(TileIndex centre, int radius)
	{
		this->x0 = std::max(0, static_cast<int>(TileX(centre)) - radius);
		this->y0 = std::max(0, static_cast<int>(TileY(centre)) - radius);
		this->w = std::min<int>(Map::SizeX(), TileX(centre) + radius + 1) - this->x0;
		this->h = std::min<int>(Map::SizeY(), TileY(centre) + radius + 1) - this->y0;
		this->dist.assign(static_cast<size_t>(this->w) * this->h, SEA_DISTANCE_CAP);
		std::vector<int> queue;
		for (int y = 0; y < this->h; y++) {
			for (int x = 0; x < this->w; x++) {
				if (!IsSeaSide(TileXY(static_cast<uint>(this->x0 + x), static_cast<uint>(this->y0 + y)))) continue;
				this->dist[y * this->w + x] = 0;
				queue.push_back(y * this->w + x);
			}
		}
		for (size_t i = 0; i < queue.size(); i++) {
			const int at = queue[i];
			const int x = at % this->w;
			const int y = at / this->w;
			const int next_dist = this->dist[at] + 1;
			if (next_dist >= SEA_DISTANCE_CAP) continue;
			for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
				const int nx = x + dx;
				const int ny = y + dy;
				if (nx < 0 || ny < 0 || nx >= this->w || ny >= this->h) continue;
				uint8_t &d = this->dist[ny * this->w + nx];
				if (d <= next_dist) continue;
				d = next_dist;
				queue.push_back(ny * this->w + nx);
			}
		}
	}

	int At(TileIndex tile) const
	{
		const int x = static_cast<int>(TileX(tile)) - this->x0;
		const int y = static_cast<int>(TileY(tile)) - this->y0;
		if (x < 0 || y < 0 || x >= this->w || y >= this->h) return SEA_DISTANCE_CAP;
		return this->dist[y * this->w + x];
	}
};

/** A port's road along its waterfront, each way from its centre along the coast. */
void LayWaterfront(const Town *town, const PlannedTown &plan, TileIndex start)
{
	const int reach = static_cast<int>(Reach(plan, plan.tier == SettlementTier::City ? 0.36f : 0.32f, 12, 52));
	const SeaDistance sea(town->xy, reach + 12);
	/* The coast's tangent is square to the way to the nearest sea tile. */
	TileIndex nearest = INVALID_TILE;
	for (TileIndex tile : SpiralTileSequence(town->xy, 2 * reach)) {
		if (sea.At(tile) != 0) continue;
		nearest = tile;
		break;
	}
	if (nearest == INVALID_TILE) return;
	const float nx = static_cast<float>(static_cast<int>(TileX(nearest)) - static_cast<int>(TileX(town->xy)));
	const float ny = static_cast<float>(static_cast<int>(TileY(nearest)) - static_cast<int>(TileY(town->xy)));
	const float length = std::max(1.0f, std::hypot(nx, ny));
	const float tx = -ny / length;
	const float ty = nx / length;
	/* Each end is the waterfront tile farthest along the tangent each way, within the reach. */
	TileIndex ends[2] = {INVALID_TILE, INVALID_TILE};
	float along[2] = {0, 0};
	for (TileIndex tile : SpiralTileSequence(town->xy, 2 * reach + 1)) {
		if (sea.At(tile) != WATERFRONT_DISTANCE || !IsOpenLand(tile)) continue;
		const float dx = static_cast<float>(static_cast<int>(TileX(tile)) - static_cast<int>(TileX(town->xy)));
		const float dy = static_cast<float>(static_cast<int>(TileY(tile)) - static_cast<int>(TileY(town->xy)));
		if (std::hypot(dx, dy) > reach) continue;
		const float t = dx * tx + dy * ty;
		if (t > along[0]) {
			along[0] = t;
			ends[0] = tile;
		}
		if (t < along[1]) {
			along[1] = t;
			ends[1] = tile;
		}
	}
	const auto extra = [&sea](TileIndex tile) { return std::abs(sea.At(tile) - WATERFRONT_DISTANCE) * WATERFRONT_COST; };
	const int ceiling = GetTileMaxZ(town->xy) + 2;
	for (TileIndex end : ends) {
		if (end == INVALID_TILE) continue;
		LayShapeRoad(town, start, end, ceiling, 1, extra);
	}
}

/** A river town's main road over the river beside it, on one bridge, a few tiles on into the far bank. */
void LayRiverCrossing(const Town *town, TileIndex start)
{
	TileIndex river = INVALID_TILE;
	for (TileIndex tile : SpiralTileSequence(town->xy, 21)) {
		if (!IsTileType(tile, TileType::Water) || !IsRiver(tile)) continue;
		river = tile;
		break;
	}
	if (river == INVALID_TILE) return;
	/* The river's run near the crossing, from the spread of its tiles, so the bridge crosses square to it. */
	float sxx = 0;
	float syy = 0;
	for (TileIndex tile : SpiralTileSequence(river, 7)) {
		if (!IsTileType(tile, TileType::Water) || !IsRiver(tile)) continue;
		const float dx = static_cast<float>(static_cast<int>(TileX(tile)) - static_cast<int>(TileX(river)));
		const float dy = static_cast<float>(static_cast<int>(TileY(tile)) - static_cast<int>(TileY(river)));
		sxx += dx * dx;
		syy += dy * dy;
	}
	const bool runs_along_x = sxx >= syy;
	const int dx = static_cast<int>(TileX(river)) - static_cast<int>(TileX(town->xy));
	const int dy = static_cast<int>(TileY(river)) - static_cast<int>(TileY(town->xy));
	DiagDirection across;
	if (runs_along_x) {
		across = dy >= 0 ? DiagDirection::SE : DiagDirection::NW;
	} else {
		across = dx >= 0 ? DiagDirection::SW : DiagDirection::NE;
	}
	TileIndex distant = river;
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(across);
	for (int i = 0; i < MAX_BRIDGE_WATER + 2 && IsValidTile(distant) && IsTileType(distant, TileType::Water); i++) distant = TileAddWrap(distant, step.x, step.y);
	if (!IsValidTile(distant) || IsTileType(distant, TileType::Water)) return;
	for (int i = 0; i < 6; i++) {
		const TileIndex next = TileAddWrap(distant, step.x, step.y);
		if (!IsValidTile(next) || DistanceFromEdge(next) < 3 || IsTileType(next, TileType::Water)) break;
		distant = next;
	}
	LayShapeRoad(town, start, distant, GetTileMaxZ(town->xy) + 2, 1);
}

/**
 * Drops the spurs and side loops from @p ring where a way ran back over tiles it passed, keeping the longer loop
 * each time, and opens the ring if its tiles do not close into one loop round.
 */
void CloseRing(LaidRing &ring)
{
	std::vector<TileIndex> &tiles = ring.tiles;
	for (bool again = true; again;) {
		again = false;
		std::map<TileIndex, size_t> seen;
		for (size_t i = 0; i < tiles.size() && !again; i++) {
			const auto [found, added] = seen.try_emplace(tiles[i], i);
			if (added) continue;
			const size_t a = found->second;
			if (i - a > tiles.size() - (i - a)) {
				tiles = std::vector<TileIndex>(tiles.begin() + a, tiles.begin() + i);
			} else {
				tiles.erase(tiles.begin() + a, tiles.begin() + i);
			}
			again = true;
		}
	}
	if (tiles.size() < RING_MIN_TILES) ring.closed = false;
	for (size_t i = 0; i + 1 < tiles.size(); i++) {
		if (DistanceManhattan(tiles[i], tiles[i + 1]) != 1) ring.closed = false;
	}
	if (tiles.empty() || DistanceManhattan(tiles.back(), tiles.front()) != 1) ring.closed = false;
	if (ring.closed || tiles.empty()) return;
	/* An open ring starts after a gap, so a run of adjacent places never wraps past its end. */
	for (size_t i = 0; i < tiles.size(); i++) {
		if (DistanceManhattan(tiles[i], tiles[(i + 1) % tiles.size()]) == 1) continue;
		std::ranges::rotate(tiles, tiles.begin() + static_cast<std::ptrdiff_t>((i + 1) % tiles.size()));
		break;
	}
}

/** The heading of a step toward @p dir, in eighths of a turn. */
int HeadingOf(DiagDirection dir)
{
	static constexpr std::array<int, 4> EIGHTHS = {4, 2, 0, 6};
	return EIGHTHS[to_underlying(dir)];
}

/** The heading of a diagonal piece run stepping toward @p a and @p b in turn, in eighths of a turn. */
int HeadingOf(DiagDirection a, DiagDirection b)
{
	const int ha = HeadingOf(a);
	const int hb = HeadingOf(b);
	return (std::abs(ha - hb) == 6 ? std::max(ha, hb) + 1 : (ha + hb) / 2) % 8;
}

/**
 * Logs the joints of the laid ring @p ring (DESIGN.md Diagonal rings): grid corners, S bends (two turns the opposite way
 * under 3 tiles apart), lane shifts (an S between parallel diagonal runs, or a piece that does not run on from its
 * neighbours) and the shortest stretch between two turns.
 */
void LogRingJoints(const LaidRing &ring, TownID number)
{
	const std::vector<TileIndex> &tiles = ring.tiles;
	const size_t count = tiles.size();
	if (count < 3) return;
	struct Turn {
		size_t at;
		int delta;
		int before;
		int after;
	};
	std::vector<Turn> turns;
	std::vector<TileIndex> corners;
	std::vector<TileIndex> breaks;
	int heading = -1;
	const size_t first = ring.closed ? 0 : 1;
	/* A closed ring walks one tile past its start, so the turn there and the stretch across it count. */
	const size_t last = ring.closed ? count + 1 : count - 1;
	const auto turn_to = [&](size_t at, int next) {
		if (heading >= 0 && next != heading) turns.push_back({at, ((next - heading + 12) % 8) - 4, heading, next});
		heading = next;
	};
	for (size_t i = first; i < last; i++) {
		const TileIndex prev = tiles[(i + count - 1) % count];
		const TileIndex tile = tiles[i % count];
		const TileIndex next = tiles[(i + 1) % count];
		const bool again = i >= count;
		if (DistanceManhattan(prev, tile) != 1 || DistanceManhattan(tile, next) != 1) {
			heading = -1;
			continue;
		}
		const DiagDirection in = DirectionTo(prev, tile);
		const DiagDirection out = DirectionTo(tile, next);
		if (in == out) {
			turn_to(i, HeadingOf(in));
			continue;
		}
		if (IsRoadHalfPieceTile(tile)) {
			const TrackBits wanted = RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(in))) & RoadHalfPiecesMeeting(DiagDirToRoadBits(out));
			if (!again && (GetRoadHalfPieces(tile) & wanted) == TRACK_BIT_NONE) breaks.push_back(tile);
			turn_to(i, HeadingOf(in, out));
			continue;
		}
		if (!again) corners.push_back(tile);
		turn_to(i, HeadingOf(in));
		turn_to(i, HeadingOf(out));
	}
	std::vector<TileIndex> s_bends;
	std::vector<TileIndex> shifts = breaks;
	size_t shortest = SIZE_MAX;
	for (size_t k = 1; k < turns.size(); k++) {
		const Turn &a = turns[k - 1];
		const Turn &b = turns[k];
		const size_t gap = b.at - a.at;
		if (gap > 0) shortest = std::min(shortest, gap);
		if (gap >= 3 || (a.delta > 0) == (b.delta > 0)) continue;
		if (a.before == b.after && a.before % 2 == 1) {
			shifts.push_back(tiles[a.at % count]);
		} else {
			s_bends.push_back(tiles[a.at % count]);
		}
	}
	Debug(map, 2, "Town ring {} joints: {} turns, {} grid corners, {} S bends, {} lane shifts, shortest stretch {}", number, turns.size(), corners.size(),
			s_bends.size(), shifts.size(), shortest == SIZE_MAX ? 0 : shortest);
	if (!corners.empty()) Debug(map, 2, "Town ring {} grid corners at {}", number, TileList(corners));
	if (!s_bends.empty()) Debug(map, 2, "Town ring {} S bends at {}", number, TileList(s_bends));
	if (!shifts.empty()) Debug(map, 2, "Town ring {} lane shifts at {}", number, TileList(shifts));
}

/**
 * Clears the dead ends of the spurs CloseRing dropped from ring @p number, back to the ring, so no dead end points into
 * the ring boulevard's median. A way that runs out to a waypoint and back leaves one, and a dropped tile can keep a half
 * that leads nowhere.
 */
void PeelRingSpurs(const std::vector<TileIndex> &dropped, uint32_t number)
{
	const auto joins_back = [](TileIndex tile, DiagDirection dir) {
		const TileIndex next = TileAddByDiagDir(tile, dir);
		return IsValidTile(next) && MayHaveRoad(next) && GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
	};
	for (TileIndex tile : dropped) {
		while (_ring_slot[tile.base()] >> 16 != number && IsNormalRoadTile(tile) && !HasRoadHalfPieces(tile) && IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) &&
				!HasTileRoadType(tile, RoadTramType::Tram) && GetDisallowedRoadDirections(tile).None()) {
			const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
			RoadBits kept{};
			DiagDirection back = DiagDirection::Begin;
			for (DiagDirection dir : EnumRange(DiagDirection::End)) {
				if (!bits.Any(DiagDirToRoadBits(dir)) || !joins_back(tile, dir)) continue;
				kept |= DiagDirToRoadBits(dir);
				back = dir;
			}
			if (CountBits(kept.base()) >= 2) {
				if (kept != bits) SetRoadBits(tile, kept, RoadTramType::Road);
				break;
			}
			DoClearSquare(tile);
			if (kept.None()) break;
			const TileIndex parent = TileAddByDiagDir(tile, back);
			if (!IsNormalRoadTile(parent) || HasRoadHalfPieces(parent)) break;
			const RoadBits left = GetRoadBits(parent, RoadTramType::Road) & ~DiagDirToRoadBits(ReverseDiagDir(back));
			if (left.None()) {
				DoClearSquare(parent);
				break;
			}
			SetRoadBits(parent, left, RoadTramType::Road);
			tile = parent;
		}
	}
}

/** Whether @p tile itself holds a one-way way, as a ring boulevard's carriageway sets it. */
bool HoldsOneWay(TileIndex tile)
{
	if (!IsNormalRoadTile(tile)) return false;
	if (HasRoadHalfPieces(tile)) return GetRoadHalfPieceWay(tile).Any();
	return GetDisallowedRoadDirections(tile).Any();
}

/**
 * Whether @p tile is on a ring boulevard's one-way carriageway, which no later ring lays over: it holds a way, or two of
 * its arms reach one through the plain road JGR's cached one-way state interpolates over, as a corner or a link's T.
 */
bool CarriesOneWay(TileIndex tile)
{
	if (HoldsOneWay(tile)) return true;
	if (!IsNormalRoadTile(tile)) return false;
	const RoadBits bits = GetAnyRoadBits(tile, RoadTramType::Road, true);
	int flagged = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (bits.Any(DiagDirToRoadBits(dir)) && RoadChainTilesToOneWay(tile, dir, ONE_WAY_CHAIN_REACH).has_value()) flagged++;
	}
	return flagged >= 2;
}

/** Whether a town's road command of @p bits in @p rt would build on @p tile, as a test. */
bool TownRoadBuilds(TileIndex tile, RoadBits bits, RoadType rt, TownID town)
{
	const DoCommandFlags flags{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	return Command<Commands::BuildRoad>::Do(flags, tile, bits, rt, {}, town, BuildRoadFlags::None).Succeeded();
}

/** A tile of a ring as LayRing plans it: plain road along a map axis, or a diagonal piece on @c piece. */
struct PlannedRingTile {
	TileIndex tile;
	Track piece;
	uint8_t side; ///< Which of the octagon's eight sides it lies on, from the north-west straight round.
};

/** The octagon of reach @p reach with its diagonal sides as long as its straights. */
RingShape RegularRingShape(int cx, int cy, int reach)
{
	const int half = static_cast<int>(std::lround(reach / (1 + std::numbers::sqrt2_v<float>)));
	return {cx, cy, {reach, reach, reach, reach}, {reach + half + 1, reach + half + 1, reach + half + 1, reach + half + 1}};
}

/** The ring's tiles in order round (DESIGN.md Diagonal rings): the four straights of @p shape and the four diagonal piece runs between them. */
std::vector<PlannedRingTile> PlanRing(const RingShape &shape)
{
	const auto &[cx, cy, r, c] = shape;
	std::vector<PlannedRingTile> plan;
	const auto straight = [&](int x0, int y0, int x1, int y1) {
		const uint8_t side = static_cast<uint8_t>(plan.empty() ? 0 : plan.back().side + 1);
		const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
		const int sx = (x1 > x0) - (x1 < x0);
		const int sy = (y1 > y0) - (y1 < y0);
		for (int k = 0; k <= steps; k++) plan.push_back({TileXY(cx + x0 + k * sx, cy + y0 + k * sy), INVALID_TRACK, side});
	};
	const auto diagonal = [&](int x0, int y0, int x1, int y1, Track track) {
		const uint8_t side = static_cast<uint8_t>(plan.back().side + 1);
		for (const auto &[tile, piece] : GetHalfTileRun(TileXY(cx + x0, cy + y0), track, TileXY(cx + x1, cy + y1))) plan.push_back({tile, piece, side});
	};
	straight(-(c[3] - r[0] - 1), -r[0], c[0] - r[0] - 1, -r[0]);
	diagonal(c[0] - r[0], -r[0], r[1], -(c[0] - r[1]), TRACK_RIGHT);
	straight(r[1], -(c[0] - r[1] - 1), r[1], c[1] - r[1] - 1);
	diagonal(r[1], c[1] - r[1], c[1] - r[2], r[2], TRACK_UPPER);
	straight(c[1] - r[2] - 1, r[2], -(c[2] - r[2] - 1), r[2]);
	diagonal(-(c[2] - r[2]), r[2], -r[3], c[2] - r[3], TRACK_LEFT);
	straight(-r[3], c[2] - r[3] - 1, -r[3], -(c[3] - r[3] - 1));
	diagonal(-r[3], -(c[3] - r[3]), -(c[3] - r[0]), -r[0], TRACK_LOWER);
	return plan;
}

/** Whether the planned ring tile @p at builds as a test, plain road toward its ring neighbours @p prev and @p next or its piece. */
bool PlannedRingTileBuilds(const PlannedRingTile &at, TileIndex prev, TileIndex next, TownID town)
{
	const RoadType rt = GetTownMainRoadType();
	if (CarriesOneWay(at.tile)) return false;
	if (at.piece != INVALID_TRACK) {
		const DoCommandFlags flags{DoCommandFlag::Auto, DoCommandFlag::NoWater};
		return Command<Commands::BuildDiagonalRoad>::Do(flags, at.tile, at.tile, rt, at.piece, false, false, false).Succeeded();
	}
	const RoadBits bits = DiagDirToRoadBits(DirectionTo(at.tile, prev)) | DiagDirToRoadBits(DirectionTo(at.tile, next));
	if (IsNormalRoadTile(at.tile) && GetRoadBits(at.tile, RoadTramType::Road).All(bits)) return !HasRoadHalfPieces(at.tile);
	return TownRoadBuilds(at.tile, bits, rt, town);
}

/** Why a planned ring place does not take its road, as the log counts it. */
enum class RingRefusal : uint8_t {
	Built,    ///< It builds.
	Inclined, ///< Open land on an inclined slope.
	Corner,   ///< Open land with one corner raised.
	Slope,    ///< Open land on another slope.
	Steep,
	Flat,     ///< Flat open land.
	Water,    ///< Water or coast.
	OwnRoad,  ///< The town's own earlier road.
	Road,     ///< Another town's road or nobody's.
	House,
	Building, ///< Anything else built on: rail, a station, an industry, an object, a bridge or tunnel.
	Grown,    ///< Given up so a fallback way finds room.
	Cramped,  ///< A second ring place by the map's edge or a gap, or beside a median that is built on.
	Moved,    ///< A second ring place the ring's fallback reaches or crosses, which the second ring falls back round.
	Count,
};

constexpr std::array<std::string_view, to_underlying(RingRefusal::Count)> RING_REFUSAL_NAMES = {
	"", "inclined", "corner", "slope", "steep", "flat", "water", "own road", "road", "house", "building", "grown", "cramped", "ring moved",
};

/** The causes in @p refusals as `name count` pairs, for the log. */
std::string RingRefusalText(const std::array<uint, to_underlying(RingRefusal::Count)> &refusals)
{
	std::string text;
	for (size_t k = 1; k < refusals.size(); k++) {
		if (refusals[k] != 0) text += fmt::format("{}{} {}", text.empty() ? "" : ", ", RING_REFUSAL_NAMES[k], refusals[k]);
	}
	return text.empty() ? "none" : text;
}

RingRefusal RingRefusalOf(TileIndex tile, TownID town)
{
	switch (GetTileType(tile)) {
		case TileType::Water: return RingRefusal::Water;
		case TileType::House: return RingRefusal::House;
		case TileType::Road:
			if (!IsNormalRoadTile(tile)) return RingRefusal::Building;
			return IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) && GetTownIndex(tile) == town ? RingRefusal::OwnRoad : RingRefusal::Road;
		case TileType::Clear:
		case TileType::Trees: {
			const Slope slope = GetTileSlope(tile);
			if (slope == SLOPE_FLAT) return RingRefusal::Flat;
			if (IsSteepSlope(slope)) return RingRefusal::Steep;
			if (IsInclinedSlope(slope)) return RingRefusal::Inclined;
			return IsSlopeWithOneCornerRaised(slope) ? RingRefusal::Corner : RingRefusal::Slope;
		}
		default: return RingRefusal::Building;
	}
}

/** Rounds in which a fallback way with a short stretch between turns grows its stretch, so it finds room for long ones. */
constexpr int RING_GROW_ROUNDS = 18;
/** What a stretch of fallback costs a candidate octagon in places, so one long stretch beats two short ones with their joints. */
constexpr int RING_STRETCH_COST = 4;
/** Tiles a candidate octagon's centre and reach move at most from the town's. */
constexpr int RING_SHIFT = 2;
/** The least reach a ring is laid at, so a city squeezed by the map's edge gets arms, not a tiny loop round its centre. */
constexpr int RING_MIN_REACH = 8;

/** An octagon a ring may take, its places and which of them build (DESIGN.md Diagonal rings). */
struct RingPlan {
	RingShape shape;
	std::vector<PlannedRingTile> tiles;
	std::vector<RingRefusal> refusal; ///< Per place, RingRefusal::Built where it builds.
	int cost = 0;                     ///< Places that do not build plus RING_STRETCH_COST per stretch of them.

	/** Whether this plan builds better than @p other, by its cost per place, so a smaller octagon does not win by its size alone. */
	bool Beats(const RingPlan &other) const
	{
		return static_cast<int64_t>(this->cost) * other.tiles.size() < static_cast<int64_t>(other.cost) * this->tiles.size();
	}

	bool Builds(size_t i) const
	{
		return this->refusal[i] == RingRefusal::Built;
	}

	size_t Step(size_t i, int offset) const
	{
		const int count = static_cast<int>(this->tiles.size());
		return static_cast<size_t>(((static_cast<int>(i) + offset) % count + count) % count);
	}
};

RingPlan MakeRingPlan(const RingShape &shape, TownID town)
{
	RingPlan plan{shape, PlanRing(shape), {}};
	const size_t count = plan.tiles.size();
	plan.refusal.assign(count, RingRefusal::Built);
	for (size_t i = 0; i < count; i++) {
		const PlannedRingTile &at = plan.tiles[i];
		if (!PlannedRingTileBuilds(at, plan.tiles[plan.Step(i, -1)].tile, plan.tiles[plan.Step(i, 1)].tile, town)) plan.refusal[i] = RingRefusalOf(at.tile, town);
	}
	for (size_t i = 0; i < count; i++) {
		if (plan.Builds(i)) continue;
		plan.cost += 1 + (plan.Builds(plan.Step(i, -1)) ? RING_STRETCH_COST : 0);
	}
	/* A plan with nothing built counts no stretch; price it above any that builds. */
	if (plan.cost == static_cast<int>(count)) plan.cost = static_cast<int>(count) * (1 + RING_STRETCH_COST);
	return plan;
}

/**
 * The candidate octagon round (@p cx, @p cy) of about @p reach whose places build best: the centre and reach moved up
 * to RING_SHIFT tiles, then each side moved a tile in or out while that helps (DESIGN.md Diagonal rings).
 */
RingPlan PickRingPlan(int cx, int cy, int reach, TownID town)
{
	RingPlan best = MakeRingPlan(RegularRingShape(cx, cy, reach), town);
	std::array<uint, to_underlying(RingRefusal::Count)> regular{};
	for (RingRefusal why : best.refusal) regular[to_underlying(why)]++;
	Debug(map, 2, "Town ring {} regular octagon: {} places, refused {}", town, best.tiles.size(), RingRefusalText(regular));
	if (best.cost == 0) return best;
	int best_moved = 0;
	for (int dr = -RING_SHIFT; dr <= RING_SHIFT; dr++) {
		for (int dx = -RING_SHIFT; dx <= RING_SHIFT; dx++) {
			for (int dy = -RING_SHIFT; dy <= RING_SHIFT; dy++) {
				const int moved = std::abs(dr) + std::abs(dx) + std::abs(dy);
				const RingShape shape = RegularRingShape(cx + dx, cy + dy, reach + dr);
				if (moved == 0 || !shape.Fits()) continue;
				RingPlan candidate = MakeRingPlan(shape, town);
				if (!candidate.Beats(best) && (best.Beats(candidate) || moved >= best_moved)) continue;
				best = std::move(candidate);
				best_moved = moved;
			}
		}
	}
	const RingShape base = best.shape;
	for (bool better = true; better && best.cost > 0;) {
		better = false;
		for (int side = 0; side < 8; side++) {
			for (int delta : {-1, 1}) {
				RingShape shape = best.shape;
				int &moved = side < 4 ? shape.reach[side] : shape.cut[side - 4];
				moved += delta;
				if (std::abs(moved - (side < 4 ? base.reach[side] : base.cut[side - 4])) > 1 || !shape.Fits()) continue;
				RingPlan candidate = MakeRingPlan(shape, town);
				if (!candidate.Beats(best)) continue;
				best = std::move(candidate);
				better = true;
			}
		}
	}
	return best;
}

/** Joins ring @p number to the centre of @p town by four arms, each from @p start to the ring place nearest the middle of a straight of @p shape. */
uint LayRingArms(const Town *town, TileIndex start, const RingShape &shape, int ceiling, uint32_t number)
{
	const LaidRing *laid = number < _rings.size() ? &_rings[number] : nullptr;
	uint arms = 0;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndexDiffC offset = TileIndexDiffCByDiagDir(dir);
		/* NE is -x, the west straight, and round from there: the straights are listed from -y. */
		static constexpr std::array<int, 4> STRAIGHT_OF = {3, 2, 1, 0};
		const int reach = shape.reach[STRAIGHT_OF[to_underlying(dir)]];
		const TileIndex ideal = TileXY(shape.cx + offset.x * reach, shape.cy + offset.y * reach);
		if (laid == nullptr || laid->tiles.empty()) {
			if (LayShapeRoad(town, start, ideal, ceiling, 0)) arms++;
			continue;
		}
		/* A bridge's span or head takes no road from the side, so an arm aimed under a ring bridge finds nothing to meet. */
		const auto joinable = [](TileIndex tile) { return !IsTileType(tile, TileType::TunnelBridge) && !IsBridgeAbove(tile); };
		const auto closest = std::ranges::min_element(laid->tiles, {}, [ideal, &joinable](TileIndex tile) { return joinable(tile) ? DistanceManhattan(tile, ideal) : UINT_MAX; });
		const size_t aim = static_cast<size_t>(closest - laid->tiles.begin());
		WayRequest req = ShapeRequest(town, start, *closest, ceiling);
		req.straighten = true;
		req.goal = [laid, number, aim](TileIndex tile) {
			const uint32_t slot = _ring_slot[tile.base()];
			return slot != NO_RING && slot >> 16 == number && RingGap(*laid, slot & 0xFFFF, aim) <= RING_ARM_REACH;
		};
		const std::vector<Hop> way = FindStairlessWay(req, [](const WayRequest &request) { return FindShapedWay(request); });
		if (LayWay(way, [town](TileIndex) { return town->index; })) {
			arms++;
			continue;
		}
		Debug(map, 2, "Town ring {} arm toward {},{} {}", town->index, TileX(*closest), TileY(*closest), way.empty() ? "not found" : "broken off");
	}
	return arms;
}

/** Logs each grid corner of the found ring way @p way between @p ends with its cause, before it is laid (DESIGN.md Diagonal rings). */
void LogRingCorners(const std::vector<Hop> &way, const ShapeWayEnds &ends, TownID town)
{
	const RoadType rt = GetTownMainRoadType();
	const DoCommandFlags test{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	const size_t last = way.size() - 1;
	for (size_t h = 0; h <= last; h++) {
		const DiagDirection in = h == 0 ? ends.start.in : DirectionTo(way[h - 1].tile, way[h].tile);
		const DiagDirection out = h == last ? ends.goal.out : DirectionTo(way[h].tile, way[h + 1].tile);
		const bool piece = (h == 0 && ends.start.form == RingForm::Piece) || (h == last && ends.goal.form == RingForm::Piece) || way[h].piece != INVALID_TRACK;
		if (piece || in == out) continue;
		const TileIndex tile = way[h].tile;
		std::string_view cause = "gap";
		if (way[h].bridged || (h < last && way[h + 1].bridged)) {
			cause = "bridge";
		} else if (h == 0 || h == last) {
			cause = "ring end";
		} else if (Command<Commands::BuildDiagonalRoad>::Do(test, tile, tile, rt, PieceMeeting(ReverseDiagDir(in), out), false, false, false).Failed()) {
			cause = IsOpenLand(tile) && GetTileSlope(tile) == SLOPE_FLAT ? "piece refused" : RING_REFUSAL_NAMES[to_underlying(RingRefusalOf(tile, town))];
		}
		Debug(map, 2, "Town ring {} grid corner at {},{}: {}", town, TileX(tile), TileY(tile), cause);
	}
}

/** A fallback way from planned ring place @c first over the places that do not build, found before anything is laid. */
struct RingFallback {
	size_t first;
	std::vector<Hop> way;
	ShapeWayEnds ends;
};

/**
 * The fallback ways of @p town's ring over the places of @p best that do not build (DESIGN.md Diagonal rings), on land
 * under @p ceiling. A stretch with no way, or whose way has a stretch shorter than RING_STRETCH_MIN between turns, grows
 * a place at each end, marked RingRefusal::Grown in @p best, and tries again.
 * @param seek Whether a place can be fallen back over, else its whole stretch is left without a way. None for all.
 * @param room Whether a fallback way may use a tile. None for all.
 * @return The ways of the complete round with the fewest short stretches, else those of the last round.
 */
std::vector<RingFallback> FindRingFallbacks(RingPlan &best, const Town *town, int ceiling, const std::function<bool(size_t)> &seek = {},
		const std::function<bool(TileIndex)> &room = {})
{
	const std::vector<PlannedRingTile> &planned = best.tiles;
	const size_t count = planned.size();
	const auto at = [&best](size_t i, int offset) -> const PlannedRingTile & { return best.tiles[best.Step(i, offset)]; };
	const auto [rn, re, rs, rw] = best.shape.reach;
	const auto [ce, cs, cw, cn] = best.shape.cut;
	const int bx = best.shape.cx;
	const int by = best.shape.cy;
	const float mean_reach = (rn + re + rs + rw) / 4.0f;
	/* How far out of the octagon a tile lies, as a share of its reach: 1 on its sides. */
	const auto extra = [=](TileIndex tile) {
		const float dx = static_cast<float>(static_cast<int>(TileX(tile)) - bx);
		const float dy = static_cast<float>(static_cast<int>(TileY(tile)) - by);
		const float gauge = std::max({-dy / rn, dx / re, dy / rs, -dx / rw, (dx - dy) / ce, (dx + dy) / cs, (dy - dx) / cw, (-dx - dy) / cn});
		return static_cast<int>(std::lround(std::abs(gauge - 1) * mean_reach * RING_COST));
	};
	std::map<TileIndex, size_t> place_of;
	for (size_t i = 0; i < count; i++) place_of.emplace(planned[i].tile, i);
	std::set<TileIndex> taken;
	int shorts = 0;
	ShapeWayEnds found_ends{};
	/* The places that build in a row from @p place toward @p side on its side of the octagon, up to RING_STRETCH_MIN. */
	const auto stretch_from = [&](size_t place, int side) {
		int run = 1;
		for (size_t k = place; run < RING_STRETCH_MIN; run++) {
			const size_t next = best.Step(k, side);
			if (!best.Builds(next) || planned[next].side != planned[k].side) break;
			k = next;
		}
		return run;
	};
	/* The fallback way over planned places first to last, kept off the places that build, empty when none is found. */
	const auto find_fallback = [&](size_t first, size_t last) {
		const PlannedRingTile &from = at(first, -1);
		const PlannedRingTile &to = at(last, 1);
		if (from.tile == to.tile) return std::vector<Hop>{};
		WayRequest req = ShapeRequest(town, from.tile, to.tile, ceiling);
		req.goal = [aim = to.tile](TileIndex tile) { return tile == aim; };
		req.allowed = [&](TileIndex tile) {
			const auto found = place_of.find(tile);
			if (tile == from.tile || tile == to.tile) return true;
			if (room && !room(tile)) return false;
			return !taken.contains(tile) && (found == place_of.end() || !best.Builds(found->second));
		};
		req.extra = extra;
		ShapeWayEnds ends;
		const int run_in = stretch_from(best.Step(first, -1), -1);
		const int run_out = stretch_from(best.Step(last, 1), 1);
		const DiagDirection leave = DirectionTo(from.tile, planned[first].tile);
		const DiagDirection arrive = DirectionTo(planned[last].tile, to.tile);
		if (from.piece != INVALID_TRACK) {
			ends.start = {ReverseDiagDir(OtherPieceEdge(from.piece, leave)), leave, RingForm::Piece, run_in};
		} else {
			ends.start = {DirectionTo(at(first, -2).tile, from.tile), DiagDirection::Invalid, RingForm::Straight, run_in};
		}
		if (to.piece != INVALID_TRACK) {
			ends.goal = {arrive, OtherPieceEdge(to.piece, ReverseDiagDir(arrive)), RingForm::Piece, run_out};
		} else {
			ends.goal = {DiagDirection::Invalid, DirectionTo(to.tile, at(last, 2).tile), RingForm::Straight, run_out};
		}
		std::vector<Hop> way = FindShapedWay(req, [&ends](const WayRequest &shaped) { return FindShapeWay(shaped, ends); });
		shorts = way.size() < 2 ? 0 : RingShortStretches(way, ends);
		found_ends = ends;
		/* A way through a tile twice, on the ground or under a bridge, lays what the map refuses, so it counts as none. */
		std::vector<TileIndex> tiles;
		for (size_t h = 0; h < way.size(); h++) {
			if (h > 0 && way[h].bridged) {
				const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
				for (TileIndex span = TileAddByDiagDir(way[h - 1].tile, dir); span != way[h].tile; span = TileAddByDiagDir(span, dir)) tiles.push_back(span);
			}
			tiles.push_back(way[h].tile);
		}
		std::ranges::sort(tiles);
		if (std::ranges::adjacent_find(tiles) != tiles.end()) way.clear();
		return way;
	};

	std::vector<RingFallback> fallbacks;
	/* Growing a short stretch can fail to lengthen it, so the complete round with the fewest short stretches is laid. */
	int best_shorts = INT_MAX;
	std::vector<RingRefusal> best_refusal;
	std::vector<RingFallback> best_fallbacks;
	for (int round = 0; round < RING_FALLBACK_ROUNDS; round++) {
		fallbacks.clear();
		taken.clear();
		int round_shorts = 0;
		bool complete = true;
		/* Neither search beside a lone place prices both its joints, so it joins one fallback over both stretches. */
		const auto in_run = [&best](size_t i) { return best.Builds(i) && (best.Builds(best.Step(i, -1)) || best.Builds(best.Step(i, 1))); };
		const bool has_run = std::ranges::any_of(std::views::iota(size_t{0}, count), in_run);
		for (size_t i = 0; i < count && has_run; i++) {
			if (!best.Builds(i) || best.Builds(best.Step(i, -1)) || best.Builds(best.Step(i, 1))) continue;
			best.refusal[i] = RingRefusal::Grown;
			Debug(map, 2, "Town ring {}: lone place {},{} joins the fallbacks beside it", town->index, TileX(planned[i].tile), TileY(planned[i].tile));
		}
		const auto first_good = std::ranges::find(best.refusal, RingRefusal::Built);
		if (first_good == best.refusal.end()) break;
		const size_t origin = static_cast<size_t>(first_good - best.refusal.begin());
		std::vector<size_t> grown;
		for (size_t k = 1; k < count; k++) {
			const size_t i = (origin + k) % count;
			if (best.Builds(i) || !best.Builds(best.Step(i, -1))) continue;
			size_t last = i;
			bool sought = !seek || seek(i);
			while (!best.Builds(best.Step(last, 1))) {
				last = best.Step(last, 1);
				if (seek && !seek(last)) sought = false;
			}
			if (!sought) continue;
			std::vector<Hop> way = find_fallback(i, last);
			if (way.empty() || (shorts > 0 && round < RING_GROW_ROUNDS)) {
				grown.push_back(best.Step(i, -1));
				grown.push_back(best.Step(last, 1));
			}
			if (way.empty()) {
				complete = false;
				continue;
			}
			round_shorts += shorts;
			for (size_t h = 1; h < way.size(); h++) {
				const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
				for (TileIndex tile = TileAddByDiagDir(way[h - 1].tile, dir); tile != way[h].tile; tile = TileAddByDiagDir(tile, dir)) taken.insert(tile);
				taken.insert(way[h].tile);
			}
			fallbacks.push_back({i, std::move(way), found_ends});
		}
		Debug(map, 3, "Town ring {} round {}: {} fallbacks, {} short stretches{}", town->index, round, fallbacks.size(), round_shorts, complete ? "" : ", incomplete");
		if (complete && round_shorts < best_shorts) {
			best_shorts = round_shorts;
			best_refusal = best.refusal;
			best_fallbacks = fallbacks;
		}
		if (grown.empty() || round + 1 == RING_FALLBACK_ROUNDS) break;
		for (size_t place : grown) {
			if (best.Builds(place)) best.refusal[place] = RingRefusal::Grown;
		}
	}
	if (best_shorts != INT_MAX) {
		best.refusal = std::move(best_refusal);
		fallbacks = std::move(best_fallbacks);
	}
	return fallbacks;
}

/**
 * A plain city's ring road round its centre (DESIGN.md Diagonal rings), joined to it by four arms. The ring is the
 * candidate octagon of straights and diagonal piece runs whose places build best. Where a place will not build,
 * FindShapeWay lays that stretch from the last place that did to the next, as straights and diagonal piece runs too.
 */
void LayRing(const Town *town, const PlannedTown &plan, TileIndex start)
{
	const int cx = TileX(town->xy);
	const int cy = TileY(town->xy);
	const int room = std::min({cx, cy, static_cast<int>(Map::SizeX()) - 1 - cx, static_cast<int>(Map::SizeY()) - 1 - cy}) - 3;
	const int reach = std::min(static_cast<int>(std::lround(Reach(plan, 0.17f, 12, 30))), room);
	const int ceiling = GetTileMaxZ(town->xy) + 2;
	const RingShape regular = RegularRingShape(cx, cy, reach);
	if (reach < RING_MIN_REACH || !regular.Fits()) {
		LayRingArms(town, start, regular, ceiling, NO_RING);
		return;
	}
	const auto picking = std::chrono::steady_clock::now();
	RingPlan best = PickRingPlan(cx, cy, reach, town->index);
	const auto picked_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - picking).count();
	const std::vector<PlannedRingTile> &planned = best.tiles;
	const size_t count = planned.size();
	const auto at = [&best](size_t i, int offset) -> const PlannedRingTile & { return best.tiles[best.Step(i, offset)]; };
	const std::vector<RingRefusal> refused_first = best.refusal;

	const auto [rn, re, rs, rw] = best.shape.reach;
	const auto [ce, cs, cw, cn] = best.shape.cut;
	std::vector<RingFallback> fallbacks = FindRingFallbacks(best, town, ceiling);

	std::vector<bool> good(count);
	for (size_t i = 0; i < count; i++) good[i] = best.Builds(i);
	const RoadType rt = GetTownMainRoadType();
	const DoCommandFlags flags{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	for (size_t i = 0; i < count; i++) {
		if (!good[i] || planned[i].piece == INVALID_TRACK) continue;
		good[i] = Command<Commands::BuildDiagonalRoad>::Do(flags, planned[i].tile, planned[i].tile, rt, planned[i].piece, false, false, false).Succeeded();
	}
	for (size_t i = 0; i < count; i++) {
		if (!good[i] || planned[i].piece != INVALID_TRACK) continue;
		for (int side : {-1, 1}) {
			if (!good[best.Step(i, side)]) continue;
			if (!AddMainRoadBit(planned[i].tile, DirectionTo(planned[i].tile, at(i, side).tile), town->index)) good[i] = false;
		}
	}

	const uint32_t number = static_cast<uint32_t>(_rings.size());
	LaidRing &laid = _rings.emplace_back(LaidRing{town->index, {}, true, false, {}});
	laid.shape = best.shape;
	std::map<size_t, std::vector<TileIndex>> laid_ways;
	uint fallback_tiles = 0;
	uint fallback_pieces = 0;
	for (const RingFallback &fallback : fallbacks) {
		const std::vector<Hop> &way = fallback.way;
		if (GetDebugLevel(DebugLevelID::map) >= 2) LogRingCorners(way, fallback.ends, town->index);
		if (GetDebugLevel(DebugLevelID::map) >= 3) {
			std::string hops;
			for (const Hop &hop : way) hops += fmt::format(" {},{}{}{}", TileX(hop.tile), TileY(hop.tile), hop.bridged ? "b" : "", hop.piece != INVALID_TRACK ? fmt::format("p{}", to_underlying(hop.piece)) : "");
			Debug(map, 3, "Town ring {} fallback way:{}", town->index, hops);
		}
		const auto [whole, pieces] = LayRingWay(way, town->index);
		fallback_pieces += pieces;
		Debug(map, 2, "Town ring {} fallback {},{} to {},{}: {} tiles, {} as pieces", town->index, TileX(way.front().tile), TileY(way.front().tile),
				TileX(way.back().tile), TileY(way.back().tile), way.size() - 1, pieces);
		if (!whole) {
			Debug(map, 2, "Town ring {} fallback from {},{}: broken off", town->index, TileX(way.front().tile), TileY(way.front().tile));
			continue;
		}
		fallback_tiles += static_cast<uint>(way.size()) - 1;
		std::vector<TileIndex> &tiles = laid_ways[fallback.first];
		for (size_t h = 1; h < way.size(); h++) {
			const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
			/* A bridge's heads and the span between belong to the ring too, so the ring still closes round its centre. */
			for (TileIndex span = TileAddByDiagDir(way[h - 1].tile, dir); way[h].bridged && span != way[h].tile; span = TileAddByDiagDir(span, dir)) tiles.push_back(span);
			if (h + 1 < way.size()) tiles.push_back(way[h].tile);
		}
	}
	const auto first_good = std::ranges::find(good, true);
	if (first_good == good.end()) {
		laid.closed = false;
	} else {
		const size_t origin = static_cast<size_t>(first_good - good.begin());
		for (size_t k = 0; k < count; k++) {
			const size_t i = (origin + k) % count;
			if (good[i]) {
				laid.tiles.push_back(planned[i].tile);
				continue;
			}
			if (!good[best.Step(i, -1)]) continue;
			const auto found = laid_ways.find(i);
			if (found == laid_ways.end()) {
				Debug(map, 2, "Town ring {}: no way from {},{} to {},{}", town->index, TileX(at(i, -1).tile), TileY(at(i, -1).tile), TileX(planned[i].tile), TileY(planned[i].tile));
				laid.closed = false;
				continue;
			}
			std::ranges::copy(found->second, std::back_inserter(laid.tiles));
		}
	}
	std::vector<TileIndex> refused;
	for (size_t i = 0; i < count; i++) {
		if (!good[i]) refused.push_back(planned[i].tile);
	}
	Debug(map, 3, "Town ring {} refused tiles: {}", town->index, TileList(refused));
	std::array<bool, 8> side_planned;
	side_planned.fill(true);
	for (size_t i = 0; i < count; i++) {
		if (!good[i]) side_planned[planned[i].side] = false;
	}

	const std::vector<TileIndex> walked = laid.tiles;
	CloseRing(laid);
	LogRingJoints(laid, town->index);
	for (size_t i = 0; i < laid.tiles.size(); i++) _ring_slot[laid.tiles[i].base()] = number << 16 | static_cast<uint32_t>(i);
	for (TileIndex tile : laid.tiles) {
		for (TileIndex close_by : SpiralTileSequence(tile, 2 * RING_BAND_REACH + 1)) {
			if (DistanceManhattan(close_by, tile) <= RING_BAND_REACH && _ring_slot[close_by.base()] == NO_RING) _ring_band[close_by.base()] = true;
		}
	}
	const bool closed = laid.closed;
	const size_t ring_tiles = laid.tiles.size();
	const uint arms = LayRingArms(town, start, best.shape, ceiling, number);
	PeelRingSpurs(walked, number);
	std::array<uint, to_underlying(RingRefusal::Count)> refusals{};
	for (size_t i = 0; i < count; i++) {
		if (refused_first[i] != RingRefusal::Built) {
			refusals[to_underlying(refused_first[i])]++;
		} else if (!best.Builds(i)) {
			refusals[to_underlying(RingRefusal::Grown)]++;
		}
	}
	Debug(map, 2, "Town ring {}: radius {}, {} of 8 sides as planned, {} tiles fallen back ({} as pieces), {} ring tiles{}, {} of 4 arms joined", town->index, reach,
			std::ranges::count(side_planned, true), fallback_tiles, fallback_pieces, ring_tiles, closed ? "" : " (open)", arms);
	Debug(map, 2, "Town ring {} octagon: centre moved {},{}, reaches {} {} {} {}, cuts {} {} {} {}, picked in {} us; refused {}", town->index, best.shape.cx - cx, best.shape.cy - cy,
			rn, re, rs, rw, ce, cs, cw, cn, picked_us, RingRefusalText(refusals));
}

/** The shape roads of @p town by its kind of place. */
void LayTownShape(const Town *town, const PlannedTown &plan)
{
	const TileIndex start = RoadNear(town->xy);
	if (start == INVALID_TILE) return;
	const SkeletonStats before = _stats;
	switch (plan.kind) {
		case SettlementKind::Port:
		case SettlementKind::Coast:
			LayWaterfront(town, plan, start);
			break;
		case SettlementKind::River:
			LayRiverCrossing(town, start);
			break;
		case SettlementKind::Valley:
			LayLevelStreet(town, start, static_cast<int>(Reach(plan, 0.45f, 8, 24)));
			break;
		case SettlementKind::Pass:
			LayLevelStreet(town, start, static_cast<int>(Reach(plan, 0.3f, 5, 12)));
			break;
		case SettlementKind::Plain:
			if (plan.tier == SettlementTier::City) LayRing(town, plan, start);
			break;
		default:
			break;
	}
	Debug(map, 2, "Town skeleton {}: {} ways ({} not found, {} broken off), {} bridges, {} tiles", town->index, _stats.ways - before.ways,
			_stats.failed - before.failed, _stats.broken - before.broken, _stats.bridges - before.bridges, _stats.tiles - before.tiles);
}

/**
 * A main road from @p from to @p to's roads, kept where the growth rule's search from either town looks, so growth sees the
 * two joined and lays no second road over the hills.
 */
void LayRoadBetween(const Town *from, const Town *to)
{
	const TileIndex start = RoadNear(from->xy);
	const TileIndex aim = RoadNear(to->xy);
	if (start == INVALID_TILE || aim == INVALID_TILE) return;
	const uint bound = DistanceManhattan(from->xy, to->xy) + 8;
	WayRequest req;
	req.start = start;
	req.aim = aim;
	const TownID target = to->index;
	req.goal = [target](TileIndex tile) { return IsNormalRoadTile(tile) && IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) && GetTownIndex(tile) == target; };
	const TileIndex a = from->xy;
	const TileIndex b = to->xy;
	req.allowed = [a, b, bound](TileIndex tile) { return DistanceManhattan(tile, a) <= bound && DistanceManhattan(tile, b) <= bound; };
	/* A road between towns can run along or cross a third town's road, which growth then reads as joining them. */
	req.towns = {TownID::Invalid(), TownID::Invalid()};
	req.ceiling = std::max(GetTileMaxZ(from->xy), GetTileMaxZ(to->xy)) + ROAD_CEILING_SLACK;
	req.margin = 24;
	req.straighten = true;
	const SkeletonStats before = _stats;
	LayWay(FindStairlessWay(req, FindWay), [from, to](TileIndex tile) { return DistanceSquare(tile, from->xy) <= DistanceSquare(tile, to->xy) ? from->index : to->index; });
	const char *result = _stats.failed != before.failed ? "not found" : _stats.broken != before.broken ? "broken off" : "laid";
	Debug(map, 2, "Town skeleton road {} to {}: {}, {} tiles", from->index, to->index, result, _stats.tiles - before.tiles);
}

/** Whether @p tile is a main road of @p town. */
bool IsTownMainRoad(TileIndex tile, TownID town)
{
	if (!IsNormalRoadTile(tile) || !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || GetTownIndex(tile) != town) return false;
	return GetRoadTypeRoad(tile) == GetTownMainRoadType();
}

/** Whether every tile of @p area takes a strip and its ground spans at most one level. */
bool FitsGreenStrip(const TileArea &area)
{
	int low = INT_MAX;
	int high = 0;
	for (TileIndex tile : area) {
		if (!IsOpenTownLand(tile)) return false;
		low = std::min(low, GetTileZ(tile));
		high = std::max(high, GetTileMaxZ(tile));
	}
	return high - low <= 1;
}

/** A strip a town could have, with what ranks it among the others. */
struct StripChoice {
	TileArea area;
	DiagDirection side; ///< Where it lies from the centre.
	bool beside;        ///< Its long side lies along the road, not only its end.
	bool radial;        ///< Its road runs toward the centre, so it reads as part of the city's axis.
	int off_mid;        ///< Tiles its middle lies off half the town's reach, so strips sit between centre and edge.
};

/** Whether @p a ranks before @p b: beside its road first, then along an axis, then the larger, then the nearer half reach, then by tile. */
bool RanksBefore(const StripChoice &a, const StripChoice &b)
{
	if (a.beside != b.beside) return a.beside;
	if (a.radial != b.radial) return a.radial;
	if (a.area.w * a.area.h != b.area.w * b.area.h) return a.area.w * a.area.h > b.area.w * b.area.h;
	if (a.off_mid != b.off_mid) return a.off_mid < b.off_mid;
	return a.area.tile < b.area.tile;
}

/** The direction of the larger of the offsets @p dx and @p dy from a centre. */
DiagDirection OutwardDirection(int dx, int dy)
{
	if (std::abs(dx) >= std::abs(dy)) return dx > 0 ? DiagDirection::SW : DiagDirection::NE;
	return dy > 0 ? DiagDirection::SE : DiagDirection::NW;
}

/** Strips @p plan's town gets: two or three in a city by its size, one in a big town, none in the rest. */
uint GreenStripCount(const PlannedTown &plan)
{
	if (plan.tier == SettlementTier::City) return plan.target >= 20000 ? 3 : 2;
	if (plan.tier == SettlementTier::Town && plan.target >= 5000) return 1;
	return 0;
}

/**
 * The best strip along the straight main road from @p road toward @p along, on @p across's side of it, whose near end is
 * toward the centre. Tries the largest sizes first.
 * @return The strip, or std::nullopt when none fits.
 */
std::optional<TileArea> StripBeside(TileIndex road, DiagDirection along, DiagDirection across, TownID town)
{
	for (uint length = STRIP_LENGTH_MAX; length >= STRIP_LENGTH_MIN; length--) {
		TileIndex end = road;
		bool straight = true;
		for (uint n = 1; n < length && straight; n++) {
			end = TileAddByDiagDir(end, along);
			straight = IsValidTile(end) && IsTownMainRoad(end, town);
		}
		if (!straight) continue;
		const TileIndex near_first = TileAddByDiagDir(road, across);
		const TileIndex near_last = TileAddByDiagDir(end, across);
		for (uint width = STRIP_WIDTH_MAX; width >= STRIP_WIDTH_MIN; width--) {
			TileIndex far_last = near_last;
			for (uint n = 1; n < width; n++) far_last = TileAddByDiagDir(far_last, across);
			if (!IsValidTile(near_first) || !IsValidTile(far_last)) continue;
			/* A walk past the map's edge wraps to its other side. */
			if (DistanceManhattan(road, far_last) != length - 1 + width) continue;
			const TileArea area(near_first, far_last);
			if (FitsGreenStrip(area)) return area;
		}
	}
	return std::nullopt;
}

/**
 * The largest strip running outward from main road tile @p road toward @p out with its short end on the road, for a town
 * whose main roads near the centre are staircases along a river or coast with no straight run to lie beside.
 * @return The strip, or std::nullopt when none fits.
 */
std::optional<TileArea> StripFromEnd(TileIndex road, DiagDirection out)
{
	/* A road end pointing out is where the road grows on. */
	if (GetRoadBits(road, RoadTramType::Road).Any(DiagDirToRoadBits(out))) return std::nullopt;
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(out);
	const int x = static_cast<int>(TileX(road)) + step.x;
	const int y = static_cast<int>(TileY(road)) + step.y;
	for (uint length = STRIP_LENGTH_MAX; length >= STRIP_LENGTH_MIN; length--) {
		for (uint width = STRIP_WIDTH_MAX; width >= STRIP_WIDTH_MIN; width--) {
			const int half = static_cast<int>(width / 2);
			const int far_x = x + step.x * static_cast<int>(length - 1);
			const int far_y = y + step.y * static_cast<int>(length - 1);
			const int left = std::min(x, far_x) - (step.x == 0 ? half : 0);
			const int top = std::min(y, far_y) - (step.y == 0 ? half : 0);
			const uint w = step.x == 0 ? width : length;
			const uint h = step.x == 0 ? length : width;
			if (left < 1 || top < 1 || left + static_cast<int>(w) >= static_cast<int>(Map::SizeX()) || top + static_cast<int>(h) >= static_cast<int>(Map::SizeY())) continue;
			const TileArea area(TileXY(left, top), w, h);
			if (FitsGreenStrip(area)) return area;
		}
	}
	return std::nullopt;
}

/** Plants a grown tree on @p tile, its kind varied by a hash of the tile. Bit 18 keeps it grown. */
void PlaceGrownTree(TileIndex tile)
{
	const uint32_t r = (TileX(tile) * 73856093u ^ TileY(tile) * 19349663u) * 2654435761u;
	PlaceTree(tile, r | (1u << 18));
}

/** Turns @p area into a park: grass, with trees on every other tile of its edge. */
void LayGreenStrip(const TileArea &area)
{
	for (TileIndex tile : area) {
		MakeClear(tile, ClearGround::Grass, 3);
		const uint x = TileX(tile) - TileX(area.tile);
		const uint y = TileY(tile) - TileY(area.tile);
		const bool edge = x == 0 || y == 0 || x + 1 == area.w || y + 1 == area.h;
		if (!edge || (x + y) % 2 != 0) continue;
		PlaceGrownTree(tile);
	}
}

/** Lays @p plan's green strips beside the straight runs of @p town's main roads, each on another side of the centre. */
void LayGreenStrips(const Town *town, const PlannedTown &plan)
{
	const uint count = GreenStripCount(plan);
	if (count == 0) return;
	const int reach = static_cast<int>(Reach(plan, 0.22f, 12, 40));
	const int cx = TileX(town->xy);
	const int cy = TileY(town->xy);
	TileArea around(town->xy, 1, 1);
	around.Expand(reach);
	std::vector<StripChoice> choices;
	const auto add_choice = [&](const TileArea &area, bool beside, bool radial) {
		const int mx = static_cast<int>(TileX(area.tile) + area.w / 2) - cx;
		const int my = static_cast<int>(TileY(area.tile) + area.h / 2) - cy;
		const int off_mid = std::abs(std::abs(mx) + std::abs(my) - reach / 2);
		choices.push_back({area, OutwardDirection(mx, my), beside, radial, off_mid});
	};
	for (TileIndex road : around) {
		const int dx = static_cast<int>(TileX(road)) - cx;
		const int dy = static_cast<int>(TileY(road)) - cy;
		const int distance = std::abs(dx) + std::abs(dy);
		if (distance < STRIP_CENTRE_GAP || distance > reach || !IsTownMainRoad(road, town->index)) continue;
		const std::optional<TileArea> end_on = StripFromEnd(road, OutwardDirection(dx, dy));
		if (end_on.has_value()) add_choice(*end_on, false, true);
		const RoadBits bits = GetRoadBits(road, RoadTramType::Road);
		for (Axis axis : {Axis::X, Axis::Y}) {
			if ((bits & AxisToRoadBits(axis)) != AxisToRoadBits(axis)) continue;
			const int along_offset = axis == Axis::X ? dx : dy;
			const int across_offset = axis == Axis::X ? dy : dx;
			if (along_offset == 0) continue;
			/* The strip runs outward from @p road, so its near end faces the centre. */
			const DiagDirection along = axis == Axis::X ? OutwardDirection(dx, 0) : OutwardDirection(0, dy);
			const bool radial = std::abs(along_offset) >= 2 * std::abs(across_offset);
			for (DiagDirection across : {ChangeDiagDir(along, DiagDirDiff::Left90), ChangeDiagDir(along, DiagDirDiff::Right90)}) {
				const std::optional<TileArea> area = StripBeside(road, along, across, town->index);
				if (area.has_value()) add_choice(*area, true, radial);
			}
		}
	}
	std::ranges::sort(choices, RanksBefore);
	std::vector<StripChoice> laid;
	for (const StripChoice &choice : choices) {
		if (laid.size() == count) break;
		/* Strips keep a third of the reach apart, so two never hug the same corner of the centre. */
		TileArea room = choice.area;
		room.Expand(reach / 3);
		const auto clashes = [&choice, &room](const StripChoice &other) { return other.side == choice.side || other.area.Intersects(room); };
		if (std::ranges::any_of(laid, clashes)) continue;
		laid.push_back(choice);
		LayGreenStrip(choice.area);
		AddTownZone({town->index, TownZoneKind::Green, choice.area});
	}
	Debug(map, 2, "Town green strips {}: {} of {} laid from {} choices", town->index, laid.size(), count, choices.size());
}

/** Fewest tiles of a straight main road run an avenue lies along, and of the avenue itself. */
constexpr uint AVENUE_MIN = 8;
/** Tiles between an avenue's cross links, drawn per link. */
constexpr uint AVENUE_LINK_GAP_MIN = 6;
constexpr uint AVENUE_LINK_GAP_MAX = 10;
/** Fewest tiles between a cross link and the avenue's end, so growth's side streets keep their gap. */
constexpr uint AVENUE_END_GAP = 4;
/** Tiles from the sea a waterfront run lies within. */
constexpr int AVENUE_SEA_REACH = 4;

/** The two forms of an avenue (DESIGN.md Avenues). */
enum class AvenueForm : uint8_t {
	Boulevard, ///< The second carriageway two tiles off, a tree median between.
	SplitPair, ///< The second carriageway a block off, houses between.
};

/** A straight run of a town's main road an avenue could lie along. */
struct AvenueRun {
	TownID town;
	std::vector<TileIndex> tiles; ///< In order along @c along.
	DiagDirection along;
	DiagDirection outer;          ///< The side away from the town's centre.
	AvenueForm form;
	uint offset;                  ///< Tiles from the run to the second carriageway.
};

/** Counts for the log, per town and in total. */
struct AvenueStats {
	uint runs = 0;
	uint boulevards = 0;
	uint split_pairs = 0;
	uint tiles = 0;
	uint links = 0;     ///< Cross links laid.
	uint crossings = 0; ///< Roads already across that the avenue joined.
	uint no_room = 0;
	uint refused = 0;   ///< A piece's test failed, so nothing was built.
	uint broken = 0;    ///< A piece failed after its test passed.

	void Add(const AvenueStats &other)
	{
		this->runs += other.runs;
		this->boulevards += other.boulevards;
		this->split_pairs += other.split_pairs;
		this->tiles += other.tiles;
		this->links += other.links;
		this->crossings += other.crossings;
		this->no_room += other.no_room;
		this->refused += other.refused;
		this->broken += other.broken;
	}
};

/** Whether @p plan's town gets avenues: a city, or a town planned at 5,000 residents or more. */
bool TakesAvenues(const PlannedTown &plan)
{
	return plan.tier == SettlementTier::City || plan.target >= 5000;
}

/** The tile @p count steps from @p tile toward @p dir, INVALID_TILE when that leaves the map or nears its edge. */
TileIndex AvenueStep(TileIndex tile, DiagDirection dir, uint count)
{
	const TileIndexDiffC step = TileIndexDiffCByDiagDir(dir);
	const int x = static_cast<int>(TileX(tile)) + step.x * static_cast<int>(count);
	const int y = static_cast<int>(TileY(tile)) + step.y * static_cast<int>(count);
	if (x < 2 || y < 2 || x >= static_cast<int>(Map::SizeX()) - 2 || y >= static_cast<int>(Map::SizeY()) - 2) return INVALID_TILE;
	return TileXY(static_cast<uint>(x), static_cast<uint>(y));
}

/** Whether @p tile is a straight run tile along @p axis of @p town's main road, with no one-way yet. */
bool IsAvenueRunTile(TileIndex tile, Axis axis, TownID town)
{
	if (!IsTownMainRoad(tile, town) || GetRoadBits(tile, RoadTramType::Road) != AxisToRoadBits(axis)) return false;
	return GetDisallowedRoadDirections(tile).None();
}

/**
 * The straight runs of @p town's main roads within its reach that an avenue can lie along, each with its form.
 * @param town The town.
 * @param plan Its plan.
 * @param by_history Whether the form comes from where the run lies, else from the seed.
 * @return The runs, AVENUE_MIN tiles or longer.
 */
std::vector<AvenueRun> FindAvenueRuns(const Town *town, const PlannedTown &plan, bool by_history)
{
	const int reach = static_cast<int>(Reach(plan, 0.22f, 12, 40));
	const bool ring_city = plan.kind == SettlementKind::Plain && plan.tier == SettlementTier::City;
	const float ring = Reach(plan, 0.17f, 12, 30);
	/* The old centre: the ring, or half the reach in a town with none. */
	const float old_centre = ring_city ? ring : reach / 2.0f;
	const bool coast = plan.kind == SettlementKind::Port || plan.kind == SettlementKind::Coast;
	std::optional<SeaDistance> sea;
	if (by_history && coast) sea.emplace(town->xy, reach + 2);
	const int cx = TileX(town->xy);
	const int cy = TileY(town->xy);
	/* A ring and what it encloses take no avenue, so the arms stay two-way. A ring that does not close encloses its radius. */
	const auto ring_of_town = std::ranges::find(_rings, town->index, &LaidRing::town);
	const bool enclosed = ring_of_town != _rings.end() && ring_of_town->enclosed;
	const auto outside_ring = [&](TileIndex tile) {
		if (!ring_city) return true;
		if (_ring_slot[tile.base()] != NO_RING) return false;
		if (enclosed) return !_ring_inside[tile.base()];
		const float distance = std::hypot(static_cast<float>(static_cast<int>(TileX(tile)) - cx), static_cast<float>(static_cast<int>(TileY(tile)) - cy));
		return distance > ring;
	};

	TileArea around(town->xy, 1, 1);
	around.Expand(reach);
	std::vector<AvenueRun> runs;
	for (Axis axis : {Axis::X, Axis::Y}) {
		const DiagDirection along = axis == Axis::X ? DiagDirection::SW : DiagDirection::SE;
		const auto fits = [&](TileIndex tile) {
			return tile != INVALID_TILE && DistanceManhattan(tile, town->xy) <= static_cast<uint>(reach) && IsAvenueRunTile(tile, axis, town->index) && outside_ring(tile);
		};
		for (TileIndex tile : around) {
			if (!fits(tile) || fits(AvenueStep(tile, ReverseDiagDir(along), 1))) continue;
			AvenueRun run{town->index, {}, along, DiagDirection::Invalid, AvenueForm::Boulevard, 2};
			for (TileIndex at = tile; fits(at); at = AvenueStep(at, along, 1)) run.tiles.push_back(at);
			if (run.tiles.size() < AVENUE_MIN) continue;

			const TileIndex middle = run.tiles[run.tiles.size() / 2];
			const int dx = static_cast<int>(TileX(middle)) - cx;
			const int dy = static_cast<int>(TileY(middle)) - cy;
			run.outer = axis == Axis::X ? (dy >= 0 ? DiagDirection::SE : DiagDirection::NW) : (dx >= 0 ? DiagDirection::SW : DiagDirection::NE);
			if (by_history) {
				const float distance = std::hypot(static_cast<float>(dx), static_cast<float>(dy));
				const auto by_sea = [&sea](TileIndex at) { return sea->At(at) <= AVENUE_SEA_REACH; };
				const bool waterfront = sea.has_value() && 2 * std::ranges::count_if(run.tiles, by_sea) > static_cast<std::ptrdiff_t>(run.tiles.size());
				/* The quays stood where docks were, so they are boulevards, as is everything past the old centre. The ring step lays the ring's. */
				run.form = waterfront || distance > old_centre ? AvenueForm::Boulevard : AvenueForm::SplitPair;
			} else {
				run.form = Chance16(1, 2) ? AvenueForm::Boulevard : AvenueForm::SplitPair;
			}
			run.offset = run.form == AvenueForm::Boulevard ? 2 : 3 + RandomRange(2);
			runs.push_back(std::move(run));
		}
	}
	return runs;
}

/** What lies beside one tile of a run on one side. */
struct AvenueRoom {
	bool room = false;
	bool crossing = false; ///< A road runs across between the run and the second carriageway, so the two join here.
};

/** The tiles an earlier avenue keeps between its carriageways, which a later one leaves alone. */
std::vector<bool> _avenue_claimed;

/** Whether @p tile is open town land an avenue can take: not in a zone and not claimed by another avenue. */
bool IsOpenAvenueLand(TileIndex tile)
{
	return IsOpenTownLand(tile) && TownZoneAt(tile) == TownZoneKind::None && !_avenue_claimed[tile.base()];
}

/**
 * The room beside tile @p index of @p run on @p side: open land for the second carriageway and what lies between, or roads
 * across. A road along the run, a house, water or another avenue's middle leaves no room.
 */
AvenueRoom RoomBeside(const AvenueRun &run, size_t index, DiagDirection side, RoadType main_rt)
{
	const TileIndex tile = run.tiles[index];
	const Axis axis = DiagDirToAxis(run.along);
	const RoadBits across = AxisToRoadBits(DiagDirToAxis(side));
	AvenueRoom result;
	/* An earlier avenue can make a junction or a one-way tile of this run. */
	if (!IsAvenueRunTile(tile, axis, run.town)) return result;
	bool road_between = false;
	bool junction = false;
	for (uint k = 1; k <= run.offset; k++) {
		const TileIndex at = AvenueStep(tile, side, k);
		if (at == INVALID_TILE) return result;
		const bool far_end = k == run.offset;
		if (IsOpenAvenueLand(at)) {
			if (far_end && !TownRoadBuilds(at, AxisToRoadBits(axis), main_rt, run.town)) return result;
			continue;
		}
		if (!IsNormalRoadTile(at) || _avenue_claimed[at.base()]) return result;
		const RoadBits bits = GetRoadBits(at, RoadTramType::Road);
		if ((bits & ~across).Any() || GetRoadBits(at, RoadTramType::Tram).Any()) return result;
		/* The second carriageway makes a junction of a road across it, and joins the run when that road reaches inward. */
		if (far_end) {
			junction = true;
			if (bits.Any(DiagDirToRoadBits(ReverseDiagDir(side)))) road_between = true;
		} else {
			road_between = true;
		}
	}
	const TileIndex distant = AvenueStep(tile, side, run.offset);
	if ((road_between || junction) && GetTileSlope(distant) != SLOPE_FLAT) return result;
	if (road_between && GetTileSlope(tile) != SLOPE_FLAT) return result;
	result.room = true;
	result.crossing = road_between;
	return result;
}

/** The longest stretch of positions with room, as first and last index, or std::nullopt when none. */
std::optional<std::pair<size_t, size_t>> LongestRoom(const std::vector<AvenueRoom> &room)
{
	std::optional<std::pair<size_t, size_t>> best;
	size_t start = 0;
	for (size_t i = 0; i <= room.size(); i++) {
		if (i < room.size() && room[i].room) continue;
		if (i > start && (!best.has_value() || i - start > best->second - best->first + 1)) best = std::pair{start, i - 1};
		start = i + 1;
	}
	return best;
}

/** The road pieces one avenue lays, per tile, built only once every piece tests clean. */
struct AvenuePlan {
	struct Piece {
		RoadBits bits;
		RoadType rt;
	};
	std::map<TileIndex, Piece> pieces;

	void Add(TileIndex tile, RoadBits bits, RoadType rt)
	{
		auto [it, added] = this->pieces.try_emplace(tile, Piece{bits, rt});
		if (added) return;
		it->second.bits |= bits;
		/* A tile both carriageway and street is the carriageway's. */
		if (rt == GetTownMainRoadType()) it->second.rt = rt;
	}
};

/**
 * Lays an avenue along @p run, if its side has room: the second carriageway, the links at its ends and every few tiles,
 * the median's trees, and the one-way bits by the side traffic drives on.
 * @param run The run.
 * @param[out] stats The town's counts.
 */
void LayAvenue(const AvenueRun &run, AvenueStats &stats)
{
	stats.runs++;
	const RoadType main_rt = GetTownMainRoadType();
	const RoadType street_rt = GetTownStreetRoadType();
	const size_t count = run.tiles.size();

	/* The side with the longer stretch of room, the outer one on a tie. */
	std::optional<std::pair<size_t, size_t>> span;
	DiagDirection side = DiagDirection::Invalid;
	std::vector<AvenueRoom> room;
	for (DiagDirection candidate : {run.outer, ReverseDiagDir(run.outer)}) {
		std::vector<AvenueRoom> candidate_room(count);
		for (size_t i = 0; i < count; i++) candidate_room[i] = RoomBeside(run, i, candidate, main_rt);
		const std::optional<std::pair<size_t, size_t>> stretch = LongestRoom(candidate_room);
		if (!stretch.has_value()) continue;
		if (span.has_value() && stretch->second - stretch->first <= span->second - span->first) continue;
		span = stretch;
		side = candidate;
		room = std::move(candidate_room);
	}
	if (!span.has_value() || span->second - span->first + 1 < AVENUE_MIN) {
		stats.no_room++;
		return;
	}

	const RoadType link_rt = run.form == AvenueForm::Boulevard ? main_rt : street_rt;
	const auto at = [&](size_t i, uint k) { return AvenueStep(run.tiles[i], side, k); };
	const auto flat = [](TileIndex tile) { return GetTileSlope(tile) == SLOPE_FLAT; };
	/* An end joins the two-way road across beyond it when that road reaches the second carriageway's line, as a ring does. */
	const auto joins = [&](size_t i, DiagDirection out) {
		if (i != (out == run.along ? count - 1 : 0) || room[i].crossing) return false;
		const TileIndex beyond = AvenueStep(run.tiles[i], out, 1);
		if (beyond == INVALID_TILE || !IsNormalRoadTile(beyond) || !GetRoadBits(beyond, RoadTramType::Road).Any(DiagDirToRoadBits(side))) return false;
		for (uint k = 1; k <= run.offset; k++) {
			const TileIndex cross = AvenueStep(beyond, side, k);
			if (cross == INVALID_TILE || !IsNormalRoadTile(cross) || _avenue_claimed[cross.base()]) return false;
			/* Joining another avenue would make a junction of its one-way tiles and leave its traffic a way back. */
			if (GetDisallowedRoadDirections(cross).Any()) return false;
			const RoadBits bits = GetRoadBits(cross, RoadTramType::Road);
			if (!bits.Any(DiagDirToRoadBits(ReverseDiagDir(side)))) return false;
			if (k < run.offset && !bits.Any(DiagDirToRoadBits(side))) return false;
		}
		const TileIndex meets = AvenueStep(beyond, side, run.offset);
		return flat(meets) || GetRoadBits(meets, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(out)));
	};
	/* An end otherwise turns back to the run in a link, whose junction and corner are flat. */
	const auto links = [&](size_t i, RoadType rt) {
		if (!flat(run.tiles[i]) || !flat(at(i, run.offset))) return false;
		for (uint k = 1; k < run.offset; k++) {
			const TileIndex between = at(i, k);
			if (IsOpenLand(between) && !TownRoadBuilds(between, AxisToRoadBits(DiagDirToAxis(side)), rt, run.town)) return false;
		}
		return true;
	};
	auto [first, last] = *span;
	bool join_first = false;
	bool join_last = false;
	while (first + AVENUE_MIN <= last + 1) {
		join_first = joins(first, ReverseDiagDir(run.along));
		if (join_first || links(first, main_rt)) break;
		first++;
	}
	while (first + AVENUE_MIN <= last + 1) {
		join_last = joins(last, run.along);
		if (join_last || links(last, main_rt)) break;
		last--;
	}
	/* A crossing beside an end link would leave two junctions side by side, a tile driven both ways, so it becomes the end. */
	while (!join_first && first + AVENUE_MIN <= last + 1 && room[first + 1].crossing) first++;
	while (!join_last && first + AVENUE_MIN <= last + 1 && room[last - 1].crossing) last--;
	const auto crossings_touch = [&](size_t i) { return room[i].crossing && room[i + 1].crossing; };
	const bool touching = std::ranges::any_of(std::views::iota(first, last), crossings_touch);
	if (first + AVENUE_MIN > last + 1 || touching) {
		stats.no_room++;
		return;
	}

	AvenuePlan plan;
	std::vector<bool> joined(count, false);
	const auto connect = [&](size_t i, RoadType rt) {
		joined[i] = true;
		plan.Add(run.tiles[i], DiagDirToRoadBits(side), main_rt);
		for (uint k = 1; k < run.offset; k++) plan.Add(at(i, k), AxisToRoadBits(DiagDirToAxis(side)), rt);
		plan.Add(at(i, run.offset), DiagDirToRoadBits(ReverseDiagDir(side)), main_rt);
	};
	for (size_t i = first; i <= last; i++) {
		RoadBits bits{};
		if (i > first || join_first) bits |= DiagDirToRoadBits(ReverseDiagDir(run.along));
		if (i < last || join_last) bits |= DiagDirToRoadBits(run.along);
		plan.Add(at(i, run.offset), bits, main_rt);
	}
	const auto join_beyond = [&](size_t i, DiagDirection out) {
		plan.Add(AvenueStep(AvenueStep(run.tiles[i], out, 1), side, run.offset), DiagDirToRoadBits(ReverseDiagDir(out)), main_rt);
	};
	if (join_first) join_beyond(first, ReverseDiagDir(run.along));
	if (join_last) join_beyond(last, run.along);
	if (!join_first) connect(first, room[first].crossing ? link_rt : main_rt);
	if (!join_last) connect(last, room[last].crossing ? link_rt : main_rt);
	uint links_laid = 0;
	uint crossings = 0;
	size_t previous = first;
	uint gap = AVENUE_LINK_GAP_MIN + RandomRange(AVENUE_LINK_GAP_MAX - AVENUE_LINK_GAP_MIN + 1);
	/* A link keeps the end gap from the next crossing too. */
	const auto crossing_near = [&](size_t i) {
		const size_t until = std::min(last, i + AVENUE_END_GAP - 1);
		return std::ranges::any_of(std::views::iota(i + 1, until + 1), [&](size_t j) { return room[j].crossing; });
	};
	for (size_t i = first + 1; i < last; i++) {
		if (room[i].crossing) {
			connect(i, link_rt);
			crossings++;
			previous = i;
			gap = AVENUE_LINK_GAP_MIN + RandomRange(AVENUE_LINK_GAP_MAX - AVENUE_LINK_GAP_MIN + 1);
			continue;
		}
		if (i - previous < gap || last - i < AVENUE_END_GAP || crossing_near(i) || !links(i, link_rt)) continue;
		connect(i, link_rt);
		links_laid++;
		previous = i;
		gap = AVENUE_LINK_GAP_MIN + RandomRange(AVENUE_LINK_GAP_MAX - AVENUE_LINK_GAP_MIN + 1);
	}

	/* Every piece tests clean before any is built, so a refusal leaves nothing half laid. */
	const auto new_bits = [](TileIndex tile, RoadBits bits) {
		return MayHaveRoad(tile) ? bits & ~GetAnyRoadBits(tile, RoadTramType::Road, true) : bits;
	};
	for (const auto &[tile, piece] : plan.pieces) {
		const RoadBits bits = new_bits(tile, piece.bits);
		if (bits.None() || TownRoadBuilds(tile, bits, piece.rt, run.town)) continue;
		stats.refused++;
		return;
	}
	const DoCommandFlags flags{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	for (const auto &[tile, piece] : plan.pieces) {
		const RoadBits bits = new_bits(tile, piece.bits);
		if (bits.Any() && Command<Commands::BuildRoad>::Do(flags, tile, bits, piece.rt, {}, run.town, BuildRoadFlags::None).Failed()) {
			stats.broken++;
			return;
		}
		if (piece.rt == main_rt) MakeMainRoadTile(tile);
	}

	/* Each carriageway runs so the other lies on its overtaking side, as the road side setting drives. */
	const bool right_hand = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	const DiagDirection flow_far = ChangeDiagDir(side, right_hand ? DiagDirDiff::Left90 : DiagDirDiff::Right90);
	const DiagDirection flow_near = ReverseDiagDir(flow_far);
	const auto set_flow = [](TileIndex tile, DiagDirection flow) {
		if (!IsNormalRoadTile(tile) || !IsStraightRoad(GetRoadBits(tile, RoadTramType::Road))) return;
		SetDisallowedRoadDirections(tile, MotorwayDisallowedDirections(flow));
	};
	for (size_t i = first; i <= last; i++) {
		set_flow(run.tiles[i], flow_near);
		set_flow(at(i, run.offset), flow_far);
	}
	/* The far carriageway's traffic leaves the run by the link at the end it starts from and rejoins it at the other. */
	const size_t start_end = flow_far == run.along ? first : last;
	for (size_t end : {first, last}) {
		const bool linked = end == first ? !join_first : !join_last;
		if (!linked || room[end].crossing) continue;
		const DiagDirection link_flow = end == start_end ? side : ReverseDiagDir(side);
		for (uint k = 1; k < run.offset; k++) set_flow(at(end, k), link_flow);
	}

	for (size_t i = first; i <= last; i++) {
		for (uint k = 1; k < run.offset; k++) _avenue_claimed[at(i, k).base()] = true;
	}
	if (run.form == AvenueForm::Boulevard) {
		/* Each stretch of median between links is a green strip a tile wide, so no house or road takes it. */
		size_t i = first;
		while (i <= last) {
			if (joined[i]) {
				i++;
				continue;
			}
			size_t end = i;
			while (end + 1 <= last && !joined[end + 1]) end++;
			const TileArea median(at(i, 1), at(end, 1));
			LayGreenStrip(median);
			AddTownZone({run.town, TownZoneKind::Green, median});
			i = end + 1;
		}
		stats.boulevards++;
	} else {
		stats.split_pairs++;
	}
	stats.tiles += static_cast<uint>(last - first + 1);
	stats.links += links_laid;
	stats.crossings += crossings;
	Debug(map, 2, "Town avenue {}: {} at {}x{} to {}x{}, second carriageway {} tiles toward {}, {} tiles, {} cross links, {} crossings, ends {} and {}", run.town,
			run.form == AvenueForm::Boulevard ? "boulevard" : "split pair", TileX(run.tiles[first]), TileY(run.tiles[first]), TileX(run.tiles[last]), TileY(run.tiles[last]),
			run.offset, to_underlying(side), last - first + 1, links_laid, crossings, join_first ? "joined" : "linked", join_last ? "joined" : "linked");
}

/** Tiles the ring step's field reaches past the ring's box. */
constexpr int RING_FIELD_MARGIN = 8;
/** The deepest tile off the ring a fallback of the second ring takes, and the deepest gap beside the median that is greened. */
constexpr uint8_t RING_DETOUR_DEPTH = 6;
constexpr uint8_t RING_POCKET_GREEN_DEPTH = 3;
/** Second ring tiles past a split's end its link can lie. */
constexpr uint SPLIT_LINK_REACH = 6;

/** The land round one ring: how far each tile lies outside it, and the ring place nearest. */
struct RingField {
	int x0 = 0;
	int y0 = 0;
	int w = 0;
	int h = 0;
	std::vector<uint8_t> depth;   ///< 0 on the ring or inside it, else tiles out from it, UINT8_MAX past the search.
	std::vector<uint16_t> source; ///< The place along the ring nearest each tile.
	std::vector<bool> inside;
	std::vector<bool> gap;        ///< The straight lines that close an open ring's gaps, so it still has an inside.

	bool Holds(TileIndex tile) const
	{
		if (tile == INVALID_TILE) return false;
		const int x = TileX(tile);
		const int y = TileY(tile);
		return x >= this->x0 && y >= this->y0 && x < this->x0 + this->w && y < this->y0 + this->h;
	}

	size_t Cell(TileIndex tile) const
	{
		return static_cast<size_t>(static_cast<int>(TileY(tile)) - this->y0) * this->w + (static_cast<int>(TileX(tile)) - this->x0);
	}

	TileIndex TileOf(size_t cell) const
	{
		return TileXY(static_cast<uint>(this->x0 + static_cast<int>(cell % this->w)), static_cast<uint>(this->y0 + static_cast<int>(cell / this->w)));
	}

	/** Tiles @p tile lies out from the ring: 0 on it or inside, UINT8_MAX off the field. */
	uint8_t Depth(TileIndex tile) const
	{
		return this->Holds(tile) ? this->depth[this->Cell(tile)] : UINT8_MAX;
	}

	/** Whether a gap's line lies within 2 tiles of @p tile, corner to corner included, where the ring has no road. */
	bool NearGap(TileIndex tile) const
	{
		for (int dy = -2; dy <= 2; dy++) {
			for (int dx = -2; dx <= 2; dx++) {
				const int x = static_cast<int>(TileX(tile)) + dx - this->x0;
				const int y = static_cast<int>(TileY(tile)) + dy - this->y0;
				if (x >= 0 && y >= 0 && x < this->w && y < this->h && this->gap[static_cast<size_t>(y) * this->w + x]) return true;
			}
		}
		return false;
	}
};

/** The field round @p ring, an open one closed by straight lines across its gaps, or std::nullopt when it encloses nothing. */
std::optional<RingField> MakeRingField(const LaidRing &ring)
{
	int min_x = INT_MAX;
	int min_y = INT_MAX;
	int max_x = 0;
	int max_y = 0;
	for (TileIndex tile : ring.tiles) {
		min_x = std::min<int>(min_x, TileX(tile));
		min_y = std::min<int>(min_y, TileY(tile));
		max_x = std::max<int>(max_x, TileX(tile));
		max_y = std::max<int>(max_y, TileY(tile));
	}
	RingField field;
	field.x0 = std::max(1, min_x - RING_FIELD_MARGIN);
	field.y0 = std::max(1, min_y - RING_FIELD_MARGIN);
	field.w = std::min<int>(Map::SizeX() - 2, max_x + RING_FIELD_MARGIN) - field.x0 + 1;
	field.h = std::min<int>(Map::SizeY() - 2, max_y + RING_FIELD_MARGIN) - field.y0 + 1;
	const size_t cells = static_cast<size_t>(field.w) * field.h;
	field.depth.assign(cells, UINT8_MAX);
	field.source.assign(cells, 0);
	field.inside.assign(cells, false);
	field.gap.assign(cells, false);

	enum Mark : uint8_t { Unseen, Ring, Outside };
	std::vector<uint8_t> mark(cells, Unseen);
	std::vector<size_t> queue;
	for (size_t i = 0; i < ring.tiles.size(); i++) {
		const size_t cell = field.Cell(ring.tiles[i]);
		mark[cell] = Ring;
		field.depth[cell] = 0;
		field.source[cell] = static_cast<uint16_t>(i);
	}
	for (size_t i = 0; i < ring.tiles.size() && !ring.closed; i++) {
		const TileIndex from = ring.tiles[i];
		const TileIndex to = ring.tiles[(i + 1) % ring.tiles.size()];
		if (DistanceManhattan(from, to) <= 1) continue;
		/* A line of edge-sharing steps, so the flood from outside cannot slip through it corner to corner. */
		int x = TileX(from);
		int y = TileY(from);
		const int tx = TileX(to);
		const int ty = TileY(to);
		const int sx = tx > x ? 1 : -1;
		const int sy = ty > y ? 1 : -1;
		const int dx = std::abs(tx - x);
		const int dy = std::abs(ty - y);
		for (int done_x = 0, done_y = 0; done_x < dx || done_y < dy;) {
			if (done_y >= dy || (done_x < dx && (2 * done_x + 1) * dy < (2 * done_y + 1) * dx)) {
				x += sx;
				done_x++;
			} else {
				y += sy;
				done_y++;
			}
			const size_t cell = field.Cell(TileXY(static_cast<uint>(x), static_cast<uint>(y)));
			if (mark[cell] == Ring) continue;
			mark[cell] = Ring;
			field.depth[cell] = 0;
			field.gap[cell] = true;
		}
	}
	const auto each_neighbour = [&field](size_t cell, const auto &visit) {
		const int x = static_cast<int>(cell % field.w);
		const int y = static_cast<int>(cell / field.w);
		if (x > 0) visit(cell - 1);
		if (x + 1 < field.w) visit(cell + 1);
		if (y > 0) visit(cell - field.w);
		if (y + 1 < field.h) visit(cell + field.w);
	};
	/* Whatever the field's edge reaches without crossing the ring lies outside it. */
	for (size_t cell = 0; cell < cells; cell++) {
		const int x = static_cast<int>(cell % field.w);
		const int y = static_cast<int>(cell / field.w);
		const bool edge = x == 0 || y == 0 || x + 1 == field.w || y + 1 == field.h;
		if (!edge || mark[cell] != Unseen) continue;
		mark[cell] = Outside;
		queue.push_back(cell);
	}
	for (size_t head = 0; head < queue.size(); head++) {
		each_neighbour(queue[head], [&](size_t next) {
			if (mark[next] != Unseen) return;
			mark[next] = Outside;
			queue.push_back(next);
		});
	}
	bool encloses = false;
	for (size_t cell = 0; cell < cells; cell++) {
		if (mark[cell] != Unseen) continue;
		field.inside[cell] = true;
		field.depth[cell] = 0;
		encloses = true;
	}
	if (!encloses) return std::nullopt;
	/* A gap's line counts as inside for the avenues, but lays no road and is no place to measure from. */
	for (size_t cell = 0; cell < cells; cell++) {
		if (field.gap[cell]) field.inside[cell] = true;
	}

	/* Depth outward from every ring tile at once, so each tile knows the ring place nearest. */
	queue.clear();
	for (TileIndex tile : ring.tiles) queue.push_back(field.Cell(tile));
	for (size_t head = 0; head < queue.size(); head++) {
		const size_t cell = queue[head];
		if (field.depth[cell] >= UINT8_MAX - 1) continue;
		each_neighbour(cell, [&](size_t next) {
			if (mark[next] != Outside || field.depth[next] != UINT8_MAX) return;
			field.depth[next] = field.depth[cell] + 1;
			field.source[next] = field.source[cell];
			queue.push_back(next);
		});
	}
	return field;
}

/** Whether @p tile beside @p number's ring is a straight road from the ring out across the median, which a crossing keeps. */
bool IsMedianCrossing(const RingField &field, uint32_t number, TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || GetDisallowedRoadDirections(tile).Any() || GetRoadBits(tile, RoadTramType::Tram).Any()) return false;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	for (DiagDirection in : EnumRange(DiagDirection::End)) {
		if (bits != AxisToRoadBits(DiagDirToAxis(in))) continue;
		const TileIndex ring_tile = AvenueStep(tile, in, 1);
		const TileIndex out_tile = AvenueStep(tile, ReverseDiagDir(in), 1);
		if (ring_tile == INVALID_TILE || out_tile == INVALID_TILE) continue;
		const uint32_t slot = _ring_slot[ring_tile.base()];
		const uint8_t depth = field.Depth(out_tile);
		if (slot != NO_RING && slot >> 16 == number && depth >= 2 && depth != UINT8_MAX) return true;
	}
	return false;
}

/** Whether median tile @p tile leaves the boulevard room: open land, water, or a road across from the ring. */
bool IsMedianFree(const RingField &field, uint32_t number, TileIndex tile)
{
	if (_avenue_claimed[tile.base()]) return false;
	if (IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees) || IsTileType(tile, TileType::Water)) {
		return !IsBridgeAbove(tile) && TownZoneAt(tile) == TownZoneKind::None;
	}
	return IsMedianCrossing(field, number, tile);
}

/** Whether a median tile beside or corner to corner with @p tile leaves no room, so the second ring cannot run there. */
bool MedianBlocks(const RingField &field, uint32_t number, TileIndex tile)
{
	for (int dy = -1; dy <= 1; dy++) {
		for (int dx = -1; dx <= 1; dx++) {
			const int x = static_cast<int>(TileX(tile)) + dx;
			const int y = static_cast<int>(TileY(tile)) + dy;
			if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) continue;
			const TileIndex close_by = TileXY(static_cast<uint>(x), static_cast<uint>(y));
			if (field.Depth(close_by) == 1 && !IsMedianFree(field, number, close_by)) return true;
		}
	}
	return false;
}

/** Counts for the log, per ring and in total. */
struct RingStats {
	uint rings = 0;
	uint open = 0;          ///< Rings with a gap, whose boulevard ends short of it.
	uint bare = 0;          ///< Rings that take no boulevard: they enclose nothing, or no second ring traces round them.
	uint arcs = 0;
	uint loops = 0;         ///< Arcs all the way round.
	uint inner = 0;         ///< Ring tiles inside arcs.
	uint outer = 0;         ///< Second ring tiles.
	uint links = 0;         ///< Cross links laid.
	uint arm_links = 0;     ///< Links across from a road that meets the ring from inside.
	uint end_links = 0;     ///< Links from an open arc's end back to the ring.
	uint crossings = 0;     ///< Roads from outside that cross the second ring.
	uint short_arcs = 0;    ///< Arcs under AVENUE_MIN, or without an end link, dropped.
	uint detours = 0;
	uint green_pockets = 0;
	uint wide_pockets = 0;  ///< Gaps beside the median too wide to green, left to houses.
	uint refused = 0;
	uint broken = 0;
	uint unlaid = 0;                 ///< Arcs a write of which the map refuses, tested before any is laid.
	uint split_links = 0;
	uint unlinked_splits = 0;        ///< Split ends with no link found.
	uint cut_splits = 0;             ///< Splits the land leaves no link at one end, which end their arc before them.
	uint close_links = 0;            ///< Links of any kind under AVENUE_LINK_GAP_MIN tiles from the next along an arc.
	std::vector<uint> split_lengths; ///< Second ring tiles of each split, where the carriageways part.
	std::vector<TileIndex> roads; ///< Second ring and link tiles, for the dead end count.

	void Add(const RingStats &other)
	{
		this->rings += other.rings;
		this->open += other.open;
		this->bare += other.bare;
		this->arcs += other.arcs;
		this->loops += other.loops;
		this->inner += other.inner;
		this->outer += other.outer;
		this->links += other.links;
		this->arm_links += other.arm_links;
		this->end_links += other.end_links;
		this->crossings += other.crossings;
		this->short_arcs += other.short_arcs;
		this->detours += other.detours;
		this->green_pockets += other.green_pockets;
		this->wide_pockets += other.wide_pockets;
		this->refused += other.refused;
		this->broken += other.broken;
		this->unlaid += other.unlaid;
		this->split_links += other.split_links;
		this->close_links += other.close_links;
		this->cut_splits += other.cut_splits;
		this->unlinked_splits += other.unlinked_splits;
		this->split_lengths.insert(this->split_lengths.end(), other.split_lengths.begin(), other.split_lengths.end());
	}
};

/** Grass with a tree on every other tile along the ring, kept free of houses and roads as a green zone in straight runs. */
void LayMedian(const std::vector<std::pair<TileIndex, uint16_t>> &tiles, TownID town)
{
	std::map<TileIndex, bool> zoned;
	for (const auto &[tile, place] : tiles) {
		MakeClear(tile, ClearGround::Grass, 3);
		if (place % 2 == 0) {
			PlaceGrownTree(tile);
		}
		zoned[tile] = false;
	}
	for (auto &[tile, done] : zoned) {
		if (done) continue;
		/* The longer of the runs along x and along y from here, so a median takes few zones. */
		const auto run = [&zoned](TileIndex from, DiagDirection dir) {
			uint length = 1;
			for (TileIndex at = AvenueStep(from, dir, 1); at != INVALID_TILE; at = AvenueStep(at, dir, 1), length++) {
				const auto it = zoned.find(at);
				if (it == zoned.end() || it->second) break;
			}
			return length;
		};
		const uint along_x = run(tile, DiagDirection::SW);
		const uint along_y = run(tile, DiagDirection::SE);
		const DiagDirection dir = along_x >= along_y ? DiagDirection::SW : DiagDirection::SE;
		const uint length = std::max(along_x, along_y);
		for (uint k = 0; k < length; k++) zoned[AvenueStep(tile, dir, k)] = true;
		AddTownZone({town, TownZoneKind::Green, TileArea(tile, AvenueStep(tile, dir, length - 1))});
	}
}

/** Greens the gaps between the median and the second ring's detours, @p outer its laid tiles, and counts the wider ones. A median tile beside a @p parted ring place lies in the gap. */
void LayRingPockets(const RingField &field, const std::vector<TileIndex> &outer, const std::vector<bool> &parted, TownID town, RingStats &stats)
{
	if (outer.empty()) return;
	const size_t cells = field.depth.size();
	std::vector<bool> barrier(cells, false);
	for (size_t cell = 0; cell < cells; cell++) barrier[cell] = field.depth[cell] == 0 || (field.depth[cell] == 1 && !parted[field.source[cell]]);
	for (TileIndex tile : outer) {
		if (field.Holds(tile)) barrier[field.Cell(tile)] = true;
	}
	std::vector<bool> reached(cells, false);
	std::vector<size_t> queue;
	const auto each_neighbour = [&field](size_t cell, const auto &visit) {
		const int x = static_cast<int>(cell % field.w);
		const int y = static_cast<int>(cell / field.w);
		if (x > 0) visit(cell - 1);
		if (x + 1 < field.w) visit(cell + 1);
		if (y > 0) visit(cell - field.w);
		if (y + 1 < field.h) visit(cell + field.w);
	};
	for (size_t cell = 0; cell < cells; cell++) {
		const int x = static_cast<int>(cell % field.w);
		const int y = static_cast<int>(cell / field.w);
		if ((x == 0 || y == 0 || x + 1 == field.w || y + 1 == field.h) && !barrier[cell]) {
			reached[cell] = true;
			queue.push_back(cell);
		}
	}
	for (size_t head = 0; head < queue.size(); head++) {
		each_neighbour(queue[head], [&](size_t next) {
			if (barrier[next] || reached[next]) return;
			reached[next] = true;
			queue.push_back(next);
		});
	}
	/* What the flood from the field's edge missed lies between the median and a detour of the second ring. */
	for (size_t cell = 0; cell < cells; cell++) {
		if (barrier[cell] || reached[cell]) continue;
		std::vector<size_t> pocket{cell};
		reached[cell] = true;
		uint8_t deepest = 0;
		for (size_t head = 0; head < pocket.size(); head++) {
			deepest = std::max(deepest, field.depth[pocket[head]]);
			each_neighbour(pocket[head], [&](size_t next) {
				if (barrier[next] || reached[next]) return;
				reached[next] = true;
				pocket.push_back(next);
			});
		}
		if (deepest > RING_POCKET_GREEN_DEPTH) {
			stats.wide_pockets++;
			continue;
		}
		std::vector<std::pair<TileIndex, uint16_t>> green;
		for (size_t c : pocket) {
			const TileIndex tile = field.TileOf(c);
			_avenue_claimed[tile.base()] = true;
			if (IsOpenTownLand(tile)) green.emplace_back(tile, field.source[c]);
		}
		LayMedian(green, town);
		stats.green_pockets++;
	}
}

/** Whether a second ring place refused for @p why can take a fallback way, else it has no room and ends its arc. */
bool OuterRingSeeks(RingRefusal why)
{
	switch (why) {
		case RingRefusal::Water:
		case RingRefusal::Road:
		case RingRefusal::House:
		case RingRefusal::Building:
		case RingRefusal::Cramped:
			return false;
		default:
			return true;
	}
}

/** A run of second ring places that all take road, from place @c first round. */
struct OuterArc {
	size_t first;
	size_t length;
};

/** Tiles of a ring boulevard's carriageways set one way, and those left two-way by cause, for the log. */
struct RingWayCounts {
	uint one_way = 0;
	uint junctions = 0; ///< A junction tile, a T on a straight or a crossing of pieces.
	uint bridges = 0;
	uint ends = 0;      ///< An open arc's last tile, or a tile whose neighbour along is not beside it.
	uint corners = 0;   ///< A V tile, two pieces turning a corner.

	std::string Text() const
	{
		return fmt::format("{} one way, two-way: {} junctions, {} bridges, {} ends, {} corners", this->one_way, this->junctions, this->bridges, this->ends, this->corners);
	}
};

/**
 * Sets one carriageway of a ring boulevard one way, the median on its drivers' overtaking side as the road side setting
 * drives (DESIGN.md Ring boulevards): straights by stock one-way bits, lone pieces by their way.
 * @param tiles The carriageway's tiles in order round.
 * @param closed Whether the last tile runs on into the first.
 * @param outer Whether it is the second ring, whose median lies toward the centre.
 * @param shape The ring's octagon, whose centre lies inside both carriageways.
 * @param[out] counts The counts.
 */
void SetRingCarriagewayWay(const std::vector<TileIndex> &tiles, bool closed, bool outer, const RingShape &shape, RingWayCounts &counts)
{
	const size_t count = tiles.size();
	if (count < 2) return;
	const bool right_hand = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	const auto neighbour = [&](size_t i, int offset) {
		const int at = static_cast<int>(i) + offset;
		if (at < 0 || at >= static_cast<int>(count)) return closed ? tiles[(at + count) % count] : INVALID_TILE;
		return tiles[at];
	};
	/* Which way round the centre the order runs, summed over every step, since a single step can point across the ring. */
	int64_t turning = 0;
	for (size_t i = 0; i < count; i++) {
		const TileIndex next = neighbour(i, 1);
		if (next == INVALID_TILE || DistanceManhattan(tiles[i], next) != 1) continue;
		const int64_t rx = static_cast<int64_t>(TileX(tiles[i])) - shape.cx;
		const int64_t ry = static_cast<int64_t>(TileY(tiles[i])) - shape.cy;
		const int64_t dx = static_cast<int64_t>(TileX(next)) - TileX(tiles[i]);
		const int64_t dy = static_cast<int64_t>(TileY(next)) - TileY(tiles[i]);
		turning += rx * dy - ry * dx;
	}
	if (turning == 0) return;
	/* Traffic turns from the median by the keep side: the second ring runs with positive turning on the right. */
	const bool forward = (turning > 0) == (outer == right_hand);
	for (size_t i = 0; i < count; i++) {
		const TileIndex tile = tiles[i];
		const TileIndex ahead = neighbour(i, forward ? 1 : -1);
		const TileIndex behind = neighbour(i, forward ? -1 : 1);
		if (IsTileType(tile, TileType::TunnelBridge)) {
			counts.bridges++;
			continue;
		}
		if (ahead == INVALID_TILE || behind == INVALID_TILE || DistanceManhattan(tile, ahead) != 1 || DistanceManhattan(tile, behind) != 1 || !IsNormalRoadTile(tile)) {
			counts.ends++;
			continue;
		}
		const DiagDirection exit = DirectionTo(tile, ahead);
		if (!HasRoadHalfPieces(tile)) {
			if (!IsStraightRoad(GetRoadBits(tile, RoadTramType::Road))) {
				counts.junctions++;
				continue;
			}
			SetDisallowedRoadDirections(tile, MotorwayDisallowedDirections(exit));
		} else {
			const TrackBits pieces = GetRoadHalfPieces(tile);
			if (!HasExactlyOneBit(pieces)) {
				if (IsRoadHalfPieceVTile(tile) && !IsRoadHalfPieceTTile(tile)) {
					counts.corners++;
				} else {
					counts.junctions++;
				}
				continue;
			}
			const Trackdir along = TrackExitdirToTrackdir(FindFirstTrack(pieces), exit);
			if (along == INVALID_TRACKDIR) {
				counts.ends++;
				continue;
			}
			SetRoadHalfPieceWay(tile, along >= TRACKDIR_X_SW ? DRD_SOUTHBOUND : DRD_NORTHBOUND);
		}
		UpdateRoadCachedOneWayStatesAroundTile(tile);
		counts.one_way++;
	}
}

/** The edges road leaves @p tile by: a piece's two edges, a V tile's joint only where a run goes on across it, a bridge head's land side. */
RoadBits RoadExits(TileIndex tile)
{
	if (IsTileType(tile, TileType::TunnelBridge)) {
		if (GetTunnelBridgeTransportType(tile) != TransportType::Road) return {};
		const RoadBits bits = GetAnyRoadBits(tile, RoadTramType::Road, false);
		return IsRoadCustomBridgeHeadTile(tile) ? bits & ~DiagDirToRoadBits(GetTunnelBridgeDirection(tile)) : bits;
	}
	if (!IsNormalRoadTile(tile) || !HasRoadHalfPieces(tile)) return GetAnyRoadBits(tile, RoadTramType::Road, true);
	RoadBits exits = RoadHalfPiecesToRoadBits(GetRoadHalfPieces(tile)) | GetRoadHalfPieceStraight(tile);
	if (!IsRoadHalfPieceVTile(tile) || IsRoadHalfPieceTTile(tile)) return exits;
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	if (!RoadHalfPieceContinuesAcross(tile, joint)) exits &= ~DiagDirToRoadBits(joint);
	return exits;
}

/** Whether second ring tile @p tile is a junction a road crosses at: three or more ways on a straight, a T, a straight on a diagonal or two diagonals crossing. */
bool IsRingCrossing(TileIndex tile)
{
	if (!IsNormalRoadTile(tile)) return false;
	if (!HasRoadHalfPieces(tile)) return CountBits(GetRoadBits(tile, RoadTramType::Road).base()) >= 3;
	if (IsRoadHalfPieceMixedTile(tile) || IsRoadHalfPieceTTile(tile)) return true;
	return IsRoadHalfPieceVTile(tile) && RoadHalfPieceContinuesAcross(tile, GetRoadHalfPieceJoint(tile));
}

/** Those of @p tiles where road stops: a stub with one exit, bridge heads aside, or an exit no road across takes up. */
std::vector<TileIndex> FindRoadDeadEnds(const std::vector<TileIndex> &tiles)
{
	std::vector<TileIndex> ends;
	for (TileIndex tile : std::set<TileIndex>(tiles.begin(), tiles.end())) {
		const RoadBits exits = RoadExits(tile);
		if (exits.None()) continue;
		bool open = CountBits(exits.base()) == 1 && !IsTileType(tile, TileType::TunnelBridge);
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (open || !exits.Any(DiagDirToRoadBits(dir))) continue;
			const TileIndex beyond = TileAddByDiagDir(tile, dir);
			open = !IsValidTile(beyond) || !RoadExits(beyond).Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
		}
		if (open) ends.push_back(tile);
	}
	return ends;
}

/** A two-way link across a ring boulevard's median, from its tile on the second ring over the median to the ring. */
struct RingLink {
	TileIndex outer;
	TileIndex median;
	TileIndex inner;
	DiagDirection inward; ///< From the second ring toward the ring.
};

/**
 * Whether carriageway tile @p tile takes a link's T on its side @p side: plain straight road across, or a lone flat
 * piece open there whose joint takes the junction (roads-diagonal-junctions.md Shape across the joint).
 */
bool TakesRingLink(TileIndex tile, DiagDirection side)
{
	if (!IsNormalRoadTile(tile) || GetTileSlope(tile) != SLOPE_FLAT) return false;
	if (!HasRoadHalfPieces(tile)) return GetRoadBits(tile, RoadTramType::Road) == AxisToRoadBits(OtherAxis(DiagDirToAxis(side)));
	const TrackBits pieces = GetRoadHalfPieces(tile);
	if (!HasExactlyOneBit(pieces) || IsRoadHalfPieceJunctionTile(tile)) return false;
	return !RoadHalfPiecesToRoadBits(pieces).Any(DiagDirToRoadBits(side)) && TakesPieceJunction(tile, ReverseDiagDir(side));
}

/**
 * Whether a road from inside the ring ends on ring tile @p inner from side @p inward, so a link from the other side
 * carries it on across: a T on a straight, or on a diagonal a straight ending on the ring tile across @p inner's joint.
 */
bool ArmMeetsRing(TileIndex inner, DiagDirection inward)
{
	if (!IsNormalRoadTile(inner) || GetTileSlope(inner) != SLOPE_FLAT) return false;
	if (!HasRoadHalfPieces(inner)) {
		return GetRoadBits(inner, RoadTramType::Road) == (AxisToRoadBits(OtherAxis(DiagDirToAxis(inward))) | DiagDirToRoadBits(inward));
	}
	const TrackBits pieces = GetRoadHalfPieces(inner);
	if (!HasExactlyOneBit(pieces) || IsRoadHalfPieceJunctionTile(inner) || RoadHalfPiecesToRoadBits(pieces).Any(DiagDirToRoadBits(ReverseDiagDir(inward)))) return false;
	const TileIndex beyond = TileAddByDiagDir(inner, inward);
	return IsValidTile(beyond) && IsRoadHalfPieceMixedTile(beyond) && GetRoadHalfPieceStraight(beyond) == AxisToRoadBits(DiagDirToAxis(inward)) &&
			GetRoadHalfPieceJoint(beyond) == ReverseDiagDir(inward);
}

/** Lays @p link as main road for @p town, or where a bit is refused takes back the bits it laid, so no stub remains. */
bool LayRingLink(const RingLink &link, TownID town)
{
	const std::array<std::pair<TileIndex, DiagDirection>, 4> bits{{{link.outer, link.inward}, {link.median, ReverseDiagDir(link.inward)},
			{link.median, link.inward}, {link.inner, ReverseDiagDir(link.inward)}}};
	TileSnapshot before;
	for (TileIndex tile : {link.outer, link.median, link.inner}) before.Note(tile);
	for (const auto &[tile, dir] : bits) {
		if (AddMainRoadBit(tile, dir, town)) continue;
		before.Restore();
		return false;
	}
	return true;
}

/**
 * Lays the boulevard of ring @p number: a second ring on its octagon grown 2 tiles out with cuts 3 out, in arcs of
 * AVENUE_MIN places or more, and a tree median between (DESIGN.md Ring boulevards, DESIGN.md Diagonal rings).
 * @param number The ring's number in _rings.
 * @param[out] stats The counts.
 */
void LayRingBoulevard(uint32_t number, RingStats &stats)
{
	const LaidRing &ring = _rings[number];
	stats.rings++;
	Debug(map, 3, "Town ring {} tiles: {}", ring.town, TileList(ring.tiles));
	if (!ring.closed) stats.open++;
	if (ring.tiles.size() < AVENUE_MIN) {
		stats.bare++;
		return;
	}
	std::optional<RingField> made = MakeRingField(ring);
	if (!made.has_value()) {
		stats.bare++;
		return;
	}
	const RingField &field = *made;
	for (size_t cell = 0; cell < field.inside.size(); cell++) {
		if (field.inside[cell]) _ring_inside[field.TileOf(cell).base()] = true;
	}
	_rings[number].enclosed = true;

	RingShape shape = ring.shape;
	for (int k = 0; k < 4; k++) {
		shape.reach[k] += 2;
		shape.cut[k] += 3;
	}
	if (!shape.Fits()) {
		Debug(map, 2, "Town ring boulevard {}: the second ring does not fit the map", ring.town);
		stats.bare++;
		return;
	}
	RingPlan plan = MakeRingPlan(shape, ring.town);
	const size_t count = plan.tiles.size();
	/* Found once per tile, since the fallback search asks again for every tile it reaches. Nothing is laid before the last ask. */
	std::vector<int8_t> cramped_at(field.depth.size(), -1);
	const auto cramped = [&field, &cramped_at, number](TileIndex tile) {
		if (!field.Holds(tile)) return true;
		int8_t &known = cramped_at[field.Cell(tile)];
		if (known < 0) {
			const uint8_t depth = field.Depth(tile);
			known = depth < 2 || depth > RING_DETOUR_DEPTH || DistanceFromEdge(tile) < 2 || field.NearGap(tile) || MedianBlocks(field, number, tile);
		}
		return known == 1;
	};
	const std::vector<PlannedRingTile> inner_plan = PlanRing(ring.shape);
	/* How far a place lies from the ring as planned, which its depth matches where the ring was laid as planned. */
	const auto planned_depth = [&inner_plan](TileIndex tile) {
		uint nearest = UINT_MAX;
		for (const PlannedRingTile &at : inner_plan) nearest = std::min(nearest, DistanceManhattan(tile, at.tile));
		return nearest;
	};
	std::array<uint, to_underlying(RingRefusal::Count)> refusals{};
	/* Beside a ring fallback the second ring keeps its own line and the carriageways part, so a place there needs no median unless side by side (DESIGN.md Ring boulevards). */
	const auto room_refusal = [&](TileIndex tile) {
		const uint8_t depth = field.Depth(tile);
		if (depth == planned_depth(tile)) return cramped(tile) ? RingRefusal::Cramped : RingRefusal::Built;
		if (depth < 2) return RingRefusal::Moved;
		const bool tight = depth == UINT8_MAX || DistanceFromEdge(tile) < 2 || field.NearGap(tile) || (depth == 2 && MedianBlocks(field, number, tile));
		return tight ? RingRefusal::Cramped : RingRefusal::Built;
	};
	for (size_t i = 0; i < count; i++) {
		if (plan.Builds(i)) plan.refusal[i] = room_refusal(plan.tiles[i].tile);
		refusals[to_underlying(plan.refusal[i])]++;
	}
	const Town *town = Town::Get(ring.town);
	const auto seek = [&plan](size_t i) { return OuterRingSeeks(plan.refusal[i]); };
	const auto room = [&cramped](TileIndex tile) { return !cramped(tile) && !CarriesOneWay(tile); };
	const std::vector<RingFallback> fallbacks = FindRingFallbacks(plan, town, GetTileMaxZ(town->xy) + 2, seek, room);

	std::vector<bool> covered(count);
	for (size_t i = 0; i < count; i++) covered[i] = plan.Builds(i);
	std::map<size_t, const RingFallback *> fallback_at;
	for (const RingFallback &fallback : fallbacks) {
		fallback_at[fallback.first] = &fallback;
		for (size_t i = fallback.first; !plan.Builds(i); i = plan.Step(i, 1)) covered[i] = true;
	}
	std::vector<OuterArc> arcs;
	const auto gap = std::ranges::find(covered, false);
	if (gap == covered.end()) {
		arcs.push_back({0, count});
	} else {
		const size_t origin = static_cast<size_t>(gap - covered.begin());
		for (size_t k = 1; k <= count; k++) {
			const size_t i = (origin + k) % count;
			if (!covered[i]) continue;
			if (arcs.empty() || !covered[plan.Step(i, -1)]) arcs.push_back({i, 0});
			arcs.back().length++;
		}
	}
	const bool loop = gap == covered.end();
	std::erase_if(arcs, [&stats](const OuterArc &arc) {
		if (arc.length >= AVENUE_MIN) return false;
		stats.short_arcs++;
		return true;
	});

	const RoadType rt = GetTownMainRoadType();
	/* The link inward from second ring tile @p outer, when the median and ring tile take it. @p arm when it carries on a road from inside. */
	const auto link_inward = [&](TileIndex outer, DiagDirection inward, bool arm) -> std::optional<RingLink> {
		const TileIndex median = AvenueStep(outer, inward, 1);
		const TileIndex inner = median == INVALID_TILE ? INVALID_TILE : AvenueStep(median, inward, 1);
		if (inner == INVALID_TILE || field.Depth(outer) != 2 || field.Depth(median) != 1 || !IsOpenAvenueLand(median)) return std::nullopt;
		if (CarriesOneWay(outer) || CarriesOneWay(inner)) return std::nullopt;
		const uint32_t slot = _ring_slot[inner.base()];
		if (slot == NO_RING || slot >> 16 != number) return std::nullopt;
		const DiagDirection outward = ReverseDiagDir(inward);
		if (!(arm ? ArmMeetsRing(inner, inward) : TakesRingLink(inner, outward))) return std::nullopt;
		const size_t place = slot & 0xFFFF;
		if (!HasRoadHalfPieces(inner) && !InStraightOfFive([&](int offset) { return RingTile(ring, place, offset); })) return std::nullopt;
		if (!TownRoadBuilds(median, AxisToRoadBits(DiagDirToAxis(inward)), rt, ring.town)) return std::nullopt;
		if (!TownRoadBuilds(inner, DiagDirToRoadBits(outward), GetRoadTypeRoad(inner), ring.town)) return std::nullopt;
		return RingLink{outer, median, inner, inward};
	};

	/* An open arc ends in a link back to the ring, its end moved inward to the first tile one leaves from (DESIGN.md Ring boulevards). */
	struct EndLink {
		RingLink link;
		TileIndex along; ///< The second ring tile the arc runs on to.
		TileIndex after; ///< The one after it, which tells the arc's side of the link.
	};
	std::map<size_t, EndLink> end_link_at;
	const auto find_end_link = [&](const OuterArc &arc, bool at_start) -> std::optional<std::pair<size_t, EndLink>> {
		for (size_t t = 0; t + AVENUE_MIN <= arc.length; t++) {
			const auto place = [&](size_t j) { return plan.Step(arc.first, static_cast<int>(at_start ? t + j : arc.length - 1 - t - j)); };
			const size_t end = place(0);
			const size_t next = place(1);
			const size_t after = place(2);
			if (!plan.Builds(end) || !plan.Builds(next) || !plan.Builds(after)) continue;
			const TileIndex tile = plan.tiles[end].tile;
			const TileIndex next_tile = plan.tiles[next].tile;
			const TileIndex after_tile = plan.tiles[after].tile;
			if (DistanceManhattan(tile, next_tile) != 1 || DistanceManhattan(next_tile, after_tile) != 1 || GetTileSlope(tile) != SLOPE_FLAT) continue;
			const DiagDirection on = DirectionTo(tile, next_tile);
			for (DiagDirection inward : EnumRange(DiagDirection::End)) {
				if (inward == on) continue;
				/* Off a straight the end turns a corner. Off a diagonal its last piece ends on the link's straight. */
				if (inward != ReverseDiagDir(on)) {
					if (plan.tiles[end].piece != INVALID_TRACK || plan.tiles[next].piece != INVALID_TRACK || plan.tiles[after].piece != INVALID_TRACK) continue;
					if (DirectionTo(next_tile, after_tile) != on) continue;
				} else if (plan.tiles[next].piece == INVALID_TRACK || plan.tiles[after].piece == INVALID_TRACK) {
					continue;
				}
				const std::optional<RingLink> link = link_inward(tile, inward, false);
				if (!link.has_value() || !TownRoadBuilds(tile, DiagDirToRoadBits(on) | DiagDirToRoadBits(inward), rt, ring.town)) continue;
				return std::make_pair(t, EndLink{*link, next_tile, after_tile});
			}
		}
		return std::nullopt;
	};
	if (!loop) {
		std::erase_if(arcs, [&](OuterArc &arc) {
			const auto start_link = find_end_link(arc, true);
			const auto end_link = find_end_link(arc, false);
			if (!start_link.has_value() || !end_link.has_value() || arc.length < start_link->first + end_link->first + AVENUE_MIN) {
				Debug(map, 2, "Town ring boulevard {}: arc from {},{} dropped, no end link", ring.town, TileX(plan.tiles[arc.first].tile), TileY(plan.tiles[arc.first].tile));
				stats.short_arcs++;
				return true;
			}
			arc.first = plan.Step(arc.first, static_cast<int>(start_link->first));
			arc.length -= start_link->first + end_link->first;
			end_link_at[arc.first] = start_link->second;
			end_link_at[plan.Step(arc.first, static_cast<int>(arc.length) - 1)] = end_link->second;
			return false;
		});
	}
	const size_t places = ring.tiles.size();
	std::set<TileIndex> planned_inner;
	for (const PlannedRingTile &at : inner_plan) planned_inner.insert(at.tile);
	/* The ring places off the planned octagon, where the ring fell back, so a second ring tile nearest one has parted from the ring. */
	std::vector<bool> inner_moved(places);
	for (size_t q = 0; q < places; q++) inner_moved[q] = !planned_inner.contains(ring.tiles[q]);
	const auto parted = [&](TileIndex tile) {
		const uint8_t depth = field.Depth(tile);
		return depth != 0 && depth != UINT8_MAX && inner_moved[field.source[field.Cell(tile)]];
	};
	/* Whether place @p i lies where the carriageways part: its tile, or for a refused place any tile of its stretch's fallback. */
	std::vector<const RingFallback *> stretch_of(count, nullptr);
	for (const auto &[first, fallback] : fallback_at) {
		for (size_t i = first; !plan.Builds(i); i = plan.Step(i, 1)) stretch_of[i] = fallback;
	}
	const auto place_parted = [&](size_t i) {
		if (plan.Builds(i)) return parted(plan.tiles[i].tile);
		return stretch_of[i] != nullptr && std::ranges::any_of(stretch_of[i]->way, [&](const Hop &hop) { return parted(hop.tile); });
	};
	/* Whether second ring place @p i, once laid, takes a link across the median as the links after laying test it. */
	const auto may_link = [&](size_t i) {
		const PlannedRingTile &at = plan.tiles[i];
		if (!plan.Builds(i) || GetTileSlope(at.tile) != SLOPE_FLAT) return false;
		RoadBits along{};
		if (at.piece != INVALID_TRACK) {
			along = RoadHalfPiecesToRoadBits(TrackToTrackBits(at.piece));
		} else {
			const DiagDirection on = DirectionTo(plan.tiles[plan.Step(i, -2)].tile, plan.tiles[plan.Step(i, -1)].tile);
			for (int j = -2; j < 2; j++) {
				const size_t from = plan.Step(i, j);
				const size_t to = plan.Step(i, j + 1);
				if (!plan.Builds(from) || !plan.Builds(to) || plan.tiles[from].piece != INVALID_TRACK || plan.tiles[to].piece != INVALID_TRACK) return false;
				if (DistanceManhattan(plan.tiles[from].tile, plan.tiles[to].tile) != 1 || DirectionTo(plan.tiles[from].tile, plan.tiles[to].tile) != on) return false;
			}
			along = AxisToRoadBits(DiagDirToAxis(on));
		}
		/* A road already there becomes a junction, and no link lands on or beside one, unless it is plain straight along the ring, which laying leaves lone. */
		for (int j = -1; j <= 1; j++) {
			const TileIndex tile = plan.tiles[plan.Step(i, j)].tile;
			if (!MayHaveRoad(tile)) continue;
			if (at.piece != INVALID_TRACK || !IsNormalRoadTile(tile) || HasRoadHalfPieces(tile) || GetRoadBits(tile, RoadTramType::Road).Reset(along).Any()) return false;
		}
		for (DiagDirection inward : EnumRange(DiagDirection::End)) {
			if (along.Any(DiagDirToRoadBits(inward)) || !link_inward(at.tile, inward, false).has_value()) continue;
			if (at.piece == INVALID_TRACK && !TownRoadBuilds(at.tile, along | DiagDirToRoadBits(inward), rt, ring.town)) continue;
			return true;
		}
		return false;
	};
	/* The first split of @p arc, as offsets of its first and last place, that the land leaves no link at one of its ends. */
	const auto unlinked_split = [&](const OuterArc &arc) -> std::optional<std::pair<size_t, size_t>> {
		std::vector<bool> split(arc.length);
		for (size_t k = 0; k < arc.length; k++) split[k] = place_parted(plan.Step(arc.first, static_cast<int>(k)));
		const auto linked_beside = [&](size_t from, int dir) {
			for (int d = 1; d <= static_cast<int>(SPLIT_LINK_REACH); d++) {
				const int k = static_cast<int>(from) + dir * d;
				if (k <= 0 || k + 1 >= static_cast<int>(arc.length)) return true;
				if (split[k]) return false;
				if (may_link(plan.Step(arc.first, k))) return true;
			}
			return false;
		};
		for (size_t k = 1; k + 1 < arc.length; k++) {
			if (!split[k] || split[k - 1]) continue;
			size_t last = k;
			while (last + 2 < arc.length && split[last + 1]) last++;
			if (!split[last + 1] && (!linked_beside(k, -1) || !linked_beside(last, 1))) return std::make_pair(k, last);
			k = last;
		}
		return std::nullopt;
	};
	/* A split needs a link at both ends: where the land takes none, the arc ends in an end link before it and starts again past it (DESIGN.md Ring boulevards). */
	for (size_t a = 0; !loop && a < arcs.size();) {
		const std::optional<std::pair<size_t, size_t>> cut = unlinked_split(arcs[a]);
		if (!cut.has_value()) {
			a++;
			continue;
		}
		const OuterArc arc = arcs[a];
		const TileIndex from = plan.tiles[plan.Step(arc.first, static_cast<int>(cut->first))].tile;
		Debug(map, 2, "Town ring boulevard {}: split at {},{} takes no link at one end, the arc ends before it", ring.town, TileX(from), TileY(from));
		stats.cut_splits++;
		OuterArc before{arc.first, cut->first};
		OuterArc after{plan.Step(arc.first, static_cast<int>(cut->second) + 1), arc.length - cut->second - 1};
		const size_t last_place = plan.Step(arc.first, static_cast<int>(arc.length) - 1);
		arcs.erase(arcs.begin() + a);
		const auto before_link = find_end_link(before, false);
		if (before_link.has_value() && before.length >= before_link->first + AVENUE_MIN) {
			before.length -= before_link->first;
			end_link_at[plan.Step(before.first, static_cast<int>(before.length) - 1)] = before_link->second;
		} else {
			end_link_at.erase(before.first);
			before.length = 0;
		}
		const auto after_link = find_end_link(after, true);
		if (after_link.has_value() && after.length >= after_link->first + AVENUE_MIN) {
			after.first = plan.Step(after.first, static_cast<int>(after_link->first));
			after.length -= after_link->first;
			end_link_at[after.first] = after_link->second;
		} else {
			end_link_at.erase(last_place);
			after.length = 0;
		}
		for (const OuterArc &part : {after, before}) {
			if (part.length == 0) {
				stats.short_arcs++;
				continue;
			}
			arcs.insert(arcs.begin() + a, part);
		}
	}
	std::vector<int> arc_of(count, -1);
	for (size_t a = 0; a < arcs.size(); a++) {
		for (size_t k = 0; k < arcs[a].length; k++) arc_of[plan.Step(arcs[a].first, static_cast<int>(k))] = static_cast<int>(a);
	}

	/* An arc's writes: its pieces, its bridges and the road bits each tile ends with, from its places, fallbacks and end links. */
	struct ArcWrites {
		std::vector<std::pair<TileIndex, Track>> pieces;
		std::vector<std::pair<TileIndex, TileIndex>> bridges;
		std::map<TileIndex, RoadBits> bits;
		std::vector<const RingFallback *> ways;
		std::vector<const EndLink *> end_links;
	};
	const auto laid_straight = [&](size_t i) { return plan.tiles[i].piece == INVALID_TRACK || end_link_at.contains(i); };
	const DoCommandFlags test{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	const DoCommandFlags execute{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	const auto piece_builds = [&](TileIndex tile, Track piece) {
		return !CarriesOneWay(tile) && !RoadMeetsPieceSide(tile, piece) && Command<Commands::BuildDiagonalRoad>::Do(test, tile, tile, rt, piece, false, false, false).Succeeded();
	};
	/* As LayRing lays a ring: each piece, each straight toward its neighbours that build, the fallbacks as LayWay lays them, a fallback's refused piece as plain road. */
	const auto writes_of = [&](size_t a) {
		ArcWrites writes;
		for (size_t k = 0; k < arcs[a].length; k++) {
			const size_t i = plan.Step(arcs[a].first, static_cast<int>(k));
			const TileIndex tile = plan.tiles[i].tile;
			if (plan.Builds(i) && !laid_straight(i)) writes.pieces.emplace_back(tile, plan.tiles[i].piece);
			if (plan.Builds(i) && laid_straight(i)) {
				for (int side : {-1, 1}) {
					const size_t next = plan.Step(i, side);
					if (plan.Builds(next) && arc_of[next] == static_cast<int>(a)) writes.bits[tile] |= DiagDirToRoadBits(DirectionTo(tile, plan.tiles[next].tile));
				}
			}
			const auto fallback = fallback_at.find(i);
			if (fallback != fallback_at.end()) {
				const std::vector<Hop> &way = fallback->second->way;
				writes.ways.push_back(fallback->second);
				std::vector<bool> piece(way.size(), false);
				for (size_t h = 0; h < way.size(); h++) {
					const std::pair<TileIndex, Track> at{way[h].tile, way[h].piece};
					piece[h] = way[h].piece != INVALID_TRACK && piece_builds(way[h].tile, way[h].piece);
					if (piece[h]) writes.pieces.push_back(at);
				}
				for (size_t h = 1; h < way.size(); h++) {
					const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
					if (way[h].bridged) writes.bridges.emplace_back(TileAddByDiagDir(way[h - 1].tile, dir), TileAddByDiagDir(way[h].tile, ReverseDiagDir(dir)));
					if (!piece[h - 1]) writes.bits[way[h - 1].tile] |= DiagDirToRoadBits(dir);
					if (!piece[h]) writes.bits[way[h].tile] |= DiagDirToRoadBits(ReverseDiagDir(dir));
				}
			}
			const auto end = end_link_at.find(i);
			if (end != end_link_at.end()) {
				const RingLink &link = end->second.link;
				writes.end_links.push_back(&end->second);
				writes.bits[link.outer] |= DiagDirToRoadBits(link.inward);
				writes.bits[link.median] |= AxisToRoadBits(DiagDirToAxis(link.inward));
				writes.bits[link.inner] |= DiagDirToRoadBits(ReverseDiagDir(link.inward));
			}
		}
		return writes;
	};
	/* The bits of @p bits that @p tile still lacks once @p writes' pieces are laid, as AddMainRoadBit skips a bit already there. */
	const auto missing_bits = [](const ArcWrites &writes, TileIndex tile, RoadBits bits) {
		if (IsTileType(tile, TileType::TunnelBridge)) return RoadBits{};
		for (const auto &[at, piece] : writes.pieces) {
			if (at == tile) bits.Reset(RoadHalfPiecesToRoadBits(TrackToTrackBits(piece)));
		}
		return bits & ~GetAnyRoadBits(tile, RoadTramType::Road, true);
	};
	/* The first write of @p writes the map refuses as the lay would, tested before any is laid, else INVALID_TILE. */
	const auto refused_write = [&](const ArcWrites &writes) {
		for (const auto &[tile, piece] : writes.pieces) {
			if (!piece_builds(tile, piece)) return tile;
		}
		for (const auto &[head, end] : writes.bridges) {
			if (!IsTileType(head, TileType::TunnelBridge) && !CanBuildTownBridge(head, end, rt)) return head;
		}
		for (const auto &[tile, bits] : writes.bits) {
			if (CarriesOneWay(tile)) return tile;
			const RoadBits missing = missing_bits(writes, tile, bits);
			if (missing.Any() && !TownRoadBuilds(tile, missing, rt, ring.town)) return tile;
		}
		/* Found before any arc was laid, so tested again after the earlier arcs: two side by side can break a joint each takes alone. */
		for (const EndLink *end : writes.end_links) {
			if (!link_inward(end->link.outer, end->link.inward, false).has_value()) return end->link.outer;
		}
		return INVALID_TILE;
	};
	/* Lays @p writes, the same commands refused_write tested. @return The first write refused, else INVALID_TILE. */
	uint bridges_laid = 0;
	const auto lay_writes = [&](const ArcWrites &writes) {
		for (const auto &[tile, piece] : writes.pieces) {
			if (Command<Commands::BuildDiagonalRoad>::Do(execute, tile, tile, rt, piece, false, false, false).Failed()) return tile;
		}
		for (const auto &[head, end] : writes.bridges) {
			if (IsTileType(head, TileType::TunnelBridge)) continue;
			if (!BuildTownBridge(head, end, rt)) return head;
			bridges_laid++;
		}
		for (const auto &[tile, bits] : writes.bits) {
			const RoadBits missing = missing_bits(writes, tile, bits);
			if (missing.Any() && Command<Commands::BuildRoad>::Do(execute, tile, missing, rt, {}, ring.town, BuildRoadFlags::None).Failed()) return tile;
			MakeMainRoadTile(tile);
		}
		return INVALID_TILE;
	};
	/* Each arc is tested whole, then laid, so an arc writes nothing or lays whole (DESIGN.md Ring boulevards). A refusal the test
	 * cannot see, a joint rule reading a tile the same arc lays earlier, puts the arc's tiles back from their snapshot. */
	std::vector<bool> arc_broken(arcs.size(), false);
	std::map<size_t, std::vector<TileIndex>> laid_ways;
	std::set<TileIndex> bridge_spans;
	for (size_t a = 0; a < arcs.size(); a++) {
		const TileIndex first = plan.tiles[arcs[a].first].tile;
		const ArcWrites writes = writes_of(a);
		const TileIndex refused = refused_write(writes);
		if (refused != INVALID_TILE) {
			Debug(map, 2, "Town ring boulevard {}: arc from {},{} not laid, {},{} refused", ring.town, TileX(first), TileY(first), TileX(refused), TileY(refused));
			stats.unlaid++;
			arc_broken[a] = true;
			continue;
		}
		TileSnapshot before;
		for (const auto &[tile, piece] : writes.pieces) before.Note(tile);
		for (const auto &[head, end] : writes.bridges) {
			before.Note(head);
			before.Note(end);
		}
		for (const auto &[tile, bits] : writes.bits) before.Note(tile);
		const std::vector<TileIndex> noted = before.Tiles();
		const std::vector<TileIndex> ends_before = FindRoadDeadEnds(noted);
		bridges_laid = 0;
		const TileIndex broke = lay_writes(writes);
		if (broke != INVALID_TILE) {
			Debug(map, 2, "Town ring boulevard {}: arc from {},{} taken back, {},{} refused when laid", ring.town, TileX(first), TileY(first), TileX(broke), TileY(broke));
			before.Restore();
			stats.broken++;
			_stats.ways += static_cast<uint>(writes.ways.size());
			_stats.broken += static_cast<uint>(writes.ways.size());
			arc_broken[a] = true;
			/* A stub there before the ring is not the boulevard's, so the dead end count sees only what the take-back missed. */
			std::ranges::copy_if(noted, std::back_inserter(stats.roads), [&](TileIndex tile) { return std::ranges::find(ends_before, tile) == ends_before.end(); });
			continue;
		}
		_stats.bridges += bridges_laid;
		for (const RingFallback *fallback : writes.ways) {
			const std::vector<Hop> &way = fallback->way;
			stats.detours++;
			_stats.ways++;
			_stats.tiles += static_cast<uint>(way.size() - 1);
			std::vector<TileIndex> &tiles = laid_ways[fallback->first];
			for (size_t h = 1; h < way.size(); h++) {
				const DiagDirection dir = DirectionTo(way[h - 1].tile, way[h].tile);
				for (TileIndex span = TileAddByDiagDir(way[h - 1].tile, dir); way[h].bridged && span != way[h].tile; span = TileAddByDiagDir(span, dir)) {
					tiles.push_back(span);
					bridge_spans.insert(span);
				}
				if (h + 1 < way.size()) tiles.push_back(way[h].tile);
			}
		}
		for (const EndLink *end : writes.end_links) {
			Debug(map, 3, "Town ring boulevard {} end link {},{} to {},{}", ring.town, TileX(end->link.outer), TileY(end->link.outer), TileX(end->link.inner), TileY(end->link.inner));
			stats.end_links++;
			stats.roads.insert(stats.roads.end(), {end->link.outer, end->link.median, end->link.inner});
		}
	}

	/* Each arc's tiles in order, and the ring places it runs beside, from the nearest ring place of each. */
	std::vector<TileIndex> outer_tiles;
	std::vector<std::vector<TileIndex>> arc_tiles;
	std::vector<bool> inner_in_arc(ring.tiles.size(), false);
	for (size_t a = 0; a < arcs.size(); a++) {
		const OuterArc &arc = arcs[a];
		std::vector<TileIndex> tiles;
		for (size_t k = 0; k < arc.length; k++) {
			const size_t i = plan.Step(arc.first, static_cast<int>(k));
			if (plan.Builds(i)) {
				tiles.push_back(plan.tiles[i].tile);
				continue;
			}
			const auto found = laid_ways.find(i);
			if (found != laid_ways.end()) std::ranges::copy(found->second, std::back_inserter(tiles));
		}
		if (arc_broken[a]) continue;
		std::vector<bool> beside(places, false);
		std::optional<size_t> previous;
		for (size_t t = 0; t <= tiles.size(); t++) {
			if (t == tiles.size() && (!loop || tiles.empty())) break;
			const TileIndex tile = tiles[t % tiles.size()];
			if (field.Depth(tile) == UINT8_MAX || field.Depth(tile) == 0) continue;
			const size_t source = field.source[field.Cell(tile)];
			if (!previous.has_value()) previous = source;
			const size_t ahead = (source + places - *previous) % places;
			const bool forward = ring.closed ? ahead <= places / 2 : source >= *previous;
			const size_t steps = forward ? (ring.closed ? ahead : source - *previous) : (ring.closed ? places - ahead : *previous - source);
			for (size_t s = 0; s <= steps; s++) beside[(*previous + (forward ? s : places - s)) % places] = true;
			previous = source;
		}
		/* An open arc's ring run lies between its end links' Ts, so the ring past them stays two-way. */
		const auto start_end = end_link_at.find(arc.first);
		const auto last_end = end_link_at.find(plan.Step(arc.first, static_cast<int>(arc.length) - 1));
		bool bounded = false;
		/* The place of ring tile @p tile, or places when another ring or none holds it. */
		const auto place_of = [&](TileIndex tile) {
			const uint32_t slot = _ring_slot[tile.base()];
			return slot == NO_RING || slot >> 16 != number || (slot & 0xFFFF) >= places ? places : static_cast<size_t>(slot & 0xFFFF);
		};
		if (start_end != end_link_at.end() && last_end != end_link_at.end()) {
			const size_t from = place_of(start_end->second.link.inner);
			const size_t to = place_of(last_end->second.link.inner);
			/* Of the two ways round from one end link's T to the other's, the one along the ring places the arc runs beside. */
			std::optional<std::vector<bool>> best;
			int best_score = INT_MIN;
			for (int step : {1, -1}) {
				if (from == places || to == places) break;
				std::vector<bool> run(places, false);
				bool reached = false;
				int score = 0;
				for (int k = 0; k <= static_cast<int>(places); k++) {
					const TileIndex at = RingTile(ring, from, step * k);
					const size_t q = at == INVALID_TILE ? places : place_of(at);
					if (q == places) break;
					run[q] = true;
					score += beside[q] ? 1 : -1;
					if (q != to) continue;
					reached = true;
					break;
				}
				if (!reached || score <= best_score) continue;
				best_score = score;
				best = std::move(run);
			}
			if (best.has_value()) {
				bounded = true;
				beside = std::move(*best);
			}
		}
		if (!bounded && !loop) Debug(map, 2, "Town ring boulevard {}: arc from {},{} has no ring run between its end links", ring.town, TileX(tiles.front()), TileY(tiles.front()));
		for (size_t q = 0; q < places; q++) {
			if (beside[q]) inner_in_arc[q] = true;
		}
		Debug(map, 3, "Town ring boulevard {} arc: {}", ring.town, TileList(tiles));
		outer_tiles.insert(outer_tiles.end(), tiles.begin(), tiles.end());
		arc_tiles.push_back(std::move(tiles));
	}

	/* Links across the median: arms carried on first, then one every few tiles between, each clear of any junction (DESIGN.md Ring boulevards). */
	const auto lone = [](TileIndex tile) {
		if (!IsNormalRoadTile(tile)) return IsTileType(tile, TileType::TunnelBridge);
		if (HasRoadHalfPieces(tile)) return HasExactlyOneBit(GetRoadHalfPieces(tile)) && !IsRoadHalfPieceJunctionTile(tile);
		return IsStraightRoad(GetRoadBits(tile, RoadTramType::Road));
	};
	std::vector<bool> link_broken(arc_tiles.size(), false);
	for (size_t a = 0; a < arc_tiles.size(); a++) {
		const std::vector<TileIndex> &tiles = arc_tiles[a];
		const size_t n = tiles.size();
		const auto link_at = [&](size_t k, bool arm) -> std::optional<RingLink> {
			if (!loop && (k < 2 || k + 2 >= n)) return std::nullopt;
			const auto along = [&](int offset) { return tiles[(k + n + offset) % n]; };
			if (!HasRoadHalfPieces(tiles[k]) && !InStraightOfFive(along)) return std::nullopt;
			for (DiagDirection inward : EnumRange(DiagDirection::End)) {
				if (!TakesRingLink(tiles[k], inward)) continue;
				const std::optional<RingLink> link = link_inward(tiles[k], inward, arm);
				if (link.has_value()) return link;
			}
			return std::nullopt;
		};
		const auto lay = [&](const RingLink &link, std::string_view kind) {
			Debug(map, 3, "Town ring boulevard {} {} {},{} to {},{}", ring.town, kind, TileX(link.outer), TileY(link.outer), TileX(link.inner), TileY(link.inner));
			if (LayRingLink(link, ring.town)) {
				stats.roads.insert(stats.roads.end(), {link.outer, link.median, link.inner});
				return true;
			}
			Debug(map, 2, "Town ring boulevard {}: link at {},{} broken off", ring.town, TileX(link.outer), TileY(link.outer));
			stats.broken++;
			link_broken[a] = true;
			return false;
		};
		std::vector<bool> junction(n, false);
		/* A crossing over a diagonal side takes the two tiles sharing a joint, counted once. */
		std::set<TileIndex> counted;
		for (size_t k = 0; k < n; k++) {
			if (lone(tiles[k])) continue;
			junction[k] = true;
			const bool end = !loop && (k == 0 || k + 1 == n);
			if (end || !IsRingCrossing(tiles[k]) || counted.contains(tiles[k])) continue;
			stats.crossings++;
			if (HasRoadHalfPieces(tiles[k])) counted.insert(TileAddByDiagDir(tiles[k], GetRoadHalfPieceJoint(tiles[k])));
		}
		if (!loop) {
			junction.front() = true;
			junction.back() = true;
		}
		/* An open arc's ends are its end links. */
		std::vector<bool> linked(n, false);
		if (!loop) {
			linked.front() = true;
			linked.back() = true;
		}
		for (size_t k = 0; k < n; k++) {
			if (junction[k]) continue;
			const std::optional<RingLink> link = link_at(k, true);
			if (!link.has_value() || !lay(*link, "arm link")) continue;
			junction[k] = true;
			linked[k] = true;
			stats.arm_links++;
		}
		/* Each split gets a link where the carriageways meet again at either end, so a driver can turn back (DESIGN.md Ring boulevards). */
		std::vector<bool> split(n);
		for (size_t k = 0; k < n; k++) split[k] = parted(tiles[k]);
		const auto wrap = [n](size_t k, int offset) {
			const int count = static_cast<int>(n);
			return static_cast<size_t>(((static_cast<int>(k) + offset) % count + count) % count);
		};
		const auto link_beside = [&](size_t from, int dir) {
			for (int d = 1; d <= static_cast<int>(SPLIT_LINK_REACH); d++) {
				const int at = static_cast<int>(from) + dir * d;
				if (!loop && (at < 0 || at >= static_cast<int>(n))) return false;
				const size_t k = wrap(from, dir * d);
				if (split[k]) return false;
				if (linked[k]) return true;
				if (junction[k] || junction[wrap(k, -1)] || junction[wrap(k, 1)]) continue;
				const std::optional<RingLink> link = link_at(k, false);
				if (!link.has_value() || !lay(*link, "split link")) continue;
				junction[k] = true;
				linked[k] = true;
				stats.split_links++;
				return true;
			}
			return false;
		};
		const bool all_split = std::ranges::all_of(split, std::identity{});
		for (size_t k = 0; k < n && !all_split; k++) {
			if (!split[k] || (split[wrap(k, -1)] && (loop || k > 0))) continue;
			size_t last = k;
			size_t length = 1;
			while (split[wrap(last, 1)] && (loop || last + 1 < n)) {
				last = wrap(last, 1);
				length++;
			}
			stats.split_lengths.push_back(static_cast<uint>(length));
			Debug(map, 3, "Town ring boulevard {} split of {} tiles from {},{} to {},{}", ring.town, length, TileX(tiles[k]), TileY(tiles[k]), TileX(tiles[last]), TileY(tiles[last]));
			for (const auto &[from, dir] : {std::pair{k, -1}, std::pair{last, 1}}) {
				if (!loop && (from == 0 || from + 1 == n)) continue;
				if (link_beside(from, dir)) continue;
				Debug(map, 2, "Town ring boulevard {}: split at {},{} has no link at its end", ring.town, TileX(tiles[from]), TileY(tiles[from]));
				stats.unlinked_splits++;
			}
		}
		const auto draw_gap = []() { return AVENUE_LINK_GAP_MIN + RandomRange(AVENUE_LINK_GAP_MAX - AVENUE_LINK_GAP_MIN + 1); };
		const auto first_junction = std::ranges::find(junction, true);
		const size_t begin = first_junction == junction.end() ? 0 : static_cast<size_t>(first_junction - junction.begin());
		const auto to_next = [&](const std::vector<bool> &marks, size_t step) {
			for (size_t ahead = step + 1; ahead < (loop ? step + n : n - begin); ahead++) {
				if (marks[(begin + ahead) % n]) return ahead - step;
			}
			return n;
		};
		size_t previous = 0;
		uint gap = draw_gap();
		for (size_t step = 1; step < n; step++) {
			const size_t k = (begin + step) % n;
			if (!loop && k < begin) break;
			if (junction[k]) {
				previous = step;
				gap = draw_gap();
				continue;
			}
			/* A link of any kind counts in the spacing, so none lands within AVENUE_LINK_GAP_MIN of the next. */
			if (step - previous < gap || to_next(junction, step) < AVENUE_END_GAP || to_next(linked, step) < AVENUE_LINK_GAP_MIN) continue;
			const std::optional<RingLink> link = link_at(k, false);
			if (!link.has_value() || !lay(*link, "link")) continue;
			junction[k] = true;
			linked[k] = true;
			previous = step;
			gap = draw_gap();
			stats.links++;
		}
		std::optional<size_t> last_link;
		std::optional<size_t> first_link;
		for (size_t k = 0; k < n; k++) {
			if (!linked[k]) continue;
			if (last_link.has_value() && k - *last_link < AVENUE_LINK_GAP_MIN) {
				stats.close_links++;
				Debug(map, 3, "Town ring boulevard {} links {} apart at {},{} and {},{}", ring.town, k - *last_link, TileX(tiles[*last_link]), TileY(tiles[*last_link]), TileX(tiles[k]), TileY(tiles[k]));
			}
			if (!first_link.has_value()) first_link = k;
			last_link = k;
		}
		if (loop && first_link.has_value() && first_link != last_link && *first_link + n - *last_link < AVENUE_LINK_GAP_MIN) stats.close_links++;
		/* A loop with no way across leaves the second ring unreachable. */
		if (loop && std::ranges::none_of(junction, std::identity{})) {
			Debug(map, 2, "Town ring boulevard {}: the second ring has no way across", ring.town);
			stats.refused++;
		}
	}

	RingWayCounts ways;
	for (size_t a = 0; a < arc_tiles.size(); a++) {
		if (!link_broken[a]) SetRingCarriagewayWay(arc_tiles[a], loop, true, ring.shape, ways);
	}
	if (std::ranges::all_of(inner_in_arc, std::identity{}) && ring.closed) {
		SetRingCarriagewayWay(ring.tiles, true, false, ring.shape, ways);
	} else {
		/* Each run of ring places beside an arc, from a place beside none so no run wraps round. */
		const auto none = std::ranges::find(inner_in_arc, false);
		const size_t origin = !ring.closed || none == inner_in_arc.end() ? 0 : static_cast<size_t>(none - inner_in_arc.begin());
		std::vector<TileIndex> run;
		for (size_t k = 0; k <= places; k++) {
			const size_t p = (origin + k) % places;
			if (k < places && inner_in_arc[p]) {
				run.push_back(ring.tiles[p]);
				continue;
			}
			SetRingCarriagewayWay(run, false, false, ring.shape, ways);
			run.clear();
		}
	}

	/* The median beside the arcs becomes a strip of trees, and everything between the carriageways is claimed. */
	/* The median ends at an end link: a tile past its median tile, seen from the arc, lies outside the boulevard.
	 * Only the nearest end link judges, since two arcs a refused place apart each reach the other's median. */
	const auto past_end_link = [&](TileIndex tile) {
		uint nearest = 4;
		bool past = false;
		for (const auto &[i, end] : end_link_at) {
			if (arc_of[i] < 0 || arc_broken[arc_of[i]]) continue;
			const uint distance = DistanceManhattan(tile, end.link.median);
			if (distance > nearest) continue;
			const bool beyond = DistanceManhattan(tile, end.after) > DistanceManhattan(end.link.median, end.after);
			past = distance < nearest ? beyond : past || beyond;
			nearest = distance;
		}
		return past;
	};
	/* Where the carriageways part, the land between them is left to the pockets: greened when narrow, else houses fill it. */
	std::vector<bool> parted_median(places);
	for (size_t q = 0; q < places; q++) parted_median[q] = inner_in_arc[q] && inner_moved[q];
	std::vector<std::pair<TileIndex, uint16_t>> median;
	for (size_t cell = 0; cell < field.depth.size(); cell++) {
		if (field.depth[cell] != 1 || !inner_in_arc[field.source[cell]] || parted_median[field.source[cell]]) continue;
		const TileIndex tile = field.TileOf(cell);
		if (past_end_link(tile)) continue;
		_avenue_claimed[tile.base()] = true;
		/* Beside a diagonal side every median tile takes a tree, a whole row as the carriageways' pieces leave room for. */
		const bool diagonal = IsRoadHalfPieceTile(ring.tiles[field.source[cell]]);
		if (IsOpenTownLand(tile)) median.emplace_back(tile, diagonal ? 0 : field.source[cell]);
	}
	LayMedian(median, ring.town);
	for (TileIndex tile : outer_tiles) _avenue_claimed[tile.base()] = true;
	std::ranges::copy_if(outer_tiles, std::back_inserter(stats.roads), [&](TileIndex tile) { return !bridge_spans.contains(tile); });
	LayRingPockets(field, outer_tiles, parted_median, ring.town, stats);

	const uint arcs_kept = static_cast<uint>(std::ranges::count(arc_broken, false));
	stats.arcs += arcs_kept;
	stats.loops += loop && arcs_kept > 0 ? 1 : 0;
	stats.inner += static_cast<uint>(std::ranges::count(inner_in_arc, true));
	stats.outer += static_cast<uint>(outer_tiles.size());
	uint covered_places = 0;
	for (size_t a = 0; a < arcs.size(); a++) {
		if (!arc_broken[a]) covered_places += static_cast<uint>(arcs[a].length);
	}
	Debug(map, 2, "Town ring boulevard {}: {} arcs over {} of {} second ring places, {} of {} ring tiles in an arc, {} fallbacks; refused {}", ring.town, arcs_kept,
			covered_places, count, std::ranges::count(inner_in_arc, true), places, stats.detours, RingRefusalText(refusals));
	Debug(map, 2, "Town ring boulevard {}: {}", ring.town, ways.Text());
	if (!stats.split_lengths.empty() || stats.cut_splits > 0) {
		std::string lengths;
		for (uint length : stats.split_lengths) lengths += fmt::format("{}{}", lengths.empty() ? "" : " ", length);
		Debug(map, 2, "Town ring boulevard {}: {} splits of {} tiles, {} split links, {} ends without, {} cut", ring.town, stats.split_lengths.size(), lengths,
				stats.split_links, stats.unlinked_splits, stats.cut_splits);
	}
}

/** Lays every laid ring's boulevard, before the green strips and avenues so they take the land it leaves. */
void LayRingBoulevards()
{
	const auto start = std::chrono::steady_clock::now();
	RingStats total;
	for (uint32_t number = 0; number < _rings.size(); number++) {
		const auto ring_start = std::chrono::steady_clock::now();
		RingStats stats;
		LayRingBoulevard(number, stats);
		total.Add(stats);
		const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - ring_start).count();
		if (GetDebugLevel(DebugLevelID::map) >= 2) {
			std::vector<TileIndex> roads = _rings[number].tiles;
			roads.insert(roads.end(), stats.roads.begin(), stats.roads.end());
			const std::vector<TileIndex> ends = FindRoadDeadEnds(roads);
			Debug(map, 2, "Town ring boulevard {}: {} dead ends{}{}", _rings[number].town, ends.size(), ends.empty() ? "" : " at ", TileList(ends));
		}
		Debug(map, 2, "Town ring boulevard {}: {} ring tiles{}, {} arcs ({} all round), {} ring and {} second ring tiles, {} cross links, {} arm links, {} end links, "
				"{} links under {} apart, {} crossings, {} short arcs dropped, {} arcs not laid, {} detours, {} green and {} wide pockets, {} refused, {} broken off, in {} us",
				_rings[number].town, _rings[number].tiles.size(), _rings[number].closed ? "" : " (open)", stats.arcs, stats.loops, stats.inner, stats.outer, stats.links,
				stats.arm_links, stats.end_links, stats.close_links, AVENUE_LINK_GAP_MIN, stats.crossings, stats.short_arcs, stats.unlaid, stats.detours, stats.green_pockets, stats.wide_pockets, stats.refused, stats.broken, us);
	}
	const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Town ring boulevards: {} rings ({} open, {} bare), {} arcs ({} all round), {} ring and {} second ring tiles, {} cross links, {} arm links, {} end links, "
			"{} crossings, {} splits ({} split links, {} ends without, {} cut), {} links under {} apart, {} short arcs dropped, {} arcs not laid, {} detours, {} refused, {} broken off, in {} us",
			total.rings, total.open, total.bare, total.arcs, total.loops, total.inner, total.outer, total.links, total.arm_links, total.end_links, total.crossings,
			total.split_lengths.size(), total.split_links, total.unlinked_splits, total.cut_splits, total.close_links, AVENUE_LINK_GAP_MIN, total.short_arcs, total.unlaid, total.detours, total.refused, total.broken, us);
}

/** Lays the avenues of the towns that take them, longest runs first. Each reads the map as the ones before left it. */
void LayAvenues(const std::vector<Town *> &towns, const std::vector<PlannedTown> &plans)
{
	const auto start = std::chrono::steady_clock::now();
	std::vector<AvenueRun> runs;
	std::vector<std::pair<TownID, bool>> drawn;
	for (size_t i = 0; i < towns.size(); i++) {
		if (!TakesAvenues(plans[i])) continue;
		/* Each town's forms come from its history or from the seed, half each (DESIGN.md Avenues). */
		const bool by_history = Chance16(1, 2);
		drawn.emplace_back(towns[i]->index, by_history);
		std::vector<AvenueRun> town_runs = FindAvenueRuns(towns[i], plans[i], by_history);
		std::ranges::move(town_runs, std::back_inserter(runs));
	}
	std::ranges::stable_sort(runs, std::ranges::greater{}, [](const AvenueRun &run) { return run.tiles.size(); });
	std::map<TownID, AvenueStats> per_town;
	for (const AvenueRun &run : runs) LayAvenue(run, per_town[run.town]);

	AvenueStats total;
	for (const auto &[town, by_history] : drawn) {
		const AvenueStats &stats = per_town[town];
		total.Add(stats);
		Debug(map, 2, "Town avenues {} by {}: {} runs, {} boulevards, {} split pairs, {} tiles, {} cross links, {} crossings, {} without room, {} refused, {} broken off", town,
				by_history ? "history" : "seed", stats.runs, stats.boulevards, stats.split_pairs, stats.tiles, stats.links, stats.crossings, stats.no_room, stats.refused, stats.broken);
	}
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Town avenues: {} towns, {} runs, {} boulevards, {} split pairs, {} tiles, {} cross links, {} crossings, {} without room, {} refused, {} broken off, in {} ms",
			drawn.size(), total.runs, total.boulevards, total.split_pairs, total.tiles, total.links, total.crossings, total.no_room, total.refused, total.broken, ms);
}

} // namespace

/** Whether @p tile is open grass, rough land, rocks or trees on grass that a green strip or a town zone can take. */
bool IsOpenTownLand(TileIndex tile)
{
	if (!IsOpenLand(tile) || IsBridgeAbove(tile)) return false;
	if (IsTileType(tile, TileType::Trees)) return GetTreeGround(tile) == TreeGround::Grass || GetTreeGround(tile) == TreeGround::Rough;
	return IsClearGround(tile, ClearGround::Grass) || IsClearGround(tile, ClearGround::Rough) || IsClearGround(tile, ClearGround::Rocks);
}

RoadBits RoadExitsFrom(TileIndex tile, DiagDirection in)
{
	const RoadBits exits = RoadExits(tile);
	if (!IsValidDiagDirection(in) || !IsNormalRoadTile(tile) || !IsRoadHalfPiecePairTile(tile)) return exits;
	const TrackBits carriageway = GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(ReverseDiagDir(in)));
	return exits & RoadHalfPiecesToRoadBits(carriageway);
}

Track RunStubPiece(TileIndex tile, DiagDirection street)
{
	const Track run = FindFirstTrack(GetRoadHalfPieces(tile));
	const DiagDirection along = OtherPieceEdge(run, ReverseDiagDir(street));
	/* On the run's last piece the stub's joint would face a plain straight, which no V tile's art draws. */
	if (!RoadHalfPieceContinuesAcross(tile, along)) return INVALID_TRACK;
	return PieceMeeting(street, along);
}

/**
 * Turns each T a way laid on a diagonal run into the 90 degree stub (DESIGN.md Diagonal roads, step 6): the mixed tile's
 * straight gives way to a piece square to the run, a V tile whose far end bends into the street. A T that a link carried
 * on across the run is a crossing and stays 45 degrees, as does a T on a run's last piece, one whose street comes off a
 * piece, or one whose stub the map refuses.
 */
static void LayTeeStubs()
{
	const DoCommandFlags execute{DoCommandFlag::Execute, DoCommandFlag::Auto, DoCommandFlag::NoWater};
	uint stubs = 0;
	uint crossings = 0;
	uint run_ends = 0;
	uint folds = 0;
	uint refused = 0;
	std::vector<TileIndex> ends;
	for (TileIndex tile : std::set<TileIndex>(_run_tees.begin(), _run_tees.end())) {
		if (!IsNormalRoadTile(tile) || !IsRoadHalfPieceMixedTile(tile)) continue;
		const DiagDirection joint = GetRoadHalfPieceJoint(tile);
		if (IsRoadHalfPieceJunctionTile(TileAddByDiagDir(tile, joint))) {
			crossings++;
			continue;
		}
		const DiagDirection street = ReverseDiagDir(joint);
		const Track stub = RunStubPiece(tile, street);
		if (stub == INVALID_TRACK) {
			run_ends++;
			continue;
		}
		/* A street that reaches the T off a piece would fold back on itself round the stub's corner. */
		const TileIndex before_tee = TileAddByDiagDir(tile, street);
		const TrackBits street_pieces = IsRoadHalfPieceTile(before_tee) ? GetRoadHalfPieces(before_tee) & RoadHalfPiecesMeeting(DiagDirToRoadBits(joint)) : TRACK_BIT_NONE;
		if (street_pieces != TRACK_BIT_NONE && (street_pieces & RoadHalfPiecesOpposite(TrackToTrackBits(stub))) == TRACK_BIT_NONE) {
			folds++;
			continue;
		}
		const RoadType rt = GetRoadTypeRoad(tile);
		TileSnapshot before;
		before.Note(tile);
		const CommandCost removed = Command<Commands::RemoveRoadLong>::Do(execute, tile, tile, rt, DiagDirToAxis(joint), false, true);
		const CommandCost laid = removed.Succeeded() ? Command<Commands::BuildDiagonalRoad>::Do(execute, tile, tile, rt, stub, false, false, false) : removed;
		if (laid.Failed()) {
			before.Restore();
			refused++;
			Debug(map, 2, "Town skeleton: stub at {},{} refused at its {}, kept as a 45 degree T", TileX(tile), TileY(tile), removed.Failed() ? "removal" : "piece");
			continue;
		}
		MakeMainRoadTile(tile);
		Debug(map, 2, "Town skeleton: stub at {},{}", TileX(tile), TileY(tile));
		stubs++;
		ends.push_back(tile);
		ends.push_back(before_tee);
	}
	_run_tees.clear();
	Debug(map, 1, "Town skeleton stubs: {} laid, kept 45 degrees: {} crossings, {} on a run's last piece, {} off a piece, {} refused, {} dead ends", stubs, crossings, run_ends, folds, refused, FindRoadDeadEnds(ends).size());
}

/** Logs the grid corners main roads turn in a ring's band and the steps they take along it there, before the boulevards lay the second ring. */
static void LogRingBandRoads()
{
	constexpr int REACH = RING_BAND_REACH;
	const auto off_ring = [](TileIndex tile) {
		int best = 0;
		for (int dy = -REACH; dy <= REACH; dy++) {
			for (int dx = std::abs(dy) - REACH; dx <= REACH - std::abs(dy); dx++) {
				const TileIndex near = TileAddWrap(tile, dx, dy);
				const int distance = std::abs(dx) + std::abs(dy);
				if (near != INVALID_TILE && _ring_slot[near.base()] != NO_RING && (best == 0 || distance < best)) best = distance;
			}
		}
		return best;
	};
	std::vector<TileIndex> corners;
	std::vector<TileIndex> along;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsNormalRoadTile(tile) || _ring_slot[tile.base()] != NO_RING) continue;
		const int off = off_ring(tile);
		if (off == 0) continue;
		const RoadBits bits = GetAnyRoadBits(tile, RoadTramType::Road, true);
		if (!HasRoadHalfPieces(tile) && CountBits(bits.base()) == 2 && !IsStraightRoad(bits)) corners.push_back(tile);
		for (DiagDirection dir : {DiagDirection::SE, DiagDirection::SW}) {
			const TileIndex next = TileAddByDiagDir(tile, dir);
			if (!bits.Any(DiagDirToRoadBits(dir)) || !IsValidTile(next) || !IsNormalRoadTile(next) || _ring_slot[next.base()] != NO_RING || off_ring(next) != off) continue;
			if (GetAnyRoadBits(next, RoadTramType::Road, true).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) along.push_back(tile);
		}
	}
	Debug(map, 1, "Town skeleton ring band: {} corners{}{}, {} steps along{}{}", corners.size(), corners.empty() ? "" : " at ", TileList(corners),
			along.size(), along.empty() ? "" : " from ", TileList(along));
}

/**
 * Lays the main roads of the planned towns before they grow: each town's shape roads, then a road between each pair of
 * neighbours the main road rule joins, nearest pairs first so the longer ones run along them, then the cities' green strips
 * and avenues.
 * @param towns The founded towns.
 * @param plans Each town's plan, in the same order.
 */
void LayTownSkeletons(const std::vector<Town *> &towns, const std::vector<PlannedTown> &plans)
{
	const auto start = std::chrono::steady_clock::now();
	_stats = {};
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	_rings.clear();
	_ring_slot.assign(Map::Size(), NO_RING);
	_ring_inside.assign(Map::Size(), false);
	_ring_band.assign(Map::Size(), false);
	_avenue_claimed.assign(Map::Size(), false);
	_run_tees.clear();
	for (size_t i = 0; i < towns.size(); i++) LayTownShape(towns[i], plans[i]);
	const SkeletonStats shapes = _stats;

	std::vector<std::tuple<uint, TownID, TownID>> pairs;
	for (const Town *town : towns) {
		for (const Town *neighbour : MainRoadNeighbours(town)) {
			const TownID a = std::min(town->index, neighbour->index);
			const TownID b = std::max(town->index, neighbour->index);
			pairs.emplace_back(DistanceManhattan(town->xy, neighbour->xy), a, b);
		}
	}
	/* A town whose neighbours all lie past the rule's reach still gets a road to the nearest town. */
	for (const Town *town : towns) {
		const auto joined = [&](const auto &pair) { return std::get<1>(pair) == town->index || std::get<2>(pair) == town->index; };
		if (std::ranges::any_of(pairs, joined)) continue;
		const Town *nearest = nullptr;
		for (const Town *other : towns) {
			if (other == town) continue;
			if (nearest == nullptr || DistanceManhattan(town->xy, other->xy) < DistanceManhattan(town->xy, nearest->xy)) nearest = other;
		}
		if (nearest == nullptr || DistanceManhattan(town->xy, nearest->xy) > FALLBACK_REACH) continue;
		pairs.emplace_back(DistanceManhattan(town->xy, nearest->xy), std::min(town->index, nearest->index), std::max(town->index, nearest->index));
	}
	std::ranges::sort(pairs);
	const auto [first, last] = std::ranges::unique(pairs);
	pairs.erase(first, last);
	_stats = {};
	for (const auto &[distance, a, b] : pairs) LayRoadBetween(Town::Get(a), Town::Get(b));
	_tables = {};
	if (GetDebugLevel(DebugLevelID::map) >= 1) LogRingBandRoads();
	LayRingBoulevards();
	LayTeeStubs();
	for (size_t i = 0; i < towns.size(); i++) LayGreenStrips(towns[i], plans[i]);
	LayAvenues(towns, plans);
	_rings = {};
	_ring_slot = {};
	_ring_inside = {};
	_ring_band = {};
	_avenue_claimed = {};
	/* Rings and avenues write one-way bits directly, and the scenario editor's random towns rebuild no cache after. */
	RecalculateRoadCachedOneWayStates();

	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Town skeletons: {} shape roads ({} not found, {} broken off), {} roads between {} pairs ({} not found, {} broken off), {} bridges, {} tiles, in {} ms",
			shapes.ways, shapes.failed, shapes.broken, _stats.ways, pairs.size(), _stats.failed, _stats.broken, shapes.bridges + _stats.bridges,
			shapes.tiles + _stats.tiles, ms);
}
