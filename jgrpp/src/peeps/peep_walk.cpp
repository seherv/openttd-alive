/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_walk.cpp A stop's walk zone, flooded over the walk graph (DESIGN.md Walk zones). Each tile is four quarter nodes.
 * A step to a neighbouring quarter costs half a tile. The map alone decides which steps a walker can take, so a zone is the same on
 * every client. Zones are saved, since a joining client cannot flood the map the server flooded. The map setters mark the tiles they
 * change while the game runs, and a station whose box holds a marked tile floods again before the next reads.
 */

#include "../stdafx.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep.h"
#include "peep_town.h"
#include "../bridge_map.h"
#include "../company_base.h"
#include "../console_func.h"
#include "../date_func.h"
#include "../house.h"
#include "../industry.h"
#include "../map_func.h"
#include "../night_lights.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../openttd.h"
#include "../road.h"
#include "../road_func.h"
#include "../road_light.h"
#include "../rail_map.h"
#include "../road_map.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../station_func.h"
#include "../station_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../tunnelbridge_map.h"
#include "../water_map.h"
#include "../viewport_func.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <optional>
#include <span>

#include "../safeguards.h"

bool _walk_zone_marking = false;
WalkZoneState _walk_zones;
WalkZoneStats _walk_zone_stats;
WalkPassageStats _walk_passage_stats;

/** Side of the square blocks the zone index sorts boxes into, as a power of two. */
static constexpr uint WALK_BLOCK_BITS = 4;

/** A station whose zone box overlaps a block, stored with that box so a lookup tests the box before finding the zone. */
struct WalkBlockEntry {
	StationID station;
	TileArea area;
};

/** Per block of the map, the stations whose zone box overlaps it, by index, rebuilt from the zones. */
static std::vector<std::vector<WalkBlockEntry>> _walk_blocks;
static uint _walk_blocks_wide = 0;
/** XOR of every zone's hash, fed to the state checksum. */
static uint64_t _walk_digest = 0;

/** What a walker can do on one tile. */
static constexpr uint8_t NO_PIECE_CORNER = 0xFF;

struct WalkTile {
	bool walkable = false; ///< Its quarters take steps.
	bool building = false; ///< A walk can end here, reached from a quarter beside it, but never pass through.
	bool bridge = false;   ///< A road bridge head, whose quarters on the bridge's edge step to the other head's.
	bool street = false;   ///< A road, road bridge head, drive-through stop or footpath plot, which a building beside it faces.
	RoadBits closed_arms{};  ///< Arms a step between two of its quarters must not cross.
	RoadBits closed_edges{}; ///< Edges a step out of it or into it must not cross.
	uint8_t closed_quarters = 0; ///< Quarters no step enters, by corner (bit 0 the far half along x, bit 1 along y).
	uint8_t piece_corner = NO_PIECE_CORNER; ///< A lone piece's corner quarter, whose two neighbours also step to each other in one step.
};

/** The arms of a paved road a walker must not cross: all of them but those with a crosswalk, none on a zebra, and none on a dead end, which walkers go round. */
static RoadBits PavedClosedArms(TileIndex tile, RoadBits arms)
{
	if (arms.Count() <= 1) return {};
	if (IsRoadLightTile(tile) && IsZebraRoadBits(tile)) return {};
	return arms & ~JunctionCrosswalkArms(tile);
}

/** The bits a tile's crosswalks go by, as JunctionCrosswalkArms reads them: its road's, or its tram track's on a tile with no road. */
static RoadBits GroundBits(RoadBits road, RoadBits tram)
{
	return road.Any() ? road : tram;
}

/** Whether a road has grass verges or bare land beside it: a country road walkers cross anywhere. GetRoadGroundSprite draws these unpaved. */
bool IsCountryRoadside(Roadside roadside)
{
	return roadside == Roadside::Barren || roadside == Roadside::Grass || roadside == Roadside::GrassRoadWorks;
}

/** A footpath plot: open to walk, and a street front for the houses beside it. */
static constexpr WalkTile FOOTPATH_WALK_TILE{.walkable = true, .street = true};

/** What a walker can do on @p tile, from the map alone. Every station tile reads as another stop's. The flood opens its own stop's. */
static WalkTile ClassifyWalkTile(TileIndex tile)
{
	WalkTile walk;
	switch (GetTileType(tile)) {
		case TileType::Clear:
		case TileType::Fields:
		case TileType::Trees:
			walk.walkable = true;
			return walk;

		case TileType::Object: {
			const ObjectType type = GetObjectType(tile);
			if (type == OBJECT_FOOTPATH) return FOOTPATH_WALK_TILE;
			walk.walkable = type == OBJECT_OWNED_LAND;
			walk.building = !walk.walkable;
			return walk;
		}

		case TileType::House:
			/* A backyard is a town's yard behind its houses, crossed as open land (DESIGN.md Quarter tiles and backyards). */
			if (IsPeepBackyardHouse(GetHouseType(tile))) {
				walk.walkable = true;
				return walk;
			}
			walk.building = true;
			return walk;

		case TileType::Industry:
			walk.building = true;
			return walk;

		/* A depot is a workplace (DESIGN.md Company jobs, Depots), entered from the land beside it. */
		case TileType::Railway:
			walk.building = IsRailDepot(tile);
			return walk;

		case TileType::Water:
			walk.building = IsShipDepot(tile);
			return walk;

		case TileType::Road:
			if (IsRoadDepot(tile)) {
				walk.building = true;
				return walk;
			}
			/* A motorway cuts a walk like a railway, its ramps included. */
			if (IsMotorwayRoadType(GetRoadTypeRoad(tile))) return walk;
			walk.walkable = true;
			walk.street = true;
			if (IsLevelCrossing(tile)) {
				const Axis axis = GetCrossingRoadAxis(tile);
				walk.closed_arms = AxisToRoadBits(axis);
				walk.closed_edges = AxisToRoadBits(OtherAxis(axis));
				return walk;
			}
			if (const TrackBits pieces = GetRoadHalfPieces(tile); HasExactlyOneBit(pieces) && GetRoadHalfPieceStraight(tile) == ROAD_NONE) {
				/* The kerb beside a run is a diagonal line, 3 half tiles a step along it, not the 4 of a stair (DESIGN.md Diagonal roads). */
				static constexpr std::array<uint8_t, TRACK_END> CORNER_OF_PIECE = {NO_PIECE_CORNER, NO_PIECE_CORNER, 0, 3, 1, 2};
				walk.piece_corner = CORNER_OF_PIECE[FindFirstTrack(pieces)];
			}
			if (IsCountryRoadside(GetRoadside(tile))) return walk;
			walk.closed_arms = PavedClosedArms(tile, GroundBits(GetRoadBits(tile, RoadTramType::Road), GetRoadBits(tile, RoadTramType::Tram)));
			/* A pair's median is too narrow to walk, as a straight has none (DESIGN.md Diagonal roads). */
			if (IsRoadHalfPiecePairTile(tile)) walk.closed_quarters = GetRoadHalfPieces(tile) == TRACK_BIT_HORZ ? 0b0110 : 0b1001;
			return walk;

		case TileType::Station:
			/* Another stop on a street keeps the street's pavements, else every rival stop would cut the town. */
			/* A motorway waypoint cuts as the motorway under it does. */
			if (IsDriveThroughStopTile(tile) && !IsMotorwayRoadType(GetRoadTypeRoad(tile))) {
				walk.walkable = true;
				walk.street = true;
				walk.closed_arms = AxisToRoadBits(GetDriveThroughStopAxis(tile));
			}
			return walk;

		case TileType::TunnelBridge:
			if (!IsRoadBridgeTile(tile) || IsMotorwayRoadType(GetRoadTypeRoad(tile))) return walk;
			walk.walkable = true;
			walk.bridge = true;
			walk.street = true;
			walk.closed_arms = PavedClosedArms(tile, GroundBits(GetCustomBridgeHeadRoadBits(tile, RoadTramType::Road), GetCustomBridgeHeadRoadBits(tile, RoadTramType::Tram)));
			walk.closed_edges = DiagDirToRoadBits(GetTunnelBridgeDirection(tile));
			return walk;

		default:
			return walk;
	}
}

/** How the walk graph reads @p tile, for the test console: walkable, a building or blocked, then the arms and edges a step must not cross as bits. */
std::string DescribeWalkTile(TileIndex tile)
{
	const WalkTile walk = ClassifyWalkTile(tile);
	const char *kind = walk.walkable ? (walk.bridge ? "bridge" : "walk") : (walk.building ? "building" : "blocked");
	const std::string quarters = walk.closed_quarters == 0 ? std::string() : fmt::format(" quarters {}", walk.closed_quarters);
	const std::string corner = walk.piece_corner == NO_PIECE_CORNER ? std::string() : fmt::format(" corner {}", walk.piece_corner);
	return fmt::format("{} arms {} edges {}{}{}", kind, walk.closed_arms.base(), walk.closed_edges.base(), quarters, corner);
}

static void PlaceTiles(TileIndex tile, std::vector<TileIndex> &tiles);

/** Whether @p walk, beside a building toward @p dir, is a street the building faces across an open edge. */
static bool FacesStreet(const WalkTile &walk, DiagDirection dir)
{
	return walk.street && !walk.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)));
}

/**
 * Whether the place made of @p place faces a street from any of its tiles (DESIGN.md Stranded houses). A place facing none is a back house, which
 * a walk can also cross into from a neighbouring building. @p walk_at(tile) reads how a walker sees a tile beside.
 */
template <typename WalkAt>
static bool PlaceHasStreetFront(std::span<const TileIndex> place, WalkAt &&walk_at)
{
	for (TileIndex part : place) {
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const TileIndex beside = TileBeside(part, dir);
			if (beside != INVALID_TILE && FacesStreet(walk_at(beside), dir)) return true;
		}
	}
	return false;
}

uint8_t WalkZone::HalvesTo(TileIndex tile) const
{
	if (this->halves.empty() || !this->area.Contains(tile)) return WALK_UNREACHED;
	const uint x = TileX(tile) - TileX(this->area.tile);
	const uint y = TileY(tile) - TileY(this->area.tile);
	return this->halves[y * this->area.w + x];
}

/** The reach of a stop part of @p type in tiles: 10 for train stations and airports, 6 for bus and tram stops and docks, 0 for parts peeps never board at (user, 2026-10-22, "for now"). */
uint StationTypeReachTiles(StationType type)
{
	switch (type) {
		case StationType::Rail:
		case StationType::Airport:
			return 10;
		case StationType::Bus:
		case StationType::Dock:
		case StationType::Oilrig:
			return 6;
		default:
			return 0;
	}
}

static uint PartReachTiles(TileIndex tile)
{
	if (IsAirsidePieceTile(tile)) return 0;
	return StationTypeReachTiles(GetStationType(tile));
}

/** The tiles of @p st's rect, which must not be empty. */
static TileArea StationRectArea(const Station *st)
{
	return TileArea(TileXY(st->rect.left, st->rect.top), TileXY(st->rect.right, st->rect.bottom));
}

/** The reach of @p st's walk zone in tiles: its passenger parts' longest, 0 when it has none. */
uint WalkReachTiles(const Station *st)
{
	if (st->rect.IsEmpty()) return 0;
	uint reach = 0;
	const TileArea rect = StationRectArea(st);
	for (TileIndex tile : rect) {
		if (IsTileType(tile, TileType::Station) && GetStationIndex(tile) == st->index) reach = std::max(reach, PartReachTiles(tile));
	}
	return reach;
}

/** Each step of a quarter grid toward a DiagDirection, in quarters along x and y. */
static constexpr std::array<std::pair<int, int>, 4> QUARTER_STEPS = {{{-1, 0}, {0, 1}, {1, 0}, {0, -1}}};

/** The two quarters of tile (@p tx, @p ty) on its edge toward @p dir, as quarter x and y, where a walk steps between it and a building there. */
static std::array<std::pair<uint, uint>, 2> EdgeQuarters(uint tx, uint ty, DiagDirection dir)
{
	const auto [dx, dy] = QUARTER_STEPS[to_underlying(dir)];
	std::array<std::pair<uint, uint>, 2> quarters;
	for (uint side = 0; side < 2; side++) {
		quarters[side] = {dx == 0 ? tx * 2 + side : tx * 2 + (dx > 0 ? 1 : 0), dy == 0 ? ty * 2 + side : ty * 2 + (dy > 0 ? 1 : 0)};
	}
	return quarters;
}

/** A place walkers set out from: a tile they start on and the tiles they walk from it. */
struct WalkStart {
	TileIndex tile;
	uint reach;
};

/**
 * Calls @p step(quarter x, quarter y, cost) for each step the walk graph allows from quarter (@p qx, @p qy) of the quarter grid on @p area,
 * two quarters a tile each way: to each quarter beside it, and from a bridge head's quarter on the bridge's edge to the other head's.
 * @p tile_at(tile x, tile y) gives how a walker reads a tile of @p area.
 */
template <typename TileAt, typename Step>
static inline void ForEachWalkStep(const TileArea &area, uint qx, uint qy, TileAt &&tile_at, Step &&step)
{
	const uint qw = area.w * 2;
	const uint qh = area.h * 2;
	const uint tx = qx / 2;
	const uint ty = qy / 2;
	const WalkTile &from = tile_at(tx, ty);
	/* A search seeded in a closed quarter must not leave it, or a step would go only one way. */
	if (HasBit(from.closed_quarters, (qx % 2) | (qy % 2) << 1)) return;
	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		const int nqx = static_cast<int>(qx) + QUARTER_STEPS[to_underlying(dir)].first;
		const int nqy = static_cast<int>(qy) + QUARTER_STEPS[to_underlying(dir)].second;
		if (nqx < 0 || nqy < 0 || nqx >= static_cast<int>(qw) || nqy >= static_cast<int>(qh)) continue;
		const uint ntx = static_cast<uint>(nqx) / 2;
		const uint nty = static_cast<uint>(nqy) / 2;
		const uint corner = (static_cast<uint>(nqx) % 2) | (static_cast<uint>(nqy) % 2) << 1;
		if (ntx == tx && nty == ty) {
			/* Within a tile, a step along x passes the arm on the quarter's side of y, and a step along y the arm on its side of x. */
			const bool along_x = DiagDirToAxis(dir) == Axis::X;
			const RoadBits arm = along_x ? (qy % 2 == 0 ? ROAD_NW : ROAD_SE) : (qx % 2 == 0 ? ROAD_NE : ROAD_SW);
			if (from.closed_arms.Any(arm) || HasBit(from.closed_quarters, corner)) continue;
		} else {
			const WalkTile &to = tile_at(ntx, nty);
			if (!to.walkable || HasBit(to.closed_quarters, corner) || from.closed_edges.Any(DiagDirToRoadBits(dir)) || to.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
		}
		step(static_cast<uint>(nqx), static_cast<uint>(nqy), 1u);
	}
	const uint here = (qx % 2) | (qy % 2) << 1;
	if (from.piece_corner != NO_PIECE_CORNER && (here ^ from.piece_corner) != 3 && here != from.piece_corner && !HasBit(from.closed_quarters, here ^ 3)) {
		step(qx ^ 1, qy ^ 1, 1u);
	}
	if (!from.bridge) return;
	const TileIndex head = TileXY(TileX(area.tile) + tx, TileY(area.tile) + ty);
	const DiagDirection dir = GetTunnelBridgeDirection(head);
	const bool on_bridge_edge = DiagDirToAxis(dir) == Axis::X ? (qx % 2 == (dir == DiagDirection::SW ? 1u : 0u)) : (qy % 2 == (dir == DiagDirection::SE ? 1u : 0u));
	if (!on_bridge_edge) return;
	const TileIndex other = GetOtherTunnelBridgeEnd(head);
	if (!area.Contains(other)) return;
	/* The other head's quarter on its bridge edge, on the same side of the bridge, at the cost of walking the deck. */
	const uint ox = (TileX(other) - TileX(area.tile)) * 2 + (DiagDirToAxis(dir) == Axis::X ? 1 - qx % 2 : qx % 2);
	const uint oy = (TileY(other) - TileY(area.tile)) * 2 + (DiagDirToAxis(dir) == Axis::Y ? 1 - qy % 2 : qy % 2);
	step(ox, oy, DistanceManhattan(head, other) * 2 - 1);
}

/**
 * Floods the quarter grid of @p area from every quarter of @p starts. Steps cost 1 or a bridge's length, so buckets by distance find each quarter's
 * shortest walk. It stops at the reach, since a zone takes no tile or building beyond it.
 * @param area The zone's box.
 * @param tiles How a walker reads each tile of @p area, row by row.
 * @param starts The tiles the walks start from.
 * @param reach The reach in half tiles.
 * @param[out] quarters Each quarter's half tiles walked, row by row, UINT32_MAX where no walk within the reach gets.
 */
static void FloodWalkQuarters(const TileArea &area, std::span<const WalkTile> tiles, std::span<const TileIndex> starts, uint reach, std::vector<uint32_t> &quarters)
{
	const uint w = area.w;
	const uint qw = w * 2;
	quarters.assign(qw * area.h * 2, UINT32_MAX);
	std::vector<std::vector<uint32_t>> buckets(reach + 1);
	auto reach_quarter = [&](uint qx, uint qy, uint halves) {
		const uint q = qy * qw + qx;
		if (halves > reach || halves >= quarters[q]) return;
		quarters[q] = halves;
		buckets[halves].push_back(q);
	};
	/* The starts in tile order, as the flood of every tile of the box met them. */
	std::vector<uint> start_tiles;
	for (TileIndex tile : starts) start_tiles.push_back((TileY(tile) - TileY(area.tile)) * w + TileX(tile) - TileX(area.tile));
	std::ranges::sort(start_tiles);
	for (uint t : start_tiles) {
		for (uint corner = 0; corner < 4; corner++) reach_quarter((t % w) * 2 + (corner & 1), (t / w) * 2 + (corner >> 1), 0);
	}
	const auto tile_at = [&](uint tx, uint ty) -> const WalkTile & { return tiles[ty * w + tx]; };
	for (uint halves = 0; halves < reach; halves++) {
		for (size_t i = 0; i < buckets[halves].size(); i++) {
			const uint q = buckets[halves][i];
			if (quarters[q] != halves) continue;
			ForEachWalkStep(area, q % qw, q / qw, tile_at, [&](uint nqx, uint nqy, uint cost) { reach_quarter(nqx, nqy, halves + cost); });
		}
	}
}

/** Tiles round a passage's line its walk round can go, and the walk round's cap in half tiles. */
static constexpr uint WALK_PASSAGE_RADIUS = 12;
static constexpr uint WALK_PASSAGE_CAP = 4 * WALK_PASSAGE_RADIUS;
/** The least a footpath saves on the walk round, in tiles (user, 2026-10-26, "need 4/4"). */
static constexpr uint WALK_PASSAGE_MIN_GAIN_TILES = 4;
/**
 * The Chebyshev distance from a footpath to the nearest other. It is the floor GetFootpathShape in object_cmd.cpp needs, since it takes a footpath of the
 * same axis just before a plot for its passage. The gain test already reads other footpaths as walkable (DESIGN.md Stranded houses).
 */
static constexpr uint WALK_PASSAGE_SPACING = 2;

static bool IsFootpathTile(TileIndex tile)
{
	return IsTileType(tile, TileType::Object) && GetObjectType(tile) == OBJECT_FOOTPATH;
}

/** Whether @p tile ends a footpath's line, where a house closes the passage. A footpath's view holds the axis walkers cross it along. */
bool IsWalkPassageEnd(TileIndex tile)
{
	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		const TileIndex beside = TileAddByDiagDir(tile, dir);
		if (IsValidTile(beside) && IsFootpathTile(beside) && Object::GetByTile(beside)->view == to_underlying(DiagDirToAxis(dir))) return true;
	}
	return false;
}

/** The tile @p steps plots along @p line from its first, which can lie before it, nothing off the map. */
static std::optional<TileIndex> WalkPassageTile(const WalkPassageLine &line, int steps)
{
	const int x = static_cast<int>(TileX(line.first)) + (line.axis == Axis::X ? steps : 0);
	const int y = static_cast<int>(TileY(line.first)) + (line.axis == Axis::Y ? steps : 0);
	if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) return std::nullopt;
	return TileXY(x, y);
}

/**
 * Whether @p line passes the rule's cheap tests, run before any flood: the tiles at both ends walkable and one a street, and no footpath within
 * WALK_PASSAGE_SPACING - 1 tiles of a plot.
 */
bool WalkPassageOpen(const WalkPassageLine &line)
{
	const std::optional<TileIndex> front = WalkPassageTile(line, -1);
	const std::optional<TileIndex> behind = WalkPassageTile(line, line.plots);
	if (!front.has_value() || !behind.has_value()) return false;
	if (!IsTileType(*front, TileType::Road) && !IsTileType(*behind, TileType::Road)) return false;
	if (!ClassifyWalkTile(*front).walkable || !ClassifyWalkTile(*behind).walkable) return false;

	const TileIndex last = *WalkPassageTile(line, line.plots - 1);
	const uint crowd = WALK_PASSAGE_SPACING - 1;
	const uint x0 = TileX(line.first) > crowd ? TileX(line.first) - crowd : 0;
	const uint y0 = TileY(line.first) > crowd ? TileY(line.first) - crowd : 0;
	const uint x1 = std::min(TileX(last) + crowd, Map::MaxX());
	const uint y1 = std::min(TileY(last) + crowd, Map::MaxY());
	for (uint y = y0; y <= y1; y++) {
		for (uint x = x0; x <= x1; x++) {
			if (IsFootpathTile(TileXY(x, y))) return false;
		}
	}
	return true;
}

/**
 * The rule a town lays a footpath by (DESIGN.md Walk passages), for the start pass and for growth alike: the half tiles a footpath on @p line saves,
 * nothing when it saves less than WALK_PASSAGE_MIN_GAIN_TILES or fails WalkPassageOpen. The walk round floods the walk graph from the front end's
 * quarters on the line's edge to the back end's, within WALK_PASSAGE_RADIUS tiles, with the line's plots read as buildings whatever stands on them,
 * and the walk through is 3 half tiles over one plot, 5 over two. Where no walk round gets there, an end that is no street must reach one, else the
 * footpath leads nowhere. It reads only the map, so it can decide game state.
 */
std::optional<uint> WalkPassageGain(const WalkPassageLine &line)
{
	if (!WalkPassageOpen(line)) return std::nullopt;
	const TileIndex front = *WalkPassageTile(line, -1);
	const TileIndex behind = *WalkPassageTile(line, line.plots);
	const TileIndex last = *WalkPassageTile(line, line.plots - 1);

	_walk_passage_stats.floods++;
	const uint x0 = TileX(line.first) > WALK_PASSAGE_RADIUS ? TileX(line.first) - WALK_PASSAGE_RADIUS : 0;
	const uint y0 = TileY(line.first) > WALK_PASSAGE_RADIUS ? TileY(line.first) - WALK_PASSAGE_RADIUS : 0;
	const uint w = std::min(TileX(line.first) + WALK_PASSAGE_RADIUS + 1, Map::SizeX()) - x0;
	const uint h = std::min(TileY(line.first) + WALK_PASSAGE_RADIUS + 1, Map::SizeY()) - y0;
	const TileArea area(TileXY(x0, y0), w, h);
	/* Reused, since growth asks on every house a town builds where the ends pass. Tiles are read as the flood first steps on them. */
	static std::vector<WalkTile> tiles;
	static std::vector<uint8_t> read;
	static std::vector<uint32_t> quarters;
	static std::array<std::vector<uint32_t>, WALK_PASSAGE_CAP + 1> buckets;
	tiles.resize(w * h);
	read.assign(w * h, 0);
	const uint qw = w * 2;
	const auto tile_at = [&](uint tx, uint ty) -> const WalkTile & {
		const uint t = ty * w + tx;
		if (read[t] != 0) return tiles[t];
		read[t] = 1;
		const TileIndex tile = TileXY(x0 + tx, y0 + ty);
		const bool on_line = line.axis == Axis::X ? (TileY(tile) == TileY(line.first) && TileX(tile) >= TileX(line.first) && TileX(tile) <= TileX(last))
				: (TileX(tile) == TileX(line.first) && TileY(tile) >= TileY(line.first) && TileY(tile) <= TileY(last));
		tiles[t] = on_line ? WalkTile{.building = true} : ClassifyWalkTile(tile);
		return tiles[t];
	};
	/* The half tiles from @p end's two quarters on its edge with the line to the first quarter @p is_target takes, past the cap when none. */
	const bool along_x = line.axis == Axis::X;
	const auto flood = [&](TileIndex end, auto &&is_target) {
		quarters.assign(qw * h * 2, UINT32_MAX);
		for (auto &bucket : buckets) bucket.clear();
		const auto reach_quarter = [&](uint qx, uint qy, uint halves) {
			const uint q = qy * qw + qx;
			if (halves > WALK_PASSAGE_CAP || halves >= quarters[q]) return;
			quarters[q] = halves;
			buckets[halves].push_back(q);
		};
		const bool before = end == front;
		const uint ex = (TileX(end) - x0) * 2 + (along_x && before ? 1 : 0);
		const uint ey = (TileY(end) - y0) * 2 + (!along_x && before ? 1 : 0);
		for (uint side = 0; side < 2; side++) reach_quarter(along_x ? ex : ex + side, along_x ? ey + side : ey, 0);
		for (uint halves = 0; halves <= WALK_PASSAGE_CAP; halves++) {
			for (size_t i = 0; i < buckets[halves].size(); i++) {
				const uint q = buckets[halves][i];
				if (quarters[q] != halves) continue;
				if (is_target(q % qw, q / qw)) return halves;
				ForEachWalkStep(area, q % qw, q / qw, tile_at, [&](uint nqx, uint nqy, uint cost) { reach_quarter(nqx, nqy, halves + cost); });
			}
		}
		return WALK_PASSAGE_CAP + 1;
	};
	/* The back end's two quarters on its edge facing the line. */
	const uint bx = (TileX(behind) - x0) * 2;
	const uint by = (TileY(behind) - y0) * 2;
	const uint around = flood(front, [&](uint qx, uint qy) { return along_x ? (qx == bx && qy / 2 == by / 2) : (qy == by && qx / 2 == bx / 2); });
	const uint through = line.plots == 1 ? 3 : 5;
	if (around < through + WALK_PASSAGE_MIN_GAIN_TILES * 2) return std::nullopt;
	if (around <= WALK_PASSAGE_CAP) return around - through;
	const auto is_street = [&](uint qx, uint qy) { return IsTileType(TileXY(x0 + qx / 2, y0 + qy / 2), TileType::Road); };
	for (const TileIndex end : {front, behind}) {
		if (!IsTileType(end, TileType::Road) && flood(end, is_street) > WALK_PASSAGE_CAP) return std::nullopt;
	}
	return around - through;
}

/**
 * Floods a walk zone over the map from @p starts, each tile within its own reach. It reads only the map, never random or client-local state,
 * so it can serve as game state. The start tiles open as walkable whatever stands on them. Each reach floods on its own from 0, and a tile keeps
 * the shortest walk of those that reach it within their own reach, so a mixed stop's bus part reads its own distances.
 * @param box The tiles the zone's box grows from by the longest reach, for a station its rect.
 * @param starts The tiles walks start from, all within @p box.
 * @return Each tile's walked half tiles, with no halves when there is no start.
 */
static WalkZone FloodWalkZoneFrom(const TileArea &box, std::span<const WalkStart> starts)
{
	WalkZone zone;
	if (starts.empty()) return zone;
	std::vector<uint> reaches;
	for (const WalkStart &start : starts) reaches.push_back(start.reach);
	std::ranges::sort(reaches);
	reaches.erase(std::ranges::unique(reaches).begin(), reaches.end());

	zone.area = box;
	/* One ring past the reach, so a building at the reach's edge sees whether a street lies beside it. */
	zone.area.Expand(reaches.back() + 1);
	const uint w = zone.area.w;
	const uint h = zone.area.h;
	const uint x0 = TileX(zone.area.tile);
	const uint y0 = TileY(zone.area.tile);

	std::vector<WalkTile> tiles(w * h);
	for (uint y = 0; y < h; y++) {
		for (uint x = 0; x < w; x++) {
			tiles[y * w + x] = ClassifyWalkTile(TileXY(x0 + x, y0 + y));
		}
	}
	/* Every part's tiles open for every reach's walkers, so a walk through another part reads as before. A drive-through part stays a street front. */
	for (const WalkStart &start : starts) {
		WalkTile &walk = tiles[(TileY(start.tile) - y0) * w + TileX(start.tile) - x0];
		walk = WalkTile{.walkable = true, .street = walk.street};
	}

	const uint qw = w * 2;
	std::vector<std::vector<uint32_t>> floods(reaches.size());
	std::vector<TileIndex> group;
	for (size_t g = 0; g < reaches.size(); g++) {
		group.clear();
		for (const WalkStart &start : starts) {
			if (start.reach == reaches[g]) group.push_back(start.tile);
		}
		FloodWalkQuarters(zone.area, tiles, group, reaches[g] * 2, floods[g]);
	}

	zone.halves.assign(w * h, WALK_UNREACHED);
	for (uint ty = 0; ty < h; ty++) {
		for (uint tx = 0; tx < w; tx++) {
			if (!tiles[ty * w + tx].walkable) continue;
			for (size_t g = 0; g < reaches.size(); g++) {
				uint32_t best = UINT32_MAX;
				for (uint corner = 0; corner < 4; corner++) best = std::min(best, floods[g][(ty * 2 + (corner >> 1)) * qw + tx * 2 + (corner & 1)]);
				if (best <= reaches[g] * 2) zone.halves[ty * w + tx] = std::min(zone.halves[ty * w + tx], static_cast<uint8_t>(best));
			}
		}
	}

	/*
	 * A building is reached half a tile on from a walkable quarter beside it. A back house, one facing no street, is also reached through its
	 * neighbouring buildings, a tile each, whichever is shorter (DESIGN.md Stranded houses).
	 */
	std::vector<std::vector<uint8_t>> building_halves(reaches.size(), std::vector<uint8_t>(w * h, WALK_UNREACHED));
	for (uint ty = 0; ty < h; ty++) {
		for (uint tx = 0; tx < w; tx++) {
			if (!tiles[ty * w + tx].building) continue;
			for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
				const int ntx = static_cast<int>(tx) + QUARTER_STEPS[to_underlying(dir)].first;
				const int nty = static_cast<int>(ty) + QUARTER_STEPS[to_underlying(dir)].second;
				if (ntx < 0 || nty < 0 || ntx >= static_cast<int>(w) || nty >= static_cast<int>(h)) continue;
				const WalkTile &beside = tiles[nty * w + ntx];
				if (!beside.walkable || beside.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
				for (const auto &[sqx, sqy] : EdgeQuarters(ntx, nty, ReverseDiagDir(dir))) {
					for (size_t g = 0; g < reaches.size(); g++) {
						const uint32_t walked = floods[g][sqy * qw + sqx];
						if (walked == UINT32_MAX) continue;
						if (walked + 1 <= reaches[g] * 2) building_halves[g][ty * w + tx] = std::min<uint32_t>(building_halves[g][ty * w + tx], walked + 1);
					}
				}
			}
		}
	}
	/* Per tile of the box whether its place is a back house, -1 until asked, read off the map past the box too. */
	std::vector<int8_t> back(w * h, -1);
	std::vector<TileIndex> place;
	const auto walk_at = [&](TileIndex tile) {
		return zone.area.Contains(tile) ? tiles[(TileY(tile) - y0) * w + TileX(tile) - x0] : ClassifyWalkTile(tile);
	};
	const auto is_back = [&](uint t) {
		if (back[t] < 0) {
			PlaceTiles(TileXY(x0 + t % w, y0 + t / w), place);
			const int8_t place_back = PlaceHasStreetFront(place, walk_at) ? 0 : 1;
			for (TileIndex part : place) {
				if (zone.area.Contains(part)) back[(TileY(part) - y0) * w + TileX(part) - x0] = place_back;
			}
		}
		return back[t] == 1;
	};
	std::vector<std::vector<uint32_t>> building_buckets;
	for (size_t g = 0; g < reaches.size(); g++) {
		const uint reach = reaches[g] * 2;
		std::vector<uint8_t> &halves_to = building_halves[g];
		building_buckets.assign(reach + 1, {});
		for (uint t = 0; t < w * h; t++) {
			if (halves_to[t] != WALK_UNREACHED) building_buckets[halves_to[t]].push_back(t);
		}
		for (uint halves = 0; halves + 2 <= reach; halves++) {
			for (size_t i = 0; i < building_buckets[halves].size(); i++) {
				const uint t = building_buckets[halves][i];
				if (halves_to[t] != halves) continue;
				for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
					const int ntx = static_cast<int>(t % w) + QUARTER_STEPS[to_underlying(dir)].first;
					const int nty = static_cast<int>(t / w) + QUARTER_STEPS[to_underlying(dir)].second;
					if (ntx < 0 || nty < 0 || ntx >= static_cast<int>(w) || nty >= static_cast<int>(h)) continue;
					const uint n = nty * w + ntx;
					if (!tiles[n].building || halves_to[n] <= halves + 2 || !is_back(n)) continue;
					halves_to[n] = static_cast<uint8_t>(halves + 2);
					building_buckets[halves + 2].push_back(n);
				}
			}
		}
		for (uint t = 0; t < w * h; t++) zone.halves[t] = std::min(zone.halves[t], halves_to[t]);
	}
	return zone;
}

/**
 * Floods the walk zone of @p st: the tiles a walker reaches from its passenger parts, each part within its own reach.
 * @param st The station the walks start from.
 * @param reach_override A reach in tiles for every passenger part alike, at most WALK_MAX_REACH_TILES, or 0 for each part's own.
 * @return Each tile's walked half tiles, with no halves when the station has no passenger part.
 */
WalkZone FloodWalkZone(const Station *st, uint reach_override)
{
	if (st->rect.IsEmpty()) return {};
	const TileArea rect = StationRectArea(st);
	std::vector<WalkStart> parts;
	for (TileIndex tile : rect) {
		if (!IsTileType(tile, TileType::Station) || GetStationIndex(tile) != st->index) continue;
		const uint part = PartReachTiles(tile);
		if (part == 0) continue;
		parts.push_back({tile, reach_override != 0 ? std::min(reach_override, WALK_MAX_REACH_TILES) : part});
	}
	return FloodWalkZoneFrom(rect, parts);
}

/**
 * Floods the zone a new stop part of @p type would get on @p selection, before it is built, for the build preview. The selection's tiles start
 * the walks whatever stands on them. The dock tool's selection already holds both of a dock's tiles. Drawing alone reads it, on this client.
 * @param selection The tiles the part would stand on, within the map.
 * @param type The part's kind.
 * @return The zone, with no halves for a part peeps never board at.
 */
WalkZone FloodWalkZonePreview(const TileArea &selection, StationType type)
{
	const uint reach = StationTypeReachTiles(type);
	if (reach == 0 || selection.w == 0 || selection.h == 0) return {};
	std::vector<WalkStart> starts;
	for (TileIndex tile : selection) starts.push_back({tile, reach});
	return FloodWalkZoneFrom(selection, starts);
}

static uint64_t HashWalkZone(StationID station, const WalkZone &zone)
{
	uint64_t hash = 0xCBF29CE484222325ULL ^ (static_cast<uint64_t>(station.base()) << 40) ^ (static_cast<uint64_t>(zone.area.tile.base()) << 8) ^ (static_cast<uint64_t>(zone.area.w) << 20) ^ zone.area.h;
	for (uint8_t halves : zone.halves) hash = (hash ^ halves) * 0x100000001B3ULL;
	return hash;
}

/** The index of @p tile's block in #_walk_blocks. */
static size_t WalkBlockOf(TileIndex tile)
{
	return (TileY(tile) >> WALK_BLOCK_BITS) * _walk_blocks_wide + (TileX(tile) >> WALK_BLOCK_BITS);
}

/** Sizes the index to the map first, then calls @p fn with each block of #_walk_blocks that @p area overlaps. */
template <typename F>
static void ForWalkBlocks(const TileArea &area, F fn)
{
	if (_walk_blocks.empty()) {
		_walk_blocks_wide = (Map::SizeX() + (1U << WALK_BLOCK_BITS) - 1) >> WALK_BLOCK_BITS;
		const uint high = (Map::SizeY() + (1U << WALK_BLOCK_BITS) - 1) >> WALK_BLOCK_BITS;
		_walk_blocks.resize(_walk_blocks_wide * high);
	}
	const uint x1 = TileX(area.tile) >> WALK_BLOCK_BITS;
	const uint y1 = TileY(area.tile) >> WALK_BLOCK_BITS;
	const uint x2 = (TileX(area.tile) + area.w - 1) >> WALK_BLOCK_BITS;
	const uint y2 = (TileY(area.tile) + area.h - 1) >> WALK_BLOCK_BITS;
	for (uint y = y1; y <= y2; y++) {
		for (uint x = x1; x <= x2; x++) fn(_walk_blocks[y * _walk_blocks_wide + x]);
	}
}

static void IndexWalkZone(StationID station, const WalkZone &zone)
{
	ForWalkBlocks(zone.area, [station, &zone](std::vector<WalkBlockEntry> &block) {
		block.insert(std::ranges::lower_bound(block, station, {}, &WalkBlockEntry::station), {station, zone.area});
	});
	_walk_digest ^= HashWalkZone(station, zone);
}

static void UnindexWalkZone(StationID station, const WalkZone &zone)
{
	ForWalkBlocks(zone.area, [station](std::vector<WalkBlockEntry> &block) {
		auto it = std::ranges::lower_bound(block, station, {}, &WalkBlockEntry::station);
		if (it != block.end() && it->station == station) block.erase(it);
	});
	_walk_digest ^= HashWalkZone(station, zone);
}

/** Rebuilds the block index and the digest from the loaded zones. */
void RebuildWalkIndex()
{
	_walk_blocks.clear();
	_walk_digest = 0;
	for (const auto &[station, zone] : _walk_zones.zones) IndexWalkZone(station, zone);
}

const WalkZone *GetWalkZone(StationID station)
{
	auto it = _walk_zones.zones.find(station);
	return it == _walk_zones.zones.end() ? nullptr : &it->second;
}

/**
 * Floods the zone of @p station again from the map, updates the block index and digest, and updates its acceptance when the zone changed.
 * @param station The station.
 * @param show_msg Whether a change of acceptance shows its news, as the big tick's would.
 * @return Whether the zone changed.
 */
static bool RefloodWalkZone(StationID station, bool show_msg)
{
	Station *st = Station::GetIfValid(station);
	const auto started = std::chrono::steady_clock::now();
	WalkZone fresh = st != nullptr ? FloodWalkZone(st) : WalkZone{};
	_walk_zone_stats.flood_us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
	_walk_zone_stats.refloods++;
	auto it = _walk_zones.zones.find(station);
	if (it == _walk_zones.zones.end()) {
		if (fresh.halves.empty()) return false;
		it = _walk_zones.zones.try_emplace(station).first;
	} else {
		if (it->second == fresh) return false;
		UnindexWalkZone(station, it->second);
		MarkWalkCoverageDirty(station, it->second.area);
	}
	_walk_zone_stats.changed++;
	if (fresh.halves.empty()) {
		_walk_zones.zones.erase(it);
	} else {
		it->second = std::move(fresh);
		IndexWalkZone(station, it->second);
		MarkWalkCoverageDirty(station, it->second.area);
	}
	/* Passengers get off where the zone reaches, so its acceptance follows the zone at once. */
	if (st != nullptr) UpdateStationAcceptance(st, show_msg);
	return true;
}

/** Marks of tiles and stations ever made, read by nothing but the console to tell whether a line marked anything. */
static uint64_t _walk_marks_made = 0;

uint64_t WalkMarksMade()
{
	return _walk_marks_made;
}

void MarkWalkTile(TileIndex tile)
{
	_walk_marks_made++;
	_walk_zones.marked_tiles.push_back(tile);
	_walk_zone_stats.marks++;
	NoteWalkPairMark(tile);
}

/** Marks @p station to flood again, while the game runs, for a change to its own tiles that can move its box. */
void MarkWalkStation(StationID station)
{
	if (!_walk_zone_marking) return;
	_walk_marks_made++;
	_walk_zones.marked_stations.push_back(station);
	NoteWalkPairStation(station);
}

/**
 * The marked tiles, plus every tile of each building beside one: a street there gives the whole place a front, and a zone holding any part of it
 * floods differently, though its box can miss the mark (DESIGN.md Stranded houses).
 */
static std::vector<TileIndex> MarkedWalkTilesWithFronts()
{
	std::vector<TileIndex> tiles = _walk_zones.marked_tiles;
	std::vector<TileIndex> place;
	for (TileIndex tile : _walk_zones.marked_tiles) {
		if (tile >= Map::Size()) continue;
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const TileIndex beside = TileBeside(tile, dir);
			if (beside == INVALID_TILE || !ClassifyWalkTile(beside).building) continue;
			PlaceTiles(beside, place);
			tiles.insert(tiles.end(), place.begin(), place.end());
		}
	}
	std::ranges::sort(tiles);
	tiles.erase(std::ranges::unique(tiles).begin(), tiles.end());
	return tiles;
}

/** Each station whose zone box holds a marked tile or a part of a building beside one, and each marked station, by index. */
static std::vector<StationID> MarkedWalkStations()
{
	std::vector<StationID> stations = _walk_zones.marked_stations;
	if (!_walk_blocks.empty() || !_walk_zones.zones.empty()) {
		for (TileIndex tile : MarkedWalkTilesWithFronts()) {
			if (tile >= Map::Size()) continue;
			ForWalkBlocks(TileArea(tile, 1, 1), [&](const std::vector<WalkBlockEntry> &block) {
				for (const WalkBlockEntry &entry : block) {
					if (entry.area.Contains(tile)) stations.push_back(entry.station);
				}
			});
		}
	}
	std::ranges::sort(stations);
	stations.erase(std::ranges::unique(stations).begin(), stations.end());
	return stations;
}

/** Floods again every zone a mark touches. A command runs this after it executes, so a zone follows a player's building while paused too. */
void ProcessWalkMarks()
{
	if (_walk_zones.marked_tiles.empty() && _walk_zones.marked_stations.empty()) return;
	/* A mark can change the crosswalks of a junction the road leads back to, which no setter marks. */
	const size_t written = _walk_zones.marked_tiles.size();
	for (size_t i = 0; i < written; i++) AddJunctionsLeadingTo(_walk_zones.marked_tiles[i], _walk_zones.marked_tiles);
	for (size_t i = written; i < _walk_zones.marked_tiles.size(); i++) MarkTileDirtyByTile(_walk_zones.marked_tiles[i]);
	const std::vector<StationID> stations = MarkedWalkStations();
	FlushWalkPairMarks();
	for (TileIndex tile : _walk_zones.marked_tiles) {
		if (tile >= Map::Size()) continue;
		NoteWalkPreviewChange(tile);
		/* The marks catch each road, roadside, road light, depot and station write, the lights' sources. */
		MarkNightGlowDirty(tile);
	}
	_walk_zones.marked_tiles.clear();
	_walk_zones.marked_stations.clear();
	for (StationID station : stations) RefloodWalkZone(station, true);
}

/** Floods every station's zone, for a new game or a save with no peeps data. */
static void FloodAllWalkZonesIfUnready()
{
	if (_walk_zones.ready) return;
	_walk_zones.ready = true;
	_walk_zones.marked_tiles.clear();
	_walk_zones.marked_stations.clear();
	for (const Station *st : Station::Iterate()) RefloodWalkZone(st->index, false);
}

/**
 * The zones' step at the top of each tick: the marks since the last, then the daily pass. The daily pass floods one station a tick by index,
 * so a map write no setter marked leaves a zone stale for a peep day at most, alike on every client.
 */
void StepWalkZones()
{
	StepWalkPairs();
	FloodAllWalkZonesIfUnready();
	ProcessWalkMarks();
	for (size_t daily = static_cast<size_t>(_scaled_tick_counter % PEEP_TICKS_PER_DAY); daily < Station::GetPoolSize(); daily += PEEP_TICKS_PER_DAY) {
		if (Station::IsValidID(daily) && RefloodWalkZone(Station::Get(daily)->index, true)) _walk_zone_stats.daily_fixes++;
	}
}

void ForgetWalkZone(StationID station)
{
	auto it = _walk_zones.zones.find(station);
	if (it == _walk_zones.zones.end()) return;
	UnindexWalkZone(station, it->second);
	_walk_zones.zones.erase(it);
}

void ClearWalkZones()
{
	ForgetWalkZonePreview();
	ClearWalkPairs();
	_walk_zones = {};
	_walk_blocks.clear();
	_walk_blocks_wide = 0;
	_walk_digest = 0;
}

uint64_t WalkZonesDigest()
{
	return _walk_digest;
}

size_t WalkZoneCount()
{
	return _walk_zones.zones.size();
}

/** The box of the building on @p tile that a walk takes as one place: a house's, a company HQ's or a ship depot's tiles, else the tile alone. */
static TileArea BuildingBox(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::House: {
			HouseID house = GetHouseType(tile);
			const TileIndex north = tile + GetHouseNorthPart(house);
			const BuildingFlags flags = HouseSpec::Get(GetHouseType(north))->building_flags;
			return TileArea(north, flags.Any(BUILDING_2_TILES_X) ? 2 : 1, flags.Any(BUILDING_2_TILES_Y) ? 2 : 1);
		}
		case TileType::Object:
			return IsObjectType(tile, OBJECT_HQ) ? Object::GetByTile(tile)->location : TileArea(tile, 1, 1);
		case TileType::Water: {
			if (!IsShipDepot(tile)) return TileArea(tile, 1, 1);
			const TileIndex north = GetShipDepotNorthTile(tile);
			return TileArea(north, GetOtherShipDepotTile(north));
		}
		default:
			return TileArea(tile, 1, 1);
	}
}

/** The tiles a walker reaches a place on @p tile by: every tile of its building or industry, since a walk to a building ends at any of them, else the tile alone. */
static void PlaceTiles(TileIndex tile, std::vector<TileIndex> &tiles)
{
	tiles.clear();
	if (IsTileType(tile, TileType::Industry)) {
		const Industry *industry = Industry::GetByTile(tile);
		for (TileIndex part : industry->location) {
			if (IsTileType(part, TileType::Industry) && GetIndustryIndex(part) == industry->index) tiles.push_back(part);
		}
		return;
	}
	for (TileIndex part : BuildingBox(tile)) tiles.push_back(part);
}

/** Collects into @p stations, by index, the stations whose walk zone reaches the place on @p tile. */
void WalkStationsReaching(TileIndex tile, std::vector<const Station *> &stations)
{
	stations.clear();
	if (_walk_blocks.empty()) return;
	static std::vector<TileIndex> tiles;
	static std::vector<StationID> found;
	PlaceTiles(tile, tiles);
	found.clear();
	for (TileIndex part : tiles) {
		for (const WalkBlockEntry &entry : _walk_blocks[WalkBlockOf(part)]) {
			if (entry.area.Contains(part) && _walk_zones.zones.find(entry.station)->second.Contains(part)) found.push_back(entry.station);
		}
	}
	std::ranges::sort(found);
	found.erase(std::ranges::unique(found).begin(), found.end());
	/* A neutral station's industry serves that station alone. */
	const Station *neutral = IsTileType(tile, TileType::Industry) ? Industry::GetByTile(tile)->neutral_station : nullptr;
	for (StationID station : found) {
		if (neutral == nullptr || neutral->index == station) stations.push_back(Station::Get(station));
	}
}

/**
 * The tile of the place on @p tile that @p zone's walks get to first: of a house's or industry's tiles the one with the fewest half tiles walked,
 * the first in PlaceTiles order on a tie, else the tile itself. INVALID_TILE when the zone reaches none of them.
 */
TileIndex WalkZoneNearestTile(const WalkZone &zone, TileIndex tile)
{
	static std::vector<TileIndex> tiles;
	PlaceTiles(tile, tiles);
	TileIndex nearest = INVALID_TILE;
	uint8_t best = WALK_UNREACHED;
	for (TileIndex part : tiles) {
		const uint8_t halves = zone.HalvesTo(part);
		if (halves >= best) continue;
		best = halves;
		nearest = part;
	}
	return nearest;
}

/** Whether @p zone reaches the place on @p tile: any tile of a house or industry, else the tile itself. */
bool WalkZoneReachesPlace(const WalkZone &zone, TileIndex tile)
{
	return WalkZoneNearestTile(zone, tile) != INVALID_TILE;
}

/**
 * Traces one shortest walk over the walk graph from @p distant to a tile of @p zone's stop, for the light presses along it. It reads the map as the flood
 * does and searches only the quarters that the zone's distances leave on a walk no longer than the zone's to @p distant, in a fixed step order, so every
 * client traces the same way. A building end steps out to a quarter beside it, or through its neighbouring buildings when no way leads out from there.
 * @param zone The stop's zone.
 * @param distant The walk's end away from the stop, a tile the zone reaches.
 * @param[out] way The quarters walked from @p distant to the stop, with the half tiles walked to each, empty when the map no longer holds such a way.
 */
void TraceWalkZoneWay(const WalkZone &zone, TileIndex distant, std::vector<WalkWayQuarter> &way)
{
	way.clear();
	const uint8_t total = zone.HalvesTo(distant);
	if (total == WALK_UNREACHED || total == 0) return;
	const TileArea &area = zone.area;
	const uint w = area.w;
	const uint h = area.h;
	const uint qw = w * 2;
	const uint x0 = TileX(area.tile);
	const uint y0 = TileY(area.tile);

	static std::vector<WalkTile> tiles;
	static std::vector<bool> classified;
	static std::vector<uint32_t> walked;
	static std::vector<uint32_t> parent;
	tiles.resize(w * h);
	classified.assign(w * h, false);
	/* The stop's own tiles, the only ones at 0, open as the flood opened them. */
	const auto tile_at = [&](uint tx, uint ty) -> const WalkTile & {
		const uint t = ty * w + tx;
		if (!classified[t]) {
			classified[t] = true;
			if (zone.halves[t] == 0) {
				tiles[t] = WalkTile{};
				tiles[t].walkable = true;
			} else {
				tiles[t] = ClassifyWalkTile(TileXY(x0 + tx, y0 + ty));
			}
		}
		return tiles[t];
	};

	static std::vector<std::vector<uint32_t>> buckets;
	buckets.resize(std::max<size_t>(buckets.size(), total + 1));
	/* A quarter whose walk so far and its tile's zone distance top the zone's walk to the far end lies on no shortest way. */
	const auto reach_quarter = [&](uint q, uint halves, uint from) {
		if (halves >= walked[q]) return false;
		const uint8_t left = zone.halves[(q / qw / 2) * w + (q % qw) / 2];
		if (left == WALK_UNREACHED || halves + left > total) return false;
		walked[q] = halves;
		parent[q] = from;
		buckets[halves].push_back(q);
		return true;
	};
	/* Searches from the quarters of tile (tx, ty), or beside it for a building, walked @p offset half tiles on, for the nearest quarter of the stop. */
	const auto search = [&](uint tx, uint ty, uint offset) -> uint {
		walked.assign(qw * h * 2, UINT32_MAX);
		parent.assign(qw * h * 2, UINT32_MAX);
		for (std::vector<uint32_t> &bucket : buckets) bucket.clear();
		if (tile_at(tx, ty).walkable) {
			for (uint corner = 0; corner < 4; corner++) reach_quarter((ty * 2 + (corner >> 1)) * qw + tx * 2 + (corner & 1), offset, UINT32_MAX);
		} else {
			for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
				const int ntx = static_cast<int>(tx) + QUARTER_STEPS[to_underlying(dir)].first;
				const int nty = static_cast<int>(ty) + QUARTER_STEPS[to_underlying(dir)].second;
				if (ntx < 0 || nty < 0 || ntx >= static_cast<int>(w) || nty >= static_cast<int>(h)) continue;
				const WalkTile &beside = tile_at(ntx, nty);
				if (!beside.walkable || beside.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
				for (const auto &[sqx, sqy] : EdgeQuarters(ntx, nty, ReverseDiagDir(dir))) reach_quarter(sqy * qw + sqx, offset + 1, UINT32_MAX);
			}
		}
		for (uint halves = offset; halves <= total; halves++) {
			for (size_t i = 0; i < buckets[halves].size(); i++) {
				const uint q = buckets[halves][i];
				if (walked[q] != halves) continue;
				if (zone.halves[(q / qw / 2) * w + (q % qw) / 2] == 0) return q;
				ForEachWalkStep(area, q % qw, q / qw, tile_at, [&](uint nqx, uint nqy, uint cost) { reach_quarter(nqy * qw + nqx, halves + cost, q); });
			}
		}
		return UINT32_MAX;
	};

	uint tx = TileX(distant) - x0;
	uint ty = TileY(distant) - y0;
	uint offset = 0;
	uint goal = UINT32_MAX;
	while (true) {
		if (!tile_at(tx, ty).walkable && !tile_at(tx, ty).building) return;
		goal = search(tx, ty, offset);
		if (goal != UINT32_MAX || tile_at(tx, ty).walkable) break;
		/*
		 * No way out from a street beside it, so the walk went through a neighbouring building at least 2 half tiles nearer: the nearest, the first
		 * in step order on a tie. A mixed stop's neighbour can be nearer than that, by a shorter reach whose own chain stopped short.
		 */
		const uint8_t here = zone.halves[ty * w + tx];
		uint8_t best = WALK_UNREACHED;
		uint next_tx = tx;
		uint next_ty = ty;
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const int ntx = static_cast<int>(tx) + QUARTER_STEPS[to_underlying(dir)].first;
			const int nty = static_cast<int>(ty) + QUARTER_STEPS[to_underlying(dir)].second;
			if (ntx < 0 || nty < 0 || ntx >= static_cast<int>(w) || nty >= static_cast<int>(h)) continue;
			const uint8_t there = zone.halves[nty * w + ntx];
			if (there >= best || there + 2 > here || !tile_at(ntx, nty).building) continue;
			best = there;
			next_tx = ntx;
			next_ty = nty;
		}
		if (best == WALK_UNREACHED) return;
		tx = next_tx;
		ty = next_ty;
		offset += 2;
	}
	if (goal == UINT32_MAX) return;
	for (uint q = goal; q != UINT32_MAX; q = parent[q]) {
		const uint qx = q % qw;
		const uint qy = q / qw;
		way.push_back({TileXY(x0 + qx / 2, y0 + qy / 2), static_cast<uint8_t>((qx & 1) | ((qy & 1) << 1)), static_cast<uint8_t>(walked[q])});
	}
	std::ranges::reverse(way);
}

bool IsWalkWayBuilding(TileIndex tile)
{
	return ClassifyWalkTile(tile).building;
}

/** Whether the walk zone of @p st reaches the place on @p tile. */
bool WalkZoneReaches(const Station *st, TileIndex tile)
{
	const WalkZone *zone = GetWalkZone(st->index);
	return zone != nullptr && WalkZoneReachesPlace(*zone, tile);
}

/** The station whose tiles make the place on @p tile, nullptr off a station or on a waypoint. */
static const Station *PlaceStation(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Station)) return nullptr;
	const BaseStation *st = BaseStation::GetByTile(tile);
	return Station::IsExpected(st) ? Station::From(st) : nullptr;
}

/** A tile of @p st's own for a walk to it, its sign's when the sign stands on one, since removing a part can leave the sign on another tile. */
TileIndex StationWalkTile(const Station *st)
{
	if (PlaceStation(st->xy) == st || st->rect.IsEmpty()) return st->xy;
	const TileArea rect = StationRectArea(st);
	for (TileIndex tile : rect) {
		if (PlaceStation(tile) == st) return tile;
	}
	return st->xy;
}

/** The tiles a walk with no stop leaves or reaches the place on @p tile by: every tile of a station, so a station counts from its nearest tile, else PlaceTiles. */
static void WalkPlaceTiles(TileIndex tile, std::vector<TileIndex> &tiles)
{
	const Station *st = PlaceStation(tile);
	if (st == nullptr) {
		PlaceTiles(tile, tiles);
		return;
	}
	tiles.clear();
	if (st->rect.IsEmpty()) {
		tiles.push_back(st->xy);
		return;
	}
	const TileArea rect = StationRectArea(st);
	for (TileIndex part : rect) {
		if (IsTileType(part, TileType::Station) && GetStationIndex(part) == st->index) tiles.push_back(part);
	}
}

WalkPlace GetWalkPlace(TileIndex tile)
{
	/* Tile indices fit in 30 bits, so the top two bits tell an industry or a station from a tile. */
	static_assert(MAX_MAP_TILES_BITS <= 30);
	if (const Station *st = PlaceStation(tile); st != nullptr) {
		/* A modular airport with no terminal has no rect. */
		if (st->rect.IsEmpty()) return {WALK_PLACE_STATION | st->index.base(), TileArea(st->xy, 1, 1)};
		return {WALK_PLACE_STATION | st->index.base(), StationRectArea(st)};
	}
	if (IsTileType(tile, TileType::Industry)) {
		const Industry *industry = Industry::GetByTile(tile);
		return {WALK_PLACE_INDUSTRY | industry->index.base(), industry->location};
	}
	const TileArea box = BuildingBox(tile);
	return {box.tile.base(), box};
}

/**
 * Everything a place walk reads of @p tile, packed: how a walker reads it, and the house, industry, station or bridge end it belongs to, so the
 * pair cache drops a pair only for a map write that can change its walk. Tree growth on clear land changes nothing here.
 */
uint64_t WalkTileSignature(TileIndex tile)
{
	const WalkTile walk = ClassifyWalkTile(tile);
	uint64_t signature = (walk.walkable ? 1U : 0U) | (walk.building ? 2U : 0U) | (walk.bridge ? 4U : 0U);
	signature |= static_cast<uint64_t>(walk.closed_arms.base()) << 3 | static_cast<uint64_t>(walk.closed_edges.base()) << 7;
	/* A street beside a building decides whether a walk crosses into it from a neighbour. */
	signature |= walk.street ? 1U << 14 : 0U;
	signature |= static_cast<uint64_t>(walk.closed_quarters) << 18;
	signature |= static_cast<uint64_t>(walk.piece_corner == NO_PIECE_CORNER ? 0 : walk.piece_corner + 1) << 22;
	/* Bits 11 to 13 say whose index the top 32 bits hold: 1 a house, 2 an industry, 3 a station, 4 a bridge's far end. */
	switch (GetTileType(tile)) {
		case TileType::House: {
			HouseID house = GetHouseType(tile);
			const TileIndex north = tile + GetHouseNorthPart(house);
			const uint corner = (TileX(tile) - TileX(north)) | (TileY(tile) - TileY(north)) << 1;
			return signature | 1U << 11 | static_cast<uint64_t>(corner) << 16 | static_cast<uint64_t>(GetHouseType(tile)) << 32;
		}
		case TileType::Industry:
			return signature | 2U << 11 | static_cast<uint64_t>(GetIndustryIndex(tile).base()) << 32;
		case TileType::Station:
			return signature | 3U << 11 | static_cast<uint64_t>(GetStationIndex(tile).base()) << 32;
		case TileType::TunnelBridge:
			return walk.bridge ? signature | 4U << 11 | static_cast<uint64_t>(GetOtherTunnelBridgeEnd(tile).base()) << 32 : signature;
		default:
			return signature;
	}
}

/** One character for how the walk graph reads @p tile, for 'peeps_walkpairs walk': open land, a street crossed only at crosswalks, a crossing, a bridge, a building, or a cut. */
char WalkTileGlyph(TileIndex tile)
{
	const WalkTile walk = ClassifyWalkTile(tile);
	if (walk.building) return '#';
	if (!walk.walkable) return 'x';
	if (walk.bridge) return 'b';
	if (walk.closed_edges.Any()) return '+';
	return walk.closed_arms.Any() ? '=' : '.';
}

/**
 * The half tiles of the shortest walk over the walk graph between the places on @p from and @p to, nothing when it is longer than @p tiles. It counts
 * as a zone counts its reach to a place: from any tile of the start place, opened as the flood opens its stop, to the first quarter of any tile of the
 * end place. Buildings are nodes as in the zone: a walk reaches one from a quarter beside it and goes on only into a back house, one facing no street,
 * 2 half tiles a crossing, and a walk from a back house crosses its neighbours the same way out. A* over the quarters and buildings of @p area,
 * with each node's half tiles to the end's box as the heuristic. It reads only the map, so every client gets the same answer.
 * @param from A tile of the place the walk starts at.
 * @param to A tile of the place it ends at.
 * @param area The box searched, holding both places and every tile a walk within @p tiles can step on.
 * @param tiles The longest walk in tiles.
 * @param[out] read_box When given, the box of every tile the search read the map of, on which alone the answer depends.
 * @param[out] way When given, the quarters and buildings of one shortest walk from @p from with the half tiles walked to each, for the walkers drawn.
 * @return The half tiles walked, or nothing when the shortest walk is longer than @p tiles.
 */
std::optional<uint> WalkPlaceHalves(TileIndex from, TileIndex to, const TileArea &area, uint tiles, TileArea *read_box, std::vector<WalkWayQuarter> *way)
{
	enum class Role : uint8_t { None, Start, End };
	struct SearchTile {
		WalkTile real;        ///< As the map has it.
		WalkTile step;        ///< As steps read it: the start's and end's tiles open.
		Role role;
		int8_t back;          ///< A building whose place faces no street, -1 until asked.
		int8_t leads_in;      ///< A building beside a back house a walk can cross into, -1 until asked.
	};
	const uint limit = tiles * 2;
	/* A grid row takes a power of two, so an index splits into x and y by shifts, not divisions. */
	const uint row_bits = std::bit_width(static_cast<uint>(area.w) - 1);
	const uint row_mask = (1U << row_bits) - 1;
	const uint quarter_bits = row_bits + 1;
	const uint quarter_mask = (1U << quarter_bits) - 1;
	const uint x0 = TileX(area.tile);
	const uint y0 = TileY(area.tile);
	const uint tile_count = area.h << row_bits;
	/* Nodes: every quarter, then per tile a building reached from a street (in) and one left from a back house start (out). */
	const uint building_nodes = tile_count * 4;

	/* Stamped, so a search touches only the tiles and nodes it reaches. */
	static std::vector<SearchTile> tiles_read;
	static std::vector<uint32_t> tile_stamp;
	static std::vector<uint32_t> walked;
	static std::vector<uint32_t> walked_stamp;
	static std::vector<uint32_t> queued;
	static std::vector<uint32_t> parent;
	static std::vector<uint32_t> arrived_from;
	static std::vector<std::vector<uint32_t>> buckets;
	static std::vector<TileIndex> start_tiles;
	static std::vector<TileIndex> end_tiles;
	static std::vector<TileIndex> place;
	static uint32_t stamp = 0;
	if (tile_stamp.size() < tile_count) {
		tiles_read.resize(tile_count);
		tile_stamp.resize(tile_count, 0);
	}
	if (walked_stamp.size() < tile_count * 6) {
		walked.resize(tile_count * 6);
		walked_stamp.resize(tile_count * 6, 0);
		queued.resize(tile_count * 6);
	}
	if (way != nullptr) {
		way->clear();
		if (parent.size() < tile_count * 6) parent.resize(tile_count * 6);
		arrived_from.clear();
	}
	if (++stamp == 0) {
		std::ranges::fill(tile_stamp, 0);
		std::ranges::fill(walked_stamp, 0);
		stamp = 1;
	}
	buckets.resize(std::max<size_t>(buckets.size(), limit + 1));
	for (uint b = 0; b <= limit; b++) buckets[b].clear();

	const auto in_area = [&](TileIndex tile) { return tile != INVALID_TILE && area.Contains(tile); };
	const auto index_of = [&](TileIndex tile) { return (TileY(tile) - y0) << row_bits | (TileX(tile) - x0); };
	const auto tile_of = [&](uint t) { return TileXY(x0 + (t & row_mask), y0 + (t >> row_bits)); };
	const auto quarter_of = [&](uint qx, uint qy) { return qy << quarter_bits | qx; };
	/* TileBeside's tile within the box as an index, NO_TILE where it lies outside or TileBeside refuses the map's border. */
	static constexpr uint NO_TILE = UINT_MAX;
	const uint border = _settings_game.construction.freeform_edges ? 1 : 0;
	const int side_x1 = static_cast<int>(std::max(x0, border) - x0);
	const int side_y1 = static_cast<int>(std::max(y0, border) - y0);
	const int side_x2 = static_cast<int>(std::min(x0 + area.w - 1, Map::MaxX() - 1)) - static_cast<int>(x0);
	const int side_y2 = static_cast<int>(std::min(y0 + area.h - 1, Map::MaxY() - 1)) - static_cast<int>(y0);
	const auto beside_of = [&](uint t, DiagDirection dir) -> uint {
		const int bx = static_cast<int>(t & row_mask) + QUARTER_STEPS[to_underlying(dir)].first;
		const int by = static_cast<int>(t >> row_bits) + QUARTER_STEPS[to_underlying(dir)].second;
		if (bx < side_x1 || bx > side_x2 || by < side_y1 || by > side_y2) return NO_TILE;
		return static_cast<uint>(by) << row_bits | static_cast<uint>(bx);
	};
	uint read_x1 = UINT_MAX, read_y1 = UINT_MAX, read_x2 = 0, read_y2 = 0;
	const auto note_read = [&](TileIndex tile) {
		read_x1 = std::min(read_x1, TileX(tile));
		read_y1 = std::min(read_y1, TileY(tile));
		read_x2 = std::max(read_x2, TileX(tile));
		read_y2 = std::max(read_y2, TileY(tile));
	};
	/* Every return goes through here, so the read box holds every tile read, whichever way the search ends. */
	const auto answer = [&](std::optional<uint> halves) {
		if (read_box != nullptr) *read_box = read_x1 <= read_x2 ? TileArea(TileXY(read_x1, read_y1), TileXY(read_x2, read_y2)) : TileArea(area.tile, 1, 1);
		return halves;
	};
	const auto read = [&](uint t) -> SearchTile & {
		SearchTile &tile = tiles_read[t];
		if (tile_stamp[t] == stamp) return tile;
		tile_stamp[t] = stamp;
		note_read(tile_of(t));
		tile.real = ClassifyWalkTile(tile_of(t));
		tile.step = tile.real;
		tile.role = Role::None;
		tile.back = -1;
		tile.leads_in = -1;
		return tile;
	};
	const auto open_place = [&](const std::vector<TileIndex> &place, Role role) {
		for (TileIndex part : place) {
			if (!in_area(part)) continue;
			SearchTile &tile = read(index_of(part));
			tile.role = role;
			tile.step = WalkTile{};
			tile.step.walkable = true;
		}
	};
	WalkPlaceTiles(from, start_tiles);
	WalkPlaceTiles(to, end_tiles);
	/* Two places share no tile, so one shared tile means both ends are one place. */
	if (!end_tiles.empty() && std::ranges::find(start_tiles, end_tiles.front()) != start_tiles.end()) return answer(0);
	open_place(start_tiles, Role::Start);
	open_place(end_tiles, Role::End);
	std::erase_if(start_tiles, [&](TileIndex part) { return !in_area(part); });
	std::erase_if(end_tiles, [&](TileIndex part) { return !in_area(part); });
	if (start_tiles.empty() || end_tiles.empty()) return answer(std::nullopt);

	/* How a walker sees @p tile as the map has it, past the box too. */
	const auto walk_at = [&](TileIndex tile) {
		if (in_area(tile)) return read(index_of(tile)).real;
		note_read(tile);
		return ClassifyWalkTile(tile);
	};
	/* A building is a back house when no tile of its place faces a street, read off the map as the zone reads it. */
	const auto is_back = [&](uint t) {
		SearchTile &tile = read(t);
		if (tile.back >= 0) return tile.back == 1;
		if (!tile.real.building) {
			tile.back = 0;
			return false;
		}
		PlaceTiles(tile_of(t), place);
		const int8_t back = PlaceHasStreetFront(place, walk_at) ? 0 : 1;
		for (TileIndex part : place) {
			if (in_area(part)) {
				read(index_of(part)).back = back;
			} else {
				note_read(part);
			}
		}
		return back == 1;
	};
	/* Calls @p visit with each building beside @p t in the box other than the start's, and whether it is the end's. */
	const auto for_buildings_beside = [&](uint t, auto &&visit) {
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const uint n = beside_of(t, dir);
			if (n == NO_TILE) continue;
			const SearchTile &tile = read(n);
			if (tile.real.building && tile.role != Role::Start) visit(n, tile.role == Role::End);
		}
	};
	const auto leads_in = [&](uint t) {
		SearchTile &tile = read(t);
		if (tile.leads_in >= 0) return tile.leads_in == 1;
		bool found = false;
		for_buildings_beside(t, [&](uint n, bool) { found = found || is_back(n); });
		read(t).leads_in = found ? 1 : 0;
		return found;
	};

	uint end_x1 = UINT_MAX, end_y1 = UINT_MAX, end_x2 = 0, end_y2 = 0;
	for (TileIndex end : end_tiles) {
		end_x1 = std::min(end_x1, (TileX(end) - x0) * 2);
		end_y1 = std::min(end_y1, (TileY(end) - y0) * 2);
		end_x2 = std::max(end_x2, (TileX(end) - x0) * 2 + 1);
		end_y2 = std::max(end_y2, (TileY(end) - y0) * 2 + 1);
	}
	/*
	 * Half tiles from quarters [qx1, qx2] x [qy1, qy2] to the end's box, which no walk can beat. Along a diagonal kerb a walk takes 3 half
	 * tiles where it moves 4 quarters, and never moves 2 quarters in one step twice running.
	 */
	const auto left_to_end = [&](uint qx1, uint qx2, uint qy1, uint qy2) -> uint {
		const uint dx = qx2 < end_x1 ? end_x1 - qx2 : (qx1 > end_x2 ? qx1 - end_x2 : 0);
		const uint dy = qy2 < end_y1 ? end_y1 - qy2 : (qy1 > end_y2 ? qy1 - end_y2 : 0);
		return std::max({dx, dy, (3 * (dx + dy) + 3) / 4});
	};
	const auto estimate_of = [&](uint node) -> uint {
		if (node < building_nodes) {
			const uint qx = node & quarter_mask;
			const uint qy = node >> quarter_bits;
			return left_to_end(qx, qx, qy, qy);
		}
		const uint t = (node - building_nodes) / 2;
		const uint tx = (t & row_mask) * 2;
		const uint ty = (t >> row_bits) * 2;
		return left_to_end(tx, tx + 1, ty, ty + 1);
	};
	/* A bucket entry with this bit is a walk that reached the end at the bucket's half tiles. Its low bits index arrived_from, the node it came from. */
	static constexpr uint32_t ARRIVED = 1U << 31;
	static constexpr uint32_t NO_NODE = UINT32_MAX;
	const auto arrive = [&](uint halves, uint32_t from_node) {
		if (halves > limit) return;
		buckets[halves].push_back(ARRIVED | static_cast<uint32_t>(arrived_from.size()));
		if (way != nullptr) arrived_from.push_back(from_node);
	};
	/* The bucket being searched. A diagonal step lowers the estimate by up to 2 for 1 half tile, so no node goes in a bucket below it. */
	uint searched = 0;
	const auto reach = [&](uint node, uint halves, uint32_t from_node) {
		if (walked_stamp[node] == stamp && halves >= walked[node]) return;
		const uint estimate = std::max(halves + estimate_of(node), searched);
		if (estimate > limit) return;
		walked_stamp[node] = stamp;
		walked[node] = halves;
		queued[node] = estimate;
		if (way != nullptr) parent[node] = from_node;
		buckets[estimate].push_back(node);
	};
	/* The way to an arrival, back from the node it arrived from. */
	const auto trace_way = [&](uint32_t arrival) {
		for (uint32_t node = arrived_from[arrival & ~ARRIVED]; node != NO_NODE; node = parent[node]) {
			if (node < building_nodes) {
				const uint qx = node & quarter_mask;
				const uint qy = node >> quarter_bits;
				way->push_back({TileXY(x0 + qx / 2, y0 + qy / 2), static_cast<uint8_t>((qx & 1) | ((qy & 1) << 1)), static_cast<uint8_t>(walked[node])});
			} else {
				way->push_back({tile_of((node - building_nodes) / 2), WALK_WAY_BUILDING, static_cast<uint8_t>(walked[node])});
			}
		}
		std::ranges::reverse(*way);
	};
	const auto in_node = [&](uint t) { return building_nodes + t * 2; };
	const auto out_node = [&](uint t) { return building_nodes + t * 2 + 1; };
	/* Into the back houses beside @p t, as the zone crosses on from a building it reached. */
	const auto cross_in = [&](uint t, uint halves, uint32_t from_node) {
		for_buildings_beside(t, [&](uint n, bool end) {
			if (!is_back(n)) return;
			if (end) {
				arrive(halves + 2, from_node);
			} else {
				reach(in_node(n), halves + 2, from_node);
			}
		});
	};
	/* Out of a back house @p t into any building beside it, the zone's crossing walked the other way. */
	const auto cross_out = [&](uint t, uint halves, uint32_t from_node) {
		for_buildings_beside(t, [&](uint n, bool end) {
			if (end) {
				arrive(halves + 2, from_node);
			} else {
				reach(out_node(n), halves + 2, from_node);
			}
		});
	};

	for (TileIndex start : start_tiles) {
		const uint t = index_of(start);
		const uint sqx = (t & row_mask) * 2;
		const uint sqy = (t >> row_bits) * 2;
		for (uint corner = 0; corner < 4; corner++) reach(quarter_of(sqx + (corner & 1), sqy + (corner >> 1)), 0, NO_NODE);
		if (!read(t).real.building) continue;
		if (is_back(t)) {
			cross_out(t, 0, NO_NODE);
		} else {
			cross_in(t, 0, NO_NODE);
		}
	}

	for (uint estimate = 0; estimate <= limit; estimate++) {
		searched = estimate;
		for (size_t i = 0; i < buckets[estimate].size(); i++) {
			const uint32_t node = buckets[estimate][i];
			if ((node & ARRIVED) != 0) {
				if (way != nullptr) trace_way(node);
				return answer(estimate);
			}
			if (queued[node] != estimate) continue;
			const uint halves = walked[node];
			if (node >= building_nodes) {
				const uint t = (node - building_nodes) / 2;
				if ((node - building_nodes) % 2 == 0) {
					cross_in(t, halves, node);
					continue;
				}
				if (is_back(t)) cross_out(t, halves, node);
				/* Out to the two quarters of each walkable tile beside that touch the shared edge. */
				for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
					const uint n = beside_of(t, dir);
					if (n == NO_TILE) continue;
					const SearchTile &tile = read(n);
					if (tile.role == Role::Start) continue;
					if (tile.role == Role::End) {
						arrive(halves + 1, node);
						continue;
					}
					if (!tile.real.walkable || tile.real.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
					for (const auto &[qx, qy] : EdgeQuarters(n & row_mask, n >> row_bits, ReverseDiagDir(dir))) reach(quarter_of(qx, qy), halves + 1, node);
				}
				continue;
			}
			const uint qx = node & quarter_mask;
			const uint qy = node >> quarter_bits;
			const uint t = (qy / 2) << row_bits | qx / 2;
			const auto step_at = [&](uint tx, uint ty) -> const WalkTile & { return read(ty << row_bits | tx).step; };
			ForEachWalkStep(area, qx, qy, step_at, [&](uint nqx, uint nqy, uint cost) {
				const uint next = (nqy / 2) << row_bits | nqx / 2;
				if (next != t) {
					/* A walk never passes through a place's tile. It leaves the start and stops at the end. */
					const Role role = read(next).role;
					if (role == Role::End) {
						arrive(halves + cost, node);
						return;
					}
					if (role == Role::Start) return;
				}
				reach(quarter_of(nqx, nqy), halves + cost, node);
			});
			/* Into a building beside, on an edge this quarter touches, where a back house lies on beyond it. */
			const RoadBits closed = read(t).step.closed_edges;
			for (const DiagDirection dir : {qx % 2 == 0 ? DiagDirection::NE : DiagDirection::SW, qy % 2 == 0 ? DiagDirection::NW : DiagDirection::SE}) {
				if (closed.Any(DiagDirToRoadBits(dir))) continue;
				const uint n = beside_of(t, dir);
				if (n == NO_TILE) continue;
				const SearchTile &tile = read(n);
				if (tile.role != Role::None || !tile.real.building || !leads_in(n)) continue;
				reach(in_node(n), halves + 1, node);
			}
		}
	}
	return answer(std::nullopt);
}

/**
 * Prints where a zone's half tiles to a building differ from the walk graph's from its station, over every building place in the zones of every
 * station whose tiles are all passenger parts of one reach, and leaves out the box's outer ring. A mixed station's zone counts each part within its own
 * reach, and a station with other parts starts the graph's walks from them too, so those are skipped and counted.
 */
void PrintWalkSidedCheck()
{
	uint64_t checked = 0;
	uint64_t differ = 0;
	uint64_t skipped = 0;
	std::vector<std::string> examples;
	btree::btree_set<uint32_t> seen;
	for (const auto &[station, saved] : _walk_zones.zones) {
		const Station *st = Station::GetIfValid(station);
		if (st == nullptr) continue;
		const TileArea rect = StationRectArea(st);
		std::optional<uint> reach;
		bool one_reach = true;
		for (TileIndex tile : rect) {
			if (!IsTileType(tile, TileType::Station) || GetStationIndex(tile) != st->index) continue;
			const uint part = PartReachTiles(tile);
			if (part == 0 || (reach.has_value() && *reach != part)) one_reach = false;
			reach = part;
		}
		if (!one_reach || !reach.has_value()) {
			skipped++;
			continue;
		}
		const WalkZone zone = FloodWalkZone(st);
		const TileIndex from = StationWalkTile(st);
		seen.clear();
		const uint w = zone.area.w;
		const uint h = zone.area.h;
		for (uint ty = 1; ty + 1 < h; ty++) {
			for (uint tx = 1; tx + 1 < w; tx++) {
				const TileIndex tile = TileXY(TileX(zone.area.tile) + tx, TileY(zone.area.tile) + ty);
				if (!ClassifyWalkTile(tile).building || !seen.insert(GetWalkPlace(tile).key).second) continue;
				const TileIndex nearest = WalkZoneNearestTile(zone, tile);
				const std::optional<uint> zone_halves = nearest == INVALID_TILE ? std::nullopt : std::optional<uint>{zone.HalvesTo(nearest)};
				const std::optional<uint> graph_halves = FreshPlaceWalkHalves(from, tile, *reach);
				checked++;
				if (zone_halves == graph_halves) continue;
				differ++;
				if (examples.size() >= 8) continue;
				const auto text = [](std::optional<uint> halves) { return halves.has_value() ? fmt::format("{}", *halves) : std::string("none"); };
				examples.push_back(fmt::format(",{},{},{},zone {},graph {}", station, TileX(tile), TileY(tile), text(zone_halves), text(graph_halves)));
			}
		}
	}
	std::string example_text;
	for (const std::string &example : examples) example_text += example;
	IConsolePrint(CC_INFO, "walksided,places,{},differ,{},stations skipped,{},examples{}", checked, differ, skipped, example_text);
}

/** Whether @p tile is part of a house a walk enters as a building, which a backyard is not. */
static bool IsWalkHouse(TileIndex tile)
{
	return IsTileType(tile, TileType::House) && !IsPeepBackyardHouse(GetHouseType(tile));
}

/** Tiles of open land a back house's way in can cross to a street (DESIGN.md Stranded houses). */
static constexpr uint WAY_IN_OPEN_TILES = 3;

/** Whether a walker crosses @p walk as open land: walkable and no street, as clear land, trees and owned land are. */
static bool IsOpenLand(const WalkTile &walk)
{
	return walk.walkable && !walk.street;
}

/**
 * PlotHasWayIn with the open land of @p taken and @p cleared read as built on. The walk steps on quarters as the walk graph does, so it cuts round
 * corners, and spends the half tiles a straight walk over WAY_IN_OPEN_TILES tiles takes.
 */
static bool PlotHasWayInPast(const TileArea &plot, const TileArea &taken, const TileArea &cleared)
{
	const uint budget = 2 * WAY_IN_OPEN_TILES;
	/* Quarters a budget from a tile beside the plot lie at most this many tiles past it. */
	const int margin = WAY_IN_OPEN_TILES + 2;
	const int left = std::max<int>(TileX(plot.tile) - margin, 0);
	const int top = std::max<int>(TileY(plot.tile) - margin, 0);
	const int right = std::min<int>(TileX(plot.tile) + plot.w - 1 + margin, Map::MaxX());
	const int bottom = std::min<int>(TileY(plot.tile) + plot.h - 1 + margin, Map::MaxY());
	const TileArea box(TileXY(left, top), right - left + 1, bottom - top + 1);
	static std::vector<WalkTile> tiles;
	static std::vector<bool> read;
	static std::vector<uint32_t> quarters;
	static std::array<std::vector<uint32_t>, 2 * WAY_IN_OPEN_TILES + 1> buckets;
	tiles.assign(box.w * box.h, WalkTile{});
	read.assign(box.w * box.h, false);
	const uint qw = box.w * 2;
	quarters.assign(qw * box.h * 2, UINT32_MAX);
	for (std::vector<uint32_t> &bucket : buckets) bucket.clear();
	/* Read lazily, since most walks end within a few tiles of the box's middle. */
	const auto tile_at = [&](uint tx, uint ty) -> const WalkTile & {
		const uint i = ty * box.w + tx;
		if (read[i]) return tiles[i];
		read[i] = true;
		const TileIndex tile = TileXY(left + tx, top + ty);
		if (!plot.Contains(tile) && !taken.Contains(tile) && !cleared.Contains(tile)) tiles[i] = ClassifyWalkTile(tile);
		return tiles[i];
	};
	const auto reach_quarter = [&](uint qx, uint qy, uint halves) {
		const uint q = qy * qw + qx;
		if (halves >= quarters[q]) return;
		quarters[q] = halves;
		buckets[halves].push_back(q);
	};
	for (TileIndex tile : plot) {
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			const TileIndex beside = TileBeside(tile, dir);
			if (beside == INVALID_TILE || plot.Contains(beside)) continue;
			const uint bx = TileX(beside) - left;
			const uint by = TileY(beside) - top;
			const WalkTile &walk = tile_at(bx, by);
			if (FacesStreet(walk, dir)) return true;
			if (!IsOpenLand(walk) || walk.closed_edges.Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
			/* Out to the tile beside, as the walk graph leaves a building. */
			for (const auto &[qx, qy] : EdgeQuarters(bx, by, ReverseDiagDir(dir))) reach_quarter(qx, qy, 0);
		}
	}
	bool street = false;
	for (uint halves = 0; halves < budget && !street; halves++) {
		for (size_t i = 0; i < buckets[halves].size() && !street; i++) {
			const uint q = buckets[halves][i];
			if (quarters[q] != halves) continue;
			ForEachWalkStep(box, q % qw, q / qw, tile_at, [&](uint nqx, uint nqy, uint cost) {
				if (street || halves + cost > budget) return;
				if (tile_at(nqx / 2, nqy / 2).street) {
					street = true;
					return;
				}
				reach_quarter(nqx, nqy, halves + cost);
			});
		}
	}
	return street;
}

/**
 * Whether a building on @p plot has a way in (DESIGN.md Stranded houses): a street beside it across an open edge, or open land beside it that
 * reaches one in the half tiles a straight walk over WAY_IN_OPEN_TILES tiles of open land takes. It reads only the map.
 */
bool PlotHasWayIn(const TileArea &plot)
{
	return PlotHasWayInPast(plot, TileArea{}, TileArea{});
}

/**
 * Whether building on @p plot takes no back house's last way in (DESIGN.md Stranded houses). Only a house within WAY_IN_OPEN_TILES + 1 tiles of the
 * plot can walk over it to a street, a tile more than a straight walk since one step round a corner crosses two tiles, so the search covers those alone.
 * It reads only the map.
 * @param plot The tiles the new building takes.
 * @param cleared The tiles of the house a renewal just cleared, else empty. A way in only over them was taken until now, so it does not count.
 * @return Whether every back house near that had a way in keeps one.
 */
bool PlotKeepsNeighbourWaysIn(const TileArea &plot, const TileArea &cleared)
{
	bool open_land = false;
	for (TileIndex tile : plot) open_land |= IsOpenLand(ClassifyWalkTile(tile));
	if (!open_land) return true;

	static std::vector<uint32_t> seen;
	static std::vector<TileIndex> place;
	seen.clear();
	const int bound = WAY_IN_OPEN_TILES + 1;
	const int left = TileX(plot.tile);
	const int top = TileY(plot.tile);
	const int right = left + plot.w - 1;
	const int bottom = top + plot.h - 1;
	for (int y = std::max(top - bound, 0); y <= std::min<int>(bottom + bound, Map::MaxY()); y++) {
		const int dy = std::max({top - y, y - bottom, 0});
		for (int x = std::max(left - bound, 0); x <= std::min<int>(right + bound, Map::MaxX()); x++) {
			const int dx = std::max({left - x, x - right, 0});
			if (dx + dy == 0 || dx + dy > bound) continue;
			const TileIndex tile = TileXY(x, y);
			if (!IsWalkHouse(tile)) continue;
			const WalkPlace neighbour = GetWalkPlace(tile);
			if (std::ranges::find(seen, neighbour.key) != seen.end()) continue;
			seen.push_back(neighbour.key);
			/* A house the plot overlaps goes with it, as a store over houses clears every house it touches. */
			if (neighbour.box.Intersects(plot)) continue;
			PlaceTiles(tile, place);
			if (PlaceHasStreetFront(place, ClassifyWalkTile) || PlotHasWayInPast(neighbour.box, plot, cleared)) continue;
			if (PlotHasWayInPast(neighbour.box, cleared, TileArea{})) return false;
		}
	}
	return true;
}

/**
 * Prints the map's houses and their residents by how a walk gets in: facing a street, a back house with a way in, and one with none, with examples.
 * Then the backyards, which a walk crosses as open land, with examples, and the backyard types the loaded sets have.
 */
void PrintWalkBackHouses()
{
	struct BackCount {
		uint64_t houses = 0;
		uint64_t residents = 0;
	};
	std::array<BackCount, 3> counts;
	uint64_t backyards = 0;
	uint64_t backyards_building = 0;
	std::vector<TileIndex> examples;
	std::vector<TileIndex> backyard_examples;
	std::vector<TileIndex> place;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House)) continue;
		if (IsPeepBackyardHouse(GetHouseType(tile))) {
			backyards++;
			if (!IsHouseCompleted(tile)) backyards_building++;
			if (backyard_examples.size() < 8) backyard_examples.push_back(tile);
			continue;
		}
		const WalkPlace walk_place = GetWalkPlace(tile);
		if (walk_place.box.tile != tile) continue;
		PlaceTiles(tile, place);
		const size_t kind = PlaceHasStreetFront(place, ClassifyWalkTile) ? 0 : (PlotHasWayIn(walk_place.box) ? 1 : 2);
		counts[kind].houses++;
		counts[kind].residents += HouseResidents(HouseSpec::Get(GetHouseType(tile)));
		if (kind == 2 && examples.size() < 8) examples.push_back(tile);
	}
	const auto tile_text = [](std::span<const TileIndex> tiles) {
		std::string text;
		for (TileIndex tile : tiles) text += fmt::format(",{},{}", TileX(tile), TileY(tile));
		return text;
	};
	IConsolePrint(CC_INFO, "walkbacks,facing,{},{},way in,{},{},no way in,{},{},examples{}", counts[0].houses, counts[0].residents, counts[1].houses, counts[1].residents,
			counts[2].houses, counts[2].residents, tile_text(examples));
	const auto backyard_types = std::ranges::count_if(HouseSpec::Specs(), [](const HouseSpec &hs) { return hs.enabled && IsPeepBackyardHouse(hs.Index()); });
	IConsolePrint(CC_INFO, "walkbackyards,tiles,{},building,{},types,{},examples{}", backyards, backyards_building, backyard_types, tile_text(backyard_examples));
}

/** Stations whose saved zone differs from a fresh flood of the map, skipping those a pending mark will flood again. Only reads. */
std::vector<StationID> StaleWalkZones()
{
	std::vector<StationID> stale;
	if (!_walk_zones.ready) return stale;
	const std::vector<StationID> pending = MarkedWalkStations();
	for (const Station *st : Station::Iterate()) {
		if (std::ranges::binary_search(pending, st->index)) continue;
		const WalkZone fresh = FloodWalkZone(st);
		const WalkZone *saved = GetWalkZone(st->index);
		const bool same = saved == nullptr ? fresh.halves.empty() : *saved == fresh;
		if (!same) stale.push_back(st->index);
	}
	return stale;
}
