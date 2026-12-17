/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_regions.cpp The land regions industries are founded in, read from the map at placement (DESIGN.md Industries by region). */

#include "../stdafx.h"
#include "industry_regions.h"
#include "../cargotype.h"
#include "../core/random_func.hpp"
#include "../industrytype.h"
#include "../map_func.h"
#include "../openttd.h"
#include "../slope_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../water_map.h"
#include "../table/strings.h"

#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <vector>

#include "../safeguards.h"

namespace worldgen {

static constexpr uint HILL_LEVEL = 5;     ///< Ground at this height or higher is hills.
static constexpr uint HILLSIDE_TOP = 12;  ///< Hills above this are the mountain tops, which forests leave bare.
static constexpr int ROUGH_RADIUS = 3;    ///< Roughness counts the sloped tiles in the 7 by 7 window round a tile.
static constexpr uint HILL_ROUGH = 25;    ///< Sloped tiles of the window's 49 that make ground hills at any height.
static constexpr uint PLAINS_ROUGH = 12;  ///< Most sloped tiles of the 49 on a plain.
static constexpr int COAST_REACH = 6;     ///< Tiles from the open sea, either way, that count as the coast.
static constexpr int RIVER_REACH = 3;     ///< Tiles from a river, either way, that count as its bank.
static constexpr int TOWN_REACH = 32;     ///< Tiles from a town centre, along x plus along y, that count as near it. Big factories need the room.
static constexpr int TOWN_EDGE_REACH = 24; ///< The same for greenhouses, which feed the town's own shops.
static constexpr int TOWN_CORE = 16;      ///< Tiles from a town centre, along x plus along y, that hold no greenhouse (DESIGN.md Freight reach of a stop).
static constexpr uint ISLAND_LEAST = 100; ///< Smallest island, in tiles and rivers, so a few rocks never hold the oil wells.
/**
 * Fewest core tiles that bind industries to a region. A core tile has its whole 3x3 square in the region.
 * A thin ridge holds no mine.
 */
static constexpr size_t REGION_LEAST = 64;

/** Industry types are known by the first cargo they make. */
struct RegionRule {
	CargoLabel makes;
	IndustryRegion region;
	bool water_side = false; ///< Founded with sea, river or lake water beside it (DESIGN.md Freight reach of a stop).
};
static constexpr std::array REGION_RULES = {
	RegionRule{CargoLabel{"COAL"}, IndustryRegion::Hills},          // Coal mine.
	RegionRule{CargoLabel{"IORE"}, IndustryRegion::Hills},          // Iron ore mine.
	RegionRule{CargoLabel{"WOOD"}, IndustryRegion::Hillsides},      // Forest.
	RegionRule{CargoLabel{"GRAI"}, IndustryRegion::Plains},         // Arable farm.
	RegionRule{CargoLabel{"LVST"}, IndustryRegion::Plains},         // Mixed farm.
	RegionRule{CargoLabel{"MILK"}, IndustryRegion::Plains},         // Dairy farm.
	RegionRule{CargoLabel{"FICR"}, IndustryRegion::Plains},         // Cotton farm.
	RegionRule{CargoLabel{"SAND"}, IndustryRegion::LowBanks, true}, // Sand pit.
	RegionRule{CargoLabel{"OIL_"}, IndustryRegion::Island, true},   // Oil wells.
	RegionRule{CargoLabel{"PETR"}, IndustryRegion::Coast, true},    // Oil refinery.
	RegionRule{CargoLabel{"VEG_"}, IndustryRegion::TownEdge},       // Greenhouse.
	RegionRule{CargoLabel{"BRED"}, IndustryRegion::PlainsNearTown}, // Bakery.
	RegionRule{CargoLabel{"DAIR"}, IndustryRegion::PlainsNearTown}, // Dairy.
	RegionRule{CargoLabel{"MEAT"}, IndustryRegion::PlainsNearTown}, // Abattoir.
	RegionRule{CargoLabel{"BUGS"}, IndustryRegion::PlainsNearTown}, // Bug farm.
	RegionRule{CargoLabel{"STEL"}, IndustryRegion::PlainsNearTown}, // Steel mill.
	RegionRule{CargoLabel{"GLAS"}, IndustryRegion::PlainsNearTown}, // Glass works.
	RegionRule{CargoLabel{"TEXT"}, IndustryRegion::PlainsNearTown}, // Textile mill.
	RegionRule{CargoLabel{"PLAS"}, IndustryRegion::PlainsNearTown}, // Plastics plant.
	RegionRule{CargoLabel{"CLTH"}, IndustryRegion::PlainsNearTown}, // Clothing factory.
	RegionRule{CargoLabel{"FURN"}, IndustryRegion::PlainsNearTown}, // Furniture factory.
	RegionRule{CargoLabel{"GOOD"}, IndustryRegion::PlainsNearTown}, // Household goods factory.
	RegionRule{CargoLabel{"MEDS"}, IndustryRegion::PlainsNearTown}, // Pharma lab.
};

/** Label of the first valid cargo in @p cargos, or #CT_INVALID. */
template <typename Cargos>
static CargoLabel FirstLabel(const Cargos &cargos)
{
	for (const CargoType cargo : cargos) {
		if (IsValidCargoType(cargo)) return CargoSpec::Get(cargo)->label;
	}
	return CT_INVALID;
}

/** The rule for industry @p type, or nullptr for a type founded anywhere. */
static const RegionRule *RuleOf(IndustryType type)
{
	const IndustrySpec *spec = GetIndustrySpec(type);
	/* Regions describe land, so a type built on water places by its own location check. */
	if (spec->behaviour.Test(IndustryBehaviour::BuiltOnWater)) return nullptr;
	const CargoLabel makes = FirstLabel(spec->produced_cargo);
	if (makes == CT_INVALID) return nullptr;
	for (const RegionRule &rule : REGION_RULES) {
		if (rule.makes == makes) return &rule;
	}
	return nullptr;
}

IndustryRegion IndustryRegionOf(IndustryType type)
{
	const RegionRule *rule = RuleOf(type);
	return rule == nullptr ? IndustryRegion::Any : rule->region;
}

/** Whether industry @p type is founded with sea, river or lake water beside it (DESIGN.md Freight reach of a stop). */
bool NeedsWaterSide(IndustryType type)
{
	const RegionRule *rule = RuleOf(type);
	return rule != nullptr && rule->water_side;
}

/** Whether a tile with region bits @p bits lies in @p region. */
static bool InRegion(uint16_t bits, IndustryRegion region)
{
	switch (region) {
		case IndustryRegion::Any: return true;
		case IndustryRegion::Hills: return (bits & IRB_HILLS) != 0;
		case IndustryRegion::Hillsides: return (bits & IRB_HILLSIDE) != 0;
		case IndustryRegion::Plains: return (bits & IRB_PLAINS) != 0;
		case IndustryRegion::PlainsNearTown: return (bits & (IRB_PLAINS | IRB_NEAR_TOWN)) == (IRB_PLAINS | IRB_NEAR_TOWN);
		case IndustryRegion::TownEdge: return (bits & (IRB_PLAINS | IRB_TOWN_EDGE | IRB_TOWN_CORE)) == (IRB_PLAINS | IRB_TOWN_EDGE);
		case IndustryRegion::LowBanks: return (bits & IRB_LAND) != 0 && (bits & IRB_HILLS) == 0 && (bits & (IRB_RIVER | IRB_COAST)) != 0;
		case IndustryRegion::Coast: return (bits & IRB_COAST) != 0;
		case IndustryRegion::Island: return (bits & IRB_ISLAND) != 0;
		default: NOT_REACHED();
	}
}

/** For each tile, how many of @p on are set in the square of radius @p r round it, in two passes along x then y. */
static std::vector<uint16_t> BoxCount(const std::vector<uint8_t> &on, int w, int h, int r)
{
	std::vector<uint16_t> across(on.size());
	for (int y = 0; y < h; y++) {
		const size_t row = static_cast<size_t>(y) * w;
		uint sum = 0;
		for (int x = 0; x < std::min(r, w); x++) sum += on[row + x];
		for (int x = 0; x < w; x++) {
			if (x + r < w) sum += on[row + x + r];
			if (x - r - 1 >= 0) sum -= on[row + x - r - 1];
			across[row + x] = static_cast<uint16_t>(sum);
		}
	}
	/* The y pass slides every column's window a row at a time, reading rows whole, since a pass down each column misses the cache on a big map. */
	std::vector<uint16_t> square(on.size());
	std::vector<uint> sums(w, 0);
	const auto add_row = [&](int y, int sign) {
		const size_t row = static_cast<size_t>(y) * w;
		for (int x = 0; x < w; x++) sums[x] += sign * across[row + x];
	};
	for (int y = 0; y < std::min(r, h); y++) add_row(y, 1);
	for (int y = 0; y < h; y++) {
		if (y + r < h) add_row(y + r, 1);
		if (y - r - 1 >= 0) add_row(y - r - 1, -1);
		const size_t row = static_cast<size_t>(y) * w;
		for (int x = 0; x < w; x++) square[row + x] = static_cast<uint16_t>(sums[x]);
	}
	return square;
}

/**
 * Labels the 4-connected parts of @p in into @p part, from 1, and returns each part's size by label.
 * @param in Tiles that join.
 * @param w Map width.
 * @param h Map height.
 * @param part Set to each tile's part, 0 for one outside @p in.
 * @return Sizes by label, label 0 unused.
 */
static std::vector<uint32_t> LabelParts(const std::vector<uint8_t> &in, int w, int h, std::vector<uint32_t> &part)
{
	/* Map sides are powers of two, so a shift finds a tile's row. */
	assert(std::has_single_bit(static_cast<uint>(w)));
	const uint shift = std::countr_zero(static_cast<uint>(w));
	part.assign(in.size(), 0);
	std::vector<uint32_t> sizes{0};
	std::vector<uint32_t> stack;
	for (size_t start = 0; start < in.size(); start++) {
		if (in[start] == 0 || part[start] != 0) continue;
		const uint32_t label = static_cast<uint32_t>(sizes.size());
		uint32_t size = 0;
		part[start] = label;
		stack.push_back(static_cast<uint32_t>(start));
		while (!stack.empty()) {
			const uint32_t at = stack.back();
			stack.pop_back();
			size++;
			const int x = static_cast<int>(at & (w - 1));
			const int y = static_cast<int>(at >> shift);
			const auto visit = [&](uint32_t next) {
				if (in[next] == 0 || part[next] != 0) return;
				part[next] = label;
				stack.push_back(next);
			};
			if (x > 0) visit(at - 1);
			if (x + 1 < w) visit(at + 1);
			if (y > 0) visit(at - w);
			if (y + 1 < h) visit(at + w);
		}
		sizes.push_back(size);
	}
	return sizes;
}

/** Each tile's region bits for the whole map, and the tiles of each region, listed when a draw first asks. */
struct RegionMap {
	std::vector<uint16_t> bits;
	std::array<std::vector<TileIndex>, to_underlying(IndustryRegion::End)> tiles;
	std::array<bool, to_underlying(IndustryRegion::End)> listed{};
	std::array<int32_t, to_underlying(IndustryRegion::End)> cores;

	RegionMap();
	const std::vector<TileIndex> &Tiles(IndustryRegion region);
	size_t Cores(IndustryRegion region);
};

RegionMap::RegionMap()
{
	const int w = Map::SizeX();
	const int h = Map::SizeY();
	const size_t size = Map::Size();
	bits.assign(size, 0);
	cores.fill(-1);
	std::vector<uint8_t> joined(size, 0); // Land, with rivers and canals, which join the land they cross.
	std::vector<uint8_t> sea(size, 0);
	std::vector<uint8_t> river(size, 0);
	std::vector<uint8_t> sloped(size, 0);
	for (size_t index = 0; index < size; index++) {
		const TileIndex tile{static_cast<uint32_t>(index)};
		if (IsTileType(tile, TileType::Void)) continue;
		/* Trees on a shore carry the sea's water class but stand on land, and must not cut the land they join. */
		const bool water = !IsTileType(tile, TileType::Trees) && HasTileWaterGround(tile);
		const WaterClass water_class = water ? GetWaterClass(tile) : WaterClass::Invalid;
		if (water_class == WaterClass::Sea) {
			sea[index] = 1;
			continue;
		}
		joined[index] = 1;
		if (water) {
			if (water_class == WaterClass::River) river[index] = 1;
			continue;
		}
		bits[index] |= IRB_LAND;
		sloped[index] = GetTileSlope(tile) != SLOPE_FLAT;
	}

	std::vector<uint32_t> part;
	const std::vector<uint32_t> land_sizes = LabelParts(joined, w, h, part);
	const auto largest = std::max_element(land_sizes.begin(), land_sizes.end());
	const uint32_t mainland = static_cast<uint32_t>(largest - land_sizes.begin());
	for (size_t tile = 0; tile < size; tile++) {
		if ((bits[tile] & IRB_LAND) == 0 || part[tile] == mainland || land_sizes[part[tile]] < ISLAND_LEAST) continue;
		bits[tile] |= IRB_ISLAND;
	}
	std::vector<uint8_t>().swap(joined);

	/* Lakes lie away from the map's edge, so the sea is the water that reaches it. */
	const std::vector<uint32_t> sea_sizes = LabelParts(sea, w, h, part);
	std::vector<bool> open(sea_sizes.size(), false);
	for (size_t tile = 0; tile < size; tile++) {
		if (part[tile] == 0) continue;
		const int x = static_cast<int>(tile % w);
		const int y = static_cast<int>(tile / w);
		if (x <= 1 || y <= 1 || x >= w - 2 || y >= h - 2) open[part[tile]] = true;
	}
	for (size_t tile = 0; tile < size; tile++) sea[tile] = part[tile] != 0 && open[part[tile]];
	std::vector<uint32_t>().swap(part);

	const std::vector<uint16_t> near_sea = BoxCount(sea, w, h, COAST_REACH);
	const std::vector<uint16_t> near_river = BoxCount(river, w, h, RIVER_REACH);
	const std::vector<uint16_t> rough = BoxCount(sloped, w, h, ROUGH_RADIUS);
	for (size_t index = 0; index < size; index++) {
		if ((bits[index] & IRB_LAND) == 0) continue;
		const uint height = TileHeight(TileIndex{static_cast<uint32_t>(index)});
		const bool hills = height >= HILL_LEVEL || rough[index] >= HILL_ROUGH;
		if (hills) bits[index] |= IRB_HILLS;
		if (hills && height <= HILLSIDE_TOP) bits[index] |= IRB_HILLSIDE;
		if (!hills && rough[index] <= PLAINS_ROUGH) bits[index] |= IRB_PLAINS;
		if (near_sea[index] != 0) bits[index] |= IRB_COAST;
		if (near_river[index] != 0) bits[index] |= IRB_RIVER;
	}

	const auto mark_diamond = [&](TileIndex centre, int radius, IndustryRegionBit bit) {
		const int tx = TileX(centre);
		const int ty = TileY(centre);
		for (int dy = -radius; dy <= radius; dy++) {
			const int y = ty + dy;
			if (y < 0 || y >= h) continue;
			const int reach = radius - std::abs(dy);
			const int x_first = std::max(tx - reach, 0);
			const int x_last = std::min(tx + reach, w - 1);
			for (int x = x_first; x <= x_last; x++) bits[static_cast<size_t>(y) * w + x] |= bit;
		}
	};
	for (const Town *town : Town::Iterate()) {
		mark_diamond(town->xy, TOWN_REACH, IRB_NEAR_TOWN);
		mark_diamond(town->xy, TOWN_EDGE_REACH, IRB_TOWN_EDGE);
		mark_diamond(town->xy, TOWN_CORE, IRB_TOWN_CORE);
	}
}

const std::vector<TileIndex> &RegionMap::Tiles(IndustryRegion region)
{
	const size_t index = to_underlying(region);
	if (this->listed[index]) return this->tiles[index];
	this->listed[index] = true;
	std::vector<TileIndex> &list = this->tiles[index];
	for (size_t index = 0; index < this->bits.size(); index++) {
		if (InRegion(this->bits[index], region)) list.emplace_back(static_cast<uint32_t>(index));
	}
	return list;
}

/** How many tiles of @p region have their whole 3x3 square in it, counted at the first ask. */
size_t RegionMap::Cores(IndustryRegion region)
{
	int32_t &count = this->cores[to_underlying(region)];
	if (count >= 0) return count;
	std::vector<uint8_t> in(this->bits.size());
	for (size_t index = 0; index < in.size(); index++) in[index] = InRegion(this->bits[index], region);
	const std::vector<uint16_t> around = BoxCount(in, Map::SizeX(), Map::SizeY(), 1);
	count = static_cast<int32_t>(std::count(around.begin(), around.end(), 9));
	return count;
}

/** The map the outermost live scope holds, read from the land at the first ask. */
static std::unique_ptr<RegionMap> _region_map;
static uint _region_scopes = 0;

IndustryRegionScope::IndustryRegionScope()
{
	_region_scopes++;
}

IndustryRegionScope::~IndustryRegionScope()
{
	if (--_region_scopes == 0) _region_map.reset();
}

/** The map #KeptIndustryRegionScope holds between looks, and the day it was read. */
static std::unique_ptr<RegionMap> _region_map_kept;
static CalTime::Date _region_map_kept_day;

KeptIndustryRegionScope::KeptIndustryRegionScope()
{
	const bool stale = _region_map_kept != nullptr && (_region_map_kept_day != CalTime::CurDate() || _region_map_kept->bits.size() != Map::Size());
	if (stale) _region_map_kept.reset();
	if (_region_map_kept == nullptr) _region_map_kept_day = CalTime::CurDate();
	std::swap(_region_map, _region_map_kept);
}

KeptIndustryRegionScope::~KeptIndustryRegionScope()
{
	std::swap(_region_map, _region_map_kept);
}

/** Has the next #KeptIndustryRegionScope read the land again. */
void DropKeptIndustryRegions()
{
	_region_map_kept.reset();
}

/** The live scope's region map. */
static RegionMap &Regions()
{
	assert(_region_scopes > 0);
	if (_region_map == nullptr) _region_map = std::make_unique<RegionMap>();
	return *_region_map;
}

/**
 * The region that industries bound to @p region use on this map. It is @p region when that holds #REGION_LEAST core
 * tiles, else its fallback. Hillsides fall back to hills, a town edge to plains near a town, plains near a town to
 * plains, the rest to anywhere.
 * Islands skip the core count and keep their own floor of #ISLAND_LEAST tiles each. They fall back to coast only
 * when none exist.
 */
static IndustryRegion EffectiveRegion(IndustryRegion region)
{
	switch (region) {
		case IndustryRegion::Any: return region;
		case IndustryRegion::Island:
			/* A map with no islands puts oil wells on the coast. */
			return Regions().Tiles(region).empty() ? EffectiveRegion(IndustryRegion::Coast) : region;
		default: break;
	}
	if (Regions().Cores(region) >= REGION_LEAST) return region;
	if (region == IndustryRegion::Hillsides) return EffectiveRegion(IndustryRegion::Hills);
	if (region == IndustryRegion::TownEdge) return EffectiveRegion(IndustryRegion::PlainsNearTown);
	if (region == IndustryRegion::PlainsNearTown) return EffectiveRegion(IndustryRegion::Plains);
	return IndustryRegion::Any;
}

IndustryRegion EffectiveIndustryRegion(IndustryType type)
{
	const IndustryRegion region = IndustryRegionOf(type);
	if (region == IndustryRegion::Any) return region;
	IndustryRegionScope scope;
	return EffectiveRegion(region);
}

std::string_view IndustryRegionName(IndustryRegion region)
{
	static constexpr std::array<std::string_view, to_underlying(IndustryRegion::End)> NAMES = {
		"any", "hills", "hillsides", "plains", "plains near a town", "town edge", "low banks", "coast", "island",
	};
	return NAMES[to_underlying(region)];
}

/**
 * Why an industry of @p type cannot stand with its north tile at @p tile, or #INVALID_STRING_ID when its region holds the tile.
 * With @p town_given a council picks the site in its own ring past the town's edge, beyond the near town band round its centre,
 * so plains near a town read as plains, and a town edge as plains outside every town core.
 */
StringID IndustryRegionError(TileIndex tile, IndustryType type, bool town_given)
{
	const IndustryRegion region = IndustryRegionOf(type);
	if (region == IndustryRegion::Any) return INVALID_STRING_ID;
	IndustryRegionScope scope;
	IndustryRegion effective = EffectiveRegion(region);
	const uint16_t bits = Regions().bits[tile.base()];
	if (town_given && effective == IndustryRegion::TownEdge) {
		return (bits & (IRB_PLAINS | IRB_TOWN_CORE)) == IRB_PLAINS ? INVALID_STRING_ID : STR_ERROR_CAN_ONLY_BE_BUILT_AT_TOWN_EDGE;
	}
	if (town_given && effective == IndustryRegion::PlainsNearTown) effective = IndustryRegion::Plains;
	if (InRegion(bits, effective)) return INVALID_STRING_ID;
	switch (effective) {
		case IndustryRegion::Any: return INVALID_STRING_ID;
		case IndustryRegion::Hills: return STR_ERROR_CAN_ONLY_BE_BUILT_IN_HILLS;
		case IndustryRegion::Hillsides: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_HILLSIDES;
		case IndustryRegion::Plains: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_PLAINS;
		case IndustryRegion::PlainsNearTown: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_PLAINS_NEAR_TOWN;
		case IndustryRegion::TownEdge: return STR_ERROR_CAN_ONLY_BE_BUILT_AT_TOWN_EDGE;
		case IndustryRegion::LowBanks: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_LOW_BANKS;
		case IndustryRegion::Coast: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_COAST;
		case IndustryRegion::Island: return STR_ERROR_CAN_ONLY_BE_BUILT_ON_ISLAND;
		default: NOT_REACHED();
	}
}

/** A random tile for an industry of @p type to try, drawn from its region's tiles so no try is spent outside it. Draws from #Random, once. */
TileIndex DrawIndustryRegionTile(IndustryType type)
{
	const IndustryRegion region = IndustryRegionOf(type);
	if (region == IndustryRegion::Any || _game_mode == GameMode::Editor) return RandomTile();
	IndustryRegionScope scope;
	const IndustryRegion effective = EffectiveRegion(region);
	if (effective == IndustryRegion::Any) return RandomTile();
	const std::vector<TileIndex> &tiles = Regions().Tiles(effective);
	return tiles[RandomRange(static_cast<uint32_t>(tiles.size()))];
}

bool IsIndustryIslandTile(TileIndex tile)
{
	IndustryRegionScope scope;
	return (Regions().bits[tile.base()] & IRB_ISLAND) != 0;
}

/** Whether @p tile is an island and @p type is founded on islands. Several may then stand to a town, since islands are the oil fields. */
bool IsIslandFieldTile(TileIndex tile, IndustryType type)
{
	if (_game_mode == GameMode::Editor || IndustryRegionOf(type) != IndustryRegion::Island) return false;
	return IsIndustryIslandTile(tile);
}

uint16_t IndustryRegionBits(TileIndex tile)
{
	IndustryRegionScope scope;
	return Regions().bits[tile.base()];
}

} // namespace worldgen
