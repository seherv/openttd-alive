/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_station.cpp Staff at stations, airports and docks, counted from the orders that stop there, and the loading speed and hangar service their filled share sets (DESIGN.md Company jobs, Stations). */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_problems.h"
#include "peep_walk.h"
#include "../aircraft.h"
#include "../airport.h"
#include "../airport_modular.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../engine_base.h"
#include "../order_base.h"
#include "../roadstop_base.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include "../widgets/station_widget.h"
#include <array>
#include <vector>

#include "../safeguards.h"

/** Posts for each rail platform track: platform staff and dispatch. */
static constexpr uint PLATFORM_POSTS = 1;
/** Posts for each dock. */
static constexpr uint DOCK_POSTS = 2;
/**
 * Posts for each terminal piece by kind from #DockPiece::Cranes, on an airport stand's scale of 4 ground crew. Cranes
 * take a crane driver, two lashers and a tally clerk. Silos take a conveyor operator and a hand. The tank farm takes a
 * pumpman and a hose hand. The gangway takes two, since the passengers' own staff come from their count as at an
 * airport terminal.
 */
static constexpr std::array<uint, 4> TERMINAL_PIECE_POSTS = {4, 2, 2, 2};
/** An airport tower's controllers. */
static constexpr uint TOWER_POSTS = 2;
/** An airport fire station's crew, 2 engines of 3. */
static constexpr uint FIRE_POSTS = 6;
/** Ground crew posts for each airport stand. */
static constexpr uint STAND_POSTS = 4;
/** A heliport's posts in all. */
static constexpr uint HELIPORT_POSTS = 2;
/** Passengers handled a day for each rail, dock or road stop headcount. */
static constexpr uint GROUND_PASSENGERS_PER_HEAD = 200;
/** Passengers handled a day for each airport headcount: check-in, security, information, cleaning and customs. */
static constexpr uint AIR_PASSENGERS_PER_HEAD = 5;
/** Tonnes loaded or unloaded a day from trains, road vehicles and ships for each headcount. */
static constexpr uint GROUND_TONNES_PER_HEAD = 230;
/** Tonnes loaded or unloaded a day from aircraft for each headcount, handled piece by piece. */
static constexpr uint AIR_TONNES_PER_HEAD = 1;
/** Whether @p v can be based at a hangar: an aircraft, not its shadow or rotor. */
bool IsBasedAircraft(const Vehicle *v)
{
	return v->type == VehicleType::Aircraft && v->IsPrimaryVehicle();
}

/** Whether @p tile is one of @p st's own tiles. */
static bool IsStationOwnTile(const Station *st, TileIndex tile)
{
	return IsTileType(tile, TileType::Station) && GetStationIndex(tile) == st->index;
}

/** Whether @p st is a company's airport with a hangar. */
static bool HasHangar(const Station *st)
{
	return st->facilities.Test(StationFacility::Airport) && st->airport.GetNumHangars() > 0;
}

/** The rail platform tracks of @p st: each run of its rail tiles along their axis, a run of station buildings with no track left out. */
static uint CountPlatforms(const Station *st)
{
	if (st->train_station.tile == INVALID_TILE) return 0;
	uint platforms = 0;
	for (const TileIndex tile : st->train_station) {
		if (!st->TileBelongsToRailStation(tile)) continue;
		const Axis axis = GetRailStationAxis(tile);
		const TileIndexDiff step = TileOffsByAxis(axis);
		auto in_run = [&](TileIndex part) { return IsValidTile(part) && st->TileBelongsToRailStation(part) && GetRailStationAxis(part) == axis; };
		if (in_run(TileAdd(tile, -step))) continue;
		for (TileIndex part = tile; in_run(part); part = TileAdd(part, step)) {
			if (!HasStationRail(part)) continue;
			platforms++;
			break;
		}
	}
	return platforms;
}

/** The road stop tiles of @p st, bus and lorry. */
static uint CountRoadStops(const Station *st)
{
	uint stops = 0;
	for (const RoadStop *rs = st->bus_stops; rs != nullptr; rs = rs->next) stops++;
	for (const RoadStop *rs = st->truck_stops; rs != nullptr; rs = rs->next) stops++;
	return stops;
}

/** The docks of @p st, each counted by its land part, and every two quay or pier tiles as one more. */
static uint CountDocks(const Station *st)
{
	if (st->ship_station.tile == INVALID_TILE) return 0;
	uint docks = 0;
	uint piece_tiles = 0;
	for (const TileIndex tile : st->ship_station) {
		if (!IsDockTile(tile) || GetStationIndex(tile) != st->index || IsDockWaterPart(tile) || IsDockTerminal(tile)) continue;
		if (IsDockPiece(tile)) {
			piece_tiles++;
		} else {
			docks++;
		}
	}
	return docks + CeilDiv(piece_tiles, 2);
}

/** The terminal pieces of @p st, each a tile behind its quays. */
static uint CountTerminalPieces(const Station *st)
{
	if (st->ship_station.tile == INVALID_TILE) return 0;
	uint pieces = 0;
	for (const TileIndex tile : st->ship_station) {
		if (IsDockTerminalTile(tile) && GetStationIndex(tile) == st->index) pieces++;
	}
	return pieces;
}

/** The posts of @p st's terminal pieces. */
static uint CountTerminalPosts(const Station *st)
{
	if (st->ship_station.tile == INVALID_TILE) return 0;
	uint posts = 0;
	for (const TileIndex tile : st->ship_station) {
		if (!IsDockTerminalTile(tile) || GetStationIndex(tile) != st->index) continue;
		posts += TERMINAL_PIECE_POSTS[to_underlying(GetDockTerminalKind(tile)) - to_underlying(DockPiece::Cranes)];
	}
	return posts;
}

/** Whether @p st's airport runs on the heliport's state machine, as a NewGRF heliport does too. */
static bool IsHeliport(const Station *st)
{
	return st->facilities.Test(StationFacility::Airport) && st->airport.type != AT_MODULAR && st->airport.GetFTA() == GetAirport(AT_HELIPORT);
}

/** The runways of a modular airport that each want a controller, except a stub too short to fly from. */
static uint CountRunways(const ModularAirportPieces &pieces)
{
	return static_cast<uint>(std::ranges::count_if(pieces.runways, [](const ModularRunway &run) { return run.Tiles() >= MODULAR_RUNWAY_MIN_LENGTH; }));
}

/** The stands and the other fixed posts of @p st's airport: a tower and fire crew, from a modular airport's first terminal with a controller for each runway past the first, or a heliport's posts. */
static std::pair<uint, uint> CountAirportPosts(const Station *st)
{
	if (!st->facilities.Test(StationFacility::Airport)) return {0, 0};
	if (st->airport.type == AT_MODULAR) {
		const ModularAirportPieces &pieces = st->airport.modular;
		const uint runways = CountRunways(pieces);
		const uint tower = pieces.terminals.empty() ? 0 : TOWER_POSTS + FIRE_POSTS + (runways > 1 ? runways - 1 : 0);
		return {static_cast<uint>(pieces.stands.size()), tower};
	}
	if (IsHeliport(st)) return {0, HELIPORT_POSTS};
	const AirportFTAClass *fta = st->airport.GetFTA();
	uint stands = fta->num_helipads;
	if (fta->terminals != nullptr) {
		for (uint group = 1; group <= fta->terminals[0]; group++) stands += fta->terminals[group];
	}
	return {stands, TOWER_POSTS + FIRE_POSTS};
}

PeepStation CountStationFacilities(const Station *st)
{
	PeepStation counted;
	counted.platforms = ClampTo<uint16_t>(CountPlatforms(st));
	counted.road_stops = ClampTo<uint16_t>(CountRoadStops(st));
	counted.docks = ClampTo<uint16_t>(CountDocks(st));
	const auto [stands, airport_posts] = CountAirportPosts(st);
	counted.stands = ClampTo<uint16_t>(stands);
	counted.airport_posts = ClampTo<uint16_t>(airport_posts);
	/* The pieces' posts are saved only within the total, and the station window counts the pieces from the map. */
	counted.posts = ClampTo<uint16_t>(FacilityPosts(counted) + CountTerminalPosts(st) + PeepStationPortBoatPosts(st));
	return counted;
}

uint FacilityPosts(const PeepStation &counted)
{
	const uint road_stops = counted.road_stops > 0 ? counted.road_stops - 1U : 0U;
	return PLATFORM_POSTS * counted.platforms + road_stops + DOCK_POSTS * counted.docks + counted.airport_posts + STAND_POSTS * counted.stands;
}

/** Whether @p counted is a lone road stop with nothing else, whose loading the driver or the plant's own crew does. */
static bool IsLoneRoadStop(const PeepStation &counted)
{
	return counted.road_stops <= 1 && counted.platforms == 0 && counted.docks == 0 && counted.airport_posts == 0 && counted.stands == 0;
}

uint TrafficHeads(const PeepStation &counted, const PeepStationTraffic &traffic)
{
	if (IsLoneRoadStop(counted)) return 0;
	auto handled = [&](PeepTrafficKind kind) -> uint64_t { return traffic.last[to_underlying(kind)]; };
	const uint64_t ground_passengers = handled(PeepTrafficKind::OtherPassengers) + handled(PeepTrafficKind::RoadPassengers);
	const uint64_t heads = CeilDivT<uint64_t>(ground_passengers, 10 * GROUND_PASSENGERS_PER_HEAD) + CeilDivT<uint64_t>(handled(PeepTrafficKind::AirPassengers), 10 * AIR_PASSENGERS_PER_HEAD) +
			CeilDivT<uint64_t>(handled(PeepTrafficKind::OtherKilograms), 1000 * GROUND_TONNES_PER_HEAD) + CeilDivT<uint64_t>(handled(PeepTrafficKind::AirKilograms), 1000 * AIR_TONNES_PER_HEAD);
	return ClampTo<uint>(heads);
}

/** Count @p amount of @p v's cargo loaded or unloaded at @p st into its traffic today, passengers in tenths and the rest by weight. */
void NotePeepStationHandled(const Station *st, const Vehicle *v, uint amount)
{
	if (!_peep_world.populated || amount == 0 || !Company::IsValidID(st->owner)) return;
	const CargoSpec *cs = CargoSpec::Get(v->cargo_type);
	const bool air = v->type == VehicleType::Aircraft;
	PeepTrafficKind kind;
	uint64_t handled;
	if (cs->classes.Test(CargoClass::Passengers)) {
		kind = air ? PeepTrafficKind::AirPassengers : v->type == VehicleType::Road ? PeepTrafficKind::RoadPassengers : PeepTrafficKind::OtherPassengers;
		handled = static_cast<uint64_t>(amount) * 10 / cs->UnitsPerBaseUnit();
	} else {
		kind = air ? PeepTrafficKind::AirKilograms : PeepTrafficKind::OtherKilograms;
		handled = cs->WeightOfNUnits(amount * 1000);
	}
	uint32_t &today = _peep_world.station_traffic[st->index].today[to_underlying(kind)];
	today = ClampTo<uint32_t>(today + handled);
}

/** Start a new peep day for every station's traffic. The day just ended becomes the last whole one. Drop stations that handled nothing in either. */
static void RollStationTraffic()
{
	for (auto it = _peep_world.station_traffic.begin(); it != _peep_world.station_traffic.end();) {
		PeepStationTraffic &traffic = it->second;
		traffic.last = traffic.today;
		traffic.today = {};
		const Station *st = Station::GetIfValid(it->first);
		const bool keep = st != nullptr && Company::IsValidID(st->owner) && std::ranges::any_of(traffic.last, [](uint32_t handled) { return handled != 0; });
		it = keep ? std::next(it) : _peep_world.station_traffic.erase(it);
	}
}

/** The hangar mechanics of an airport with @p aircraft based there, as a depot's. */
static uint HangarMechanics(uint aircraft)
{
	return DEPOT_BASE_MECHANICS + aircraft / DEPOT_VEHICLES_PER_MECHANIC;
}

/** Each company station that the orders of a running vehicle stop at, a via order not counted, with the hours those vehicles' lines run, round the clock for one with no line. */
static btree::btree_map<StationID, PeepHours> ServedStations()
{
	btree::btree_map<StationID, std::optional<PeepHours>> served;
	for (const OrderList *list : OrderList::Iterate()) {
		std::optional<PeepHours> hours;
		for (const Vehicle *v = list->GetFirstSharedVehicle(); v != nullptr; v = v->NextShared()) {
			if (!IsRunningVehicle(v)) continue;
			const Line *line = LineOfVehicle(v);
			AddPeepHours(hours, line != nullptr ? LinePeepHours(*line) : PEEP_ALL_DAY);
			if (hours->minutes >= PEEP_DAY_MINUTES) break;
		}
		if (!hours.has_value()) continue;
		for (const Order *order : list->Orders()) {
			const bool stops = order->IsType(OT_IMPLICIT) || (order->IsType(OT_GOTO_STATION) && !(order->GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION));
			if (!stops) continue;
			const Station *st = Station::GetIfValid(order->GetDestination().ToStationID());
			if (st == nullptr || !Company::IsValidID(st->owner)) continue;
			AddPeepHours(served[st->index], *hours);
		}
	}
	btree::btree_map<StationID, PeepHours> joined;
	for (const auto &[id, hours] : served) joined.emplace(id, *hours);
	return joined;
}

/** The airports with hangars @p line's aircraft wait in, each once, in the order of its termini's measured drives. */
static std::vector<StationID> LineHangars(const Line &line)
{
	std::vector<StationID> hangars;
	for (const LineDepotDrive &drive : line.depot_drives) {
		if (drive.depot == INVALID_TILE || !IsHangarTile(drive.depot)) continue;
		const StationID station = GetStationIndex(drive.depot);
		if (std::ranges::find(hangars, station) != hangars.end()) continue;
		hangars.push_back(station);
	}
	return hangars;
}

/** Each aircraft in service with the airport it is based at, by a depot's rule: its line's hangars, else the hangar it stands in, else its last. */
std::vector<std::pair<const Vehicle *, StationID>> CountBasedAircraft()
{
	std::vector<std::pair<const Vehicle *, StationID>> counted;
	btree::btree_map<LineID, uint> line_vehicles;
	for (const Vehicle *v : Vehicle::IterateTypeFrontOnly(VehicleType::Aircraft)) {
		if (!IsBasedAircraft(v) || !IsRunningVehicle(v)) continue;
		StationID base = StationID::Invalid();
		if (const Line *line = LineOfVehicle(v); line != nullptr) {
			const std::vector<StationID> hangars = LineHangars(*line);
			if (!hangars.empty()) base = hangars[line_vehicles[line->index]++ % hangars.size()];
		}
		if (base == StationID::Invalid() && v->IsInDepot()) base = GetStationIndex(v->tile);
		if (base == StationID::Invalid()) {
			const auto it = _peep_world.aircraft_bases.find(v->index);
			if (it == _peep_world.aircraft_bases.end()) continue;
			base = it->second;
		}
		const Station *st = Station::GetIfValid(base);
		if (st != nullptr && HasHangar(st)) counted.emplace_back(v, base);
	}
	return counted;
}

uint32_t PeepStationStaffShare(StationID id)
{
	const auto counted = _peep_world.stations.find(id);
	if (counted == _peep_world.stations.end()) return PEEP_STAFF_SHARE_FULL;
	const auto workplace = _peep_world.buildings.find(counted->second.tile);
	if (workplace == _peep_world.buildings.end()) return PEEP_STAFF_SHARE_FULL;
	return PeepSiteShare(workplace->first, workplace->second);
}

void MarkStationStaffDirty(StationID id)
{
	SetWindowWidgetDirty(WindowClass::StationView, id, WID_SV_STAFF);
}

void MarkStationStaffLinesDirty(ScaledTickCounter now)
{
	if (now % PEEP_TICKS_PER_MINUTE != 0) return;
	for (const auto &[id, counted] : _peep_world.stations) MarkStationStaffDirty(id);
}

/** Drop the count at @p it and let its workers go at once, as a closed site does. */
static void RemoveStationJobs(btree::btree_map<StationID, PeepStation>::iterator it)
{
	const StationID id = it->first;
	const TileIndex tile = it->second.tile;
	_peep_world.stations.erase(it);
	CloseCompanySite(tile);
	MarkStationStaffDirty(id);
}

/** The roster of station @p id with @p counted's posts, headcount and mechanics through its hours from the last count, 06:00 to 22:00 with none. */
static PeepRoster StationRoster(StationID id, const PeepStation &counted)
{
	const auto hours = _peep_world.station_hours.find(id);
	return PeepPostRoster(hours != _peep_world.station_hours.end() ? hours->second : PeepHours{}, counted.posts, counted.heads + counted.mechanics);
}

uint64_t UpdateStationJobs(bool midnight)
{
	if (midnight) RollStationTraffic();
	for (auto it = _peep_world.aircraft_bases.begin(); it != _peep_world.aircraft_bases.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		const Station *st = Station::GetIfValid(it->second);
		const bool keep = v != nullptr && IsBasedAircraft(v) && st != nullptr && HasHangar(st);
		it = keep ? std::next(it) : _peep_world.aircraft_bases.erase(it);
	}
	btree::btree_map<StationID, uint> based;
	/* Hangar mechanics also keep the hours of the aircraft based with them. */
	btree::btree_map<StationID, std::optional<PeepHours>> hangar_hours;
	for (const auto &[v, station] : CountBasedAircraft()) {
		if (v->IsInDepot()) _peep_world.aircraft_bases[v->index] = GetStationIndex(v->tile);
		based[station]++;
		const Line *line = LineOfVehicle(v);
		AddPeepHours(hangar_hours[station], line != nullptr ? LinePeepHours(*line) : PEEP_ALL_DAY);
	}
	btree::btree_map<StationID, PeepHours> served = ServedStations();
	_peep_world.station_hours.clear();
	for (const auto &[id, hours] : served) _peep_world.station_hours.emplace(id, hours);
	for (const auto &[id, hours] : hangar_hours) {
		std::optional<PeepHours> joined;
		if (const auto serving = served.find(id); serving != served.end()) joined = serving->second;
		AddPeepHours(joined, *hours);
		_peep_world.station_hours[id] = *joined;
	}

	/* A station gone neutral or emptied of its own tiles without its hook firing still lets its staff go here, on every side alike. */
	std::vector<StationID> gone;
	for (const auto &[id, counted] : _peep_world.stations) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr || !Company::IsValidID(st->owner) || !IsStationOwnTile(st, counted.tile)) gone.push_back(id);
	}
	for (const StationID id : gone) RemoveStationJobs(_peep_world.stations.find(id));

	uint64_t digest = _peep_world.aircraft_bases.size();
	for (const auto &[id, hours] : _peep_world.station_hours) digest = MixDigest(digest, (static_cast<uint64_t>(id.base()) << 32) | (static_cast<uint64_t>(hours.open) << 16) | hours.minutes);
	for (const auto &[id, traffic] : _peep_world.station_traffic) {
		digest = MixDigest(digest, id.base());
		for (const uint32_t handled : traffic.last) digest = MixDigest(digest, handled);
	}
	for (const Station *st : Station::Iterate()) {
		if (!Company::IsValidID(st->owner)) continue;
		const bool serving = served.contains(st->index);
		PeepStation counted = serving ? CountStationFacilities(st) : PeepStation{};
		if (const auto traffic = _peep_world.station_traffic.find(st->index); serving && traffic != _peep_world.station_traffic.end()) {
			counted.heads = ClampTo<uint16_t>(TrafficHeads(counted, traffic->second));
		}
		if (HasHangar(st)) {
			const auto aircraft = based.find(st->index);
			counted.aircraft = ClampTo<uint16_t>(aircraft != based.end() ? aircraft->second : 0);
			counted.mechanics = ClampTo<uint16_t>(HangarMechanics(counted.aircraft));
		}
		const PeepRoster roster = StationRoster(st->index, counted);
		counted.jobs = roster.team;

		auto existing = _peep_world.stations.find(st->index);
		if (counted.jobs == 0 && existing == _peep_world.stations.end()) continue;
		if (existing == _peep_world.stations.end()) {
			counted.tile = StationWalkTile(st);
			if (!IsStationOwnTile(st, counted.tile)) continue;
			existing = _peep_world.stations.emplace(st->index, counted).first;
		} else {
			counted.tile = existing->second.tile;
			if (counted.mechanics > 0) counted.credit = existing->second.credit;
			existing->second = counted;
		}
		SetPeepRoster(SiteKey(counted.tile), roster.open, roster.duties, roster.team);
		const PeepHeldJobs &held = SetCompanyJobs(counted.tile, counted.jobs, 0, midnight);
		const uint64_t held_digest = (static_cast<uint64_t>(held.DayKept(0)) << 16) | held.NightKept(0);
		/* Staff with no jobs left stay while held, so an order put back within the days keeps them. */
		if (counted.jobs == 0 && _peep_world.buildings.find(counted.tile)->second.workers == 0) {
			RemoveStationJobs(existing);
			continue;
		}
		MarkStationStaffDirty(st->index);
		digest = MixDigest(digest, (static_cast<uint64_t>(st->index.base()) << 48) | (static_cast<uint64_t>(counted.jobs) << 32) | counted.tile.base());
		digest = MixDigest(digest, counted.credit);
		digest = MixDigest(digest, held_digest);
		digest = MixDigest(digest, PeepRosterDigest(SiteKey(counted.tile)));
	}
	return digest;
}

void OnPeepStationRemoved(const Station *st)
{
	/* Its aircraft move their base to another hangar. */
	MarkPeepCompanyJobs(PeepCompanyMark::Stations);
	ForgetPeepStationTrades(st->index);
	ForgetPeepFarmTank(st->index);
	_peep_world.credit_holding.erase(st->index);
	for (auto it = _peep_world.aircraft_bases.begin(); it != _peep_world.aircraft_bases.end();) {
		it = it->second == st->index ? _peep_world.aircraft_bases.erase(it) : std::next(it);
	}
	/* A new station may take its index before the next count. */
	_peep_world.station_hours.erase(st->index);
	_peep_world.station_traffic.erase(st->index);
	MoveMissesOffStop(st);
	MarkPeepProblemsStale();
	const auto counted = _peep_world.stations.find(st->index);
	if (counted != _peep_world.stations.end()) RemoveStationJobs(counted);
}

/** Airport @p from is about to fold into @p into, which takes over its hangars' aircraft and any district paid for beside it. */
void OnPeepStationFolded(StationID from, StationID into)
{
	for (auto &[vehicle, station] : _peep_world.aircraft_bases) {
		if (station == from) station = into;
	}
	MoveCouncilStation(from, into);
}

void OnPeepStationTilesChanged(const Station *st)
{
	MarkPeepCompanyJobs(PeepCompanyMark::Stations);
	const auto it = _peep_world.stations.find(st->index);
	if (it == _peep_world.stations.end() || IsStationOwnTile(st, it->second.tile)) return;
	/* The workplace tile went, so the site moved. Its staff go at once, and its jobs open again on a tile it keeps, hiring at the next link check. */
	PeepStation counted = it->second;
	RemoveStationJobs(it);
	counted.tile = StationWalkTile(st);
	if (!IsStationOwnTile(st, counted.tile)) return;
	_peep_world.stations.emplace(st->index, counted);
	const PeepRoster roster = StationRoster(st->index, counted);
	SetPeepRoster(SiteKey(counted.tile), roster.open, roster.duties, roster.team);
	SetCompanyJobs(counted.tile, counted.jobs, 0, false);
	MarkStationStaffDirty(st->index);
}

void OnPeepAircraftBased(const Vehicle *v)
{
	if (!IsBasedAircraft(v) || !IsHangarTile(v->tile)) return;
	const StationID station = GetStationIndex(v->tile);
	const auto [it, fresh] = _peep_world.aircraft_bases.try_emplace(v->index, station);
	if (!fresh && it->second == station) return;
	it->second = station;
	MarkPeepCompanyJobs(PeepCompanyMark::Stations);
}

/** Whether a service at airport @p id goes ahead. Adds its staff share to the hangar credit. */
static bool StationServices(StationID id)
{
	const auto counted = _peep_world.stations.find(id);
	/* Before the first count, a link check away, an airport works as fully staffed. */
	if (counted == _peep_world.stations.end() || counted->second.mechanics == 0) return true;
	uint32_t &credit = counted->second.credit;
	credit += PeepStationStaffShare(id);
	if (credit < DEPOT_CREDIT_FULL) return false;
	credit -= DEPOT_CREDIT_FULL;
	return true;
}

std::optional<bool> PeepHangarServices(const Vehicle *v)
{
	if (!IsBasedAircraft(v) || !IsHangarTile(v->tile)) return std::nullopt;
	return StationServices(GetStationIndex(v->tile));
}

bool PeepHelipadServices(const Vehicle *v)
{
	if (!_peep_world.populated || !IsTileType(v->tile, TileType::Station)) return true;
	return StationServices(GetStationIndex(v->tile));
}

int PeepStaffedLoadTicks(const Station *st, int ticks)
{
	const uint32_t share = PeepStationStaffShare(st->index);
	if (share >= PEEP_STAFF_SHARE_FULL) return ticks;
	const uint64_t speed = PEEP_STAFF_SHARE_FULL / 2 + share / 2;
	return static_cast<int>((static_cast<uint64_t>(std::max(ticks, 0)) * PEEP_STAFF_SHARE_FULL + speed / 2) / speed);
}

void AddPeepStationJobsAcceptance(TileIndex tile, CargoArray &acceptance, CargoTypes &always_accepted)
{
	const auto counted = _peep_world.stations.find(GetStationIndex(tile));
	if (counted == _peep_world.stations.end() || counted->second.tile != tile) return;
	/* Its staff ride in and alight here, as at a depot. */
	AddPeepJobsAcceptance(acceptance, always_accepted);
}

/** The station the test console watches, and the last stops vehicles left there. Display only, never read by game state. */
static StationID _dwell_station = StationID::Invalid();
static std::vector<PeepStationDwell> _station_dwells;
/** The most stops #_station_dwells keeps. */
static constexpr size_t STATION_DWELLS_KEPT = 4096;

void NotePeepStationLeft(const Vehicle *v)
{
	if (v->last_station_visited != _dwell_station) return;
	const Station *st = Station::GetIfValid(v->last_station_visited);
	if (st == nullptr) return;
	if (_station_dwells.size() >= STATION_DWELLS_KEPT) _station_dwells.erase(_station_dwells.begin(), _station_dwells.begin() + STATION_DWELLS_KEPT / 2);
	_station_dwells.push_back({v->index, v->current_order_time, PeepStationStaffShare(st->index), Engine::Get(v->engine_type)->info.load_amount});
}

bool WatchPeepStationDwells(StationID id)
{
	if (id == _dwell_station) return false;
	_dwell_station = id;
	_station_dwells.clear();
	return true;
}

std::span<const PeepStationDwell> PeepStationDwells()
{
	return _station_dwells;
}

void AfterLoadStationJobs()
{
	for (auto it = _peep_world.aircraft_bases.begin(); it != _peep_world.aircraft_bases.end();) {
		const bool stands = Vehicle::IsValidID(it->first) && Station::IsValidID(it->second);
		it = stands ? std::next(it) : _peep_world.aircraft_bases.erase(it);
	}
	for (auto it = _peep_world.stations.begin(); it != _peep_world.stations.end();) {
		const Station *st = Station::GetIfValid(it->first);
		const bool stands = st != nullptr && IsStationOwnTile(st, it->second.tile);
		it = stands ? std::next(it) : _peep_world.stations.erase(it);
	}
	for (auto it = _peep_world.station_traffic.begin(); it != _peep_world.station_traffic.end();) {
		it = Station::IsValidID(it->first) ? std::next(it) : _peep_world.station_traffic.erase(it);
	}
	for (const auto &[id, counted] : _peep_world.stations) RegisterIndustryWorkplace(counted.tile, counted.jobs, 0, true);
}

uint PeepStationsOff()
{
	uint off = 0;
	for (const auto &[id, counted] : _peep_world.stations) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr || !IsStationOwnTile(st, counted.tile)) {
			off++;
			continue;
		}
		const bool roster_off = counted.jobs != StationRoster(id, counted).team || PeepRosterAt(SiteKey(counted.tile)) == nullptr;
		const bool mechanics_off = counted.mechanics != 0 && counted.mechanics != HangarMechanics(counted.aircraft);
		const auto workplace = _peep_world.buildings.find(counted.tile);
		/* A station whose jobs went keeps its count until its held days let its staff go. */
		const bool idle = counted.jobs == 0 && (workplace == _peep_world.buildings.end() || workplace->second.workers == 0);
		if (roster_off || mechanics_off || idle || counted.credit >= DEPOT_CREDIT_FULL || workplace == _peep_world.buildings.end() ||
				workplace->second.jobs != counted.jobs || workplace->second.night_jobs != 0 || workplace->second.places != 0) {
			off++;
		}
	}
	for (const auto &[vehicle, station] : _peep_world.aircraft_bases) {
		if (!Vehicle::IsValidID(vehicle) || !Station::IsValidID(station)) off++;
	}
	for (const auto &[id, traffic] : _peep_world.station_traffic) {
		if (!Station::IsValidID(id)) off++;
	}
	return off;
}

std::optional<PeepStationStaffView> PeepStationStaff(StationID id)
{
	const auto counted = _peep_world.stations.find(id);
	if (counted == _peep_world.stations.end()) return std::nullopt;
	const auto workplace = _peep_world.buildings.find(counted->second.tile);
	if (workplace == _peep_world.buildings.end()) return std::nullopt;
	PeepStationStaffView view;
	view.staff = PeepWorkplaceStaff(workplace->first, workplace->second, counted->second.jobs);
	view.staff.vehicles = counted->second.aircraft;
	view.mechanics = counted->second.mechanics;
	view.platforms = counted->second.platforms;
	view.road_stops = counted->second.road_stops;
	view.docks = counted->second.docks;
	view.terminal_pieces = CountTerminalPieces(Station::Get(id));
	view.airport_posts = counted->second.airport_posts;
	view.stands = counted->second.stands;
	view.heliport = counted->second.airport_posts > 0 && IsHeliport(Station::Get(id));
	view.heads = counted->second.heads;
	const auto traffic = _peep_world.station_traffic.find(id);
	if (traffic != _peep_world.station_traffic.end() && !IsLoneRoadStop(counted->second)) {
		const auto &last = traffic->second.last;
		const uint64_t passenger_tenths = static_cast<uint64_t>(last[to_underlying(PeepTrafficKind::RoadPassengers)]) + last[to_underlying(PeepTrafficKind::AirPassengers)] + last[to_underlying(PeepTrafficKind::OtherPassengers)];
		const uint64_t kilograms = static_cast<uint64_t>(last[to_underlying(PeepTrafficKind::AirKilograms)]) + last[to_underlying(PeepTrafficKind::OtherKilograms)];
		/* Rounded up as the heads are, so traffic that hires someone always shows. */
		view.passengers = CeilDivT<uint64_t>(passenger_tenths, 10);
		view.tonnes = CeilDivT<uint64_t>(kilograms, 1000);
	}
	view.speed_percent = (50 * PEEP_STAFF_SHARE_FULL + 50 * PeepStationStaffShare(id) + PEEP_STAFF_SHARE_FULL / 2) / PEEP_STAFF_SHARE_FULL;
	return view;
}
