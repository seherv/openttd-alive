/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file ship_berth.cpp Berths: a dock takes one ship at a time, a quay or a pier side one stretch as long as each ship,
 * and the rest wait at anchor in the order they came (DESIGN.md Ports, docs/ports-code.md).
 */

#include "stdafx.h"
#include "ship.h"
#include "ship_depth.h"
#include "station_base.h"
#include "station_map.h"
#include "water_map.h"
#include "industry.h"
#include "date_func.h"
#include "debug.h"
#include "window_func.h"
#include "vehicle_func.h"
#include "widgets/vehicle_widget.h"
#include "pathfinder/water_regions.h"
#include "engine_base.h"
#include "newgrf_badge.h"
#include "cargotype.h"
#include "peeps/peep.h"
#include "peeps/peep_companyship.h"
#include "peeps/peep_crewboat.h"

#include <tuple>
#include <unordered_map>

#include "safeguards.h"

/** Inside this many Manhattan tiles of a docking tile ships ignore each other (CheckDistanceBetweenShips). */
static constexpr uint SHIP_NO_AVOID_RANGE = 3;

/** A ship moored this many days while another waits and no dock is free leaves, so a feeder that brings its load is
 * never locked out. */
static constexpr int64_t BERTH_YIELD_DAYS = 15;

/** Ticks between berth looks of a waiting ship away from a docking tile. Each look weighs every free berth and waiter. */
static constexpr uint BERTH_LOOK_TICKS = 8;

/** Longest stretch a ship takes, in tiles. */
static constexpr uint MAX_SHIP_LENGTH = 8;

/** Pixels between a moored ship's middle and its quay or pier. */
static constexpr int MOOR_GAP = 5;

/** Each ship engine's length in tiles from its set's `peeps_ship_length/<tiles>` badge, 0 for none. */
static std::vector<uint8_t> _ship_lengths;

void BuildShipLengths()
{
	static constexpr std::string_view PREFIX = "peeps_ship_length/";
	_ship_lengths.clear();
	for (const Engine *e : Engine::IterateType(VehicleType::Ship)) {
		for (BadgeID index : e->badges) {
			const Badge *badge = GetBadge(index);
			if (badge == nullptr) continue;
			const uint tiles = BadgeLabelFigure(badge->label, PREFIX).value_or(0);
			if (tiles == 0) continue;
			if (_ship_lengths.size() <= e->index.base()) _ship_lengths.resize(e->index.base() + 1);
			_ship_lengths[e->index.base()] = static_cast<uint8_t>(std::min(tiles, MAX_SHIP_LENGTH));
			break;
		}
	}
}

uint ShipLengthTiles(const Ship *v)
{
	const size_t index = v->engine_type.base();
	if (index >= _ship_lengths.size() || _ship_lengths[index] == 0) return 1;
	return _ship_lengths[index];
}

/** Tiles a long hull at an angle reaches past its own tile toward a quay or pier, or 0 for a ship short enough to turn anywhere. */
uint ShipHullReach(const Ship *v)
{
	const uint length = ShipLengthTiles(v);
	return length < SHIP_SIDEWAYS_TILES ? 0 : std::max<uint>(1, length / 2);
}

/** Whether a quay or pier piece lies within @p reach tiles of @p tile, either way along both axes. */
bool IsNearDockPiece(TileIndex tile, uint reach)
{
	const int span = static_cast<int>(reach);
	for (int dx = -span; dx <= span; dx++) {
		for (int dy = -span; dy <= span; dy++) {
			const TileIndex near = TileAddWrap(tile, dx, dy);
			if (near != INVALID_TILE && IsDockPieceTile(near)) return true;
		}
	}
	return false;
}

/** A berth: a dock's water part with #len 0, or a stretch of mooring tiles along a quay or pier side from its lowest tile. */
struct Berth {
	TileIndex tile = INVALID_TILE;
	uint8_t len = 0;
	DiagDirection side = DiagDirection::Invalid; ///< From a stretch's water to its quay or pier.

	auto operator<=>(const Berth &) const = default;
};

static Berth HeldBerth(const Ship *v)
{
	return {v->berth_tile, v->berth_len, v->berth_side};
}

static void SetBerth(Ship *v, const Berth &berth)
{
	v->berth_tile = berth.tile;
	v->berth_len = berth.len;
	v->berth_side = berth.side;
}

/** The direction a stretch with its quay or pier on @p side runs in, toward higher tiles. */
static DiagDirection StretchDir(DiagDirection side)
{
	return DiagDirToAxis(side) == Axis::X ? DiagDirection::SE : DiagDirection::SW;
}

static TileIndex StretchTile(const Berth &stretch, uint i)
{
	return stretch.tile + TileOffsByDiagDir(StretchDir(stretch.side)) * static_cast<int>(i);
}

static bool StretchHas(const Berth &stretch, TileIndex tile)
{
	if (stretch.len == 0 || stretch.tile == INVALID_TILE) return false;
	for (uint i = 0; i < stretch.len; i++) {
		if (StretchTile(stretch, i) == tile) return true;
	}
	return false;
}

static bool StretchesOverlap(const Berth &a, const Berth &b)
{
	for (uint i = 0; i < a.len; i++) {
		if (StretchHas(b, StretchTile(a, i))) return true;
	}
	return false;
}

/** Bumped by every water region change, which can join or split water bodies. */
static uint32_t _water_body_epoch = 0;
static uint32_t _water_bodies_epoch = 0;
/** A water region patch, by the need it was labelled for and its hash, to the label of the body it lies in, filled one body at a time as ships ask. */
static std::unordered_map<uint64_t, uint64_t> _water_bodies;

void InvalidateShipWaterBodies()
{
	_water_body_epoch++;
}

static uint64_t WaterBodyKey(const WaterRegionPatchDesc &patch)
{
	return static_cast<uint64_t>(patch.need) << 32 | CalculateWaterRegionPatchHash(patch);
}

/**
 * The water body of patch @p start: a label shared by every water region patch a ship needing its depth can sail
 * between, 0 off water. Each body is flooded once per water region change. Labels depend on which patch asked first,
 * so only compare them.
 */
static uint64_t WaterBodyOf(const WaterRegionPatchDesc &start)
{
	if (start.label == INVALID_WATER_REGION_PATCH) return 0;
	if (_water_bodies_epoch != _water_body_epoch) {
		_water_bodies.clear();
		_water_bodies_epoch = _water_body_epoch;
	}
	const uint64_t key = WaterBodyKey(start);
	if (const auto found = _water_bodies.find(key); found != _water_bodies.end()) return found->second;
	_water_bodies.emplace(key, key);
	std::vector<WaterRegionPatchDesc> open{start};
	VisitWaterRegionPatchCallback visit = [&](const WaterRegionPatchDesc &patch) {
		if (_water_bodies.try_emplace(WaterBodyKey(patch), key).second) open.push_back(patch);
	};
	while (!open.empty()) {
		const WaterRegionPatchDesc patch = open.back();
		open.pop_back();
		VisitWaterRegionPatchNeighbours(patch, visit);
	}
	return key;
}

bool ShipReachesTile(const Ship *v, TileIndex tile)
{
	/* A ship off the patches counts every tile, as before water bodies. */
	if (GetWaterRegionPatchInfo(v->tile).label == INVALID_WATER_REGION_PATCH) return true;
	const uint8_t need = ShipDepthNeed(v);
	const uint64_t target = WaterBodyOf(GetWaterRegionPatchInfo(tile, need));
	if (target == 0) return false;
	const WaterRegionPatchDesc own = GetWaterRegionPatchInfo(v->tile, need);
	if (own.label != INVALID_WATER_REGION_PATCH) return WaterBodyOf(own) == target;
	return std::ranges::any_of(ShipStartPatches(v, v->tile), [&](const WaterRegionPatchDesc &start) { return WaterBodyOf(start) == target; });
}

bool TilesShareWater(TileIndex a, TileIndex b, uint8_t need)
{
	if (GetWaterRegionPatchInfo(a).label == INVALID_WATER_REGION_PATCH) return true;
	const uint64_t own = WaterBodyOf(GetWaterRegionPatchInfo(a, need));
	return own != 0 && WaterBodyOf(GetWaterRegionPatchInfo(b, need)) == own;
}

/**
 * Whether ships @p u and @p v lie on one body of water, so they can wait for the same berths. Draft is left out, since a
 * loaded ship cannot reach the shallow tile an empty one lies on, yet both sail to the same berth (CanSailToBerth).
 */
static bool ShipsShareWater(const Ship *u, const Ship *v)
{
	return TilesShareWater(u->tile, v->tile, 0) && TilesShareWater(v->tile, u->tile, 0);
}

/** Whether @p tile is flat open water off a piece of @p st that moors ships on its @p side. */
static bool IsPieceWater(const Station *st, TileIndex tile, DiagDirection side)
{
	if (!IsValidTile(tile) || !IsWaterTile(tile) || !IsTileFlat(tile)) return false;
	const TileIndex piece = TileAddByDiagDir(tile, side);
	return IsValidTile(piece) && IsDockTile(piece) && IsDockPiece(piece) && GetStationIndex(piece) == st->index && DockPieceMoorsOn(piece, ReverseDiagDir(side));
}

/**
 * Whether ships of @p st moor on @p tile against the quay or pier on its @p side: piece water that no dock's berth
 * claims. Only the tile straight off a piece's water side moors, so water off a pier's tip or a quay's corner takes none.
 */
static bool IsMooringTile(const Station *st, TileIndex tile, DiagDirection side)
{
	if (!IsPieceWater(st, tile, side)) return false;
	/* A tile beside another station's dock, piece or oil rig is shared water, and ships of both stations claim it. */
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndex beside = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(beside) || !IsTileType(beside, TileType::Station)) continue;
		if (((IsDock(beside) && !IsDockTerminal(beside)) || IsOilRig(beside)) && GetStationIndex(beside) != st->index) return false;
		/* Water between two pieces moors on the lower side only, so it counts as one gap. */
		if (dir < side && IsDock(beside) && IsDockPiece(beside) && GetStationIndex(beside) == st->index &&
				DockPieceMoorsOn(beside, ReverseDiagDir(dir))) {
			return false;
		}
	}
	return ShipBerthOfTile(tile, st) == INVALID_TILE;
}

/** A station's runs of mooring tiles, held or not, valid for one tick and one map #_gap_epoch. */
struct MooringRuns {
	int64_t tick = -1;
	uint32_t epoch = 0;
	std::vector<Berth> runs;
};

/** Bumped by every docking tile change, so a dock or piece built or removed mid tick drops the cached runs. */
static uint32_t _gap_epoch = 0;
static std::vector<MooringRuns> _mooring_runs;

void InvalidateShipBerthGaps()
{
	_gap_epoch++;
}

/** Drops every cached run, as a new or loaded game can repeat a tick and epoch of the last one. */
void ResetShipBerthGaps()
{
	_mooring_runs.clear();
	_gap_epoch = 0;
	_water_bodies.clear();
	_water_bodies_epoch = _water_body_epoch;
}

/**
 * The longest runs of mooring tiles on one side at @p st, each once. Ships near a port ask each tick, so they are
 * cached per station and tick: they read only the map, never the claims.
 */
static const MooringRuns &StationRuns(const Station *st)
{
	const size_t index = st->index.base();
	if (_mooring_runs.size() <= index) _mooring_runs.resize(index + 1);
	MooringRuns &cache = _mooring_runs[index];
	if (cache.tick == _state_ticks.base() && cache.epoch == _gap_epoch) return cache;
	cache.tick = _state_ticks.base();
	cache.epoch = _gap_epoch;
	cache.runs.clear();
	for (TileIndex tile : st->docking_tiles) {
		for (DiagDirection side : EnumRange(DiagDirection::End)) {
			if (!IsMooringTile(st, tile, side)) continue;
			const DiagDirection along = StretchDir(side);
			if (IsMooringTile(st, TileAddByDiagDir(tile, ReverseDiagDir(along)), side)) continue;
			uint len = 0;
			for (TileIndex t = tile; len < UINT8_MAX && IsMooringTile(st, t, side); t = TileAddByDiagDir(t, along)) len++;
			cache.runs.push_back({tile, static_cast<uint8_t>(len), side});
		}
	}
	std::ranges::sort(cache.runs);
	/* A station's docking tiles can list a tile twice. */
	const auto [repeats, end] = std::ranges::unique(cache.runs);
	cache.runs.erase(repeats, end);
	return cache;
}

/** Whether ships of @p st moor on @p tile, on any side when @p side is Invalid. */
static bool IsInRun(const Station *st, TileIndex tile, DiagDirection side)
{
	return std::ranges::any_of(StationRuns(st).runs, [&](const Berth &run) { return (side == DiagDirection::Invalid || run.side == side) && StretchHas(run, tile); });
}

/** The water a hull of @p length tiles covers at @p stretch: the stretch, widened evenly at both ends when it overhangs. */
static Berth HullAt(Berth stretch, uint length)
{
	if (stretch.len == 0 || length <= stretch.len) return stretch;
	const DiagDirection back = ReverseDiagDir(StretchDir(stretch.side));
	for (uint i = 0; i < (length - stretch.len) / 2; i++) {
		const TileIndex before = TileAddByDiagDir(stretch.tile, back);
		if (!IsValidTile(before)) break;
		stretch.tile = before;
	}
	stretch.len = static_cast<uint8_t>(std::min<uint>(length, UINT8_MAX));
	return stretch;
}

static Berth HullOf(const Ship *v)
{
	return HullAt(HeldBerth(v), ShipLengthTiles(v));
}

/** Whether a ship of @p st other than @p ignore holds a stretch over @p tile. */
static bool IsMooringHeld(const Station *st, TileIndex tile, const Ship *ignore)
{
	return std::ranges::any_of(st->berth_ships, [&](VehicleID id) {
		const Ship *u = Ship::Get(id);
		return u != ignore && StretchHas(HullOf(u), tile);
	});
}

/** The free gaps at @p st, leaving out @p ignore's stretch: each a longest run of mooring tiles on one side that no ship holds. */
static std::vector<Berth> FreeGaps(const Station *st, const Ship *ignore)
{
	std::vector<Berth> gaps;
	for (const Berth &run : StationRuns(st).runs) {
		uint start = 0;
		for (uint i = 0; i <= run.len; i++) {
			if (i < run.len && !IsMooringHeld(st, StretchTile(run, i), ignore)) continue;
			if (i > start) gaps.push_back({StretchTile(run, start), static_cast<uint8_t>(i - start), run.side});
			start = i + 1;
		}
	}
	return gaps;
}

static bool MayStopOnFarmTile(const Ship *v, TileIndex tile, const Station *st);

static std::vector<Berth> DeepPartsOf(const Ship *v, const Berth &run);

/**
 * Whether @p v can sail to @p berth of @p st: a stretch with a part on its water deep enough for it, or a dock with a
 * docking tile on its water.
 */
static bool CanSailToBerth(const Ship *v, const Station *st, const Berth &berth)
{
	if (berth.len > 0) return std::ranges::any_of(DeepPartsOf(v, berth), [&](const Berth &part) { return ShipReachesTile(v, part.tile); });
	return std::ranges::any_of(st->docking_tiles, [&](TileIndex tile) {
		return IsDockingTile(tile) && IsShipDestinationTile(tile, st->index) && ShipBerthOfTile(tile, st) == berth.tile && ShipReachesTile(v, tile) && MayStopOnFarmTile(v, tile, st);
	});
}

/** The parts of @p run whose water is deep enough for @p v, split at each tile too shallow. */
static std::vector<Berth> DeepPartsOf(const Ship *v, const Berth &run)
{
	std::vector<Berth> parts;
	uint start = 0;
	for (uint i = 0; i <= run.len; i++) {
		if (i < run.len && ShipMayEnterTile(v, StretchTile(run, i))) continue;
		if (i > start) parts.push_back({StretchTile(run, start), static_cast<uint8_t>(i - start), run.side});
		start = i + 1;
	}
	return parts;
}

/** The longest part of @p run whose water is deep enough for @p v, the first on a tie, with length 0 when none is. */
static Berth DeepestPartOf(const Ship *v, const Berth &run)
{
	Berth best{run.tile, 0, run.side};
	for (const Berth &part : DeepPartsOf(v, run)) {
		if (part.len > best.len) best = part;
	}
	return best;
}

/** Whether every tile of @p stretch is deep enough for @p v. */
static bool StretchDeepEnough(const Ship *v, const Berth &stretch)
{
	for (uint i = 0; i < stretch.len; i++) {
		if (!ShipMayEnterTile(v, StretchTile(stretch, i))) return false;
	}
	return true;
}

/**
 * The tiles @p v takes along a stretch of @p st: its length, or the longest run it can sail to when it is longer than
 * each, so it moors overhanging the run's ends as a dock takes any ship. Runs on other water never count.
 */
static uint StretchLength(const Ship *v, const Station *st)
{
	const uint length = ShipLengthTiles(v);
	uint longest = 0;
	for (const Berth &run : StationRuns(st).runs) {
		const Berth deep = DeepestPartOf(v, run);
		if (deep.len <= longest || !CanSailToBerth(v, st, deep)) continue;
		longest = deep.len;
		if (longest >= length) break;
	}
	return longest == 0 ? length : std::min(length, longest);
}

/** How many times longer a slice of loading takes on a quay or pier with no terminal piece for the cargo, where a mobile crane works it. */
static constexpr int QUAY_MOBILE_CRANE_LOAD_TICKS_FACTOR = 2;

/** The terminal piece kind that handles @p cargo at full speed, as a bit from #DockPiece::Cranes. */
static uint8_t TerminalKindBit(CargoType cargo)
{
	DockPiece kind = DockPiece::Cranes;
	if (IsCargoInClass(cargo, CargoClass::Passengers) || IsCargoInClass(cargo, CargoClass::Mail)) {
		kind = DockPiece::Passengers;
	} else if (IsCargoInClass(cargo, CargoClass::Liquid)) {
		kind = DockPiece::TankFarm;
	} else if (IsCargoInClass(cargo, CargoClass::Bulk)) {
		kind = DockPiece::Silos;
	}
	return static_cast<uint8_t>(1U << (to_underlying(kind) - to_underlying(DockPiece::Cranes)));
}

/** The kind bit of @p st's terminal piece on @p tile that faces @p front, else 0. */
static uint8_t ServingTerminalBit(const Station *st, TileIndex tile, DiagDirection front)
{
	if (!IsValidTile(tile) || !IsDockTerminalTile(tile) || GetStationIndex(tile) != st->index || GetDockTerminalFront(tile) != front) return 0;
	return static_cast<uint8_t>(1U << (to_underlying(GetDockTerminalKind(tile)) - to_underlying(DockPiece::Cranes)));
}

/**
 * The kind bits of the terminal pieces serving water @p tile, moored against @p st's piece on its @p side: the piece
 * right behind that quay tile, or for a pier, a piece facing either end of the pier, where the pier meets the land.
 */
static uint8_t ServingTerminalBits(const Station *st, TileIndex tile, DiagDirection side)
{
	const TileIndex piece = TileAddByDiagDir(tile, side);
	if (!IsValidTile(piece) || !IsDockPieceTile(piece) || GetStationIndex(piece) != st->index) return 0;
	if (!IsPierPiece(piece)) {
		if (!DockPieceMoorsOn(piece, ReverseDiagDir(side))) return 0;
		return ServingTerminalBit(st, TileAddByDiagDir(piece, side), ReverseDiagDir(side));
	}
	const Axis axis = GetDockPieceAxis(piece);
	auto is_pier = [&](TileIndex t) {
		return IsValidTile(t) && IsDockPieceTile(t) && GetStationIndex(t) == st->index && IsPierPiece(t) && GetDockPieceAxis(t) == axis;
	};
	uint8_t bits = 0;
	for (const DiagDirection out : {AxisToDiagDir(axis), ReverseDiagDir(AxisToDiagDir(axis))}) {
		TileIndex end = piece;
		while (is_pier(TileAddByDiagDir(end, out))) end = TileAddByDiagDir(end, out);
		bits |= ServingTerminalBit(st, TileAddByDiagDir(end, out), ReverseDiagDir(out));
	}
	return bits;
}

/** The kind bits of the terminal pieces every cargo @p v carries needs to load at full speed. */
static uint8_t NeededTerminalBits(const Vehicle *v)
{
	uint8_t needed = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0) needed |= TerminalKindBit(u->cargo_type);
	}
	return needed;
}

/** The kind bits of the terminal pieces serving any tile of @p stretch at @p st. */
static uint8_t StretchTerminalBits(const Station *st, const Berth &stretch)
{
	uint8_t bits = 0;
	for (uint i = 0; i < stretch.len; i++) bits |= ServingTerminalBits(st, StretchTile(stretch, i), stretch.side);
	return bits;
}

/**
 * The stretches of @p gaps that fit @p v: each gap's two ends, and the two ends of each run of places where terminal
 * pieces serve all its cargo, so the rest of the gap stays as whole as it can. Those at full speed first, then nearest
 * to @p v, ties to the lower tile and side.
 */
static std::vector<Berth> StretchesFor(Ship *v, const Station *st, const std::vector<Berth> &gaps)
{
	const uint len = StretchLength(v, st);
	const uint length = ShipLengthTiles(v);
	const uint8_t needed = NeededTerminalBits(v);
	std::vector<std::tuple<bool, uint, Berth>> by_distance;
	const auto add = [&](TileIndex first, DiagDirection side, bool full_speed) {
		const Berth stretch{first, static_cast<uint8_t>(len), side};
		if (!StretchDeepEnough(v, stretch)) return;
		/* An overhanging hull must not lie over a ship moored beyond the run's ends. */
		const Berth hull = HullAt(stretch, length);
		for (uint i = 0; i < hull.len; i++) {
			if (!StretchHas(stretch, StretchTile(hull, i)) && IsMooringHeld(st, StretchTile(hull, i), v)) return;
		}
		const uint distance = DistanceManhattan(v->tile, first) + DistanceManhattan(v->tile, StretchTile(stretch, len - 1));
		by_distance.emplace_back(!full_speed, distance, stretch);
	};
	std::vector<bool> full_speed;
	for (const Berth &gap : gaps) {
		if (gap.len < len) continue;
		const uint places = gap.len - len + 1;
		full_speed.assign(places, false);
		for (uint i = 0; i < places; i++) {
			const Berth stretch{StretchTile(gap, i), static_cast<uint8_t>(len), gap.side};
			full_speed[i] = (needed & ~StretchTerminalBits(st, stretch)) == 0;
		}
		for (uint i = 0; i < places; i++) {
			const bool run_end = full_speed[i] && (i == 0 || i + 1 == places || !full_speed[i - 1] || !full_speed[i + 1]);
			if (run_end || i == 0 || i + 1 == places) add(StretchTile(gap, i), gap.side, full_speed[i]);
		}
	}
	std::ranges::sort(by_distance);
	std::vector<Berth> stretches;
	for (const auto &[slow, distance, stretch] : by_distance) stretches.push_back(stretch);
	return stretches;
}

/**
 * The berth key of docking tile @p tile at @p st: the water part of the dock it serves, or the station's tile for a
 * neutral station such as an oil rig, which is one berth. A tile beside several docks serves the one it lies in front
 * of, else the lowest, so two ships never share a tile.
 */
TileIndex ShipBerthOfTile(TileIndex tile, const Station *st)
{
	if (st->industry != nullptr) return st->xy;
	TileIndex best = INVALID_TILE;
	bool best_front = false;
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		const TileIndex dock = tile + TileOffsByDiagDir(d);
		if (!IsValidTile(dock) || !IsDockTile(dock) || GetStationIndex(dock) != st->index || !IsDockWaterPart(dock)) continue;
		const Axis dock_axis = static_cast<Axis>(GetStationGfx(dock) - GFX_DOCK_BASE_WATER_PART);
		const bool front = DiagDirToAxis(d) == dock_axis;
		if (best == INVALID_TILE || (front && !best_front) || (front == best_front && dock < best)) {
			best = dock;
			best_front = front;
		}
	}
	return best;
}

/** The berth keys of @p st, each once. */
static std::vector<TileIndex> &StationBerths(const Station *st)
{
	/* Ships run on the main thread, so the list reuses its storage between calls. */
	static std::vector<TileIndex> berths;
	berths.clear();
	for (TileIndex tile : st->docking_tiles) {
		if (!IsDockingTile(tile) || !IsShipDestinationTile(tile, st->index)) continue;
		const TileIndex berth = ShipBerthOfTile(tile, st);
		if (berth != INVALID_TILE && std::ranges::find(berths, berth) == berths.end()) berths.push_back(berth);
	}
	return berths;
}

/**
 * Whether @p berth is still a dock or stretch of @p st. With @p full a dock also needs a docking tile that serves it: a
 * dock built facing it across its only docking tile can win that tile. A @p moored ship keeps its stretch while the
 * pieces stand, though a dock built beside since makes it shared water.
 */
static bool IsBerthOf(const Station *st, const Berth &held, bool full, bool moored)
{
	if (held.len > 0) {
		for (uint i = 0; i < held.len; i++) {
			const TileIndex tile = StretchTile(held, i);
			if (moored ? !IsPieceWater(st, tile, held.side) : !IsInRun(st, tile, held.side)) return false;
		}
		return true;
	}
	const TileIndex berth = held.tile;
	if (st->industry != nullptr) return berth == st->xy;
	if (!IsValidTile(berth) || !IsDockTile(berth) || GetStationIndex(berth) != st->index || !IsDockWaterPart(berth)) return false;
	if (!full) return true;
	for (DiagDirection d : EnumRange(DiagDirection::End)) {
		const TileIndex tile = berth + TileOffsByDiagDir(d);
		if (IsValidTile(tile) && IsDockingTile(tile) && IsShipDestinationTile(tile, st->index) && ShipBerthOfTile(tile, st) == berth) return true;
	}
	return false;
}

/** Whether this tick is @p v's turn to look for a berth, from saved state only, so every client agrees. */
static bool IsBerthLookTick(const Ship *v)
{
	return (_state_ticks.base() + v->index.base()) % BERTH_LOOK_TICKS == 0;
}

/**
 * Whether @p tile lies within @p range Manhattan tiles of a docking tile of @p st on @p v's water. Station::IsWithinRangeOfDockingTile
 * also cuts by distance from the station sign, which misses docks far from the sign, so this agrees with ShipStopCap.
 */
static bool IsNearDocks(const Ship *v, const Station *st, TileIndex tile, uint range)
{
	const TileArea &area = st->docking_station;
	if (area.tile == INVALID_TILE) return false;
	const auto gap = [](uint pos, uint start, uint size) { return pos < start ? start - pos : (pos >= start + size ? pos - (start + size - 1) : 0); };
	if (gap(TileX(tile), TileX(area.tile), area.w) + gap(TileY(tile), TileY(area.tile), area.h) > range) return false;
	return std::ranges::any_of(st->docking_tiles, [&](TileIndex dock_tile) { return DistanceManhattan(dock_tile, tile) <= range && ShipReachesTile(v, dock_tile); });
}

static bool IsBerthHeld(const Station *st, TileIndex berth)
{
	return std::ranges::any_of(st->berth_ships, [&](VehicleID id) { return Ship::Get(id)->berth_tile == berth; });
}

/**
 * Ships on @p v's water waiting at @p st ahead of it, or all of them when @p v does not wait there. First come, then
 * lowest index. Given @p berths, only ships that can sail to one of them count, and counting stops at their number.
 */
static uint WaitersAhead(const Ship *v, const Station *st, const std::vector<TileIndex> *berths = nullptr)
{
	const bool waits_here = v->berth_station == st->index && v->berth_tile == INVALID_TILE;
	uint ahead = 0;
	for (VehicleID id : st->berth_ships) {
		Ship *u = Ship::Get(id);
		if (u == v || u->berth_tile != INVALID_TILE || !ShipsShareWater(u, v)) continue;
		if (waits_here && (u->berth_wait > v->berth_wait || (u->berth_wait == v->berth_wait && u->index > v->index))) continue;
		if (berths != nullptr && std::ranges::none_of(*berths, [&](TileIndex berth) { return CanSailToBerth(u, st, {berth}); })) continue;
		ahead++;
		if (berths != nullptr && ahead >= berths->size()) break;
	}
	return ahead;
}

static void DirtyShipStatus(const Ship *v)
{
	SetWindowWidgetDirty(WindowClass::VehicleView, v->index, WID_VV_START_STOP);
}

/** Whether @p v is a fish farm's workboat, the one ship of no company (peeps/peep_workboat.cpp). */
static bool IsFarmWorkboat(const Ship *v)
{
	return v->IsCompanyVan() && v->owner == OWNER_NONE;
}

/** The station @p v stops at for its current order, or Invalid while it only passes one or goes elsewhere. */
static StationID BerthOrderStation(const Ship *v)
{
	/* A workboat moors on its own tile, never on the farm's one berth, so company ships load without waiting. */
	if (IsFarmWorkboat(v)) return StationID::Invalid();
	switch (v->current_order.GetType()) {
		case OT_GOTO_STATION:
			if (v->current_order.GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION) return StationID::Invalid();
			return v->current_order.GetDestination().ToStationID();
		case OT_LOADING:
			return v->last_station_visited;
		default:
			return StationID::Invalid();
	}
}

/** Clears what @p v holds at its station, leaving the station's list of ships to the caller. */
static void ClearShipBerth(Ship *v)
{
	v->berth_station = StationID::Invalid();
	SetBerth(v, {});
	v->berth_wait = {};
	v->flags.Reset(VehicleShipFlag::Anchored);
}

void ShipDropBerth(Ship *v)
{
	if (v->berth_station == StationID::Invalid()) return;
	if (v->berth_tile == INVALID_TILE) {
		Debug(misc, 3, "[berth] leave ship {} station {} tick {} order {}", v->index, v->berth_station, _state_ticks.base(), static_cast<int>(v->current_order.GetType()));
	} else {
		Debug(misc, 3, "[berth] free ship {} station {} tick {} tile {}_{} len {}", v->index, v->berth_station, _state_ticks.base(), TileX(v->berth_tile), TileY(v->berth_tile), v->berth_len);
	}
	Station *st = Station::GetIfValid(v->berth_station);
	if (st != nullptr) std::erase(st->berth_ships, v->index);
	ClearShipBerth(v);
	DirtyShipStatus(v);
}

Ship::~Ship()
{
	if (!CleaningPool()) ShipDropBerth(this);
	this->PreDestructor();
}

/** Puts @p v at the back of the line at @p st. @return Whether it joined just now. */
static bool JoinBerthWait(Ship *v, Station *st)
{
	if (v->berth_station == st->index) return false;
	ShipDropBerth(v);
	v->berth_station = st->index;
	SetBerth(v, {});
	v->berth_wait = _state_ticks;
	st->berth_ships.push_back(v->index);
	DirtyShipStatus(v);
	Debug(misc, 3, "[berth] wait ship {} station {} tick {} shiplen {}", v->index, st->index, _state_ticks.base(), ShipLengthTiles(v));
	return true;
}

/** Whether ship @p u can sail to one of @p stretches of @p st. */
static bool CanSailToAny(const Ship *u, const Station *st, const std::vector<Berth> &stretches)
{
	return std::ranges::any_of(stretches, [&](const Berth &stretch) { return CanSailToBerth(u, st, stretch); });
}

static void ClaimBerth(Ship *v, const Station *st, const Berth &berth)
{
	SetBerth(v, berth);
	v->flags.Reset(VehicleShipFlag::Anchored);
	v->cached_path.clear();
	DirtyShipStatus(v);
	Debug(misc, 3, "[berth] claim ship {} station {} tick {} joined {} berth {},{} len {} side {} shiplen {}", v->index, st->index, _state_ticks.base(), v->berth_wait.base(),
			TileX(berth.tile), TileY(berth.tile), berth.len, to_underlying(berth.side), ShipLengthTiles(v));
}

/** Whether @p u waits ahead of @p v: it came first, or with it and has the lower index. */
static bool WaitsAhead(const Ship *u, const Ship *v)
{
	if (u == v || u->berth_tile != INVALID_TILE) return false;
	if (v->berth_station != u->berth_station || v->berth_tile != INVALID_TILE) return true;
	return u->berth_wait < v->berth_wait || (u->berth_wait == v->berth_wait && u->index < v->index);
}

/**
 * Gives waiting ship @p v the nearest free stretch of @p st that fits it and that it can sail to, once no ship ahead of
 * it in line can take one. A long ship waits while short ones behind it take shorter gaps.
 */
static bool TryClaimStretch(Ship *v, Station *st)
{
	const std::vector<Berth> gaps = FreeGaps(st, nullptr);
	const std::vector<Berth> stretches = StretchesFor(v, st, gaps);
	if (stretches.empty()) return false;
	for (VehicleID id : st->berth_ships) {
		Ship *u = Ship::Get(id);
		if (WaitsAhead(u, v) && ShipsShareWater(u, v) && CanSailToAny(u, st, StretchesFor(u, st, gaps))) return false;
	}
	for (const Berth &stretch : stretches) {
		if (!CanSailToBerth(v, st, stretch)) continue;
		ClaimBerth(v, st, stretch);
		return true;
	}
	return false;
}

/**
 * Gives waiting ship @p v the nearest free berth of @p st it can sail to, if fewer ships that can sail to those
 * berths wait ahead of it than there are of them. The ship then sails for its berth's tiles.
 * @param only The berth of the docking tile it stands on: it takes that one when first in line, with no search.
 * @param search Whether it may weigh every free berth, on its look tick or as it joins.
 */
static bool TryClaimDock(Ship *v, Station *st, TileIndex only, bool search)
{
	std::vector<std::pair<uint, TileIndex>> by_distance;
	for (TileIndex berth : StationBerths(st)) {
		if (IsBerthHeld(st, berth) || (only != INVALID_TILE && berth != only)) continue;
		by_distance.emplace_back(DistanceManhattan(v->tile, berth), berth);
	}
	if (by_distance.empty()) return false;
	const uint ahead_any = WaitersAhead(v, st);
	std::vector<TileIndex> reachable;
	if (only != INVALID_TILE) {
		reachable.push_back(only);
		if (ahead_any > 0 && WaitersAhead(v, st, &reachable) > 0) return false;
	} else {
		if (!search) return false;
		std::ranges::sort(by_distance);
		/* A berth on water the ship cannot reach, such as a lake dock of a sea port, will hold it lost for good. */
		for (const auto &[distance, berth] : by_distance) {
			if (CanSailToBerth(v, st, {berth})) reachable.push_back(berth);
			if (reachable.size() > ahead_any) break;
		}
		if (reachable.empty()) return false;
		/* Only waiters ahead that can sail to these berths hold this ship back. */
		if (reachable.size() <= ahead_any && WaitersAhead(v, st, &reachable) >= reachable.size()) return false;
	}
	ClaimBerth(v, st, {reachable.front()});
	return true;
}

/** Gives waiting ship @p v a dock berth as TryClaimDock does, else a quay or pier stretch when it can search. */
static bool TryClaimBerth(Ship *v, Station *st, TileIndex only, bool search)
{
	if (TryClaimDock(v, st, only, search)) return true;
	return only == INVALID_TILE && search && TryClaimStretch(v, st);
}

/**
 * Whether @p st has a dock, a run or a held stretch on @p v's water, so @p v waits its turn. Without one it moors on
 * any docking tile it reaches, as before berths, even when the station's quays lie on a basin it cannot reach.
 */
static bool StationHasBerths(const Ship *v, const Station *st)
{
	if (!st->facilities.Test(StationFacility::Dock)) return false;
	if (std::ranges::any_of(StationRuns(st).runs, [&](const Berth &run) { return CanSailToBerth(v, st, run); })) return true;
	const bool dock_reached = std::ranges::any_of(st->docking_tiles, [&](TileIndex tile) {
		return IsDockingTile(tile) && IsShipDestinationTile(tile, st->index) && ShipBerthOfTile(tile, st) != INVALID_TILE && ShipReachesTile(v, tile) && MayStopOnFarmTile(v, tile, st);
	});
	if (dock_reached) return true;
	/* A ship moored on water that a rival dock later made shared keeps it until it leaves. */
	return std::ranges::any_of(st->berth_ships, [&](VehicleID id) {
		const Ship *u = Ship::Get(id);
		return u->berth_tile != INVALID_TILE && u->berth_len > 0 && ShipReachesTile(v, u->berth_tile);
	});
}

/** A tile a waiting ship can drop anchor on: open water clear of docks, depots, locks and other anchored ships. */
static bool MayAnchorOn(const Ship *v, TileIndex tile)
{
	if (!IsWaterTile(tile) || IsDockingTile(tile)) return false;
	/* Nor so near a berth that its hull at anchor lies over the ships moored there. */
	const int reach = (ShipLengthTiles(v) + 1) / 2;
	for (int dx = -reach; dx <= reach; dx++) {
		for (int dy = -reach; dy <= reach; dy++) {
			const TileIndex beside = TileAddWrap(tile, dx, dy);
			if (beside != INVALID_TILE && IsDockingTile(beside)) return false;
		}
	}
	return !HasVehicleOnTile<VehicleType::Ship>(tile, [&](const Ship *u) { return u != v && u->flags.Test(VehicleShipFlag::Anchored); });
}

static void DropAnchor(Ship *v)
{
	v->flags.Set(VehicleShipFlag::Anchored);
	v->cur_speed = 0;
	v->subspeed = 0;
	v->progress = 0;
	DirtyShipStatus(v);
}

/** The fish farm station @p st serves, or nullptr for any other station. */
static const Industry *FarmOf(const Station *st)
{
	if (st->industry == nullptr || !IsPeepFishFarmType(st->industry->type)) return nullptr;
	return st->industry;
}

/**
 * Whether @p tile lies beside a piece of fish farm @p farm with station @p st: with @p in_water its pens or dock,
 * else its shore base.
 */
static bool IsBesideFarm(const Station *st, const Industry *farm, TileIndex tile, bool in_water)
{
	for (DiagDirection dir : EnumRange(DiagDirection::End)) {
		const TileIndex beside = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(beside)) continue;
		if (IsTileType(beside, TileType::Station) && GetStationIndex(beside) == st->index && in_water) return true;
		if (IsTileType(beside, TileType::Industry) && GetIndustryIndex(beside) == farm->index && IsTileOnWater(beside) == in_water) return true;
	}
	return false;
}

/** Whether a ship other than a fish farm's workboat lies loading on @p tile. */
static bool HasShipMooredOn(TileIndex tile)
{
	return HasVehicleOnTile<VehicleType::Ship>(tile, [](const Ship *u) { return !IsFarmWorkboat(u) && u->current_order.IsType(OT_LOADING); });
}

/**
 * The docking tile at the pens of fish farm @p farm with station @p st that its workboat moors on, or INVALID_TILE.
 * Of those beside the pens or dock on the water of the farm's @p landing, it is the nearest the station's sign,
 * lowest index on a tie. With @p free_only it passes over one a moored ship holds, unless all are held. A tile walled
 * in by the farm's pieces lies on other water.
 */
TileIndex WorkboatMooringTile(const Station *st, const Industry *farm, TileIndex landing, bool free_only)
{
	if (landing == INVALID_TILE) return INVALID_TILE;
	std::vector<std::pair<uint, TileIndex>> moorings;
	const uint8_t need = ShipEngineDepthNeed(PeepWorkboatEngine());
	for (const TileIndex tile : st->docking_station) {
		if (tile == landing || !IsDockingTile(tile) || !IsShipDestinationTile(tile, st->index)) continue;
		if (!IsBesideFarm(st, farm, tile, true) || !TilesShareWater(landing, tile, need)) continue;
		moorings.emplace_back(DistanceManhattan(tile, st->xy), tile);
	}
	if (moorings.empty()) return INVALID_TILE;
	std::ranges::sort(moorings);
	if (!free_only) return moorings.front().second;
	const auto free = std::ranges::find_if(moorings, [](const auto &mooring) { return !HasShipMooredOn(mooring.second); });
	return free == moorings.end() ? moorings.front().second : free->second;
}

/**
 * Whether @p v can stop on docking tile @p tile of @p st as far as a fish farm's workboat goes: the workboat only on
 * its mooring at the pens, any other ship not on the farm's landing while the farm runs a workboat. The cheap
 * neighbour checks come first, since a ship tests each tile near the docks every tick.
 */
static bool MayStopOnFarmTile(const Ship *v, TileIndex tile, const Station *st)
{
	const Industry *farm = FarmOf(st);
	if (farm == nullptr) return true;
	if (IsFarmWorkboat(v)) {
		if (!IsBesideFarm(st, farm, tile, true)) return false;
		return tile == WorkboatMooringTile(st, farm, PeepFishFarmLandingTile(farm), true);
	}
	if (!IsBesideFarm(st, farm, tile, false)) return true;
	const PeepWorkboat *boat = GetPeepWorkboat(farm->index);
	if (boat == nullptr || boat->vehicle == VehicleID::Invalid()) return true;
	return tile != PeepFishFarmLandingTile(farm);
}

/**
 * Whether @p v can moor at @p tile of @p st on some voyage: a berth or mooring run tile, or any docking tile at a
 * station with neither. Whether it reaches the tile and who holds it are left out, so its load cap can ask at any draft.
 */
bool IsShipBerthTile(const Ship *v, TileIndex tile, const Station *st)
{
	if (!IsShipDestinationTile(tile, st->index) || !MayStopOnFarmTile(v, tile, st)) return false;
	if (IsFarmWorkboat(v)) return true;
	if (ShipBerthOfTile(tile, st) != INVALID_TILE || IsInRun(st, tile, DiagDirection::Invalid)) return true;
	if (!StationRuns(st).runs.empty()) return false;
	return std::ranges::none_of(st->docking_tiles, [&](TileIndex dock) { return ShipBerthOfTile(dock, st) != INVALID_TILE; });
}

bool IsShipStopTile(const Ship *v, TileIndex tile, const Station *st, bool free_only)
{
	if (!IsShipDestinationTile(tile, st->index)) return false;
	if (!MayStopOnFarmTile(v, tile, st)) return false;
	if (IsFarmWorkboat(v)) return true;
	if (v->berth_station == st->index && v->berth_tile != INVALID_TILE) {
		if (v->berth_len > 0) return StretchHas(HeldBerth(v), tile);
		return ShipBerthOfTile(tile, st) == v->berth_tile;
	}
	if (!ShipReachesTile(v, tile)) return false;
	const TileIndex berth = ShipBerthOfTile(tile, st);
	if (berth != INVALID_TILE) return !free_only || !IsBerthHeld(st, berth);
	if (IsInRun(st, tile, DiagDirection::Invalid)) return !free_only || !IsMooringHeld(st, tile, nullptr);
	/* A station with nothing to claim on this ship's water takes it on any docking tile there, as before berths. */
	return !StationHasBerths(v, st);
}

bool ShipWouldAnchor(Ship *v, const Station *st)
{
	if (BerthOrderStation(v) != st->index || v->current_order.IsType(OT_LOADING)) return false;
	if (v->berth_station == st->index && v->berth_tile != INVALID_TILE) return false;
	if (!StationHasBerths(v, st)) return false;
	/* Only berths and gaps on this ship's water count. */
	std::vector<TileIndex> free_berths;
	std::ranges::copy_if(StationBerths(st), std::back_inserter(free_berths), [&](TileIndex berth) { return !IsBerthHeld(st, berth) && CanSailToBerth(v, st, {berth}); });
	const uint len = StretchLength(v, st);
	uint free_stretches = 0;
	for (const Berth &gap : FreeGaps(st, nullptr)) {
		for (const Berth &part : DeepPartsOf(v, gap)) {
			if (ShipReachesTile(v, part.tile)) free_stretches += part.len / len;
		}
	}
	if (WaitersAhead(v, st) < free_berths.size() + free_stretches) return false;
	if (free_stretches > 0) return true;
	/* Waiters on another water hold back none of these berths. */
	return free_berths.empty() || WaitersAhead(v, st, &free_berths) >= free_berths.size();
}

/**
 * Ship @p v reached docking tile @p tile of its destination @p st: whether it moors here. One with no berth claims the
 * tile's own if it is first in line, else sails on, to the berth it got or to anchor clear of the docks.
 */
bool ShipMayMoor(Ship *v, Station *st, TileIndex tile)
{
	if (!IsShipDestinationTile(tile, st->index)) return false;
	if (!MayStopOnFarmTile(v, tile, st)) return false;
	if (IsFarmWorkboat(v)) return true;
	if (v->berth_station != st->index || v->berth_tile == INVALID_TILE) {
		if (!StationHasBerths(v, st)) return true;
		const bool joined = JoinBerthWait(v, st);
		const TileIndex own = ShipBerthOfTile(tile, st);
		if (own == INVALID_TILE) {
			/* On a quay or pier's water: it takes a stretch and glides there (ShipGlidesToMoor). */
			TryClaimBerth(v, st, INVALID_TILE, joined || IsBerthLookTick(v));
			return false;
		}
		if (!TryClaimBerth(v, st, own, false)) return false;
	}
	if (v->berth_len > 0 || ShipBerthOfTile(tile, st) != v->berth_tile) return false;
	/* A holder's berth_wait counts from mooring, for ShipYieldsBerth. */
	v->berth_wait = _state_ticks;
	return true;
}

/**
 * Ship @p v is about to enter @p tile. Inside the anchorage of the station it stops at, it claims a free berth or
 * joins the wait. It drops anchor on its own tile once that tile is clear, and at the latest before it comes within
 * 3 tiles of a docking tile.
 * @return Whether it stays where it is.
 */
bool ShipAnchorsBefore(Ship *v, TileIndex tile)
{
	const StationID station = BerthOrderStation(v);
	if (station == StationID::Invalid() || !v->current_order.IsType(OT_GOTO_STATION)) return false;
	if (v->berth_station == station && v->berth_tile != INVALID_TILE) return false;
	Station *st = Station::GetIfValid(station);
	if (st == nullptr || !IsNearDocks(v, st, tile, SHIP_ANCHOR_RANGE) || !StationHasBerths(v, st)) return false;
	const bool search = JoinBerthWait(v, st) || IsBerthLookTick(v);
	if (TryClaimBerth(v, st, INVALID_TILE, search)) return false;
	/* Its next look claims the free berth, so it sails on instead of stopping dead. */
	if (!search && !ShipWouldAnchor(v, st)) return false;
	/* Never on a dock's water, where a moored ship lies. */
	if (IsDockingTile(v->tile)) return false;
	if (!MayAnchorOn(v, v->tile) && !IsNearDocks(v, st, tile, SHIP_NO_AVOID_RANGE)) return false;
	DropAnchor(v);
	return true;
}

/** An anchored ship weighs anchor once its turn for a berth comes. @return Whether it stays at anchor. */
bool ShipStaysAtAnchor(Ship *v)
{
	if (!v->flags.Test(VehicleShipFlag::Anchored)) return false;
	if (IsBerthLookTick(v) && TryClaimBerth(v, Station::Get(v->berth_station), INVALID_TILE, true)) return false;
	/* A dock or piece built beside it since: it sails on and anchors again clear of the docks (ShipAnchorsBefore). */
	if (IsDockingTile(v->tile)) {
		Debug(misc, 3, "[berth] weigh ship {} station {} tick {} tile {}_{}", v->index, v->berth_station, _state_ticks.base(), TileX(v->tile), TileY(v->tile));
		v->flags.Reset(VehicleShipFlag::Anchored);
		DirtyShipStatus(v);
		return false;
	}
	v->cur_speed = 0;
	return true;
}

/**
 * Whether moored ship @p v leaves after it holds its berth #BERTH_YIELD_DAYS while a ship waits that can sail to it
 * and to no free berth. A ship waiting for a full load can wait for the very cargo a ship in line brings, so it keeps
 * its order and joins the back of the wait.
 */
static bool ShipYieldsBerth(Ship *v, const Station *st)
{
	const int64_t held = (_state_ticks - v->berth_wait).base();
	if (held < BERTH_YIELD_DAYS * DAY_TICKS * DayLengthFactor()) return false;
	std::vector<TileIndex> free_berths;
	std::ranges::copy_if(StationBerths(st), std::back_inserter(free_berths), [&](TileIndex berth) { return !IsBerthHeld(st, berth); });
	const std::vector<Berth> gaps = FreeGaps(st, nullptr);
	const Berth own = HeldBerth(v);
	const std::vector<Berth> gaps_without = own.len > 0 ? FreeGaps(st, v) : std::vector<Berth>{};
	/* Only for a ship that can sail to this berth and to no free one, as a lake ship never takes a sea dock. A stretch
	 * yields to a ship that fits once it leaves. */
	const bool someone_waits = std::ranges::any_of(st->berth_ships, [&](VehicleID id) {
		Ship *u = Ship::Get(id);
		if (u->berth_tile != INVALID_TILE) return false;
		if (std::ranges::any_of(free_berths, [&](TileIndex berth) { return CanSailToBerth(u, st, {berth}); })) return false;
		if (CanSailToAny(u, st, StretchesFor(u, st, gaps))) return false;
		if (own.len == 0) return CanSailToBerth(u, st, own);
		std::vector<Berth> freed = StretchesFor(u, st, gaps_without);
		std::erase_if(freed, [&](const Berth &stretch) { return !StretchesOverlap(stretch, own); });
		return CanSailToAny(u, st, freed);
	});
	if (!someone_waits) return false;
	Debug(misc, 3, "[berth] yield ship {} station {} tick {}", v->index, st->index, _state_ticks.base());
	v->LeaveStation();
	return true;
}

/**
 * Keeps @p v's berth state true to its orders, each tick before it moves. It holds a berth from its claim until it
 * leaves the station, and a stopped ship gives up all but the berth it is moored at.
 */
void ShipCheckBerth(Ship *v)
{
	const bool stopped = v->vehstatus.Test(VehState::Stopped);
	const bool loading = v->current_order.IsType(OT_LOADING);
	if (v->berth_station != StationID::Invalid()) {
		Station *st = Station::GetIfValid(v->berth_station);
		bool keep = st != nullptr && BerthOrderStation(v) == v->berth_station && (!stopped || loading);
		if (keep && v->berth_tile != INVALID_TILE) {
			const bool look = IsBerthLookTick(v);
			keep = IsBerthOf(st, HeldBerth(v), look, loading);
			/* A lock or canal removed on its way cuts it off, and it waits again for a berth it can reach. */
			if (keep && look && !loading) keep = CanSailToBerth(v, st, HeldBerth(v));
			if (keep && loading && look) {
				keep = !ShipYieldsBerth(v, st);
				/* A dock built since can own its tile now, and a ship claiming that one will moor on top of it. */
				const TileIndex own = IsDockingTile(v->tile) ? ShipBerthOfTile(v->tile, st) : INVALID_TILE;
				if (keep && own != INVALID_TILE && own != v->berth_tile && !IsBerthHeld(st, own)) SetBerth(v, {own});
			}
		} else if (keep && IsBerthLookTick(v)) {
			keep = StationHasBerths(v, st);
			/* A waiting ship that sailed back out of the anchorage, round a pier say, still takes its turn. */
			if (keep && !stopped && !v->flags.Test(VehicleShipFlag::Anchored) && !TryClaimBerth(v, st, INVALID_TILE, true) &&
					v->current_order.IsType(OT_GOTO_STATION) && IsNearDocks(v, st, v->tile, SHIP_ANCHOR_RANGE) && MayAnchorOn(v, v->tile)) {
				/* It sailed on for a free berth that its look found out of reach. */
				DropAnchor(v);
			}
		}
		if (!keep) ShipDropBerth(v);
	}
	/* A ship that just yielded its berth no longer loads, and must not take it back. */
	if (!v->current_order.IsType(OT_LOADING) || stopped || v->berth_tile != INVALID_TILE) return;

	/* Moored with no berth, after its dock went or from a save before berths: it takes its tile's berth or leaves. */
	Station *st = Station::GetIfValid(v->last_station_visited);
	if (st == nullptr || !st->facilities.Test(StationFacility::Dock)) return;
	if (!IsDockingTile(v->tile) || !IsShipDestinationTile(v->tile, st->index)) return;
	/* At a station with nothing to claim it loads as before berths, or it would come back and leave again. */
	if (!StationHasBerths(v, st)) return;
	const TileIndex berth = ShipBerthOfTile(v->tile, st);
	if (berth != INVALID_TILE && !IsBerthHeld(st, berth)) {
		ShipDropBerth(v);
		JoinBerthWait(v, st);
		SetBerth(v, {berth});
		return;
	}
	v->LeaveStation();
}

void ForgetShipBerths(Station *st)
{
	InvalidateShipBerthGaps();
	for (VehicleID id : st->berth_ships) {
		Ship *v = Ship::Get(id);
		ClearShipBerth(v);
		DirtyShipStatus(v);
	}
	st->berth_ships.clear();
}

/** Rebuilds each station's #Station::berth_ships from the saved ship fields. */
void AfterLoadShipBerths()
{
	ResetShipBerthGaps();
	for (Station *st : Station::Iterate()) st->berth_ships.clear();
	for (Ship *v : Ship::Iterate()) {
		Station *st = Station::GetIfValid(v->berth_station);
		if (st == nullptr) {
			ClearShipBerth(v);
			continue;
		}
		st->berth_ships.push_back(v->index);
	}
}

/** Whether the row from @p from along @p axis to the tile under pixel @p to_px is open water deep enough for @p v, with no bank, lock or depot. */
static bool OpenWaterAlong(const Ship *v, TileIndex from, Axis axis, int to_px)
{
	const int from_at = static_cast<int>(axis == Axis::X ? TileX(from) : TileY(from));
	const int to_at = to_px / static_cast<int>(TILE_SIZE);
	const int way = to_at >= from_at ? 1 : -1;
	const TileIndexDiff step = axis == Axis::X ? TileDiffXY(way, 0) : TileDiffXY(0, way);
	TileIndex tile = from;
	for (int at = from_at;; at += way, tile += step) {
		if (!IsWaterTile(tile) || !ShipMayEnterTile(v, tile)) return false;
		if (at == to_at) return true;
	}
}

bool ShipMooringTarget(const Ship *v, Point &target, Axis &along)
{
	if (v->berth_len == 0 || v->berth_tile == INVALID_TILE) return false;
	if (!v->current_order.IsType(OT_GOTO_STATION) || BerthOrderStation(v) != v->berth_station) return false;
	if (v->state == TRACK_BIT_WORMHOLE || v->state == TRACK_BIT_DEPOT) return false;
	const Berth held = HeldBerth(v);
	along = OtherAxis(DiagDirToAxis(held.side));
	const TileIndex last = StretchTile(held, held.len - 1);
	const int lane = TileOffsByDiagDir(held.side) > 0 ? static_cast<int>(TILE_SIZE) - MOOR_GAP : MOOR_GAP - 1;
	if (along == Axis::X) {
		target.x = static_cast<int>((TileX(held.tile) + TileX(last) + 1) * TILE_SIZE / 2);
		target.y = static_cast<int>(TileY(held.tile) * TILE_SIZE) + lane;
	} else {
		target.x = static_cast<int>(TileX(held.tile) * TILE_SIZE) + lane;
		target.y = static_cast<int>((TileY(held.tile) + TileY(last) + 1) * TILE_SIZE / 2);
	}
	/*
	 * A long hull starts its glide a tile out, where it can turn to lie along the quay without swinging over the deck.
	 * It also starts a tile past either end of the stretch, on the outer row or the stretch's own row, since sailing on
	 * from there would cut the corner over the quay.
	 */
	bool tile_out = false;
	if (ShipLengthTiles(v) >= SHIP_SIDEWAYS_TILES) {
		const TileIndex inward = TileAddByDiagDir(v->tile, held.side);
		const TileIndexDiff step = TileOffsByDiagDir(StretchDir(held.side));
		tile_out = (StretchHas(held, inward) || StretchHas(held, inward + step) || StretchHas(held, inward - step) ||
				StretchHas(held, v->tile + step) || StretchHas(held, v->tile - step)) &&
				OpenWaterAlong(v, v->tile, along, along == Axis::X ? target.x : target.y);
	}
	if (!StretchHas(held, v->tile) && !tile_out) return false;
	return true;
}

/**
 * @p ticks for a loading slice of @p front at @p st, doubled for a ship on a quay or pier unless terminal pieces for
 * every cargo it carries serve its stretch. A dock berth and an industry's dock load as they always did. The map is
 * read each slice, so a piece removed under a loading ship slows its next slice.
 */
int QuayLoadTicks(const Vehicle *front, const Station *st, int ticks)
{
	if (front->type != VehicleType::Ship) return ticks;
	const Ship *v = Ship::From(front);
	uint8_t serving = 0;
	if (v->berth_station == st->index && v->berth_tile != INVALID_TILE) {
		if (v->berth_len == 0) return ticks;
		serving = StretchTerminalBits(st, HeldBerth(v));
	} else {
		/* A station with no berths takes ships on any docking tile, so one can load on piece water without a stretch. */
		bool on_piece_water = false;
		for (const DiagDirection side : EnumRange(DiagDirection::End)) {
			if (!IsPieceWater(st, v->tile, side)) continue;
			on_piece_water = true;
			serving |= ServingTerminalBits(st, v->tile, side);
		}
		if (!on_piece_water) return ticks;
	}
	const int factor = (NeededTerminalBits(v) & ~serving) == 0 ? 1 : QUAY_MOBILE_CRANE_LOAD_TICKS_FACTOR;
	Debug(misc, 3, "[berth] slice ship {} station {} tick {} ticks {} factor {}", v->index, st->index, _state_ticks.base(), ticks, factor);
	return ticks * factor;
}
