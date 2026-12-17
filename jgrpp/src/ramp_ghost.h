/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ramp_ghost.h The ramps the ramp tool will build, from a drag or at a crossing's corners (docs/ui/ramp-tool.md). */

#ifndef RAMP_GHOST_H
#define RAMP_GHOST_H

#include "command_type.h"
#include "motorway_ramp.h"
#include "road_type.h"
#include "tile_type.h"

#include <optional>
#include <variant>

/** A drag of the ramp tool. */
struct RampDrag {
	TileIndex start = INVALID_TILE;
	TileIndex end = INVALID_TILE;
	RoadType roadtype = INVALID_ROADTYPE;
	bool keep_road = false; ///< Whether a road running past stays whole, so the ramp meets the motorway square on.

	bool operator==(const RampDrag &) const = default;
};

/** The ramp tool held over a road bridge that crosses a motorway. It names the corners and not the cursor, so a ghost stands while the cursor moves in one. */
struct RampHover {
	CornerRampsAsk ask; ///< The corner pointed at, or every one with a motorway side.

	bool operator==(const RampHover &) const = default;
};

/** What the ramp tool posts. */
using RampBuild = std::variant<RampAsk, CornerRampsAsk>;

/** The ramp a drag builds. */
struct RampChoice {
	RampAsk ask; ///< The ramp, or the last resort tried where none fits.
	CommandCost cost; ///< Its price, or why there is none.
	TileIndex cut = INVALID_TILE; ///< The road tile it cuts, or INVALID_TILE.
	CommandCost lane_refusal; ///< Why a square ramp has no lane, or success where it has one or none was asked for.
};

RampChoice ChooseRamp(const RampDrag &drag);
std::optional<RampHover> RampHoverAt(TileIndex spot, RoadType rt, bool every_corner);

#endif /* RAMP_GHOST_H */
