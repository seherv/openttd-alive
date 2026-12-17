/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file depth_view.h The depth view (DESIGN.md Water depth): water drawn as a chart of depth bands with soundings while
 * a water building tool is open. It only draws, so it never touches game state.
 */

#ifndef DEPTH_VIEW_H
#define DEPTH_VIEW_H

#include "gfx_type.h"
#include "tile_type.h"

struct TileInfo;

/** Depth bands as the game shows them, by the shallowest depth in decimetres each starts at. */
enum class DepthBand : uint8_t {
	Flats,   ///< Under 3 m.
	Shallow, ///< 3 to 7 m.
	Medium,  ///< 7 to 12 m.
	Deep,    ///< 12 m and more.
	End,
};

/** The smallmap colour of each band, the palette entries closest to the chart colours. */
static constexpr PixelColour DEPTH_BAND_COLOURS[] = {PixelColour{39}, PixelColour{212}, PixelColour{204}, PixelColour{201}};

DepthBand GetDepthBand(uint8_t decimetres);

extern bool _depth_view;

bool DepthViewWanted();
void UpdateDepthView();
void DrawDepthViewWater(const TileInfo *ti);
void DrawDepthViewShore(SpriteID shore);
PaletteID DepthBandPalette(DepthBand band);
PaletteID DepthViewShorePalette(TileIndex tile);

#endif /* DEPTH_VIEW_H */
