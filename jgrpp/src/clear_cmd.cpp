/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file clear_cmd.cpp Commands related to clear tiles. */

#include "stdafx.h"
#include "clear_map.h"
#include "command_func.h"
#include "landscape.h"
#include "road_func.h"
#include "landscape_cmd.h"
#include "genworld.h"
#include "viewport_func.h"
#include "core/random_func.hpp"
#include "newgrf_generic.h"
#include "newgrf_newlandscape.h"
#include "tile_cmd.h"
#include "tree_func.h"
#include "settings_type.h"

#include "table/strings.h"
#include "table/sprites.h"
#include "table/clear_land.h"

#include "safeguards.h"

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Clear(TileIndex tile, DoCommandFlags flags)
{
	static constexpr EnumIndexArray<Price, ClearGround, ClearGround::MaxSize> clear_price_table{
		Price::ClearGrass, // Base price for clearing grass.
		Price::ClearRough, // Base price for clearing rough land.
		Price::ClearRocks, // Base price for clearing rocks.
		Price::ClearRough, // Unused, fields are their own tile type.
		Price::ClearRough, // Unused.
		Price::ClearRough, // Base price for clearing desert.
		Price::ClearRough, // Unused.
		Price::ClearRough, // Unused.
	};
	CommandCost price(ExpensesType::Construction);

	ClearGround ground = GetClearGround(tile);
	uint8_t density = GetClearDensity(tile);
	if (IsSnowTile(tile)) {
		price.AddCost(_price[clear_price_table[ground]]);
		/* Add a little more for removing snow. */
		price.AddCost(std::abs(_price[Price::ClearRough] - _price[Price::ClearGrass]));
	} else if (ground != ClearGround::Grass || density != 0) {
		price.AddCost(_price[clear_price_table[ground]]);
	}

	if (flags.Test(DoCommandFlag::Execute)) DoClearSquare(tile);

	return price;
}

SpriteID GetSpriteIDForClearLand(const Slope slope, uint8_t density)
{
	return _clear_land_sprites_grass[density] + SlopeToSpriteOffset(slope);
}

void DrawClearLandTile(const TileInfo *ti, uint8_t density)
{
	DrawGroundSprite(GetSpriteIDForClearLand(ti->tileh, density), PAL_NONE);
}

SpriteID GetSpriteIDForRoughLand(const Slope slope, const uint rough_index)
{
	if (slope != SLOPE_FLAT) {
		return SPR_FLAT_ROUGH_LAND + SlopeToSpriteOffset(slope);
	} else {
		return _landscape_clear_sprites_rough[rough_index];
	}
}

/**
 * Draw a ClearGround::Rough tile.
 * @param ti The tile to draw.
 */
void DrawRoughLandTile(const TileInfo *ti)
{
	DrawGroundSprite(GetSpriteIDForRoughLand(ti->tileh, GB(TileHash(ti->x, ti->y), 4, 3)), PAL_NONE);
}

SpriteID GetSpriteIDForRocks(const Slope slope, const uint tile_hash)
{
	return ((HasGrfMiscBit(GrfMiscBit::SecondRockyTileSet) && (tile_hash & 1)) ? SPR_FLAT_ROCKY_LAND_2 : SPR_FLAT_ROCKY_LAND_1) + SlopeToSpriteOffset(slope);
}

inline SpriteID GetSpriteIDForRocksUsingOffset(const uint slope_to_sprite_offset, const uint x, const uint y)
{
	return ((HasGrfMiscBit(GrfMiscBit::SecondRockyTileSet) && (TileHash(x, y) & 1)) ? SPR_FLAT_ROCKY_LAND_2 : SPR_FLAT_ROCKY_LAND_1) + slope_to_sprite_offset;
}

bool DrawCustomSpriteIDForRocks(const TileInfo *ti, uint8_t slope_to_sprite_offset, bool require_snow_flag)
{
	for (const GRFFile *grf : _new_landscape_rocks_grfs) {
		if (require_snow_flag && !HasBit(grf->new_landscape_ctrl_flags, NLCF_ROCKS_DRAW_SNOWY_ENABLED)) continue;

		NewLandscapeResolverObject object(grf, ti, NEW_LANDSCAPE_ROCKS);

		const ResultSpriteGroup *group = object.Resolve<ResultSpriteGroup>();
		if (group != nullptr && group->num_sprites > slope_to_sprite_offset) {
			PaletteID pal = HasBit(grf->new_landscape_ctrl_flags, NLCF_ROCKS_RECOLOUR_ENABLED) ? GB(GetRegister(0x100), 0, 24) : PAL_NONE;
			DrawGroundSprite(group->sprite + slope_to_sprite_offset, pal);
			return true;
		}
	}

	return false;
}

SpriteID GetSpriteIDForFields(const Slope slope, const uint field_type)
{
	return _clear_land_sprites_farmland[field_type] + SlopeToSpriteOffset(slope);
}

inline SpriteID GetSpriteIDForSnowDesertUsingOffset(const uint slope_to_sprite_offset, const uint density)
{
	return _clear_land_sprites_snow_desert[density] + slope_to_sprite_offset;
}

SpriteID GetSpriteIDForSnowDesert(const Slope slope, const uint density)
{
	return _clear_land_sprites_snow_desert[density] + SlopeToSpriteOffset(slope);
}

/** @copydoc DrawTileProc */
static void DrawTile_Clear(TileInfo *ti, DrawTileProcParams params)
{
	ClearGround real_ground = GetClearGround(ti->tile);
	ClearGround ground = IsSnowTile(ti->tile) ? ClearGround::Snow : real_ground;

	switch (ground) {
		case ClearGround::Grass:
			if (!params.no_ground_tiles) DrawClearLandTile(ti, GetClearDensity(ti->tile));
			break;

		case ClearGround::Rough:
			if (!params.no_ground_tiles) DrawRoughLandTile(ti);
			break;

		case ClearGround::Rocks:
			if (!params.no_ground_tiles) {
				if (GetTropicZone(ti->tile) == TropicZone::Desert) {
					DrawGroundSprite(_clear_land_sprites_snow_desert[GetClearDensity(ti->tile)] + SlopeToSpriteOffset(ti->tileh), PAL_NONE);
					DrawGroundSprite(SPR_OVERLAY_ROCKS_BASE + SlopeToSpriteOffset(ti->tileh), PAL_NONE);
				} else {
					uint8_t slope_to_sprite_offset = SlopeToSpriteOffset(ti->tileh);
					if (DrawCustomSpriteIDForRocks(ti, slope_to_sprite_offset, false)) break;
					DrawGroundSprite(GetSpriteIDForRocksUsingOffset(slope_to_sprite_offset, ti->x, ti->y), PAL_NONE);
				}
			}
			break;

		case ClearGround::Snow:
			if (!params.no_ground_tiles) {
				uint8_t slope_to_sprite_offset = SlopeToSpriteOffset(ti->tileh);
				if (real_ground == ClearGround::Rocks && !_new_landscape_rocks_grfs.empty()) {
					if (DrawCustomSpriteIDForRocks(ti, slope_to_sprite_offset, true)) break;
				}
				uint8_t density = GetClearDensity(ti->tile);
				DrawGroundSprite(_clear_land_sprites_snow_desert[density] + slope_to_sprite_offset, PAL_NONE);
				if (real_ground == ClearGround::Rocks) {
					DrawGroundSprite(_clear_land_sprites_snowy_rocks[density] + slope_to_sprite_offset, PAL_NONE);
				}
			}
			break;

		case ClearGround::Desert:
			if (!params.no_ground_tiles) DrawGroundSprite(GetSpriteIDForSnowDesert(ti->tileh, GetClearDensity(ti->tile)), PAL_NONE);
			break;

		default:
			NOT_REACHED();
	}
	if (!params.no_ground_tiles) DrawAllRoadCasts(ti);

	if (unlikely(_tree_placer_preview_active) && ground != ClearGround::Rocks && !IsInvisibilitySet(TransparencyOption::Trees)) {
		auto it = _tree_placer_memory.find(ti->tile);
		if (it != _tree_placer_memory.end()) {
			extern void DrawClearTileSimulatedTreeTileOverlay(TileInfo *ti, bool secondary_ground, TreeType tree_type, uint8_t count);
			DrawClearTileSimulatedTreeTileOverlay(ti, ground == ClearGround::Snow || ground == ClearGround::Desert, it->second.tree_type, it->second.count);
		}
	}

	DrawBridgeMiddle(ti);
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Clear(TileIndex tile, uint x, uint y, [[maybe_unused]] bool ground_vehicle)
{
	auto [tileh, z] = GetTilePixelSlope(tile);

	return z + GetPartialPixelZ(x & 0xF, y & 0xF, tileh);
}


/**
 * Convert to or from snowy tiles.
 * @param tile The tile to consider.
 */
static void TileLoopClearAlps(TileIndex tile)
{
	int k;
	int h = (int)TileHeight(tile);
	if (h < GetSnowLine() - 1) {
		/* Fast path to avoid needing to check all 4 corners */
		k = -1;
	} else if (h >= GetSnowLine() + 4) {
		/* Fast path to avoid needing to check all 4 corners */
		k = 3;
	} else {
		k = GetTileZ(tile) - GetSnowLine() + 1;
	}

	if (!IsSnowTile(tile)) {
		/* Below the snow line, do nothing if no snow. */
		/* At or above the snow line, make snow tile if needed. */
		if (k >= 0) {
			/* Snow density is started at 0 so that it can gradually reach the required density. */
			MakeSnow(tile, 0);
			MarkTileDirtyByTile(tile);
		}
		return;
	}

	/* Update snow density. */
	uint current_density = GetClearDensity(tile);
	uint req_density = (k < 0) ? 0u : std::min<uint>(k, 3u);

	if (current_density == req_density) {
		/* Density at the required level. */
		if (k >= 0) return;
		ClearSnow(tile);
	} else {
		AddClearDensity(tile, current_density < req_density ? 1 : -1);
	}

	MarkTileDirtyByTile(tile);
}

/**
 * Tests if at least one surrounding tile is non-desert
 * @param tile tile to check
 * @return does this tile have at least one non-desert tile around?
 */
static inline bool NeighbourIsNormal(TileIndex tile)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		TileIndex t = tile + TileOffsByDiagDir(dir);
		if (!IsValidTile(t)) continue;
		if (GetTropicZone(t) != TropicZone::Desert) return true;
		if (HasTileWaterClass(t) && GetWaterClass(t) == WaterClass::Sea) return true;
	}
	return false;
}

static void TileLoopClearDesert(TileIndex tile)
{
	ClearGround ground = GetClearGround(tile);

	/* Current desert level - 0 if it is not desert */
	uint current = 0;
	if (ground == ClearGround::Desert || ground == ClearGround::Rocks) current = GetClearDensity(tile);

	/* Expected desert level - 0 if it shouldn't be desert */
	uint expected = 0;
	if (GetTropicZone(tile) == TropicZone::Desert) {
		expected = NeighbourIsNormal(tile) ? 1 : 3;
	}

	if (current == expected) return;

	if (ground == ClearGround::Rocks) {
		SetClearGroundDensity(tile, ClearGround::Rocks, expected);
	} else if (expected == 0) {
		SetClearGroundDensity(tile, ClearGround::Grass, 3);
	} else {
		/* Transition from clear to desert is not smooth (after clearing desert tile) */
		SetClearGroundDensity(tile, ClearGround::Desert, expected);
	}

	MarkTileDirtyByTile(tile);
}

/** @copydoc TileLoopProc */
static void TileLoop_Clear(TileIndex tile)
{
	AmbientSoundEffect(tile);

	switch (_settings_game.game_creation.landscape) {
		case LandscapeType::Tropic: TileLoopClearDesert(tile); break;
		case LandscapeType::Arctic: TileLoopClearAlps(tile);   break;
		default: break;
	}

	if (IsSnowTile(tile)) return;

	switch (GetClearGround(tile)) {
		case ClearGround::Grass:
			if (GetClearDensity(tile) == 3) return;

			if (_game_mode != GameMode::Editor) {
				if (GetClearCounter(tile) < 7) {
					AddClearCounter(tile, 1);
					return;
				} else {
					SetClearCounter(tile, 0);
					AddClearDensity(tile, 1);
				}
			} else {
				SetClearGroundDensity(tile, GB(Random(), 0, 8) > 21 ? ClearGround::Grass : ClearGround::Rough, 3);
			}
			break;

		default:
			return;
	}

	MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE_NON_VEG);
}

/**
 * Test if a tile may have rocks on.
 * @param tile The tile index.
 * @param allow_water Whether to consider plain water tiles.
 * @return true if the tile may have rocks.
 */
static bool TileMayHaveRocks(TileIndex tile, bool allow_water)
{
	if (!IsValidTile(tile)) return false;
	switch (GetTileType(tile)) {
		case TileType::Clear: return true;
		case TileType::Water: return IsCoast(tile) || (allow_water && (IsSea(tile) || IsRiver(tile)));
		default: return false;
	}
}

/**
 * Make a tile that may have rocks on have rocks on.
 * @param tile The tile index.
 */
static void TileMakeRocks(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::Clear:
			SetClearGroundDensity(tile, ClearGround::Rocks, 3);
			break;

		case TileType::Water:
			/* Rocks can jump over but not replace rivers. */
			if (IsRiver(tile)) return;
			SetWaterTileType(tile, IsCoast(tile) ? WaterTileType::CoastRocks : WaterTileType::ClearRocks);
			break;

		default:
			break;
	}
}

/**
 * Generate a cluster of rocks.
 * @param tile Initial tile.
 * @param count Number of rocks to attempt to place.
 */
void GenerateRocks(TileIndex tile, uint32_t count)
{
	if (!TileMayHaveRocks(tile, false)) return;

	for (;;) {
		TileMakeRocks(tile);
		MarkTileDirtyByTile(tile);

		TileIndex tile_new;
		do {
			if (--count == 0) return;
			tile_new = tile + TileOffsByDiagDir(RandomRange(DiagDirection::End));
		} while (!TileMayHaveRocks(tile_new, true));
		tile = tile_new;
	}
}

/**
 * Test if a tile may have rough ground on.
 * @param tile The tile index.
 * @return true if the tile may have rough ground.
 */
static bool TileMayHaveRough(TileIndex tile)
{
	return IsTileType(tile, TileType::Clear) && !IsClearGround(tile, ClearGround::Desert);
}

/**
 * Generate a cluster of rough ground.
 * @param tile Initial tile.
 * @param count Number of rough ground tiles to attempt to place.
 */
static void GenerateRough(TileIndex tile, uint32_t count)
{
	if (!TileMayHaveRough(tile)) return;

	for (;;) {
		SetClearGroundDensity(tile, ClearGround::Rough, 3);
		MarkTileDirtyByTile(tile);

		TileIndex tile_new;
		do {
			if (--count == 0) return;
			tile_new = tile + TileOffsByDiagDir(RandomRange(DiagDirection::End));
		} while (!TileMayHaveRough(tile_new));
		tile = tile_new;
	}
}

/**
 * Generate rough and rocky features on clear tiles.
 */
void GenerateClearTile()
{
	uint i = Map::ScaleBySize(GB(Random(), 0, 9) + 0x200);
	uint gi = Map::ScaleBySize(GB(Random(), 0, 7) + 0x80);

	SetGeneratingWorldProgress(GenWorldProgress::RoughAndRocks, gi + i);

	/* Add rough tiles. */
	do {
		uint32_t r = Random();
		IncreaseGeneratingWorldProgress(GenWorldProgress::RoughAndRocks);
		GenerateRough(RandomTileSeed(r), GB(r, 24, 3) + 1);
	} while (--i);

	/* Add rocky tiles. */
	i = gi;
	do {
		uint32_t r = Random();
		IncreaseGeneratingWorldProgress(GenWorldProgress::RoughAndRocks);
		TileIndex tile = RandomTileSeed(r);
		GenerateRocks(tile, GB(r, 24, 4) + _settings_game.game_creation.amount_of_rocks + ((int)TileHeight(tile) * _settings_game.game_creation.height_affects_rocks));
	} while (--i);
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Clear(TileIndex tile, TileDesc &td)
{
	/* Each pair holds a normal and a snowy ClearGround description. */
	static constexpr EnumIndexArray<std::pair<StringID, StringID>, ClearGround, ClearGround::MaxSize> clear_land_str{{{
		{STR_LAI_CLEAR_DESCRIPTION_GRASS,      STR_LAI_CLEAR_DESCRIPTION_SNOWY_GRASS}, // Description for grass.
		{STR_LAI_CLEAR_DESCRIPTION_ROUGH_LAND, STR_LAI_CLEAR_DESCRIPTION_SNOWY_ROUGH_LAND}, // Description for rough land.
		{STR_LAI_CLEAR_DESCRIPTION_ROCKS,      STR_LAI_CLEAR_DESCRIPTION_SNOWY_ROCKS}, // Description for rocks.
		{STR_EMPTY,                            STR_EMPTY}, // fields are their own tile type.
		{STR_EMPTY,                            STR_EMPTY}, // unused entry does not appear in the map.
		{STR_LAI_CLEAR_DESCRIPTION_DESERT,     STR_EMPTY}, // Description for desert.
		{STR_EMPTY,                            STR_EMPTY}, // unused entry does not appear in the map.
		{STR_EMPTY,                            STR_EMPTY}, // unused entry does not appear in the map.
	}}};

	if (!IsSnowTile(tile) && IsClearGround(tile, ClearGround::Grass) && GetClearDensity(tile) == 0) {
		td.str = STR_LAI_CLEAR_DESCRIPTION_BARE_LAND;
	} else {
		const auto &[name, snowy_name] = clear_land_str[GetClearGround(tile)];
		td.str = IsSnowTile(tile) ? snowy_name : name;
	}
	td.owner[0] = GetTileOwner(tile);
}

/** @copydoc TerraformTileProc */
static CommandCost TerraformTile_Clear(TileIndex tile, DoCommandFlags flags, int, Slope)
{
	return Command<Commands::LandscapeClear>::Do(flags, tile);
}

/** TileTypeProcs definitions for TileType::Clear tiles. */
extern const TileTypeProcs _tile_type_clear_procs = {
	.draw_tile_proc = DrawTile_Clear,
	.get_slope_pixel_z_proc = GetSlopePixelZ_Clear,
	.clear_tile_proc = ClearTile_Clear,
	.get_tile_desc_proc = GetTileDesc_Clear,
	.tile_loop_proc = TileLoop_Clear,
	.terraform_tile_proc = TerraformTile_Clear,
};
