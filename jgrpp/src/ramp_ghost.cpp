/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ramp_ghost.cpp The ramps the ramp tool will build, from a drag or at a crossing's corners (docs/ui/ramp-tool.md). */

#include "stdafx.h"
#include "ramp_ghost.h"
#include "bridge_map.h"
#include "command_func.h"
#include "drag_ghost.h"
#include "map_func.h"
#include "motorway.h"
#include "road_map.h"
#include "road_trial.h"
#include "strings_func.h"
#include "town.h"
#include "tunnelbridge_map.h"
#include "viewport_func.h"

#include "table/strings.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "safeguards.h"

/** How far along the motorway a ramp's join slides from the tile pressed to one that fits. */
static constexpr int RAMP_SLIDE_TILES = 12;

/** Whether @p a and @p b lie on one line along @p axis. */
static bool OnOneLine(TileIndex a, TileIndex b, Axis axis)
{
	return axis == Axis::X ? TileY(a) == TileY(b) : TileX(a) == TileX(b);
}

/** The road of the bridge over @p tile, past its head on the side of the motorway tile @p pressed, or INVALID_TILE with no bridge there. */
static TileIndex BridgeRoadOver(TileIndex tile, TileIndex pressed)
{
	if (!IsBridgeAbove(tile)) return INVALID_TILE;
	const std::optional<RampCrossing> crossing = FindRampCrossing(tile);
	if (!crossing.has_value()) return INVALID_TILE;
	for (const RampCrossing::Side &side : crossing->sides) {
		if (side.open && OnOneLine(side.under, pressed, DiagDirToAxis(side.flow))) return side.target;
	}
	return INVALID_TILE;
}

/** A drag's ends as a ramp reads them. */
struct RampEnds {
	TileIndex pressed = INVALID_TILE; ///< The motorway tile, or INVALID_TILE for a drag that names no motorway and road.
	TileIndex road = INVALID_TILE;
	bool entry = false;
};

/** Tells a drag's motorway end from its road end. The cursor on a bridge's span picks the motorway under it, and means the bridge's road. */
static RampEnds ReadRampEnds(const RampDrag &drag)
{
	const bool start_motorway = IsMotorwayRoadTile(drag.start);
	const bool end_motorway = IsMotorwayRoadTile(drag.end);
	if (!start_motorway && !end_motorway) return {};
	if (start_motorway && end_motorway) {
		if (const TileIndex road = BridgeRoadOver(drag.end, drag.start); road != INVALID_TILE) return {drag.start, road, false};
		if (const TileIndex road = BridgeRoadOver(drag.start, drag.end); road != INVALID_TILE) return {drag.end, road, true};
		return {};
	}
	RampEnds ends = start_motorway ? RampEnds{drag.start, drag.end, false} : RampEnds{drag.end, drag.start, true};
	if (IsBridgeTile(ends.road) && GetTunnelBridgeTransportType(ends.road) == TransportType::Road) ends.road = RoadPastBridgeHead(ends.road).value_or(ends.road);
	return MayHaveRoad(ends.road) ? ends : RampEnds{};
}

/** The carriageway nearest the road, in line with the one pressed. Others may lie between, across a median. */
static TileIndex RampJoinPressed(TileIndex pressed, TileIndex road)
{
	const DiagDirection flow = MotorwayFlow(pressed);
	if (flow == DiagDirection::Invalid) return pressed;
	const Axis axis = DiagDirToAxis(flow);
	if (OnOneLine(pressed, road, axis)) return pressed;
	const DiagDirection edge = AxisToDiagDir(OtherAxis(axis));
	const DiagDirection side = (axis == Axis::X ? TileY(road) > TileY(pressed) : TileX(road) > TileX(pressed)) ? edge : ReverseDiagDir(edge);
	TileIndex nearest = pressed;
	for (TileIndex tile = pressed; !OnOneLine(tile, road, axis); tile = TileAddByDiagDir(tile, side)) {
		const DiagDirection tile_flow = MotorwayFlow(tile);
		if (tile_flow != DiagDirection::Invalid && DiagDirToAxis(tile_flow) == axis) nearest = tile;
	}
	return nearest;
}

static CommandCost TestRamp(const RampAsk &ask)
{
	/* Too little money says nothing of the place, so no try fails for it. */
	const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRamp>()).Set(DoCommandFlag::QueryCost);
	return Command<Commands::BuildRamp>::Do(flags, ask.join, ask.target, ask.roadtype, ask.entry, ask.square);
}

/** The tiles of a carriageway where a ramp could join, by how many tiles they lie from the one pressed. INVALID_TILE where none can. */
using RampJoins = std::array<TileIndex, RAMP_SLIDE_TILES + 1>;

/** Follows the carriageway from @p join toward @p dir, over its bridges and no further than it runs on. */
static RampJoins JoinsToward(TileIndex join, DiagDirection dir)
{
	RampJoins joins;
	joins.fill(INVALID_TILE);
	const DiagDirection flow = MotorwayFlow(join);
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	TileIndex tile = join;
	for (uint steps = 0; steps < RAMP_SLIDE_TILES;) {
		const bool enters = IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir;
		const TileIndex next = enters ? GetOtherTunnelBridgeEnd(tile) : TileAddWrap(tile, diff.x, diff.y);
		if (!IsMotorwayRoadTile(next)) break;
		steps += DistanceManhattan(tile, next);
		tile = next;
		if (steps < joins.size() && MotorwayFlow(tile) == flow) joins[steps] = tile;
	}
	return joins;
}

/**
 * Slides a ramp's join along the motorway to the nearest tile where the ramp fits, back first so the road comes to lie ahead.
 * @param[in,out] ask The ramp at the tile pressed, moved to the one that fits.
 * @return Its price, or why it does not fit: at the tile pressed, unless the road only lies behind it there.
 */
static CommandCost SlideRamp(RampAsk &ask)
{
	CommandCost refusal = TestRamp(ask);
	const DiagDirection flow = MotorwayFlow(ask.join);
	if (refusal.Succeeded() || flow == DiagDirection::Invalid) return refusal;
	const DiagDirection back = ask.entry ? flow : ReverseDiagDir(flow);
	const RampJoins joins_back = JoinsToward(ask.join, back);
	const RampJoins joins_ahead = JoinsToward(ask.join, ReverseDiagDir(back));
	for (int steps = 1; steps <= RAMP_SLIDE_TILES; steps++) {
		for (const TileIndex join : {joins_back[steps], joins_ahead[steps]}) {
			if (join == INVALID_TILE) continue;
			RampAsk ask_slid = ask;
			ask_slid.join = join;
			CommandCost cost = TestRamp(ask_slid);
			if (cost.Failed()) {
				if (refusal.GetErrorMessage() == STR_ERROR_RAMP_ROAD_BEHIND) refusal = std::move(cost);
				continue;
			}
			ask = ask_slid;
			return cost;
		}
	}
	return refusal;
}

/**
 * Chooses the ramp a drag builds: which way traffic runs, where it joins, and a lane where one fits, else a square ramp.
 * With a trial open, the ramp chosen is left laid on it.
 * @param drag The drag.
 * @return The ramp, its price or refusal, and why it has no lane.
 */
RampChoice ChooseRamp(const RampDrag &drag)
{
	RampChoice choice;
	const RampEnds ends = ReadRampEnds(drag);
	choice.ask = {ends.pressed, ends.road, drag.roadtype, ends.entry, drag.keep_road};
	if (ends.pressed == INVALID_TILE) {
		choice.cost = CommandCost(STR_ERROR_RAMP_DRAG_TO_ROAD);
		return choice;
	}
	choice.ask.join = RampJoinPressed(ends.pressed, ends.road);
	const RampSearchHold hold;
	choice.cost = SlideRamp(choice.ask);
	if (choice.cost.Succeeded()) choice.cut = CutOfRamp(choice.cost);
	if (choice.cost.Succeeded() || drag.keep_road) return choice;

	RampAsk ask_square = choice.ask;
	ask_square.square = true;
	CommandCost cost_square = SlideRamp(ask_square);
	/* The lane is what the drag asks for, so with neither fitting its reason is the one given. */
	if (cost_square.Failed()) return choice;
	choice.ask = ask_square;
	choice.lane_refusal = std::move(choice.cost);
	choice.cost = std::move(cost_square);
	return choice;
}

/** Keeps what the ramps laid on @p trial draw. */
static void KeepRampScene(DragGhostPlan &plan, RoadBuildTrial &trial)
{
	trial.TakeUpDeadPieces();
	plan.area = RoadGhostArea(trial.Tiles());
	plan.scene = ViewportCaptureTileScene(plan.area, plan.standing);
}

/** The label of a ramp that fits. */
static std::string DescribeRamp(const RampDrag &drag, RampChoice &choice, bool cut)
{
	if (drag.keep_road) return GetString(STR_RAMP_GHOST_SQUARE);
	if (choice.ask.square) return GetString(STR_RAMP_GHOST_NO_LANE, ShortRefusalReason(DescribeRefusal(choice.lane_refusal)));
	if (choice.ask.entry) return GetString(cut ? STR_RAMP_GHOST_ENTRY_CUT : STR_RAMP_GHOST_ENTRY);
	return GetString(cut ? STR_RAMP_GHOST_EXIT_CUT : STR_RAMP_GHOST_EXIT);
}

/** Lays the ramp @p drag builds as a trial and keeps the ground it draws. */
DragGhostPlan PlanRampGhost(const RampDrag &drag)
{
	DragGhostPlan plan;
	RampChoice choice;
	{
		RoadBuildTrial trial(RoadBuildTrial::Vehicles::Ignore);
		choice = ChooseRamp(drag);
		if (choice.cost.Succeeded()) KeepRampScene(plan, trial);
	}
	const bool named = choice.ask.join != INVALID_TILE;
	for (const TileIndex tile : named ? std::array{choice.ask.join, choice.ask.target} : std::array{drag.start, drag.end}) plan.marks.emplace_back(tile, GhostMark::End);
	if (named) plan.build = choice.ask;
	if (choice.cost.Failed()) {
		plan.Refuse(choice.cost.GetTile(), DescribeRefusal(choice.cost));
		return plan;
	}
	const bool cut = choice.cut != INVALID_TILE;
	if (cut) plan.marks.emplace_back(choice.cut, GhostMark::Cut);
	plan.label = DescribeRamp(drag, choice, cut);
	return plan;
}

/** The corners of @p crossing that ramps can join at, a bit each. */
static uint8_t OpenCorners(const RampCrossing &crossing)
{
	uint8_t corners = 0;
	for (uint corner = 0; corner < RAMP_CORNERS; corner++) {
		if (crossing.sides[corner / 2].open) SetBit(corners, corner);
	}
	return corners;
}

/**
 * The corner the ramp tool points at over a road bridge that crosses a motorway.
 * @param spot The tile under the cursor.
 * @param rt The road type of the ramps.
 * @param every_corner Whether it means every corner and not only the one pointed at.
 * @return The corners, or std::nullopt with no such bridge near.
 */
std::optional<RampHover> RampHoverAt(TileIndex spot, RoadType rt, bool every_corner)
{
	const std::optional<RampCrossing> crossing = FindRampCrossing(spot);
	if (!crossing.has_value()) return std::nullopt;
	const uint pointed = RampCornerAt(*crossing, spot);
	const uint8_t corners = every_corner ? OpenCorners(*crossing) : 1U << pointed;
	return RampHover{{crossing->sides[every_corner ? 0 : pointed / 2].under, rt, corners}};
}

/** Lays the ramps at the corners of @p hover as a trial and keeps the ground they draw. */
DragGhostPlan PlanRampHoverGhost(const RampHover &hover)
{
	DragGhostPlan plan;
	plan.build = hover.ask;
	const std::optional<RampCrossing> crossing = FindRampCrossing(hover.ask.spot);
	if (!crossing.has_value()) return plan;
	const auto lay = [&](uint8_t corners_asked) {
		RoadBuildTrial trial(RoadBuildTrial::Vehicles::Ignore);
		/* Ramps built one after another wear the town's goodwill together, so the trial counts it as the build does. */
		SetTownRatingTestMode(true);
		std::vector<RampCorner> corners_planned = PlanRampCorners(*crossing, hover.ask.roadtype, corners_asked);
		SetTownRatingTestMode(false);
		KeepRampScene(plan, trial);
		return corners_planned;
	};
	const bool every_corner = CountBits(hover.ask.corners) > 1;
	std::vector<TileIndex> area_offered;
	if (!every_corner) {
		lay(OpenCorners(*crossing));
		area_offered = std::move(plan.area);
		plan.scene_offered = std::move(plan.scene);
	}
	std::vector<RampCorner> corners = lay(hover.ask.corners);
	std::vector<TileIndex> area_both;
	std::ranges::set_union(plan.area, area_offered, std::back_inserter(area_both));
	plan.area = std::move(area_both);

	uint8_t fitting = 0;
	for (const RampCorner &corner : corners) {
		if (corner.state != RampCornerState::Free) continue;
		SetBit(fitting, corner.corner);
		if (corner.cut != INVALID_TILE) plan.marks.emplace_back(corner.cut, GhostMark::Cut);
	}
	if (fitting != 0) {
		plan.build = CornerRampsAsk{hover.ask.spot, hover.ask.roadtype, fitting};
		if (every_corner) {
			plan.label = GetString(STR_RAMP_GHOST_EVERY_CORNER, CountBits(fitting));
		} else {
			plan.label = GetString(corners.front().ask.entry ? STR_RAMP_GHOST_ENTRY_CORNER : STR_RAMP_GHOST_EXIT_CORNER);
		}
		return plan;
	}
	const auto blocked = std::ranges::find(corners, RampCornerState::Blocked, &RampCorner::state);
	if (blocked != corners.end()) {
		plan.Refuse(blocked->error.GetTile(), DescribeRefusal(blocked->error));
	} else if (every_corner) {
		plan.label = GetString(STR_RAMP_GHOST_EVERY_BUILT);
	} else if (!corners.empty()) {
		plan.Refuse(INVALID_TILE, DescribeRefusal(corners.front().error));
	}
	return plan;
}
