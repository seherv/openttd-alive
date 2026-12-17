/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file land_pass.cpp The land pass over TGP's height (DESIGN.md World generation). It runs its stages in turn: the sea
 * along one or two map sides with the island groups in it, mountain ranges with valleys to the sea, rivers down the
 * valleys, and the islands raised last, then writes the heights back so map smoothing keeps every river level.
 */

#include "../stdafx.h"
#include "land_pass.h"
#include "coast.h"
#include "islands.h"
#include "ranges.h"
#include "rivers.h"
#include "towns.h"
#include "../debug.h"
#include "../genworld.h"
#include "../map_func.h"
#include "../settings_type.h"
#include "../tgp.h"
#include "../tile_map.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "../safeguards.h"

using namespace worldgen;

namespace {

/** Most map tiles the pass shapes. */
constexpr uint64_t MAX_TILES = 4096ULL * 4096ULL;

/**
 * Each cell's lowest height that keeps every pinned cell where it is: a pin can stand at most one level above each of
 * its neighbours, or map smoothing lowers it.
 */
Grid PinFloor(const Grid &pin)
{
	Grid floor(pin.w, pin.h, -FAR_AWAY);
	for (size_t i = 0; i < pin.v.size(); i++) {
		if (pin.v[i] != FAR_AWAY) floor.v[i] = pin.v[i];
	}
	for (int y = 0; y < floor.h; y++) {
		for (int x = 0; x < floor.w; x++) {
			float &f = floor.at(x, y);
			if (x > 0) f = std::max(f, floor.at(x - 1, y) - 1);
			if (y > 0) f = std::max(f, floor.at(x, y - 1) - 1);
		}
	}
	for (int y = floor.h - 1; y >= 0; y--) {
		for (int x = floor.w - 1; x >= 0; x--) {
			float &f = floor.at(x, y);
			if (x < floor.w - 1) f = std::max(f, floor.at(x + 1, y) - 1);
			if (y < floor.h - 1) f = std::max(f, floor.at(x, y + 1) - 1);
		}
	}
	return floor;
}

/** Writes the field's heights into the map. @return Each cell's written height. */
std::vector<uint8_t> WriteHeights(const LandField &field, const Grid &pin)
{
	const Grid floor = PinFloor(pin);
	const int limit = static_cast<int>(field.limit);
	std::vector<uint8_t> height(field.Size(), 0);
	for (size_t i = 0; i < height.size(); i++) {
		const int lowest = static_cast<int>(std::ceil(floor.v[i]));
		int level;
		if (pin.v[i] != FAR_AWAY) {
			level = static_cast<int>(pin.v[i]);
		} else if (field.water[i] != Water::Land) {
			level = std::max(0, lowest);
		} else {
			level = std::max(static_cast<int>(std::lround(field.land.v[i])), std::max(1, lowest));
		}
		height[i] = static_cast<uint8_t>(std::clamp(level, 0, limit));
		SetTileHeight(TileIndex(static_cast<uint32_t>(i)), height[i]);
	}
	return height;
}

/**
 * Lays only the sea along @p sides on a TGP map below height 2, which holds no relief for ranges and rivers, since
 * the land borders the pass forced leave such a map with no water at all.
 */
void LayMinimalSea(LandField &field, const std::vector<Side> &sides, const Grid &meander)
{
	const auto start = std::chrono::steady_clock::now();
	const SeaReport sea = ShapeSea(field, sides, {}, meander);
	for (size_t i = 0; i < field.Size(); i++) {
		if (field.water[i] == Water::Land) field.land.v[i] = std::max(1.0f, field.tgp.v[i]);
	}
	const std::vector<uint8_t> height = WriteHeights(field, Grid(field.w, field.h, FAR_AWAY));
	PlanTownSites(field, height, std::vector<int16_t>(field.Size(), -1), {});
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Land pass: flat map, minimal sea on {} sides, {:.0f}% sea, {} ms", sides.size(), sea.sea_share * 100, ms);
}

} // namespace

/** Forgets the last map's river plan, so a map the pass skipped keeps the game's own rivers. */
void ResetLandPass()
{
	ClearRiverPlan();
	ClearTownPlan();
}

/** Whether the land pass shapes a map of @p tiles, since its grids for a bigger one take gigabytes. */
bool LandPassFits(uint64_t tiles)
{
	return tiles <= MAX_TILES;
}

/** Whether the land pass shapes a TGP map made in generation mode @p mode. It shapes a new game's map only, so the scenario editor keeps raw TGP. */
bool LandPassRuns(uint8_t mode)
{
	if (mode != GWM_NEWGAME) return false;
	if (LandPassFits(Map::Size())) return true;
	Debug(map, 1, "Land pass: skipped, {}x{} is above 4096x4096", Map::SizeX(), Map::SizeY());
	return false;
}

void RunLandPass()
{
	ResetLandPass();
	const auto start = std::chrono::steady_clock::now();
	const int w = Map::SizeX();
	const int h = Map::SizeY();

	LandField field(w, h);
	for (size_t i = 0; i < field.Size(); i++) field.tgp.v[i] = TileHeight(TileIndex(static_cast<uint32_t>(i)));
	field.limit = static_cast<float>(_settings_game.construction.map_height_limit);
	field.peak = std::min(static_cast<float>(GetEstimationTGPMapHeight()), field.limit);

	const Grid meander = SmoothNoise(w, h, 6);
	const std::vector<Side> sides = PickSeaSides(field);
	if (*std::ranges::max_element(field.tgp.v) < 2) {
		LayMinimalSea(field, sides, meander);
		return;
	}
	const IslandPlan islands = PlanIslands(field, sides);
	const SeaReport sea = ShapeSea(field, sides, islands.groups, meander);
	RangeReport ranges = ShapeRanges(field, meander);
	Grid pin(w, h, FAR_AWAY);
	const RiverReport rivers = ShapeRivers(field, ranges.valleys, pin);
	ranges.valleys = {};
	const std::vector<int16_t> owner = RaiseIslands(field, islands.groups, meander);

	const std::vector<uint8_t> height = WriteHeights(field, pin);
	const int bridges = CountIslandBridges(field, owner, height);
	field.tgp.Drop();
	field.land.Drop();
	field.relief.Drop();
	PlanTownSites(field, height, owner, ranges.pass_cells);

	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Debug(map, 1, "Land pass: {} sea sides, {:.0f}% sea, {} arms, {} mountain and {} plains lakes, {} filled, "
			"{} of {} ranges, {} passes, {} rivers, {} fords, {} stream tiles, {} of {} island groups ({} laid again), {} bridgeable gaps, {} ms",
			sides.size(), sea.sea_share * 100, sea.arms, sea.mountain_lakes, sea.plains_lakes, sea.filled,
			ranges.ranges, ranges.wanted, ranges.passes, rivers.rivers, rivers.fords, rivers.streams,
			islands.groups.size(), islands.wanted, islands.relaid, bridges, ms);
	std::vector<int> group_tiles(islands.groups.size(), 0);
	for (int16_t g : owner) {
		if (g >= 0) group_tiles[g]++;
	}
	for (size_t g = 0; g < islands.groups.size(); g++) {
		const IslandGroup &group = islands.groups[g];
		Debug(map, 1, "Land pass island group {}: centre {:.0f},{:.0f}, main island {:.0f} across on average, {} lobes, {} islets, {} land tiles",
				g, group.x, group.y, group.islands[0].radius * 2, group.islands[0].lobes.size(), group.islands.size() - 1, group_tiles[g]);
	}
}

/** Lays the land pass's planned rivers. @return Whether the pass planned them, so the game's river generator stays off. */
bool PlaceLandPassRivers()
{
	return PlaceRiverPlan();
}
