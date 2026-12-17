/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file aircraft_modular.cpp The mover of planes at modular airports: taxi paths over held pieces, stands, the runway and the holding loop. */

#include "stdafx.h"
#include "aircraft_modular.h"
#include "airport_look.h"
#include "airport_modular.h"
#include "command_func.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "core/math_func.hpp"
#include "direction_func.h"
#include "infrastructure_func.h"
#include "map_func.h"
#include "settings_type.h"
#include "station_base.h"
#include "station_map.h"
#include "tile_map.h"
#include "vehicle_cmd.h"
#include "vehicle_func.h"
#include "window_func.h"
#include "widgets/vehicle_widget.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <span>
#include "peeps/peep.h"

#include "safeguards.h"

static constexpr int CIRCUIT_ENTRY_TILES = 28;   ///< How far before the threshold the holding loop starts.
static constexpr int CIRCUIT_GATE_TILES = 12;    ///< How far before the threshold a plane asks to land.
static constexpr int CIRCUIT_WIDTH_TILES = 8;    ///< How far to the side the loop's way back runs.
static constexpr uint8_t CRASH_CHECK_TILES = 4;  ///< How far down the runway a landing can still go wrong.
static constexpr uint8_t GROUND_RETRY_TICKS = 8; ///< A plane waiting on the ground looks for a way again this often.

/** Whether the mover runs for the second time this tick: Aircraft::Tick runs it twice with the same tick_counter. */
static bool _modular_second_step = false;

/** Whether a plane that waits looks again this step: once every @p period ticks, on the tick's first step only. */
static bool IsRetryStep(const Aircraft *v, uint period)
{
	return !_modular_second_step && v->tick_counter % period == 0;
}
static constexpr int CLIMB_OUT_PIXELS = 32;      ///< How far past the runway's end a climbing plane lets the runway go.

/** The legs of the holding loop, the values of Aircraft::mod_leg. */
enum ModularLeg : uint8_t {
	LEG_INBOUND, ///< From anywhere to the loop's start, at flight level.
	LEG_GATE,    ///< Along the runway's axis to the gate, where the plane asks to land.
	LEG_SIDE,    ///< Turned away, out to the side.
	LEG_BACK,    ///< Back past the airport.
	LEG_ENTRY,   ///< In to the loop's start again.
};

/** What a search over the taxiways ends at. */
enum class TaxiGoal : uint8_t {
	Stand,     ///< A stand, entered nose first from the taxiway behind it.
	Hangar,    ///< A hangar, entered through its door.
	HoldShort, ///< A taxiway tile next to a runway the plane can take off from.
};

/** How a plane gets onto a runway to take off, in the order it looks for a way. */
enum class TakeoffEntry : uint8_t {
	IntoWind, ///< From a taxiway that leaves enough runway ahead, into the wind.
	Downwind, ///< From a taxiway that leaves enough runway ahead the other way.
	Backtaxi, ///< From any taxiway, then back along the runway until enough of it lies ahead into the wind.
};
static constexpr std::initializer_list<TakeoffEntry> TAKEOFF_ENTRIES = {TakeoffEntry::IntoWind, TakeoffEntry::Downwind, TakeoffEntry::Backtaxi};

/** What a search over the taxiways looks for. */
struct TaxiSearch {
	TaxiGoal goal;
	bool free_only;                              ///< Whether held tiles block the way and a held stand is no goal.
	TileIndex own = INVALID_TILE;                ///< A held tile that does not block, the one under the plane that asks.
	uint8_t need = MODULAR_RUNWAY_MIN_LENGTH;    ///< For a place to hold short, the runway tiles the plane needs.
	TakeoffEntry entry = TakeoffEntry::Backtaxi; ///< For a place to hold short, how the plane gets onto the runway.
};

/** A takeoff as planned from the taxiway tile beside the runway. */
struct TakeoffPlan {
	const ModularRunway *runway;
	DiagDirection roll; ///< The way the plane rolls.
	uint entry;         ///< Where the plane comes onto the runway, in tiles along the roll.
	uint start;         ///< Where the roll starts, in tiles along the roll. Before the entry when the plane taxis back first.
};

static bool IsPieceOf(const Station *st, TileIndex tile, AirportPiece kind)
{
	return IsValidTile(tile) && IsAirportPieceTile(tile, kind) && GetStationIndex(tile) == st->index;
}

static int StepTowards(int from, int to)
{
	return from + (to > from) - (to < from);
}

static bool Contains(const std::vector<TileIndex> &tiles, TileIndex tile)
{
	return std::ranges::find(tiles, tile) != tiles.end();
}

/** The tile a plane rolling @p roll down @p runway crosses after @p index others. */
static TileIndex RunwayRollTile(const ModularRunway &runway, DiagDirection roll, uint index)
{
	return runway.Tile(roll == runway.Forward() ? index : runway.length - 1 - index);
}

/** The place of @p tile along @p runway counted the way a plane rolls. The tile lies on the runway. */
static uint RunwayRollIndexOf(const ModularRunway &runway, DiagDirection roll, TileIndex tile)
{
	const int index = runway.IndexOf(tile);
	return roll == runway.Forward() ? index : runway.length - 1 - index;
}

/** Whether the piece of @p st on @p tile and the one beside it across @p edge both meet that edge, so a plane passes between them. */
static bool IsJoinedAcross(TileIndex tile, DiagDirection edge)
{
	const TileIndex beside = TileAddByDiagDir(tile, edge);
	return IsValidTile(beside) && IsModularAirportTile(beside) && AirportPieceHasEdge(tile, edge) && AirportPieceHasEdge(beside, ReverseDiagDir(edge));
}

/** The taxiway of @p st beside @p tile across @p edge when the two join there, as behind a stand or before a door, else INVALID_TILE. */
static TileIndex JoinedTaxiway(const Station *st, TileIndex tile, DiagDirection edge)
{
	const TileIndex beside = TileAddByDiagDir(tile, edge);
	return IsPieceOf(st, beside, AirportPiece::Taxiway) && IsJoinedAcross(tile, edge) ? beside : INVALID_TILE;
}

/** The compass point of a step of @p dx and @p dy, each -1, 0 or 1 and not both 0. */
static Direction StepDirection(int dx, int dy)
{
	static constexpr Direction DIRECTIONS[3][3] = {
		{Direction::N, Direction::NE, Direction::E},
		{Direction::NW, Direction::Invalid, Direction::SE},
		{Direction::W, Direction::SW, Direction::S},
	};
	return DIRECTIONS[dx + 1][dy + 1];
}

/** The heading of a plane rolling @p roll along the runway its threshold or roll start @p tile lies on. */
static Direction RollHeadingAt(TileIndex tile, DiagDirection roll)
{
	const bool diagonal = tile != INVALID_TILE && IsModularAirportTile(tile) && IsDiagonalAirportPiece(tile);
	return RollHeading(diagonal, roll);
}

static uint8_t RunwayNeed(const Aircraft *v)
{
	return GetAircraftRunwayNeed(v->engine_type);
}

/**
 * The runway with a piece on @p tile.
 * @param st The airport's station.
 * @param tile The tile.
 * @param roll The way a plane rolls along it, which picks one of the two runways of a crossing. INVALID takes the first.
 * @return The runway, or nullptr.
 */
static const ModularRunway *RunwayAt(const Station *st, TileIndex tile, DiagDirection roll = DiagDirection::Invalid)
{
	if (!IsPieceOf(st, tile, AirportPiece::Runway)) return nullptr;

	const bool pick_axis = IsValidDiagDirection(roll) && !IsDiagonalAirportPiece(tile) && IsRunwayCrossing(tile);
	for (const ModularRunway &runway : st->airport.modular.runways) {
		if (runway.IndexOf(tile) < 0) continue;
		if (pick_axis && DiagDirToAxis(runway.Forward()) != DiagDirToAxis(roll)) continue;
		return &runway;
	}
	return nullptr;
}

/**
 * The runways that take turns with @p runway: itself and each runway joined to it through crossings, since a plane on one holds the other's crossing tile.
 * Turns per runway alone let a stream of landers on one shut out the planes waiting on the other.
 * @param st The airport's station.
 * @param runway The runway.
 * @return The runways in the airport's order, so the first one's landed-last bit decides the group's turn.
 */
static std::vector<const ModularRunway *> RunwayTurnGroup(const Station *st, const ModularRunway &runway)
{
	std::vector<const ModularRunway *> group{&runway};
	for (size_t i = 0; i < group.size(); i++) {
		const ModularRunway &member = *group[i];
		if (member.IsDiagonal()) continue;
		for (uint index = 0; index < member.length; index++) {
			const TileIndex tile = member.Tile(index);
			if (!IsRunwayCrossing(tile)) continue;
			const DiagDirection across = AxisToDiagDir(OtherAxis(DiagDirToAxis(member.Forward())));
			const ModularRunway *other = RunwayAt(st, tile, across);
			if (other != nullptr && std::ranges::find(group, other) == group.end()) group.push_back(other);
		}
	}
	/* The runways share one vector, so pointer order is the airport's order. */
	std::ranges::sort(group, std::less<const ModularRunway *>{});
	return group;
}

/** Whether a plane landed last in a turn group. A new runway piece or a joined runway can disagree with the others until the next hold, so only the first one counts. */
static bool HasGroupLandedLast(const std::vector<const ModularRunway *> &group)
{
	return HasRunwayLandedLast(group.front()->start);
}

static bool IsRunwayFree(const ModularRunway &runway)
{
	for (uint i = 0; i < runway.length; i++) {
		if (HasAirportPieceReservation(runway.Tile(i))) return false;
	}
	return true;
}

/**
 * How a plane on a taxiway tile takes off from a runway beside it.
 * @param st The airport's station.
 * @param here The taxiway tile.
 * @param need The runway tiles the plane needs.
 * @param kind How the plane gets onto the runway.
 * @return The takeoff, or nothing when no runway beside the tile allows one of that kind.
 */
static std::optional<TakeoffPlan> PlanTakeoff(const Station *st, TileIndex here, uint8_t need, TakeoffEntry kind)
{
	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		if (!IsJoinedAcross(here, dir)) continue;
		const TileIndex entry = TileAddByDiagDir(here, dir);
		const ModularRunway *runway = RunwayAt(st, entry);
		if (runway == nullptr || runway->Tiles() < need) continue;

		const DiagDirection wind_roll = GetRunwayWindRoll(*runway);
		const DiagDirection roll = kind == TakeoffEntry::Downwind ? ReverseDiagDir(wind_roll) : wind_roll;
		const uint index = RunwayRollIndexOf(*runway, roll, entry);
		const uint last_start = runway->length - runway->PiecesFor(need);
		if (index > last_start && kind != TakeoffEntry::Backtaxi) continue;
		return TakeoffPlan{runway, roll, index, std::min(index, last_start)};
	}
	return std::nullopt;
}

/**
 * Where a search that reached a taxiway tile ends.
 * @param st The airport's station.
 * @param tile The taxiway tile.
 * @param search What the search looks for.
 * @return The stand or hangar beside the tile, the tile itself for a place to hold short, or INVALID_TILE.
 */
static TileIndex TaxiGoalBeside(const Station *st, TileIndex tile, const TaxiSearch &search)
{
	if (search.goal == TaxiGoal::HoldShort) return PlanTakeoff(st, tile, search.need, search.entry).has_value() ? tile : INVALID_TILE;

	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		if (!IsJoinedAcross(tile, dir)) continue;
		const TileIndex beside = TileAddByDiagDir(tile, dir);
		if (search.goal == TaxiGoal::Hangar) {
			if (IsPieceOf(st, beside, AirportPiece::Hangar) && GetAirportPieceDirection(beside) == ReverseDiagDir(dir)) return beside;
			continue;
		}
		if (!IsPieceOf(st, beside, AirportPiece::Stand) || GetAirportPieceDirection(beside) != dir) continue;
		if (search.free_only && HasAirportPieceReservation(beside)) continue;
		return beside;
	}
	return INVALID_TILE;
}

/**
 * The shortest way over taxiway tiles from one of some tiles to a goal, passing only edges both pieces meet. A way crosses a straight runway
 * only straight over, from a taxiway tile to the one opposite, never a diagonal runway and never two runways side by side in one go.
 * @param st The airport's station.
 * @param sources The taxiway tiles to start from, the preferred first.
 * @param search What to reach, and what blocks the way.
 * @return The tiles from a source to the goal, a stand or hangar last, or nothing when there is no way.
 */
static std::vector<TileIndex> FindTaxiPath(const Station *st, std::span<const TileIndex> sources, const TaxiSearch &search)
{
	const TileArea &area = st->airport;
	const auto cell = [&](TileIndex tile) { return (TileY(tile) - TileY(area.tile)) * area.w + (TileX(tile) - TileX(area.tile)); };
	const auto passable = [&](TileIndex tile) {
		return IsPieceOf(st, tile, AirportPiece::Taxiway) && (!search.free_only || tile == search.own || !HasAirportPieceReservation(tile));
	};

	/* The tile each reached tile was reached from, a source from itself. A step of two tiles crosses the runway tile between them. */
	std::vector<TileIndex> parent(area.w * area.h, INVALID_TILE);
	std::vector<TileIndex> queue;
	const auto reach = [&](TileIndex tile, TileIndex from) {
		if (!passable(tile) || parent[cell(tile)] != INVALID_TILE) return;
		parent[cell(tile)] = from;
		queue.push_back(tile);
	};
	for (TileIndex source : sources) reach(source, source);

	for (size_t head = 0; head < queue.size(); head++) {
		const TileIndex tile = queue[head];
		const TileIndex end = TaxiGoalBeside(st, tile, search);
		if (end != INVALID_TILE) {
			std::vector<TileIndex> path;
			if (end != tile) path.push_back(end);
			for (TileIndex back = tile; ; ) {
				path.push_back(back);
				const TileIndex from = parent[cell(back)];
				if (from == back) break;
				if (DistanceManhattan(from, back) == 2) path.push_back(TileAddByDiagDir(from, DiagdirBetweenTiles(from, back)));
				back = from;
			}
			std::ranges::reverse(path);
			return path;
		}

		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			if (!IsJoinedAcross(tile, dir)) continue;
			const TileIndex beside = TileAddByDiagDir(tile, dir);
			if (!IsPieceOf(st, beside, AirportPiece::Runway)) {
				reach(beside, tile);
				continue;
			}
			/* A held runway does not block the way: the plane waits in front of it until it is free. */
			if (!IsDiagonalAirportPiece(beside) && IsJoinedAcross(beside, dir)) reach(TileAddByDiagDir(beside, dir), tile);
		}
	}
	return {};
}

/**
 * The way of a landing plane: down the runway until it has slowed, off onto a taxiway beside the runway, then over taxiways to a stand or a hangar.
 * @param st The airport's station.
 * @param runway The runway landed on, at least as long as the plane needs.
 * @param roll The way the plane rolls down it.
 * @param goal A stand or a hangar.
 * @param free_only Whether held tiles block the way.
 * @param need The runway tiles the plane needs: it turns off at the last of them or later.
 * @param backtaxi Whether the plane can also turn round where it has slowed and taxi back along the runway to a taxiway it passed.
 * @return The tiles from the threshold on, or nothing when there is no way.
 */
static std::vector<TileIndex> FindLandingRoute(const Station *st, const ModularRunway &runway, DiagDirection roll, TaxiGoal goal, bool free_only, uint8_t need, bool backtaxi)
{
	std::vector<TileIndex> exits;
	std::vector<uint> rolled;
	const DiagDirection side = ChangeDiagDir(roll, DiagDirDiff::Right90);
	const auto add_exits = [&](uint index) {
		const TileIndex tile = RunwayRollTile(runway, roll, index);
		for (const DiagDirection edge : {side, ReverseDiagDir(side), roll, ReverseDiagDir(roll)}) {
			const TileIndex exit = JoinedTaxiway(st, tile, edge);
			if (exit == INVALID_TILE) continue;
			exits.push_back(exit);
			rolled.push_back(index);
		}
	};

	const uint slowed = std::max<uint>(runway.PiecesFor(need), 1) - 1;
	for (uint i = slowed; i < runway.length; i++) add_exits(i);
	if (backtaxi) {
		for (uint i = slowed; i-- > 0;) add_exits(i);
	}

	const std::vector<TileIndex> taxi = FindTaxiPath(st, exits, {goal, free_only});
	if (taxi.empty()) return {};

	const uint exit = rolled[std::ranges::find(exits, taxi.front()) - exits.begin()];
	std::vector<TileIndex> route;
	for (uint i = 0; i <= std::max(exit, slowed); i++) route.push_back(RunwayRollTile(runway, roll, i));
	for (uint i = slowed; i-- > exit;) route.push_back(RunwayRollTile(runway, roll, i));
	route.insert(route.end(), taxi.begin(), taxi.end());
	return route;
}

/** A landing as planned for a runway, whatever is held right now. */
struct LandingPlan {
	DiagDirection roll;           ///< The way the plane rolls.
	bool backtaxi;                ///< Whether it turns round on the runway and taxis back to leave it.
	std::vector<TileIndex> route; ///< Its way from the threshold to a stand or a hangar.
};

/**
 * How a plane lands on a runway: into the wind when a taxiway leaves the runway past its roll, else the other way, else into the wind and back along the runway.
 * @param st The airport's station.
 * @param runway The runway, at least as long as the plane needs.
 * @param need The runway tiles the plane needs.
 * @param goal A stand or a hangar.
 * @return The landing, or nothing when no taxiway joins the runway to the goal.
 */
static std::optional<LandingPlan> PlanLanding(const Station *st, const ModularRunway &runway, uint8_t need, TaxiGoal goal)
{
	const DiagDirection wind_roll = GetRunwayWindRoll(runway);
	for (const auto &[roll, backtaxi] : {std::pair{wind_roll, false}, std::pair{ReverseDiagDir(wind_roll), false}, std::pair{wind_roll, true}}) {
		std::vector<TileIndex> route = FindLandingRoute(st, runway, roll, goal, false, need, backtaxi);
		if (!route.empty()) return LandingPlan{roll, backtaxi, std::move(route)};
	}
	return std::nullopt;
}

/** Whether taxiways join a runway to a stand or a hangar, whatever is held right now. */
static bool IsRunwayJoined(const Station *st, const ModularRunway &runway, TaxiGoal goal)
{
	return !FindLandingRoute(st, runway, runway.Forward(), goal, false, runway.Tiles(), true).empty();
}

/** How many times longer a slice of loading takes at a remote stand, where an apron bus carries the passengers out. */
static constexpr int REMOTE_STAND_LOAD_TICKS_FACTOR = 2;

/** @p ticks for a loading slice of @p front, stretched when it stands at a remote stand of a modular airport. */
int RemoteStandLoadTicks(const Vehicle *front, int ticks)
{
	if (front->type != VehicleType::Aircraft) return ticks;
	const Aircraft *plane = Aircraft::From(front);
	if (plane->mod_phase != ModularPhase::Stand || !IsAirportPieceTile(plane->tile, AirportPiece::Stand)) return ticks;
	return IsRemoteStand(plane->tile) ? ticks * REMOTE_STAND_LOAD_TICKS_FACTOR : ticks;
}

/**
 * The longest runway of a modular airport that planes can land on, reach a stand or a hangar from and leave again, whatever is held right now.
 * @param st The airport's station.
 * @param hangar Whether the way leads to a hangar's door, else to a stand.
 * @return Its length in whole tiles, or 0 when no runway of the shortest length is joined that way over taxiways.
 */
uint8_t ModularAirportLongestRunway(const Station *st, bool hangar)
{
	const TaxiGoal goal = hangar ? TaxiGoal::Hangar : TaxiGoal::Stand;
	uint8_t longest = 0;
	for (const ModularRunway &runway : st->airport.modular.runways) {
		const uint8_t tiles = runway.Tiles();
		if (tiles < MODULAR_RUNWAY_MIN_LENGTH || tiles <= longest) continue;
		if (IsRunwayJoined(st, runway, goal)) longest = tiles;
	}
	return longest;
}

/** Whether planes can land on @p runway and taxi to a stand from it, whatever is held right now. */
bool IsModularRunwayLandable(const Station *st, const ModularRunway &runway)
{
	return runway.Tiles() >= MODULAR_RUNWAY_MIN_LENGTH && IsRunwayJoined(st, runway, TaxiGoal::Stand);
}

/**
 * The pieces of a modular airport that planes cannot use, for the airport toolbar's marks. It reads the map only, whatever is held,
 * and runs on the client that draws.
 * @param st The airport's station.
 * @return Stands and hangars with no taxiway way to a runway of the shortest length, and runway ends a roll cannot start from.
 */
ModularAirportReach GetModularAirportReach(const Station *st)
{
	ModularAirportReach reach;
	const ModularAirportPieces &pieces = st->airport.modular;
	const auto reaches_runway = [&](TileIndex taxi) {
		if (!IsPieceOf(st, taxi, AirportPiece::Taxiway)) return false;
		const std::array<TileIndex, 1> sources = {taxi};
		const TaxiSearch search{TaxiGoal::HoldShort, false, INVALID_TILE, MODULAR_RUNWAY_MIN_LENGTH, TakeoffEntry::Backtaxi};
		return !FindTaxiPath(st, sources, search).empty();
	};
	for (TileIndex stand : pieces.stands) {
		if (!reaches_runway(JoinedTaxiway(st, stand, ReverseDiagDir(GetAirportPieceDirection(stand))))) reach.unreached.push_back(stand);
	}
	for (TileIndex hangar : pieces.hangars) {
		if (!reaches_runway(JoinedTaxiway(st, hangar, GetAirportPieceDirection(hangar)))) reach.unreached.push_back(hangar);
	}

	/* A takeoff without taxiing back needs a taxiway at least the shortest roll from where it ends, as PlanTakeoff counts. */
	for (const ModularRunway &runway : pieces.runways) {
		if (runway.Tiles() < MODULAR_RUNWAY_MIN_LENGTH) continue;
		const uint shortest = runway.PiecesFor(MODULAR_RUNWAY_MIN_LENGTH);
		bool forward_rolls = false;
		bool back_rolls = false;
		for (uint i = 0; i < runway.length; i++) {
			const TileIndex tile = runway.Tile(i);
			bool joined = false;
			for (DiagDirection edge = DiagDirection::Begin; edge < DiagDirection::End; edge++) joined |= JoinedTaxiway(st, tile, edge) != INVALID_TILE;
			if (!joined) continue;
			if (i + shortest <= runway.length) forward_rolls = true;
			if (i + 1 >= shortest) back_rolls = true;
		}
		if (!forward_rolls) reach.one_way.push_back(runway.start);
		if (!back_rolls) reach.one_way.push_back(runway.Tile(runway.length - 1));
	}
	std::ranges::sort(reach.unreached);
	std::ranges::sort(reach.one_way);
	return reach;
}

/** Whether a plane holds a tile of its path by itself. A hangar takes any number of planes and is never held, and a runway is held only as a whole, through the plane's runway block. */
static bool IsHeldByPath(TileIndex tile)
{
	if (!IsModularAirportTile(tile)) return false;

	const AirportPiece kind = GetAirportPieceKind(tile);
	return kind != AirportPiece::Hangar && kind != AirportPiece::Runway;
}

static void LetGoPathTile(TileIndex tile)
{
	if (IsHeldByPath(tile)) SetAirportPieceReservation(tile, false);
}

static void HoldPath(Aircraft *v, std::vector<TileIndex> &&path)
{
	v->mod_path = std::move(path);
	for (TileIndex tile : v->mod_path) {
		if (IsHeldByPath(tile)) SetAirportPieceReservation(tile, true);
	}
}

/**
 * Gives a plane a whole runway, and notes whether it lands, for the turns planes take.
 * @param v The plane.
 * @param st The airport's station.
 * @param runway The runway, which no plane holds.
 * @param landing Whether the plane lands on it. A plane on the ground takes off from it or taxis across it.
 */
static void HoldRunway(Aircraft *v, const Station *st, const ModularRunway &runway, bool landing)
{
	v->mod_runway.clear();
	for (uint i = 0; i < runway.length; i++) v->mod_runway.push_back(runway.Tile(i));
	for (TileIndex tile : v->mod_runway) SetAirportPieceReservation(tile, true);
	for (const ModularRunway *member : RunwayTurnGroup(st, runway)) {
		for (uint i = 0; i < member->length; i++) SetRunwayLandedLast(member->Tile(i), landing);
	}
}

static void LetGoRunway(Aircraft *v)
{
	for (TileIndex tile : v->mod_runway) {
		if (IsAirportPieceTile(tile, AirportPiece::Runway)) SetAirportPieceReservation(tile, false);
	}
	v->mod_runway.clear();
}

/** Sets the classic state nearest to what the plane does, which windows, sounds and NewGRFs read. */
static void SetState(Aircraft *v, uint8_t state)
{
	if (v->state == state) return;
	v->state = state;
	v->UpdateDeltaXY();
	UpdateAircraftCache(v);
}

/**
 * Lets go of every piece a plane holds, as when it is sold or leaves the ground.
 * @param v The plane.
 */
void ReleaseModularAircraftHold(Aircraft *v)
{
	for (TileIndex tile : v->mod_path) LetGoPathTile(tile);
	v->mod_path.clear();
	LetGoRunway(v);
}

/**
 * Leaves a plane that crashes only the pieces its wreck lies on, until the wreck is cleared away.
 * @param v The plane, not yet marked as crashed.
 */
void ModularAircraftCrashed(Aircraft *v)
{
	switch (v->mod_phase) {
		case ModularPhase::Taxi:
		case ModularPhase::Pushback:
		case ModularPhase::Stand:
		case ModularPhase::Roll:
		case ModularPhase::Rollout:
			break;

		case ModularPhase::Climb:
		case ModularPhase::Approach:
			/* A wreck in the air holds no piece, so its airport can be removed, and the classic code asserts that a plane not on an airport's ground has the state FLYING. */
			ReleaseModularAircraftHold(v);
			SetState(v, FLYING);
			return;

		default:
			ReleaseModularAircraftHold(v);
			return;
	}

	/* A plane past the middle between two tiles lies on both. */
	while (v->mod_path.size() > 1 && v->mod_path.back() != v->tile) {
		LetGoPathTile(v->mod_path.back());
		v->mod_path.pop_back();
	}
	if (!Contains(v->mod_runway, v->tile)) LetGoRunway(v);
}

/** Drops the tile a plane just rolled off from its path, and its runway once it stands off it. */
static void LeavePathTile(Aircraft *v)
{
	LetGoPathTile(v->mod_path.front());
	v->mod_path.erase(v->mod_path.begin());
	if (!v->mod_runway.empty() && GetAirportPieceKind(v->mod_path.front()) != AirportPiece::Runway) LetGoRunway(v);
}

static void StopOnGround(Aircraft *v)
{
	if (v->cur_speed == 0) return;
	v->cur_speed = 0;
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
}

static void TurnOnGround(Aircraft *v, Direction facing)
{
	if (UpdateAircraftSpeed(v, SPEED_LIMIT_TAXI) == 0) return;

	const DirDiff turn = DirDifference(facing, v->direction);
	v->direction = ChangeDir(v->direction, LimitDirDiff(turn));
	v->cur_speed >>= 1;
	SetAircraftPosition(v, v->x_pos, v->y_pos, v->z_pos);
}

static int StepSign(int value)
{
	return (value > 0) - (value < 0);
}

/** The compass point from @p from towards @p to, which lie on one of the eight. */
static Direction LegDirection(Point from, Point to)
{
	return StepDirection(StepSign(to.x - from.x), StepSign(to.y - from.y));
}

/** Whether @p at lies on the straight leg from @p from to @p to, which runs along one of the eight compass points. */
static bool IsOnLeg(Point at, Point from, Point to)
{
	const int dx = to.x - at.x;
	const int dy = to.y - at.y;
	const int left = std::max(abs(dx), abs(dy));
	return dx == left * StepSign(to.x - from.x) && dy == left * StepSign(to.y - from.y) && left <= std::max(abs(to.x - from.x), abs(to.y - from.y));
}

/**
 * Where a plane crosses the piece at @p index of its path. That is its middle, except on a straight taxiway whose paint turns
 * one curve between the edges the plane enters and leaves by. The plane crosses that on the diagonal between those edges'
 * middles, so the point is the diagonal's middle. The path's ends, where the plane stops, always use the middle. So does a
 * tile beside a runway on the path, so a plane waits at a runway and lets one go at the same spot as on a straight taxiway.
 */
static Point PathWaypoint(std::span<const TileIndex> path, size_t index)
{
	const TileIndex tile = path[index];
	const Point centre = AirportPieceCentre(tile);
	if (index == 0 || index + 1 >= path.size()) return centre;
	if (!IsAirportPieceTile(tile, AirportPiece::Taxiway) || IsDiagonalAirportPiece(tile)) return centre;
	if (IsAirportPieceTile(path[index - 1], AirportPiece::Runway) || IsAirportPieceTile(path[index + 1], AirportPiece::Runway)) return centre;

	const DiagDirection in = DiagdirBetweenTiles(path[index - 1], tile);
	const DiagDirection out = DiagdirBetweenTiles(tile, path[index + 1]);
	if (in == DiagDirection::Invalid || out == DiagDirection::Invalid || DiagDirToAxis(in) == DiagDirToAxis(out)) return centre;
	if (!IsTaxiwayTurn(tile, ReverseDiagDir(in), out)) return centre;

	const TileIndexDiffC entered = TileIndexDiffCByDiagDir(in);
	const TileIndexDiffC left = TileIndexDiffCByDiagDir(out);
	const int quarter = static_cast<int>(TILE_SIZE) / 4;
	return {centre.x + (left.x - entered.x) * quarter, centre.y + (left.y - entered.y) * quarter};
}

/**
 * Rolls a plane towards where it crosses the next piece of its path (PathWaypoint): to the middle of the edge the two pieces
 * share, then on. It stops there to turn when the way bends, as onto a diagonal piece or round a taxiway corner.
 * @param v The plane.
 * @param speed_limit The fastest it can roll.
 * @param hard_limit Whether a faster plane slows at once, or gradually as after touchdown.
 * @param backwards Whether the plane is pushed tail first. A pushback ends at the taxiway's middle, where the tug lets go.
 * @return True once it reached that point and let go of the piece behind.
 */
static bool AdvanceAlongPath(Aircraft *v, uint speed_limit, bool hard_limit, bool backwards)
{
	const TileIndex next = v->mod_path[1];
	const Point next_centre = AirportPieceCentre(next);
	const Point waypoint = backwards ? next_centre : PathWaypoint(v->mod_path, 1);
	const TileIndexDiffC way = TileIndexDiffCByDiagDir(DiagdirBetweenTiles(v->mod_path[0], next));
	const Point edge{static_cast<int>(TileX(next) * TILE_SIZE + TILE_SIZE / 2) - way.x * static_cast<int>(TILE_SIZE / 2),
			static_cast<int>(TileY(next) * TILE_SIZE + TILE_SIZE / 2) - way.y * static_cast<int>(TILE_SIZE / 2)};
	const Point here{v->x_pos, v->y_pos};

	bool last_leg = true;
	Point target = waypoint;
	if (!IsOnLeg(here, edge, waypoint)) {
		/* A plane saved by a build that turned at every middle can be past the edge, and rolls straight to the middle. */
		const bool past_edge = (here.x - edge.x) * way.x + (here.y - edge.y) * way.y > 0;
		last_leg = past_edge;
		target = past_edge ? next_centre : edge;
	}
	/* From where the plane stands, since it can stand on a corner's diagonal rather than the piece's middle. */
	const Direction heading = last_leg ? LegDirection(edge, target) : LegDirection(here, edge);
	const Direction facing = backwards ? ReverseDir(heading) : heading;
	if (v->direction != facing) {
		TurnOnGround(v, facing);
		return false;
	}

	for (int count = UpdateAircraftSpeed(v, speed_limit, hard_limit); count > 0; count--) {
		const int x = StepTowards(v->x_pos, target.x);
		const int y = StepTowards(v->y_pos, target.y);
		v->tile = TileVirtXY(x, y);
		SetAircraftPosition(v, x, y, GetTileMaxPixelZ(v->tile) + 1);
		if (x != target.x || y != target.y) continue;

		if (last_leg) {
			LeavePathTile(v);
			return true;
		}
		/* At the shared edge the plane rolls straight on, or stops to turn onto the next leg. */
		if (LegDirection(edge, waypoint) != heading) return false;
		last_leg = true;
		target = waypoint;
	}
	return false;
}

/**
 * How fast a plane rolls on a runway part of the way between taxi speed and its speed over the threshold, with a steady pull or brake.
 * @param at How far from the slow end the plane is, in pixels.
 * @param total How far the fast end is from the slow end, in pixels.
 * @return The speed limit there.
 */
static uint RollSpeedLimit(int at, int total)
{
	if (total <= 0) return SPEED_LIMIT_TAXI;

	const uint slow = SPEED_LIMIT_TAXI * SPEED_LIMIT_TAXI;
	const uint fast = SPEED_LIMIT_APPROACH * SPEED_LIMIT_APPROACH;
	return IntSqrt(slow + (fast - slow) * Clamp(at, 0, total) / total);
}

static bool LanderHasTurn(const Station *st, const ModularRunway &runway);

/**
 * Takes the runway a plane holds short of once it is free and it is the plane's turn, and plans the way to where its roll starts.
 * @param v The plane, on the taxiway tile beside the runway.
 * @param st The airport's station.
 * @param plan The takeoff planned from that tile.
 */
static void TryTakeRunway(Aircraft *v, const Station *st, const TakeoffPlan &plan)
{
	const ModularRunway &runway = *plan.runway;
	if (!IsRunwayFree(runway) || LanderHasTurn(st, runway)) return;

	std::vector<TileIndex> path{v->mod_path.front()};
	for (uint i = plan.entry; ; i--) {
		path.push_back(RunwayRollTile(runway, plan.roll, i));
		if (i == plan.start) break;
	}

	HoldRunway(v, st, runway, false);
	v->mod_dir = plan.roll;
	v->mod_threshold = path.back();
	HoldPath(v, std::move(path));
	v->mod_phase = ModularPhase::Taxi;
	SetState(v, TAKEOFF);
}

/**
 * Takes the runway a taxiing plane is about to cross once it is free and it is the plane's turn.
 * @param v The plane, on the taxiway tile in front of the runway.
 * @param st The airport's station.
 * @return Whether the plane holds the runway and can cross.
 */
static bool TryCrossRunway(Aircraft *v, const Station *st)
{
	if (v->cur_speed == 0 && !IsRetryStep(v, GROUND_RETRY_TICKS)) return false;

	const ModularRunway *runway = RunwayAt(st, v->mod_path[1]);
	if (runway == nullptr || !IsRunwayFree(*runway) || LanderHasTurn(st, *runway)) {
		StopOnGround(v);
		return false;
	}
	HoldRunway(v, st, *runway, false);
	return true;
}

/** The taxiway tile a plane at a stand or on a taxiway starts its way from. */
static TileIndex GroundTaxiStart(const Aircraft *v)
{
	const TileIndex here = v->mod_path.front();
	if (GetAirportPieceKind(here) != AirportPiece::Stand) return here;
	return JoinedTaxiway(Station::GetByTile(here), here, ReverseDiagDir(GetAirportPieceDirection(here)));
}

/**
 * The way of a plane standing at a stand or on a taxiway to a hangar or to a place to hold short of a runway.
 * @param v The plane.
 * @param st The airport's station.
 * @param search What to reach. The tile under the plane never blocks.
 * @return The tiles from the one under the plane on, or nothing when there is no way.
 */
static std::vector<TileIndex> FindGroundTaxi(const Aircraft *v, const Station *st, TaxiSearch search)
{
	const TileIndex here = v->mod_path.front();
	const TileIndex from = GroundTaxiStart(v);
	search.own = here;
	std::vector<TileIndex> path = FindTaxiPath(st, {&from, 1}, search);
	if (from != here && !path.empty()) path.insert(path.begin(), here);
	return path;
}

/**
 * How a plane gets onto a runway from a taxiway tile, whatever is held right now. This is the pick of a runway for takeoff:
 * the nearest place by taxiway that lets it roll into the wind, else the nearest that lets it roll the other way, else the nearest runway long enough.
 * @param st The airport's station.
 * @param from The taxiway tile.
 * @param need The runway tiles the plane needs.
 * @return The way onto the runway, or nothing when no taxiway leads to a runway long enough.
 */
static std::optional<TakeoffEntry> PickTakeoffEntry(const Station *st, TileIndex from, uint8_t need)
{
	for (TakeoffEntry entry : TAKEOFF_ENTRIES) {
		if (!FindTaxiPath(st, {&from, 1}, {TaxiGoal::HoldShort, false, INVALID_TILE, need, entry}).empty()) return entry;
	}
	return std::nullopt;
}

/**
 * Whether a plane of @p engine can leave a modular airport's hangar: a taxiway from its door leads to a runway long enough, whatever is held.
 * @param st The airport's station.
 * @param hangar The hangar tile.
 * @param engine The plane's engine.
 * @return True when it can taxi out and take off.
 */
bool CanLeaveModularHangar(const Station *st, TileIndex hangar, EngineID engine)
{
	const TileIndex front = JoinedTaxiway(st, hangar, GetAirportPieceDirection(hangar));
	return PickTakeoffEntry(st, front, GetAircraftRunwayNeed(engine)).has_value();
}

/**
 * The takeoff a plane at the end of its way beside a runway asks for each time it retries, whatever is held right now.
 * @param v The plane, on a taxiway tile.
 * @param st The airport's station.
 * @return The takeoff, or nothing when the plane must first taxi elsewhere.
 */
static std::optional<TakeoffPlan> PlanHoldShortTakeoff(const Aircraft *v, const Station *st)
{
	const TileIndex here = v->mod_path.front();
	const uint8_t need = RunwayNeed(v);
	const std::optional<TakeoffEntry> entry = PickTakeoffEntry(st, here, need);
	if (!entry.has_value()) return std::nullopt;
	return PlanTakeoff(st, here, need, *entry);
}

/** Whether a plane on the ground stays where it is whatever is free: it cannot reach its next stop, or waits for its conditional order to be read. */
static bool IsKeptOnGround(const Aircraft *v)
{
	return v->flags.Test(VehicleAirFlag::DestinationTooFar) || v->current_order.IsType(OT_CONDITIONAL);
}

/** Where the order of a plane on the ground sends it, before any way is searched. */
enum class GroundOrder : uint8_t {
	Stay,   ///< It stays where it is.
	Hangar, ///< To a hangar of this airport.
	Onward, ///< Towards a runway, to fly on.
};

/**
 * Where the order of a plane on the ground sends it, as the classic terminal reads it.
 * @param v The plane.
 * @param at_stand Whether it stands at a stand, where a plane with no order waits.
 * @return Where it goes.
 */
static GroundOrder ReadGroundOrder(const Aircraft *v, bool at_stand)
{
	if (IsKeptOnGround(v)) return GroundOrder::Stay;

	switch (v->current_order.GetType()) {
		case OT_GOTO_STATION: return GroundOrder::Onward;
		case OT_GOTO_DEPOT: return v->current_order.GetDestination() == v->targetairport ? GroundOrder::Hangar : GroundOrder::Onward;
		case OT_NOTHING: return at_stand ? GroundOrder::Stay : GroundOrder::Hangar;
		default: return GroundOrder::Hangar;
	}
}

/** How a plane on the ground waits for a runway. */
enum class RunwayWait : uint8_t {
	None,     ///< It does not wait for the runway.
	Takeoff,  ///< It holds short to take off from it.
	Crossing, ///< It stands in front of it to taxi across.
};

/** How a plane on the ground waits, and for which runway. */
struct RunwayWaitFor {
	RunwayWait wait = RunwayWait::None;
	const ModularRunway *runway = nullptr;
};

/**
 * Whether and how a plane on the ground waits for a runway: one that will take it as soon as it is free and the plane's turn.
 * @param v The plane.
 * @param st The airport's station.
 * @return How it waits and for which runway.
 */
static RunwayWaitFor FindRunwayWait(const Aircraft *v, const Station *st)
{
	if (!v->IsNormalAircraft() || v->targetairport != st->index || v->mod_phase != ModularPhase::Taxi) return {};
	if (!v->mod_runway.empty() || v->mod_path.empty() || v->vehstatus.Test(VehState::Crashed) || v->vehstatus.Test(VehState::Stopped)) return {};
	if (v->mod_path.size() > 1) {
		const ModularRunway *crossed = RunwayAt(st, v->mod_path[1]);
		return crossed == nullptr ? RunwayWaitFor{} : RunwayWaitFor{RunwayWait::Crossing, crossed};
	}

	if (v->state != TAKEOFF) return {};
	const GroundOrder order = ReadGroundOrder(v, false);
	if (order == GroundOrder::Stay) return {};
	/* A plane whose order sends it to a hangar it can taxi to waits for that taxiway, not the runway. */
	if (order == GroundOrder::Hangar && !FindGroundTaxi(v, st, {TaxiGoal::Hangar, false}).empty()) return {};
	const std::optional<TakeoffPlan> plan = PlanHoldShortTakeoff(v, st);
	if (!plan.has_value()) return {};
	return {RunwayWait::Takeoff, plan->runway};
}

/**
 * Plans the way of a plane standing at a stand or on a taxiway to a hangar or towards a runway, when one is free.
 * @param v The plane.
 * @param st The airport's station.
 * @param goal A hangar, or a place to hold short of a runway.
 */
static void PlanGroundTaxi(Aircraft *v, const Station *st, TaxiGoal goal)
{
	const TileIndex here = v->mod_path.front();
	const bool at_stand = GetAirportPieceKind(here) == AirportPiece::Stand;
	TaxiSearch search{goal, true};
	if (goal == TaxiGoal::HoldShort) {
		search.need = RunwayNeed(v);
		const std::optional<TakeoffEntry> entry = PickTakeoffEntry(st, GroundTaxiStart(v), search.need);
		if (!entry.has_value()) return;

		search.entry = *entry;
		const std::optional<TakeoffPlan> plan = at_stand ? std::nullopt : PlanTakeoff(st, here, search.need, search.entry);
		if (plan.has_value()) {
			TryTakeRunway(v, st, *plan);
			return;
		}
	}

	std::vector<TileIndex> path = FindGroundTaxi(v, st, search);
	if (path.size() < 2) return;

	HoldPath(v, std::move(path));
	v->mod_phase = at_stand ? ModularPhase::Pushback : ModularPhase::Taxi;
	/* The tug shows from this tick, before the plane first moves. */
	if (at_stand) v->MarkAllViewportsDirty();
	SetState(v, goal == TaxiGoal::Hangar ? HANGAR : (goal == TaxiGoal::Stand ? TERM1 : TAKEOFF));
}

/** Decides where a plane at a stand or at the end of its way on a taxiway goes next, as the classic terminal does. */
static void DecideOnGround(Aircraft *v, const Station *st)
{
	const bool at_stand = v->mod_phase == ModularPhase::Stand;
	/* Out of range of its next stop, a plane waits at a stand, off the taxiways and hold lines other planes need. */
	if (v->flags.Test(VehicleAirFlag::DestinationTooFar)) {
		if (!at_stand) PlanGroundTaxi(v, st, TaxiGoal::Stand);
		return;
	}

	const GroundOrder order = ReadGroundOrder(v, at_stand);
	if (order == GroundOrder::Stay) return;
	if (order == GroundOrder::Hangar && !v->current_order.IsType(OT_GOTO_DEPOT)) v->current_order.Free();

	if (order == GroundOrder::Hangar) {
		if (!FindGroundTaxi(v, st, {TaxiGoal::Hangar, false}).empty()) {
			PlanGroundTaxi(v, st, TaxiGoal::Hangar);
			return;
		}
		/* No taxiway joins this tile to a hangar. When another runway's taxiways do, the plane keeps its order, takes off and lands there. */
		const bool depot_order = v->current_order.IsType(OT_GOTO_DEPOT);
		if (depot_order && !CanAircraftUseHangar(v->engine_type, st)) {
			v->current_order.MakeDummy();
			return;
		}
		if (!depot_order && at_stand) return;
	}
	PlanGroundTaxi(v, st, TaxiGoal::HoldShort);
}

static void EnterStand(Aircraft *v, const Station *st)
{
	v->mod_phase = ModularPhase::Stand;
	SetState(v, TERM1);
	StopOnGround(v);
	/* A plane parked out of range of its next stop already called here, so it must not load again. */
	if (v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() != st->index) return;
	AircraftEntersTerminal(v);
}

/**
 * Handles a plane at the last tile of its path.
 * @param v The plane.
 * @param st The airport's station.
 * @param arrived Whether it reached the tile in this call, so it decides at once and not on the next retry tick.
 */
static void OnPathEnd(Aircraft *v, const Station *st, bool arrived)
{
	switch (GetAirportPieceKind(v->mod_path.front())) {
		case AirportPiece::Stand:
			EnterStand(v, st);
			break;

		case AirportPiece::Hangar:
			v->mod_path.clear();
			v->mod_phase = ModularPhase::Hangar;
			SetState(v, HANGAR);
			VehicleEnterDepot(v);
			break;

		case AirportPiece::Runway:
			/* The runway stays held as a whole. */
			v->mod_path.clear();
			v->mod_phase = ModularPhase::Roll;
			break;

		default:
			if (!arrived && !IsRetryStep(v, GROUND_RETRY_TICKS)) break;
			DecideOnGround(v, st);
			if (v->mod_path.size() == 1) StopOnGround(v);
			break;
	}
}

static void MoveTaxi(Aircraft *v, const Station *st)
{
	if (v->mod_path.size() < 2) {
		OnPathEnd(v, st, false);
		return;
	}
	/* A plane whose way crosses a runway holds none of it until it stands in front of it. */
	if (v->mod_runway.empty() && GetAirportPieceKind(v->mod_path[1]) == AirportPiece::Runway && !TryCrossRunway(v, st)) return;
	if (!AdvanceAlongPath(v, SPEED_LIMIT_TAXI, true, false)) return;
	if (v->mod_path.size() == 1) OnPathEnd(v, st, true);
}

static void MovePushback(Aircraft *v, const Station *st)
{
	if (!AdvanceAlongPath(v, SPEED_LIMIT_TAXI / 2, true, true)) return;

	v->mod_phase = ModularPhase::Taxi;
	if (v->mod_path.size() == 1) OnPathEnd(v, st, true);
}

static void MoveStand(Aircraft *v, const Station *st)
{
	if (!IsRetryStep(v, GROUND_RETRY_TICKS)) return;
	DecideOnGround(v, st);
}

/** Lets a plane in a hangar leave once its order asks for it and its way out is free, as the classic hangar does. */
static void MoveHangar(Aircraft *v, const Station *st)
{
	if (v->current_order.IsWaitTimetabled()) v->HandleWaiting(false, true);
	if (v->current_order.IsType(OT_WAITING)) return;
	if (v->IsWaitingForUnbunching()) return;
	if (PeepVehicleWaitsForCrew(v)) return;
	if (!v->current_order.IsType(OT_GOTO_STATION) && !v->current_order.IsType(OT_GOTO_DEPOT)) return;

	const bool stays = v->current_order.GetDestination() == v->targetairport;
	if (stays && v->current_order.IsType(OT_GOTO_DEPOT)) {
		VehicleEnterDepot(v);
		return;
	}
	if (!IsRetryStep(v, GROUND_RETRY_TICKS) || v->flags.Test(VehicleAirFlag::DestinationTooFar)) return;

	const TileIndex hangar = v->tile;
	if (!IsPieceOf(st, hangar, AirportPiece::Hangar)) return;

	const DiagDirection door = GetAirportPieceDirection(hangar);
	const TileIndex front = JoinedTaxiway(st, hangar, door);
	TaxiSearch search{stays ? TaxiGoal::Stand : TaxiGoal::HoldShort, true};
	if (!stays) {
		search.need = RunwayNeed(v);
		const std::optional<TakeoffEntry> entry = PickTakeoffEntry(st, front, search.need);
		if (!entry.has_value()) return;
		search.entry = *entry;
	}
	std::vector<TileIndex> path = FindTaxiPath(st, {&front, 1}, search);
	if (path.empty()) return;

	path.insert(path.begin(), hangar);
	HoldPath(v, std::move(path));
	AircraftLeaveHangar(v, DiagDirToDir(door));
	v->mod_phase = ModularPhase::Taxi;
	SetState(v, stays ? TERM1 : TAKEOFF);
}

/** Runs a plane down the runway it holds, lifts it off once it rolled the length it needs and hands it to the flight code past the end. */
static void MoveTakeoff(Aircraft *v)
{
	const Direction facing = RollHeadingAt(v->mod_threshold, v->mod_dir);
	if (v->direction != facing) {
		TurnOnGround(v, facing);
		return;
	}
	if (v->state == TAKEOFF) {
		PlayAircraftSound(v);
		SetState(v, STARTTAKEOFF);
	}

	/* The held tiles run from the runway's start to its end. The roll starts in the middle of the piece the plane taxied to. */
	const bool to_end = v->mod_dir == AxisToDiagDir(DiagDirToAxis(v->mod_dir));
	const Point far_end = AirportPieceCentre(to_end ? v->mod_runway.back() : v->mod_runway.front());
	const Point roll_start = AirportPieceCentre(v->mod_threshold);
	const TileIndexDiffC step = TileIndexDiffCByDir(facing);
	/* Measured along the heading, a piece is TILE_SIZE long whether the runway is straight or diagonal. */
	const int pieces = RunwayPiecesFor(!IsDiagonalDirection(facing), RunwayNeed(v));
	const int roll_length = (pieces - 1) * static_cast<int>(TILE_SIZE) - static_cast<int>(TILE_SIZE) / 2;
	const auto rolled = [&](int x, int y) { return (x - roll_start.x) * step.x + (y - roll_start.y) * step.y; };
	const uint speed_limit = v->mod_phase == ModularPhase::Roll ? RollSpeedLimit(rolled(v->x_pos, v->y_pos), roll_length) : SPEED_LIMIT_NONE;
	for (int count = UpdateAircraftSpeed(v, speed_limit); count > 0; count--) {
		const int x = v->x_pos + step.x;
		const int y = v->y_pos + step.y;
		const int past = (x - far_end.x) * step.x + (y - far_end.y) * step.y;
		if (v->mod_phase == ModularPhase::Roll && (rolled(x, y) >= roll_length || past >= 0)) {
			v->mod_phase = ModularPhase::Climb;
			SetState(v, ENDTAKEOFF);
		}
		if (v->mod_phase == ModularPhase::Roll) {
			v->tile = TileVirtXY(x, y);
			SetAircraftPosition(v, x, y, GetTileMaxPixelZ(v->tile) + 1);
			continue;
		}

		v->tile = TileIndex{};
		SetAircraftPosition(v, x, y, GetAircraftFlightLevel(v, true));
		if (past < CLIMB_OUT_PIXELS) continue;

		ReleaseModularAircraftHold(v);
		v->mod_phase = ModularPhase::None;
		SetState(v, FLYING);
		AircraftNextAirportPos_and_Order(v);
		return;
	}
}

/** Whether a plane can land at a modular airport at all: a runway joined to a stand is long enough for it. */
static bool CanLandAt(const Aircraft *v, const Station *st)
{
	return st->airport.modular.usable && st->airport.modular.longest_runway >= RunwayNeed(v);
}

/** Whether the runway end a flying plane aims for is still the end of a runway long enough. At an airport the plane cannot use, having none is valid too. */
static bool IsThresholdValid(const Aircraft *v, const Station *st)
{
	const bool can_land = CanLandAt(v, st);
	if (v->mod_threshold == INVALID_TILE || !can_land) return v->mod_threshold == INVALID_TILE && !can_land;

	const ModularRunway *runway = RunwayAt(st, v->mod_threshold, v->mod_dir);
	if (runway == nullptr || runway->Tiles() < RunwayNeed(v)) return false;
	return DiagDirToAxis(v->mod_dir) == DiagDirToAxis(runway->Forward()) && RunwayRollTile(*runway, v->mod_dir, 0) == v->mod_threshold;
}

/** Whether a plane that lands goes to a hangar when it can reach one: it has no station to call at, or is due for servicing. */
static bool WantsHangar(const Aircraft *v)
{
	return !v->current_order.IsType(OT_GOTO_STATION) || v->NeedsAutomaticServicing();
}

/**
 * Picks the runway end a flying plane lands on, and starts its loop afresh when the end changes.
 * This is the pick of a runway for landing: of the runways long enough, the one with the shortest way to a stand that is free right now,
 * rolled as the wind and the taxiways allow. The end the plane aims for already stays while its way is free, so the plane does not swing between two runways.
 * @param v The plane.
 * @param st The airport's station.
 * @param keep_aim Whether the end it aims for stays while any way, free or held, leads off it, so a plane that just flew over from another runway does not turn back.
 */
static void PickLandingThreshold(Aircraft *v, const Station *st, bool keep_aim = false)
{
	const uint8_t need = RunwayNeed(v);
	TileIndex threshold = INVALID_TILE;
	DiagDirection roll = DiagDirection::Begin;
	const auto pick = [&](TaxiGoal goal) {
		uint best_rank = 0;
		size_t best_length = SIZE_MAX;
		for (const ModularRunway &runway : st->airport.modular.runways) {
			if (runway.Tiles() < need) continue;

			const std::optional<LandingPlan> plan = PlanLanding(st, runway, need, goal);
			if (!plan.has_value()) continue;

			const TileIndex start = RunwayRollTile(runway, plan->roll, 0);
			const std::vector<TileIndex> route_free = FindLandingRoute(st, runway, plan->roll, goal, true, need, plan->backtaxi);
			const bool aimed_for = start == v->mod_threshold && plan->roll == v->mod_dir;
			const uint rank = aimed_for && keep_aim ? 4 : (route_free.empty() ? 0 : 2) + (aimed_for ? 1 : 0);
			const size_t length = route_free.empty() ? plan->route.size() : route_free.size();
			if (best_length != SIZE_MAX && (rank < best_rank || (rank == best_rank && length >= best_length))) continue;

			best_rank = rank;
			best_length = length;
			threshold = start;
			roll = plan->roll;
		}
		return best_length != SIZE_MAX;
	};
	if (CanLandAt(v, st)) {
		/* A plane bound for a hangar lands on a runway joined to one, which need not be one joined to a stand. */
		if (!WantsHangar(v) || !CanAircraftUseHangar(v->engine_type, st) || !pick(TaxiGoal::Hangar)) pick(TaxiGoal::Stand);
	}
	if (threshold == v->mod_threshold && roll == v->mod_dir) return;

	v->mod_threshold = threshold;
	v->mod_dir = roll;
	v->mod_leg = LEG_INBOUND;
}

/** Lets every plane in the air aim again after the wind turned. A plane already cleared to land or to take off finishes as it was cleared. */
void OnAirportWindTurned()
{
	for (Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft() || v->mod_phase != ModularPhase::Fly || v->vehstatus.Test(VehState::Crashed)) continue;
		/* A plane still on its way picks its end when it reaches the entry leg. */
		if (v->mod_leg == LEG_INBOUND) continue;

		const Station *st = Station::GetIfValid(v->targetairport);
		if (st != nullptr && st->airport.IsModular()) PickLandingThreshold(v, st);
	}
}

/**
 * Flies a plane towards a point as the classic holding pattern does, with slow turns.
 * @param v The plane.
 * @param target_x The point's x.
 * @param target_y The point's y.
 * @param cruise Whether it flies at full speed and flight level, or at holding speed and height.
 * @return True when the plane is at the point and did not move.
 */
static bool FlyTowards(Aircraft *v, int target_x, int target_y, bool cruise)
{
	const uint dist = abs(target_x - v->x_pos) + abs(target_y - v->y_pos);
	if (dist <= 8) return true;

	int count = cruise ? UpdateAircraftSpeed(v, SPEED_LIMIT_NONE) : UpdateAircraftSpeed(v, SPEED_LIMIT_HOLD, false);
	if (count == 0) return false;

	/* A plane about to overshoot the point is nudged onto it. Without the nudge it loops round the point for ever. */
	const bool nudge = static_cast<uint>(count) + 3 > dist;
	if (v->turn_counter != 0) v->turn_counter--;

	do {
		int x = v->x_pos;
		int y = v->y_pos;
		const Direction towards = GetDirectionTowards(v, target_x, target_y);
		if (nudge) {
			x = StepTowards(x, target_x);
			y = StepTowards(y, target_y);
		} else if (towards == v->direction) {
			v->number_consecutive_turns = 0;
			const GetNewVehiclePosResult gp = GetNewVehiclePos(v);
			x = gp.x;
			y = gp.y;
		} else if (v->number_consecutive_turns < 8) {
			if (v->turn_counter == 0 || towards == v->last_direction) {
				v->number_consecutive_turns = towards == v->last_direction ? 0 : v->number_consecutive_turns + 1;
				v->turn_counter = 2 * _settings_game.vehicle.plane_speed;
				v->last_direction = v->direction;
				v->direction = towards;
			}
			const GetNewVehiclePosResult gp = GetNewVehiclePos(v);
			x = gp.x;
			y = gp.y;
		} else {
			v->cur_speed >>= 1;
			v->direction = towards;
		}

		int z = v->z_pos;
		if (cruise) {
			z = GetAircraftFlightLevel(v);
		} else if (z > GetAircraftHoldMaxAltitude(v)) {
			z--;
		}
		v->tile = TileIndex{};
		SetAircraftPosition(v, x, y, z);
	} while (--count != 0);
	return false;
}

/**
 * The way a plane takes right now if cleared to land on the runway it aims for, with the runway itself left out of the question.
 * @param v The plane.
 * @param st The airport's station.
 * @param runway The runway the plane aims for.
 * @return The free way from the threshold to a hangar or a stand, or nothing when the plane must wait.
 */
static std::vector<TileIndex> FindClearedLanding(const Aircraft *v, const Station *st, const ModularRunway &runway)
{
	/* A closed airport or one whose owner stopped sharing lets no plane land, as at a classic airport. */
	if (st->airport.blocks.Test(AirportBlock::AirportClosed) || !IsInfraUsageAllowed(VehicleType::Aircraft, v->owner, st->owner)) return {};

	const uint8_t need = RunwayNeed(v);
	if (runway.Tiles() < need) return {};

	for (TaxiGoal goal : {TaxiGoal::Hangar, TaxiGoal::Stand}) {
		/* A hangar no taxiway joins to this runway counts as none. */
		if (goal == TaxiGoal::Hangar && !WantsHangar(v)) continue;

		for (bool backtaxi : {false, true}) {
			/* The plane takes the kind of way the taxiways allow, and waits when that one is held. */
			if (FindLandingRoute(st, runway, v->mod_dir, goal, false, need, backtaxi).empty()) continue;
			return FindLandingRoute(st, runway, v->mod_dir, goal, true, need, backtaxi);
		}
	}
	return {};
}

/**
 * Whether a plane on the ground must leave a free runway to a plane waiting to land. Planes on the ground and planes in the air take turns:
 * after one took off or taxied across, a plane in its holding loop that can land right now goes first, however far round the loop it is.
 * A narrower rule that let ground planes go while the plane is far from the gate could shut the same plane out round after round.
 * @param st The airport's station.
 * @param runway The runway, which no plane holds.
 * @return True when such a plane waits for the runway.
 */
static bool LanderHasTurn(const Station *st, const ModularRunway &runway)
{
	const std::vector<const ModularRunway *> group = RunwayTurnGroup(st, runway);
	if (HasGroupLandedLast(group)) return false;

	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft() || v->mod_phase != ModularPhase::Fly || v->targetairport != st->index) continue;
		if (v->vehstatus.Test(VehState::Crashed) || v->mod_leg == LEG_INBOUND) continue;
		const ModularRunway *aim = RunwayAt(st, v->mod_threshold, v->mod_dir);
		if (std::ranges::find(group, aim) == group.end()) continue;
		if (!FindClearedLanding(v, st, *aim).empty()) return true;
	}
	return false;
}

/**
 * Whether another plane in the holding loop for the same runway, or one crossing it, goes before this one: it can land right now and flew longer since its last
 * stop. Planes land in that order, so a plane that keeps reaching the gate while the runway is busy is not passed for ever by newer arrivals.
 * @param v The plane at the gate.
 * @param st The airport's station.
 * @param runway The runway it aims for.
 * @return True when an older plane waits for the runway.
 */
static bool HasOlderLander(const Aircraft *v, const Station *st, const ModularRunway &runway)
{
	const std::vector<const ModularRunway *> group = RunwayTurnGroup(st, runway);
	for (const Aircraft *u : Aircraft::Iterate()) {
		if (u == v || !u->IsNormalAircraft() || u->mod_phase != ModularPhase::Fly || u->targetairport != st->index) continue;
		if (u->vehstatus.Test(VehState::Crashed) || u->mod_leg == LEG_INBOUND) continue;
		if (u->current_order_time < v->current_order_time || (u->current_order_time == v->current_order_time && u->index > v->index)) continue;
		const ModularRunway *aim = RunwayAt(st, u->mod_threshold, u->mod_dir);
		if (std::ranges::find(group, aim) == group.end()) continue;
		if (!FindClearedLanding(u, st, *aim).empty()) return true;
	}
	return false;
}

/**
 * Whether a plane cleared to land must leave a free runway to a plane on the ground: after a landing, a plane holding short of it or waiting
 * to cross it goes first. It asks again within GROUND_RETRY_TICKS, so the plane in the air loses one round of its loop at most.
 * @param st The airport's station.
 * @param runway The runway, which no plane holds.
 * @return True when such a plane waits for the runway.
 */
static bool GroundHasTurn(const Station *st, const ModularRunway &runway)
{
	const std::vector<const ModularRunway *> group = RunwayTurnGroup(st, runway);
	if (!HasGroupLandedLast(group)) return false;

	for (const Aircraft *v : Aircraft::Iterate()) {
		const RunwayWaitFor waiting = FindRunwayWait(v, st);
		if (waiting.runway != nullptr && std::ranges::find(group, waiting.runway) != group.end()) return true;
	}
	return false;
}

/**
 * The way a plane in the air lands now: the runway is free, a way to a stand or a hangar is free, and it is the plane's turn.
 * Its own way is searched first, since the turn checks search every other plane's.
 * @param v The plane.
 * @param st The airport's station.
 * @param runway The runway it aims for.
 * @return The way, or empty when it cannot land now.
 */
static std::vector<TileIndex> FindTurnLanding(const Aircraft *v, const Station *st, const ModularRunway &runway)
{
	if (!IsRunwayFree(runway)) return {};

	std::vector<TileIndex> route = FindClearedLanding(v, st, runway);
	if (route.empty() || GroundHasTurn(st, runway) || HasOlderLander(v, st, runway)) return {};
	return route;
}

/**
 * Clears a plane at the gate to land when the runway and a way to a stand or a hangar are free, and holds both.
 * @param v The plane.
 * @param st The airport's station.
 * @return Whether the plane is now on its approach.
 */
static bool TryLandingClearance(Aircraft *v, const Station *st)
{
	const ModularRunway *runway = RunwayAt(st, v->mod_threshold, v->mod_dir);
	if (runway == nullptr) return false;

	std::vector<TileIndex> route = FindTurnLanding(v, st, *runway);
	if (route.empty()) return false;

	HoldRunway(v, st, *runway, true);
	HoldPath(v, std::move(route));
	v->mod_phase = ModularPhase::Approach;
	v->direction = RollHeading(runway->IsDiagonal(), v->mod_dir);
	SetState(v, LANDING);
	return true;
}

/**
 * Whether a plane out on the far side of its holding loop is next to land on a free runway, so it cuts straight back to the gate.
 * Landers go in a fixed order, so without the cut the runway stands idle while the next one flies the rest of its round.
 * @param v The plane, in its holding loop.
 * @param st The airport's station.
 * @return True when the plane heads for the gate now.
 */
static bool ShouldCutToGate(const Aircraft *v, const Station *st)
{
	if (v->mod_leg != LEG_SIDE && v->mod_leg != LEG_BACK) return false;
	/* Looking each tick would search every looping plane's way to the stands as often. */
	if (!IsRetryStep(v, 16)) return false;

	const ModularRunway *runway = RunwayAt(st, v->mod_threshold, v->mod_dir);
	return runway != nullptr && !FindTurnLanding(v, st, *runway).empty();
}

/** Flies a plane to the airport and round its holding loop: in along the runway's axis to the gate, out to the right and back. */
static void MoveFly(Aircraft *v, const Station *st)
{
	if (!IsThresholdValid(v, st)) PickLandingThreshold(v, st);
	if (ShouldCutToGate(v, st)) v->mod_leg = LEG_GATE;

	const Point base = AirportPieceCentre(v->mod_threshold != INVALID_TILE ? v->mod_threshold : st->airport.tile);
	const Direction heading = RollHeadingAt(v->mod_threshold, v->mod_dir);
	const TileIndexDiffC along = TileIndexDiffCByDir(heading);
	const TileIndexDiffC aside = TileIndexDiffCByDir(ChangeDir(heading, DirDiff::Right90));
	/* A step along a compass point between two axes covers both, so the loop keeps its size in tenths of that. */
	const int scale = IsDiagonalDirection(heading) ? 10 : DIAGONAL_PIECE_TENTHS;
	const int before = (v->mod_leg == LEG_GATE || v->mod_leg == LEG_SIDE ? CIRCUIT_GATE_TILES : CIRCUIT_ENTRY_TILES) * scale / 10;
	const int out = (v->mod_leg == LEG_SIDE || v->mod_leg == LEG_BACK ? CIRCUIT_WIDTH_TILES : 0) * scale / 10;
	const int target_x = base.x + (out * aside.x - before * along.x) * static_cast<int>(TILE_SIZE);
	const int target_y = base.y + (out * aside.y - before * along.y) * static_cast<int>(TILE_SIZE);
	if (!FlyTowards(v, target_x, target_y, v->mod_leg == LEG_INBOUND)) return;

	switch (v->mod_leg) {
		case LEG_GATE:
			if (v->mod_threshold != INVALID_TILE && TryLandingClearance(v, st)) return;
			v->mod_leg = LEG_SIDE;
			break;

		case LEG_SIDE:
			v->mod_leg = LEG_BACK;
			break;

		case LEG_BACK:
			v->mod_leg = LEG_ENTRY;
			break;

		default: {
			/* Once a round the plane looks again, in case the runway it aims for lost its way to the stands. */
			const bool arrived = v->mod_leg == LEG_INBOUND;
			v->mod_leg = LEG_GATE;
			PickLandingThreshold(v, st, arrived);
			break;
		}
	}
}

static void Touchdown(Aircraft *v)
{
	v->tile = v->mod_threshold;
	v->mod_phase = ModularPhase::Rollout;
	v->mod_landings++;
	SetState(v, ENDLANDING);
	AircraftLandAirplane(v);

	if (!v->NeedsAutomaticServicing()) return;
	const AutoRestoreBackup cur_company(_current_company, v->owner);
	Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, DepotCommandFlag::Service, {});
}

/** Brings a cleared plane down along the runway's axis onto the threshold, with the classic glide. */
static void MoveApproach(Aircraft *v)
{
	const Point threshold = AirportPieceCentre(v->mod_threshold);
	const int target_x = threshold.x;
	const int target_y = threshold.y;
	const int ground_z = GetTileMaxPixelZ(v->mod_threshold) + 1;
	for (int count = UpdateAircraftSpeed(v, SPEED_LIMIT_APPROACH, false); count > 0; count--) {
		const int dist = abs(target_x - v->x_pos) + abs(target_y - v->y_pos);
		if (dist == 0) {
			Touchdown(v);
			return;
		}

		int z = v->z_pos;
		const int glide = std::max(1, dist - 4);
		if (z - ground_z >= glide) z -= CeilDiv(z - ground_z, glide);
		z = std::max(z, ground_z);
		v->tile = TileIndex{};
		SetAircraftPosition(v, StepTowards(v->x_pos, target_x), StepTowards(v->y_pos, target_y), z);
	}
}

/** Slows a landed plane down the runway to the tile it turns off or turns round at, then taxis it back along the runway when its way says so. */
static void MoveRollout(Aircraft *v, const Station *st)
{
	const ModularRunway *runway = RunwayAt(st, v->mod_threshold, v->mod_dir);
	if (runway == nullptr || GetAirportPieceKind(v->mod_path[1]) != AirportPiece::Runway) {
		v->mod_phase = ModularPhase::Taxi;
		SetState(v, GetAirportPieceKind(v->mod_path.back()) == AirportPiece::Hangar ? HANGAR : TERM1);
		return;
	}

	/* The plane brakes over the whole stretch its way runs straight on from the threshold. */
	const TileIndexDiffC step = TileIndexDiffCByDir(RollHeading(runway->IsDiagonal(), v->mod_dir));
	size_t last = 0;
	const auto rolls_on = [&](size_t i) {
		return runway->IndexOf(v->mod_path[i + 1]) >= 0 && RunwayRollIndexOf(*runway, v->mod_dir, v->mod_path[i + 1]) == RunwayRollIndexOf(*runway, v->mod_dir, v->mod_path[i]) + 1;
	};
	while (last + 1 < v->mod_path.size() && rolls_on(last)) last++;
	const Point brake_end = AirportPieceCentre(v->mod_path[last]);
	const Point threshold = AirportPieceCentre(v->mod_threshold);
	const auto ahead = [&](int x, int y) { return (brake_end.x - x) * step.x + (brake_end.y - y) * step.y; };
	const int total = ahead(threshold.x, threshold.y);
	const int left = last == 0 ? 0 : ahead(v->x_pos, v->y_pos);

	const int crash_check = runway->PiecesFor(CRASH_CHECK_TILES) * static_cast<int>(TILE_SIZE);
	if (v->cur_speed > SPEED_LIMIT_TAXI * _settings_game.vehicle.plane_speed && total - left <= crash_check) {
		MaybeCrashAirplane(v);
		if (v->vehstatus.Test(VehState::Crashed)) return;
	}
	AdvanceAlongPath(v, RollSpeedLimit(left, total), true, false);
}

/** Puts a plane whose airport went from under it back in the air. A piece in use cannot be removed, so this is a last resort. */
static void LeaveVanishedAirport(Aircraft *v)
{
	ReleaseModularAircraftHold(v);
	if (v->vehstatus.Test(VehState::Hidden)) AircraftLeaveHangar(v, v->direction);
	v->tile = TileIndex{};
	SetState(v, FLYING);
	AircraftNextAirportPos_and_Order(v);
}

/**
 * Moves a plane that flies to a modular airport or is on the ground at one.
 * @param v The plane.
 * @return True when the plane was handled, false when the classic airport code must move it.
 */
bool ModularAircraftMove(Aircraft *v, bool second_step)
{
	_modular_second_step = second_step;
	const Station *st = Station::GetIfValid(v->targetairport);
	const bool modular = st != nullptr && st->airport.IsModular();

	if (v->mod_phase == ModularPhase::None) {
		if (!modular || v->subtype != AIR_AIRCRAFT) return false;

		if (v->state == FLYING) {
			v->mod_phase = ModularPhase::Fly;
			v->mod_leg = LEG_INBOUND;
			v->mod_threshold = INVALID_TILE;
			v->mod_dir = DiagDirection::Begin;
		} else if (v->vehstatus.Test(VehState::Hidden) && IsPieceOf(st, v->tile, AirportPiece::Hangar)) {
			v->mod_phase = ModularPhase::Hangar;
		} else {
			return false;
		}
	} else if (!modular) {
		if (v->mod_phase != ModularPhase::Fly) LeaveVanishedAirport(v);
		v->mod_phase = ModularPhase::None;
		return false;
	}

	switch (v->mod_phase) {
		case ModularPhase::Hangar: MoveHangar(v, st); break;
		case ModularPhase::Taxi: MoveTaxi(v, st); break;
		case ModularPhase::Pushback: MovePushback(v, st); break;
		case ModularPhase::Stand: MoveStand(v, st); break;
		case ModularPhase::Roll:
		case ModularPhase::Climb: MoveTakeoff(v); break;
		case ModularPhase::Fly: MoveFly(v, st); break;
		case ModularPhase::Approach: MoveApproach(v); break;
		case ModularPhase::Rollout: MoveRollout(v, st); break;
		default: NOT_REACHED();
	}
	return true;
}

/**
 * Whether a plane holds, stands on or is on its way into or across a piece, so the piece cannot go.
 * @param tile The piece's tile.
 * @return True when a plane uses it.
 */
bool IsAirportPieceInUse(TileIndex tile)
{
	if (HasAirportPieceReservation(tile)) return true;
	/* A hangar is never held, and a runway a plane's way crosses is held only once the plane stands in front of it. */
	const AirportPiece kind = GetAirportPieceKind(tile);
	if (kind != AirportPiece::Hangar && kind != AirportPiece::Runway) return false;

	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft()) continue;
		if (v->tile == tile || Contains(v->mod_path, tile)) return true;
	}
	return false;
}

/**
 * Whether a plane holds the runway along @p axis through a crossing, so that runway cannot leave it.
 * @param tile The crossing's tile, in the middle of both runways.
 * @param axis The runway's axis.
 * @return True when a plane holds that runway.
 */
bool IsRunwayAxisHeld(TileIndex tile, Axis axis)
{
	const TileIndex next = TileAddByDiagDir(tile, AxisToDiagDir(axis));
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (v->IsNormalAircraft() && Contains(v->mod_runway, tile) && Contains(v->mod_runway, next)) return true;
	}
	return false;
}

/** Sets the holds on pieces again from the planes' saved paths, walked in index order, after a save loads. */
void AfterLoadModularAircraftHolds()
{
	for (const Station *st : Station::Iterate()) {
		if (!st->airport.IsModular()) continue;
		for (TileIndex tile : st->airport) {
			if (st->TileBelongsToAirport(tile)) SetAirportPieceReservation(tile, false);
		}
	}

	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft()) continue;
		for (TileIndex tile : v->mod_path) {
			if (IsHeldByPath(tile)) SetAirportPieceReservation(tile, true);
		}
		for (TileIndex tile : v->mod_runway) {
			if (IsAirportPieceTile(tile, AirportPiece::Runway)) SetAirportPieceReservation(tile, true);
		}
	}
}

/**
 * Compares the holds on a modular airport's pieces with what its planes' paths say, for tests.
 * @param st The airport's station.
 * @return The pieces held, those held for no plane and those a plane counts on that are not held.
 */
ModularHoldCheck CheckModularAircraftHolds(const Station *st)
{
	std::vector<TileIndex> wanted;
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft()) continue;
		std::vector<TileIndex> own;
		for (TileIndex tile : v->mod_path) {
			if (IsHeldByPath(tile)) own.push_back(tile);
		}
		for (TileIndex tile : v->mod_runway) {
			if (IsAirportPieceTile(tile, AirportPiece::Runway)) own.push_back(tile);
		}
		std::ranges::sort(own);
		const auto [last, end] = std::ranges::unique(own);
		own.erase(last, end);
		wanted.insert(wanted.end(), own.begin(), own.end());
	}

	ModularHoldCheck check;
	for (TileIndex tile : st->airport) {
		if (!st->TileBelongsToAirport(tile)) continue;

		const bool held = HasAirportPieceReservation(tile);
		const auto holders = std::ranges::count(wanted, tile);
		if (held) check.held++;
		if (held && holders == 0) check.stale++;
		if (holders > 0 && !held) check.missing++;
		if (holders > 1) check.shared++;
	}
	return check;
}

/**
 * How a modular airport's runway is used right now, for tests.
 * @param st The airport's station.
 * @param runway One of its runways.
 * @return The way planes roll down it, who used it last and how many planes wait for it.
 */
ModularRunwayStatus GetModularRunwayStatus(const Station *st, const ModularRunway &runway)
{
	const std::vector<const ModularRunway *> group = RunwayTurnGroup(st, runway);
	ModularRunwayStatus status{GetRunwayWindRoll(runway), HasGroupLandedLast(group), !IsRunwayFree(runway)};
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft() || v->targetairport != st->index || v->vehstatus.Test(VehState::Crashed)) continue;

		if (v->mod_phase == ModularPhase::Fly) {
			if (v->mod_leg != LEG_INBOUND && RunwayAt(st, v->mod_threshold, v->mod_dir) == &runway) status.landers++;
			continue;
		}
		const RunwayWaitFor waiting = FindRunwayWait(v, st);
		if (waiting.runway != &runway) continue;
		switch (waiting.wait) {
			case RunwayWait::Takeoff: status.departers++; break;
			case RunwayWait::Crossing: status.crossers++; break;
			default: break;
		}
	}
	return status;
}
