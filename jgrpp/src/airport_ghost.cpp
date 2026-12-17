/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_ghost.cpp The airport pieces a held drag will build (docs/ui/road-drag-ghost.md). */

#include "stdafx.h"
#include "airport_ghost.h"
#include "airport_trial.h"
#include "command_func.h"
#include "drag_ghost.h"
#include "station_cmd.h"
#include "station_gui.h"
#include "viewport_func.h"

#include "safeguards.h"

/** Lays @p drag as a trial and keeps what its airport draws. The error of a refused drag that names no tile goes on the drag's end. */
DragGhostPlan PlanAirportGhost(const AirportDrag &drag)
{
	DragGhostPlan plan;
	AirportBuildTrial trial;
	/* The estimate can read above the cost, so the command checks the money itself, as it does when it builds. */
	const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildAirportPieces>()).Set(DoCommandFlag::QueryCost);
	const TileIndex for_tile = NearestReachedIndustryTile(TileArea(drag.start, drag.end));
	CommandCost cost = Command<Commands::BuildAirportPieces>::Do(flags, drag.end, drag.start, drag.kind, drag.dir, drag.track, StationID::Invalid(), drag.adjacent, for_tile);
	if (cost.Failed()) {
		plan.Refuse(cost.GetTile() != INVALID_TILE ? cost.GetTile() : drag.end, DescribeRefusal(cost));
		return plan;
	}
	plan.area = trial.pieces;
	plan.standing = true;
	plan.scene = ViewportCaptureTileScene(plan.area, plan.standing);
	return plan;
}
