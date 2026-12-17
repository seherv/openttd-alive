/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file motorway_ramp.h Whole motorway ramps, built in one command from the motorway to a road (docs/ui/ramp-tool.md). */

#ifndef MOTORWAY_RAMP_H
#define MOTORWAY_RAMP_H

#include "command_type.h"
#include "direction_type.h"
#include "road_type.h"
#include "strings_type.h"
#include "tile_type.h"

#include <array>
#include <optional>
#include <vector>

/** A ramp, as its build command takes it. */
struct RampAsk {
	TileIndex join = INVALID_TILE; ///< The motorway tile the ramp leaves or enters.
	TileIndex target = INVALID_TILE; ///< The road tile it runs to.
	RoadType roadtype = INVALID_ROADTYPE;
	bool entry = false; ///< Whether traffic runs from the road to the motorway.
	bool square = false; ///< Whether it meets the motorway square on and two-way, else by a lane alongside.

	bool operator==(const RampAsk &) const = default;
};

/** Ramps at a crossing's corners, as their build command takes them. */
struct CornerRampsAsk {
	TileIndex spot = INVALID_TILE; ///< A tile at the crossing.
	RoadType roadtype = INVALID_ROADTYPE;
	uint8_t corners = 0; ///< A bit each.

	bool operator==(const CornerRampsAsk &) const = default;
};

/** One tile a ramp changes: the road bits it takes off or lays. */
struct RampTile {
	TileIndex tile;
	RoadBits bits;
	bool cut;
};

/** The tiles of a ramp in building order, the motorway's own last, or why there is none. */
struct RampPlan {
	std::vector<RampTile> tiles;
	DiagDirection out = DiagDirection::Invalid; ///< The way its lane runs on alongside.
	TileIndex cut = INVALID_TILE; ///< The road tile taken up behind the lane, or INVALID_TILE.
	TileIndex end = INVALID_TILE; ///< The road tile a lane's slip leads to, where its one-way ends.
	TileIndex refused = INVALID_TILE; ///< The tile that stops it.
	StringID error = INVALID_STRING_ID;
};

/** The corners of a crossing, 2 bits: the bridge head it lies toward, and whether its ramp is the entry. */
static constexpr uint RAMP_CORNERS = 4;

/** A road bridge over a motorway, where each corner takes a ramp. */
struct RampCrossing {
	/** The carriageway nearest a bridge head. */
	struct Side {
		TileIndex under = INVALID_TILE; ///< Its tile under the bridge.
		TileIndex target = INVALID_TILE; ///< The road tile past the head its ramps run to, or INVALID_TILE.
		DiagDirection flow = DiagDirection::Invalid;
		DiagDirection outward = DiagDirection::Invalid; ///< From the motorway to the head.
		bool open = false; ///< Whether ramps join on this side.
	};
	std::array<Side, 2> sides; ///< Toward the northern head and the southern one.
};

/** What a corner of a crossing can take. */
enum class RampCornerState : uint8_t {
	Free, ///< Its ramp fits.
	Built, ///< It has one.
	Blocked, ///< It has none and none fits.
};

/** A crossing's corner with the ramp that fits it. */
struct RampCorner {
	uint corner;
	RampCornerState state = RampCornerState::Blocked;
	RampAsk ask; ///< The ramp, or the first one tried on a blocked corner.
	TileIndex cut = INVALID_TILE; ///< The road tile it cuts, or INVALID_TILE.
	CommandCost error; ///< Why none fits.
};

/** Keeps what the search for a ramp's way finds while it lives, so ramps tried on one unchanged map share it. One inside another adds nothing. */
class RampSearchHold {
public:
	RampSearchHold();
	~RampSearchHold();
	RampSearchHold(const RampSearchHold &) = delete;
	RampSearchHold &operator=(const RampSearchHold &) = delete;

private:
	bool outermost;
};

TileIndex CutOfRamp(const CommandCost &built);
RampPlan PlanRamp(const RampAsk &ask);
std::optional<TileIndex> RoadPastBridgeHead(TileIndex head);
std::optional<RampCrossing> FindRampCrossing(TileIndex spot);
uint RampCornerAt(const RampCrossing &crossing, TileIndex spot);
std::vector<RampCorner> PlanRampCorners(const RampCrossing &crossing, RoadType rt, uint corners);

DEF_CMD_TUPLE(Commands::BuildRamp, CmdBuildRamp, CMD_NO_WATER | CMD_AUTO, CommandType::LandscapeConstruction, CmdDataT<TileIndex, RoadType, bool, bool>)
DEF_CMD_TUPLE(Commands::BuildCrossingRamps, CmdBuildCrossingRamps, CMD_NO_WATER | CMD_AUTO, CommandType::LandscapeConstruction, CmdDataT<RoadType, uint8_t>)

#endif /* MOTORWAY_RAMP_H */
