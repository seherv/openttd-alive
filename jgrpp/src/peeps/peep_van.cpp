/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_van.cpp Company vans driving their stop lists: spawning, halting at stops, the end of the route and the digest (DESIGN.md Drivers and company vans). */

#include "../stdafx.h"
#include "peep_car.h"
#include "peep_van.h"
#include "peep_internal.h"
#include "peep_walker.h"
#include "../company_base.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../engine_base.h"
#include "../engine_override.h"
#include "../house.h"
#include "../infrastructure_func.h"
#include "../motorway.h"
#include "../newgrf.h"
#include "../pathfinder/pathfinder_func.h"
#include "../road_map.h"
#include "../road_light.h"
#include "../roadveh.h"
#include "../station_map.h"
#include "../tile_track_func.h"
#include "../town_map.h"
#include "../tunnelbridge.h"
#include "../tunnelbridge_map.h"
#include "../vehicle_func.h"
#include "../console_func.h"
#include "../date_func.h"
#include "../window_func.h"
#include "../debug.h"
#include "../sl/saveload_common.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <map>
#include <queue>
#include <tuple>
#include <unordered_map>

#include "../safeguards.h"

static const GrfID VEHICLESET_GRFID{"OAI\x04"};
/** The crew van's item ID in vehicleset/src/road_vehicles.pnml. */
static constexpr uint16_t CREW_VAN_LOCAL_ID = 18;
/** Ticks a van drives toward one stop before it gives up, since a van cut off on a road with no junction never meets the pathfinder that would end it. */
static constexpr uint16_t VAN_GIVE_UP_TICKS = PEEP_TICKS_PER_DAY;
static_assert(PEEP_TICKS_PER_DAY <= UINT16_MAX);
/** Seats for drivers in a van. */
static constexpr size_t VAN_SEATS = 8;
/** Drivers bound for one place by arrive-by times this close share vans, as do drivers finishing at one place this close. */
static constexpr ScaledTickCounter VAN_GROUP_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/** A round plans to reach its place this long before the first arrive-by it serves. */
static constexpr ScaledTickCounter VAN_EARLY_TICKS = 30 * PEEP_TICKS_PER_MINUTE;
/** Units a tick of driving counts in a road search, so a tile of fast road keeps its fraction of a tick. */
static constexpr uint VAN_DRIVE_UNITS = 16;
/** Units a vehicle at speed 1, half a km/h, drives a straight tile in (Vehicle::GetAdvanceSpeed and GetAdvanceDistance). */
static constexpr uint VAN_TILE_DRIVE_AT_1 = VAN_DRIVE_UNITS * TILE_SIZE * 192 * 4 / (3 * VEHICLE_ADVANCE_FACTOR);
/** Units a van drives a tile of town street in, at 50 km/h. */
static constexpr uint VAN_STREET_TILE_DRIVE = VAN_TILE_DRIVE_AT_1 / 100;
/** A leg is timed at this percent of its drive at the road's limits, for bends, hills, lights and traffic. */
static constexpr uint VAN_PLAN_DRIVE_PERCENT = 110;
/**
 * Ticks added to each leg for pulling away and slowing to a halt, by road model. Vans pull away slower on the original one. These are the smallest
 * allowances with under 2% of legs driven longer than planned, over 4 peep days each of the standing save and a played one.
 */
static constexpr ScaledTickCounter VAN_LEG_ALLOWANCE_ORIGINAL_TICKS = 270;
static constexpr ScaledTickCounter VAN_LEG_ALLOWANCE_REALISTIC_TICKS = 120;
/** Tiles and ways a leg's road search settles before the leg falls back on the Manhattan distance, enough for a large town's streets both ways. */
static constexpr uint VAN_ROAD_SEARCH_STATES = 32768;
/** Ticks a van halts at each stop. */
static constexpr uint16_t VAN_HALT_TICKS = PEEP_TICKS_PER_MINUTE;
/** The longest walk from home to a pick-up stop. */
static constexpr uint VAN_PICK_UP_WALK_TICKS = PEEP_WALK_TILES * PEEP_WALK_TICKS_PER_TILE;
/** Ticks a van waits past its halt for drivers it called from home or who walk to its stop: the longest walk to a stop plus 10 minutes. */
static constexpr uint16_t VAN_WAIT_TICKS = VAN_PICK_UP_WALK_TICKS + 10 * PEEP_TICKS_PER_MINUTE;
/** A driver who walks to its stop sets off this long before the van is due there. */
static constexpr uint VAN_WALK_SPARE_TICKS = 5 * PEEP_TICKS_PER_MINUTE;
/** A booked driver waiting for its van wakes this long after the van was due, only to check it is still booked. */
static constexpr ScaledTickCounter VAN_RECHECK_TICKS = PEEP_TICKS_PER_DAY;
/** How far from a depot that is no road depot its vans look for a road tile to appear on. */
static constexpr uint VAN_START_SEARCH_TILES = 8;
/** Road and Manhattan tiles back to such a depot a van's start must lead past, so a road piece cut off around the depot is no start. */
static constexpr uint VAN_START_LINK_TILES = 3 * VAN_START_SEARCH_TILES;
/** Tiles before its next stop where a van overtakes nothing. */
static constexpr uint VAN_KEEP_LANE_TILES = 3;
/** A driver's round out is planned this long before it must arrive, once the roster has set its duty and before it would leave on foot. */
static constexpr ScaledTickCounter VAN_PLAN_LEAD_TICKS = 3 * PEEP_TICKS_PER_HOUR;
/** Drivers finishing at one place within this step plan their rounds home together, at its end. */
static constexpr ScaledTickCounter VAN_HOME_STEP_TICKS = 10 * PEEP_TICKS_PER_MINUTE;

/** What van rounds did with their drivers since the game started, for the console. Never game state. */
struct PeepVanRoundStats {
	uint64_t boarded = 0;
	uint64_t dropped = 0;
	uint64_t walked_on = 0; ///< Drivers who walked on after their van gave up or missed them.
	uint64_t no_walk = 0;   ///< Drivers who could not walk where their van was to take them.
	uint64_t failed = 0;    ///< Planned rounds whose van could not be built.
	uint64_t legs = 0;      ///< Legs timed by road.
	uint64_t leg_states = 0;
	uint64_t far_legs = 0;  ///< Legs past the search's states, timed by Manhattan distance.
	uint64_t turns = 0; ///< Vans that turned round on plain road (IsPeepVanStopTurnTile): on a junction, at a stop, or where the road ahead leads nowhere.
	uint64_t plans = 0;     ///< Peep ticks that planned queued driver trips.
	double plan_us = 0;     ///< Wall time those plans took, for the cost check only.
	double plan_max_us = 0; ///< The longest of them.
};
static PeepVanRoundStats _van_round_stats;

/**
 * The road vehicle with ID @p item in the vehicle set that the game drives for peeps, or invalid when the loaded set has none. The set owns the
 * numbers of all stock vehicles to hide them, so under a set from before an item its number is a stock lorry.
 */
EngineID VehicleSetEngine(uint16_t item)
{
	const EngineID id = _engine_mngr.GetID(VehicleType::Road, item, VEHICLESET_GRFID);
	if (id == EngineID::Invalid()) return EngineID::Invalid();
	const Engine *e = Engine::Get(id);
	if (e->GetGRF() == nullptr || e->GetDefaultCargoType() != PeepCargo()) return EngineID::Invalid();
	return id;
}

/** The crew van engine of the vehicle set, or invalid when the set is not loaded, so no van spawns. */
EngineID PeepVanEngine()
{
	return VehicleSetEngine(CREW_VAN_LOCAL_ID);
}

/**
 * Whether a van can halt on @p tile: a plain road tile past a road end, a piece run or a pair's carriageway included, or a drive-through stop with
 * road, never a junction of rail, a bridge, a bay or a junction tile with pieces (DESIGN.md Diagonal roads).
 */
bool IsPeepVanStopTile(TileIndex tile)
{
	if (tile == INVALID_TILE || tile.base() >= Map::Size()) return false;
	/* A road end's half tile holds no track to stand on, so a van only turns there and its pathfinder finds no way to it. */
	if (IsNormalRoadTile(tile)) return HasTileRoadType(tile, RoadTramType::Road) && !IsRoadHalfPieceJunctionTile(tile) && CountBits(GetRoadBits(tile, RoadTramType::Road)) >= 2;
	return IsDriveThroughStopTile(tile) && HasTileRoadType(tile, RoadTramType::Road);
}

/**
 * Whether a van that halted or passed its stop on @p tile, or turns on a junction there, can turn round there: plain two-way road of 2 road bits or
 * more with no light, road works or motorway, a two-way piece run included, which turns it by the piece's turn back. A pair's carriageway and a
 * one-way piece run never turn it, so it never turns across a median. Its controller (CheckPeepVanTurnAtStop) and the round planner both read it.
 * A drive-through stop never turns a van.
 */
bool IsPeepVanStopTurnTile(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || !HasTileRoadType(tile, RoadTramType::Road) || HasRoadWorks(tile)) return false;
	if (CountBits(GetRoadBits(tile, RoadTramType::Road)) < 2 || GetRoadCachedOneWayState(tile) != RCOWS_NORMAL) return false;
	return !GetRoadHalfPieceOneWayTrackdirs(tile).has_value() && !IsMotorwayRoadTile(tile) && !IsRoadLightTile(tile);
}

/**
 * Whether a van can turn round on @p tile, as a small van turns at a junction in town: a plain two-way road junction of 3 or 4 road bits,
 * with no light, road works or motorway. A junction tile with pieces counts by its road bits as a stock T does, since its turns back have drive paths.
 * The van's pathfinder and the round planner both read it, so a leg is timed as it is driven.
 */
bool IsPeepVanTurnTile(TileIndex tile)
{
	return IsPeepVanStopTurnTile(tile) && CountBits(GetRoadBits(tile, RoadTramType::Road)) >= 3;
}

/** Whether van events print to the console, for tests. Display only, never game state. */
static bool _van_trace = false;

void SetPeepVanTrace(bool on)
{
	_van_trace = on;
}

static void TraceVan(const RoadVehicle *v, std::string_view what, uint stop)
{
	if (!_van_trace) return;
	const Trackdir td = static_cast<Trackdir>(v->state & RVSB_TRACKDIR_MASK);
	const int halt_frame = v->state <= RVSB_TRACKDIR_MASK && IsValidTrackdir(td) ? PeepVanHaltFrame(v, v->tile, td) : -1;
	IConsolePrint(CC_INFO, "vantrace,{},{},{},stop {},at {},{},state {},frame {},halt frame {}", _state_ticks.base(), v->index.base(), what, stop + 1, TileX(v->tile), TileY(v->tile),
			v->state, v->frame, halt_frame);
}


static PeepVan *FindVan(VehicleID id)
{
	auto it = _peep_world.vans.find(id);
	return it == _peep_world.vans.end() ? nullptr : &it->second;
}

const PeepVan *GetPeepVan(VehicleID id)
{
	return FindVan(id);
}

static void DirtyVanWindows(VehicleID id)
{
	SetWindowDirty(WindowClass::PeepVan, id);
	SetWindowDirty(WindowClass::PeepVanRoute, id);
}

/** Whether the van's end stop is still the road depot it came out of, which it drives into. Otherwise it vanishes on that tile. */
static bool EndsInDepot(const PeepVan &van, const PeepVanStop &stop)
{
	const Depot *depot = Depot::GetIfValid(van.depot);
	return depot != nullptr && depot->xy == stop.tile && IsRoadDepotTile(stop.tile);
}

/**
 * Whether @p v stands at @p tile far enough in to halt there (PeepVanHaltFrame), and never mid U-turn or overtaking. Before a line on the
 * tile ahead of its stop it halts behind the line (PeepVanHaltsBefore).
 */
bool PeepVanReached(const RoadVehicle *v, TileIndex tile)
{
	if (v->IsInDepot() || v->state == RVSB_WORMHOLE || v->overtaking != 0) return false;
	const Trackdir trackdir = static_cast<Trackdir>(v->state & RVSB_TRACKDIR_MASK);
	if (!IsValidTrackdir(trackdir)) return false;
	if (v->tile == tile) return v->frame >= PeepVanHaltFrame(v, tile, trackdir);
	/* Past the spot it would stand over the line, so it drives on and halts on the stop itself. */
	return PeepVanHaltsBefore(v->engine_type, v->tile, trackdir, tile) && v->frame == PeepVanHaltFrame(v, v->tile, trackdir);
}

/** Format the peep clock time of tick @p at as HH:MM. */
static std::string VanClock(ScaledTickCounter at)
{
	const uint minute = static_cast<uint>((at % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
	return fmt::format("{:02}:{:02}", minute / 60, minute % 60);
}

/** Where a planned van stands and the way it faces, as its round is timed leg by leg. */
struct VanCourse {
	RoadType roadtype;
	CompanyID owner;
	TileIndex at;
	DiagDirection heading; ///< The way the van entered its tile, invalid when any way will do.
	bool at_stop = false;  ///< Whether the van stands at a stop, where it can turn round (IsPeepVanStopTurnTile).
	bool dry = false;      ///< Timing a van only to weigh its riders' rides, so its legs are not traced.
	bool any_way = false;  ///< Asking only whether any road links the tiles: the van leaves each tile by any of its ways, past road works.

	TrackdirBits Trackdirs(TileIndex tile) const;
	bool Enters(TileIndex tile, DiagDirection dir, TileIndex &next, uint &length) const;
	uint TileDrive(TileIndex tile, uint top_speed) const;
	std::optional<std::pair<uint, DiagDirection>> RoadTo(TileIndex to, uint max_drive, uint &settled, uint &bound) const;
	ScaledTickCounter DriveTo(TileIndex to, uint max_drive = UINT_MAX);
	bool HaltBefore();
	bool Links(TileIndex to) const;
};

static ScaledTickCounter VanLegAllowance()
{
	return _settings_game.vehicle.roadveh_acceleration_model == AccelerationModel::Original ? VAN_LEG_ALLOWANCE_ORIGINAL_TICKS : VAN_LEG_ALLOWANCE_REALISTIC_TICKS;
}

/** Ticks a round plans for a leg that takes @p drive units at the road's limits (VanCourse::RoadTo). */
static ScaledTickCounter VanLegTicks(uint drive)
{
	return VanLegAllowance() + static_cast<ScaledTickCounter>(drive) * VAN_PLAN_DRIVE_PERCENT / (100 * VAN_DRIVE_UNITS);
}

/** The longest drive a round plans in no more than @p ticks, in units. */
static uint VanLongestDrive(ScaledTickCounter ticks)
{
	const ScaledTickCounter allowance = VanLegAllowance();
	if (ticks <= allowance) return 0;
	return static_cast<uint>((ticks - allowance) * 100 * VAN_DRIVE_UNITS / VAN_PLAN_DRIVE_PERCENT);
}

/**
 * Units a leg counts when the road search found no way: its Manhattan distance on town streets, or @p bound, the least the search left it, if that is less.
 * Where only a turn the search does not model reaches the stop, the search floods the network and its bound says nothing about the leg.
 */
static uint VanFarDrive(TileIndex from, TileIndex to, uint bound)
{
	const uint streets = DistanceManhattan(from, to) * VAN_STREET_TILE_DRIVE;
	return bound == 0 ? streets : std::min(streets, bound);
}

/** The crew van's top speed in half km/h, as road limits count. */
static uint VanTopSpeed()
{
	return Engine::Get(PeepVanEngine())->GetDisplayMaxSpeed() * 2;
}

/** Units a van of @p top_speed takes over @p tile, along a tunnel or bridge by its end too. An any-way search counts tiles. */
uint VanCourse::TileDrive(TileIndex tile, uint top_speed) const
{
	if (this->any_way) return 1;
	uint speed = top_speed;
	const RoadType laid = GetRoadType(tile, GetRoadTramType(this->roadtype));
	const uint limit = laid == INVALID_ROADTYPE ? 0 : GetRoadTypeInfo(laid)->max_speed;
	if (limit != 0) speed = std::min(speed, limit);
	if (IsBridgeTile(tile)) speed = std::min<uint>(speed, GetBridgeSpec(GetBridgeType(tile))->speed * 2);
	return VAN_TILE_DRIVE_AT_1 / speed;
}

extern const TrackBits _road_trackbits[16];

/** The trackdirs a van may drive on @p tile, with an any-way search also counting those road works close for a while. */
TrackdirBits VanCourse::Trackdirs(TileIndex tile) const
{
	const RoadTramType rtt = GetRoadTramType(this->roadtype);
	const TrackdirBits trackdirs = GetTrackdirBitsForRoad(tile, rtt);
	if (!this->any_way || trackdirs != TRACKDIR_BIT_NONE || !IsNormalRoadTile(tile) || !HasRoadWorks(tile)) return trackdirs;
	return TrackBitsToTrackdirBits(_road_trackbits[GetRoadBits(tile, rtt).base()]);
}

/**
 * Whether a van leaving @p tile by side @p dir can drive into the tile there, as the road pathfinder's track follower lets it: past one-way roads,
 * into a bay or depot only by its mouth and only where its owner is allowed, into a tunnel or onto a bridge only by its end.
 * Sets @p next to that tile, or to the far end of a tunnel or bridge it crosses. Sets @p length to the tiles driven.
 */
bool VanCourse::Enters(TileIndex tile, DiagDirection dir, TileIndex &next, uint &length) const
{
	const RoadTramType rtt = GetRoadTramType(this->roadtype);
	const bool crossing = IsTileType(tile, TileType::TunnelBridge) && GetTunnelBridgeDirection(tile) == dir;
	next = crossing ? GetOtherTunnelBridgeEnd(tile) : TileAddByDiagDir(tile, dir);
	length = crossing ? GetTunnelBridgeLength(tile, next) + 1 : 1;
	if (!IsValidTile(next) || !HasTileAnyRoadType(next, GetRoadTypeInfo(this->roadtype)->powered_roadtypes)) return false;
	if (!crossing && IsTileType(next, TileType::TunnelBridge)) {
		const DiagDirection ramp = GetTunnelBridgeDirection(next);
		if (ramp == ReverseDiagDir(dir)) return false;
		if (IsTunnel(next) || !IsRoadCustomBridgeHeadTile(next)) {
			if (ramp != dir) return false;
		} else if ((GetCustomBridgeHeadRoadBits(next, rtt) & DiagDirToRoadBits(ReverseDiagDir(dir))) == ROAD_NONE) {
			return false;
		}
	}
	const bool bay = IsBayRoadStopTile(next);
	if ((bay || IsRoadDepotTile(next)) && (bay ? GetBayRoadStopDir(next) : GetRoadDepotDirection(next)) != ReverseDiagDir(dir)) return false;
	if ((bay || IsRoadDepotTile(next)) && !IsInfraTileUsageAllowed(VehicleType::Road, this->owner, next)) return false;
	return (this->Trackdirs(next) & DiagdirReachesTrackdirs(dir)) != TRACKDIR_BIT_NONE;
}

/**
 * The trackdir a van entering a tile of @p trackdirs moving @p way crosses it on, straight on where it can, else the lowest curve, as
 * FindVanJunctionTurn picks it and as the van enters its stop on. Invalid when it can enter none or @p way is unknown.
 */
Trackdir PeepVanTrackdirIn(TrackdirBits trackdirs, DiagDirection way)
{
	if (way == DiagDirection::Invalid) return INVALID_TRACKDIR;
	const TrackdirBits ins = trackdirs & DiagdirReachesTrackdirs(way);
	if (ins == TRACKDIR_BIT_NONE) return INVALID_TRACKDIR;
	const Trackdir straight = DiagDirToDiagTrackdir(way);
	return HasTrackdir(ins, straight) ? straight : FindFirstTrackdir(ins);
}

/**
 * Whether a van that entered a tile of @p trackdirs moving @p way can turn round there and leave the way it came, as FindVanJunctionTurn lets it.
 * It goes across on the straight or the first trackdir, then back on one that ends at the side it entered by. A curve at a T's stem or a bend counts.
 */
static bool CanTurnBack(TrackdirBits trackdirs, DiagDirection way)
{
	const Trackdir in = PeepVanTrackdirIn(trackdirs, way);
	if (in == INVALID_TRACKDIR) return false;
	const DiagDirection turned = ReverseDiagDir(TrackdirToExitdir(in));
	const DiagDirection out = ReverseDiagDir(way);
	for (const Trackdir back : SetTrackdirBitIterator(trackdirs & DiagdirReachesTrackdirs(turned))) {
		if (TrackdirToExitdir(back) == out) return true;
	}
	return false;
}

/**
 * Units the van drives on to @p to at the road's limits (TileDrive) and the way it arrives, or none past @p max_drive or VAN_ROAD_SEARCH_STATES. An A*
 * search over the road's trackdirs, bridges and tunnels needs no vehicle. It picks the quickest road as the van's pathfinder does (DESIGN.md Routes by
 * driving time), one-way roads included. A van turns round only at a dead end, in a bay or depot, at a junction it can turn at (IsPeepVanTurnTile) or at
 * the stop it leaves (IsPeepVanStopTurnTile), so a stop behind it on a road it cannot turn on costs the way to the nearest. At its stop it leaves ahead
 * on the trackdir it halted on, or by any side after the turn.
 * Sets @p settled to the states it settled, and @p bound to the fewest units the road can take when it stopped with road left to search, else 0.
 */
std::optional<std::pair<uint, DiagDirection>> VanCourse::RoadTo(TileIndex to, uint max_drive, uint &settled, uint &bound) const
{
	const RoadTramType rtt = GetRoadTramType(this->roadtype);
	const uint top_speed = this->any_way ? 0 : VanTopSpeed();
	const uint fastest_tile = this->any_way ? 1 : VAN_TILE_DRIVE_AT_1 / top_speed;
	auto least_left = [&](TileIndex tile) { return DistanceManhattan(tile, to) * fastest_tile; };
	/* A state is a tile and the way the van entered it, as tile * 8 + way, where 7 is Invalid. */
	auto state_of = [](TileIndex tile, DiagDirection way) { return (static_cast<uint64_t>(tile.base()) << 3) | to_underlying(way) % 8; };
	std::unordered_map<uint64_t, uint> cost;
	using Open = std::pair<uint, uint64_t>;
	std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
	auto push = [&](TileIndex next, DiagDirection way, uint total) {
		if (this->any_way) way = DiagDirection::Invalid;
		const uint64_t next_state = state_of(next, way);
		const auto [it, fresh] = cost.try_emplace(next_state, total);
		if (!fresh && it->second <= total) return;
		it->second = total;
		open.emplace(total + least_left(next), next_state);
	};
	const uint64_t first = state_of(this->at, this->any_way ? DiagDirection::Invalid : this->heading);
	cost[first] = 0;
	open.emplace(least_left(this->at), first);
	settled = 0;
	bound = 0;
	while (!open.empty() && settled < VAN_ROAD_SEARCH_STATES) {
		const auto [estimate, state] = open.top();
		open.pop();
		const TileIndex tile{static_cast<uint32_t>(state >> 3)};
		const uint way_bits = static_cast<uint>(state & 7);
		const DiagDirection way = way_bits == 7 ? DiagDirection::Invalid : static_cast<DiagDirection>(way_bits);
		const uint here = cost[state];
		if (estimate != here + least_left(tile)) continue;
		if (estimate > max_drive) {
			bound = estimate;
			return std::nullopt;
		}
		if (tile == to) return std::pair{here, way};
		settled++;
		const uint tile_drive = this->TileDrive(tile, top_speed);
		/* The tiles it costs more to leave by each side. A bay or depot is left by its mouth after turning inside. On a junction a van can turn at, or at the
		 * stop it leaves, the van can also turn and leave the way it came, which costs PeepVanTurnCost. */
		std::array<uint, 4> extra;
		extra.fill(UINT_MAX);
		auto offer = [&](DiagDirection dir, uint turn) { extra[to_underlying(dir)] = std::min(extra[to_underlying(dir)], turn); };
		const bool bay = IsBayRoadStopTile(tile);
		if (bay || IsRoadDepotTile(tile)) {
			const DiagDirection mouth = bay ? GetBayRoadStopDir(tile) : GetRoadDepotDirection(tile);
			offer(mouth, way == DiagDirection::Invalid || way == mouth ? 0 : 1);
		} else if (state == first && this->at_stop && PeepVanTrackdirIn(GetTrackdirBitsForRoad(tile, rtt), way) != INVALID_TRACKDIR) {
			/* Halted or passing mid-tile, the van is on its trackdir and leaves by its far side, or turns there and leaves by any side it then faces. */
			const TrackdirBits trackdirs = GetTrackdirBitsForRoad(tile, rtt);
			const DiagDirection out = TrackdirToExitdir(PeepVanTrackdirIn(trackdirs, way));
			offer(out, 0);
			if (IsPeepVanStopTurnTile(tile)) {
				for (const Trackdir td : SetTrackdirBitIterator(trackdirs & DiagdirReachesTrackdirs(ReverseDiagDir(out)))) offer(TrackdirToExitdir(td), 2);
			}
		} else {
			const TrackdirBits trackdirs = this->Trackdirs(tile);
			const TrackdirBits ahead = way == DiagDirection::Invalid ? trackdirs : trackdirs & DiagdirReachesTrackdirs(way);
			for (const Trackdir td : SetTrackdirBitIterator(ahead)) offer(TrackdirToExitdir(td), 0);
			if (way != DiagDirection::Invalid && IsPeepVanTurnTile(tile) && CanTurnBack(trackdirs, way)) offer(ReverseDiagDir(way), 2);
		}
		for (const DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (extra[to_underlying(dir)] == UINT_MAX) continue;
			TileIndex next;
			uint length;
			if (this->Enters(tile, dir, next, length)) {
				push(next, dir, here + (length - 1 + extra[to_underlying(dir)]) * tile_drive + this->TileDrive(next, top_speed));
				continue;
			}
			/* A road that leads nowhere it can enter, as at a road piece facing a house or the map edge, turns the van on its tile where the road runs back. */
			if ((GetTrackdirBitsForRoad(tile, rtt) & DiagdirReachesTrackdirs(ReverseDiagDir(dir))) != TRACKDIR_BIT_NONE) {
				push(tile, ReverseDiagDir(dir), here + (1 + extra[to_underlying(dir)]) * tile_drive);
			}
		}
	}
	/* Out of states, the open estimates still bound the road from below. */
	if (!open.empty()) bound = open.top().first;
	return std::nullopt;
}

/**
 * Whether any road links the course's tile to @p to, or the search ran out of states first. A van turns round on any road given time, at a dead end, a
 * depot or a pair's cap, so only no road at all makes a stop one it cannot reach.
 */
bool VanCourse::Links(TileIndex to) const
{
	VanCourse any = *this;
	any.any_way = true;
	uint settled;
	uint bound;
	return any.RoadTo(to, UINT_MAX, settled, bound).has_value() || bound != 0;
}

/**
 * Ticks a round plans for the van to drive on to @p to along the road (RoadTo), facing the way it arrived. A search past a @p max_drive cap gives the
 * least drive it left. One out of states, or with only a turn it does not model to @p to, gives VanFarDrive. With no road at all (Links) it drives none.
 */
ScaledTickCounter VanCourse::DriveTo(TileIndex to, uint max_drive)
{
	uint settled;
	uint bound;
	const std::optional<std::pair<uint, DiagDirection>> road = this->RoadTo(to, max_drive, settled, bound);
	_van_round_stats.legs++;
	_van_round_stats.leg_states += settled;
	/* No road at all: the van skips the stop (CheckVanLeg) and drives on from where it was. */
	if (!road.has_value() && bound == 0 && !this->Links(to)) return 0;
	if (!road.has_value()) _van_round_stats.far_legs++;
	const uint far_drive = bound > max_drive ? bound : VanFarDrive(this->at, to, bound);
	const TileIndex from = this->at;
	this->at = to;
	this->heading = road.has_value() ? road->second : DiagDirection::Invalid;
	this->at_stop = true;
	const bool halts_before = this->HaltBefore();
	/* A van halting on the tile before the stop never enters the stop on this leg. */
	const uint last_drive = halts_before ? this->TileDrive(to, VanTopSpeed()) : 0;
	const uint drive = road.has_value() ? road->first - std::min(road->first, last_drive) : far_drive;
	const ScaledTickCounter ticks = VanLegTicks(drive);
	if (_van_trace && !this->dry && road.has_value()) IConsolePrint(CC_INFO, "vanplanleg,from {},{},to {},{},drive {},ticks {}", TileX(from), TileY(from), TileX(to), TileY(to), drive / VAN_DRIVE_UNITS, ticks);
	return ticks;
}

/** Moves the course from the stop it reached back to the tile before, where a van halts behind a line there (PeepVanHaltsBefore), and tells whether it did. */
bool VanCourse::HaltBefore()
{
	if (this->heading == DiagDirection::Invalid) return false;
	const TileIndex before = TileBeside(this->at, ReverseDiagDir(this->heading));
	if (before == INVALID_TILE || !IsNormalRoadTile(before)) return false;
	const EngineID engine = PeepVanEngine();
	const TrackdirBits trackdirs = GetTrackdirBitsForRoad(before, GetRoadTramType(this->roadtype));
	for (const Trackdir td : SetTrackdirBitIterator(trackdirs)) {
		if (TrackdirToExitdir(td) != this->heading || !PeepVanHaltsBefore(engine, before, td, this->at)) continue;
		this->at = before;
		this->heading = ReverseDiagDir(TrackdirToExitdir(ReverseTrackdir(td)));
		return true;
	}
	return false;
}

/**
 * Ticks a leg by a vehicle of @p roadtype and no company is planned at from @p from to @p to, entered heading @p heading or any way when that is invalid.
 * None past @p max_ticks or with no road there.
 */
std::optional<uint> PeepVanDriveTicks(TileIndex from, DiagDirection heading, TileIndex to, RoadType roadtype, uint max_ticks)
{
	const VanCourse course{roadtype, OWNER_NONE, from, heading};
	uint settled;
	uint bound;
	const std::optional<std::pair<uint, DiagDirection>> road = course.RoadTo(to, VanLongestDrive(max_ticks), settled, bound);
	if (!road.has_value()) return std::nullopt;
	return static_cast<uint>(VanLegTicks(road->first));
}

/** The fewest ticks a leg of @p tiles is ever planned at, on a road with no limit. Without the vehicle set no leg is short enough. */
uint64_t PeepVanLeastDriveTicks(uint tiles)
{
	if (PeepVanEngine() == EngineID::Invalid()) return UINT32_MAX;
	return VanLegTicks(tiles * (VAN_TILE_DRIVE_AT_1 / VanTopSpeed()));
}

/** Whether any road links where @p v stands to @p to, as on a bridge or in a tunnel, which it can only drive on through. */
static bool PeepVanRoadLinks(const RoadVehicle *v, TileIndex to)
{
	if (v->state == RVSB_WORMHOLE) return true;
	return VanCourse{v->roadtype, v->owner, v->tile, DiagDirection::Invalid}.Links(to);
}

/** A course from @p start for vans of @p roadtype and @p owner, facing out of the depot, or the way SpawnPeepVan places a van on a plain road. */
static VanCourse StartCourse(TileIndex start, RoadType roadtype, CompanyID owner)
{
	if (IsRoadDepotTile(start)) return VanCourse{roadtype, owner, start, GetRoadDepotDirection(start)};
	const Trackdir placed = RoadVehicleStartTrackdir(start, GetRoadTramType(roadtype));
	const DiagDirection entered = ReverseDiagDir(TrackdirToExitdir(ReverseTrackdir(placed)));
	return VanCourse{roadtype, owner, start, entered};
}

/** The stop tile each van last left. Kept only with the trace on and read only by it, since an empty van with no pick-up left heads straight for its end. */
static std::unordered_map<uint32_t, TileIndex> _van_leg_from;

/** Where the current leg of van @p id began: the stop it last left, else the stop before the current one in @p van, or its start. */
static TileIndex LegStart(VehicleID id, const PeepVan &van)
{
	const auto it = _van_leg_from.find(id.base());
	if (it != _van_leg_from.end()) return it->second;
	return van.current == 0 ? van.stops.back().tile : van.stops[van.current - 1].tile;
}

/** Log the leg a van just drove, its ticks and how late it reached the stop, for tests. */
static void TraceLeg(const RoadVehicle *v, const PeepVan &van)
{
	if (!_van_trace) return;
	const PeepVanStop &stop = van.stops[van.current];
	const TileIndex from = LegStart(v->index, van);
	const int64_t late = stop.due == 0 ? 0 : static_cast<int64_t>(_scaled_tick_counter) - static_cast<int64_t>(stop.due);
	IConsolePrint(CC_INFO, "vanleg,{},{},stop {},from {},{},to {},{},tiles {},driven {},late {}", _state_ticks.base(), v->index.base(), van.current + 1,
			TileX(from), TileY(from), TileX(stop.tile), TileY(stop.tile), DistanceManhattan(from, stop.tile), van.driven, late);
}

/** Where the round of @p van takes @p peep: home on a home round, else the round's place. */
static TileIndex VanDestination(bool home, TileIndex place, uint32_t peep)
{
	return home ? _peep_world.peeps[peep].home : place;
}

static bool Aboard(const PeepVan &van, uint32_t peep)
{
	return std::ranges::find(van.riders, peep) != van.riders.end();
}

/**
 * Take off each drop-off of @p stops from @p from on the riders no longer coming to it: not in @p aboard, nor listed at a pick-up from
 * @p pick_ups_from on before it. A drop-off left with nobody is driven through (#StepPeepVan), so each later stop's due comes forward by its halt.
 * Only here does a drop-off ahead lose riders, so one with nobody had its halt taken out once.
 */
static void RetimeStops(std::vector<PeepVanStop> &stops, size_t from, size_t pick_ups_from, std::span<const uint32_t> aboard)
{
	ScaledTickCounter early = 0;
	for (size_t i = from; i < stops.size(); i++) {
		PeepVanStop &stop = stops[i];
		if (stop.due != 0) stop.due -= early;
		if (stop.kind != PeepVanStopKind::DropOff || stop.peeps.empty()) continue;
		std::erase_if(stop.peeps, [&](uint32_t peep) {
			if (std::ranges::find(aboard, peep) != aboard.end()) return false;
			return std::none_of(stops.begin() + pick_ups_from, stops.begin() + i, [peep](const PeepVanStop &before) {
				return before.kind == PeepVanStopKind::PickUp && std::ranges::find(before.peeps, peep) != before.peeps.end();
			});
		});
		/* A drop-off on the tile of the stop before was planned with no halt of its own. */
		if (stop.peeps.empty() && (i == 0 || stops[i - 1].tile != stop.tile)) early += VAN_HALT_TICKS;
	}
}

/** Retime the stops @p van has still to drive (#RetimeStops), the drop-off it halts at done. */
static void RetimeDropOffs(PeepVan &van)
{
	if (van.gone) return;
	RetimeStops(van.stops, van.halt > 0 ? van.current + 1 : van.current, van.current, van.riders);
}

/** Retime the stops of the planned @p round (#RetimeStops), the drivers it boards where it leaves aboard. */
static void RetimeDropOffs(PeepVanRound &round)
{
	RetimeStops(round.stops, 0, 0, round.boards);
}

/** A pick-up that still lists @p peep: on a van out, which is the van's index, or on a planned round. */
struct VanBooking {
	PeepVanStop *stop = nullptr;           ///< The pick-up, or null for a round that boards the driver where it leaves.
	VehicleID van = VehicleID::Invalid();  ///< The van out, invalid for a planned round.
	uint16_t stop_index = 0;               ///< The pick-up's stop on the van out.
	TileIndex tile = INVALID_TILE;         ///< Where the driver gets in.
	TileIndex destination = INVALID_TILE;
	ScaledTickCounter due = 0;
	PeepVanRound *round = nullptr;         ///< The planned round, null for a van out.
};

/** The first pick-up still to come that lists @p peep, on the vans out first, then on the planned rounds in their order. */
static std::optional<VanBooking> FindVanBooking(uint32_t peep)
{
	for (auto &[id, van] : _peep_world.vans) {
		if (van.gone) continue;
		for (uint16_t i = van.current; i < van.stops.size(); i++) {
			PeepVanStop &stop = van.stops[i];
			if (stop.kind != PeepVanStopKind::PickUp || std::ranges::find(stop.peeps, peep) == stop.peeps.end() || Aboard(van, peep)) continue;
			return VanBooking{&stop, id, i, stop.tile, VanDestination(van.home, van.place, peep), stop.due};
		}
	}
	for (PeepVanRound &round : _peep_world.van_rounds) {
		if (std::ranges::find(round.boards, peep) != round.boards.end()) {
			return VanBooking{nullptr, VehicleID::Invalid(), 0, round.place, VanDestination(round.home, round.place, peep), round.leave, &round};
		}
		for (PeepVanStop &stop : round.stops) {
			if (stop.kind != PeepVanStopKind::PickUp || std::ranges::find(stop.peeps, peep) == stop.peeps.end()) continue;
			return VanBooking{&stop, VehicleID::Invalid(), 0, stop.tile, VanDestination(round.home, round.place, peep), stop.due, &round};
		}
	}
	return std::nullopt;
}

/** When a driver waiting for a van due at @p due wakes to check it is still booked, inside the wheel. */
static ScaledTickCounter RecheckWake(ScaledTickCounter due)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	return std::min(std::max(due, now) + VAN_RECHECK_TICKS, now + PEEP_WHEEL_SIZE - 1);
}

std::optional<ScaledTickCounter> VanPeepWake(uint32_t peep)
{
	const std::optional<VanBooking> booking = FindVanBooking(peep);
	if (!booking.has_value()) return std::nullopt;
	return RecheckWake(booking->due);
}

/** The house tiles of the building whose north tile is @p home. */
static TileArea HomeArea(TileIndex home)
{
	if (!IsTileType(home, TileType::House)) return TileArea(home, 1, 1);
	const HouseSpec *hs = HouseSpec::Get(GetHouseType(home));
	const uint w = hs->building_flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
	const uint h = hs->building_flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
	return TileArea(home, w, h);
}

/** Whether @p tile shares an edge with the building at @p home, so a driver gets in from its door. */
bool IsPeepVanStopBesideHome(TileIndex home, TileIndex tile)
{
	const TileArea area = HomeArea(home);
	const int x = TileX(tile);
	const int y = TileY(tile);
	const int left = TileX(area.tile);
	const int top = TileY(area.tile);
	const int right = left + area.w - 1;
	const int bottom = top + area.h - 1;
	const bool beside_x = (x == left - 1 || x == right + 1) && y >= top && y <= bottom;
	const bool beside_y = (y == top - 1 || y == bottom + 1) && x >= left && x <= right;
	return beside_x || beside_y;
}

/** When a driver at home booked at @p stop due at @p due wakes: to set off on foot in time, or only to check it is still booked when it gets in at its door. */
static ScaledTickCounter HomeWake(const Peep &peep, TileIndex stop, ScaledTickCounter due)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	if (IsPeepVanStopBesideHome(peep.home, stop)) return RecheckWake(due);
	const uint walk = VanWalkTicks(peep.home, stop).value_or(0) + VAN_WALK_SPARE_TICKS;
	const ScaledTickCounter start = due > walk ? due - walk : 0;
	return std::clamp<ScaledTickCounter>(start, now + 1, now + PEEP_WHEEL_SIZE - 1);
}

/**
 * Send @p peep, whom its van will not carry now, on from @p from to @p to, and count whether it walks. A driver who cannot walk in to its duty keeps
 * its job: one at home goes its own way as one no van took, and one away walks on to its duty or home (SendVanPeepOn).
 */
static void SendOn(uint32_t peep, TileIndex from, TileIndex to, bool scheduled, std::string_view why)
{
	const TileIndex home = _peep_world.peeps[peep].home;
	if (SendVanPeepOn(peep, from, to, scheduled)) {
		_van_round_stats.walked_on++;
		return;
	}
	_van_round_stats.no_walk++;
	Debug(misc, 1, "van,peep {} {} cannot walk from {},{} to {},{}, home {},{}", peep, why, TileX(from), TileY(from), TileX(to), TileY(to), TileX(home), TileY(home));
	if (_van_trace) IConsolePrint(CC_WARNING, "vannowalk,{},peep {},{},from {},{},to {},{}", _state_ticks.base(), peep, why, TileX(from), TileY(from), TileX(to), TileY(to));
	const Peep &walker = _peep_world.peeps[peep];
	if (walker.driver && walker.state == PeepState::Home && to != home) OnDriverVanRefused(peep, false);
}

/**
 * Send on the drivers @p stop lists whom the van will not pick up there now: those at home, waiting at the stop or walking to it, and on a
 * round home those still on their way out, who go home alone. Anyone else listed is on its way some other way already. The stop forgets them all.
 */
static void MissPickUp(PeepVanStop &stop, const PeepVan *van, bool home, TileIndex place, std::string_view why)
{
	const std::vector<uint32_t> listed = std::move(stop.peeps);
	stop.peeps.clear();
	for (const uint32_t index : listed) {
		if (van != nullptr && Aboard(*van, index)) {
			stop.peeps.push_back(index);
			continue;
		}
		const Peep &peep = _peep_world.peeps[index];
		if (peep.purpose != PeepPurpose::Van) continue;
		const TileIndex to = VanDestination(home, place, index);
		if (peep.state == PeepState::Home) {
			SendOn(index, peep.home, to, true, why);
		} else if (peep.state == PeepState::AtWork && (peep.place == stop.tile || home)) {
			/* On a round home, one elsewhere still waits for a late van out, which no longer takes it. */
			SendOn(index, peep.place, to, true, why);
		} else if (peep.state == PeepState::Walking && (peep.target == stop.tile || home)) {
			SendOn(index, peep.target, to, true, why);
		} else if (peep.state == PeepState::InVan && peep.target == stop.tile && home && peep.home != INVALID_TILE) {
			/* Still riding in on a late van, which now puts it down to go home on its own. */
			_peep_world.peeps[index].target = peep.home;
		}
	}
}

/** Log when a van reaches its round's place, against the time its round planned, for tests. */
static void TraceArrival(const RoadVehicle *v, const PeepVan &van)
{
	if (!_van_trace || van.place == INVALID_TILE) return;
	const ScaledTickCounter now = _scaled_tick_counter;
	const int64_t early_minutes = (static_cast<int64_t>(van.target) - static_cast<int64_t>(now)) / PEEP_TICKS_PER_MINUTE;
	const std::string by = van.home ? std::string("-") : VanClock(van.target + VAN_EARLY_TICKS);
	IConsolePrint(CC_INFO, "vanarrive,{},{},{} {},at {},target {},by {},early {} min,riders {}", _state_ticks.base(), v->index.base(), van.home ? "home" : "to",
			fmt::format("{},{}", TileX(van.place), TileY(van.place)), VanClock(now), VanClock(van.target), by, early_minutes, van.riders.size());
}

/** Board @p peep on the van @p id, how it got in, logged for tests. */
static void TakeRider(VehicleID id, PeepVan &van, uint32_t index, std::string_view how, bool scheduled)
{
	BoardVanPeep(index, VanDestination(van.home, van.place, index), scheduled);
	van.riders.push_back(index);
	_van_round_stats.boarded++;
	if (_van_trace) IConsolePrint(CC_INFO, "vanboard,{},{},peep {},{}", _state_ticks.base(), id.base(), index, how);
}

/**
 * @p index gets into the van @p id halted at @p stop, which then stands at least a minute, so the figure's step from @p door reaches it
 * (DESIGN.md Drivers and company vans). A driver who walks up as the van is about to leave holds it that minute.
 */
static void GetIn(VehicleID id, PeepVan &van, uint32_t index, TileIndex stop, TileIndex door, std::string_view how, bool scheduled)
{
	TakeRider(id, van, index, how, scheduled);
	van.halt = std::max(van.halt, VAN_HALT_TICKS);
	NoteWalkerVanStep(index, id, stop, door, true);
}

/** Put down the riders @p stop lists at it from the van @p id. */
static void DropOff(VehicleID id, PeepVan &van, PeepVanStop &stop)
{
	const std::vector<uint32_t> listed = stop.peeps;
	for (const uint32_t index : listed) {
		if (!Aboard(van, index)) continue;
		std::erase(van.riders, index);
		_van_round_stats.dropped++;
		PutVanPeepDown(index, stop.tile, VanPeepWake(index), id);
	}
}

/**
 * The van halted at @p stop: drivers waiting there or at a door beside it get in. On its first halt tick, @p call is set and those at home
 * further off are called to walk to it.
 */
static void PickUp(VehicleID id, PeepVan &van, PeepVanStop &stop, bool call)
{
	const std::vector<uint32_t> listed = stop.peeps;
	bool dropped = false;
	for (const uint32_t index : listed) {
		if (Aboard(van, index)) continue;
		const Peep &peep = _peep_world.peeps[index];
		if (peep.purpose != PeepPurpose::Van) continue;
		const bool waiting = peep.state == PeepState::AtWork && peep.place == stop.tile;
		const bool at_door = peep.state == PeepState::Home && IsPeepVanStopBesideHome(peep.home, stop.tile);
		if (waiting || at_door) {
			GetIn(id, van, index, stop.tile, at_door ? peep.home : stop.tile, waiting ? "waiting" : "at door", true);
			continue;
		}
		if (call && peep.state == PeepState::Home && !WalkToVan(index, stop.tile, true)) {
			std::erase(stop.peeps, index);
			dropped = true;
			SendOn(index, peep.home, VanDestination(van.home, van.place, index), true, "called");
		}
	}
	if (dropped) RetimeDropOffs(van);
}

/** Whether @p index, booked to get in at @p tile, still walks there or rides there on another van. */
static bool ComingToBoard(uint32_t index, TileIndex tile)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.purpose != PeepPurpose::Van || peep.target != tile) return false;
	return peep.state == PeepState::Walking || peep.state == PeepState::InVan;
}

/**
 * Whether a driver @p stop lists still walks to it, which the van halted there waits for. A driver riding in on another van is not awaited,
 * since that van may queue behind this one in the lane.
 */
static bool AnyWalkingTo(const PeepVan &van, const PeepVanStop &stop)
{
	return std::ranges::any_of(stop.peeps, [&](uint32_t index) {
		const Peep &peep = _peep_world.peeps[index];
		return !Aboard(van, index) && peep.state == PeepState::Walking && ComingToBoard(index, stop.tile);
	});
}

/** The van reached its end: riders still aboard get off at the round's place, or on a home round walk home from where it ends. */
static void FinishRound(RoadVehicle *v, PeepVan &van)
{
	if (van.riders.empty()) return;
	if (!van.home) TraceArrival(v, van);
	const std::vector<uint32_t> riders = std::move(van.riders);
	van.riders.clear();
	for (const uint32_t index : riders) {
		if (van.home) {
			SendOn(index, v->tile, _peep_world.peeps[index].home, false, "end");
			NoteWalkerFromVan(index, v->index);
			continue;
		}
		_van_round_stats.dropped++;
		PutVanPeepDown(index, van.place, VanPeepWake(index), v->index);
	}
}

/** The van @p id, invalid once deleted, gives up at @p tile: its riders get off there and walk where it was taking them, and so do the drivers it was still to pick up. */
static void CutRound(VehicleID id, PeepVan &van, TileIndex tile, std::string_view why)
{
	const std::vector<uint32_t> riders = std::move(van.riders);
	van.riders.clear();
	for (const uint32_t index : riders) {
		SendOn(index, tile, _peep_world.peeps[index].target, false, why);
		NoteWalkerFromVan(index, id);
	}
	for (uint16_t i = van.current; i < van.stops.size(); i++) {
		if (van.stops[i].kind == PeepVanStopKind::PickUp) MissPickUp(van.stops[i], &van, van.home, van.place, why);
	}
}

/** Whether nobody aboard @p van gets out at @p stop. */
static bool NobodyGetsOut(const PeepVan &van, const PeepVanStop &stop)
{
	return std::ranges::none_of(stop.peeps, [&](uint32_t index) { return Aboard(van, index); });
}

/**
 * Send @p v on to its next stop. It drives every stop of its round, as the round was timed with the way it faces at each.
 * A van that runs empty with no pick-up left heads straight for its end, since nothing it does is timed.
 */
static void AdvanceVan(RoadVehicle *v, PeepVan &van)
{
	if (_van_trace) _van_leg_from[v->index.base()] = van.stops[van.current].tile;
	van.current++;
	const bool pick_up_ahead = std::ranges::any_of(van.stops.begin() + van.current, van.stops.end(), [](const PeepVanStop &stop) { return stop.kind == PeepVanStopKind::PickUp; });
	if (van.riders.empty() && !pick_up_ahead) van.current = static_cast<uint16_t>(van.stops.size() - 1);
	van.driven = 0;
	van.waited = 0;
	v->SetDestTile(van.stops[van.current].tile);
	DirtyVanWindows(v->index);
}

static void EndRoundInDepot(RoadVehicle *v, PeepVan &van);

/**
 * Skip each stop van @p v heads for that no road links to where it stands (VanCourse::Links), as a failed pathfinder result does (OnPeepVanNoPath).
 * The pathfinder runs only where the road forks, so a van cut off on a road with no fork would turn at its ends until it gave up.
 */
static void CheckVanLeg(RoadVehicle *v, PeepVan &van)
{
	/* On a bridge or in a tunnel the van can only drive on through. */
	if (v->state == RVSB_WORMHOLE) return;
	const VanCourse course{v->roadtype, v->owner, v->tile, DiagDirection::Invalid};
	while (!van.gone && van.halt == 0 && !course.Links(van.stops[van.current].tile)) OnPeepVanNoPath(v);
	if (van.gone || van.halt > 0) return;
	const PeepVanStop &stop = van.stops[van.current];
	if (stop.kind == PeepVanStopKind::Depot && v->IsInDepot() && v->tile == stop.tile) EndRoundInDepot(v, van);
}

PeepVanAction StepPeepVan(RoadVehicle *v)
{
	if (v->IsPrivateCar()) return StepPeepCar(v);
	PeepVan *van = FindVan(v->index);
	if (van == nullptr || van->gone) {
		TraceVan(v, "deleted", van == nullptr ? 0 : van->current);
		delete v;
		return PeepVanAction::Gone;
	}
	if (van->halt > 0) {
		if (--van->halt > 0) return PeepVanAction::Halt;
		PeepVanStop &stop = van->stops[van->current];
		if (stop.kind == PeepVanStopKind::PickUp) {
			PickUp(v->index, *van, stop, false);
			if (van->halt > 0) return PeepVanAction::Halt;
			if (van->waited < VAN_WAIT_TICKS && AnyWalkingTo(*van, stop)) {
				van->waited++;
				van->halt = 1;
				return PeepVanAction::Halt;
			}
			MissPickUp(stop, van, van->home, van->place, "missed");
			RetimeDropOffs(*van);
		}
		TraceVan(v, "leave", van->current);
		AdvanceVan(v, *van);
		return PeepVanAction::Drive;
	}
	if (van->driven == 0) {
		CheckVanLeg(v, *van);
		/* Held, so a van whose round ended in its depot never pulls out before its next tick deletes it. */
		if (van->gone) return PeepVanAction::Halt;
	}
	if (++van->driven >= VAN_GIVE_UP_TICKS) {
		RetirePeepVan(v, "stuck");
		return PeepVanAction::Drive;
	}
	PeepVanStop &stop = van->stops[van->current];
	if (stop.kind == PeepVanStopKind::Depot) {
		/* Entering the depot ends it through OnPeepVanEnteredDepot. */
		if (EndsInDepot(*van, stop) || v->tile != stop.tile || v->IsInDepot()) return PeepVanAction::Drive;
		TraceLeg(v, *van);
		FinishRound(v, *van);
		TraceVan(v, "vanished", van->current);
		delete v;
		return PeepVanAction::Gone;
	}
	if (!PeepVanReached(v, stop.tile)) return PeepVanAction::Drive;
	TraceLeg(v, *van);
	if (stop.kind == PeepVanStopKind::DropOff && NobodyGetsOut(*van, stop)) {
		TraceVan(v, "pass", van->current);
		AdvanceVan(v, *van);
		return PeepVanAction::Drive;
	}
	van->halt = VAN_HALT_TICKS;
	TraceVan(v, "halt", van->current);
	if (stop.kind == PeepVanStopKind::PickUp) PickUp(v->index, *van, stop, true);
	if (stop.kind == PeepVanStopKind::DropOff) {
		if (!van->home && stop.tile == van->place) TraceArrival(v, *van);
		DropOff(v->index, *van, stop);
	}
	DirtyVanWindows(v->index);
	return PeepVanAction::Halt;
}

std::optional<TileIndex> PeepVanHaltTile(const RoadVehicle *v)
{
	if (v->IsPrivateCar()) return PeepCarHaltTile(v);
	const PeepVan *van = FindVan(v->index);
	if (van == nullptr || van->gone || van->halt > 0 || van->current >= van->stops.size()) return std::nullopt;
	const PeepVanStop &stop = van->stops[van->current];
	if (stop.kind == PeepVanStopKind::Depot) return std::nullopt;
	if (stop.kind == PeepVanStopKind::DropOff && NobodyGetsOut(*van, stop)) return std::nullopt;
	return stop.tile;
}

/** Whether van @p v stays in its lane, near its next stop, since a van mid-overtake cannot halt and will drive past it. */
bool PeepVanKeepsLane(const RoadVehicle *v)
{
	const PeepVan *van = FindVan(v->index);
	const bool to_stop = van != nullptr && !van->gone;
	const std::optional<TileIndex> stop = v->IsPrivateCar() ? PeepCarHaltTile(v) : to_stop ? std::optional{van->stops[van->current].tile} : std::nullopt;
	return stop.has_value() && DistanceManhattan(v->tile, *stop) <= VAN_KEEP_LANE_TILES;
}

/**
 * The pathfinder finds no road from @p v to its stop. A pick-up's drivers walk on, and a drop-off's riders get out here and walk. The van
 * drives on to its next stop, and a van that cannot reach its depot at the end retires.
 */
void OnPeepVanNoPath(RoadVehicle *v)
{
	if (v->IsPrivateCar()) {
		LosePeepCar(v->index, v->tile, "nopath");
		return;
	}
	PeepVan *van = FindVan(v->index);
	if (van == nullptr || van->gone || van->halt > 0) return;
	PeepVanStop &stop = van->stops[van->current];
	if (stop.kind == PeepVanStopKind::Depot) {
		RetirePeepVan(v, "nopath");
		return;
	}
	TraceVan(v, "nopath", van->current);
	if (stop.kind == PeepVanStopKind::PickUp) {
		MissPickUp(stop, van, van->home, van->place, "nopath");
		RetimeDropOffs(*van);
	} else {
		const std::vector<uint32_t> listed = stop.peeps;
		for (const uint32_t index : listed) {
			if (!Aboard(*van, index)) continue;
			std::erase(van->riders, index);
			SendOn(index, v->tile, _peep_world.peeps[index].target, false, "nopath");
			NoteWalkerFromVan(index, v->index);
		}
	}
	AdvanceVan(v, *van);
}

/** Van @p v starts to turn round, counted for 'peeps_van rounds' on plain road (IsPeepVanStopTurnTile) and traced anywhere. */
void OnPeepVanTurned(RoadVehicle *v)
{
	if (IsPeepVanStopTurnTile(v->tile)) _van_round_stats.turns++;
	if (_van_trace) IConsolePrint(CC_INFO, "vanturn,{},{},at {},{}", _state_ticks.base(), v->index.base(), TileX(v->tile), TileY(v->tile));
	if (v->IsPrivateCar()) {
		const std::optional<TileIndex> to = PeepCarHaltTile(v);
		if (to.has_value() && !PeepVanRoadLinks(v, *to)) LosePeepCar(v->index, v->tile, "cut off");
		return;
	}
	PeepVan *van = FindVan(v->index);
	if (van != nullptr) CheckVanLeg(v, *van);
}

/** Mark @p v done, for @p why, so its next tick deletes it, since a vehicle can delete itself only inside its own tick. Its round is cut short there. */
void RetirePeepVan(RoadVehicle *v, std::string_view why)
{
	if (v->IsPrivateCar()) {
		LosePeepCar(v->index, v->tile, why);
		return;
	}
	PeepVan *van = FindVan(v->index);
	if (van == nullptr || van->gone) return;
	van->gone = true;
	TraceVan(v, why, van->current);
	CutRound(v->index, *van, v->tile, why);
}

/** A van drove into a depot. Its end stop's depot ends it, and any other depot only turns it round, as a road vehicle's pathfinder can. */
void OnPeepVanEnteredDepot(RoadVehicle *v)
{
	PeepVan *van = FindVan(v->index);
	if (van == nullptr || van->gone) return;
	const PeepVanStop &stop = van->stops[van->current];
	if (stop.kind != PeepVanStopKind::Depot || v->tile != stop.tile) {
		TraceVan(v, "turn in depot", van->current);
		CheckVanLeg(v, *van);
		return;
	}
	EndRoundInDepot(v, *van);
}

/** Van @p v stands in the depot its round ends at, so the round is done and its next tick deletes it. */
static void EndRoundInDepot(RoadVehicle *v, PeepVan &van)
{
	TraceLeg(v, van);
	FinishRound(v, van);
	van.gone = true;
	TraceVan(v, "depot", van.current);
}

void OnPeepVanDeleted(VehicleID id, TileIndex tile)
{
	LosePeepCar(id, tile, "deleted");
	_van_leg_from.erase(id.base());
	auto it = _peep_world.vans.find(id);
	if (it != _peep_world.vans.end()) {
		/* Taken out of the map first, since sending riders on can free one, which looks through the vans. */
		PeepVan van = std::move(it->second);
		_peep_world.vans.erase(it);
		if (!van.gone) CutRound(VehicleID::Invalid(), van, tile, "deleted");
	}
	CloseWindowById(WindowClass::PeepVan, id);
	CloseWindowById(WindowClass::PeepVanRoute, id);
}

/** Send on the drivers a planned round that will not go out lists, as its van does when it gives up at once. */
static void CancelRound(PeepVanRound &round, std::string_view why)
{
	_van_round_stats.failed++;
	const std::vector<uint32_t> boards = std::move(round.boards);
	round.boards.clear();
	PeepVanStop start{round.place, PeepVanStopKind::PickUp, boards, {}, round.leave};
	MissPickUp(start, nullptr, round.home, round.place, why);
	for (PeepVanStop &stop : round.stops) {
		if (stop.kind == PeepVanStopKind::PickUp) MissPickUp(stop, nullptr, round.home, round.place, why);
	}
}

/** Delete every van of @p company and drop its planned rounds, at a bankruptcy or merger, outside any vehicle's tick. */
void DeleteCompanyVans(CompanyID company)
{
	std::vector<RoadVehicle *> doomed;
	for (const auto &[id, van] : _peep_world.vans) {
		RoadVehicle *v = RoadVehicle::GetIfValid(id);
		if (v != nullptr && v->owner == company) doomed.push_back(v);
	}
	for (RoadVehicle *v : doomed) delete v;
	std::vector<PeepVanRound> dropped;
	for (auto it = _peep_world.van_rounds.begin(); it != _peep_world.van_rounds.end();) {
		if (it->owner != company) {
			++it;
			continue;
		}
		dropped.push_back(std::move(*it));
		it = _peep_world.van_rounds.erase(it);
	}
	for (PeepVanRound &round : dropped) CancelRound(round, "company gone");
}

/**
 * Build a road vehicle of @p engine that the game drives itself, standing hidden on @p start, with room in the vehicle pool for it.
 * @param engine Its engine.
 * @param owner The company whose van it is, or OWNER_NONE for a private car.
 * @param start The road depot or plain road tile it starts at.
 * @param random_bits The bits its drawing picks from.
 * @return The vehicle, not yet on the road.
 */
RoadVehicle *BuildPeepRoadVehicle(EngineID engine, Owner owner, TileIndex start, uint16_t random_bits)
{
	const Engine *e = Engine::Get(engine);
	const RoadVehicleInfo &rvi = e->VehInfo<RoadVehicleInfo>();
	RoadVehicle *v = RoadVehicle::Create();
	v->vehicle_flags.Set(VehicleFlag::CompanyVan);
	v->owner = owner;
	v->tile = start;
	v->x_pos = TileX(start) * TILE_SIZE + TILE_SIZE / 2;
	v->y_pos = TileY(start) * TILE_SIZE + TILE_SIZE / 2;
	v->z_pos = GetSlopePixelZ(v->x_pos, v->y_pos, true);
	v->direction = IsRoadDepotTile(start) ? DiagDirToDir(GetRoadDepotDirection(start)) : Direction::NE;
	v->state = RVSB_IN_DEPOT;
	v->vehstatus = {VehState::Hidden, VehState::DefaultPalette};
	v->spritenum = rvi.image_index;
	v->cargo_type = e->GetDefaultCargoType();
	v->cargo_cap = 0;
	v->refit_cap = 0;
	v->last_station_visited = StationID::Invalid();
	v->last_loading_station = StationID::Invalid();
	v->engine_type = engine;
	v->gcache.first_engine = EngineID::Invalid();
	v->reliability = e->reliability;
	v->reliability_spd_dec = e->reliability_spd_dec;
	v->max_age = CalTime::DateDelta{INT32_MAX};
	v->date_of_last_service = EconTime::CurDate();
	v->date_of_last_service_newgrf = CalTime::CurDate();
	v->build_year = CalTime::CurYear();
	v->sprite_seq.Set(SPR_IMG_QUERY);
	v->random_bits = random_bits;
	v->SetFrontEngine();
	v->roadtype = rvi.roadtype;
	v->compatible_roadtypes = GetRoadTypeInfo(rvi.roadtype)->powered_roadtypes;
	v->gcache.cached_veh_length = VEHICLE_LENGTH;
	/* It never calls at a station it drives through. */
	v->current_order.SetNonStopType(ONSF_NO_STOP_AT_ANY_STATION);
	v->InvalidateNewGRFCacheOfChain();
	RoadVehUpdateCache(v);
	/* Under both models: only this fills the track speed cap, since it never passes CmdStartStopVehicle. */
	v->CargoChanged();
	return v;
}

/**
 * Build a van of @p owner at @p start and send it through @p stops, then back to @p start.
 * @param owner The company whose van it is.
 * @param start A road depot of @p owner, or a straight road tile where the van appears and vanishes.
 * @param stops The pick-up and drop-off stops, in order.
 * @param error Set to why no van was built.
 * @return The van, or invalid when none was built.
 */
VehicleID SpawnPeepVan(CompanyID owner, TileIndex start, std::vector<PeepVanStop> stops, std::string &error)
{
	const EngineID engine = PeepVanEngine();
	if (engine == EngineID::Invalid()) {
		error = "the vehicle set's crew van is not loaded";
		return VehicleID::Invalid();
	}
	if (!Company::IsValidID(owner)) {
		error = "no such company";
		return VehicleID::Invalid();
	}
	if (stops.empty() || stops.size() >= UINT16_MAX) {
		error = "a van needs 1 to 65534 stops";
		return VehicleID::Invalid();
	}
	if (!RoadVehicle::CanAllocateItem()) {
		error = "the vehicle pool is full";
		return VehicleID::Invalid();
	}
	const Engine *e = Engine::Get(engine);
	const RoadTypeInfo *rti = GetRoadTypeInfo(e->VehInfo<RoadVehicleInfo>().roadtype);
	if (start.base() >= Map::Size() || !HasTileAnyRoadType(start, rti->powered_roadtypes)) {
		error = "the start tile has no road for the van";
		return VehicleID::Invalid();
	}
	const bool from_depot = IsRoadDepotTile(start);
	if (from_depot && GetTileOwner(start) != owner) {
		error = "the depot is another company's";
		return VehicleID::Invalid();
	}
	if (!from_depot && !IsNormalRoadTile(start)) {
		error = "the start tile is neither a road depot nor a plain road tile";
		return VehicleID::Invalid();
	}
	if (!from_depot && (GetTileTrackdirBits(start, TransportType::Road, RoadTramType::Road) & STRAIGHT_ROAD_TRACKDIRS) == TRACKDIR_BIT_NONE) {
		error = "the start tile has no straight road to appear on";
		return VehicleID::Invalid();
	}
	/* A van appearing on a road vehicle would stand inside it. */
	if (!from_depot && HasVehicleOnTile(start, VehicleType::Road, [](const Vehicle *) { return true; })) {
		error = "a road vehicle stands on the start tile";
		return VehicleID::Invalid();
	}
	for (const PeepVanStop &stop : stops) {
		/* The route's one Depot stop is its end, which the spawn adds, and the loader refuses any other. */
		if (stop.kind != PeepVanStopKind::PickUp && stop.kind != PeepVanStopKind::DropOff) {
			error = "a stop is neither a pick-up nor a drop-off";
			return VehicleID::Invalid();
		}
		if (stop.label.size() > UINT8_MAX) {
			error = "a stop label is longer than 255 bytes";
			return VehicleID::Invalid();
		}
		if (!IsPeepVanStopTile(stop.tile) || !HasTileAnyRoadType(stop.tile, rti->powered_roadtypes)) {
			error = fmt::format("stop {},{} is not a road the van can halt on", TileX(stop.tile), TileY(stop.tile));
			return VehicleID::Invalid();
		}
	}

	RoadVehicle *v = BuildPeepRoadVehicle(engine, owner, start, _peep_world.random.Next());

	PeepVan &van = _peep_world.vans[v->index];
	van.depot = from_depot ? GetDepotIndex(start) : DepotID::Invalid();
	van.stops = std::move(stops);
	van.stops.push_back(PeepVanStop{start, PeepVanStopKind::Depot, {}, {}, 0});
	v->SetDestTile(van.stops.front().tile);

	if (from_depot) {
		v->UpdatePosition();
	} else {
		PlaceRoadVehicleOnRoad(v, start, RoadVehicleStartTrackdir(start, GetRoadTramType(v->roadtype)));
	}
	InvalidateVehicleTickCaches();
	return v->index;
}

static uint64_t StopsDigest(uint64_t digest, const std::vector<PeepVanStop> &stops)
{
	for (const PeepVanStop &stop : stops) {
		digest = MixDigest(digest, (static_cast<uint64_t>(stop.tile.base()) << 8) | to_underlying(stop.kind));
		digest = MixDigest(digest, stop.due);
		for (const uint32_t peep : stop.peeps) digest = MixDigest(digest, peep);
	}
	return digest;
}

uint64_t PeepVansDigest()
{
	uint64_t digest = MixDigest(_peep_world.vans.size(), _peep_world.van_rounds.size());
	for (const auto &[id, van] : _peep_world.vans) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | (static_cast<uint64_t>(van.current) << 16) | van.halt);
		digest = MixDigest(digest, (static_cast<uint64_t>(van.driven) << 32) | (static_cast<uint64_t>(van.waited) << 16) | (van.gone ? 1 : 0) | (van.home ? 2 : 0));
		digest = MixDigest(digest, (static_cast<uint64_t>(van.place.base()) << 32) ^ van.target);
		digest = MixDigest(digest, (static_cast<uint64_t>(van.base.base()) << 32) | van.driver);
		for (const uint32_t peep : van.riders) digest = MixDigest(digest, peep);
		digest = MixDigest(digest, van.stops.size());
	}
	for (const PeepVanRound &round : _peep_world.van_rounds) {
		digest = MixDigest(digest, round.leave ^ (static_cast<uint64_t>(round.owner.base()) << 56));
		digest = MixDigest(digest, (static_cast<uint64_t>(round.start.base()) << 32) | round.place.base());
		digest = MixDigest(digest, round.base.base());
		for (const uint32_t peep : round.boards) digest = MixDigest(digest, peep);
		digest = StopsDigest(digest, round.stops);
	}
	for (const auto &[base, peak] : _peep_world.van_peaks) digest = MixDigest(digest, (static_cast<uint64_t>(base.base()) << 32) | (peak.today << 16) | peak.yesterday);
	return digest;
}

/** Drop the state of a van whose vehicle did not load, which carries nobody. The next tick deletes a van vehicle that loaded with no state. */
void AfterLoadPeepVans()
{
	for (auto it = _peep_world.vans.begin(); it != _peep_world.vans.end();) {
		const RoadVehicle *v = RoadVehicle::GetIfValid(it->first);
		const bool kept = v != nullptr && v->IsCompanyVan() && it->second.current < it->second.stops.size();
		if (!kept && !it->second.riders.empty()) SlErrorCorrupt("Peep van with riders and no vehicle");
		it = kept ? std::next(it) : _peep_world.vans.erase(it);
	}
}

void ForgetVanDriver(uint32_t peep)
{
	for (auto &[id, van] : _peep_world.vans) {
		if (van.driver == peep) van.driver = PEEP_NONE;
	}
}

void ForgetVanPeep(uint32_t peep)
{
	if (_peep_world.vans.empty() && _peep_world.van_rounds.empty()) return;
	/* The drop-offs ahead go in the retime first, which brings the stops after one left with nobody forward. */
	auto forget = [peep](std::vector<PeepVanStop> &stops, PeepVanStopKind kind) {
		for (PeepVanStop &stop : stops) {
			if (stop.kind == kind) std::erase(stop.peeps, peep);
		}
	};
	for (auto &[id, van] : _peep_world.vans) {
		std::erase(van.riders, peep);
		forget(van.stops, PeepVanStopKind::PickUp);
		RetimeDropOffs(van);
		forget(van.stops, PeepVanStopKind::DropOff);
	}
	for (PeepVanRound &round : _peep_world.van_rounds) {
		std::erase(round.boards, peep);
		forget(round.stops, PeepVanStopKind::PickUp);
		RetimeDropOffs(round);
		forget(round.stops, PeepVanStopKind::DropOff);
	}
}

/** The van out whose riders hold @p peep, invalid when none does. */
VehicleID PeepVanOf(uint32_t peep)
{
	for (const auto &[id, van] : _peep_world.vans) {
		if (Aboard(van, peep)) return id;
	}
	return VehicleID::Invalid();
}

VehicleID PeepVanDrivenBy(uint32_t peep)
{
	for (const auto &[id, van] : _peep_world.vans) {
		if (!van.gone && van.driver == peep) return id;
	}
	return VehicleID::Invalid();
}

/* The peep side: a booked driver wakes or arrives. */

/** A booked driver at home or waiting woke: one at home sets off for a stop out of sight in time, and anyone no van lists any more goes back to its day. */
void OnVanPeepWoke(uint32_t index)
{
	const std::optional<VanBooking> booking = FindVanBooking(index);
	if (!booking.has_value()) {
		ReleaseVanPeep(index);
		return;
	}
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state != PeepState::Home || IsPeepVanStopBesideHome(peep.home, booking->tile)) {
		WakeAt(index, RecheckWake(booking->due));
		return;
	}
	const ScaledTickCounter start = HomeWake(peep, booking->tile, booking->due);
	if (start > _scaled_tick_counter + 1) {
		WakeAt(index, start);
		return;
	}
	if (WalkToVan(index, booking->tile, false)) return;
	if (booking->stop != nullptr) std::erase(booking->stop->peeps, index);
	if (booking->round != nullptr) RetimeDropOffs(*booking->round);
	if (PeepVan *van = FindVan(booking->van); van != nullptr) RetimeDropOffs(*van);
	SendOn(index, peep.home, booking->destination, false, "set off");
}

/** A driver walking on a van round arrived: at its stop it gets in or waits, and anywhere else it reached the place its round was taking it. */
void OnVanPeepArrived(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	const std::optional<VanBooking> booking = FindVanBooking(index);
	if (!booking.has_value() || booking->tile != peep.target) {
		WaitForVan(index, peep.target, VanPeepWake(index));
		return;
	}
	PeepVan *van = booking->van == VehicleID::Invalid() ? nullptr : FindVan(booking->van);
	if (van != nullptr && van->current == booking->stop_index && van->halt > 0) {
		GetIn(booking->van, *van, index, booking->tile, booking->tile, "walked", false);
		DirtyVanWindows(booking->van);
		return;
	}
	WaitForVan(index, peep.target, RecheckWake(booking->due));
}

/* Planned rounds. */

/** Whether a van of road type @p rti can halt on @p tile. */
static bool VanCanHalt(TileIndex tile, const RoadTypeInfo *rti)
{
	return IsPeepVanStopTile(tile) && HasTileAnyRoadType(tile, rti->powered_roadtypes);
}

/** The road tile a van of road type @p rti halts on nearest @p from that a peep there walks to within the pick-up walk, only plain road when @p road_only, invalid when there is none. */
static TileIndex FindVanStopNear(TileIndex from, const RoadTypeInfo *rti, bool road_only = false)
{
	const int hx = TileX(from);
	const int hy = TileY(from);
	for (int d = 1; d <= static_cast<int>(PEEP_WALK_TILES); d++) {
		for (int dy = -d; dy <= d; dy++) {
			const int rest = d - std::abs(dy);
			for (const int dx : {-rest, rest}) {
				const int x = hx + dx;
				const int y = hy + dy;
				if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) continue;
				const TileIndex tile = TileXY(x, y);
				if (VanCanHalt(tile, rti) && (!road_only || IsNormalRoadTile(tile))) {
					const std::optional<uint> walk = VanWalkTicks(from, tile);
					if (walk.has_value() && *walk <= VAN_PICK_UP_WALK_TICKS) return tile;
				}
				if (rest == 0) break;
			}
		}
	}
	return INVALID_TILE;
}

/**
 * The road tile a driver who lives at @p home gets in at: one beside the building, else the nearest road within a walk it can walk to.
 * Invalid when there is none.
 */
static TileIndex FindVanPickUp(TileIndex home, const RoadTypeInfo *rti)
{
	const TileArea area = HomeArea(home);
	const int left = TileX(area.tile);
	const int top = TileY(area.tile);
	for (int y = top - 1; y <= top + static_cast<int>(area.h); y++) {
		for (int x = left - 1; x <= left + static_cast<int>(area.w); x++) {
			if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) continue;
			const TileIndex tile = TileXY(x, y);
			if (IsPeepVanStopBesideHome(home, tile) && VanCanHalt(tile, rti)) return tile;
		}
	}
	return FindVanStopNear(home, rti);
}

/** The road tile a driver who lives at @p home gets in at, invalid without the crew van or a road in walk. */
TileIndex PeepVanPickUpTile(TileIndex home)
{
	const EngineID engine = PeepVanEngine();
	if (engine == EngineID::Invalid()) return INVALID_TILE;
	const RoadTypeInfo *rti = GetRoadTypeInfo(Engine::Get(engine)->VehInfo<RoadVehicleInfo>().roadtype);
	return FindVanPickUp(home, rti);
}

/**
 * Whether a van on @p tile drives out past the road around the base at @p base, as a road piece left inside an airport or a yard does not.
 * The search stops once the road it follows plus the straight way back to the base passes #VAN_START_LINK_TILES, so it stays small.
 */
static bool VanLeavesBase(TileIndex tile, TileIndex base, RoadType roadtype)
{
	VanCourse course{roadtype, GetTileOwner(base), tile, DiagDirection::Invalid};
	course.any_way = true;
	uint settled;
	uint bound;
	return course.RoadTo(base, VAN_START_LINK_TILES, settled, bound).has_value() || bound != 0;
}

/**
 * Where vans of the depot at @p depot start and end: the depot when it is a road depot vans drive in, else the nearest straight plain road tile near
 * it that a van drives out of, the lowest tile first among the nearest.
 */
static TileIndex FindVanStart(TileIndex depot, RoadType roadtype)
{
	const RoadTypeInfo *rti = GetRoadTypeInfo(roadtype);
	/* A tram depot is a road depot tile with no road a van drives on. */
	if (IsRoadDepotTile(depot) && HasTileAnyRoadType(depot, rti->powered_roadtypes)) return depot;
	std::vector<std::pair<uint, TileIndex>> starts;
	const TileArea box = TileArea(depot, 1, 1).Expand(VAN_START_SEARCH_TILES);
	for (const TileIndex tile : box) {
		/* The start is also the van's end stop. */
		if (!IsNormalRoadTile(tile) || !VanCanHalt(tile, rti)) continue;
		if ((GetTileTrackdirBits(tile, TransportType::Road, RoadTramType::Road) & STRAIGHT_ROAD_TRACKDIRS) == TRACKDIR_BIT_NONE) continue;
		starts.emplace_back(DistanceManhattan(depot, tile), tile);
	}
	std::ranges::sort(starts);
	for (const auto &[distance, tile] : starts) {
		if (VanLeavesBase(tile, depot, roadtype)) return tile;
	}
	return INVALID_TILE;
}

/** Whether @p peep already rides a van home, is booked on one driving now, or is booked on a planned home round. */
static bool OnHomeRound(uint32_t peep)
{
	for (const auto &[id, van] : _peep_world.vans) {
		if (!van.home || van.gone) continue;
		if (Aboard(van, peep)) return true;
		for (size_t i = van.current; i < van.stops.size(); i++) {
			if (std::ranges::find(van.stops[i].peeps, peep) != van.stops[i].peeps.end()) return true;
		}
	}
	for (const PeepVanRound &round : _peep_world.van_rounds) {
		if (!round.home) continue;
		if (std::ranges::find(round.boards, peep) != round.boards.end()) return true;
		for (const PeepVanStop &stop : round.stops) {
			if (std::ranges::find(stop.peeps, peep) != stop.peeps.end()) return true;
		}
	}
	return false;
}

/** Add @p round to the planned rounds after those leaving no later. */
static void InsertRound(PeepVanRound &&round)
{
	auto it = std::ranges::upper_bound(_peep_world.van_rounds, round.leave, {}, &PeepVanRound::leave);
	_peep_world.van_rounds.insert(it, std::move(round));
}

/** Ride ticks of a driver with no walk to weigh against them. */
static constexpr ScaledTickCounter VAN_RIDE_ANY = std::numeric_limits<ScaledTickCounter>::max();

/** A driver of a time group with the road tile where it gets in or out. */
struct VanSeat {
	uint32_t peep;
	TileIndex tile;
	uint distance; ///< From the tile to the round's place.
	ScaledTickCounter ride_most; ///< The longest ride that still beats its walk, #VAN_RIDE_ANY with no walk.
	ScaledTickCounter at;        ///< Its trip's arrive-by or finish.
};

/** Add a stop of @p kind at @p tile for @p peep due at @p due, or add the peep to the last stop when that is the same. */
static void AddRoundStop(std::vector<PeepVanStop> &stops, PeepVanStopKind kind, TileIndex tile, uint32_t peep, ScaledTickCounter due)
{
	if (!stops.empty() && stops.back().tile == tile && stops.back().kind == kind) {
		stops.back().peeps.push_back(peep);
		return;
	}
	stops.push_back(PeepVanStop{tile, kind, {peep}, {}, due});
}

/** What the vans of one time group share: their company, road type, the base they serve, where they start, the door they stop at, and which way. */
struct VanGroup {
	CompanyID owner;
	RoadType roadtype;
	TileIndex base;
	TileIndex start;
	TileIndex door;    ///< The road tile a van stops at for the place, the place itself when it is the base.
	bool at_base;      ///< The place is the base, so riders get in and out where the van starts and ends.
	bool home;
};

/**
 * The longest van ride that still beats walking to @p place, for a driver living at @p home who gets in or out at @p tile and at @p door for the place:
 * the walk less the walks to the van and from the door. None when the place is past the pick-up walk.
 */
static std::optional<ScaledTickCounter> VanRideMost(TileIndex home, TileIndex tile, TileIndex place, TileIndex door)
{
	if (DistanceManhattan(home, place) > PEEP_WALK_TILES) return std::nullopt;
	const std::optional<uint> walk = VanWalkTicks(home, place);
	if (!walk.has_value() || *walk > VAN_PICK_UP_WALK_TICKS) return std::nullopt;
	const uint to_van = IsPeepVanStopBesideHome(home, tile) ? 0 : VanWalkTicks(home, tile).value_or(0);
	const uint to_door = door == place ? 0 : VanWalkTicks(place, door).value_or(0);
	return *walk > to_van + to_door ? *walk - to_van - to_door : 0;
}

/**
 * Whether a driver who gets in or out of a van of @p group at @p tile walks rather than rides even the straight leg between there and the door, which no
 * round beats. A road beside home that joins the door's road only a long way round makes the ride long. The search stops once it is past @p ride_most.
 */
static bool WalkBeatsRide(const VanGroup &group, TileIndex tile, ScaledTickCounter ride_most)
{
	if (ride_most == 0) return true;
	/* At the base the van boards and sets down where it starts. */
	const TileIndex stand = group.at_base ? group.start : group.door;
	VanCourse course{group.roadtype, group.owner, tile, DiagDirection::Invalid};
	if (group.home) course = group.at_base ? StartCourse(group.start, group.roadtype, group.owner) : VanCourse{group.roadtype, group.owner, stand, DiagDirection::Invalid};
	uint settled;
	uint bound;
	const TileIndex to = group.home ? tile : stand;
	const std::optional<std::pair<uint, DiagDirection>> ride = course.RoadTo(to, VanLongestDrive(ride_most), settled, bound);
	if (ride.has_value()) return VanLegTicks(ride->first) > ride_most;
	/* Only a turn the search does not model reaches it, timed as DriveTo times that leg. */
	if (bound == 0 && course.Links(to)) return VanLegTicks(VanFarDrive(course.at, to, bound)) > ride_most;
	return true;
}

/**
 * How long each of @p seats sits in one van of @p group, timed as PlanRound times the round. Going out a ride runs from its pick-up to the door, going
 * home from the door to its drop-off.
 */
static std::vector<ScaledTickCounter> SeatRides(const VanGroup &group, std::span<const VanSeat> seats)
{
	std::vector<ScaledTickCounter> rides(seats.size());
	VanCourse course = StartCourse(group.start, group.roadtype, group.owner);
	course.dry = true;
	/* Home, a ride starts when the van halts at the door, as going out it starts at the halt where the driver gets in. */
	ScaledTickCounter total = group.home ? VAN_HALT_TICKS : 0;
	if (group.home && !group.at_base) course.DriveTo(group.door);
	for (size_t i = 0; i < seats.size(); i++) {
		if (i == 0 || seats[i - 1].tile != seats[i].tile) total += course.DriveTo(seats[i].tile) + VAN_HALT_TICKS;
		rides[i] = total - VAN_HALT_TICKS;
	}
	if (group.home) return rides;
	total += course.DriveTo(group.at_base ? group.start : group.door);
	for (ScaledTickCounter &ride : rides) ride = total - ride;
	return rides;
}

/**
 * Drop from @p seats, in van order, each driver whose walk beats the ride its van of @p group gives, the round's other stops included, and count it in
 * @p plan. Each pass drops the one furthest over in each van, then times the vans again, until nobody left walks.
 */
static void DropRideWalkers(const VanGroup &group, std::vector<VanSeat> &seats, PeepVanPlan &plan)
{
	/* A drop moves the seats after it into other vans, so the vans before the first drop keep their times. */
	size_t from = 0;
	for (;;) {
		std::vector<bool> walks(seats.size(), false);
		bool any = false;
		for (size_t i = from - from % VAN_SEATS; i < seats.size(); i += VAN_SEATS) {
			const std::span<const VanSeat> van_seats(seats.data() + i, std::min(VAN_SEATS, seats.size() - i));
			if (std::ranges::none_of(van_seats, [](const VanSeat &seat) { return seat.ride_most != VAN_RIDE_ANY; })) continue;
			const std::vector<ScaledTickCounter> rides = SeatRides(group, van_seats);
			/* Only the one furthest over walks per pass, since its stop may be the detour that made the others' rides too long. */
			std::optional<size_t> worst;
			ScaledTickCounter worst_over = 0;
			for (size_t j = 0; j < van_seats.size(); j++) {
				if (rides[j] <= van_seats[j].ride_most || rides[j] - van_seats[j].ride_most <= worst_over) continue;
				worst = j;
				worst_over = rides[j] - van_seats[j].ride_most;
			}
			if (!worst.has_value()) continue;
			walks[i + *worst] = true;
			any = true;
		}
		if (!any) return;
		from = static_cast<size_t>(std::ranges::find(walks, true) - walks.begin());
		std::vector<VanSeat> kept;
		for (size_t i = 0; i < seats.size(); i++) {
			if (!walks[i]) {
				kept.push_back(seats[i]);
				continue;
			}
			plan.walk++;
			if (_van_trace) IConsolePrint(CC_INFO, "vanwalk,peep {},round", seats[i].peep);
		}
		seats = std::move(kept);
	}
}

/** Plan one van of @p group: @p seats in order, to its door by @p target, or home from it at @p target, never leaving before the next tick. Books its drivers. */
static void PlanRound(const VanGroup &group, ScaledTickCounter target, std::span<const VanSeat> seats)
{
	const ScaledTickCounter now = _scaled_tick_counter;
	PeepVanRound round;
	round.owner = group.owner;
	round.start = group.start;
	round.place = group.door;
	round.home = group.home;
	round.base = group.base;
	VanCourse course = StartCourse(group.start, group.roadtype, group.owner);
	ScaledTickCounter total = 0;
	if (!group.home) {
		/* Timed backwards from the door, so the van gets there 30 minutes before the first arrive-by. */
		for (const VanSeat &seat : seats) {
			if (round.stops.empty() || round.stops.back().tile != seat.tile) total += course.DriveTo(seat.tile) + VAN_HALT_TICKS;
			AddRoundStop(round.stops, PeepVanStopKind::PickUp, seat.tile, seat.peep, total);
		}
		total += course.DriveTo(group.at_base ? group.start : group.door);
	} else if (!group.at_base) {
		total = course.DriveTo(group.door);
	}
	/* A late duty or one ending now is served as soon as the van can be there, later than planned. */
	round.leave = target > total ? target - total : 0;
	if (round.leave <= now) {
		target += now + 1 - round.leave;
		round.leave = now + 1;
	}
	round.target = target;
	if (!group.home) {
		for (PeepVanStop &stop : round.stops) stop.due += round.leave;
		if (!group.at_base) {
			round.stops.push_back(PeepVanStop{group.door, PeepVanStopKind::DropOff, {}, {}, target});
			for (const VanSeat &seat : seats) round.stops.back().peeps.push_back(seat.peep);
		}
	} else {
		ScaledTickCounter due = target;
		if (group.at_base) {
			for (const VanSeat &seat : seats) round.boards.push_back(seat.peep);
		} else {
			round.stops.push_back(PeepVanStop{group.door, PeepVanStopKind::PickUp, {}, {}, target});
			for (const VanSeat &seat : seats) round.stops.back().peeps.push_back(seat.peep);
		}
		for (const VanSeat &seat : seats) {
			if (round.stops.empty() || round.stops.back().tile != seat.tile) due += course.DriveTo(seat.tile) + VAN_HALT_TICKS;
			AddRoundStop(round.stops, PeepVanStopKind::DropOff, seat.tile, seat.peep, due);
		}
	}
	/* Book the drivers: those at home wake to walk or to check, and those waiting at the place wait on for this van, or walk to its door once it is listed. */
	std::vector<uint32_t> to_door;
	for (const VanSeat &seat : seats) {
		Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.purpose == PeepPurpose::Van) continue;
		UnlinkFromWheel(seat.peep);
		peep.purpose = PeepPurpose::Van;
		if (group.home) {
			if (peep.state == PeepState::AtWork && peep.place != group.door) {
				to_door.push_back(seat.peep);
				continue;
			}
			WakeAt(seat.peep, RecheckWake(target));
			continue;
		}
		const auto stop = std::ranges::find_if(round.stops, [&](const PeepVanStop &s) { return s.tile == seat.tile && s.kind == PeepVanStopKind::PickUp; });
		WakeAt(seat.peep, HomeWake(peep, seat.tile, stop->due));
	}
	InsertRound(std::move(round));
	for (const uint32_t index : to_door) {
		const TileIndex from = _peep_world.peeps[index].place;
		SendOn(index, from, group.door, false, "to the door");
	}
}

/**
 * The road tile vans of road type @p rti stop at for @p place: the @p base itself, else plain road at or near the place.
 * A stop's bay comes last, since the vehicle whose driver the van brings can hold it for hours at a full buyer or a shut door.
 */
static TileIndex FindVanDoor(TileIndex place, TileIndex base, const RoadTypeInfo *rti)
{
	if (place == base || (IsNormalRoadTile(place) && VanCanHalt(place, rti))) return place;
	const TileIndex road = FindVanStopNear(place, rti, true);
	if (road != INVALID_TILE) return road;
	return VanCanHalt(place, rti) ? place : FindVanStopNear(place, rti);
}

/**
 * Plan van rounds for @p trips and book their drivers (DESIGN.md Drivers and company vans, Rounds).
 * Per base, drivers bound for one door with arrive-by times within 30 minutes share vans, farthest first, and drivers finishing at one door
 * within 30 minutes share vans home, nearest first. A driver going out must be at home, and one going home must wait at the place or be booked to it.
 * A driver who walks between home and the place faster than the van would take it goes its own way (WalkBeatsRide).
 * Trips out are planned first, so a home trip can take a driver booked out to its place in the same call.
 */
PeepVanPlan PlanPeepVanRounds(std::span<const PeepDriverTrip> trips)
{
	PeepVanPlan plan;
	const EngineID engine = PeepVanEngine();
	if (engine == EngineID::Invalid()) {
		plan.error = "the vehicle set's crew van is not loaded";
		return plan;
	}
	const RoadType roadtype = Engine::Get(engine)->VehInfo<RoadVehicleInfo>().roadtype;
	const RoadTypeInfo *rti = GetRoadTypeInfo(roadtype);
	/* Trips to places with one door share vans, as to two relief stops on one road. */
	struct DoorTrip {
		PeepDriverTrip trip;
		TileIndex door;
	};
	std::map<std::pair<uint32_t, uint32_t>, TileIndex> doors;
	std::vector<DoorTrip> sorted;
	sorted.reserve(trips.size());
	for (const PeepDriverTrip &trip : trips) {
		const auto [it, fresh] = doors.try_emplace(std::pair(trip.depot.base(), trip.place.base()), INVALID_TILE);
		const bool on_map = trip.depot.base() < Map::Size() && trip.place.base() < Map::Size() && IsValidTile(trip.depot) && IsValidTile(trip.place);
		if (fresh && on_map) it->second = FindVanDoor(trip.place, trip.depot, rti);
		sorted.push_back({trip, it->second});
		if (_van_trace) {
			IConsolePrint(CC_INFO, "vantrip,peep {},{},base {},{},place {},{},door {},{},at {}", trip.peep, trip.home ? "home" : "to", TileX(trip.depot), TileY(trip.depot),
					TileX(trip.place), TileY(trip.place), TileX(it->second), TileY(it->second), VanClock(trip.at));
		}
	}
	std::ranges::sort(sorted, {}, [](const DoorTrip &entry) {
		const PeepDriverTrip &trip = entry.trip;
		return std::tuple(trip.depot.base(), trip.home, entry.door.base(), trip.at, trip.peep);
	});
	for (size_t first = 0; first < sorted.size();) {
		const PeepDriverTrip &lead = sorted[first].trip;
		const TileIndex door = sorted[first].door;
		size_t end = first + 1;
		while (end < sorted.size() && sorted[end].trip.depot == lead.depot && sorted[end].door == door && sorted[end].trip.home == lead.home &&
				sorted[end].trip.at - lead.at <= VAN_GROUP_TICKS) {
			end++;
		}
		const std::span<const DoorTrip> group_trips(sorted.data() + first, end - first);
		first = end;

		/* A base is a depot of any kind or an airport, and vans of one that is no road depot start on a road near it. */
		const TileIndex start = door != INVALID_TILE ? FindVanStart(lead.depot, roadtype) : INVALID_TILE;
		if (start == INVALID_TILE) {
			plan.unreachable += static_cast<uint>(group_trips.size());
			if (plan.error.empty()) plan.error = door == INVALID_TILE ? "no road a van halts on near the place" : "no depot or road for vans near it";
			continue;
		}
		/* Only the base's own place gets the base as its door. */
		const VanGroup group{GetTileOwner(lead.depot), roadtype, lead.depot, start, door, door == lead.depot, lead.home};
		std::vector<VanSeat> seats;
		for (const DoorTrip &entry : group_trips) {
			const PeepDriverTrip &trip = entry.trip;
			if (trip.peep >= _peep_world.peeps.size() || _peep_world.peeps[trip.peep].state == PeepState::Free) {
				plan.refused++;
				continue;
			}
			const Peep &peep = _peep_world.peeps[trip.peep];
			if (peep.home == INVALID_TILE) {
				plan.refused++;
				continue;
			}
			const bool at_place = peep.state == PeepState::AtWork && peep.place == trip.place && peep.purpose != PeepPurpose::Van;
			const bool free_at_home = peep.state == PeepState::Home && peep.purpose != PeepPurpose::Van && peep.purpose != PeepPurpose::Tour &&
					peep.purpose != PeepPurpose::Family;
			const bool still_out = peep.purpose == PeepPurpose::Van && peep.target != peep.home && !OnHomeRound(trip.peep);
			const bool ready = trip.home ? (at_place || still_out) : free_at_home;
			if (!ready || std::ranges::any_of(seats, [&](const VanSeat &seat) { return seat.peep == trip.peep; })) {
				plan.refused++;
				continue;
			}
			const TileIndex tile = FindVanPickUp(peep.home, rti);
			if (tile == INVALID_TILE) {
				plan.unreachable++;
				Debug(misc, 1, "van,peep {} has no road a van reaches near home {},{}", trip.peep, TileX(peep.home), TileY(peep.home));
				continue;
			}
			const ScaledTickCounter ride_most = VanRideMost(peep.home, tile, trip.place, door).value_or(VAN_RIDE_ANY);
			if (ride_most != VAN_RIDE_ANY && WalkBeatsRide(group, tile, ride_most)) {
				plan.walk++;
				if (_van_trace) IConsolePrint(CC_INFO, "vanwalk,peep {},home {},{},place {},{}", trip.peep, TileX(peep.home), TileY(peep.home), TileX(trip.place), TileY(trip.place));
				continue;
			}
			seats.push_back({trip.peep, tile, DistanceManhattan(tile, door), ride_most, trip.at});
		}
		if (seats.empty()) continue;
		/* Out, the farthest first and back toward the place. Home, the nearest first. Stops on one tile stay together. */
		if (lead.home) {
			std::ranges::sort(seats, {}, [](const VanSeat &seat) { return std::tuple(seat.distance, seat.tile.base(), seat.peep); });
		} else {
			std::ranges::sort(seats, [](const VanSeat &a, const VanSeat &b) { return std::tuple(b.distance, a.tile.base(), a.peep) < std::tuple(a.distance, b.tile.base(), b.peep); });
		}
		DropRideWalkers(group, seats, plan);
		if (seats.empty()) continue;
		/* Timed from the drivers left aboard, since the group's lead may walk. */
		ScaledTickCounter earliest = std::numeric_limits<ScaledTickCounter>::max();
		ScaledTickCounter latest = 0;
		for (const VanSeat &seat : seats) {
			if (!IsPeepVanStopBesideHome(_peep_world.peeps[seat.peep].home, seat.tile)) plan.walkers++;
			earliest = std::min(earliest, seat.at);
			latest = std::max(latest, seat.at);
		}
		const ScaledTickCounter target = lead.home ? latest : (earliest > VAN_EARLY_TICKS ? earliest - VAN_EARLY_TICKS : 0);
		for (size_t i = 0; i < seats.size(); i += VAN_SEATS) {
			const std::span<const VanSeat> van_seats(seats.data() + i, std::min(VAN_SEATS, seats.size() - i));
			PlanRound(group, target, van_seats);
			for (const VanSeat &seat : van_seats) plan.booked.push_back(seat.peep);
			plan.rounds++;
			plan.drivers += static_cast<uint>(van_seats.size());
		}
	}
	return plan;
}

bool PeepVansRun()
{
	return PeepVanEngine() != EngineID::Invalid();
}

bool PeepVanReaches(TileIndex place, TileIndex base)
{
	const EngineID engine = PeepVanEngine();
	if (engine == EngineID::Invalid()) return false;
	const RoadType roadtype = Engine::Get(engine)->VehInfo<RoadVehicleInfo>().roadtype;
	const RoadTypeInfo *rti = GetRoadTypeInfo(roadtype);
	const TileIndex door = FindVanDoor(place, base, rti);
	const TileIndex start = door != INVALID_TILE ? FindVanStart(base, roadtype) : INVALID_TILE;
	if (start == INVALID_TILE) return false;
	const Owner owner = GetTileOwner(base);
	/* From the door first, which runs out at once on a road cut off from the base, before the long search out of the base's network. */
	const VanCourse back{roadtype, owner, door, DiagDirection::Invalid};
	return back.Links(start) && StartCourse(start, roadtype, owner).Links(door);
}

ScaledTickCounter PeepVanExtraLead(TileIndex base, TileIndex home, TileIndex place)
{
	const EngineID engine = PeepVanEngine();
	if (engine == EngineID::Invalid() || !IsValidTile(base) || !IsValidTile(home) || !IsValidTile(place)) return 0;
	const RoadType roadtype = Engine::Get(engine)->VehInfo<RoadVehicleInfo>().roadtype;
	const RoadTypeInfo *rti = GetRoadTypeInfo(roadtype);
	const TileIndex door = FindVanDoor(place, base, rti);
	const TileIndex start = door != INVALID_TILE ? FindVanStart(base, roadtype) : INVALID_TILE;
	const TileIndex pick_up = FindVanPickUp(home, rti);
	if (start == INVALID_TILE || pick_up == INVALID_TILE) return 0;
	VanCourse course = StartCourse(start, roadtype, GetTileOwner(base));
	course.dry = true;
	/* A leg longer than the most lead counts ends its search there rather than search the whole network. */
	const uint most_drive = VanLongestDrive(VAN_PLAN_LEAD_TICKS + DRIVER_PLAN_EXTRA_MOST_TICKS);
	/* The planner's cost check counts only the legs it times. */
	const PeepVanRoundStats kept = _van_round_stats;
	ScaledTickCounter round = course.DriveTo(pick_up, most_drive) + VAN_HALT_TICKS;
	round += course.DriveTo(door == base ? start : door, most_drive);
	_van_round_stats = kept;
	/* The round aims to arrive early, and a group step spares time for the other drivers' pick-ups. */
	const ScaledTickCounter lead = round + VAN_EARLY_TICKS + VAN_GROUP_TICKS;
	if (lead <= VAN_PLAN_LEAD_TICKS) return 0;
	const ScaledTickCounter extra = CeilT<ScaledTickCounter>(lead - VAN_PLAN_LEAD_TICKS, PEEP_TICKS_PER_HOUR);
	return std::min<ScaledTickCounter>(extra, DRIVER_PLAN_EXTRA_MOST_TICKS);
}

ScaledTickCounter PeepVanPlanTick(ScaledTickCounter arrive_by, ScaledTickCounter extra)
{
	const ScaledTickCounter ahead = VAN_PLAN_LEAD_TICKS + extra;
	const ScaledTickCounter lead = arrive_by > ahead ? arrive_by - ahead : 0;
	return lead - lead % VAN_GROUP_TICKS;
}

ScaledTickCounter PeepVanHomeTick(ScaledTickCounter now)
{
	return now % VAN_HOME_STEP_TICKS == 0 ? now : now + VAN_HOME_STEP_TICKS - now % VAN_HOME_STEP_TICKS;
}

/* Driver trips queued in this peep tick, planned together at its end, so no trip outlives the tick and none is saved. */
static std::vector<PeepDriverTrip> _queued_driver_trips;

void QueuePeepDriverTrip(const PeepDriverTrip &trip)
{
	_queued_driver_trips.push_back(trip);
}

void PlanQueuedDriverTrips()
{
	if (_queued_driver_trips.empty()) return;
	const auto start = std::chrono::steady_clock::now();
	std::vector<PeepDriverTrip> trips = std::move(_queued_driver_trips);
	_queued_driver_trips.clear();
	/* A driver let go earlier this tick, at midnight or with its base, keeps the wake of its own day. */
	std::erase_if(trips, [](const PeepDriverTrip &trip) {
		const Peep &peep = _peep_world.peeps[trip.peep];
		return peep.state == PeepState::Free || !peep.driver || peep.work != trip.depot;
	});
	PeepVanPlan plan = PlanPeepVanRounds(trips);
	std::ranges::sort(plan.booked);
	/* A driver no van booked goes its own way, in index order. */
	std::ranges::sort(trips, {}, &PeepDriverTrip::peep);
	for (const PeepDriverTrip &trip : trips) {
		const bool booked = _peep_world.peeps[trip.peep].purpose == PeepPurpose::Van || std::ranges::binary_search(plan.booked, trip.peep);
		if (trip.home && trip.place != trip.depot) (booked ? _peep_trip_stats.home_from_stop_van : _peep_trip_stats.home_from_stop_walked)++;
		if (!booked) OnDriverVanRefused(trip.peep, trip.home);
	}
	const double plan_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
	_van_round_stats.plans++;
	_van_round_stats.plan_us += plan_us;
	_van_round_stats.plan_max_us = std::max(_van_round_stats.plan_max_us, plan_us);
}

uint PeepVansOut(TileIndex base)
{
	return static_cast<uint>(std::ranges::count_if(_peep_world.vans, [base](const auto &entry) { return !entry.second.gone && entry.second.base == base; }));
}

/** The van crew of the base at @p base: one driver per van out at once at its busiest, over today and yesterday. */
uint PeepVanCrew(TileIndex base)
{
	const auto it = _peep_world.van_peaks.find(base);
	if (it == _peep_world.van_peaks.end()) return 0;
	return std::max(it->second.today, it->second.yesterday);
}

/** Count a van that left for the base at @p base into its peak, and mark the drivers for hiring when the van crew grows. */
static void NoteVanOut(TileIndex base)
{
	if (base == INVALID_TILE) return;
	const uint before = PeepVanCrew(base);
	PeepVanPeak &peak = _peep_world.van_peaks[base];
	peak.today = std::max(peak.today, ClampTo<uint16_t>(PeepVansOut(base)));
	if (PeepVanCrew(base) > before) MarkPeepCompanyJobs(PeepCompanyMark::Drivers);
}

void RollPeepVanPeaks()
{
	for (auto it = _peep_world.van_peaks.begin(); it != _peep_world.van_peaks.end();) {
		PeepVanPeak &peak = it->second;
		peak.yesterday = peak.today;
		peak.today = ClampTo<uint16_t>(PeepVansOut(it->first));
		if (peak.today == 0 && peak.yesterday == 0) {
			it = _peep_world.van_peaks.erase(it);
		} else {
			++it;
		}
	}
}

/** The driver at the wheel of a van leaving for the base at @p base: its lowest index driver at home off duty and driving no other van, none when nobody is. */
static uint32_t PickVanDriver(TileIndex base)
{
	const PeepRoster *roster = base != INVALID_TILE ? PeepRosterAt(DriversKey(base)) : nullptr;
	if (roster == nullptr) return PEEP_NONE;
	const ScaledTickCounter now = _scaled_tick_counter;
	uint32_t best = PEEP_NONE;
	for (const PeepSeat &seat : roster->seats) {
		if (seat.peep == PEEP_NONE || seat.peep >= best || seat.duty_end > now) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work) continue;
		if (std::ranges::any_of(_peep_world.vans, [&seat](const auto &entry) { return !entry.second.gone && entry.second.driver == seat.peep; })) continue;
		best = seat.peep;
	}
	return best;
}

std::optional<PeepVanRide> FindPeepVanRide(uint32_t peep)
{
	for (const auto &[id, van] : _peep_world.vans) {
		if (Aboard(van, peep)) return PeepVanRide{id, 0, van.target, INVALID_TILE, _peep_world.peeps[peep].target};
	}
	const std::optional<VanBooking> booking = FindVanBooking(peep);
	if (!booking.has_value()) return std::nullopt;
	if (booking->round != nullptr) return PeepVanRide{VehicleID::Invalid(), booking->round->leave, booking->round->target, booking->tile, booking->destination};
	const PeepVan *van = FindVan(booking->van);
	return PeepVanRide{booking->van, 0, van != nullptr ? van->target : booking->due, booking->tile, booking->destination};
}

/**
 * Send out the planned rounds due by @p now, from the peep tick before any peep wakes. A round whose road tile is taken, or that boards drivers
 * still on their way to it, waits a peep minute at a time, as a van waits for walkers past its halt.
 */
void StepPeepVanRounds(ScaledTickCounter now)
{
	while (!_peep_world.van_rounds.empty() && _peep_world.van_rounds.front().leave <= now) {
		PeepVanRound round = std::move(_peep_world.van_rounds.front());
		_peep_world.van_rounds.erase(_peep_world.van_rounds.begin());
		/* Every driver it listed went some other way, so no van goes out for it. */
		if (round.boards.empty() && std::ranges::all_of(round.stops, [](const PeepVanStop &stop) { return stop.peeps.empty(); })) {
			if (_van_trace) IConsolePrint(CC_INFO, "vanround,{},empty", _state_ticks.base());
			continue;
		}
		const bool blocked = round.start.base() < Map::Size() && IsNormalRoadTile(round.start) &&
				HasVehicleOnTile(round.start, VehicleType::Road, [](const Vehicle *) { return true; });
		const bool awaited = std::ranges::any_of(round.boards, [&](uint32_t index) { return ComingToBoard(index, round.place); });
		if ((blocked || awaited) && now < round.target + VAN_WAIT_TICKS) {
			const ScaledTickCounter later = now + PEEP_TICKS_PER_MINUTE - round.leave;
			for (PeepVanStop &stop : round.stops) stop.due += later;
			round.leave += later;
			InsertRound(std::move(round));
			continue;
		}
		std::string error;
		const VehicleID id = blocked ? VehicleID::Invalid() : SpawnPeepVan(round.owner, round.start, round.stops, error);
		if (id == VehicleID::Invalid()) {
			if (blocked) error = "a road vehicle stands on the start tile";
			Debug(misc, 1, "van,round from {},{} not out: {}", TileX(round.start), TileY(round.start), error);
			if (_van_trace) IConsolePrint(CC_WARNING, "vanround,{},not out,{}", _state_ticks.base(), error);
			CancelRound(round, "not out");
			continue;
		}
		PeepVan &van = _peep_world.vans[id];
		van.place = round.place;
		van.target = round.target;
		van.home = round.home;
		van.base = round.base;
		van.driver = PickVanDriver(round.base);
		NoteVanOut(round.base);
		for (const uint32_t index : round.boards) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.purpose == PeepPurpose::Van && peep.state == PeepState::AtWork && peep.place == round.place) TakeRider(id, van, index, "at start", true);
		}
		PeepVanStop start{round.place, PeepVanStopKind::PickUp, std::move(round.boards), {}, round.leave};
		MissPickUp(start, &van, round.home, round.place, "missed");
		RetimeDropOffs(van);
		/* Riders who got in at the depot get out at their own drop-offs, which list them. */
		if (_van_trace) IConsolePrint(CC_INFO, "vanround,{},out,{},{},riders {}", _state_ticks.base(), id.base(), round.home ? "home" : "to", van.riders.size());
	}
}

/** Print the planned rounds and what rounds did, for the console. */
void PrintPeepVanRounds()
{
	const PeepVanRoundStats &stats = _van_round_stats;
	const ScaledTickCounter now = _scaled_tick_counter;
	IConsolePrint(CC_INFO, "vanrounds,now {} day {},planned {},out {},boarded {},dropped {},walked on {},could not walk {},not out {}", VanClock(now), now / PEEP_TICKS_PER_DAY,
			_peep_world.van_rounds.size(), _peep_world.vans.size(), stats.boarded, stats.dropped, stats.walked_on, stats.no_walk, stats.failed);
	IConsolePrint(CC_INFO, "vancost,plans {},plan us {:.0f},plan max us {:.0f},legs {},leg states {},far legs {},turns {}", stats.plans, stats.plan_us, stats.plan_max_us, stats.legs, stats.leg_states, stats.far_legs, stats.turns);
	for (const auto &[base, peak] : _peep_world.van_peaks) {
		IConsolePrint(CC_INFO, "vancrew,base {},{},today {},yesterday {},out {}", TileX(base), TileY(base), peak.today, peak.yesterday, PeepVansOut(base));
	}
	for (const PeepVanRound &round : _peep_world.van_rounds) {
		/* A home round from the depot also lists the drivers it boards at its drop-offs. */
		size_t drivers = 0;
		for (const PeepVanStop &stop : round.stops) {
			if (stop.kind == (round.home ? PeepVanStopKind::DropOff : PeepVanStopKind::PickUp)) drivers += stop.peeps.size();
		}
		IConsolePrint(CC_INFO, "vanround,{},from {},{},place {},{},leave {} day {},target {},stops {},drivers {}", round.home ? "home" : "to", TileX(round.start),
				TileY(round.start), TileX(round.place), TileY(round.place), VanClock(round.leave), round.leave / PEEP_TICKS_PER_DAY, VanClock(round.target),
				round.stops.size(), drivers);
		for (const PeepVanStop &stop : round.stops) {
			IConsolePrint(CC_INFO, "vanstop,{},{},{},due {},peeps {}", stop.kind == PeepVanStopKind::PickUp ? "pick up" : "drop off", TileX(stop.tile), TileY(stop.tile),
					VanClock(stop.due), stop.peeps.size());
		}
	}
}
