/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file depth_view.cpp The depth view's chart look of water tiles (DESIGN.md Water depth). */

#include "stdafx.h"
#include "depth_view.h"
#include "gfx_func.h"
#include "map_func.h"
#include "slope_func.h"
#include "tile_cmd.h"
#include "tile_map.h"
#include "viewport_func.h"
#include "water_depth.h"
#include "water_map.h"
#include "zoom_type.h"

#include "table/sprites.h"

#include "safeguards.h"

bool _depth_view = false; ///< Whether water draws as the depth chart, kept by UpdateDepthView.

DepthBand GetDepthBand(uint8_t decimetres)
{
	if (decimetres < 30) return DepthBand::Flats;
	if (decimetres < WATER_DEPTH_MEDIUM) return DepthBand::Shallow;
	if (decimetres < WATER_DEPTH_DEEP) return DepthBand::Medium;
	return DepthBand::Deep;
}

/** Turn the depth view on or off when the tool in hand changes. Redraw the map only if the state changed. */
void UpdateDepthView()
{
	const bool wanted = DepthViewWanted();
	if (wanted == _depth_view) return;
	_depth_view = wanted;
	MarkWholeScreenDirty();
}

PaletteID DepthBandPalette(DepthBand band)
{
	return PALETTE_DEPTH_BANDS + to_underlying(band);
}

/** Tile spacing of soundings in each direction at a zoom level, 0 for none. */
static uint SoundingSpacing(ZoomLevel zoom)
{
	switch (zoom) {
		case ZoomLevel::In4x:
		case ZoomLevel::In2x:
		case ZoomLevel::Normal: return 3;
		case ZoomLevel::Out2x: return 6;
		case ZoomLevel::Out4x: return 12;
		default: return 0;
	}
}

/** Draw a sounding on open flat water, as a figure is cut to sit on a flat tile's middle. */
static void DrawSounding(const TileInfo *ti, uint8_t decimetres, DepthBand band)
{
	const TileIndex tile = ti->tile;
	if (ti->tileh != SLOPE_FLAT || !IsTileType(tile, TileType::Water) || GetWaterTileType(tile) != WaterTileType::Clear) return;
	const uint spacing = SoundingSpacing(ViewportDrawZoom());
	if (spacing == 0 || TileX(tile) % spacing != 0 || TileY(tile) % spacing != 0) return;
	const uint ink = band >= DepthBand::Medium ? DEPTH_SOUNDING_COUNT : 0;
	DrawGroundSprite(SPR_DEPTH_SOUNDINGS + ink + std::min<uint>(decimetres / 10, DEPTH_SOUNDING_COUNT - 1), PAL_NONE);
}

/** The base set's water sprite for a water ground slope, flat or a river's slope. */
static SpriteID WaterGroundSprite(Slope tileh)
{
	switch (tileh) {
		case SLOPE_NW: return SPR_WATER_SLOPE_Y_DOWN;
		case SLOPE_SW: return SPR_WATER_SLOPE_X_UP;
		case SLOPE_SE: return SPR_WATER_SLOPE_Y_UP;
		case SLOPE_NE: return SPR_WATER_SLOPE_X_DOWN;
		default: return SPR_FLAT_WATER_TILE;
	}
}

/** Draw a tile with water ground in its band's chart colour, a dark line on each side toward a deeper band, and a sounding every few tiles. */
void DrawDepthViewWater(const TileInfo *ti)
{
	const uint8_t decimetres = GetWaterDepth(ti->tile);
	const DepthBand band = GetDepthBand(decimetres);
	DrawGroundSprite(WaterGroundSprite(ti->tileh), DepthBandPalette(band));

	const uint slope_offset = SlopeToSpriteOffset(RemoveHalftileSlope(ti->tileh));
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndex neighbour = AddTileIndexDiffCWrap(ti->tile, TileIndexDiffCByDiagDir(dir));
		if (neighbour == INVALID_TILE || !HasTileWaterGround(neighbour)) continue;
		if (GetDepthBand(GetWaterDepth(neighbour)) <= band) continue;
		DrawGroundSprite(SPR_COVERAGE_EDGES + slope_offset * to_underlying(DiagDirection::End) + to_underlying(dir), PALETTE_DEPTH_EDGE);
	}

	DrawSounding(ti, decimetres, band);
}

/** The band palette for water on a tile with no depth of its own, as on a shore: the shallowest water beside it. */
PaletteID DepthViewShorePalette(TileIndex tile)
{
	DepthBand band = DepthBand::End;
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndex neighbour = AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(dir));
		if (neighbour == INVALID_TILE || !HasTileWaterGround(neighbour)) continue;
		band = std::min(band, GetDepthBand(GetWaterDepth(neighbour)));
	}
	if (band == DepthBand::End) band = DepthBand::Flats;
	return DepthBandPalette(band);
}

void DrawDepthViewShore(SpriteID shore)
{
	DrawGroundSprite(shore, DepthViewShorePalette(ViewportDrawTile().tile));
}
