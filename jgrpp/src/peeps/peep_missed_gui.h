/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_missed_gui.h The missed rides layer: where the trips the Problems window lists were missed, marked on the map (REDESIGN.md Where rides are missed). */

#ifndef PEEPS_PEEP_MISSED_GUI_H
#define PEEPS_PEEP_MISSED_GUI_H

#include "peep.h"
#include "../core/geometry_type.hpp"
#include "../gfx_type.h"
#include "../station_type.h"
#include "../tile_type.h"
#include "../zoom_type.h"

#include <array>
#include <optional>
#include <span>
#include <vector>

struct Viewport;
struct Window;
enum class TooltipCloseCondition : uint8_t;

/** An arc from stop to stop, or a diamond at one place, in world pixels before zoom. */
struct MissedLayerMark {
	Point from;          ///< An arc's start or the one place.
	Point to;            ///< An arc's end, else #from.
	Rect bounds;         ///< World box the mark draws in, before its edge.
	PixelColour colour;
	uint8_t weight;      ///< 0 to 2, by the rides it stands for.
	StationID from_stop; ///< The stop an arc starts at, if it starts at one.
	StationID to_stop;   ///< The stop an arc ends at, if it ends at one.
	uint32_t index;      ///< Its miss in the list drawn, for the tooltip.
};

/** A block that wants a stop, tinted by the weight of all its misses of that colour. */
struct MissedLayerBlock {
	TileIndex north;
	PixelColour colour;
	uint8_t weight;
	Rect bounds; ///< World box of its tiles.
};

void SetMissedLayer(std::vector<PeepMissMark> misses);
std::span<const MissedLayerMark> MissedLayerArcs();
std::span<const MissedLayerMark> MissedLayerSpots();
std::span<const MissedLayerBlock> MissedLayerBlocks();
bool IsMissedLayerBlock(TileIndex tile, PixelColour colour);
void MissedArcShape(const MissedLayerMark &arc, ZoomLevel zoom, int grow, std::vector<Point> &shape);
std::array<Point, 4> MissedSpotShape(const MissedLayerMark &spot, ZoomLevel zoom);
StationID MissedLayerHoverStop();
bool IsMissedArcOfStop(const MissedLayerMark &arc, StationID stop);
void UpdateMissedLayerHover(const Window *w, Point pt);
void ForceMissedLayerHover(std::optional<StationID> stop);
bool ShowMissedLayerTooltip(Window *w, const Viewport *vp, Point pt, TooltipCloseCondition close_cond);

#endif /* PEEPS_PEEP_MISSED_GUI_H */
