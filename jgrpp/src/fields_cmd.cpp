/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fields_cmd.cpp Farm field tiles, a tile type of their own so builders looking for open land skip them (DESIGN.md Farm fields). */

#include "stdafx.h"
#include "fields_map.h"
#include "clear_map.h"
#include "clear_func.h"
#include "bridge.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "industry_fields.h"
#include "landscape.h"
#include "landscape_cmd.h"
#include "newgrf_generic.h"
#include "openttd.h"
#include "road_func.h"
#include "tile_cmd.h"
#include "viewport_func.h"

#include "table/strings.h"
#include "table/sprites.h"
#include "table/clear_land.h"

#include "safeguards.h"

/**
 * Clears a field. A living field goes only to the bulldozer or a land purchase, a growing town, a flood, a script or the editor, and takes with it the
 * fields its loss cuts off from the farm (DESIGN.md Farm fields).
 * @copydoc ClearTileProc
 */
static CommandCost ClearTile_Fields(TileIndex tile, DoCommandFlags flags)
{
	/* A company drag takes a farm's fields as one loss, with the first of them it clears. */
	if (const std::optional<CommandCost> drag = ClearDragField(tile, flags); drag.has_value()) return *drag;

	const CommandCost flat(ExpensesType::Construction, _price[Price::ClearFields]);
	const bool execute = flags.Test(DoCommandFlag::Execute);
	Industry *farm = GetLivingFarm(tile);
	if (farm == nullptr) {
		if (execute) DoClearSquare(tile);
		return flat;
	}

	const bool town = _current_company == OWNER_TOWN || flags.Test(DoCommandFlag::Town);
	const bool force = ClearForcesFields();
	if (town || force) {
		/* Works of several tiles take their fields before they clear them, so a town comes here only for one-tile works, such as a road. */
		if (!force && !TownMayTakeField(tile)) return CommandCost(STR_ERROR_FARM_FIELD_IN_THE_WAY);
		if (execute) {
			LoseFarmFields(farm, FarmFieldsLostWith(tile), true);
			DoClearSquare(tile);
		}
		return flat;
	}

	if (!Company::IsValidID(_current_company) || !flags.Test(DoCommandFlag::ClearFields)) return CommandCost(STR_ERROR_FARM_FIELD_IN_THE_WAY);
	const std::vector<TileIndex> lost = FarmFieldsLostWith(tile);
	if (execute) {
		LoseFarmFields(farm, lost, true);
		DoClearSquare(tile);
	}
	return CommandCost(ExpensesType::Construction, _price[Price::ClearIndustry] * static_cast<int64_t>(lost.size()));
}

/**
 * Draw the hedges round a field.
 * @param ti The tile to draw.
 */
static void DrawFieldFences(const TileInfo *ti)
{
	/* combine fences into one sprite object */
	StartSpriteCombine();

	SpriteBounds bounds{{}, {TILE_SIZE, TILE_SIZE, 4}, {}};

	bounds.extent.z += GetSlopeMaxPixelZ(ti->tileh);

	uint fence_nw = GetFence(ti->tile, DiagDirection::NW);
	if (fence_nw != 0) {
		bounds.offset.x = 0;
		bounds.offset.y = -static_cast<int>(TILE_SIZE);
		bounds.offset.z = GetSlopePixelZInCorner(ti->tileh, CORNER_W);
		SpriteID sprite = _clear_land_fence_sprites[fence_nw - 1] + _fence_mod_by_tileh_nw[ti->tileh];
		AddSortableSpriteToDraw(sprite, PAL_NONE, *ti, bounds, false);
	}

	uint fence_ne = GetFence(ti->tile, DiagDirection::NE);
	if (fence_ne != 0) {
		bounds.offset.x = -static_cast<int>(TILE_SIZE);
		bounds.offset.y = 0;
		bounds.offset.z = GetSlopePixelZInCorner(ti->tileh, CORNER_E);
		SpriteID sprite = _clear_land_fence_sprites[fence_ne - 1] + _fence_mod_by_tileh_ne[ti->tileh];
		AddSortableSpriteToDraw(sprite, PAL_NONE, *ti, bounds, false);
	}

	uint fence_sw = GetFence(ti->tile, DiagDirection::SW);
	uint fence_se = GetFence(ti->tile, DiagDirection::SE);

	if (fence_sw != 0 || fence_se != 0) {
		bounds.offset.x = 0;
		bounds.offset.y = 0;
		bounds.offset.z = GetSlopePixelZInCorner(ti->tileh, CORNER_S);

		if (fence_sw != 0) {
			SpriteID sprite = _clear_land_fence_sprites[fence_sw - 1] + _fence_mod_by_tileh_sw[ti->tileh];
			AddSortableSpriteToDraw(sprite, PAL_NONE, *ti, bounds, false);
		}

		if (fence_se != 0) {
			SpriteID sprite = _clear_land_fence_sprites[fence_se - 1] + _fence_mod_by_tileh_se[ti->tileh];
			AddSortableSpriteToDraw(sprite, PAL_NONE, *ti, bounds, false);
		}
	}
	EndSpriteCombine();
}

/** @copydoc DrawTileProc */
static void DrawTile_Fields(TileInfo *ti, DrawTileProcParams params)
{
	if (params.min_visible_height <= (4 * ZOOM_BASE)) {
		DrawGroundSprite(GetSpriteIDForFields(ti->tileh, GetFieldType(ti->tile)), PAL_NONE);
		/* A field draws its spills under its hedges. */
		DrawAllRoadCasts(ti);
		DrawFieldFences(ti);
	}

	DrawBridgeMiddle(ti);
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Fields(TileIndex tile, uint x, uint y, [[maybe_unused]] bool ground_vehicle)
{
	auto [tileh, z] = GetTilePixelSlope(tile);

	return z + GetPartialPixelZ(x & 0xF, y & 0xF, tileh);
}

/**
 * Put a hedge on each side of a field that no longer borders another field.
 * @param tile The field.
 */
static void UpdateFences(TileIndex tile)
{
	bool dirty = false;

	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		if (GetFence(tile, dir) != 0) continue;
		TileIndex neighbour = tile + TileOffsByDiagDir(dir);
		if (IsTileType(neighbour, TileType::Fields)) continue;
		SetFence(tile, dir, 3);
		dirty = true;
	}

	if (dirty) MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
}

/** @copydoc TileLoopProc */
static void TileLoop_Fields(TileIndex tile)
{
	AmbientSoundEffect(tile);
	UpdateFences(tile);

	if (_game_mode == GameMode::Editor) return;

	uint counter = GetFieldCounter(tile);
	if (counter < 7) {
		SetFieldCounter(tile, counter + 1);
		return;
	}
	SetFieldCounter(tile, 0);

	uint field_type = GetFieldType(tile);
	if (GetIndustryIndexOfField(tile) == IndustryID::Invalid() && field_type >= 7) {
		/* A field whose farm is gone goes back to grass once its crop is in. */
		MakeClear(tile, ClearGround::Grass, 2);
	} else {
		SetFieldType(tile, (field_type < 8) ? field_type + 1 : 0);
	}

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE_NON_VEG);
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Fields(TileIndex tile, TileDesc &td)
{
	td.str = STR_LAI_CLEAR_DESCRIPTION_FIELDS;
	td.owner[0] = GetTileOwner(tile);
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Fields(TileIndex tile, DoCommandFlags flags, int, Slope)
{
	if (IsLivingField(tile)) return CommandCost(STR_ERROR_FARM_FIELD_IN_THE_WAY);
	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

/** TileTypeProcs definitions for TileType::Fields tiles. */
extern const TileTypeProcs _tile_type_fields_procs = {
	.draw_tile_proc = DrawTile_Fields,
	.get_slope_pixel_z_proc = GetSlopePixelZ_Fields,
	.clear_tile_proc = ClearTile_Fields,
	.get_tile_desc_proc = GetTileDesc_Fields,
	.tile_loop_proc = TileLoop_Fields,
	.terraform_tile_proc = TerraformTile_Fields,
};
