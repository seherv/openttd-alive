/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_portboat.cpp Pilot boats and tugs: free company ships that bring a big ship from anchor to its berth (docs/design/ports.md Build plan step 4). */

#include "../stdafx.h"
#include "peep_portboat.h"
#include "peep_internal.h"
#include "../company_base.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../ship.h"
#include "../ship_depth.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../tile_track_func.h"
#include "../vehicle_func.h"
#include "../water_map.h"
#include "../debug.h"
#include "../sl/saveload_common.h"

#include "../safeguards.h"

/** The ship set's local ids of the pilot boat and the harbour tug, never on sale. */
static constexpr uint16_t PILOT_BOAT_LOCAL_ID = 30;
static constexpr uint16_t TUG_LOCAL_ID = 31;
/** A ship this many quay tiles long or more takes a pilot and tugs (default). */
static constexpr uint BIG_SHIP_TILES = 3;
/** How far from a station its pilot station and tug base can lie, in Manhattan tiles, as for crew boats. */
static constexpr uint PORT_BOAT_REACH_TILES = 64;
/*
 * A port's posts: 2 pilots, so one is on hand while the other brings a ship in, and 2 tugs of 2 crew, the pair one big ship needs (default). One escort
 * runs at a time, so big ships take turns.
 */
static constexpr uint PILOT_POSTS = 2;
static constexpr uint TUGS = 2;
static constexpr uint TUG_CREW = 2;
static constexpr uint TUGS_PER_ESCORT = 2;
/** The speed a ship with tugs alongside keeps, about 6 knots, in the ship speed unit of 0.5 km/h. */
static constexpr uint ESCORT_PACE = 22;
/** Masks of the tick counter that time the steps of a ship's turn on the spot: a lone ship's, and 4 times slower while the tugs swing it. */
static constexpr uint LONE_TURN_MASK = 7;
static constexpr uint ESCORT_TURN_MASK = 31;
/** A ship held at anchor this long for boats that never came, such as boats stuck behind a lock, comes in alone. */
static constexpr uint16_t ESCORT_GIVE_UP_TICKS = 3 * 60 * PEEP_TICKS_PER_MINUTE;
/** Pixels a boat moves a tick toward its place by the ship. */
static constexpr int PLACE_GLIDE = 2;
/**
 * How far out across a big ship's centre line a boat turns away from it: the box of its new heading reaches a tile
 * each way and stops short of the hull's 3 px half beam (Ship::UpdateDeltaXY).
 */
static constexpr int TURN_CLEAR_ACROSS = TILE_SIZE + 3;
/** World units from a big hull's centre line within which a boat lies inside the hull, for the tug scene's check. */
static constexpr int HULL_HALF_BEAM = 6;

/** World x, y steps of each #Direction, N first. */
static constexpr std::array<std::pair<int, int>, 8> DIRECTION_STEPS = {{{-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}}};

static PeepPortBoat *FindBoat(VehicleID id)
{
	auto it = _peep_world.port_boats.find(id);
	return it == _peep_world.port_boats.end() ? nullptr : &it->second;
}

static PeepEscort *FindEscort(VehicleID ship)
{
	auto it = _peep_world.escorts.find(ship);
	return it == _peep_world.escorts.end() ? nullptr : &it->second;
}

bool IsPeepPortBoat(VehicleID id)
{
	return _peep_world.port_boats.contains(id);
}

/** Whether @p v is big enough to take a pilot and tugs. */
static bool IsBigShip(const Ship *v)
{
	return !v->IsCompanyVan() && ShipLengthTiles(v) >= BIG_SHIP_TILES;
}

/** Whether @p st has a quay or pier, so it gets pilots and tugs. */
static bool HasQuays(const Station *st)
{
	if (st->ship_station.tile == INVALID_TILE) return false;
	for (const TileIndex tile : st->ship_station) {
		if (IsDockTile(tile) && GetStationIndex(tile) == st->index && IsDockPiece(tile)) return true;
	}
	return false;
}

uint PeepStationPortBoatPosts(const Station *st)
{
	return HasQuays(st) ? PILOT_POSTS + TUGS * TUG_CREW : 0;
}

/** Whether @p v still makes the call its escort serves: it holds a berth at the escort's station and sails for it. */
static bool CallGoesOn(const Ship *v, const PeepEscort &escort)
{
	return v->berth_station == escort.station && v->berth_tile != INVALID_TILE && v->current_order.IsType(OT_GOTO_STATION) &&
			v->current_order.GetDestination() == escort.station && !v->vehstatus.Any({VehState::Stopped, VehState::Crashed});
}

/**
 * Where the boat at @p place lies by @p ship: the tugs on the side away from the quay, at bow and stern, the pilot boat
 * astern, off the quarter on that side while the ship holds a quay or pier.
 */
static Point PlaceBy(const Ship *ship, PeepPortBoatPlace place)
{
	auto [fx, fy] = DIRECTION_STEPS[to_underlying(ship->rotation)];
	auto on_map = [](int x, int y) -> Point { return {Clamp<int>(x, 0, Map::MaxX() * TILE_SIZE), Clamp<int>(y, 0, Map::MaxY() * TILE_SIZE)}; };
	const int half = static_cast<int>(ShipLengthTiles(ship) * TILE_SIZE / 2);
	int sx = -fy;
	int sy = fx;
	const bool berthing = ship->berth_len > 0 && IsValidDiagDirection(ship->berth_side);
	if (berthing) {
		/* The tugs keep to the ship's heading, or they lie inside a hull sailing across the quay's axis. A big ship
		 * turns a tile out from its quay, so the bow tug stays off the deck. */
		const auto [qx, qy] = DIRECTION_STEPS[to_underlying(DiagDirToDir(ship->berth_side))];
		if (sx * qx + sy * qy > 0) {
			sx = -sx;
			sy = -sy;
		}
	}
	/* A step on a world diagonal covers more ground than one along an axis. */
	const bool along_axis = fx == 0 || fy == 0;
	const int num = along_axis ? 1 : 5;
	const int den = along_axis ? 1 : 7;
	int along = -(half + 6);
	/* The next ship along the quay moors on the hull line astern, so the pilot boat keeps clear of that hull's beam. */
	int side = berthing ? 12 : 0;
	if (place != PeepPortBoatPlace::PilotAstern) {
		/* A fifth of the length in from each end, where the hull is full beam and hides a tug's waterline behind it. */
		const int reach = half * 3 / 5;
		along = place == PeepPortBoatPlace::TugBow ? reach : -reach;
		side = 8;
	}
	return on_map(ship->x_pos + (fx * along + sx * side) * num / den, ship->y_pos + (fy * along + sy * side) * num / den);
}

/** Move @p boat by @p dx, @p dy, off any track, facing @p ship's way, and keep it level with @p ship. */
static void SlideBeside(Ship *boat, const Ship *ship, int dx, int dy)
{
	/* Parallel to the hull, the boat's box lies beside the hull's: across it, a short ship's box reaches over the hull. */
	const Direction facing = ship->rotation;
	const bool turned = boat->rotation != facing;
	boat->direction = facing;
	boat->rotation = facing;
	boat->rotation_x_pos = boat->x_pos + dx;
	boat->rotation_y_pos = boat->y_pos + dy;
	boat->x_pos += dx;
	boat->y_pos += dy;
	boat->z_pos = ship->z_pos;
	boat->tile = TileVirtXY(boat->x_pos, boat->y_pos);
	boat->progress = 0;
	if (turned) boat->UpdateDeltaXY();
	if (dx != 0 || dy != 0 || turned) {
		boat->UpdatePosition();
		boat->UpdateViewport(true, turned);
	}
}

/** Move @p boat toward its place by @p ship. @return Whether it lies at its place. */
static bool GlideToPlace(Ship *boat, const Ship *ship, PeepPortBoatPlace place)
{
	const Point target = PlaceBy(ship, place);
	const int dx = Clamp(target.x - boat->x_pos, -PLACE_GLIDE, PLACE_GLIDE);
	const int dy = Clamp(target.y - boat->y_pos, -PLACE_GLIDE, PLACE_GLIDE);
	const bool there = dx == target.x - boat->x_pos && dy == target.y - boat->y_pos;
	SlideBeside(boat, ship, dx, dy);
	boat->cur_speed = there ? ship->cur_speed : ESCORT_PACE;
	return there;
}

/** The ship depot of @p owner nearest @p st within #PORT_BOAT_REACH_TILES on the water of @p from, lowest index on a tie, or INVALID_TILE. */
static TileIndex FindPortBoatBase(const Station *st, CompanyID owner, TileIndex from)
{
	TileIndex best = INVALID_TILE;
	uint best_distance = PORT_BOAT_REACH_TILES + 1;
	const uint8_t need = std::max(ShipEngineDepthNeed(PeepShipSetEngine(PILOT_BOAT_LOCAL_ID, 1)), ShipEngineDepthNeed(PeepShipSetEngine(TUG_LOCAL_ID, 0)));
	for (const Depot *depot : Depot::Iterate()) {
		if (!IsShipDepotTile(depot->xy) || GetTileOwner(depot->xy) != owner) continue;
		const uint distance = DistanceManhattan(depot->xy, st->xy);
		if (distance >= best_distance || !TilesShareWater(depot->xy, from, need)) continue;
		best = GetShipDepotNorthTile(depot->xy);
		best_distance = distance;
	}
	return best;
}

/** Escorts @p st runs at once: as many as its pilots and tug crews on shift can man, at least one, or the test command's count. Returns nullopt with nobody hired. */
static std::optional<uint> EscortsOnShift(const Station *st)
{
	for (const StationID key : {st->index, StationID::Invalid()}) {
		const auto test = _peep_world.port_escorts_test.find(key);
		if (test != _peep_world.port_escorts_test.end()) return test->second;
	}
	const auto counted = _peep_world.stations.find(st->index);
	if (counted == _peep_world.stations.end()) return std::nullopt;
	const auto workplace = _peep_world.buildings.find(counted->second.tile);
	if (workplace == _peep_world.buildings.end() || workplace->second.workers == 0) return std::nullopt;
	const uint64_t share = PeepStationStaffShare(st->index);
	const uint pilots = static_cast<uint>((PILOT_POSTS * share + PEEP_STAFF_SHARE_FULL / 2) / PEEP_STAFF_SHARE_FULL);
	const uint tugs = static_cast<uint>((TUGS * share + PEEP_STAFF_SHARE_FULL / 2) / PEEP_STAFF_SHARE_FULL);
	/* At least one, so a port short of staff serves its big ships in turn rather than holding them for good. */
	return std::max(1u, std::min(pilots, tugs / TUGS_PER_ESCORT));
}

/** Whether @p index pilots a ship in now. */
static bool IsPilotOut(uint32_t index)
{
	return std::ranges::any_of(_peep_world.escorts, [index](const auto &entry) { return entry.second.pilot == index; });
}

/** The worker of @p st at work there with the lowest index and no ship to pilot already, or PEEP_NONE. */
static uint32_t PickPilot(const Station *st)
{
	const auto counted = _peep_world.stations.find(st->index);
	if (counted == _peep_world.stations.end()) return PEEP_NONE;
	const auto workplace = _peep_world.buildings.find(counted->second.tile);
	if (workplace == _peep_world.buildings.end()) return PEEP_NONE;
	std::vector<uint32_t> workers = ListMembers(workplace->second.first_worker, &Peep::next_worker);
	std::ranges::sort(workers);
	for (const uint32_t index : workers) {
		if (_peep_world.peeps[index].state == PeepState::AtWork && !IsPilotOut(index)) return index;
	}
	return PEEP_NONE;
}

/** How far @p boat lies from @p ship's centre along its heading and across it, in px on a heading along a map axis. */
static std::pair<int, int> OffsetFromShip(const Ship *ship, const Ship *boat)
{
	const auto [fx, fy] = DIRECTION_STEPS[to_underlying(ship->rotation)];
	const int dx = boat->x_pos - ship->x_pos;
	const int dy = boat->y_pos - ship->y_pos;
	return {dx * fx + dy * fy, dx * -fy + dy * fx};
}

/**
 * The heading along a map axis from big ship @p ship toward its @p boat: across the hull for a boat off the hull line,
 * else astern.
 */
static DiagDirection AwayFromShip(const Ship *ship, const Ship *boat)
{
	const auto [fx, fy] = DIRECTION_STEPS[to_underlying(ship->rotation)];
	const int across = OffsetFromShip(ship, boat).second;
	const int ax = across == 0 ? -fx : across > 0 ? -fy : fy;
	const int ay = across == 0 ? -fy : across > 0 ? fx : -fx;
	/* On a corner heading both steps lead away from the hull. */
	if (ax != 0) return ax > 0 ? DiagDirection::SW : DiagDirection::NE;
	return ay > 0 ? DiagDirection::SE : DiagDirection::NW;
}

/**
 * Whether @p boat turned toward @p heading gets a stock sort box (Ship::UpdateDeltaXY) that overlaps the hull of @p ship
 * or of a ship at @p ship's berth station, while the boat is off that hull's centre line. The viewport sorter then
 * compares box centres, which can draw the boat over a hull in front of it.
 */
static bool TurnReachesOverHull(const Ship *ship, const Ship *boat, DiagDirection heading)
{
	/* Half sizes. A boat's box is a tile long along its heading, a ship's as long as its hull, both 6 px across. */
	const bool boat_along_x = DiagDirToAxis(heading) == Axis::X;
	const int boat_half_x = boat_along_x ? TILE_SIZE / 2 : 3;
	const int boat_half_y = boat_along_x ? 3 : TILE_SIZE / 2;
	const auto reaches = [&](const Ship *hull) {
		/* A boat on a hull's centre line sorts right by centres. A corner-heading ship's small point box sorts the stock way, so skip it. */
		if (!IsDiagonalDirection(hull->rotation) || OffsetFromShip(hull, boat).second == 0) return false;
		const int half = std::max<int>(TILE_SIZE, ShipLengthTiles(hull) * TILE_SIZE / 2);
		const bool hull_along_x = DiagDirToAxis(DirToDiagDir(hull->rotation)) == Axis::X;
		const int hull_half_x = hull_along_x ? half : 3;
		const int hull_half_y = hull_along_x ? 3 : half;
		const bool overlap_x = std::abs(boat->x_pos - hull->x_pos) < boat_half_x + hull_half_x;
		return overlap_x && std::abs(boat->y_pos - hull->y_pos) < boat_half_y + hull_half_y;
	};
	if (reaches(ship)) return true;
	/* The ship moored next along the quay lies on the same line astern. The pilot boat waits 12 px off that line, beside its hull. */
	const Station *st = Station::GetIfValid(ship->berth_station);
	if (st == nullptr) return false;
	return std::ranges::any_of(st->berth_ships, [&](VehicleID id) { return id != ship->index && reaches(Ship::Get(id)); });
}

/** Whether a ship can sail into @p tile heading @p dir, as on open water or a buoy. */
static bool ShipCanEnter(TileIndex tile, DiagDirection dir)
{
	if (!IsValidTile(tile)) return false;
	const TrackdirBits trackdirs = GetTileTrackdirBits(tile, TransportType::Water, 0, ReverseDiagDir(dir));
	return HasTrackdir(trackdirs, DiagDirToDiagTrackdir(dir));
}

/** Where @p boat beside big ship @p ship ends its slide out across the hull, kept on the map (#TURN_CLEAR_ACROSS). */
static Point SlideOutEnd(const Ship *ship, const Ship *boat)
{
	const auto [fx, fy] = DIRECTION_STEPS[to_underlying(ship->rotation)];
	const int across = OffsetFromShip(ship, boat).second;
	const int out = across > 0 ? TURN_CLEAR_ACROSS - across : -TURN_CLEAR_ACROSS - across;
	return {Clamp<int>(boat->x_pos - fy * out, 0, Map::MaxX() * TILE_SIZE), Clamp<int>(boat->y_pos + fx * out, 0, Map::MaxY() * TILE_SIZE)};
}

/** Whether the depot @p boat came out of still stands as its owner's, with its north tile where the boat came out. */
static bool DepotStands(const Ship *boat, const PeepPortBoat &state)
{
	return IsShipDepotTile(state.depot) && GetShipDepotNorthTile(state.depot) == state.depot && GetTileOwner(state.depot) == boat->owner;
}

/** @p boat heads back to its depot from where it lies, and its own pathfinding takes over, or it first slides clear of its ship's hull. */
static void SendBoatHome(Ship *boat, PeepPortBoat &state)
{
	if (state.gone || state.leg == PeepPortBoatLeg::Home) return;
	const bool beside = state.leg == PeepPortBoatLeg::Alongside || state.leg == PeepPortBoatLeg::Clear;
	const Ship *ship = Ship::GetIfValid(state.ship);
	/*
	 * Beside its ship it lay off any track. It turns on the spot to sail away from the hull, or along its tile's axis on
	 * the nearest heading when no water lies that way. Then it drifts back to the centre line (ShipGlidesBackToTrack).
	 * Drifting back across a tug's own row takes it into a moored hull, since the hull lies on that row too.
	 */
	DiagDirection heading = DirToDiagDir(IsDiagonalDirection(boat->rotation) ? boat->rotation : ChangeDir(boat->rotation, DirDiff::Left45));
	if (beside && ship != nullptr && IsBigShip(ship)) {
		const DiagDirection away = AwayFromShip(ship, boat);
		const TileIndex out = TileAddByDiagDir(boat->tile, away);
		if (ShipCanEnter(out, away)) {
			const Point end = SlideOutEnd(ship, boat);
			const TileIndex end_tile = TileVirtXY(end.x, end.y);
			const bool at_end = end.x == boat->x_pos && end.y == boat->y_pos;
			/* The slide end lies on the boat's own tile or the next tile out, except when clamping to the map edge moved it. */
			if (!at_end && (end_tile == boat->tile || end_tile == out) && TurnReachesOverHull(ship, boat, away)) {
				if (state.leg != PeepPortBoatLeg::Clear) Debug(misc, 3, "[escort] boat {} clear,tile {}_{}", boat->index, TileX(boat->tile), TileY(boat->tile));
				state.leg = PeepPortBoatLeg::Clear;
				return;
			}
			heading = away;
		}
	}
	state.leg = PeepPortBoatLeg::Home;
	state.ship = VehicleID::Invalid();
	if (beside) {
		boat->direction = DiagDirToDir(heading);
		boat->rotation_x_pos = boat->x_pos;
		boat->rotation_y_pos = boat->y_pos;
		boat->state = AxisToTrackBits(DiagDirToAxis(heading));
		boat->cur_speed = 0;
		boat->subspeed = 0;
		boat->cached_path.clear();
		boat->UpdateDeltaXY();
		boat->UpdatePosition();
		boat->UpdateViewport(true, true);
		if (!ShipCanEnter(boat->tile, heading)) {
			/* Pushed over a quay deck or the shore, where no track leads home. */
			state.gone = true;
			Debug(misc, 3, "[escort] boat {} gone,off water,tile {}_{}", boat->index, TileX(boat->tile), TileY(boat->tile));
			return;
		}
	}
	if (!DepotStands(boat, state)) {
		state.gone = true;
		Debug(misc, 3, "[escort] boat {} gone,no depot", boat->index);
		return;
	}
	boat->current_order.MakeGoToDepot(GetDepotIndex(state.depot), {});
	boat->SetDestTile(state.depot);
	Debug(misc, 3, "[escort] boat {} home,tile {}_{}", boat->index, TileX(boat->tile), TileY(boat->tile));
}

/** End @p ship's escort: its boats head home, and with @p alone it comes in alone for the rest of this call. */
static void EndEscort(VehicleID ship, bool alone, std::string_view why)
{
	PeepEscort *escort = FindEscort(ship);
	if (escort == nullptr) return;
	for (const VehicleID id : escort->boats) {
		Ship *boat = Ship::GetIfValid(id);
		PeepPortBoat *state = FindBoat(id);
		if (boat != nullptr && state != nullptr) SendBoatHome(boat, *state);
	}
	Debug(misc, 3, "[escort] end ship {} station {} tick {} {}{}", ship, escort->station, _state_ticks.base(), why, alone ? ",alone" : "");
	if (alone) {
		escort->boats.fill(VehicleID::Invalid());
		escort->pilot = PEEP_NONE;
		escort->alone = true;
		escort->ready = false;
		return;
	}
	_peep_world.escorts.erase(ship);
}

/** Start an escort for big ship @p v with a berth at @p st: none when it comes in alone, else boats sent out, or nothing yet while short of staff. */
static void StartEscort(Ship *v, const Station *st)
{
	const std::optional<uint> on_shift = EscortsOnShift(st);
	const EngineID pilot_engine = PeepShipSetEngine(PILOT_BOAT_LOCAL_ID, 1);
	const EngineID tug_engine = PeepShipSetEngine(TUG_LOCAL_ID, 0);
	/* A ship that claimed its stretch from the quay's own water has no room to wait for boats there. */
	const bool on_mooring_water = IsDockingTile(v->tile);
	const auto come_alone = [&](TileIndex depot) {
		PeepEscort &escort = _peep_world.escorts[v->index];
		escort.station = st->index;
		escort.alone = true;
		Debug(misc, 3, "[escort] alone ship {} station {} tick {} depot {} staff {} docking {}", v->index, st->index, _state_ticks.base(), depot != INVALID_TILE ? 1 : 0,
				on_shift.has_value() ? 1 : 0, on_mooring_water ? 1 : 0);
	};
	if (pilot_engine == EngineID::Invalid() || tug_engine == EngineID::Invalid() || !on_shift.has_value() || on_mooring_water) {
		come_alone(INVALID_TILE);
		return;
	}
	const uint running = static_cast<uint>(std::ranges::count_if(_peep_world.escorts, [st](const auto &entry) { return entry.second.station == st->index && !entry.second.alone; }));
	if (running >= *on_shift) return;
	/* Big ships still sailing for a stretch take the boats in the order they joined the wait, ties to the lower index. */
	for (const VehicleID id : st->berth_ships) {
		const Ship *u = Ship::Get(id);
		if (u == v || !IsBigShip(u) || u->berth_tile == INVALID_TILE || u->berth_len == 0 || !u->current_order.IsType(OT_GOTO_STATION) || FindEscort(id) != nullptr) continue;
		if (u->berth_wait < v->berth_wait || (u->berth_wait == v->berth_wait && u->index < v->index)) return;
	}
	/* The depot walk comes last, since a ship waiting its turn asks every tick. */
	const TileIndex depot = FindPortBoatBase(st, v->owner, v->tile);
	if (depot == INVALID_TILE) {
		come_alone(depot);
		return;
	}
	PeepEscort escort;
	escort.station = st->index;
	escort.pilot = PickPilot(st);
	std::string error;
	for (uint place = 0; place < to_underlying(PeepPortBoatPlace::End); place++) {
		const bool pilot = place == to_underlying(PeepPortBoatPlace::PilotAstern);
		Ship *boat = SpawnPeepCompanyShip(pilot ? pilot_engine : tug_engine, v->owner, depot, error);
		if (boat == nullptr) break;
		PeepPortBoat &state = _peep_world.port_boats[boat->index];
		state.ship = v->index;
		state.depot = depot;
		state.place = static_cast<PeepPortBoatPlace>(place);
		boat->SetDestTile(v->tile);
		escort.boats[place] = boat->index;
	}
	_peep_world.escorts[v->index] = escort;
	Debug(misc, 3, "[escort] start ship {} station {} tick {} depot {}_{} pilot {} boats {} {} {}", v->index, st->index, _state_ticks.base(), TileX(depot), TileY(depot),
			escort.pilot == PEEP_NONE ? -1 : static_cast<int64_t>(escort.pilot), escort.boats[0], escort.boats[1], escort.boats[2]);
	if (!error.empty()) EndEscort(v->index, true, error);
}

/** Hold @p v where it lies and log the speed it stops from, which its braking for the anchorage keeps at a crawl. */
static void HoldShip(Ship *v)
{
	if (v->cur_speed > 0) Debug(misc, 3, "[escort] stop ship {} speed {} tick {}", v->index, v->cur_speed, _state_ticks.base());
	v->cur_speed = 0;
	v->subspeed = 0;
}

bool PeepShipHeldForEscort(Ship *v)
{
	PeepEscort *escort = _peep_world.escorts.empty() ? nullptr : FindEscort(v->index);
	if (escort != nullptr && !CallGoesOn(v, *escort)) {
		EndEscort(v->index, false, "call over");
		escort = nullptr;
	}
	if (v->berth_tile == INVALID_TILE || v->berth_len == 0 || !v->current_order.IsType(OT_GOTO_STATION) || !IsBigShip(v)) return false;
	Station *st = Station::GetIfValid(v->berth_station);
	if (st == nullptr) return false;
	if (escort == nullptr) {
		/* When it leaves another berth, it sails clear of that quay's water before it lies off for its boats. */
		if (IsDockingTile(v->tile) && !IsShipDestinationTile(v->tile, st->index)) return false;
		/* Nor does it lie off in a lock or on an aqueduct, a bank or a depot. */
		if (!IsDockingTile(v->tile) && !IsWaterTile(v->tile)) return false;
		StartEscort(v, st);
		escort = FindEscort(v->index);
		if (escort == nullptr) {
			/* Short of pilots or tugs: it waits its turn. */
			HoldShip(v);
			return true;
		}
	}
	if (escort->alone || escort->ready) return false;
	HoldShip(v);
	const bool all_there = std::ranges::all_of(escort->boats, [](VehicleID id) {
		const PeepPortBoat *state = FindBoat(id);
		const Ship *boat = Ship::GetIfValid(id);
		return state != nullptr && boat != nullptr && state->leg == PeepPortBoatLeg::Alongside && boat->rotation == Ship::Get(state->ship)->rotation &&
				PlaceBy(Ship::Get(state->ship), state->place).x == boat->x_pos && PlaceBy(Ship::Get(state->ship), state->place).y == boat->y_pos;
	});
	if (all_there) {
		escort->ready = true;
		Debug(misc, 3, "[escort] board ship {} station {} tick {} pilot {} waited {}", v->index, escort->station, _state_ticks.base(),
				escort->pilot == PEEP_NONE ? -1 : static_cast<int64_t>(escort->pilot), escort->wait);
		return false;
	}
	if (++escort->wait >= ESCORT_GIVE_UP_TICKS) {
		EndEscort(v->index, true, "boats late");
		return false;
	}
	return true;
}

/** Whether big ship @p v sailing for @p st will lie off it for a pilot and tugs, so it brakes for the anchorage, not its berth. */
bool PeepShipBrakesForEscort(const Ship *v, const Station *st)
{
	if (v->IsCompanyVan() || !IsBigShip(v) || !HasQuays(st)) return false;
	if (v->berth_station == st->index && v->berth_tile != INVALID_TILE && v->berth_len == 0) return false;
	const PeepEscort *escort = _peep_world.escorts.empty() ? nullptr : FindEscort(v->index);
	if (escort != nullptr) return !escort->alone && !escort->ready;
	/* On its own quay's water it comes in alone, and it holds nowhere but open water (PeepShipHeldForEscort). */
	if (IsShipDestinationTile(v->tile, st->index)) return false;
	if (PeepShipSetEngine(PILOT_BOAT_LOCAL_ID, 1) == EngineID::Invalid() || PeepShipSetEngine(TUG_LOCAL_ID, 0) == EngineID::Invalid()) return false;
	return EscortsOnShift(st).has_value() && FindPortBoatBase(st, v->owner, v->tile) != INVALID_TILE;
}

/** Points along @p v's hull from stern to bow, 2 px apart, kept on the map. */
static std::vector<Point> HullPoints(const Ship *v)
{
	const auto [fx, fy] = DIRECTION_STEPS[to_underlying(v->rotation)];
	const bool along_axis = fx == 0 || fy == 0;
	/* The drawn hull ends a little short of its tiles. */
	const int half = static_cast<int>(ShipLengthTiles(v) * TILE_SIZE / 2) - 2;
	std::vector<Point> points;
	for (int t = -half; t <= half; t += 2) {
		const int step = along_axis ? t : t * 5 / 7;
		points.push_back({Clamp<int>(v->x_pos + fx * step, 0, Map::MaxX() * TILE_SIZE), Clamp<int>(v->y_pos + fy * step, 0, Map::MaxY() * TILE_SIZE)});
	}
	return points;
}

/** Whether a quay or pier piece of @p station lies on or beside the tile under one of @p hull's points. */
static bool HullNearPiece(const std::vector<Point> &hull, StationID station)
{
	for (const Point &point : hull) {
		const TileIndex tile = TileVirtXY(point.x, point.y);
		for (int dx = -1; dx <= 1; dx++) {
			for (int dy = -1; dy <= 1; dy++) {
				const TileIndex near = TileAddWrap(tile, dx, dy);
				if (near != INVALID_TILE && IsDockPieceTile(near) && GetStationIndex(near) == station) return true;
			}
		}
	}
	return false;
}

/**
 * Log a frame where long ship @p v lies over a quay, a pier or the shore, under tow, gliding to moor or leaving the
 * quay or pier it last moored at, or over a ship moored where it glides to moor, for tools/tugs/check.py.
 */
void PeepCheckShipHull(const Ship *v)
{
	if (GetDebugLevel(DebugLevelID::misc) < 3 || v->IsCompanyVan() || v->current_order.IsType(OT_LOADING)) return;
	/* Ships of 2 tiles glide and turn off quays as big ships do, so their hulls are checked too. */
	if (ShipLengthTiles(v) < SHIP_SIDEWAYS_TILES) return;
	const PeepEscort *escort = _peep_world.escorts.empty() ? nullptr : FindEscort(v->index);
	Point target;
	Axis along;
	const bool arriving = (escort != nullptr && escort->ready) || ShipMooringTarget(v, target, along);
	const std::vector<Point> hull = HullPoints(v);
	if (!arriving && (v->berth_station != StationID::Invalid() || !HullNearPiece(hull, v->last_station_visited))) return;
	for (const Point &point : hull) {
		const TileIndex tile = TileVirtXY(point.x, point.y);
		/* A canal's flat bank does not count: two tiles of canal are too narrow for a long hull's corner anywhere. */
		/* A buoy or a classic dock's water part is water a ship sails on. */
		const bool on_station = IsTileType(tile, TileType::Station) && !IsBuoy(tile) && !(IsDockTile(tile) && IsDockWaterPart(tile));
		if (!on_station && !IsCoastTile(tile)) continue;
		/* A shore tile is half water, so only a point toward its middle lies on the beach. */
		const auto inner = [](int at) { return (at & (TILE_SIZE - 1)) >= 4 && (at & (TILE_SIZE - 1)) < 12; };
		if (IsCoastTile(tile) && !(inner(point.x) && inner(point.y))) continue;
		Debug(misc, 3, "[escort] hull over ship {} tile {}_{} tick {} at {} {} dir {}", v->index, TileX(tile), TileY(tile), _state_ticks.base(), v->x_pos, v->y_pos,
				to_underlying(v->rotation));
		return;
	}
	/* Ships sail through each other anywhere, so only a glide onto a berth must keep clear of the ships moored there. */
	if (!arriving) return;
	const Station *st = Station::GetIfValid(v->berth_station);
	if (st == nullptr) return;
	for (const VehicleID id : st->berth_ships) {
		const Ship *u = Ship::Get(id);
		if (u == v || !u->current_order.IsType(OT_LOADING)) continue;
		const std::vector<Point> moored = HullPoints(u);
		for (const Point &a : hull) {
			for (const Point &b : moored) {
				if (std::abs(a.x - b.x) > 3 || std::abs(a.y - b.y) > 3) continue;
				Debug(misc, 3, "[escort] hull over ship {} moored {} tick {} at {} {} dir {}", v->index, u->index, _state_ticks.base(), v->x_pos, v->y_pos, to_underlying(v->rotation));
				return;
			}
		}
	}
}

uint PeepEscortPace(const Ship *v)
{
	if (_peep_world.escorts.empty()) return UINT_MAX;
	const PeepEscort *escort = FindEscort(v->index);
	return escort != nullptr && escort->ready ? ESCORT_PACE : UINT_MAX;
}

uint PeepShipTurnMask(const Ship *v)
{
	if (_peep_world.escorts.empty()) return LONE_TURN_MASK;
	const PeepEscort *escort = FindEscort(v->index);
	return escort != nullptr && escort->ready ? ESCORT_TURN_MASK : LONE_TURN_MASK;
}

PeepEscortState PeepEscortStateOf(const Ship *v)
{
	if (v->berth_tile == INVALID_TILE || v->berth_len == 0 || !v->current_order.IsType(OT_GOTO_STATION) || !IsBigShip(v)) return PeepEscortState::None;
	const PeepEscort *escort = FindEscort(v->index);
	/* With no record yet it waits its turn, unless it still sails over water where it never holds. */
	if (escort == nullptr) return IsDockingTile(v->tile) || !IsWaterTile(v->tile) ? PeepEscortState::None : PeepEscortState::WaitingPilot;
	if (escort->alone) return PeepEscortState::None;
	return escort->ready ? PeepEscortState::UnderTow : PeepEscortState::WaitingPilot;
}

/** The ship code moored @p v at its berth (MoorShip), so its tugs and pilot boat go home, the pilot aboard the boat. */
void OnPeepEscortedShipMoored(Ship *v)
{
	if (FindEscort(v->index) != nullptr) EndEscort(v->index, false, "moored");
}

/**
 * Log a frame where @p boat, beside its ship or on its way home, lies inside the hull of a big ship moored on a map
 * axis, for tools/tugs/check.py.
 */
static void CheckBoatClearOfHulls(const Ship *boat)
{
	for (const Ship *ship : Ship::Iterate()) {
		if (!IsBigShip(ship) || !ship->current_order.IsType(OT_LOADING) || !IsDiagonalDirection(ship->rotation)) continue;
		const auto [along, across] = OffsetFromShip(ship, boat);
		const int half = static_cast<int>(ShipLengthTiles(ship) * TILE_SIZE / 2);
		if (std::abs(along) > half || std::abs(across) >= HULL_HALF_BEAM) continue;
		Debug(misc, 3, "[escort] boat {} in hull ship {} tick {} at {} {}", boat->index, ship->index, _state_ticks.base(), boat->x_pos, boat->y_pos);
		return;
	}
}

PeepCompanyShipAction StepPeepPortBoat(Ship *v)
{
	PeepPortBoat *state = FindBoat(v->index);
	if (state == nullptr || state->gone) {
		delete v;
		return PeepCompanyShipAction::Gone;
	}
	if (state->leg == PeepPortBoatLeg::Clear) {
		SendBoatHome(v, *state);
		if (state->leg == PeepPortBoatLeg::Clear) {
			const Ship *ship = Ship::Get(state->ship);
			const Point end = SlideOutEnd(ship, v);
			SlideBeside(v, ship, Clamp(end.x - v->x_pos, -PLACE_GLIDE, PLACE_GLIDE), Clamp(end.y - v->y_pos, -PLACE_GLIDE, PLACE_GLIDE));
			if (GetDebugLevel(DebugLevelID::misc) >= 3) CheckBoatClearOfHulls(v);
			return PeepCompanyShipAction::Halt;
		}
		return state->gone ? PeepCompanyShipAction::Halt : PeepCompanyShipAction::Sail;
	}
	if (state->leg != PeepPortBoatLeg::Home) {
		Ship *ship = Ship::GetIfValid(state->ship);
		const PeepEscort *escort = FindEscort(state->ship);
		const bool serves = ship != nullptr && escort != nullptr && !escort->alone && escort->boats[to_underlying(state->place)] == v->index && CallGoesOn(ship, *escort);
		if (!serves) {
			if (ship != nullptr && escort != nullptr) {
				EndEscort(state->ship, false, "boat lost its ship");
			} else {
				SendBoatHome(v, *state);
			}
			/* A boat in the Clear leg is off any track, so the ship movement code must not move it this tick. */
			return state->gone || state->leg == PeepPortBoatLeg::Clear ? PeepCompanyShipAction::Halt : PeepCompanyShipAction::Sail;
		}
		if (state->leg == PeepPortBoatLeg::Out) {
			const bool out_of_depot = !v->IsInDepot() && v->state != TRACK_BIT_DEPOT && v->state != TRACK_BIT_WORMHOLE;
			if (out_of_depot && DistanceManhattan(v->tile, ship->tile) <= 1) {
				state->leg = PeepPortBoatLeg::Alongside;
				Debug(misc, 3, "[escort] alongside boat {} ship {} place {} tick {}", v->index, state->ship, to_underlying(state->place), _state_ticks.base());
			} else {
				if (v->dest_tile != ship->tile) {
					v->SetDestTile(ship->tile);
					v->cached_path.clear();
				}
				return PeepCompanyShipAction::Sail;
			}
		}
		GlideToPlace(v, ship, state->place);
		if (GetDebugLevel(DebugLevelID::misc) >= 3) CheckBoatClearOfHulls(v);
		return PeepCompanyShipAction::Halt;
	}
	if (!DepotStands(v, *state)) {
		state->gone = true;
		Debug(misc, 3, "[escort] boat {} gone,no depot", v->index);
		return PeepCompanyShipAction::Halt;
	}
	if (GetDebugLevel(DebugLevelID::misc) >= 3) CheckBoatClearOfHulls(v);
	return PeepCompanyShipAction::Sail;
}

void OnPeepPortBoatEnteredDepot(Ship *v)
{
	PeepPortBoat *state = FindBoat(v->index);
	if (state == nullptr || state->gone || state->leg != PeepPortBoatLeg::Home) return;
	if (!v->current_order.IsType(OT_GOTO_DEPOT) || v->current_order.GetDestination() != GetDepotIndex(v->tile)) return;
	state->gone = true;
	Debug(misc, 3, "[escort] boat {} gone,depot", v->index);
}

/** No way to its ship or home: its ship comes in alone, and a boat with no way home ends where it is. */
void OnPeepPortBoatNoPath(Ship *v)
{
	PeepPortBoat *state = FindBoat(v->index);
	if (state == nullptr || state->gone) return;
	if (state->leg == PeepPortBoatLeg::Home) {
		state->gone = true;
		Debug(misc, 3, "[escort] boat {} gone,no path home", v->index);
		return;
	}
	EndEscort(state->ship, true, "no path");
}

void OnPeepPortBoatDeleted(VehicleID id)
{
	auto it = _peep_world.port_boats.find(id);
	if (it == _peep_world.port_boats.end()) return;
	const VehicleID ship = it->second.ship;
	_peep_world.port_boats.erase(it);
	/* Its ship comes in alone rather than wait for a boat that will never come. */
	PeepEscort *escort = FindEscort(ship);
	if (escort != nullptr && std::ranges::find(escort->boats, id) != escort->boats.end()) EndEscort(ship, true, "boat deleted");
}

/** Big ship @p ship is deleted, so its boats head home. */
void ForgetPeepEscort(VehicleID ship)
{
	if (FindEscort(ship) != nullptr) EndEscort(ship, false, "ship deleted");
}

/** Peep @p index is freed, so no escort names it as pilot. */
void ForgetPortBoatPilot(uint32_t index)
{
	for (auto &[id, escort] : _peep_world.escorts) {
		if (escort.pilot == index) escort.pilot = PEEP_NONE;
	}
}

/** Delete every pilot boat and tug of @p company, at a bankruptcy or merger, outside any vehicle's tick. */
void DeleteCompanyPortBoats(CompanyID company)
{
	std::vector<Ship *> doomed;
	for (const auto &[id, state] : _peep_world.port_boats) {
		Ship *v = Ship::GetIfValid(id);
		if (v != nullptr && v->owner == company) doomed.push_back(v);
	}
	for (Ship *v : doomed) delete v;
}

uint64_t PeepPortBoatsDigest()
{
	uint64_t digest = _peep_world.port_boats.size();
	for (const auto &[id, state] : _peep_world.port_boats) {
		digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | state.ship.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(state.depot.base()) << 16) | (to_underlying(state.place) << 8) | (to_underlying(state.leg) << 1) | (state.gone ? 1 : 0));
	}
	for (const auto &[ship, escort] : _peep_world.escorts) {
		digest = MixDigest(digest, (static_cast<uint64_t>(ship.base()) << 32) | escort.station.base());
		digest = MixDigest(digest, (static_cast<uint64_t>(escort.pilot) << 32) | (static_cast<uint64_t>(escort.wait) << 2) | (escort.alone ? 2 : 0) | (escort.ready ? 1 : 0));
		for (const VehicleID id : escort.boats) digest = MixDigest(digest, id.base());
	}
	return digest;
}

/** Drop the state of a boat whose vehicle did not load and an escort whose ship did not, and send a boat whose escort is gone home on its next tick. */
void AfterLoadPeepPortBoats()
{
	for (auto it = _peep_world.port_boats.begin(); it != _peep_world.port_boats.end();) {
		const Ship *v = Ship::GetIfValid(it->first);
		it = v != nullptr && v->IsCompanyVan() ? std::next(it) : _peep_world.port_boats.erase(it);
	}
	for (auto it = _peep_world.escorts.begin(); it != _peep_world.escorts.end();) {
		const Ship *v = Ship::GetIfValid(it->first);
		if (it->second.pilot != PEEP_NONE && it->second.pilot >= _peep_world.peeps.size()) it->second.pilot = PEEP_NONE;
		it = v != nullptr && !v->IsCompanyVan() ? std::next(it) : _peep_world.escorts.erase(it);
	}
}
