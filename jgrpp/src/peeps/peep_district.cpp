/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_district.cpp A town's named districts, named where a satellite builds its first house or a residents step lays its zones, with the
 * label the map draws for each, and the district and road words a stop founded in town takes (DESIGN.md Station names, Districts).
 */

#include "../stdafx.h"
#include "peep_district.h"
#include "peep_town.h"
#include "../3rdparty/cpp-btree/btree_set.h"
#include "../core/math_func.hpp"
#include "../landscape.h"
#include "../map_func.h"
#include "../road_map.h"
#include "../station_map.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../transparency.h"
#include "../tunnelbridge_map.h"
#include "../viewport_kdtree.h"
#include "../zoom_func.h"

#include "../table/strings.h"

#include <bitset>
#include <deque>

#include "../safeguards.h"

/** District names before the plain fallback, which repeats once a town has used them all. */
static constexpr uint DISTRICT_NAMES = (STR_DISTRICT_NAME_PLAIN - STR_DISTRICT_NAME_ERAS).base();
/** Districts a town keeps at most, the length its saved list allows. */
static constexpr size_t DISTRICT_MAX = UINT8_MAX;
/** Tiles past a zone's area within which a stop founded takes the name of the district named on it. */
static constexpr int DISTRICT_ZONE_MARGIN = 8;
/** Tiles past a satellite's dense core within which a stop founded takes the name of its district. */
static constexpr uint DISTRICT_SATELLITE_MARGIN = 6;
/** Pixels at normal zoom the label stands above its tile's middle. */
static constexpr int DISTRICT_LABEL_RISE = 8;

/** Most characters of a neighbour's name a stop's road words take, so the name fits a stop sign. */
static constexpr size_t ROAD_WORD_NAME_LENGTH = 12;
/** Tiles from the centre within which a stop is in town, not on a road out of it. */
static constexpr uint ROAD_WORD_FROM_CENTRE = 6;
/** Tiles closer to the neighbour the main road must lead from the stop, else it reaches the neighbour itself within ROAD_WORD_ARRIVE. */
static constexpr uint ROAD_WORD_PROGRESS = 16;
static constexpr uint ROAD_WORD_ARRIVE = 8;
/** Tiles the walk along the main road may stray farther from the neighbour than the stop stands. */
static constexpr uint ROAD_WORD_STRAY = 6;
/** Road tiles the walk toward a neighbour visits at most. */
static constexpr size_t ROAD_WORD_WALK = 2048;

/** Tiles from a city's centre between which a stop can stand on its ring road, past the ring's widest reach. */
static constexpr uint RING_FROM = 8;
static constexpr uint RING_TO = 40;
/** Road tiles the walk round the ring visits at most. */
static constexpr size_t RING_WALK = 1024;
/**
 * Eighths of the way round the centre the main road through a stop must reach, within its band, to be a ring. Five need more than 135 degrees of
 * arc, while a straight road passing the centre keeps the band for under 130.
 */
static constexpr size_t RING_OCTANTS = 5;

/** District name @p name in the world's language, as a label or a station name takes it. */
StringID DistrictNameString(uint8_t name)
{
	return WorldString(STR_DISTRICT_NAME_ERAS + std::min<uint>(name, DISTRICT_NAMES));
}

/** The test console's word for @p source. */
std::string_view TownDistrictSourceName(TownDistrictSource source)
{
	switch (source) {
		case TownDistrictSource::Satellite: return "satellite";
		case TownDistrictSource::Zone: return "zone";
	}
	NOT_REACHED();
}

/** The next name @p t takes, from a hash of the town and its district count, so naming draws on no random stream and every client picks alike. */
static uint8_t PickDistrictName(const Town *t)
{
	std::bitset<DISTRICT_NAMES> used;
	for (const TownDistrict &district : t->districts) {
		if (district.name < DISTRICT_NAMES) used.set(district.name);
	}
	uint32_t hash = t->index.base() * 0x9E3779B1u + static_cast<uint32_t>(t->districts.size()) * 0x85EBCA6Bu;
	hash ^= hash >> 16;
	hash *= 0x7FEB352Du;
	hash ^= hash >> 15;
	const uint start = hash % DISTRICT_NAMES;
	for (uint i = 0; i < DISTRICT_NAMES; i++) {
		const uint name = (start + i) % DISTRICT_NAMES;
		if (!used.test(name)) return static_cast<uint8_t>(name);
	}
	return static_cast<uint8_t>(DISTRICT_NAMES);
}

/** Places the label of district @p index of @p t, kept in the viewport sign tree so the map finds it without a scan. */
static void UpdateDistrictSign(Town *t, uint16_t index)
{
	if (IsHeadless()) return;
	TownDistrict &district = t->districts[index];
	if (_viewport_sign_kdtree_valid && district.sign.kdtree_valid()) _viewport_sign_kdtree.Remove(ViewportSignKdtreeItem::MakeDistrict(t->index, index));

	const Point pt = RemapCoords2(TileX(district.label) * TILE_SIZE + TILE_SIZE / 2, TileY(district.label) * TILE_SIZE + TILE_SIZE / 2);
	const ZoomLevel max_zoom = _display_opt.Test(DisplayOption::ShowTownNames) ? ZoomLevel::Normal : ZoomLevel::End;
	const StringID name = DistrictNameString(district.name);
	district.sign.UpdatePosition(max_zoom, pt.x, pt.y - DISTRICT_LABEL_RISE * ZOOM_BASE, {}, name, name);

	if (_viewport_sign_kdtree_valid) _viewport_sign_kdtree.Insert(ViewportSignKdtreeItem::MakeDistrict(t->index, index));
}

void UpdateTownDistrictSigns(Town *t)
{
	for (size_t index = 0; index < t->districts.size(); index++) UpdateDistrictSign(t, static_cast<uint16_t>(index));
}

/** Takes the labels of @p t off the map before the town is deleted. */
void RemoveTownDistrictSigns(const Town *t)
{
	if (!_viewport_sign_kdtree_valid) return;
	for (size_t index = 0; index < t->districts.size(); index++) {
		if (t->districts[index].sign.kdtree_valid()) _viewport_sign_kdtree.Remove(ViewportSignKdtreeItem::MakeDistrict(t->index, static_cast<uint16_t>(index)));
	}
}

/** Names a district of @p t with its label on @p label. The list only grows, so a stop keeps the name it took. */
static void AddTownDistrict(Town *t, TileIndex label, const TileArea &reach, TownDistrictSource source, uint8_t level)
{
	if (t->districts.size() >= DISTRICT_MAX) return;
	TownDistrict &district = t->districts.emplace_back();
	district.label = label;
	district.reach = reach;
	district.name = PickDistrictName(t);
	district.source = source;
	district.level = level;
	UpdateDistrictSign(t, static_cast<uint16_t>(t->districts.size() - 1));
}

/** Whether @p t named a district for the zone step of @p level. */
bool HasZoneDistrict(const Town *t, uint8_t level)
{
	return std::ranges::any_of(t->districts, [level](const TownDistrict &district) {
		return district.source == TownDistrictSource::Zone && district.level == level;
	});
}

/** Names the district of the zone step of @p level on @p zone, the largest zone the step laid. */
void NameZoneDistrict(Town *t, const TileArea &zone, uint8_t level)
{
	TileArea reach = zone;
	reach.Expand(DISTRICT_ZONE_MARGIN);
	AddTownDistrict(t, TileAddXY(zone.tile, zone.w / 2, zone.h / 2), reach, TownDistrictSource::Zone, level);
}

/** Where a stop takes the name of the district of @p satellite: its dense core and a margin. */
static TileArea SatelliteReach(const TownSatellite &satellite)
{
	TileArea reach(satellite.xy, 1, 1);
	reach.Expand(TownCoreRadius(SatelliteHouses(satellite)) + DISTRICT_SATELLITE_MARGIN);
	return reach;
}

/** The district named for @p satellite, which keeps its centre as its label. */
static TownDistrict *SatelliteDistrict(Town *t, const TownSatellite &satellite)
{
	for (TownDistrict &district : t->districts) {
		if (district.source == TownDistrictSource::Satellite && district.label == satellite.xy) return &district;
	}
	return nullptr;
}

/**
 * Names the district of @p satellite once it has houses, or widens its reach as its core grows. A satellite that gave up its place keeps its
 * district, and a later one on the same centre takes that district again.
 */
void GrowSatelliteDistrict(Town *t, const TownSatellite &satellite)
{
	if (satellite.houses == 0) return;
	const TileArea reach = SatelliteReach(satellite);
	TownDistrict *district = SatelliteDistrict(t, satellite);
	if (district == nullptr) {
		AddTownDistrict(t, satellite.xy, reach, TownDistrictSource::Satellite, 0);
	} else if (reach.w > district->reach.w) {
		district->reach = reach;
	}
}

/** The districts of @p t whose reach holds part of @p area, as indices into its list, nearest label first. */
std::vector<uint16_t> StopDistricts(const Town *t, const TileArea &area)
{
	std::vector<std::pair<uint, uint16_t>> found;
	for (size_t index = 0; index < t->districts.size(); index++) {
		const TownDistrict &district = t->districts[index];
		if (!district.reach.Intersects(area)) continue;
		found.emplace_back(DistanceManhattan(district.label, area.tile), static_cast<uint16_t>(index));
	}
	std::ranges::sort(found);
	std::vector<uint16_t> indices;
	for (const auto &[distance, index] : found) indices.push_back(index);
	return indices;
}

/** Whether @p tile carries a town's road of @p main, the type towns lay their main roads in. */
static bool IsMainRoadTile(TileIndex tile, RoadType main)
{
	if (!MayHaveRoad(tile) || GetRoadTypeRoad(tile) != main) return false;
	return GetRoadOwner(tile, RoadTramType::Road) == OWNER_TOWN;
}

/**
 * The main road tiles a stop on @p area stands on: its own tiles on the main road, else the main road beside a bay. A bay is judged by all its
 * sides, as clear land is while it is founded, so the name it is founded with is the name it takes once built.
 */
static std::vector<TileIndex> StopMainRoadTiles(const TileArea &area, RoadType main)
{
	std::vector<TileIndex> tiles;
	for (TileIndex tile : area) {
		if (IsMainRoadTile(tile, main)) tiles.push_back(tile);
	}
	if (!tiles.empty()) return tiles;
	for (TileIndex tile : area) {
		/* A drive-through stop serves only the street it stands on, before it is built and after. */
		if (IsNormalRoadTile(tile) || IsDriveThroughStopTile(tile)) continue;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex beside = TileAddByDiagDir(tile, dir);
			if (IsValidTile(beside) && !area.Contains(beside) && IsMainRoadTile(beside, main)) tiles.push_back(beside);
		}
	}
	return tiles;
}

/** The edges a walk entering pair tile @p tile by @p in may leave by: only its carriageway's (DESIGN.md Diagonal roads). */
static RoadBits PairCarriagewayEdges(TileIndex tile, DiagDirection in)
{
	const TrackBits piece = RoadHalfPiecesMeeting(DiagDirToRoadBits(in)) & GetRoadHalfPieces(tile);
	return RoadHalfPiecesToRoadBits(piece);
}

/**
 * Walks the main road from @p starts, through tiles @p keep allows, calling @p visit on each until it says to stop.
 * @return Whether @p visit stopped the walk.
 */
template <typename Keep, typename Visit>
static bool WalkMainRoad(std::span<const TileIndex> starts, RoadType main, size_t most, Keep keep, Visit visit)
{
	/* A pair tile is walked once per carriageway, since its two pieces meet no edge in common. */
	struct Step {
		TileIndex tile;
		RoadBits exits;
	};
	auto key = [](const Step &step) { return static_cast<uint64_t>(step.tile.base()) << 4 | step.exits.base(); };
	btree::btree_set<uint64_t> seen;
	std::deque<Step> queue;
	for (const TileIndex start : starts) {
		const Step step{start, ROAD_ALL};
		if (seen.insert(key(step)).second) queue.push_back(step);
	}
	auto push = [&](TileIndex next, DiagDirection in) {
		if (!IsValidTile(next) || !IsMainRoadTile(next, main) || !keep(next)) return;
		const Step step{next, IsRoadHalfPiecePairTile(next) ? PairCarriagewayEdges(next, in) : ROAD_ALL};
		if (seen.insert(key(step)).second) queue.push_back(step);
	};
	/* Only joined road pieces, so a main road running beside another never counts as one with it. */
	auto joins = [](const Step &step, DiagDirection dir) {
		const TileIndex next = TileAddByDiagDir(step.tile, dir);
		if (!IsValidTile(next) || !step.exits.Any(DiagDirToRoadBits(dir))) return false;
		const RoadBits out = GetAnyRoadBits(step.tile, RoadTramType::Road, true);
		const RoadBits in = GetAnyRoadBits(next, RoadTramType::Road, true);
		return (out & DiagDirToRoadBits(dir)) != ROAD_NONE && (in & DiagDirToRoadBits(ReverseDiagDir(dir))) != ROAD_NONE;
	};
	while (!queue.empty() && seen.size() <= most) {
		const Step step = queue.front();
		queue.pop_front();
		if (visit(step.tile)) return true;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (joins(step, dir)) push(TileAddByDiagDir(step.tile, dir), ReverseDiagDir(dir));
		}
		if (IsTileType(step.tile, TileType::TunnelBridge)) push(GetOtherTunnelBridgeEnd(step.tile), GetTunnelBridgeDirection(step.tile));
	}
	return false;
}

/** Eighth of the way round from @p centre in which @p tile lies. */
static uint Octant(TileIndex centre, TileIndex tile)
{
	const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(centre));
	const int dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(centre));
	return (dx < 0 ? 4 : 0) + (dy < 0 ? 2 : 0) + (std::abs(dx) < std::abs(dy) ? 1 : 0);
}

/** Tiles from @p t's centre to @p tile, as the crow flies, in whole tiles. */
static uint CentreDistance(const Town *t, TileIndex tile)
{
	return IntSqrt(DistanceSquare(tile, t->xy));
}

/** Whether a stop on @p area stands on the ring road of @p t: a main road that keeps its distance from the centre a good way round. */
bool IsStopOnRing(const Town *t, const TileArea &area)
{
	if (!t->larger_town) return false;
	const RoadType main = GetTownMainRoadType();
	if (main == INVALID_ROADTYPE) return false;
	const std::vector<TileIndex> starts = StopMainRoadTiles(area, main);
	if (starts.empty()) return false;
	const uint radius = CentreDistance(t, starts.front());
	if (radius < RING_FROM || radius > RING_TO) return false;
	const uint slack = std::max(3u, radius / 5);
	std::bitset<8> octants;
	auto keep = [&](TileIndex tile) { return Delta(CentreDistance(t, tile), radius) <= slack; };
	return WalkMainRoad(starts, main, RING_WALK, keep, [&](TileIndex tile) {
		octants.set(Octant(t->xy, tile));
		return octants.count() >= RING_OCTANTS;
	});
}

/** Whether the main road from @p starts leads toward @p goal, never straying farther from it than the stop stands. */
static bool MainRoadLeadsToward(std::span<const TileIndex> starts, RoadType main, TileIndex goal)
{
	const uint from = DistanceManhattan(starts.front(), goal);
	auto keep = [&](TileIndex tile) { return DistanceManhattan(tile, goal) <= from + ROAD_WORD_STRAY; };
	return WalkMainRoad(starts, main, ROAD_WORD_WALK, keep, [&](TileIndex tile) {
		const uint left = DistanceManhattan(tile, goal);
		return left + ROAD_WORD_PROGRESS <= from || left <= ROAD_WORD_ARRIVE;
	});
}

/**
 * The main road neighbours of @p t with a short name that a stop on @p area stands on the main road out to. The stop must lie within 30 degrees of
 * the way to them. The straightest comes first.
 */
std::vector<TownID> StopRoadNeighbours(const Town *t, const TileArea &area)
{
	const RoadType main = GetTownMainRoadType();
	if (main == INVALID_ROADTYPE) return {};
	const std::vector<TileIndex> starts = StopMainRoadTiles(area, main);
	if (starts.empty() || DistanceMax(starts.front(), t->xy) < ROAD_WORD_FROM_CENTRE) return {};
	const int64_t cx = static_cast<int64_t>(TileX(starts.front())) - TileX(t->xy);
	const int64_t cy = static_cast<int64_t>(TileY(starts.front())) - TileY(t->xy);
	std::vector<std::pair<uint64_t, TownID>> found;
	for (const Town *neighbour : MainRoadNeighbours(t)) {
		const int64_t nx = static_cast<int64_t>(TileX(neighbour->xy)) - TileX(t->xy);
		const int64_t ny = static_cast<int64_t>(TileY(neighbour->xy)) - TileY(t->xy);
		const int64_t dot = cx * nx + cy * ny;
		const uint64_t norms = static_cast<uint64_t>((cx * cx + cy * cy) * (nx * nx + ny * ny));
		if (dot <= 0 || static_cast<uint64_t>(dot * dot) * 4 < norms * 3) continue;
		if (Utf8StringLength(GetString(STR_TOWN_NAME, neighbour->index)) > ROAD_WORD_NAME_LENGTH) continue;
		if (!MainRoadLeadsToward(starts, main, neighbour->xy)) continue;
		const int64_t cross = cx * ny - cy * nx;
		found.emplace_back((static_cast<uint64_t>(cross * cross) << 16) / norms, neighbour->index);
	}
	std::ranges::sort(found);
	std::vector<TownID> neighbours;
	for (const auto &[bend, id] : found) neighbours.push_back(id);
	return neighbours;
}
