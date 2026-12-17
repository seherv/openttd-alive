/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_roadruns_console.cpp Test command that measures how far town roads run straight and what slows buses in towns
 * (DESIGN.md Straight runs). It reads the map and vehicles only. Hidden unless the game started with PEEPS_TEST=1.
 */

#include "../stdafx.h"
#include "peep.h"
#include "peep_console.h"
#include "peep_freight_wait.h"
#include "peep_line.h"
#include "peep_roadruns.h"
#include "../bridge.h"
#include "../bridge_map.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../console_func.h"
#include "../direction_func.h"
#include "../map_func.h"
#include "../motorway.h"
#include "../road_func.h"
#include "../road_light.h"
#include "../landscape.h"
#include "../road_map.h"
#include "../road_stair.h"
#include "../roadveh.h"
#include "../station_map.h"
#include "../tile_map.h"
#include "../town.h"
#include "../track_func.h"
#include "../tunnelbridge_map.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "../table/road_bend_bands.h"

#include "../safeguards.h"

uint32_t _road_runs_sample_ticks = 0;

namespace {

/** Longest run a histogram keeps apart. Longer runs share its last slot. */
constexpr uint RUN_CAP = 128;
/** Tiles in runs, by run length. */
using RunHistogram = std::array<uint64_t, RUN_CAP + 1>;

enum class RoadClass : uint8_t { Main, Street, Company, Other, All };
constexpr std::array<std::string_view, 5> ROAD_CLASS_NAMES = {"main", "street", "company", "other", "all"};

enum class RunSize : uint8_t { Village, Town, City, All };
constexpr std::array<std::string_view, 4> RUN_SIZE_NAMES = {"village", "town", "city", "all"};

/** Why a corner cuts a run short, judged from the land round it, first match in this order. */
enum class CornerCause : uint8_t { Company, MainStair, StreetStair, LoopBack, Join, Slope, Obstacle, RoadBeside, House, Open, End };
constexpr std::array<std::string_view, 10> CORNER_CAUSE_NAMES = {
	"company road", "main staircase", "street staircase", "loop back", "join", "slope", "water/rail/other", "road beside", "house ahead", "open land ahead"};

/** Runs this short or shorter count as short. */
constexpr uint SHORT_RUN = 2;

RunSize SizeOfTown(const Town *t)
{
	if (t->larger_town) return RunSize::City;
	return t->cache.population < PEEP_TOWN_STEP_RESIDENTS ? RunSize::Village : RunSize::Town;
}

/** Whether three or more roads meet on @p tile. A pair is two roads side by side and a V tile alone a turn, never a junction. */
bool IsJoinTile(TileIndex tile)
{
	if (!IsRoadHalfPieceTile(tile)) return RoadRunBits(tile).Count() >= 3;
	if (IsRoadHalfPieceMixedTile(tile)) return true;
	if (!IsRoadHalfPieceVTile(tile)) return false;
	const DiagDirection joint = GetRoadHalfPieceJoint(tile);
	const TileIndex beyond = RoadRunStep(tile, joint);
	return beyond != INVALID_TILE && RoadRunBits(beyond).Any(DiagDirToRoadBits(ReverseDiagDir(joint)));
}

RoadClass ClassOfRoad(TileIndex tile)
{
	const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
	if (Company::IsValidID(owner)) return RoadClass::Company;
	if (owner != OWNER_TOWN) return RoadClass::Other;
	if (GetRoadTypeRoad(tile) == GetTownMainRoadType()) return RoadClass::Main;
	return RoadClass::Street;
}

struct RunScope {
	uint64_t tiles = 0;
	uint64_t corners = 0;
	uint64_t stairs = 0; ///< Corners with a corner the other way within STAIR_REACH tiles.
	uint64_t dead_ends = 0;
	RunHistogram runs{};
	uint64_t pieces = 0; ///< Diagonal pieces in runs of 2 or more, each carriageway of a pair on its own.
	uint64_t diagonal_runs = 0;
	RunHistogram diagonal{}; ///< Pieces in diagonal runs, by run length in pieces.
};

struct TownRuns {
	RunScope scope;
	uint64_t main_tiles = 0;
};

struct Census {
	std::array<std::array<RunScope, 5>, 4> scopes{}; ///< By town size, then road class.
	std::array<std::array<uint64_t, to_underlying(CornerCause::End)>, 5> causes{}; ///< Corners that end a short run, by road class.
	std::array<uint, 3> towns{};
	std::vector<TownRuns> by_town;
	std::vector<TileIndex> main_stairs; ///< Tiles of main road staircase corners, to find what laid them.
};

template <typename F>
void ForEachScope(Census &census, RunSize size, RoadClass road_class, F &&add)
{
	for (RunSize s : {size, RunSize::All}) {
		for (RoadClass c : {road_class, RoadClass::All}) add(census.scopes[to_underlying(s)][to_underlying(c)]);
	}
}

/** What the land straight ahead of a corner holds, for a corner entered from @p arm. */
CornerCause AheadCause(TileIndex corner, DiagDirection arm)
{
	const TileIndex ahead = RoadRunStep(corner, ReverseDiagDir(arm));
	if (ahead == INVALID_TILE) return CornerCause::Obstacle;
	switch (GetTileType(ahead)) {
		case TileType::House: return CornerCause::House;
		case TileType::Road: return CornerCause::RoadBeside;
		case TileType::Clear:
		case TileType::Trees:
			return GetTileSlope(ahead) == SLOPE_FLAT ? CornerCause::Open : CornerCause::Slope;
		default: return CornerCause::Obstacle;
	}
}

/** Why the corner on @p tile cuts a short run, or CornerCause::End when both its runs are longer than SHORT_RUN. */
CornerCause ShortRunCause(TileIndex tile, RoadBits bits, RoadClass road_class, const CornerPartners &partners)
{
	const std::array<DiagDirection, 2> arms = CornerArms(bits);
	bool short_run = false;
	bool joins = false;
	for (DiagDirection arm : arms) {
		const Axis axis = DiagDirToAxis(arm);
		uint length = 0;
		TileIndex next = RoadRunStep(tile, arm);
		while (length <= SHORT_RUN && RoadRunsAlong(next, axis)) {
			length++;
			next = RoadRunStep(next, arm);
		}
		if (length > SHORT_RUN) continue;
		short_run = true;
		if (next != INVALID_TILE && IsJoinTile(next)) joins = true;
	}
	if (!short_run) return CornerCause::End;
	if (road_class == RoadClass::Company) return CornerCause::Company;
	if (partners.Zigzags()) return road_class == RoadClass::Main ? CornerCause::MainStair : CornerCause::StreetStair;
	if (partners.loop) return CornerCause::LoopBack;
	if (joins) return CornerCause::Join;
	if (GetTileSlope(tile) != SLOPE_FLAT) return CornerCause::Slope;
	return std::min(AheadCause(tile, arms[0]), AheadCause(tile, arms[1]));
}

/** A half-tile piece: its tile and its corner track. */
struct PieceAt {
	TileIndex tile;
	Track track;
};

/** The piece across edge @p side of @p at that carries its line on, as RoadHalfPieceContinuesAcross, or none. */
std::optional<PieceAt> PieceAcross(PieceAt at, DiagDirection side)
{
	const TileIndex beyond = RoadRunStep(at.tile, side);
	if (beyond == INVALID_TILE || !IsRoadHalfPieceTile(beyond)) return std::nullopt;
	const TrackBits on = GetRoadHalfPieces(beyond) & RoadHalfPiecesOpposite(TrackToTrackBits(at.track));
	if (on == TRACK_BIT_NONE) return std::nullopt;
	return PieceAt{beyond, FindFirstTrack(on)};
}

/** The edge of piece @p at other than @p side. */
DiagDirection OtherPieceEdge(PieceAt at, DiagDirection side)
{
	const DiagDirection (&edges)[2] = ROAD_HALF_PIECE_EDGES[at.track - TRACK_UPPER];
	return edges[0] == side ? edges[1] : edges[0];
}

/**
 * Counts each line of pieces running on as one diagonal run, by its length in pieces, for the town of each of its tiles,
 * with the town and class of its first piece in a town. A pair's carriageways count as two runs, and a piece that draws
 * as a stock corner is counted with the corners instead.
 */
void CountDiagonalRuns(Census &census, const std::vector<const Town *> &town_of)
{
	std::vector<uint8_t> seen(Map::Size(), 0);
	const auto mark = [&seen](PieceAt at) {
		uint8_t &bits = seen[at.tile.base()];
		const uint8_t bit = 1 << (at.track - TRACK_UPPER);
		if (bits & bit) return false;
		bits |= bit;
		return true;
	};
	std::vector<PieceAt> run;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsRoadHalfPieceTile(tile)) continue;
		for (Track track : SetTrackBitIterator(GetRoadHalfPieces(tile))) {
			const PieceAt first{tile, track};
			if (!mark(first)) continue;
			run.assign(1, first);
			for (const DiagDirection start : ROAD_HALF_PIECE_EDGES[track - TRACK_UPPER]) {
				PieceAt at = first;
				DiagDirection side = start;
				for (std::optional<PieceAt> next = PieceAcross(at, side); next.has_value() && mark(*next); next = PieceAcross(at, side)) {
					side = OtherPieceEdge(*next, ReverseDiagDir(side));
					at = *next;
					run.push_back(at);
				}
			}
			const std::array<RoadBits, 2> corners = RoadCornersOf(tile);
			const RoadBits first_bits = RoadHalfPiecesToRoadBits(TrackToTrackBits(track));
			if (run.size() == 1 && std::ranges::find(corners, first_bits) != corners.end()) continue;
			const size_t slot = std::min<size_t>(run.size(), RUN_CAP);
			std::set<const Town *> towns;
			std::optional<PieceAt> first_in_town;
			for (const PieceAt &part : run) {
				const Town *town = town_of[part.tile.base()];
				if (town == nullptr) continue;
				towns.insert(town);
				if (!first_in_town.has_value()) first_in_town = part;
				const auto add = [slot](RunScope &scope) {
					scope.pieces++;
					scope.diagonal[slot]++;
				};
				add(census.by_town[town->index.base()].scope);
				ForEachScope(census, SizeOfTown(town), ClassOfRoad(part.tile), add);
			}
			for (const Town *town : towns) census.by_town[town->index.base()].scope.diagonal_runs++;
			if (!first_in_town.has_value()) continue;
			const Town *run_town = town_of[first_in_town->tile.base()];
			ForEachScope(census, SizeOfTown(run_town), ClassOfRoad(first_in_town->tile), [](RunScope &scope) { scope.diagonal_runs++; });
		}
	}
}

Census TakeCensus()
{
	Census census;
	census.by_town.resize(Town::GetPoolSize());
	for (const Town *t : Town::Iterate()) census.towns[to_underlying(SizeOfTown(t))]++;

	std::vector<const Town *> town_of(Map::Size(), nullptr);
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		const RoadBits bits = RoadRunBits(tile);
		if (bits.None()) continue;
		const Town *town = CalcClosestTownFromTile(tile);
		if (town == nullptr || DistanceSquare(tile, town->xy) > town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]) continue;
		town_of[tile.base()] = town;
		const RunSize size = SizeOfTown(town);
		const RoadClass road_class = ClassOfRoad(tile);
		TownRuns &town_runs = census.by_town[town->index.base()];
		town_runs.scope.tiles++;
		if (road_class == RoadClass::Main) town_runs.main_tiles++;
		ForEachScope(census, size, road_class, [](RunScope &scope) { scope.tiles++; });
		if (bits.Count() == 1) ForEachScope(census, size, road_class, [](RunScope &scope) { scope.dead_ends++; });
		for (RoadBits corner : RoadCornersOf(tile)) {
			if (corner == ROAD_NONE) break;
			const CornerPartners partners = FindCornerPartners(tile, corner);
			town_runs.scope.corners++;
			if (partners.Zigzags()) town_runs.scope.stairs++;
			ForEachScope(census, size, road_class, [&](RunScope &scope) {
				scope.corners++;
				if (partners.Zigzags()) scope.stairs++;
			});
			const CornerCause cause = ShortRunCause(tile, corner, road_class, partners);
			if (cause == CornerCause::End) continue;
			if (cause == CornerCause::MainStair) census.main_stairs.push_back(tile);
			census.causes[to_underlying(road_class)][to_underlying(cause)]++;
			census.causes[to_underlying(RoadClass::All)][to_underlying(cause)]++;
		}
	}

	std::vector<TileIndex> run;
	for (Axis axis : {Axis::X, Axis::Y}) {
		const DiagDirection back = axis == Axis::X ? DiagDirection::NE : DiagDirection::NW;
		const DiagDirection ahead = ReverseDiagDir(back);
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!RoadRunsAlong(tile, axis) || RoadRunsAlong(RoadRunStep(tile, back), axis)) continue;
			run.clear();
			for (TileIndex next = tile; RoadRunsAlong(next, axis); next = RoadRunStep(next, ahead)) run.push_back(next);
			const size_t slot = std::min<size_t>(run.size(), RUN_CAP);
			for (TileIndex part : run) {
				const Town *town = town_of[part.base()];
				if (town == nullptr) continue;
				census.by_town[town->index.base()].scope.runs[slot]++;
				ForEachScope(census, SizeOfTown(town), ClassOfRoad(part), [slot](RunScope &scope) { scope.runs[slot]++; });
			}
		}
	}
	CountDiagonalRuns(census, town_of);
	return census;
}

/** The run length at or under which @p share of the run tiles lie. */
uint RunPercentile(const RunHistogram &runs, uint64_t total, double share)
{
	uint64_t seen = 0;
	for (uint length = 1; length <= RUN_CAP; length++) {
		seen += runs[length];
		if (seen >= share * total) return length;
	}
	return RUN_CAP;
}

uint64_t RunTiles(const RunHistogram &runs, uint from, uint to)
{
	uint64_t tiles = 0;
	for (uint length = from; length <= std::min(to, RUN_CAP); length++) tiles += runs[length];
	return tiles;
}

double Share(uint64_t part, uint64_t whole)
{
	return whole == 0 ? 0.0 : 100.0 * part / whole;
}

std::string FormatRuns(const RunHistogram &runs)
{
	const uint64_t total = RunTiles(runs, 1, RUN_CAP);
	if (total == 0) return "no runs";
	return fmt::format("run median {} p75 {} p90 {}, tiles in runs of 1-2 {:.0f}% 3-5 {:.0f}% 6-10 {:.0f}% 11+ {:.0f}%",
			RunPercentile(runs, total, 0.5), RunPercentile(runs, total, 0.75), RunPercentile(runs, total, 0.9),
			Share(RunTiles(runs, 1, 2), total), Share(RunTiles(runs, 3, 5), total), Share(RunTiles(runs, 6, 10), total),
			Share(RunTiles(runs, 11, RUN_CAP), total));
}

std::string FormatScope(const RunScope &scope)
{
	return fmt::format("tiles {}, corners/100 {:.1f}, stairs/100 {:.1f}, dead ends/100 {:.1f}, {}", scope.tiles,
			Share(scope.corners, scope.tiles), Share(scope.stairs, scope.tiles), Share(scope.dead_ends, scope.tiles), FormatRuns(scope.runs));
}

void PrintCensus()
{
	const Census census = TakeCensus();
	IConsolePrint(CC_DEFAULT, "roadruns census: {} villages, {} towns, {} cities", census.towns[0], census.towns[1], census.towns[2]);
	for (RunSize size : {RunSize::All, RunSize::Village, RunSize::Town, RunSize::City}) {
		for (RoadClass road_class : {RoadClass::All, RoadClass::Main, RoadClass::Street, RoadClass::Company, RoadClass::Other}) {
			const RunScope &scope = census.scopes[to_underlying(size)][to_underlying(road_class)];
			if (scope.tiles == 0) continue;
			IConsolePrint(CC_DEFAULT, "roadruns {} {}: {}", RUN_SIZE_NAMES[to_underlying(size)], ROAD_CLASS_NAMES[to_underlying(road_class)], FormatScope(scope));
			if (scope.pieces == 0) continue;
			IConsolePrint(CC_DEFAULT, "roadruns {} {} diagonal: runs {}, pieces {}, {}", RUN_SIZE_NAMES[to_underlying(size)],
					ROAD_CLASS_NAMES[to_underlying(road_class)], scope.diagonal_runs, scope.pieces, FormatRuns(scope.diagonal));
		}
	}
	for (RoadClass road_class : {RoadClass::All, RoadClass::Main, RoadClass::Street}) {
		const auto &causes = census.causes[to_underlying(road_class)];
		uint64_t total = 0;
		for (uint64_t count : causes) total += count;
		std::string line = fmt::format("roadruns short-run corners {} {}:", ROAD_CLASS_NAMES[to_underlying(road_class)], total);
		for (size_t i = 0; i < causes.size(); i++) {
			if (causes[i] != 0) line += fmt::format(" {} {:.0f}%,", CORNER_CAUSE_NAMES[i], Share(causes[i], total));
		}
		if (line.back() == ',') line.pop_back();
		IConsolePrint(CC_DEFAULT, "{}", line);
	}
	std::string stairs = fmt::format("roadruns main staircase corners {}:", census.main_stairs.size());
	for (TileIndex tile : census.main_stairs) stairs += fmt::format(" {},{}", TileX(tile), TileY(tile));
	IConsolePrint(CC_DEFAULT, "{}", stairs);
}

/** Prints the @p count towns with the most corners per road tile, among those with at least 100 road tiles. */
void PrintJaggedTowns(uint count)
{
	const Census census = TakeCensus();
	std::vector<const Town *> towns;
	for (const Town *t : Town::Iterate()) {
		if (census.by_town[t->index.base()].scope.tiles >= 100) towns.push_back(t);
	}
	const auto corner_rate = [&census](const Town *t) {
		const RunScope &scope = census.by_town[t->index.base()].scope;
		return static_cast<double>(scope.corners) / scope.tiles;
	};
	std::ranges::sort(towns, std::greater{}, corner_rate);
	if (towns.size() > count) towns.resize(count);
	for (const Town *t : towns) {
		const TownRuns &runs = census.by_town[t->index.base()];
		IConsolePrint(CC_DEFAULT, "roadruns town {} {} ({}, {} residents, at {} {}): main {}, {}", t->index.base(), t->GetCachedName(),
				RUN_SIZE_NAMES[to_underlying(SizeOfTown(t))], t->cache.population, TileX(t->xy), TileY(t->xy), runs.main_tiles, FormatScope(runs.scope));
	}
}

/** Why a bus samples under 95% of the speed it could hold. */
enum class BusCause : uint8_t { Corner, AfterCorner, Stop, Light, Behind, Slope, TurnBack, Breakdown, Other, End };
constexpr std::array<std::string_view, 9> BUS_CAUSE_NAMES = {
	"corner", "after corner", "stop", "light or zebra", "behind a vehicle", "slope", "turn back", "breakdown", "other"};

/** Where a bus's time goes, out of all the time the sampler saw it. */
enum class BusTime : uint8_t {
	Driving, ToDepot, Standing, Stuck, Stop, Broken,
	DepotIdle, DepotCrew, DepotStopped, DepotUnbunch, DepotOrder, DepotBroken, DepotOther, Stopped, Crashed, End,
};
constexpr std::array<std::string_view, 15> BUS_TIME_NAMES = {
	"driving", "driving to a depot", "standing on the road", "stuck", "at a stop", "broken down",
	"idling in a depot for its line", "waiting for its crew in a depot", "stopped otherwise in a depot", "unbunching in a depot",
	"loading or waiting in a depot", "broken down in a depot", "in a depot otherwise", "stopped", "crashed"};

/** Standing still on the road this long counts as stuck: far past any light, queue or turn wait. */
constexpr uint32_t STUCK_TICKS = 2000;

/** What the sampler remembers of one bus between samples. */
struct BusTrack {
	TileIndex tile = INVALID_TILE;
	DiagDirection heading = DiagDirection::Invalid;
	uint32_t run = 0; ///< Straight tiles since the last turn, the tile it is on not yet among them.
	bool run_known = false; ///< It turned since the sampler started, so the run counts from its start.
	TileIndex run_from = INVALID_TILE;
	BusCause last = BusCause::End; ///< The last cause seen under 95%, which a speed-up after it inherits.
	uint32_t standing = 0; ///< Ticks it stood still on the road without a break.
};

struct LongRun {
	uint32_t length;
	TileIndex from;
	TileIndex to;
};

/** Corners and tiles driven in one 8 by 8 block of the map. */
struct BusBlock {
	uint32_t corners = 0;
	uint32_t tiles = 0;
};

constexpr uint BLOCK_SHIFT = 3;
constexpr size_t LONG_RUNS_KEPT = 5;

struct BusSampler {
	uint32_t interval = 2;
	uint32_t ticks_armed = 0;
	uint32_t ticks_run = 0;
	uint64_t loading = 0;
	uint64_t moving = 0;
	uint64_t at_speed = 0;
	uint64_t speed_sum = 0; ///< cur_speed over moving samples, against hold_sum for the share of its speed a bus keeps.
	uint64_t hold_sum = 0;
	std::array<uint64_t, to_underlying(BusCause::End)> below{};
	uint64_t tiles = 0;
	uint64_t corners = 0;
	uint64_t turn_backs = 0;
	RunHistogram runs{};
	std::vector<LongRun> longest;
	std::unordered_map<uint32_t, BusTrack> tracks;
	std::unordered_map<uint32_t, BusBlock> blocks;
	std::unordered_set<uint32_t> buses;
	std::array<uint64_t, to_underlying(BusTime::End)> time{};
	std::unordered_map<uint32_t, uint64_t> depot_other; ///< Ticks buses spent "in a depot otherwise", by depot tile.
	std::unordered_set<uint32_t> seen; ///< Every bus sampled, in a depot or not.
	std::unordered_map<uint32_t, std::pair<uint32_t, TileIndex>> stuck; ///< Each stuck bus's longest stand and where.
	uint64_t piece_parts = 0; ///< Road vehicle parts of any kind seen on half-tile pieces, each sample.
	uint64_t piece_outside = 0; ///< Of those, the ones standing outside the half their piece covers.
	uint64_t piece_off_state = 0; ///< Of those, the ones in a state that is no trackdir, which pieces never hold.
	uint64_t piece_overtaking = 0; ///< Of those, the ones in the overtaking lane.
	uint64_t piece_bunched = 0; ///< Of those, articulated parts standing on the part ahead of them.
	std::string piece_first_outside; ///< The first part found outside, for the report.
	uint64_t one_way_parts = 0; ///< Road vehicle parts seen on a tile whose piece has a way set, each sample.
	uint64_t one_way_against = 0; ///< Of those, the ones driving a trackdir the tile's way leaves out, or turning back off a junction.
	std::string one_way_first_against; ///< The first part found against the way, for the report.
	std::set<std::pair<TileIndex, Trackdir>> one_way_seen; ///< Each tile and trackdir a part drove on a tile with a way, for the test to check against the ways it laid.
	uint64_t bend_parts = 0; ///< Road vehicle parts seen on a straight road's half a piece's bend spreads into, each sample.
	uint64_t bend_outside = 0; ///< Of those, the ones standing off the bend's drawn road.
	std::string bend_first_outside; ///< The first part found off it, for the report.
	uint64_t asphalt_parts = 0; ///< Road vehicle parts seen on a piece tile, each sample.
	uint64_t asphalt_outside = 0; ///< Of those, the ones standing off the tile's drawn asphalt.
	uint64_t asphalt_reseated = 0; ///< Off it too, but where a re-seat left them until their next step.
	std::string asphalt_first_outside; ///< The first part found off it, for the report.
};

BusSampler _bus_sampler;

uint32_t BlockOf(TileIndex tile)
{
	return (TileX(tile) >> BLOCK_SHIFT) | (TileY(tile) >> BLOCK_SHIFT) << 16;
}

bool IsBus(const RoadVehicle *v)
{
	if (!v->IsFrontEngine() || RoadTypeIsTram(v->roadtype) || v->IsCompanyVan()) return false;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0 && IsCargoInClass(u->cargo_type, CargoClass::Passengers)) return true;
	}
	return false;
}

/** The speed @p v could hold where it is on a straight road, as GetCurrentMaxSpeed without the curve limit. */
int BusHoldSpeed(const RoadVehicle *v)
{
	int hold = std::min<int>(v->GetEffectiveMaxSpeed(), v->gcache.cached_max_track_speed);
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->state == RVSB_WORMHOLE && !u->vehstatus.Test(VehState::Hidden)) hold = std::min(hold, GetBridgeSpec(GetBridgeType(u->tile))->speed * 2);
	}
	return std::min<int>(hold, v->current_order.GetMaxSpeed() * 2);
}

/** Whether @p v stands at the stop line of a light or zebra that holds its way in. It is timed by the light, not by cur_speed, which a held vehicle picks up again each tick. */
bool IsHeldByLight(const RoadVehicle *v)
{
	if (v->state > RVSB_TRACKDIR_MASK) return false;
	const DiagDirection exit = TrackdirToExitdir(static_cast<Trackdir>(v->state));
	std::optional<RoadLightStop> stop;
	if (const std::optional<SceneHoldLine> line = SceneHoldLineOn(v->tile, exit); line.has_value()) stop = line->stop;
	const TileIndex ahead = RoadRunStep(v->tile, exit);
	if (!stop.has_value() && ahead != INVALID_TILE) stop = RoadLightStopFor(v, ahead, exit);
	/* By the stop's light, keyed on a two-tile box's lower tile, which the tile ahead need not be. */
	return stop.has_value() && RoadLightWaited(stop->lit, stop->slot) != 0;
}

/** Whether @p v is at a stop it calls at, since every vehicle that passes through a drive-through stop is marked in it. */
bool IsAtCalledStop(const RoadVehicle *v)
{
	if (v->layby_station != StationID::Invalid() || v->current_order.IsType(OT_LEAVESTATION)) return true;
	if (IsInsideMM(v->state, RVSB_IN_ROAD_STOP, RVSB_IN_ROAD_STOP_END)) return true;
	if (!IsInsideMM(v->state, RVSB_IN_DT_ROAD_STOP, RVSB_IN_DT_ROAD_STOP_END) || !IsTileType(v->tile, TileType::Station)) return false;
	return v->current_order.ShouldStopAtStation(v, GetStationIndex(v->tile), false);
}

/** Whether a part of @p v is in a curve that slows it, as GetCurrentMaxSpeed caps it or SlowOriginalModelTurn brakes it. */
bool IsSlowedByCurve(const RoadVehicle *v, int hold)
{
	const bool realistic = _settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Realistic;
	if (realistic && (!_settings_game.vehicle.slow_road_vehicles_in_curves || v->gcache.cached_max_track_speed * 7 / 8 * 20 >= hold * 19)) return false;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		const bool along_piece = u->state <= RVSB_TRACKDIR_MASK && !IsReversingRoadTrackdir(static_cast<Trackdir>(u->state)) && IsRoadHalfPieceTile(u->tile) && !IsLoneRoadHalfPieceTile(u->tile) && !IsLoneRoadHalfPiecePairTile(u->tile) &&
				HasBit(GetRoadHalfPieces(u->tile), TrackdirToTrack(static_cast<Trackdir>(u->state)));
		if (!IsDiagonalDirection(u->direction) && !IsMotorwayPeelTurn(u->tile) && !along_piece) return true;
	}
	return false;
}

/** Whether @p cause leaves a bus speeding up afterwards, so a curve met before it is back at speed keeps that cause. */
bool IsSpeedUpCause(BusCause cause)
{
	return cause == BusCause::Stop || cause == BusCause::Light || cause == BusCause::Behind || cause == BusCause::TurnBack ||
			cause == BusCause::Breakdown;
}

/** What holds @p v under speed right now, or BusCause::End when nothing on its tile does. */
BusCause ImmediateCause(const RoadVehicle *v, int hold, BusCause last)
{
	if (v->breakdown_ctr == 1) return BusCause::Breakdown;
	if (v->state <= RVSB_TRACKDIR_MASK && IsReversingRoadTrackdir(static_cast<Trackdir>(v->state))) return BusCause::TurnBack;
	if (IsAtCalledStop(v)) return BusCause::Stop;
	if (v->blocked_ctr != 0) return BusCause::Behind;
	if (IsHeldByLight(v)) return BusCause::Light;
	if (!IsSpeedUpCause(last) && IsSlowedByCurve(v, hold)) return BusCause::Corner;
	for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->gv_flags.Test(GroundVehicleFlag::GoingUp)) return BusCause::Slope;
	}
	return BusCause::End;
}

void EndBusRun(BusSampler &s, BusTrack &track, TileIndex turn)
{
	if (track.run_known && track.run > 0) {
		s.runs[std::min<uint32_t>(track.run, RUN_CAP)] += track.run;
		const bool kept = std::ranges::any_of(s.longest, [&](const LongRun &r) { return r.from == track.run_from && r.to == turn; });
		if (!kept) {
			s.longest.push_back({track.run, track.run_from, turn});
			std::ranges::sort(s.longest, std::greater{}, &LongRun::length);
			if (s.longest.size() > LONG_RUNS_KEPT) s.longest.pop_back();
		}
	}
	track.run_known = true;
	track.run = 0;
}

/** Follows a bus onto @p tile and counts a turn on the tile it left when its heading changed. */
void FollowBus(BusSampler &s, BusTrack &track, TileIndex tile)
{
	if (tile == track.tile) return;
	const TileIndex from = track.tile;
	track.tile = tile;
	if (from == INVALID_TILE) return;
	const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(from));
	const int dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(from));
	if ((dx != 0) == (dy != 0)) {
		/* Off its road, as out of a depot or a crash, so start over. */
		track = BusTrack{};
		track.tile = tile;
		return;
	}
	const DiagDirection heading = dx != 0 ? (dx > 0 ? DiagDirection::SW : DiagDirection::NE) : (dy > 0 ? DiagDirection::SE : DiagDirection::NW);
	const uint32_t steps = std::abs(dx) + std::abs(dy);
	s.tiles += steps;
	s.blocks[BlockOf(tile)].tiles += steps;
	if (track.heading == DiagDirection::Invalid) {
		track.run = steps - 1;
	} else if (heading == track.heading) {
		track.run += steps;
	} else {
		if (heading == ReverseDiagDir(track.heading)) {
			s.turn_backs++;
		} else {
			s.corners++;
			s.blocks[BlockOf(from)].corners++;
		}
		EndBusRun(s, track, from);
		track.run = steps - 1;
		track.run_from = tile;
	}
	track.heading = heading;
}

/** Files the sample's time under where @p v is, and counts how long it stands still on the road. */
void CountBusTime(BusSampler &s, BusTrack &track, const RoadVehicle *v)
{
	BusTime where = v->current_order.IsType(OT_GOTO_DEPOT) ? BusTime::ToDepot : BusTime::Driving;
	if (v->current_order.IsType(OT_LOADING) || v->current_order.IsType(OT_WAITING)) {
		where = BusTime::Stop;
	} else if (v->breakdown_ctr == 1 && v->breakdown_type != BREAKDOWN_LOW_SPEED && v->breakdown_type != BREAKDOWN_LOW_POWER) {
		where = BusTime::Broken;
	} else if (v->cur_speed == 0) {
		where = BusTime::Standing;
	}
	track.standing = where == BusTime::Standing ? track.standing + s.interval : 0;
	if (track.standing >= STUCK_TICKS) {
		where = BusTime::Stuck;
		auto &[longest, at] = s.stuck[v->index.base()];
		if (track.standing > longest) {
			longest = track.standing;
			at = v->tile;
		}
	}
	s.time[to_underlying(where)] += s.interval;
}

/** Why crashed or in-depot @p v is off the road, checked in the order RoadVehController holds it. */
BusTime DepotTime(const RoadVehicle *v)
{
	if (v->vehstatus.Test(VehState::Crashed)) return BusTime::Crashed;
	if (VehicleWaitsInDepot(v)) return BusTime::DepotIdle;
	if (v->breakdown_ctr == 1) return BusTime::DepotBroken;
	if (v->IsRoadVehicleStopped()) return BusTime::DepotStopped;
	if (v->current_order.IsType(OT_LOADING) || v->current_order.IsType(OT_WAITING)) return BusTime::DepotOrder;
	if (v->IsWaitingForUnbunching()) return BusTime::DepotUnbunch;
	if (PeepVehicleHeldForCrew(v)) return BusTime::DepotCrew;
	return BusTime::DepotOther;
}

/**
 * Whether point @p x, @p y of a tile lies in the half @p piece covers, a pixel past the dividing diagonal included.
 */
bool IsInPieceHalf(Track piece, int x, int y)
{
	switch (piece) {
		case TRACK_UPPER: return x + y <= 16;
		case TRACK_LOWER: return x + y >= 14;
		case TRACK_LEFT: return y - x <= 1;
		case TRACK_RIGHT: return y - x >= -1;
		default: return false;
	}
}

/**
 * Whether a part turning back by reversing trackdir @p state at frame @p frame on @p tile does so on a piece with a way,
 * which a one-way straight never allows. At a junction's joint that is the piece or straight the turn is on, elsewhere
 * the piece meeting the tile edge.
 */
static bool TurnsBackOnOneWayPiece(TileIndex tile, Trackdir state, uint frame)
{
	const DiagDirection edge = static_cast<DiagDirection>((state & 1) | ((state >> 3) << 1));
	const TrackdirBits joint_element = JointTurnLeaveTrackdirs(tile, state, frame);
	const TrackBits element = joint_element != TRACKDIR_BIT_MASK ? TrackdirBitsToTrackBits(joint_element)
			: GetRoadHalfPieces(tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
	for (Track piece : SetTrackBitIterator(element & GetRoadHalfPieces(tile))) {
		if (GetRoadHalfPieceTrackWay(tile, piece).Any()) return true;
	}
	return false;
}

/**
 * Checks that a road vehicle part on a half-tile piece stands in the half of the piece it drives
 * (DESIGN.md Diagonal roads).
 */
void SamplePiecePart(BusSampler &s, const RoadVehicle *u)
{
	if (!IsRoadHalfPieceTile(u->tile) || u->vehstatus.Test(VehState::Crashed)) return;
	if (GetRoadHalfPieceWay(u->tile).Any() && u->state <= RVSB_TRACKDIR_MASK) {
		s.one_way_parts++;
		const Trackdir state = static_cast<Trackdir>(u->state);
		const TrackdirBits ways = GetTileTrackStatus(u->tile, TransportType::Road, to_underlying(RoadTramType::Road)).trackdirs;
		const bool against = IsReversingRoadTrackdir(state) ? TurnsBackOnOneWayPiece(u->tile, state, u->frame) : !HasBit(ways, state);
		if (!IsReversingRoadTrackdir(state)) s.one_way_seen.insert({u->tile, state});
		if (against) {
			s.one_way_against++;
			if (s.one_way_first_against.empty()) s.one_way_first_against = fmt::format("vehicle {} at {} {} state {}", u->index, TileX(u->tile), TileY(u->tile), u->state);
		}
	}
	if (IsRoadHalfPieceJunctionTile(u->tile) && u->state <= RVSB_TRACKDIR_MASK) {
		/* On a junction tile, a part on the straight or its extra track, or turning back at the joint or at the
		 * straight's far end, drives no piece's half. */
		const Trackdir state = static_cast<Trackdir>(u->state);
		if (!IsReversingRoadTrackdir(state) && !HasBit(GetRoadHalfPieces(u->tile), TrackdirToTrack(state))) return;
		if (IsReversingRoadTrackdir(state)) {
			const DiagDirection edge = static_cast<DiagDirection>((state & 1) | ((state >> 3) << 1));
			const TrackBits meeting = GetRoadHalfPieces(u->tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
			if (edge == GetRoadHalfPieceJoint(u->tile) || meeting == TRACK_BIT_NONE) return;
		}
	}
	s.piece_parts++;
	if (u->state > RVSB_TRACKDIR_MASK) {
		s.piece_off_state++;
		return;
	}
	if (u->overtaking != 0) s.piece_overtaking++;
	if (u->Previous() != nullptr && u->Previous()->x_pos == u->x_pos && u->Previous()->y_pos == u->y_pos) s.piece_bunched++;
	const Trackdir td = static_cast<Trackdir>(u->state);
	Track piece = INVALID_TRACK;
	if (IsReversingRoadTrackdir(td)) {
		/* A turn runs along the tile edge it heads for, on the piece that meets that edge. */
		const DiagDirection edge = static_cast<DiagDirection>((td & 1) | ((td >> 3) << 1));
		const TrackBits meeting = GetRoadHalfPieces(u->tile) & RoadHalfPiecesMeeting(DiagDirToRoadBits(edge));
		if (meeting != TRACK_BIT_NONE) piece = FindFirstTrack(meeting);
	} else {
		piece = TrackdirToTrack(td);
	}
	const int x = u->x_pos & TILE_UNIT_MASK;
	const int y = u->y_pos & TILE_UNIT_MASK;
	if (piece != INVALID_TRACK && IsInPieceHalf(piece, x, y)) return;
	/* A pair's turn is the U-turn across the median, from one piece's half onto the other's. */
	if (piece != INVALID_TRACK && IsReversingRoadTrackdir(td) && IsRoadHalfPiecePairTile(u->tile) && IsInPieceHalf(static_cast<Track>(piece ^ 1), x, y)) return;
	s.piece_outside++;
	if (s.piece_first_outside.empty()) {
		s.piece_first_outside = fmt::format("vehicle {} at {} {} state {} point {} {}", u->index, TileX(u->tile), TileY(u->tile), u->state, x, y);
	}
}

/**
 * Checks that a road vehicle part on a straight road's half a piece's bend spreads into stands on the bend's drawn road
 * (DESIGN.md Diagonal roads, Map).
 */
void SampleBentPart(BusSampler &s, const RoadVehicle *u)
{
	if (u->state > RVSB_TRACKDIR_MASK || u->vehstatus.Test(VehState::Crashed) || RoadTypeIsTram(u->roadtype)) return;
	const RoadStraightBends bends = GetRoadStraightBends(u->tile);
	const int x = u->x_pos & TILE_UNIT_MASK;
	const int y = u->y_pos & TILE_UNIT_MASK;
	const bool along_x = GetRoadBits(u->tile, RoadTramType::Road) == ROAD_X;
	const int along = along_x ? x : y;
	const DiagDirection half = along_x ? (along < 8 ? DiagDirection::NE : DiagDirection::SW) : (along < 8 ? DiagDirection::NW : DiagDirection::SE);
	const Track across = bends[to_underlying(half)];
	if (across == INVALID_TRACK) return;
	s.bend_parts++;
	if (HasBit(_road_bend_bands[to_underlying(half)][across <= TRACK_LOWER ? 0 : 1][y], x)) return;
	s.bend_outside++;
	if (s.bend_first_outside.empty()) {
		s.bend_first_outside = fmt::format("vehicle {} at {} {} state {} point {} {}", u->index, TileX(u->tile), TileY(u->tile), u->state, x, y);
	}
}

/**
 * Checks that a road vehicle part on a piece tile stands on the asphalt the tile draws (DESIGN.md Diagonal roads).
 */
void SampleAsphaltPart(BusSampler &s, const RoadVehicle *u)
{
	if (!IsRoadHalfPieceTile(u->tile) || u->state > RVSB_TRACKDIR_MASK || u->vehstatus.Test(VehState::Crashed) || RoadTypeIsTram(u->roadtype)) return;
	s.asphalt_parts++;
	const int x = u->x_pos & TILE_UNIT_MASK;
	const int y = u->y_pos & TILE_UNIT_MASK;
	if (IsOnRoadHalfPieceAsphalt(u->tile, x, y)) return;
	/* An end that opened under a standing part leaves it where the old shape put it until its next step. */
	if (_road_veh_turn_stats.hopping.contains(u->index)) {
		s.asphalt_reseated++;
		return;
	}
	s.asphalt_outside++;
	if (s.asphalt_first_outside.empty()) {
		s.asphalt_first_outside = fmt::format("vehicle {} at {} {} state {} frame {} point {} {}", u->index, TileX(u->tile), TileY(u->tile), u->state, u->frame, x, y);
	}
}

void SampleBus(BusSampler &s, const RoadVehicle *v)
{
	const uint32_t id = v->index.base();
	s.seen.insert(id);
	if (v->vehstatus.Test(VehState::Crashed) || v->IsInDepot()) {
		const BusTime where = DepotTime(v);
		s.time[to_underlying(where)] += s.interval;
		if (where == BusTime::DepotOther) s.depot_other[v->tile.base()] += s.interval;
		s.tracks.erase(id);
		return;
	}
	if (v->IsRoadVehicleStopped()) {
		s.time[to_underlying(BusTime::Stopped)] += s.interval;
		s.tracks.erase(id);
		return;
	}
	s.buses.insert(id);
	BusTrack &track = s.tracks[id];
	FollowBus(s, track, v->tile);
	CountBusTime(s, track, v);
	if (v->current_order.IsType(OT_LOADING) || v->current_order.IsType(OT_WAITING)) {
		s.loading += s.interval;
		track.last = BusCause::Stop;
		return;
	}
	s.moving += s.interval;
	const int hold = BusHoldSpeed(v);
	s.speed_sum += static_cast<uint64_t>(std::min<int>(v->cur_speed, hold)) * s.interval;
	s.hold_sum += static_cast<uint64_t>(hold) * s.interval;
	if (v->cur_speed * 20 >= hold * 19) {
		s.at_speed += s.interval;
		track.last = BusCause::End;
		return;
	}
	BusCause cause = ImmediateCause(v, hold, track.last);
	if (cause != BusCause::End) {
		track.last = cause;
	} else if (track.last == BusCause::Corner) {
		cause = BusCause::AfterCorner;
	} else {
		cause = track.last == BusCause::End ? BusCause::Other : track.last;
	}
	s.below[to_underlying(cause)] += s.interval;
}

void PrintBusSampler()
{
	const BusSampler &s = _bus_sampler;
	const uint64_t sampled = s.moving + s.loading;
	IConsolePrint(CC_DEFAULT, "roadruns buses: {} of {} ticks, every {}, {} buses, moving {:.1f}% of their time, loading {:.1f}%", s.ticks_run,
			s.ticks_armed, s.interval, s.buses.size(), Share(s.moving, sampled), Share(s.loading, sampled));
	uint64_t below = 0;
	for (uint64_t count : s.below) below += count;
	/* A road vehicle's speed unit is half a km/h. */
	const double hold_kmh = s.moving == 0 ? 0.0 : s.hold_sum / 2.0 / s.moving;
	std::string line = fmt::format("roadruns buses could hold {:.0f} km/h on average and kept {:.1f}% of it, under 95% of it for {:.1f}% of moving time:",
			hold_kmh, Share(s.speed_sum, s.hold_sum), Share(below, s.moving));
	for (size_t i = 0; i < s.below.size(); i++) line += fmt::format(" {} {:.1f}%,", BUS_CAUSE_NAMES[i], Share(s.below[i], s.moving));
	line.pop_back();
	IConsolePrint(CC_DEFAULT, "{}", line);
	const double per_ten = s.tiles == 0 ? 0.0 : 10.0 / s.tiles;
	const double ticks_a_tile = s.tiles == 0 ? 0.0 : static_cast<double>(s.moving) / s.tiles;
	IConsolePrint(CC_DEFAULT, "roadruns buses drove {} tiles, {:.1f} moving ticks a tile, corners/10 {:.2f}, turn backs/10 {:.2f}, {}", s.tiles, ticks_a_tile,
			s.corners * per_ten, s.turn_backs * per_ten, FormatRuns(s.runs));

	std::vector<std::pair<uint32_t, BusBlock>> blocks(s.blocks.begin(), s.blocks.end());
	std::ranges::sort(blocks, std::greater{}, [](const auto &block) { return block.second.corners; });
	for (size_t i = 0; i < std::min<size_t>(blocks.size(), 6); i++) {
		const auto &[key, block] = blocks[i];
		const TileIndex centre = TileXY(((key & 0xFFFF) << BLOCK_SHIFT) + 4, ((key >> 16) << BLOCK_SHIFT) + 4);
		const Town *town = CalcClosestTownFromTile(centre);
		IConsolePrint(CC_DEFAULT, "roadruns buses turn most at {} {} ({}): {} corners in {} tiles driven", TileX(centre), TileY(centre),
				town == nullptr ? "no town" : town->GetCachedName(), block.corners, block.tiles);
	}
	uint64_t all_time = 0;
	for (uint64_t count : s.time) all_time += count;
	std::string time_line = fmt::format("roadruns buses time: {} buses seen, {} out of a depot:", s.seen.size(), s.buses.size());
	for (size_t i = 0; i < s.time.size(); i++) time_line += fmt::format(" {} {:.1f}%,", BUS_TIME_NAMES[i], Share(s.time[i], all_time));
	time_line.pop_back();
	IConsolePrint(CC_DEFAULT, "{}", time_line);
	std::vector<std::pair<uint32_t, TileIndex>> stuck;
	for (const auto &[id, stand] : s.stuck) stuck.push_back(stand);
	std::ranges::sort(stuck, std::greater{}, [](const auto &stand) { return stand.first; });
	std::vector<std::pair<uint64_t, TileIndex>> depots;
	for (const auto &[tile, ticks] : s.depot_other) depots.emplace_back(ticks, TileIndex{tile});
	std::ranges::sort(depots, std::greater{});
	for (size_t i = 0; i < std::min<size_t>(depots.size(), 5); i++) {
		const auto &[ticks, depot] = depots[i];
		if (!IsRoadDepotTile(depot)) {
			IConsolePrint(CC_DEFAULT, "roadruns buses in depot otherwise {} ticks at {} {}, a depot no more", ticks, TileX(depot), TileY(depot));
			continue;
		}
		std::string standing;
		const TileIndex mouth = TileAddByDiagDir(depot, GetRoadDepotDirection(depot));
		std::unordered_set<uint32_t> listed;
		for (const TileIndex tile : {depot, mouth}) {
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
				const RoadVehicle *front = u->First();
				if (u->IsInDepot() || !listed.insert(front->index.base()).second) continue;
				const std::string_view kind = front->IsCompanyVan() ? "van" : IsBus(front) ? "bus" : "vehicle";
				standing += fmt::format(" {} {} at speed {}, track max {};", kind, front->index, front->cur_speed, front->gcache.cached_max_track_speed);
			}
		}
		if (standing.empty()) standing = " none;";
		standing.pop_back();
		IConsolePrint(CC_DEFAULT, "roadruns buses in depot otherwise {} ticks at {} {}, now in its exit:{}", ticks, TileX(depot), TileY(depot), standing);
	}
	IConsolePrint(CC_DEFAULT, "roadruns buses stuck: {} buses stood {} ticks or more", stuck.size(), STUCK_TICKS);
	for (size_t i = 0; i < std::min<size_t>(stuck.size(), 5); i++) {
		IConsolePrint(CC_DEFAULT, "roadruns buses stuck {} ticks at {} {}", stuck[i].first, TileX(stuck[i].second), TileY(stuck[i].second));
	}
	for (const LongRun &run : s.longest) {
		IConsolePrint(CC_DEFAULT, "roadruns buses long run {} tiles from {} {} to {} {}", run.length, TileX(run.from), TileY(run.from), TileX(run.to), TileY(run.to));
	}
	IConsolePrint(CC_DEFAULT, "roadruns pieces: {} road vehicle parts sampled on pieces, {} outside their half, {} in no drive state, {} overtaking, {} on the part ahead{}",
			s.piece_parts, s.piece_outside, s.piece_off_state, s.piece_overtaking, s.piece_bunched, s.piece_first_outside.empty() ? "" : ", first " + s.piece_first_outside);
	IConsolePrint(CC_DEFAULT, "roadruns oneway: {} road vehicle parts sampled on one-way pieces, {} against the way{}",
			s.one_way_parts, s.one_way_against, s.one_way_first_against.empty() ? "" : ", first " + s.one_way_first_against);
	/* A console line holds a few dozen entries, so the list goes out in lines of 32. */
	std::string seen;
	uint seen_count = 0;
	for (const auto &[tile, td] : s.one_way_seen) {
		seen += fmt::format(" {},{},{}", TileX(tile), TileY(tile), static_cast<uint>(td));
		if (++seen_count % 32 != 0 && seen_count != s.one_way_seen.size()) continue;
		IConsolePrint(CC_DEFAULT, "roadruns onewayseen:{}", seen);
		seen.clear();
	}
	IConsolePrint(CC_DEFAULT, "roadruns bends: {} road vehicle parts sampled on bent halves, {} off the drawn road{}",
			s.bend_parts, s.bend_outside, s.bend_first_outside.empty() ? "" : ", first " + s.bend_first_outside);
	IConsolePrint(CC_DEFAULT, "roadruns asphalt: {} road vehicle parts sampled on piece tiles, {} off the drawn asphalt, {} left off it by a re-seat{}",
			s.asphalt_parts, s.asphalt_outside, s.asphalt_reseated, s.asphalt_first_outside.empty() ? "" : ", first " + s.asphalt_first_outside);
}

bool ConPeepsRoadRuns(std::span<std::string_view> argv)
{
	const std::string_view mode = argv.size() > 1 ? argv[1] : std::string_view{};
	if (mode == "census" && argv.size() == 2) {
		PrintCensus();
		return true;
	}
	if (mode == "towns" && argv.size() <= 3) {
		PrintJaggedTowns(argv.size() == 3 ? ParseArg<uint>(argv[2]).value_or(10) : 10);
		return true;
	}
	if (mode == "buses" && argv.size() == 2) {
		PrintBusSampler();
		return true;
	}
	if (mode == "buses" && argv.size() == 3 && argv[2] == "stop") {
		_road_runs_sample_ticks = 0;
		IConsolePrint(CC_DEFAULT, "roadruns buses: stopped after {} ticks", _bus_sampler.ticks_run);
		return true;
	}
	const std::optional<uint32_t> ticks = argv.size() >= 3 ? ParseArg<uint32_t>(argv[2]) : std::nullopt;
	const std::optional<uint32_t> interval = argv.size() == 4 ? ParseArg<uint32_t>(argv[3]) : std::optional<uint32_t>{2};
	/* Past 4 ticks a bus can cross a whole corner tile between samples, and its turn goes uncounted. */
	if (mode != "buses" || argv.size() > 4 || !ticks.has_value() || *ticks == 0 || !interval.has_value() || !IsInsideMM(*interval, 1, 5)) {
		IConsolePrint(CC_HELP, "Measure how far town roads run straight and what slows buses. 'census' prints, per town size and road class, "
				"road tiles within each town's outer zone, corners, staircase corners and dead ends per 100 tiles, and the straight runs "
				"weighted by tiles. Main is the town's main road type, rings included. A staircase corner has a corner the other way within "
				"2 tiles. A straight run is tiles driven straight, through junctions, between corners and ends. A lone diagonal piece is a "
				"corner. A diagonal line of 2 or more pieces is a diagonal run, on its own line with its length in pieces, each "
				"carriageway of a pair its own run. 'census' then prints why "
				"corners on runs of 2 tiles or less turn, judged from the land. 'towns [count]' lists the towns with the most corners a "
				"tile. 'buses <ticks> [interval]' samples every bus each interval ticks (1 to 4, default 2). 'buses' prints the time under "
				"95% of the speed each could hold by cause, its turns per 10 tiles, its runs, where buses turn most, the longest runs "
				"driven, the share of all bus time in each state, buses standing 2000 ticks or more, and the depots buses sat in for no "
				"listed reason with what stands in their exit. 'buses stop' disarms it. "
				"Usage: 'peeps_roadruns census | towns [count] | buses [<ticks> [interval] | stop]'.");
		return true;
	}
	_bus_sampler = BusSampler{};
	_bus_sampler.interval = *interval;
	_bus_sampler.ticks_armed = *ticks;
	_road_runs_sample_ticks = *ticks;
	IConsolePrint(CC_DEFAULT, "roadruns buses: sampling {} ticks, every {}", *ticks, *interval);
	return true;
}

} // namespace

void SampleRoadRunBuses()
{
	BusSampler &s = _bus_sampler;
	_road_runs_sample_ticks--;
	s.ticks_run++;
	if (s.ticks_run % s.interval != 0) return;
	for (const RoadVehicle *v : RoadVehicle::Iterate()) {
		SamplePiecePart(s, v);
		SampleBentPart(s, v);
		SampleAsphaltPart(s, v);
		if (IsBus(v)) SampleBus(s, v);
	}
}

void RegisterPeepRoadRunsCommands()
{
	IConsole::CmdRegister("peeps_roadruns", ConPeepsRoadRuns, ConHookPeepsTest);
}
