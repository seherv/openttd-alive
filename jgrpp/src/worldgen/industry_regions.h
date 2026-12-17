/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_regions.h The land regions industries are founded in, read from the map at placement (DESIGN.md Industries by region). */

#ifndef WORLDGEN_INDUSTRY_REGIONS_H
#define WORLDGEN_INDUSTRY_REGIONS_H

#include "../core/enum_type.hpp"
#include "../industry_type.h"
#include "../strings_type.h"
#include "../tile_type.h"

#include <string_view>

namespace worldgen {

/** Where an industry type may be founded. */
enum class IndustryRegion : uint8_t {
	Any,
	Hills,          ///< High or rough ground.
	Hillsides,      ///< Hills below the mountain tops.
	Plains,         ///< Low, flat ground, wide valleys included.
	PlainsNearTown,
	TownEdge,       ///< Plains near a town, outside every town's core.
	LowBanks,       ///< Low ground by a river or the coast.
	Coast,          ///< Land near the open sea.
	Island,         ///< Land not joined to the largest landmass.
	End,
};

/** The bits a tile carries in the region map, which the test dump writes per tile. */
enum IndustryRegionBit : uint16_t {
	IRB_LAND      = 1 << 0,
	IRB_HILLS     = 1 << 1,
	IRB_HILLSIDE  = 1 << 2,
	IRB_PLAINS    = 1 << 3,
	IRB_NEAR_TOWN = 1 << 4,
	IRB_COAST     = 1 << 5,
	IRB_RIVER     = 1 << 6, ///< Near a river.
	IRB_ISLAND    = 1 << 7,
	IRB_TOWN_CORE = 1 << 8, ///< Within #TOWN_CORE of a town centre.
	IRB_TOWN_EDGE = 1 << 9, ///< Within #TOWN_EDGE_REACH of a town centre.
};

/**
 * Holds one region map for the placements made while it lives, so a run of tries reads the land once, at its first
 * check. Scopes nest, and the map goes with the outermost. A check outside any scope reads the land for itself.
 */
class IndustryRegionScope {
public:
	IndustryRegionScope();
	~IndustryRegionScope();
	IndustryRegionScope(const IndustryRegionScope &) = delete;
	IndustryRegionScope &operator=(const IndustryRegionScope &) = delete;
};

/**
 * A scope over the region map a hovering tool keeps from one look to the next, read again each day. Only the tool's own looks read it, as it can lag
 * behind the land.
 */
class KeptIndustryRegionScope {
public:
	KeptIndustryRegionScope();
	~KeptIndustryRegionScope();

private:
	IndustryRegionScope scope;
};

void DropKeptIndustryRegions();

IndustryRegion IndustryRegionOf(IndustryType type);
IndustryRegion EffectiveIndustryRegion(IndustryType type);
std::string_view IndustryRegionName(IndustryRegion region);
StringID IndustryRegionError(TileIndex tile, IndustryType type, bool town_given = false);
TileIndex DrawIndustryRegionTile(IndustryType type);
bool IsIndustryIslandTile(TileIndex tile);
bool IsIslandFieldTile(TileIndex tile, IndustryType type);
uint16_t IndustryRegionBits(TileIndex tile);
bool NeedsWaterSide(IndustryType type);

} // namespace worldgen

#endif /* WORLDGEN_INDUSTRY_REGIONS_H */
