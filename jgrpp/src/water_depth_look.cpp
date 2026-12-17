/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file water_depth_look.cpp Depth shading and tidal flats on the map (docs/water-depth-code.md Look). */

#include "stdafx.h"
#include "water_depth_look.h"
#include "water_depth.h"
#include "water_map.h"
#include "map_func.h"
#include "settings_type.h"
#include "console_func.h"
#include "gfx_func.h"
#include "palette_func.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "debug.h"
#include "blitter/factory.hpp"
#include "table/sprites.h"

#include <chrono>
#include <cmath>

#include "safeguards.h"

bool _water_shade_off = false; ///< Draws water plain, for the bench's comparison.

static uint _water_shade_bench_redraws = 0;

/** The depth of tile (@p x, @p y) when it is water inside the map, added to @p sum and counted. */
static void AddKnownDepth(int x, int y, uint &sum, uint &count)
{
	if (x < 0 || y < 0 || static_cast<uint>(x) >= Map::SizeX() || static_cast<uint>(y) >= Map::SizeY()) return;
	const TileIndex tile = TileXY(x, y);
	if (!HasTileWaterGround(tile)) return;
	sum += GetWaterDepth(tile);
	count++;
}

/** The depth at the corner shared by tiles (@p cx - 1 .. @p cx, @p cy - 1 .. @p cy): their water's mean, or the ring round them when all four are dry. */
static uint8_t CornerDepth(int cx, int cy)
{
	uint sum = 0;
	uint count = 0;
	for (int y = cy - 1; y <= cy; y++) {
		for (int x = cx - 1; x <= cx; x++) AddKnownDepth(x, y, sum, count);
	}
	if (count == 0) {
		for (int y = cy - 2; y <= cy + 1; y++) {
			for (int x = cx - 2; x <= cx + 1; x++) {
				if (x >= cx - 1 && x <= cx && y >= cy - 1 && y <= cy) continue;
				AddKnownDepth(x, y, sum, count);
			}
		}
	}
	/* A pond of shore tiles alone has no water ground to read. */
	if (count == 0) return WATER_DEPTH_FLOODED;
	return static_cast<uint8_t>((sum + count / 2) / count);
}

/**
 * The depths at the corners of tile (@p x, @p y), from the tile's own neighbourhood only, so two tiles that share a corner
 * agree on it and the shading has no join. A corner touching land takes the mean of its water tiles alone.
 */
WaterCorners GetWaterCorners(int x, int y)
{
	/* Past the map's edge each corner takes the edge's, so the infinite water carries the coast's shade straight out. */
	const int x_low = Clamp(x, 0, static_cast<int>(Map::SizeX()));
	const int x_high = Clamp(x + 1, 0, static_cast<int>(Map::SizeX()));
	const int y_low = Clamp(y, 0, static_cast<int>(Map::SizeY()));
	const int y_high = Clamp(y + 1, 0, static_cast<int>(Map::SizeY()));
	WaterCorners corners;
	corners.depth[0] = CornerDepth(x_low, y_low);
	corners.depth[1] = CornerDepth(x_low, y_high);
	corners.depth[2] = CornerDepth(x_high, y_high);
	corners.depth[3] = CornerDepth(x_high, y_low);
	return corners;
}

/** Redraws the tiles whose corners read @p tile, once water there appears, goes or changes depth. */
void MarkWaterCornersDirty(TileIndex tile)
{
	const int x = TileX(tile);
	const int y = TileY(tile);
	const bool by_edge = x <= 1 || y <= 1 || x >= static_cast<int>(Map::MaxX()) - 1 || y >= static_cast<int>(Map::MaxY()) - 1;
	/* The infinite water past the edge reads the edge tiles' corners and has no tile index to mark. */
	if (by_edge && _settings_game.construction.map_edge_mode == MapEdgeMode::InfiniteWater) {
		MarkWholeScreenDirty();
		return;
	}
	for (int ty = std::max(y - 2, 0); ty <= std::min<int>(y + 2, Map::MaxY()); ty++) {
		for (int tx = std::max(x - 2, 0); tx <= std::min<int>(x + 2, Map::MaxX()); tx++) {
			MarkTileDirtyByTile(TileXY(tx, ty));
		}
	}
}

/** Brightness by depth in quarter decimetres: 166 over 1.5 m down to 104 at 22 m on a log scale, 128 being neutral. */
const std::array<uint8_t, WATER_SHADE_LEVELS> &WaterShadeBrightnessTable()
{
	static const std::array<uint8_t, WATER_SHADE_LEVELS> table = [] {
		std::array<uint8_t, WATER_SHADE_LEVELS> levels{};
		const double low = std::log(1.5);
		const double high = std::log(22.0);
		for (uint q = 0; q < WATER_SHADE_LEVELS; q++) {
			const double metres = std::max(q / 40.0, 0.5);
			const double t = std::clamp((std::log(metres) - low) / (high - low), 0.0, 1.0);
			levels[q] = static_cast<uint8_t>(std::lround(166.0 - (166.0 - 104.0) * t));
		}
		return levels;
	}();
	return table;
}

/** Which corners show sand, bit 1 north, 2 east, 4 south and 8 west, as the flats sprites are ordered. */
uint WaterSandMask(const WaterCorners &corners)
{
	uint mask = 0;
	for (uint corner = 0; corner < corners.depth.size(); corner++) {
		if (corners.depth[corner] < WATER_SAND_DEPTH) mask |= 1u << corner;
	}
	return mask;
}

/**
 * The flats' sand sprite of tile (@p x, @p y), or 0 when no corner shows sand. The variant follows variant_of() in
 * tools/water/flats_art.py, since each variant is a window on one repeating pattern and only that pick joins up.
 */
SpriteID WaterFlatsSprite(int x, int y, const WaterCorners &corners)
{
	const uint mask = WaterSandMask(corners);
	if (mask == 0) return 0;
	if (x < 0 || y < 0 || static_cast<uint>(x) >= Map::SizeX() || static_cast<uint>(y) >= Map::SizeY()) return 0;
	const uint along = static_cast<uint>(x + y) & 3;
	const uint across = static_cast<uint>(x - y) & 3;
	const uint variant = along * 2 + (across >> 1);
	return SPR_WATER_FLATS_BASE + (mask - 1) * 8 + variant;
}

void QueueWaterShadeBench(uint redraws)
{
	_water_shade_bench_redraws = redraws;
}

/** Times whole-screen redraws and a palette animation step with the depth shading and without, once the console is closed. */
void RunPendingWaterShadeBench()
{
	if (_water_shade_bench_redraws == 0 || FindWindowById(WindowClass::Console, 0) != nullptr) return;
	const uint redraws = std::exchange(_water_shade_bench_redraws, 0);
	using Spent = std::chrono::duration<double, std::milli>;
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	const bool animates = blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::Blitter;
	Palette palette = _cur_palette;
	palette.first_dirty = PALETTE_ANIM_START;
	palette.count_dirty = PALETTE_ANIM_SIZE;
	auto time_redraw = [&](bool off, double &animate_ms) {
		_water_shade_off = off;
		const auto began = std::chrono::steady_clock::now();
		RedrawScreenRect(0, 0, _screen.width, _screen.height);
		ViewportDoDrawProcessAllPending();
		const auto drawn = std::chrono::steady_clock::now();
		if (animates) blitter->PaletteAnimate(palette);
		animate_ms += Spent(std::chrono::steady_clock::now() - drawn).count();
		_water_shade_off = false;
		return Spent(drawn - began).count();
	};
	/* Alternate the two so cache warmth and machine load fall on both alike. */
	double shaded_ms = 0;
	double plain_ms = 0;
	double shaded_animate_ms = 0;
	double plain_animate_ms = 0;
	for (uint i = 0; i < redraws; i++) {
		shaded_ms += time_redraw(false, shaded_animate_ms);
		plain_ms += time_redraw(true, plain_animate_ms);
	}
	const std::string line = fmt::format("depth bench: {} redraws of {}x{} at zoom {} on {}, draw shaded {:.3f} ms, plain {:.3f} ms, palette animation shaded {:.3f} ms, plain {:.3f} ms",
			redraws, _screen.width, _screen.height, to_underlying(GetMainWindow()->viewport->zoom), blitter->GetName(), shaded_ms / redraws, plain_ms / redraws, shaded_animate_ms / redraws, plain_animate_ms / redraws);
	IConsolePrint(CC_INFO, line);
	/* Also on stderr, since a test kills the game before the console's script file flushes. */
	Debug(misc, 0, "{}", line);
	MarkWholeScreenDirty();
}
