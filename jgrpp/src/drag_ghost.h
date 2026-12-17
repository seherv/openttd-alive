/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file drag_ghost.h What a held drag will build, shown faded over the map (docs/ui/road-drag-ghost.md). */

#ifndef DRAG_GHOST_H
#define DRAG_GHOST_H

#include "airport_ghost.h"
#include "command_type.h"
#include "industry_ghost.h"
#include "ramp_ghost.h"
#include "road_ghost.h"
#include "tile_type.h"
#include "viewport_func.h"

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

struct Rect;

/** What a tool shows as a ghost, each kind as the build command it posts on mouse up. */
using GhostDrag = std::variant<RoadGhostDrag, AirportDrag, RampDrag, RampHover, IndustryHover>;

/** How a ghost marks a tile on top of what it lays there, the strongest last. */
enum class GhostMark : uint8_t {
	None,
	End, ///< Where a ramp joins the motorway and the road, in a white border.
	Cut, ///< A road it takes up, in a red border and wash.
	Refused, ///< The tile it is refused on, in a red border.
};

/** What a trial of a drag laid or why it is refused, with the map put back since. */
struct DragGhostPlan {
	std::vector<TileIndex> area;        ///< The tiles the drag can change the look of, in map order.
	std::vector<TileSceneSprite> scene; ///< What #area draws with the drag laid.
	std::vector<TileSceneSprite> scene_offered; ///< What #area draws with the other ramps a click can build laid too, or none.
	bool standing = false;              ///< Whether #scene holds what stands on the ground too.
	std::vector<std::pair<TileIndex, GhostMark>> marks;
	std::string label;                  ///< What its tooltip says under the drag's length.
	std::optional<RampBuild> build;     ///< What a ramp tool's ghost posts, as the plan chose it.

	void Refuse(TileIndex tile, std::string_view reason);
};

DragGhostPlan PlanRoadGhost(const RoadGhostDrag &drag);
DragGhostPlan PlanAirportGhost(const AirportDrag &drag);
DragGhostPlan PlanRampGhost(const RampDrag &drag);
DragGhostPlan PlanRampHoverGhost(const RampHover &hover);
DragGhostPlan PlanIndustryGhost(const IndustryHover &hover);
std::string DescribeRefusal(CommandCost &refusal);
std::string ShortRefusalReason(std::string_view reason);

void SetDragGhost(const GhostDrag &drag);
void ClearDragGhost();
bool HasDragGhost();
bool IsHoverGhostShown();
std::optional<RampBuild> DragGhostBuild();
GhostMark DragGhostMark(TileIndex tile);
void AddDragGhostTileToDraw(TileIndex tile, bool land);
void AddDragGhostOverMapToDraw(const Rect &view);

#endif /* DRAG_GHOST_H */
