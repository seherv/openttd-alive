/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file depot_look.cpp Base set depots cut narrower, with the fuel tank beside them (docs/ui/depot-window.md On the map). Drawing only, never saved. */

#include "stdafx.h"
#include "depot_look.h"
#include "bridge_map.h"
#include "company_func.h"
#include "core/enum_type.hpp"
#include "landscape.h"
#include "sprite.h"
#include "spritecache.h"
#include "spriteloader/sprite_file_type.hpp"
#include "tile_cmd.h"
#include "tile_map.h"
#include "transparency.h"
#include "viewport_func.h"
#include "zoom_func.h"
#include "peeps/peep.h"

#include "table/sprites.h"

#include <array>
#include <string_view>

#include "safeguards.h"

/** Where the tank stands on a depot tile, and the box it sorts in. */
struct DepotTankPlace {
	Axis axis; ///< The way the tank lies.
	SpriteBounds bounds; ///< The sorting box, with the offset to the tank footprint's north corner, where depot_art.py anchors its sprite.
};

/** A depot wall drawn in its owner's colour, in a box of the stock layout's size. */
static constexpr DrawTileSeqStruct Wall(SpriteID sprite, int8_t x, int8_t y, uint8_t extent_x, uint8_t extent_y, uint8_t height)
{
	return DrawTileSeqStruct(x, y, 0, extent_x, extent_y, height, {sprite | (1U << PALETTE_MODIFIER_COLOUR), PAL_NONE});
}

/** The rail depot's concrete pad, drawn on the ground before the walls, solid when buildings are see-through. */
static constexpr DrawTileSeqStruct Pad(Axis axis)
{
	return DrawTileSeqStruct(0, 0, static_cast<int8_t>(0x80), 0, 0, 0, {(SPR_DEPOT_RAIL_PAD + to_underlying(axis)) | (1U << SPRITE_MODIFIER_OPAQUE), PAL_NONE});
}

static constexpr uint8_t ROAD_DEPOT_HEIGHT = 20;
static constexpr uint8_t RAIL_DEPOT_HEIGHT = 23;

/*
 * The stock layouts of road_land.h and track_land.h with the near wall moved in to 12, and on road and rail the far wall
 * seen through an open door moved in by one, as the Cut table of tools/depot_art/depot_narrow.py moves them.
 */
static constexpr DrawTileSeqStruct _road_narrow_NE[] = {
	Wall(SPR_DEPOT_NARROW_ROAD + 0, 0, 12, 16, 1, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _road_narrow_SE[] = {
	Wall(SPR_ROAD_DEPOT + 0, 1, 0, 1, 16, ROAD_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_ROAD + 1, 12, 0, 1, 16, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _road_narrow_SW[] = {
	Wall(SPR_ROAD_DEPOT + 2, 0, 1, 16, 1, ROAD_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_ROAD + 2, 0, 12, 16, 1, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _road_narrow_NW[] = {
	Wall(SPR_DEPOT_NARROW_ROAD + 3, 12, 0, 1, 16, ROAD_DEPOT_HEIGHT),
};

static constexpr DrawTileSeqStruct _tram_narrow_NE[] = {
	Wall(SPR_DEPOT_NARROW_TRAM + 0, 0, 12, 16, 1, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _tram_narrow_SE[] = {
	Wall(SPR_TRAMWAY_DEPOT_NO_TRACK + 0, 0, 0, 1, 16, ROAD_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_TRAM + 1, 12, 0, 1, 16, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _tram_narrow_SW[] = {
	Wall(SPR_TRAMWAY_DEPOT_NO_TRACK + 2, 0, 0, 16, 1, ROAD_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_TRAM + 2, 0, 12, 16, 1, ROAD_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _tram_narrow_NW[] = {
	Wall(SPR_DEPOT_NARROW_TRAM + 3, 12, 0, 1, 16, ROAD_DEPOT_HEIGHT),
};

static constexpr DrawTileSeqStruct _rail_narrow_NE[] = {
	Pad(Axis::X),
	Wall(SPR_DEPOT_NARROW_RAIL + 0, 2, 12, 13, 1, RAIL_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _rail_narrow_SE[] = {
	Pad(Axis::Y),
	Wall(SPR_RAIL_DEPOT_SE_1, 3, 2, 1, 13, RAIL_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_RAIL + 1, 12, 2, 1, 13, RAIL_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _rail_narrow_SW[] = {
	Pad(Axis::X),
	Wall(SPR_RAIL_DEPOT_SW_1, 2, 3, 13, 1, RAIL_DEPOT_HEIGHT),
	Wall(SPR_DEPOT_NARROW_RAIL + 2, 2, 12, 13, 1, RAIL_DEPOT_HEIGHT),
};
static constexpr DrawTileSeqStruct _rail_narrow_NW[] = {
	Pad(Axis::Y),
	Wall(SPR_DEPOT_NARROW_RAIL + 3, 12, 2, 1, 13, RAIL_DEPOT_HEIGHT),
};

static const std::array<DiagDirectionIndexArray<DrawTileSpriteSpan>, 3> _narrow_depots{{
	{{{
		{{0xA4A, PAL_NONE}, _road_narrow_NE},
		{{0xA4A, PAL_NONE}, _road_narrow_SE},
		{{0xA4A, PAL_NONE}, _road_narrow_SW},
		{{0xA4A, PAL_NONE}, _road_narrow_NW},
	}}},
	{{{
		{{SPR_FLAT_GRASS_TILE, PAL_NONE}, _rail_narrow_NE},
		{{SPR_RAIL_TRACK_Y, PAL_NONE}, _rail_narrow_SE},
		{{SPR_RAIL_TRACK_X, PAL_NONE}, _rail_narrow_SW},
		{{SPR_FLAT_GRASS_TILE, PAL_NONE}, _rail_narrow_NW},
	}}},
	{{{
		{{0xA4A, PAL_NONE}, _tram_narrow_NE},
		{{0xA4A, PAL_NONE}, _tram_narrow_SE},
		{{0xA4A, PAL_NONE}, _tram_narrow_SW},
		{{0xA4A, PAL_NONE}, _tram_narrow_NW},
	}}},
}};

/** A tank lying along @p axis with its footprint's north corner at @p x, @p y on the ground. */
static constexpr DepotTankPlace OnPad(Axis axis, int8_t x, int8_t y)
{
	const Coord3D<uint8_t> extent = axis == Axis::X ? Coord3D<uint8_t>{7, 3, 8} : Coord3D<uint8_t>{3, 7, 8};
	return {axis, SpriteBounds({x, y, 0}, extent, {0, 0, 0})};
}

/** The tank on the pad of each narrowed depot, in the back half away from the door, matching TANK_PLACES of depot_narrow.py. */
static constexpr std::array<DiagDirectionIndexArray<DepotTankPlace>, 3> _pad_tanks{{
	{{{OnPad(Axis::X, 8, 13), OnPad(Axis::Y, 13, 1), OnPad(Axis::X, 1, 13), OnPad(Axis::Y, 13, 8)}}},
	{{{OnPad(Axis::X, 8, 13), OnPad(Axis::Y, 13, 2), OnPad(Axis::X, 2, 13), OnPad(Axis::Y, 13, 8)}}},
	{{{OnPad(Axis::X, 8, 13), OnPad(Axis::Y, 13, 1), OnPad(Axis::X, 1, 13), OnPad(Axis::Y, 13, 8)}}},
}};

/** Height of a ship depot's roof, which its walls' boxes reach. */
static constexpr int8_t SHIP_DEPOT_ROOF = 20;

/**
 * The tank on the roof of a ship depot's south tile, by the depot's Axis, lying along it near the building's middle. The
 * south tile's walls draw the whole roof and sort after anything on the north tile, so the tank stands on the south one.
 * Its box starts on the roof, above those walls, and sits two units under the sprite's anchor, where the roof's top shows.
 */
static constexpr std::array<DepotTankPlace, to_underlying(Axis::End)> _ship_depot_tanks = {{
	{Axis::X, SpriteBounds({1, 5, SHIP_DEPOT_ROOF}, {7, 3, 8}, {0, 0, 2})},
	{Axis::Y, SpriteBounds({5, 1, SHIP_DEPOT_ROOF}, {3, 7, 8}, {0, 0, 2})},
}};

/** Whether the stock sprites each narrowed depot was cut from are the ones loaded, by DepotLook. */
static std::array<bool, 3> _narrow_depot_art{};
/** Whether the stock ship depot sprites are loaded, since the tank's place was measured on their roof. */
static bool _ship_depot_art = false;

/** Whether every sprite from @p first on for @p count still comes from OpenGFX file @p file, not a climate's file, a NewGRF or another base set. */
static bool IsOpenGfxArt(SpriteID first, uint count, std::string_view file)
{
	for (SpriteID sprite = first; sprite != first + count; sprite++) {
		const SpriteFile *origin = GetOriginFile(sprite);
		if (origin == nullptr || origin->GetSimplifiedFilename() != file) return false;
	}
	return true;
}

/** Check which stock depots the narrowed art and the tanks still match, after the base set and NewGRFs load. */
void UpdateNarrowDepotLooks()
{
	_narrow_depot_art[to_underlying(DepotLook::Road)] = IsOpenGfxArt(SPR_ROAD_DEPOT, 6, "ogfx1_base");
	_narrow_depot_art[to_underlying(DepotLook::Rail)] = IsOpenGfxArt(SPR_RAIL_DEPOT_SE_1, 6, "ogfx1_base");
	_narrow_depot_art[to_underlying(DepotLook::Tram)] = IsOpenGfxArt(SPR_TRAMWAY_DEPOT_NO_TRACK, 6, "ogfxe_extra");
	_ship_depot_art = IsOpenGfxArt(SPR_SHIP_DEPOT_SE_FRONT, 6, "ogfx1_base");
}

/** Whether the depot building @p look draws narrowed, since its stock sprites are the ones the art was cut from. */
bool HasNarrowDepotArt(DepotLook look)
{
	return _narrow_depot_art[to_underlying(look)];
}

/**
 * The layout of a base set depot cut narrower, with stock grounds. Its sprites are absolute, so it draws at relocation 0.
 * @param look The depot building.
 * @param dir The way its door faces.
 * @return The layout.
 */
const DrawTileSprites &GetNarrowDepotLayout(DepotLook look, DiagDirection dir)
{
	return _narrow_depots[to_underlying(look)][dir];
}

/** The tank in its owner's colour while it holds fuel, else grey, or white for a grey company. */
static PaletteID TankPalette(TileIndex tile)
{
	const Colours colour = _company_colours[GetTileOwner(tile)];
	if (DoesPeepDepotTankHoldFuel(tile)) return GetColourPalette(colour);
	return GetColourPalette(colour == Colours::Grey ? Colours::White : Colours::Grey);
}

static void DrawTank(const TileInfo *ti, const DepotTankPlace &place)
{
	if (IsInvisibilitySet(TransparencyOption::Buildings)) return;
	const SpriteID tank = (SPR_DEPOT_FUEL_TANK + to_underlying(place.axis)) | (1U << PALETTE_MODIFIER_COLOUR);
	AddSortableSpriteToDraw(tank, TankPalette(ti->tile), *ti, place.bounds, IsTransparencySet(TransparencyOption::Buildings));
}

/**
 * Draw the fuel tank on the pad of a narrowed depot, after the depot's layout.
 * @param ti The depot tile.
 * @param look The depot building.
 * @param dir The way its door faces.
 */
void DrawDepotFuelTank(const TileInfo *ti, DepotLook look, DiagDirection dir)
{
	DrawTank(ti, _pad_tanks[to_underlying(look)][dir]);
}

/**
 * Draw the fuel tank of a narrowed depot in a build window's picture, where it shows as a depot in use.
 * @param x The picture's tile north corner, as DrawCommonTileSeqInGUI takes it.
 * @param y The same.
 * @param look The depot building.
 * @param dir The way its door faces.
 * @param palette The company palette the depot draws in.
 */
void DrawDepotFuelTankInGUI(int x, int y, DepotLook look, DiagDirection dir, PaletteID palette)
{
	const DepotTankPlace &place = _pad_tanks[to_underlying(look)][dir];
	const SpriteBounds &bounds = place.bounds;
	const Point anchor = RemapCoords(bounds.origin.x + bounds.offset.x, bounds.origin.y + bounds.offset.y, bounds.origin.z + bounds.offset.z);
	const SpriteID tank = (SPR_DEPOT_FUEL_TANK + to_underlying(place.axis)) | (1U << PALETTE_MODIFIER_COLOUR);
	DrawSprite(tank, palette, x + UnScaleGUI(anchor.x), y + UnScaleGUI(anchor.y));
}

/**
 * Draw the fuel tank on the roof of a ship depot's south tile, after the depot's own layout.
 * @param ti The ship depot's south tile.
 * @param axis The depot's Axis.
 */
void DrawShipDepotFuelTank(const TileInfo *ti, Axis axis)
{
	if (!_ship_depot_art) return;
	/* A bridge can span the depot just over its roof, where the tank would poke through the deck. */
	if (IsBridgeAbove(ti->tile)) return;
	DrawTank(ti, _ship_depot_tanks[to_underlying(axis)]);
}
