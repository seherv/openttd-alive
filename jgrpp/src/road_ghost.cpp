/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_ghost.cpp The road a held drag will build (docs/ui/road-drag-ghost.md). */

#include "stdafx.h"
#include "road_ghost.h"
#include "bridge_map.h"
#include "command_func.h"
#include "drag_ghost.h"
#include "half_tile_run.h"
#include "map_func.h"
#include "motorway.h"
#include "road_cmd.h"
#include "road_trial.h"
#include "viewport_func.h"
#include "3rdparty/cpp-btree/btree_set.h"

#include "table/strings.h"

#include <vector>

#include "safeguards.h"

/** How far in tiles a built tile changes what its neighbours draw: a piece's end reads its neighbour, whose scene spills one tile on. */
static constexpr int ROAD_GHOST_REACH = 2;

static CommandCost RunRoadGhostDrag(const RoadGhostDrag &drag)
{
	if (IsHalfTileTrack(drag.track)) {
		const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildDiagonalRoad>());
		return Command<Commands::BuildDiagonalRoad>::Do(flags, drag.end, drag.start, drag.roadtype, drag.track, false, drag.one_way, drag.back);
	}
	if (IsMotorwayRoadType(drag.roadtype)) {
		const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildMotorway>());
		return Command<Commands::BuildMotorway>::Do(flags, drag.end, drag.start, drag.roadtype, drag.flow, false);
	}
	const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRoadLong>());
	const DisallowedRoadDirections drd = drag.one_way ? DisallowedRoadDirection::Northbound : DisallowedRoadDirections{};
	return Command<Commands::BuildRoadLong>::Do(flags, drag.end, drag.start, drag.roadtype, drag.track == TRACK_X ? Axis::X : Axis::Y, drd, drag.start_half, drag.end_half, false, drag.bridge_type);
}

/** The tiles a build on @p tiles can change the look of, in map order. */
std::vector<TileIndex> RoadGhostArea(const std::vector<TileIndex> &tiles)
{
	btree::btree_set<TileIndex> area;
	for (TileIndex tile : tiles) {
		for (int dy = -ROAD_GHOST_REACH; dy <= ROAD_GHOST_REACH; dy++) {
			for (int dx = -ROAD_GHOST_REACH; dx <= ROAD_GHOST_REACH; dx++) {
				const TileIndex beside = TileAddWrap(tile, dx, dy);
				if (beside != INVALID_TILE) area.insert(beside);
			}
		}
	}
	return {area.begin(), area.end()};
}

/** Whether part of a bridge draws on @p tile: a head, or the span over it. */
static bool DrawsBridge(TileIndex tile)
{
	return IsBridgeAbove(tile) || IsBridgeTile(tile);
}

/** Lays @p drag as a trial and keeps the ground it draws, and the bridges it builds over motorway. */
DragGhostPlan PlanRoadGhost(const RoadGhostDrag &drag)
{
	DragGhostPlan plan;
	RoadBuildTrial trial;
	/* A drag the company cannot pay for fails here too, as a top level test run checks the money. */
	const CommandCost cost = RunRoadGhostDrag(drag);
	plan.Refuse(trial.RefusedTile(), trial.RefusedReason());
	if (cost.Succeeded()) {
		trial.TakeUpDeadPieces();
		plan.area = RoadGhostArea(trial.Tiles());
		plan.standing = std::ranges::any_of(trial.Tiles(), DrawsBridge);
		plan.scene = ViewportCaptureTileScene(plan.area, plan.standing);
		/* Lamps and signs wait for the build, as on a drag with no bridge. */
		std::erase_if(plan.scene, [](const TileSceneSprite &sprite) { return sprite.standing && !DrawsBridge(sprite.tile); });
	}
	return plan;
}
