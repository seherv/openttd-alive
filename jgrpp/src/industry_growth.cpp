/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file industry_growth.cpp Industries that grow: their output while they are served well, then their site (DESIGN.md Industry giants). */

#include "stdafx.h"
#include "industry_growth.h"

#include "animated_tile_func.h"
#include "bridge_map.h"
#include "command_func.h"
#include "core/random_func.hpp"
#include "genworld.h"
#include "industry.h"
#include "industry_fields.h"
#include "industry_sizes.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "newgrf_animation_base.h"
#include "newgrf_industrytiles.h"
#include "peeps/peep.h"
#include "settings_type.h"
#include "station_base.h"
#include "tile_map.h"
#include "vehicle_func.h"
#include "viewport_func.h"
#include "water_map.h"
#include "window_func.h"

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

#include "safeguards.h"

/** An industry served over this percent last month grows: a maker by what it sold, a factory by what it worked of its limit, which a full crew reaches. */
static constexpr uint SERVED_PERCENT = 80;
/** A month's growth, as rates or share after over before. */
static constexpr uint GROWTH_BEFORE = 20;
static constexpr uint GROWTH_AFTER = 21;

/**
 * Lays the tiles of layout @p site of the type of @p i from @p tile on, over tiles it already owns as well as over land it clears. With @p finished every
 * building stands at once. At map creation the first tile loop ends them, since it also builds an oil rig's station.
 */
void PlantIndustrySite(Industry *i, TileIndex tile, size_t site, bool finished)
{
	const IndustrySpec *spec = GetIndustrySpec(i->type);
	const uint64_t still_mask = spec->layout_anim_masks[site];
	uint part = 0;
	for (const IndustryTileLayoutTile &it : spec->layouts[site]) {
		if (it.gfx == GFX_WATERTILE_SPECIALCHECK) continue;
		const TileIndex cur_tile = tile + ToTileIndexDiff(it.ti);
		WaterClass water = IsWaterTile(cur_tile) ? GetWaterClass(cur_tile) : WaterClass::Invalid;
		if (i->TileBelongsToIndustry(cur_tile)) {
			water = GetWaterClass(cur_tile);
			DeleteAnimatedTile(cur_tile);
		} else {
			Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute, DoCommandFlag::NoTestTownRating, DoCommandFlag::NoModifyTownRating}, cur_tile);
		}
		i->location.Add(cur_tile);
		MakeIndustry(cur_tile, i->index, it.gfx, Random(), water);
		if (_generating_world) {
			SetIndustryConstructionCounter(cur_tile, 3);
			SetIndustryConstructionStage(cur_tile, 2);
		} else if (finished) {
			SetIndustryCompleted(cur_tile);
		}
		const IndustryTileSpec *tile_spec = GetIndustryTileSpec(GetTranslatedIndustryTileID(it.gfx));
		const bool still = part < 64 && HasBit(still_mask, part);
		if (tile_spec->animation.status != AnimationStatus::NoAnimation && !still) AddAnimatedTile(cur_tile);
		part++;
	}

	/* Needs the layout and location. */
	i->AddToLocationCache();

	/* After all tiles stand. Each is triggered on its own, as when its building comes up. */
	for (const TileIndex cur_tile : i->location) {
		if (i->TileBelongsToIndustry(cur_tile)) TriggerIndustryTileAnimation_ConstructionStageChanged(cur_tile, true);
	}
}

/** Whether @p i sold over #SERVED_PERCENT percent of what it made last month. */
static bool SoldWell(const Industry *i)
{
	uint made = 0;
	uint sold = 0;
	for (const Industry::ProducedCargo &p : i->Produced()) {
		if (!IsValidCargoType(p.cargo)) continue;
		made += p.history[LAST_MONTH].production;
		sold += p.history[LAST_MONTH].transported;
	}
	return 100 * sold > SERVED_PERCENT * made;
}

static bool AnyProductHeldBack(const Industry *i)
{
	for (size_t slot = 0; slot < i->Produced().size(); slot++) {
		if (IsValidCargoType(i->Produced()[slot].cargo) && IsPeepProductHeldBack(i, slot)) return true;
	}
	return false;
}

/** The most @p i grows to. A town's tiny farm stops where a small one starts. */
static uint MostShare(const Industry *i)
{
	return IsTownFarm(i) ? IndustryFoundingShare(i->type, 1) : IndustryTopShare(i->type);
}

/**
 * Grows the output of @p i, of a sized type, when it was served well last month.
 * @return Whether it was, so its output takes no other change this month.
 */
bool GrowServedIndustry(Industry *i)
{
	const uint32_t worked = std::exchange(i->month_worked, 0);
	const IndustryRole role = IndustryRoleOf(i->type);
	if (role == IndustryRole::Unsized) return false;
	const bool served = role == IndustryRole::Factory ? PeepWorkedOfLimit(i, worked) > SERVED_PERCENT : SoldWell(i);
	if (!served) return false;
	if (_settings_game.economy.type == EconomyType::Frozen || i->ctlflags.Test(IndustryControlFlag::NoProductionIncrease)) return true;
	const uint share = IndustryShare(i);
	const uint most = MostShare(i);
	if (share >= most) return true;
	const uint before = share * GROWTH_BEFORE;
	const uint after = std::min(share * GROWTH_AFTER, most * GROWTH_BEFORE);
	if (role == IndustryRole::Factory) {
		i->work_share = ClampTo<uint16_t>(after / GROWTH_BEFORE);
		return true;
	}
	if (AnyProductHeldBack(i) || FarmShortOfLand(i)) return true;
	const uint rates_before = SumProductRates(i);
	ScaleIndustryRates(i, before, after);
	FollowFarmSize(i, rates_before);
	return true;
}

/** Whether @p tile is free land as high as the rest of a site at @p height, which growing can take with nothing but plants on it. */
static bool IsGrowthLand(TileIndex tile, int height)
{
	if (!IsTileType(tile, TileType::Clear) && !IsTileType(tile, TileType::Trees) && !IsTileType(tile, TileType::Fields)) return false;
	int z = 0;
	return IsTileFlat(tile, &z) && z == height && !IsBridgeAbove(tile) && EnsureNoVehicleOnGround(tile).Succeeded();
}

/** Whether @p i can stand on layout @p site from @p tile on: the layout covers its @p own tiles, and the rest is free. */
static bool CanGrowAt(const Industry *i, std::span<const TileIndex> own, TileIndex tile, size_t site)
{
	const IndustryTileLayout &layout = GetIndustrySpec(i->type)->layouts[site];
	const int height = GetTileMaxZ(own.front());
	size_t covered = 0;
	for (const IndustryTileLayoutTile &it : layout) {
		const TileIndex cur_tile = TileAddWrap(tile, it.ti.x, it.ti.y);
		if (cur_tile == INVALID_TILE) return false;
		if (i->TileBelongsToIndustry(cur_tile)) {
			covered++;
		} else if (!IsGrowthLand(cur_tile, height)) {
			return false;
		}
	}
	return covered == own.size() && CheckIndustryRing(tile, layout, i->type, false, i).Succeeded();
}

/** The tiles @p i could grow from onto layout @p site, where the layout covers its own tiles and nothing is in the way. */
std::vector<TileIndex> IndustryGrowthPlaces(const Industry *i, size_t site)
{
	std::vector<TileIndex> own;
	for (const TileIndex tile : i->location) {
		if (i->TileBelongsToIndustry(tile)) own.push_back(tile);
	}
	int deep = 0;
	int wide = 0;
	for (const IndustryTileLayoutTile &it : GetIndustrySpec(i->type)->layouts[site]) {
		deep = std::max<int>(deep, it.ti.x);
		wide = std::max<int>(wide, it.ti.y);
	}
	std::vector<TileIndex> places;
	for (int y = i->location.h - 1 - wide; y <= 0; y++) {
		for (int x = i->location.w - 1 - deep; x <= 0; x++) {
			const TileIndex tile = TileAddWrap(i->location.tile, x, y);
			if (tile != INVALID_TILE && CanGrowAt(i, own, tile, site)) places.push_back(tile);
		}
	}
	return places;
}

/** Whether @p i has no bigger site to grow to, or land for one now. */
bool HasGrowthRoom(const Industry *i)
{
	const IndustryRole role = IndustryRoleOf(i->type);
	if (role != IndustryRole::Maker && role != IndustryRole::Factory) return true;
	const size_t site = IndustrySite(i);
	return site >= INDUSTRY_SITE_GIANT || !IndustryGrowthPlaces(i, site + 1).empty();
}

/** Moves @p i, a factory or maker that outgrew its site, onto the next bigger one over its own tiles when the land round it allows. Returns whether it did. */
bool GrowIndustrySite(Industry *i)
{
	const IndustryRole role = IndustryRoleOf(i->type);
	if ((role != IndustryRole::Maker && role != IndustryRole::Factory) || i->prod_level == PRODLEVEL_CLOSURE) return false;
	const size_t site = IndustrySite(i);
	if (site >= INDUSTRY_SITE_GIANT || IndustryShare(i) < IndustryGrowthShare(i->type, site)) return false;
	const std::vector<TileIndex> places = IndustryGrowthPlaces(i, site + 1);
	if (places.empty()) return false;

	const StationList stations_before = i->stations_near;
	i->RemoveFromLocationCache();
	i->selected_layout = static_cast<uint8_t>(site + 2);
	PlantIndustrySite(i, places[RandomRange(static_cast<uint32_t>(places.size()))], site + 1, true);
	PopulateStationsNearby(i);
	for (Station *st : i->stations_near) {
		if (!stations_before.contains(st)) SettleStopTrades(st, {i->index}, IndustryID::Invalid());
	}
	for (const TileIndex tile : i->location) MarkTileDirtyByTile(tile);
	SetWindowDirty(WindowClass::IndustryView, i->index);
	return true;
}
