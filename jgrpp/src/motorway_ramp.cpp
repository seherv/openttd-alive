/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file motorway_ramp.cpp Whole motorway ramps, built in one command from the motorway to a road (docs/ui/ramp-tool.md). */

#include "stdafx.h"
#include "motorway_ramp.h"
#include "bridge_map.h"
#include "3rdparty/robin_hood/robin_hood.h"
#include "command_func.h"
#include "company_base.h"
#include "landscape.h"
#include "map_func.h"
#include "motorway.h"
#include "road_cmd.h"
#include "road_light.h"
#include "road_map.h"
#include "road_trial.h"
#include "settings_type.h"
#include "station_map.h"
#include "town.h"
#include "tunnelbridge_map.h"

#include "table/strings.h"

#include <algorithm>
#include <deque>

#include "safeguards.h"

/** A lane's tiles beside the motorway: the bend off it and the straights, after which the way to the road starts. */
static constexpr int RAMP_LANE_TILES = 4;
/** How far a road is followed to find where it leads. */
static constexpr uint RAMP_ROAD_REACH = 64;
/** How far from the road asked for its open end is looked for. */
static constexpr uint RAMP_OPEN_END_REACH = 32;
/** The most road tiles looked over for one road leading to another. */
static constexpr size_t RAMP_ROAD_TILES = 256;
/** The furthest a ramp's way runs along the motorway or away from it. A ghost asks of every tile within it at worst, in about 10 ms. */
static constexpr int RAMP_WAY_REACH = 48;

static constexpr std::array<DiagDirection, 4> ALL_DIRECTIONS = {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW};

static TileIndex StepFrom(TileIndex tile, DiagDirection dir, int count)
{
	if (tile == INVALID_TILE) return INVALID_TILE;
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	return TileAddWrap(tile, diff.x * count, diff.y * count);
}

/** How many tiles @p to lies from @p from toward @p dir, negative behind it. */
static int StepsToward(TileIndex from, TileIndex to, DiagDirection dir)
{
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(dir);
	const int x = static_cast<int>(TileX(to)) - static_cast<int>(TileX(from));
	const int y = static_cast<int>(TileY(to)) - static_cast<int>(TileY(from));
	return x * diff.x + y * diff.y;
}

/** The tiles beside a carriageway, counted from the one beside the ramp's join. */
struct RampFrame {
	TileIndex first; ///< The slip's first tile, beside the join.
	DiagDirection side; ///< From the join to it.
	DiagDirection along; ///< The way tiles count alongside.

	/** The tile @p a along and @p r rows further from the motorway. */
	TileIndex At(int a, int r) const { return StepFrom(StepFrom(this->first, this->along, a), this->side, r); }
	int Along(TileIndex tile) const { return StepsToward(this->first, tile, this->along); }
	int Row(TileIndex tile) const { return StepsToward(this->first, tile, this->side); }
};

/** A plain road tile with nothing on it a ramp must change: no diagonal pieces, tram, lights or road works, and no motorway. */
static bool IsPlainRoad(TileIndex tile)
{
	if (tile == INVALID_TILE || !IsNormalRoadTile(tile) || HasRoadHalfPieces(tile) || IsRoadLightTile(tile) || HasRoadWorks(tile)) return false;
	const RoadType rt = GetRoadTypeRoad(tile);
	return rt != INVALID_ROADTYPE && !IsMotorwayRoadType(rt) && GetRoadTypeTram(tile) == INVALID_ROADTYPE;
}

static RoadBits RampRoadBits(TileIndex tile)
{
	return tile != INVALID_TILE && MayHaveRoad(tile) ? GetAnyRoadBits(tile, RoadTramType::Road, true) : RoadBits{};
}

/** What a road leads to. */
enum class RoadGoal : uint8_t {
	Nothing, ///< It ends in the open with nothing on it.
	Stop, ///< It ends with a stop, yard or depot on it and no way on.
	Motorway, ///< It is the slip of a ramp, with no junction on it.
	Network, ///< A junction, or road past the reach.
};

/** Where following a road ended. */
struct FollowedRoad {
	RoadGoal goal = RoadGoal::Nothing;
	TileIndex end = INVALID_TILE; ///< The last road tile of one that ends in the open, else INVALID_TILE.
	DiagDirection open = DiagDirection::Invalid; ///< The way it would run on from there.
	TileIndex junction = INVALID_TILE; ///< The junction it came to, if any.
};

/** The road tile that leaving @p tile toward @p dir comes to, the far head of a bridge or tunnel entered, or INVALID_TILE. */
static TileIndex NextRoadTile(TileIndex tile, DiagDirection dir)
{
	if (IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir) return GetOtherTunnelBridgeEnd(tile);
	const TileIndex next = TileBeside(tile, dir);
	if (!RampRoadBits(next).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) return INVALID_TILE;
	/* A head met from behind, under its bridge's first span, never connects. */
	if (IsTileType(next, TileType::TunnelBridge) && GetTunnelBridgeDirection(next) == ReverseDiagDir(dir)) return INVALID_TILE;
	return next;
}

/**
 * Follows the road leaving @p tile toward @p dir to its first junction or its end.
 * @param tile The tile to leave.
 * @param dir The way to leave it.
 * @param reach The most tiles to follow.
 * @return Where it ended.
 */
static FollowedRoad FollowRampRoad(TileIndex tile, DiagDirection dir, uint reach)
{
	FollowedRoad followed;
	bool stop = false;
	for (uint step = 0; step < reach; step++) {
		const TileIndex next = NextRoadTile(tile, dir);
		if (next == INVALID_TILE) {
			followed.goal = stop ? RoadGoal::Stop : RoadGoal::Nothing;
			followed.end = tile;
			followed.open = dir;
			return followed;
		}
		if (IsMotorwayRoadTile(next)) {
			followed.goal = RoadGoal::Motorway;
			return followed;
		}
		RoadBits onward = RampRoadBits(next);
		if (onward.Count() > 2) {
			followed.goal = RoadGoal::Network;
			followed.junction = next;
			return followed;
		}
		if (IsTileType(next, TileType::Station) || IsRoadDepotTile(next)) stop = true;
		onward.Reset(DiagDirToRoadBits(ReverseDiagDir(dir)));
		tile = next;
		if (onward.None()) {
			const bool open_end = IsNormalRoadTile(next);
			followed.goal = stop ? RoadGoal::Stop : RoadGoal::Nothing;
			followed.end = open_end ? next : INVALID_TILE;
			followed.open = open_end ? dir : DiagDirection::Invalid;
			return followed;
		}
		for (const DiagDirection way : ALL_DIRECTIONS) {
			if (onward == DiagDirToRoadBits(way)) dir = way;
		}
	}
	followed.goal = RoadGoal::Network;
	return followed;
}

/** Whether the road leaving @p tile by one of @p exits leads to @p wanted, without a motorway between and within RAMP_ROAD_TILES. */
static bool RoadLeadsTo(TileIndex tile, RoadBits exits, TileIndex wanted)
{
	std::vector<TileIndex> met{tile};
	for (size_t i = 0; i < met.size() && met.size() < RAMP_ROAD_TILES; i++) {
		const RoadBits bits = i == 0 ? exits : RampRoadBits(met[i]);
		for (const DiagDirection dir : ALL_DIRECTIONS) {
			if (!bits.Any(DiagDirToRoadBits(dir))) continue;
			const TileIndex next = NextRoadTile(met[i], dir);
			if (next == INVALID_TILE || IsMotorwayRoadTile(next)) continue;
			if (next == wanted) return true;
			if (std::ranges::find(met, next) == met.end()) met.push_back(next);
		}
	}
	return false;
}

/** The road command's answers for one tile, a bit for each set of road bits. */
struct LandAnswers {
	uint16_t asked = 0;
	uint16_t taken = 0;
};

static bool LandTakesRoad(TileIndex tile, RoadBits bits, RoadType rt);

/**
 * The ways over free land to one goal, from every tile that lies back along the motorway and toward it. Found from the goal
 * back, so ramps that join at different tiles read the same ones (docs/ui/ramp-tool.md Data).
 */
class RampWays {
public:
	static constexpr int NO_WAY = 1 << 20;

	/**
	 * @param goal The road tile the ways reach.
	 * @param frame The tiles beside the motorway, whose first row the ways start in.
	 * @param only The way the goal must be entered, or DiagDirection::Invalid for any.
	 * @param rt The road type of the ways.
	 */
	RampWays(TileIndex goal, const RampFrame &frame, DiagDirection only, RoadType rt) :
			goal(goal), along(frame.along), side(frame.side), only(only), rt(rt), rows(frame.Row(goal) + 1) {}

	bool AreFor(const RampWays &other) const
	{
		return this->goal == other.goal && this->along == other.along && this->side == other.side && this->only == other.only && this->rt == other.rt && this->rows == other.rows;
	}

	/** The fewest bends to the goal from the first row's tile @p columns short of it, entered along the motorway or away from it, or NO_WAY. */
	int Bends(int columns, bool in_along)
	{
		for (int c = static_cast<int>(this->bends.size()) / this->rows; c <= columns; c++) {
			for (int r = 0; r < this->rows; r++) {
				std::array<int, 2> &cell = this->bends.emplace_back();
				for (const bool in : {false, true}) cell[in] = c == 0 && r == 0 ? this->GoalBends(in) : this->BestOnward(c, r, in).first;
			}
		}
		return this->Cell(columns, this->rows - 1)[in_along];
	}

	/** Adds the way with the fewest bends from there, which turns away from the motorway as early as it can, up to the goal's own arm. */
	void AddTo(RampPlan &plan, int columns, bool in_along) const
	{
		int c = columns;
		int r = this->rows - 1;
		bool in = in_along;
		while (c != 0 || r != 0) {
			const bool out = this->BestOnward(c, r, in).second;
			plan.tiles.push_back({this->TileOf(c, r), this->BitsOf(in, out), false});
			(out ? c : r)--;
			in = out;
		}
		plan.tiles.push_back({this->goal, DiagDirToRoadBits(ReverseDiagDir(this->WayOf(in))), false});
	}

private:
	const std::array<int, 2> &Cell(int c, int r) const { return this->bends[static_cast<size_t>(c) * this->rows + r]; }
	TileIndex TileOf(int c, int r) const { return StepFrom(StepFrom(this->goal, this->along, -c), this->side, -r); }
	DiagDirection WayOf(bool runs_along) const { return runs_along ? this->along : this->side; }
	RoadBits BitsOf(bool in, bool out) const { return DiagDirToRoadBits(ReverseDiagDir(this->WayOf(in))) | DiagDirToRoadBits(this->WayOf(out)); }
	int GoalBends(bool in) const { return this->only == DiagDirection::Invalid || this->only == this->WayOf(in) ? 0 : NO_WAY; }

	/** The fewest bends from a tile on, and whether the way leaves it along the motorway. */
	std::pair<int, bool> BestOnward(int c, int r, bool in) const
	{
		std::pair<int, bool> best{NO_WAY, false};
		for (const bool out : {false, true}) {
			const int next_c = c - (out ? 1 : 0);
			const int next_r = r - (out ? 0 : 1);
			if (next_c < 0 || next_r < 0) continue;
			const int bends_onward = this->Cell(next_c, next_r)[out] + (in != out ? 1 : 0);
			if (bends_onward < best.first && LandTakesRoad(this->TileOf(c, r), this->BitsOf(in, out), this->rt)) best = {bends_onward, out};
		}
		return best;
	}

	TileIndex goal;
	DiagDirection along;
	DiagDirection side;
	DiagDirection only;
	RoadType rt;
	int rows;
	std::vector<std::array<int, 2>> bends; ///< From each tile to the goal, by how far it is short of it along and across, each entered across or along.
};

/** What the search for ramps' ways found on the map as it stands. */
struct RampSearch {
	robin_hood::unordered_flat_map<uint64_t, LandAnswers> land; ///< By road type and tile.
	std::deque<RampWays> ways;
};
static std::optional<RampSearch> _ramp_search;

RampSearchHold::RampSearchHold() : outermost(!_ramp_search.has_value())
{
	if (this->outermost) _ramp_search.emplace();
}

RampSearchHold::~RampSearchHold()
{
	if (this->outermost) _ramp_search.reset();
}

/** Whether free land takes a way's road, by the road command's own test. */
static bool LandTakesRoad(TileIndex tile, RoadBits bits, RoadType rt)
{
	if (tile == INVALID_TILE || !(IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees) || IsTileType(tile, TileType::Object))) return false;
	LandAnswers &answers = _ramp_search->land[static_cast<uint64_t>(rt) << 32 | tile.base()];
	const uint16_t asked = static_cast<uint16_t>(1U << bits.base());
	if ((answers.asked & asked) == 0) {
		answers.asked |= asked;
		const RoadBuildTrial::Pause pause;
		const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRoad>()).Set(DoCommandFlag::QueryCost);
		if (Command<Commands::BuildRoad>::Do(flags, tile, bits, rt, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None).Succeeded()) answers.taken |= asked;
	}
	return (answers.taken & asked) != 0;
}

/** The ways to @p goal for ramps in @p frame, the ones already found where an earlier try asked. */
static RampWays &FindRampWays(TileIndex goal, const RampFrame &frame, DiagDirection only, RoadType rt)
{
	RampWays ways(goal, frame, only, rt);
	const auto found = std::ranges::find_if(_ramp_search->ways, [&](const RampWays &other) { return ways.AreFor(other); });
	return found != _ramp_search->ways.end() ? *found : _ramp_search->ways.emplace_back(std::move(ways));
}

/** Marks @p plan as refused, with the tile in the way and the reason the player reads. */
static void RefuseRamp(RampPlan &plan, TileIndex tile, StringID error)
{
	plan.refused = tile;
	plan.error = error;
}

/**
 * Plans the way from a ramp's first tiles to the road asked for: to the tile itself, head-on into the open end of its road
 * where that is nearer, or else to the first junction on that road, where another road crosses the way.
 * @param plan The plan to add to.
 * @param ask The ramp.
 * @param frame The tiles beside the motorway.
 * @param start_along Where along them the way starts.
 * @param heading The way the ramp enters its first tile.
 */
static void PlanRampWay(RampPlan &plan, const RampAsk &ask, const RampFrame &frame, int start_along, DiagDirection heading)
{
	const bool in_along = heading == frame.along;
	const RampWays *best = nullptr;
	int best_columns = 0;
	std::pair<int, int> best_length; // Its tiles, then its bends.
	auto try_goal = [&](TileIndex goal, DiagDirection only) {
		const int columns = frame.Along(goal) - start_along;
		const int rows = frame.Row(goal);
		if (columns < 0 || rows < 0 || columns >= RAMP_WAY_REACH || rows >= RAMP_WAY_REACH) return;
		RampWays &ways = FindRampWays(goal, frame, only, ask.roadtype);
		const int bends = ways.Bends(columns, in_along);
		if (bends >= RampWays::NO_WAY) return;
		const std::pair length(columns + rows, bends);
		if (best != nullptr && length >= best_length) return;
		best = &ways;
		best_columns = columns;
		best_length = length;
		plan.end = goal;
	};
	std::vector<FollowedRoad> ways_off;
	const RoadBits bits = RampRoadBits(ask.target);
	for (const DiagDirection dir : ALL_DIRECTIONS) {
		if (bits.Any(DiagDirToRoadBits(dir))) ways_off.push_back(FollowRampRoad(ask.target, dir, RAMP_OPEN_END_REACH));
	}
	try_goal(ask.target, DiagDirection::Invalid);
	for (const FollowedRoad &followed : ways_off) {
		if (bits.Count() <= 2 && followed.end != INVALID_TILE && followed.end != ask.target) try_goal(followed.end, ReverseDiagDir(followed.open));
	}
	if (best == nullptr) {
		for (const FollowedRoad &followed : ways_off) {
			if (followed.junction != INVALID_TILE) try_goal(followed.junction, DiagDirection::Invalid);
		}
	}
	if (best == nullptr) {
		RefuseRamp(plan, ask.target, STR_ERROR_RAMP_NO_WAY);
		return;
	}
	best->AddTo(plan, best_columns, in_along);
}

/** Plans a ramp that meets the motorway square on: the road at its first tile where that leads to the one asked for, else a way there. */
static void PlanSquareRamp(RampPlan &plan, const RampAsk &ask, RampFrame frame)
{
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(frame.side));
	if (const RoadBits bits = RampRoadBits(frame.first); bits.Any()) {
		if (frame.first != ask.target && !RoadLeadsTo(frame.first, bits, ask.target)) {
			RefuseRamp(plan, frame.first, STR_ERROR_RAMP_ROAD_IN_THE_WAY);
			return;
		}
		plan.tiles.push_back({frame.first, back, false});
		return;
	}
	if (frame.Along(ask.target) < 0) frame.along = ReverseDiagDir(frame.along);
	PlanRampWay(plan, ask, frame, 0, frame.side);
}

/**
 * Plans the cut of a road that runs past the lane's first tile, so the lane bends off the motorway there.
 * @param plan The plan to add to.
 * @param frame The tiles beside the motorway.
 */
static void PlanRampCut(RampPlan &plan, const RampFrame &frame)
{
	const DiagDirection behind = ReverseDiagDir(frame.along);
	const RoadBits arm = DiagDirToRoadBits(behind);
	if (!RampRoadBits(frame.first).Any(arm)) return;
	const RoadGoal goal_behind = FollowRampRoad(frame.first, behind, RAMP_ROAD_REACH).goal;
	const RoadGoal goal_ahead = FollowRampRoad(frame.first, frame.along, RAMP_ROAD_REACH).goal;
	/* The lane leads only ahead, so a stop or another ramp behind loses its way out, and so does a road ahead that leads nowhere itself. */
	const bool strands_behind = goal_behind == RoadGoal::Stop || goal_behind == RoadGoal::Motorway;
	const bool strands_ahead = goal_behind == RoadGoal::Network && goal_ahead != RoadGoal::Network;
	if (strands_behind || strands_ahead) {
		RefuseRamp(plan, frame.first, STR_ERROR_RAMP_STRANDS_ROAD);
		return;
	}
	const TileIndex cut = frame.At(-1, 0);
	const RoadBits cut_bits = RampRoadBits(cut);
	const RoadBits cut_arm = DiagDirToRoadBits(frame.along);
	if (cut_bits.Any(cut_arm)) {
		if (!IsPlainRoad(cut)) {
			RefuseRamp(plan, cut, STR_ERROR_RAMP_CUT_IN_THE_WAY);
			return;
		}
		plan.cut = cut;
		plan.tiles.push_back({cut, cut_bits.Count() > 2 ? cut_arm : cut_bits, true});
	}
	plan.tiles.push_back({frame.first, arm, true});
}

/** Plans a ramp that leaves or joins by a lane alongside, then runs on to the road asked for. */
static void PlanLaneRamp(RampPlan &plan, const RampAsk &ask, const RampFrame &frame)
{
	const int target_along = frame.Along(ask.target);
	const bool in_lane = frame.Row(ask.target) == 0 && target_along < RAMP_LANE_TILES;
	if (target_along < 0 || (!in_lane && target_along < RAMP_LANE_TILES)) {
		RefuseRamp(plan, ask.target, STR_ERROR_RAMP_ROAD_BEHIND);
		return;
	}
	const RoadBits straight = AxisToRoadBits(DiagDirToAxis(frame.along));
	const RoadBits ramp_arm = DiagDirToRoadBits(ReverseDiagDir(frame.side));
	for (int k = 0; k < RAMP_LANE_TILES; k++) {
		const TileIndex tile = frame.At(k, 0);
		if (tile == INVALID_TILE || GetTileSlope(tile) != SLOPE_FLAT) {
			RefuseRamp(plan, tile, STR_ERROR_RAMP_LANE_FLAT);
			return;
		}
		const RoadBits bits = RampRoadBits(tile);
		if (bits.None()) continue;
		/* A square ramp already there has its arm on the first tile, which the lane keeps. */
		const RoadBits bits_wanted = k == 0 ? straight | ramp_arm : straight;
		if (!IsPlainRoad(tile) || (bits & ~bits_wanted).Any()) {
			RefuseRamp(plan, tile, STR_ERROR_RAMP_ROAD_IN_THE_WAY);
			return;
		}
		if (k > 0 && GetRoadOwner(tile, RoadTramType::Road) != _current_company) {
			RefuseRamp(plan, tile, STR_ERROR_RAMP_ROAD_NOT_YOURS);
			return;
		}
		const DisallowedRoadDirections one_way = GetDisallowedRoadDirections(tile);
		const DiagDirection flow = ask.entry ? ReverseDiagDir(frame.along) : frame.along;
		if (one_way.Any() && one_way != MotorwayDisallowedDirections(flow)) {
			RefuseRamp(plan, tile, STR_ERROR_RAMP_ROAD_ONE_WAY);
			return;
		}
	}

	PlanRampCut(plan, frame);
	if (plan.error != INVALID_STRING_ID) return;

	plan.tiles.push_back({frame.first, ramp_arm | DiagDirToRoadBits(frame.along), false});
	for (int k = 1; k < RAMP_LANE_TILES; k++) plan.tiles.push_back({frame.At(k, 0), straight, false});

	const TileIndex last = frame.At(RAMP_LANE_TILES - 1, 0);
	const RoadBits onward = RampRoadBits(last) & DiagDirToRoadBits(frame.along);
	if (in_lane || (onward.Any() && RoadLeadsTo(last, onward, ask.target))) {
		plan.end = in_lane ? frame.At(RAMP_LANE_TILES, 0) : ask.target;
		return;
	}
	PlanRampWay(plan, ask, frame, RAMP_LANE_TILES, frame.along);
}

/**
 * Plans the tiles of a ramp, reading the map alone: the road it cuts, its lane and the way to the road asked for. The
 * commands that lay them judge the rest (docs/ui/ramp-tool.md Blueprint).
 * @param ask The ramp.
 * @return The tiles in building order, or why there is no ramp.
 */
RampPlan PlanRamp(const RampAsk &ask)
{
	const RampSearchHold hold;
	RampPlan plan;
	const DiagDirection flow = MotorwayFlow(ask.join);
	if (flow == DiagDirection::Invalid) {
		RefuseRamp(plan, ask.join, STR_ERROR_MOTORWAY_JOIN_AT_RAMP);
		return plan;
	}
	/* A square ramp there can still become a lane. */
	if (MotorwayJoinSide(ask.join) != DiagDirection::Invalid && (ask.square || MotorwayPeelOut(ask.join) != DiagDirection::Invalid)) {
		RefuseRamp(plan, ask.join, STR_ERROR_RAMP_STANDS);
		return plan;
	}
	if (RampRoadBits(ask.target).None() || IsMotorwayRoadTile(ask.target)) {
		RefuseRamp(plan, ask.target, STR_ERROR_RAMP_DRAG_TO_ROAD);
		return plan;
	}
	const DiagDirection edge = AxisToDiagDir(OtherAxis(DiagDirToAxis(flow)));
	const int across = StepsToward(ask.join, ask.target, edge);
	if (across == 0) {
		RefuseRamp(plan, ask.target, STR_ERROR_RAMP_DRAG_TO_ROAD);
		return plan;
	}
	const DiagDirection side = across > 0 ? edge : ReverseDiagDir(edge);
	plan.out = ask.entry ? ReverseDiagDir(flow) : flow;
	const RampFrame frame{StepFrom(ask.join, side, 1), side, plan.out};
	if (frame.first == INVALID_TILE) {
		RefuseRamp(plan, ask.join, STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
		return plan;
	}
	const StringID join_error = MotorwayJoinError(ask.join, DiagDirToRoadBits(side), RoadTramType::Road, DRD_NONE);
	if (join_error != INVALID_STRING_ID) {
		RefuseRamp(plan, ask.join, join_error);
		return plan;
	}
	if (ask.square) {
		PlanSquareRamp(plan, ask, frame);
	} else {
		PlanLaneRamp(plan, ask, frame);
	}
	/* The motorway opens last, so no car turns onto a ramp half built. */
	if (plan.error == INVALID_STRING_ID) plan.tiles.push_back({ask.join, DiagDirToRoadBits(side), false});
	return plan;
}

/** Notes the tile that refuses a ramp, for the ghost of the drag that asked for it. */
static CommandCost RefusedAt(TileIndex tile, CommandCost &&refusal)
{
	if (refusal.GetTile() == INVALID_TILE && tile != INVALID_TILE) refusal.SetTile(tile);
	return std::move(refusal);
}

/** Lays a planned ramp with the road commands, or with an open trial writes it there. */
static CommandCost LayRamp(const RampAsk &ask, const RampPlan &plan, DoCommandFlags flags)
{
	CommandCost cost(ExpensesType::Construction);
	for (const RampTile &step : plan.tiles) {
		CommandCost ret = step.cut ? CutRoad(step.tile, flags, step.bits) :
				Command<Commands::BuildRoad>::Do(flags, step.tile, step.bits, ask.roadtype, DRD_NONE, TownID::Invalid(), BuildRoadFlags::None);
		if (ret.Failed()) {
			if (ret.GetErrorMessage() == STR_ERROR_ALREADY_BUILT) continue;
			return RefusedAt(step.tile, std::move(ret));
		}
		cost.AddCost(ret.GetCost());
	}
	if (ask.square) return cost;
	/* This follows the road on the map, so it runs once the slip is there. */
	CommandCost one_way = SetPeelOneWays(RampOneWays(ask.join, plan.end), flags);
	if (one_way.Failed()) return one_way;
	if (MotorwayPeelOut(ask.join) != plan.out) return RefusedAt(ask.join, CommandCost(STR_ERROR_RAMP_LANE_CLASH));
	return cost;
}

/**
 * Builds a ramp from a motorway to a road, or the other way round, with everything it needs. A test run lays it on the map
 * as a trial, so each step is judged and priced with the steps before it done.
 * @param flags Operation to perform.
 * @param join The motorway tile it leaves or enters.
 * @param target The road tile it runs to.
 * @param rt The road type of its new tiles.
 * @param entry Whether its traffic enters the motorway, else leaves it.
 * @param square Whether it meets the motorway square on, else by a lane alongside.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildRamp(DoCommandFlags flags, TileIndex join, TileIndex target, RoadType rt, bool entry, bool square)
{
	if (join >= Map::Size() || target >= Map::Size()) return CMD_ERROR;
	if (!Company::IsValidID(_current_company) || !ValParamRoadType(rt) || RoadTypeIsTram(rt) || IsMotorwayRoadType(rt)) return CMD_ERROR;

	const RampAsk ask{join, target, rt, entry, square};
	const RampSearchHold hold;
	if (flags.Test(DoCommandFlag::Execute)) {
		/* A nested Do with Execute skips the test pass, and a half-built ramp stays, so test it whole first. */
		SetTownRatingTestMode(true);
		CommandCost test = CmdBuildRamp(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute), join, target, rt, entry, square);
		SetTownRatingTestMode(false);
		if (test.Failed()) return test;
		return LayRamp(ask, PlanRamp(ask), flags);
	}

	RoadBuildTrial trial;
	const RampPlan plan = PlanRamp(ask);
	if (plan.error != INVALID_STRING_ID) return RefusedAt(plan.refused, CommandCost(plan.error));
	CommandCost cost = LayRamp(ask, plan, flags);
	if (cost.Failed()) return cost;
	if (plan.cut != INVALID_TILE) cost.SetResultData(plan.cut.base());
	trial.KeepForOuter();
	return cost;
}

/** The road tile that the ramp a test run of CmdBuildRamp laid cuts, or INVALID_TILE. */
TileIndex CutOfRamp(const CommandCost &built)
{
	return TileIndex{built.GetResultData<uint32_t>().value_or(INVALID_TILE.base())};
}

/** How far past a bridge head its road is followed to where a ramp can meet it. */
static constexpr int RAMP_PAST_HEAD_REACH = 8;

/**
 * The road tile past a road bridge's head that a ramp to the bridge runs to: the first that is not one-way, as a one-way
 * tile takes no junction.
 * @param head The bridge head.
 * @return The tile, or std::nullopt where the road does not run on straight to one.
 */
std::optional<TileIndex> RoadPastBridgeHead(TileIndex head)
{
	const DiagDirection away = ReverseDiagDir(GetTunnelBridgeDirection(head));
	TileIndex tile = head;
	for (int step = 0; step < RAMP_PAST_HEAD_REACH; step++) {
		tile = NextRoadTile(tile, away);
		if (tile == INVALID_TILE) return std::nullopt;
		if (IsNormalRoadTile(tile) && GetDisallowedRoadDirections(tile).None()) return tile;
		if (!IsNormalRoadTile(tile) && !IsTileType(tile, TileType::Station)) return std::nullopt;
		if (!RampRoadBits(tile).Any(DiagDirToRoadBits(away))) return std::nullopt;
	}
	return std::nullopt;
}

/** A road bridge's two heads. */
using BridgeHeads = std::array<TileIndex, 2>;

/** The road bridge that crosses over a straight motorway tile, or std::nullopt. */
static std::optional<BridgeHeads> RoadBridgeOver(TileIndex tile)
{
	const DiagDirection flow = MotorwayFlow(tile);
	if (flow == DiagDirection::Invalid || !IsNormalRoadTile(tile) || !IsBridgeAbove(tile) || GetBridgeAxis(tile) == DiagDirToAxis(flow)) return std::nullopt;
	const BridgeHeads heads = {GetNorthernBridgeEnd(tile), GetSouthernBridgeEnd(tile)};
	if (GetTunnelBridgeTransportType(heads[0]) != TransportType::Road || GetRoadTypeRoad(heads[0]) == INVALID_ROADTYPE || IsMotorwayRoadTile(heads[0])) return std::nullopt;
	return heads;
}

/** The carriageways that run along @p axis between two bridge heads, as a tile of each, from the first head on. */
static std::vector<TileIndex> CarriagewaysBetween(const BridgeHeads &heads, Axis axis)
{
	std::vector<TileIndex> carriageways;
	const DiagDirection inward = GetTunnelBridgeDirection(heads[0]);
	for (TileIndex tile = TileBeside(heads[0], inward); tile != heads[1] && tile != INVALID_TILE; tile = TileBeside(tile, inward)) {
		const DiagDirection flow = MotorwayFlow(tile);
		if (flow != DiagDirection::Invalid && DiagDirToAxis(flow) == axis) carriageways.push_back(tile);
	}
	return carriageways;
}

/** The side of a carriageway its traffic drives on, where a lone one takes its ramps. */
static DiagDirection MotorwayKerbSide(DiagDirection flow)
{
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	return ChangeDiagDir(flow, right ? DiagDirDiff::Right90 : DiagDirDiff::Left90);
}

/** The widest median between two carriageways that a road crosses on a bridge each. */
static constexpr int RAMP_MEDIAN_REACH = 8;

/**
 * Takes in the bridge over the other carriageway, where a wide median puts each under a bridge of its own.
 * @param[in,out] heads The bridge over one carriageway, widened to the outer heads of both.
 * @param under The carriageway's tile under it.
 */
static void TakeInOtherCarriageway(BridgeHeads &heads, TileIndex under)
{
	const DiagDirection flow = MotorwayFlow(under);
	const DiagDirection median = ReverseDiagDir(MotorwayKerbSide(flow));
	const uint end = GetTunnelBridgeDirection(heads[1]) == median ? 0 : 1;
	if (ReverseDiagDir(GetTunnelBridgeDirection(heads[end])) != median) return;
	TileIndex tile = heads[end];
	for (int step = 0; step <= RAMP_MEDIAN_REACH; step++) {
		tile = NextRoadTile(tile, median);
		if (tile == INVALID_TILE) return;
		if (!IsBridgeTile(tile) || GetTunnelBridgeDirection(tile) != median) continue;
		const TileIndex far_head = GetOtherBridgeEnd(tile);
		const std::vector<TileIndex> carriageways = CarriagewaysBetween({tile, far_head}, DiagDirToAxis(flow));
		if (carriageways.size() == 1 && MotorwayFlow(carriageways.front()) == ReverseDiagDir(flow)) heads[end] = far_head;
		return;
	}
}

/** How far from a crossing the cursor still picks it. */
static constexpr int RAMP_CROSSING_REACH = 5;

/**
 * Finds the road bridge over a motorway nearest to @p spot, for the ramps at its corners.
 * @param spot The tile pointed at.
 * @return The crossing, or std::nullopt with none near.
 */
std::optional<RampCrossing> FindRampCrossing(TileIndex spot)
{
	std::optional<BridgeHeads> heads;
	uint nearest = UINT_MAX;
	Axis axis = Axis::X;
	for (int dy = -RAMP_CROSSING_REACH; dy <= RAMP_CROSSING_REACH; dy++) {
		for (int dx = -RAMP_CROSSING_REACH; dx <= RAMP_CROSSING_REACH; dx++) {
			const TileIndex tile = TileAddWrap(spot, dx, dy);
			if (tile == INVALID_TILE) continue;
			const uint distance = DistanceManhattan(spot, tile);
			if (distance >= nearest) continue;
			const std::optional<BridgeHeads> bridge = RoadBridgeOver(tile);
			if (!bridge.has_value()) continue;
			heads = bridge;
			nearest = distance;
			axis = DiagDirToAxis(MotorwayFlow(tile));
		}
	}
	if (!heads.has_value()) return std::nullopt;

	std::vector<TileIndex> carriageways = CarriagewaysBetween(*heads, axis);
	if (carriageways.size() == 1) {
		TakeInOtherCarriageway(*heads, carriageways.front());
		carriageways = CarriagewaysBetween(*heads, axis);
	}
	RampCrossing crossing;
	for (uint end = 0; end < heads->size(); end++) {
		RampCrossing::Side &side = crossing.sides[end];
		const DiagDirection outward = ReverseDiagDir(GetTunnelBridgeDirection((*heads)[end]));
		side.target = RoadPastBridgeHead((*heads)[end]).value_or(INVALID_TILE);
		side.under = end == 0 ? carriageways.front() : carriageways.back();
		side.flow = MotorwayFlow(side.under);
		side.outward = outward;
		/* A lone carriageway takes ramps on the side its traffic drives on. */
		side.open = carriageways.size() > 1 || MotorwayKerbSide(side.flow) == outward;
	}
	return crossing;
}

/** The corner of a crossing that @p spot points at. The bridge's own line counts as the exit's. */
uint RampCornerAt(const RampCrossing &crossing, TileIndex spot)
{
	auto off = [&](const RampCrossing::Side &side) { return side.open ? std::abs(StepsToward(side.under, spot, side.outward) - 1) : INT_MAX; };
	const uint end = off(crossing.sides[1]) < off(crossing.sides[0]) ? 1 : 0;
	const RampCrossing::Side &side = crossing.sides[end];
	const bool entry = StepsToward(side.under, spot, side.flow) > 0;
	return 2 * end + (entry ? 1 : 0);
}

/** How far from the bridge a corner's ramp joins, in the order tried: far enough for a lane and the step out to the road, then nearer, then further. */
static constexpr std::array<int, 8> RAMP_CORNER_STEPS = {6, 5, 7, 8, 9, 10, 11, 12};

/** How far from the bridge a corner's ramp is looked for. */
static constexpr int RAMP_CORNER_REACH = 32;

/** Whether a corner has a ramp already: one whose slip leads to its road, or to the junction that road leads to. */
static bool IsRampCornerBuilt(const RampCrossing::Side &side, DiagDirection behind)
{
	const TileIndex road_junction = FollowRampRoad(side.target, side.outward, RAMP_ROAD_REACH).junction;
	const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(side.outward));
	for (int k = 1; k <= RAMP_CORNER_REACH; k++) {
		const TileIndex join = StepFrom(side.under, behind, k);
		if (join == INVALID_TILE) return false;
		if (MotorwayJoinSide(join) != side.outward) continue;
		const DiagDirection out = MotorwayPeelOut(join);
		if (out != DiagDirection::Invalid && out != ReverseDiagDir(behind)) continue;
		const TileIndex slip = StepFrom(join, side.outward, 1);
		const RoadBits bits = RampRoadBits(slip);
		for (const DiagDirection dir : ALL_DIRECTIONS) {
			if (DiagDirToRoadBits(dir) == back || !bits.Any(DiagDirToRoadBits(dir))) continue;
			const TileIndex slip_junction = FollowRampRoad(slip, dir, RAMP_ROAD_REACH).junction;
			if (slip_junction != INVALID_TILE && (slip_junction == side.target || slip_junction == road_junction)) return true;
		}
	}
	return false;
}

/**
 * Finds the ramp that fits each corner of a crossing, laying each on the open trial so the next one sees it.
 * @param crossing The crossing.
 * @param rt The road type of the ramps.
 * @param corners The corners asked for, as a bit each.
 * @return Each of those that has a carriageway, with its state.
 */
std::vector<RampCorner> PlanRampCorners(const RampCrossing &crossing, RoadType rt, uint corners)
{
	std::vector<RampCorner> planned;
	for (uint corner = 0; corner < RAMP_CORNERS; corner++) {
		const RampCrossing::Side &side = crossing.sides[corner / 2];
		if (!HasBit(corners, corner) || !side.open) continue;
		const bool entry = corner % 2 == 1;
		const DiagDirection behind = entry ? side.flow : ReverseDiagDir(side.flow);
		RampCorner &result = planned.emplace_back();
		result.corner = corner;
		result.error = CommandCost(STR_ERROR_RAMP_NO_ROAD_PAST_BRIDGE);
		result.ask = {side.under, side.target, rt, entry, false};
		if (side.target == INVALID_TILE) continue;
		if (IsRampCornerBuilt(side, behind)) {
			result.state = RampCornerState::Built;
			result.error = CommandCost(STR_ERROR_RAMP_CORNER_BUILT);
			continue;
		}
		result.error = CommandCost(STR_ERROR_TOO_CLOSE_TO_EDGE_OF_MAP);
		const RampSearchHold hold;
		for (const int steps : RAMP_CORNER_STEPS) {
			const TileIndex join = StepFrom(side.under, behind, steps);
			if (join == INVALID_TILE) continue;
			const RampAsk ask{join, side.target, rt, entry, false};
			const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildRamp>()).Set(DoCommandFlag::QueryCost);
			CommandCost ret = Command<Commands::BuildRamp>::Do(flags, join, side.target, rt, entry, false);
			const bool fits = ret.Succeeded();
			/* The first place on the map is the one the player points at, so its reason is the one to give. */
			if (fits || result.ask.join == side.under) {
				result.ask = ask;
				result.cut = CutOfRamp(ret);
				result.error = std::move(ret);
			}
			if (!fits) continue;
			result.state = RampCornerState::Free;
			break;
		}
	}
	return planned;
}

/** Finds the ramps at the corners asked for, with vehicles unseen as the ghost does, and puts the map back. */
static std::vector<RampCorner> FindCornerRamps(const RampCrossing &crossing, RoadType rt, uint corners)
{
	const RoadBuildTrial trial(RoadBuildTrial::Vehicles::Ignore);
	SetTownRatingTestMode(true);
	std::vector<RampCorner> planned = PlanRampCorners(crossing, rt, corners);
	SetTownRatingTestMode(false);
	return planned;
}

/** Builds the ramps of @p planned one after another, or with an open trial lays them there. */
static CommandCost LayCornerRamps(const std::vector<RampCorner> &planned, DoCommandFlags flags)
{
	CommandCost cost(ExpensesType::Construction);
	for (const RampCorner &corner : planned) {
		CommandCost ret = Command<Commands::BuildRamp>::Do(flags, corner.ask.join, corner.ask.target, corner.ask.roadtype, corner.ask.entry, corner.ask.square);
		if (ret.Failed()) return ret;
		cost.AddCost(ret.GetCost());
	}
	return cost;
}

/**
 * Builds the ramps at the corners of a road bridge over a motorway, one after another on the same map, in one price.
 * @param flags Operation to perform.
 * @param spot A tile near the crossing.
 * @param rt The road type of the ramps.
 * @param corners The corners to build, as a bit each. Any that does not fit refuses them all.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildCrossingRamps(DoCommandFlags flags, TileIndex spot, RoadType rt, uint8_t corners)
{
	if (spot >= Map::Size() || corners == 0 || corners >= 1U << RAMP_CORNERS) return CMD_ERROR;
	if (!Company::IsValidID(_current_company) || !ValParamRoadType(rt) || RoadTypeIsTram(rt) || IsMotorwayRoadType(rt)) return CMD_ERROR;
	const std::optional<RampCrossing> crossing = FindRampCrossing(spot);
	if (!crossing.has_value()) return CommandCost(STR_ERROR_RAMP_NO_CROSSING);

	std::vector<RampCorner> planned = FindCornerRamps(*crossing, rt, corners);
	if (planned.size() != CountBits(corners)) return CommandCost(STR_ERROR_RAMP_NO_CARRIAGEWAY);
	for (RampCorner &corner : planned) {
		if (corner.state != RampCornerState::Free) return std::move(corner.error);
	}
	{
		RoadBuildTrial trial;
		SetTownRatingTestMode(true);
		CommandCost test = LayCornerRamps(planned, DoCommandFlags{flags}.Reset(DoCommandFlag::Execute));
		SetTownRatingTestMode(false);
		if (!flags.Test(DoCommandFlag::Execute) && test.Succeeded()) trial.KeepForOuter();
		if (!flags.Test(DoCommandFlag::Execute) || test.Failed()) return test;
	}
	return LayCornerRamps(planned, flags);
}
