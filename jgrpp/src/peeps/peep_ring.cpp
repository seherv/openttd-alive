/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_ring.cpp The free ring round each industry but a store, and the gap between a supplier and its buyer (DESIGN.md Freight reach of a stop):
 * founding keeps both, and every builder of houses and objects keeps the ring.
 */

#include "../stdafx.h"
#include "peep.h"
#include "../command_type.h"
#include "../industry.h"
#include "../industry_fields.h"
#include "../industrytype.h"
#include "../map_func.h"
#include "../object_map.h"
#include "../water_map.h"
#include "../worldgen/industry_regions.h"
#include "../table/strings.h"

#include <algorithm>
#include <span>
#include <vector>

#include "../safeguards.h"

/** Tiles from a site within which a trade partner may not be founded, so no stop of radius 1 can reach both. */
static constexpr int TRADE_GAP = 2;

/** Whether @p tile holds a building the free ring round an industry keeps out: a house, an industry, or an object but owned land and a town passage. */
static bool IsRingBlocker(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::House:
		case TileType::Industry:
			return true;
		case TileType::Object: {
			const ObjectType type = GetObjectType(tile);
			return type != OBJECT_OWNED_LAND && type != OBJECT_FOOTPATH;
		}
		default:
			return false;
	}
}

static bool IsOpenWater(TileIndex tile)
{
	return IsWaterTile(tile) && GetWaterClass(tile) != WaterClass::Canal;
}

/**
 * Whether a quay or a pier's root fits on or by @p tile: water but a canal, a shore, or land with such water on a side.
 * Map generation founds industries before the coast floods into shores, so the land a shore will take counts too.
 */
static bool IsWaterSideTile(TileIndex tile)
{
	if (IsOpenWater(tile) || IsCoastTile(tile)) return true;
	for (const DiagDirection side : EnumRange(DiagDirection::End)) {
		const TileIndex near = AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(side));
		if (near != INVALID_TILE && IsOpenWater(near)) return true;
	}
	return false;
}

bool InIndustryRing(TileIndex tile, const Industry *but)
{
	for (int dy = -1; dy <= 1; dy++) {
		for (int dx = -1; dx <= 1; dx++) {
			if (dx == 0 && dy == 0) continue;
			const TileIndex near = TileAddWrap(tile, dx, dy);
			if (near == INVALID_TILE || !IsTileType(near, TileType::Industry)) continue;
			const Industry *industry = Industry::GetByTile(near);
			if (industry != but && !IsPeepStoreType(industry->type)) return true;
		}
	}
	return false;
}

/** A tile @p fn holds for within @p reach of a tile of @p own, @p own sorted, but not of @p own itself, or INVALID_TILE. A tile can be asked more than once. */
template <typename Fn>
static TileIndex FindTileAround(std::span<const TileIndex> own, int reach, Fn fn)
{
	for (const TileIndex tile : own) {
		for (int dy = -reach; dy <= reach; dy++) {
			for (int dx = -reach; dx <= reach; dx++) {
				const TileIndex near = TileAddWrap(tile, dx, dy);
				if (near == INVALID_TILE || std::ranges::binary_search(own, near)) continue;
				if (fn(near)) return near;
			}
		}
	}
	return INVALID_TILE;
}

/** Whether #FindTileAround finds a tile. */
template <typename Fn>
static bool AnyTileAround(std::span<const TileIndex> own, int reach, Fn fn)
{
	return FindTileAround(own, reach, fn) != INVALID_TILE;
}

/** The refusal of a new industry for @p error, naming @p tile as the one in the way. */
static CommandCost RingRefusal(StringID error, TileIndex tile)
{
	CommandCost refusal(error);
	refusal.SetTile(tile);
	return refusal;
}

/** The tiles of @p industry, sorted. */
static std::vector<TileIndex> OwnTiles(const Industry *industry)
{
	std::vector<TileIndex> own;
	for (const TileIndex tile : industry->location) {
		if (IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == industry->index) own.push_back(tile);
	}
	std::ranges::sort(own);
	return own;
}

CommandCost CheckIndustryRing(TileIndex tile, std::span<const IndustryTileLayoutTile> layout, IndustryType type, bool chosen_tile, const Industry *growing)
{
	std::vector<TileIndex> own;
	for (const IndustryTileLayoutTile &part : layout) {
		if (part.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		own.push_back(TileAddWrap(tile, part.ti.x, part.ti.y));
	}
	std::ranges::sort(own);
	const auto beside = std::ranges::find_if(own, [&](TileIndex part) { return InIndustryRing(part, growing); });
	if (beside != own.end()) return RingRefusal(STR_ERROR_INDUSTRY_TOO_CLOSE, *beside);
	const auto on_field = std::ranges::find_if(own, IsLivingField);
	if (on_field != own.end()) return RingRefusal(STR_ERROR_FARM_FIELD_IN_THE_WAY, *on_field);

	if (!IsPeepStoreType(type)) {
		const TileIndex blocker = FindTileAround(own, 1, IsRingBlocker);
		if (blocker != INVALID_TILE) return RingRefusal(STR_ERROR_BUILDING_MUST_BE_DEMOLISHED, blocker);
		const TileIndex field = FindTileAround(own, 1, IsLivingField);
		if (field != INVALID_TILE) return RingRefusal(STR_ERROR_FARM_FIELD_IN_THE_WAY, field);
		if (worldgen::NeedsWaterSide(type) && !AnyTileAround(own, 1, IsWaterSideTile)) return CommandCost(STR_ERROR_CAN_ONLY_BE_BUILT_BESIDE_WATER);
	}

	if (chosen_tile) return CommandCost();
	std::vector<IndustryID> seen;
	if (growing != nullptr) {
		/* A partner inside the gap before it grew was let in, so it holds nothing back. */
		seen.push_back(growing->index);
		AnyTileAround(OwnTiles(growing), TRADE_GAP, [&](TileIndex near) {
			if (IsTileType(near, TileType::Industry)) seen.push_back(GetIndustryIndex(near));
			return false;
		});
	}
	const auto trades = [&](TileIndex near) {
		if (!IsTileType(near, TileType::Industry)) return false;
		const IndustryID id = GetIndustryIndex(near);
		if (std::ranges::find(seen, id) != seen.end()) return false;
		seen.push_back(id);
		return IndustryTradesWithType(Industry::Get(id), type);
	};
	if (AnyTileAround(own, TRADE_GAP, trades)) return CommandCost(STR_ERROR_INDUSTRY_TOO_CLOSE);
	return CommandCost();
}

/** Whether a building stands in the free ring of @p industry, which founding and every builder keep clear (the I3 scan). */
bool IndustryRingHoldsBlocker(const Industry *industry)
{
	if (IsPeepStoreType(industry->type)) return false;
	return AnyTileAround(OwnTiles(industry), 1, IsRingBlocker);
}

/** Whether a trade partner of @p industry stands within #TRADE_GAP of it, which founding refuses but for a company's funding at a chosen tile (the I4 scan). */
bool IndustryNearTrader(const Industry *industry)
{
	return AnyTileAround(OwnTiles(industry), TRADE_GAP, [&](TileIndex near) {
		return IsTileType(near, TileType::Industry) && GetIndustryIndex(near) != industry->index && IndustryTradesWithType(Industry::GetByTile(near), industry->type);
	});
}

/** Whether @p industry needs water beside it and has none in its ring (the I4 scan). */
bool IndustryLacksWaterSide(const Industry *industry)
{
	return worldgen::NeedsWaterSide(industry->type) && !AnyTileAround(OwnTiles(industry), 1, IsWaterSideTile);
}
