/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_console.cpp Console commands that report on peeps and cargo routing, and break things for testing. */

#include "../stdafx.h"
#include "peep_console.h"
#include "peep_car.h"
#include "peep_internal.h"
#include "peep_world.h"
#include "peep_line.h"
#include "peep_line_name.h"
#include "peep_town.h"
#include "peep_walk.h"
#include "../aircraft.h"
#include "../airport.h"
#include "../cargopacket.h"
#include "../company_base.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../console_internal.h"
#include "../core/backup_type.hpp"
#include "../date_func.h"
#include "../depot_base.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../house.h"
#include "../industry.h"
#include "../landscape.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../network/network.h"
#include "../newgrf_airport.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../rail.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_func.h"
#include "../strings_func.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../train.h"
#include "../roadveh.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"

#include <cstdlib>

#include "../safeguards.h"

/** Refuses a command in a network game, as console_cmds.cpp's ConHookNoNetwork does, which is file-local. */
ConsoleHookResult ConHookPeepsNoNetwork(bool echo)
{
	if (_networking) {
		if (echo) IConsolePrint(CC_ERROR, "This command is forbidden in multiplayer.");
		return ConsoleHookResult::Disallow;
	}
	return ConsoleHookResult::Allow;
}

/** Whether the game started with PEEPS_TEST=1, read once, so a command's availability never changes mid-game. */
static bool IsPeepTestEnabled()
{
	static const bool enabled = [] {
		const char *value = std::getenv("PEEPS_TEST");
		return value != nullptr && std::string_view(value) == "1";
	}();
	return enabled;
}

ConsoleHookResult ConHookPeepsTest(bool)
{
	return IsPeepTestEnabled() ? ConsoleHookResult::Allow : ConsoleHookResult::Hide;
}

ConsoleHookResult ConHookPeepsTestNoNetwork(bool echo)
{
	if (!IsPeepTestEnabled()) return ConsoleHookResult::Hide;
	return ConHookPeepsNoNetwork(echo);
}

std::optional<TileIndex> ConsoleTileArgument(std::string_view x_arg, std::string_view y_arg)
{
	const std::optional<uint> x = ParseArg<uint>(x_arg);
	const std::optional<uint> y = ParseArg<uint>(y_arg);
	if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return std::nullopt;
	return TileXY(*x, *y);
}

std::optional<CompanyID> CompanyArgument(std::string_view arg)
{
	const std::optional<uint> number = ParseArg<uint>(arg);
	if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return std::nullopt;
	return CompanyID(*number - 1);
}

std::optional<VehicleType> VehicleTypeArgument(std::string_view arg)
{
	if (arg == "rail") return VehicleType::Train;
	if (arg == "road") return VehicleType::Road;
	if (arg == "ship") return VehicleType::Ship;
	if (arg == "air") return VehicleType::Aircraft;
	return std::nullopt;
}

static bool ConCargoDestInfo(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Show how cargo destinations are doing: deliveries, waiting packets and route tables. Usage: 'cargodest_info'.");
		return true;
	}

	uint64_t directed_waiting = 0, undirected_waiting = 0, parked_waiting = 0, parked_routable = 0, directed_aboard = 0, undirected_aboard = 0;
	uint stations_with_routes = 0;
	uint64_t routes_live = 0, routes_stale = 0, routes_broken = 0, route_hops = 0;
	for (const Station *st : Station::Iterate()) {
		for (CargoType cargo{}; cargo < NUM_CARGO; cargo++) {
			const GoodsEntry &ge = st->goods[cargo];
			if (ge.data == nullptr) continue;
			if (!ge.data->routes.empty()) stations_with_routes++;
			bool routable = false;
			for (const auto &[id, route] : ge.data->routes) {
				if (route.IsBroken()) {
					routes_broken++;
				} else if (route.stale) {
					routes_stale++;
				} else {
					routes_live++;
					route_hops += route.hops.size();
					routable = true;
				}
			}
			for (StationCargoList::ConstIterator it = ge.data->cargo.Packets()->begin(); it != ge.data->cargo.Packets()->end(); it++) {
				const CargoPacket *cp = *it;
				if (!cp->HasDestination()) {
					undirected_waiting += cp->Count();
				} else if (it.GetKey() == StationID::Invalid()) {
					parked_waiting += cp->Count();
					if (routable) parked_routable += cp->Count();
				} else {
					directed_waiting += cp->Count();
				}
			}
		}
	}
	for (const Vehicle *v : Vehicle::Iterate()) {
		for (const CargoPacket *cp : *v->cargo.Packets()) {
			if (cp->HasDestination()) directed_aboard += cp->Count(); else undirected_aboard += cp->Count();
		}
	}

	const CargoDeliveryStats &stats = _cargo_delivery_stats;
	IConsolePrint(CC_INFO, "Delivered: {} at destination, {} undirected, {} elsewhere, {} transferred on the way", stats.at_destination, stats.undirected, stats.elsewhere, stats.transferred);
	IConsolePrint(CC_INFO, "Waiting at stations: {} directed, {} waiting for a route ({} of them where routes exist), {} undirected", directed_waiting, parked_waiting, parked_routable, undirected_waiting);
	IConsolePrint(CC_INFO, "Aboard vehicles: {} directed, {} undirected", directed_aboard, undirected_aboard);
	IConsolePrint(CC_INFO, "Routing: {} station cargo entries with routes, {} live routes averaging {:.1f} hops, {} stale, {} broken", stations_with_routes, routes_live, routes_live > 0 ? static_cast<double>(route_hops) / routes_live : 0.0, routes_stale, routes_broken);
	return true;
}

/** The rail a test command builds for @p company: electrified where it has it, since the train set sells no engine for plain rail. */
RailType TestRailType(CompanyID company)
{
	return HasRailTypeAvail(company, RAILTYPE_ELECTRIC) ? RAILTYPE_ELECTRIC : RAILTYPE_RAIL;
}

/** Find a flat, clear w by h rectangle whose north corner lies within radius tiles of centre. */
TileIndex FindFlatClearArea(TileIndex centre, uint w, uint h, uint radius)
{
	for (uint r = 1; r <= radius; r++) {
		for (int dy = -static_cast<int>(r); dy <= static_cast<int>(r); dy++) {
			for (int dx = -static_cast<int>(r); dx <= static_cast<int>(r); dx++) {
				if (abs(dx) != static_cast<int>(r) && abs(dy) != static_cast<int>(r)) continue;
				TileIndex origin = TileAddWrap(centre, dx, dy);
				if (origin == INVALID_TILE) continue;
				const uint height = TileHeight(origin);
				bool usable = true;
				for (uint y = 0; y < h && usable; y++) {
					for (uint x = 0; x < w; x++) {
						TileIndex tile = TileAddWrap(origin, x, y);
						if (tile == INVALID_TILE || !IsTileType(tile, TileType::Clear) || GetTileSlope(tile) != SLOPE_FLAT || TileHeight(tile) != height) {
							usable = false;
							break;
						}
					}
				}
				if (usable) return origin;
			}
		}
	}
	return INVALID_TILE;
}

/** Point every order to one station at another instead, for testing what cargo does when a route disappears. */
static bool ConCargoDestReorder(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Replace every vehicle order to station <drop> with an order to <replacement>. Usage: 'cargodest_reorder <drop> <replacement>'.");
		return true;
	}
	if (argv.size() != 3) return false;
	const std::optional<uint16_t> drop_raw = ParseArg<uint16_t>(argv[1]);
	const std::optional<uint16_t> replacement_raw = ParseArg<uint16_t>(argv[2]);
	if (!drop_raw.has_value() || !replacement_raw.has_value()) return false;
	const StationID drop{*drop_raw};
	const StationID replacement{*replacement_raw};
	if (!Station::IsValidID(drop) || !Station::IsValidID(replacement)) {
		IConsolePrint(CC_ERROR, "Both stations must exist.");
		return true;
	}

	uint changed = 0;
	for (Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->orders == nullptr || v != v->FirstShared()) continue;
		for (VehicleOrderID index = 0; index < v->GetNumOrders(); index++) {
			const Order *order = v->GetOrder(index);
			if (!order->IsType(OT_GOTO_STATION) || order->GetDestination().ToStationID() != drop) continue;
			Order order_new = *order;
			order_new.MakeGoToStation(replacement);
			order_new.SetNonStopType(order->GetNonStopType());
			order_new.SetStopLocation(order->GetStopLocation());
			AutoRestoreBackup cur_company(_current_company, v->owner);
			CmdDeleteOrder({DoCommandFlag::Execute}, v->index, index);
			CmdInsertOrder({DoCommandFlag::Execute}, InsertOrderCmdData(v->index, index, order_new));
			changed++;
		}
	}
	IConsolePrint(CC_INFO, "Replaced {} orders.", changed);
	return true;
}

/** Peep passengers in a cargo list. */
template <class Tlist>
static uint PeepsIn(const Tlist &list)
{
	uint peeps = 0;
	for (typename Tlist::ConstIterator it = list.Packets()->begin(); it != list.Packets()->end(); ++it) {
		const CargoPacket *cp = *it;
		if (cp->GetPeepTrip().IsValid()) peeps += cp->Count();
	}
	return peeps;
}

uint64_t PeepSwitchDigest(StationID left_out)
{
	uint64_t digest = 0xCBF29CE484222325ULL;
	const auto mix = [&](uint64_t value) { digest = MixDigest(digest, value); };
	const auto fold = [&](const auto &set) {
		for (const auto &[station, cargo, industry] : set) {
			if (station == left_out) continue;
			mix(station.base());
			mix(cargo);
			mix(industry.base());
		}
	};
	fold(_peep_world.suppliers_off);
	mix(UINT64_MAX);
	fold(_peep_world.takers_off);
	return digest;
}

uint CountStationsOutOfReach()
{
	uint out_of_reach = 0;
	for (const Industry *industry : Industry::Iterate()) {
		if (industry->neutral_station != nullptr) continue;
		for (const Station *st : industry->stations_near) {
			bool reached = false;
			for (const TileIndex tile : industry->location) {
				reached |= IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == industry->index && StationReachesIndustryTile(st, tile);
			}
			if (reached) continue;
			if (out_of_reach < 5) IConsolePrint(CC_WARNING, "  station {} is listed near industry {} but reaches none of its tiles", st->index, industry->index);
			out_of_reach++;
		}
	}
	return out_of_reach;
}

static bool ConPeepsCheck(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Check that the peep ledger matches the passengers peeps ride as, and that homes and jobs match the buildings. Usage: 'peeps_check'.");
		return true;
	}

	btree::btree_map<PeepTrip, uint64_t> cargo_by_trip;
	for (const CargoPacket *cp : CargoPacket::Iterate()) {
		if (cp->GetPeepTrip().IsValid()) cargo_by_trip[cp->GetPeepTrip()] += cp->Count();
	}

	std::vector<uint8_t> seen(_peep_world.peeps.size());
	uint64_t duplicates = 0;
	uint64_t not_riding = 0;
	uint64_t mismatched = 0;
	uint64_t ledger_riders = 0;
	for (const auto &[trip, riders] : _peep_world.ledger) {
		for (uint32_t i = riders.head; i < riders.peeps.size(); i++) {
			const uint32_t index = riders.peeps[i];
			if (seen[index]++ > 0) duplicates++;
			if (_peep_world.peeps[index].state != PeepState::Riding) not_riding++;
		}
		ledger_riders += riders.Count();
		auto cargo = cargo_by_trip.find(trip);
		const uint64_t carried = cargo == cargo_by_trip.end() ? 0 : cargo->second;
		if (carried != riders.Count()) {
			if (mismatched < 5) IConsolePrint(CC_WARNING, "  trip {} -> {}: {} in the ledger, {} in cargo", trip.from, trip.to, riders.Count(), carried);
			mismatched++;
		}
	}
	uint64_t tagged_cargo = 0;
	for (const auto &[trip, carried] : cargo_by_trip) {
		tagged_cargo += carried;
		if (_peep_world.ledger.contains(trip)) continue;
		if (mismatched < 5) IConsolePrint(CC_WARNING, "  trip {} -> {}: none in the ledger, {} in cargo", trip.from, trip.to, carried);
		mismatched++;
	}
	const uint64_t riding = std::ranges::count_if(_peep_world.peeps, [](const Peep &peep) { return peep.state == PeepState::Riding; });
	uint64_t aboard = 0;
	uint64_t parked = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle()) continue;
		uint64_t in_vehicle = 0;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) in_vehicle += PeepsIn(u->cargo);
		aboard += in_vehicle;
		if (v->IsStoppedInDepot()) parked += in_vehicle;
	}
	IConsolePrint(CC_INFO, "  {} peeps aboard vehicles, {} of them in vehicles stopped in a depot", aboard, parked);

	const bool ok = mismatched == 0 && duplicates == 0 && not_riding == 0 && riding == ledger_riders;
	IConsolePrint(ok ? CC_INFO : CC_ERROR, "Peep ledger {}: {} riding peeps, {} in the ledger, {} peep passengers in cargo, {} trips differ, {} listed twice, {} listed but not riding",
			ok ? "ok" : "BROKEN", riding, ledger_riders, tagged_cargo, mismatched, duplicates, not_riding);

	const std::vector<std::string> name_faults = LineNameFaults();
	for (const std::string &fault : name_faults) IConsolePrint(CC_WARNING, "  {}", fault);
	IConsolePrint(name_faults.empty() ? CC_INFO : CC_ERROR, "Line names {}: {} lines, {} faults", name_faults.empty() ? "ok" : "BROKEN", Line::GetNumItems(), name_faults.size());

	uint lines_apart = 0;
	for (const Line *line : Line::Iterate()) {
		if (!line->yesterday.closed) continue;
		const LineRiderSums sums = YesterdayRiders(*line);
		if (sums.agree) continue;
		IConsolePrint(CC_WARNING, "  line {}: {} riders yesterday by the hour, {} by run", line->index, sums.by_hour, sums.by_run);
		lines_apart++;
	}
	IConsolePrint(lines_apart == 0 ? CC_INFO : CC_ERROR, "Line riders {}: {} lines whose two counts differ", lines_apart == 0 ? "ok" : "BROKEN", lines_apart);

	/* Every resident and worker sits in the list of the building its home or work names, and town population counts the residents. */
	uint64_t bad_lists = 0;
	uint64_t over_capacity = 0;
	uint64_t listed_residents = 0;
	uint64_t listed_workers = 0;
	uint64_t open_buildings = 0;
	for (const auto &[tile, building] : _peep_world.buildings) {
		uint32_t residents = 0;
		for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) {
			if (_peep_world.peeps[index].home != tile) bad_lists++;
			residents++;
		}
		uint32_t workers = 0;
		for (uint32_t index = building.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
			if (_peep_world.peeps[index].work != tile) bad_lists++;
			workers++;
		}
		uint32_t night_workers = 0;
		for (uint32_t index = building.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
			if (_peep_world.peeps[index].night_shift) night_workers++;
		}
		if (residents != building.residents || workers != building.workers || night_workers != building.night_workers) bad_lists++;
		if (_peep_world.HasOpenJobAt(tile) != building.HasOpenJob()) bad_lists++;
		if (building.HasOpenJob()) open_buildings++;
		/* A company site keeps its workers past its jobs while its held days do. */
		const auto held = _peep_world.company_held.find(tile);
		const bool overfilled = held == _peep_world.company_held.end() ? building.workers > building.jobs || building.night_workers > building.night_jobs :
				building.workers - building.night_workers > held->second.DayKept(0) || building.night_workers > held->second.NightKept(0);
		if (building.residents > building.places || overfilled) over_capacity++;
		listed_residents += residents;
		listed_workers += workers;
	}
	uint64_t open_bits = 0;
	for (const uint64_t word : _peep_world.open_jobs) open_bits += CountBits(word);
	if (open_bits != open_buildings) bad_lists++;
	uint64_t housed = 0;
	uint64_t working = 0;
	uint64_t free_slots = 0;
	btree::btree_map<TownID, uint64_t> town_residents;
	uint64_t family_off = 0;
	for (const Peep &peep : _peep_world.peeps) {
		if (peep.state == PeepState::Free) {
			free_slots++;
			continue;
		}
		if (peep.home != INVALID_TILE) {
			housed++;
			/* A home that is no house would read some other tile's town, so it only counts against the buildings below. */
			if (IsTileType(peep.home, TileType::House)) town_residents[PeepHomeTown(peep)]++;
		}
		if (peep.family != TownID::Invalid() && (!Town::IsValidID(peep.family) || peep.family == PeepHomeTown(peep))) family_off++;
		/* Drivers sit on their base's roster, never on a workplace's workers. */
		if (peep.work != INVALID_TILE && !peep.driver) working++;
		if (peep.night_shift && peep.work == INVALID_TILE) bad_lists++;
		/* A lunch mark is the job's own tile, and night shifts eat none. A job lost under the mark leaves it until the shift's next wake. */
		if (peep.state == PeepState::AtWork && peep.target != INVALID_TILE && peep.work != INVALID_TILE && (peep.target != peep.work || peep.night_shift)) bad_lists++;
		/* Out for lunch is a day job's walk or sit, since losing the job ends it. */
		const bool out_for_lunch = peep.state == PeepState::Walking || peep.state == PeepState::Visiting;
		if (peep.purpose == PeepPurpose::Lunch && (peep.work == INVALID_TILE || peep.night_shift || !out_for_lunch)) bad_lists++;
		if (peep.Age() != PeepAge::Adult && (peep.work != INVALID_TILE || peep.seeks_work || peep.night_owl)) bad_lists++;
		if (peep.purpose == PeepPurpose::School && peep.Age() != PeepAge::Kid && peep.Age() != PeepAge::Student) bad_lists++;
		if (peep.purpose == PeepPurpose::Bar && peep.Age() != PeepAge::Retired) bad_lists++;
		if (peep.purpose == PeepPurpose::Escort && (peep.state != PeepState::Walking || peep.night_shift)) bad_lists++;
		if (peep.purpose == PeepPurpose::Retry && (peep.state != PeepState::Home || peep.Age() != PeepAge::Adult || peep.night_shift)) bad_lists++;
	}
	uint64_t town_mismatches = 0;
	if (_peep_world.populated) {
		for (const Town *town : Town::Iterate()) {
			auto it = town_residents.find(town->index);
			const uint64_t residents = it == town_residents.end() ? 0 : it->second;
			if (residents == town->cache.population) continue;
			if (town_mismatches < 5) IConsolePrint(CC_WARNING, "  town {}: population {}, {} peeps live there", town->index, town->cache.population, residents);
			town_mismatches++;
		}
	}
	/* A load puts right a building the map disagrees with, and only a joining client loads, so a mismatch would desync. */
	uint64_t building_mismatches = 0;
	uint64_t houses = 0;
	uint64_t homes = 0;
	if (_peep_world.populated) {
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsTileType(tile, TileType::House) || !IsHouseCompleted(tile)) continue;
			const HouseSpec *spec = HouseSpec::Get(GetHouseType(tile));
			const uint places = PeepHousePlaces(tile, spec);
			const uint jobs = HouseJobs(spec);
			/* Every container home has its record and its residents, so an empty one would never come down. */
			if (IsPeepContainerHouse(spec->Index()) && places == 0) building_mismatches++;
			if (places == 0 && jobs == 0) continue;
			houses++;
			auto it = _peep_world.buildings.find(tile);
			const uint residents = PeepHousePopulation(tile, spec);
			if (places > 0) {
				homes++;
				if (!_peep_world.town_homes.contains({GetTownIndex(tile), tile})) building_mismatches++;
			}
			if (it == _peep_world.buildings.end() || it->second.places != places || it->second.jobs != jobs || it->second.night_jobs != HouseNightJobs(spec) ||
					it->second.residents != residents) {
				building_mismatches++;
			}
		}
	}
	/* Every industry has a crew on a tile it keeps, whose workplace lists its jobs. */
	uint64_t crews_off = 0;
	if (_peep_world.populated) {
		for (const Industry *industry : Industry::Iterate()) {
			auto crew = _peep_world.crews.find(industry->index);
			if (crew == _peep_world.crews.end()) {
				crews_off++;
				continue;
			}
			auto it = _peep_world.buildings.find(crew->second.tile);
			if (!IsPeepCrewTile(industry, crew->second.tile) || it == _peep_world.buildings.end() || it->second.jobs != PeepCrewHiredJobs(crew->second, industry) || it->second.places != 0) crews_off++;
		}
	}
	if (_peep_world.crews.size() != (_peep_world.populated ? Industry::GetNumItems() : 0)) crews_off++;
	crews_off += PeepStocksOff();
	crews_off += PeepPowerOff();
	/* Every grocery keeps a store at its crew's work tile, which a load matches to the map, so a missing or stray one desyncs a joining client. */
	uint64_t groceries = 0;
	if (_peep_world.populated) {
		for (const Industry *industry : Industry::Iterate()) {
			if (!PeepStoreKindsOf(industry->type).Test(PeepStoreKind::Grocery)) continue;
			groceries++;
			auto crew = _peep_world.crews.find(industry->index);
			if (crew == _peep_world.crews.end() || !_peep_world.stores.contains(crew->second.tile)) building_mismatches++;
		}
	}
	if (groceries != _peep_world.stores.size()) building_mismatches++;
	building_mismatches += PeepStoresOff();
	building_mismatches += PeepSitesOff();
	building_mismatches += PeepDepotsOff();
	building_mismatches += PeepHqsOff();
	building_mismatches += PeepStationsOff();
	building_mismatches += PeepHeldJobsOff();
	building_mismatches += PeepRostersOff();
	building_mismatches += PeepDriversOff();
	building_mismatches += PeepCarsOff();
	if (houses + _peep_world.crews.size() + _peep_world.depots.size() + _peep_world.hqs.size() + _peep_world.stations.size() != _peep_world.buildings.size() || homes != _peep_world.town_homes.size()) building_mismatches++;
	/* Empty homes and their counts per town are what a load keeps and rebuilds, so a stale one breaks the save and a count drift desyncs a joining client. */
	btree::btree_map<TownID, uint32_t> empty_per_town;
	for (const auto &[tile, home] : _peep_world.empty_homes) {
		auto it = _peep_world.buildings.find(tile);
		if (!IsTileType(tile, TileType::House) || !IsHouseCompleted(tile) || it == _peep_world.buildings.end() || it->second.places == 0 || it->second.residents != 0 ||
				!_peep_world.town_homes.contains({GetTownIndex(tile), tile})) {
			building_mismatches++;
			continue;
		}
		empty_per_town[GetTownIndex(tile)]++;
	}
	if (empty_per_town != _peep_world.empty_home_towns) building_mismatches++;
	/* Container homes, their towns' lists and the debts are what a load keeps and rebuilds, so a drift desyncs a joining client. */
	btree::btree_set<std::pair<TownID, TileIndex>> town_containers;
	btree::btree_map<std::pair<TownID, CompanyID>, int32_t> displaced_debts;
	for (const auto &[tile, container] : _peep_world.containers) {
		auto it = _peep_world.buildings.find(tile);
		if (!IsTileType(tile, TileType::House) || !IsPeepContainerHouse(GetHouseType(tile)) || it == _peep_world.buildings.end() ||
				it->second.residents != container.occupants || _peep_world.empty_homes.contains(tile) || (container.debt != 0 && !Company::IsValidID(container.company))) {
			building_mismatches++;
			continue;
		}
		town_containers.emplace(GetTownIndex(tile), tile);
		if (container.debt != 0) displaced_debts[{GetTownIndex(tile), container.company}] += container.debt;
	}
	if (town_containers != _peep_world.town_containers || displaced_debts != _peep_world.displaced_debts) building_mismatches++;
	/* Corridor houses and their orders are what a load keeps, and their towns' lists what it rebuilds, so a drift desyncs a joining client. */
	btree::btree_set<std::pair<TownID, TileIndex>> town_corridor;
	btree::btree_set<std::pair<TownID, CompanyID>> corridor_orders;
	for (const auto &[north, house] : _peep_world.corridor_houses) {
		HouseID house_type = IsTileType(north, TileType::House) ? GetHouseType(north) : HouseID{0};
		const bool standing = IsTileType(north, TileType::House) && IsHouseCompleted(north) && GetHouseNorthPart(house_type) == 0;
		auto it = _peep_world.buildings.find(north);
		const uint residents = it == _peep_world.buildings.end() ? 0 : it->second.residents;
		if (!standing || !Company::IsValidID(house.company) || residents != house.residents || _peep_world.empty_homes.contains(north) || _peep_world.containers.contains(north)) {
			building_mismatches++;
			continue;
		}
		if (house.residents > 0) town_corridor.emplace(GetTownIndex(north), north);
		corridor_orders.emplace(GetTownIndex(north), house.company);
	}
	if (town_corridor != _peep_world.town_corridor || corridor_orders.size() != _peep_world.corridor_orders.size()) building_mismatches++;
	for (const auto &[tile, order] : _peep_world.corridor_cleared) {
		if (!corridor_orders.contains(order)) building_mismatches++;
	}
	/* Guests come from the stays and sights from the houses, both rebuilt on load, so a drift desyncs a joining client. */
	btree::btree_map<TownID, uint32_t> guests;
	uint64_t stays_off = 0;
	for (const auto &[index, stay] : _peep_world.stays) {
		if (!stay.with_family) guests[stay.town]++;
		if (index >= _peep_world.peeps.size() || _peep_world.peeps[index].state == PeepState::Free || _peep_world.peeps[index].purpose != PeepPurpose::Tour) {
			stays_off++;
			continue;
		}
		/* A guest in bed lies where its stay says. */
		const Peep &guest = _peep_world.peeps[index];
		if ((stay.bed != INVALID_TILE && stay.nights == 0) || (guest.state == PeepState::Away && guest.place != stay.bed)) stays_off++;
	}
	if (guests != _peep_world.guests) stays_off++;
	btree::btree_map<TownID, TownSights> sights;
	size_t parks = 0;
	if (_peep_world.populated) {
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsTileType(tile, TileType::House) || !IsHouseCompleted(tile)) continue;
			HouseID house = GetHouseType(tile);
			if (GetHouseNorthPart(house) != 0) continue;
			if (IsPeepParkHouse(HouseSpec::Get(house))) parks++;
			const TownSights added = HouseSights(HouseSpec::Get(house));
			if (added.parks == 0 && added.stadiums == 0 && added.hotel_beds == 0) continue;
			TownSights &town = sights[GetTownIndex(tile)];
			town.parks += added.parks;
			town.stadiums += added.stadiums;
			town.hotel_beds += added.hotel_beds;
		}
	}
	const auto same_sights = [](const auto &a, const auto &b) {
		return a.first == b.first && a.second.parks == b.second.parks && a.second.stadiums == b.second.stadiums && a.second.hotel_beds == b.second.hotel_beds;
	};
	const uint64_t sights_off = std::ranges::equal(sights, _peep_world.sights, same_sights) && parks == _peep_world.park_blocks.size() ? 0 : 1;
	/* A stale zone is a map write no setter marked. A joining client would read the same stale zone, but a client-only flood would not. */
	const std::vector<StationID> stale_zones = StaleWalkZones();
	for (size_t i = 0; i < std::min<size_t>(stale_zones.size(), 5); i++) IConsolePrint(CC_WARNING, "  walk zone of station {} differs from the map", stale_zones[i]);
	/* Growth builds only a zone's own kind in it. A player may build anything there, which no test does. */
	const uint town_zone_tiles_off = CountTownZoneTilesOff();
	const uint out_of_reach = CountStationsOutOfReach();
	const bool homes_ok = bad_lists == 0 && over_capacity == 0 && listed_residents == housed && listed_workers == working && free_slots == _peep_world.free.size() &&
			town_mismatches == 0 && building_mismatches == 0 && family_off == 0 && stays_off == 0 && sights_off == 0 && crews_off == 0 && stale_zones.empty() &&
			town_zone_tiles_off == 0 && out_of_reach == 0;
	IConsolePrint(homes_ok ? CC_INFO : CC_ERROR, "Peep homes {}: {} housed, {} listed, {} working, {} listed, {} bad list entries, {} buildings over capacity, {} free slots, {} known free, {} towns off, {} buildings off the map, {} family towns off, {} stays off, {} sights off, {} crews off, {} walk zones stale, {} town zone tiles off, {} stations out of reach",
			homes_ok ? "ok" : "BROKEN", housed, listed_residents, working, listed_workers, bad_lists, over_capacity, free_slots, _peep_world.free.size(), town_mismatches, building_mismatches, family_off,
			stays_off, sights_off, crews_off, stale_zones.size(), town_zone_tiles_off, out_of_reach);

	std::vector<IndustryID> crowded;
	for (const Industry *industry : Industry::Iterate()) {
		if (IndustryRingHoldsBlocker(industry)) crowded.push_back(industry->index);
	}
	for (size_t i = 0; i < std::min<size_t>(crowded.size(), 5); i++) IConsolePrint(CC_WARNING, "  a building stands beside industry {}", crowded[i]);
	IConsolePrint(crowded.empty() ? CC_INFO : CC_ERROR, "Industry rings {}: {} industries with a building beside them", crowded.empty() ? "ok" : "BROKEN", crowded.size());
	std::vector<std::string> plan_breaks = PeepStockPlanBreaks();
	std::ranges::move(PeepShelfDayBreaks(), std::back_inserter(plan_breaks));
	uint key_rounds = 0;
	std::ranges::move(PeepLinkedBreaks(key_rounds), std::back_inserter(plan_breaks));
	for (size_t shown = 0; shown < plan_breaks.size() && shown < 5; shown++) IConsolePrint(CC_WARNING, "  {}", plan_breaks[shown]);
	IConsolePrint(plan_breaks.empty() ? CC_INFO : CC_ERROR, "Demand plans {}: {} breaks, key pass {} rounds", plan_breaks.empty() ? "ok" : "BROKEN", plan_breaks.size(), key_rounds);
	const std::vector<std::string> book_breaks = FreightBookBreaks();
	for (size_t shown = 0; shown < book_breaks.size() && shown < 5; shown++) IConsolePrint(CC_WARNING, "  {}", book_breaks[shown]);
	IConsolePrint(book_breaks.empty() ? CC_INFO : CC_ERROR, "Freight book {}: {} plans, {} breaks", book_breaks.empty() ? "ok" : "BROKEN", _peep_world.freight.plans.size(), book_breaks.size());
	const std::vector<std::string> wait_breaks = FreightWaitBreaks();
	for (size_t shown = 0; shown < wait_breaks.size() && shown < 5; shown++) IConsolePrint(CC_WARNING, "  {}", wait_breaks[shown]);
	IConsolePrint(wait_breaks.empty() ? CC_INFO : CC_ERROR, "Freight waits {}: {} vehicles, {} breaks", wait_breaks.empty() ? "ok" : "BROKEN", _peep_world.freight_waits.size(), wait_breaks.size());
	IConsolePrint(CC_INFO, "Peep switches: {} supplier off, {} taker off, digest {:016x}", _peep_world.suppliers_off.size(), _peep_world.takers_off.size(), PeepSwitchDigest());
	return true;
}

static bool ConPeepsBreak(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Break what peeps ride on, for testing. 'station' clears the station with the most peeps waiting, "
				"'vehicle' deletes, 'crash' crashes and 'park' sends to a depot to stop the vehicle with the most peeps aboard. "
				"'stay' clears the station most guests have their bed near, 'home' demolishes the home of a guest staying over, 'hotel' demolishes a hotel in the town with the most guests, "
				"'store' demolishes a store in the town with the most residents that has one. "
				"Usage: 'peeps_break <station|vehicle|crash|park|stay|home|hotel|store>'.");
		return true;
	}
	if (argv.size() != 2) return false;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return true;

	if (argv[1] == "stay") {
		btree::btree_map<StationID, uint> guests_near;
		for (const auto &[index, stay] : _peep_world.stays) {
			if (stay.bed == INVALID_TILE) continue;
			static std::vector<const Station *> reaching;
			WalkStationsReaching(stay.bed, reaching);
			for (const Station *st : reaching) guests_near[st->index]++;
		}
		auto busiest = std::ranges::max_element(guests_near, {}, &std::pair<const StationID, uint>::second);
		if (busiest == guests_near.end()) {
			IConsolePrint(CC_WARNING, "No guest is staying over near a station.");
			return true;
		}
		Station *st = Station::Get(busiest->first);
		AutoRestoreBackup cur_company(_current_company, st->owner);
		uint tiles = 0;
		const Rect &area = st->rect;
		for (TileIndex tile : TileArea(TileXY(area.left, area.top), TileXY(area.right, area.bottom))) {
			if (!IsTileType(tile, TileType::Station) || GetStationIndex(tile) != busiest->first) continue;
			if (Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile).Succeeded()) tiles++;
		}
		IConsolePrint(CC_INFO, "Cleared {} tiles of station {} with {} guests' beds near it.", tiles, busiest->first, busiest->second);
		return true;
	}

	if (argv[1] == "home") {
		auto guest = std::ranges::find_if(_peep_world.stays, [](const auto &entry) { return entry.second.bed != INVALID_TILE && _peep_world.peeps[entry.first].home != INVALID_TILE; });
		if (guest == _peep_world.stays.end()) {
			IConsolePrint(CC_WARNING, "No guest is staying over.");
			return true;
		}
		const TileIndex home = _peep_world.peeps[guest->first].home;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		const CommandCost cleared = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, home);
		IConsolePrint(CC_INFO, "Demolishing the home at {} of guest {}: {}.", home, guest->first, cleared.Succeeded() ? "ok" : "failed");
		return true;
	}

	if (argv[1] == "store") {
		const Industry *store = nullptr;
		for (const Industry *industry : Industry::Iterate()) {
			if (!IsPeepStoreType(industry->type)) continue;
			if (store != nullptr && industry->town->cache.population <= store->town->cache.population) continue;
			store = industry;
		}
		if (store == nullptr) {
			IConsolePrint(CC_WARNING, "No town has a store.");
			return true;
		}
		const TileIndex tile = store->location.tile;
		const uint32_t residents = store->town->cache.population;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		const CommandCost cleared = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
		IConsolePrint(CC_INFO, "Demolishing the store at {} in a town of {} residents: {}.", tile, residents, cleared.Succeeded() ? "ok" : "failed");
		return true;
	}

	if (argv[1] == "hotel") {
		btree::btree_map<TownID, uint> staying;
		for (const auto &[index, stay] : _peep_world.stays) {
			if (stay.bed != INVALID_TILE) staying[stay.town]++;
		}
		/* Beds sit on a hotel's north tile only, so this finds whole hotels. */
		TileIndex hotel = INVALID_TILE;
		uint most = 0;
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsTileType(tile, TileType::House) || HouseBeds(HouseSpec::Get(GetHouseType(tile))) == 0) continue;
			auto it = staying.find(GetTownIndex(tile));
			if (it == staying.end() || it->second <= most) continue;
			most = it->second;
			hotel = tile;
		}
		if (hotel == INVALID_TILE) {
			IConsolePrint(CC_WARNING, "No town with guests staying over has a hotel.");
			return true;
		}
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		const CommandCost cleared = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, hotel);
		IConsolePrint(CC_INFO, "Demolishing the hotel at {} in a town with {} guests staying over: {}.", hotel, most, cleared.Succeeded() ? "ok" : "failed");
		return true;
	}

	if (argv[1] == "station") {
		Station *busiest = nullptr;
		uint most = 0;
		for (Station *st : Station::Iterate()) {
			if (st->goods[cargo].data == nullptr) continue;
			const uint waiting = PeepsIn(st->goods[cargo].data->cargo);
			if (waiting > most) {
				most = waiting;
				busiest = st;
			}
		}
		if (busiest == nullptr) {
			IConsolePrint(CC_WARNING, "No station has peeps waiting.");
			return true;
		}
		AutoRestoreBackup cur_company(_current_company, busiest->owner);
		const StationID cleared = busiest->index;
		uint tiles = 0;
		const Rect &area = busiest->rect;
		for (TileIndex tile : TileArea(TileXY(area.left, area.top), TileXY(area.right, area.bottom))) {
			if (!IsTileType(tile, TileType::Station) || GetStationIndex(tile) != cleared) continue;
			if (Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile).Succeeded()) tiles++;
		}
		IConsolePrint(CC_INFO, "Cleared {} tiles of station {} with {} peeps waiting.", tiles, cleared, most);
		return true;
	}

	if (argv[1] == "vehicle" || argv[1] == "crash" || argv[1] == "park") {
		Vehicle *busiest = nullptr;
		uint most = 0;
		for (Vehicle *v : Vehicle::Iterate()) {
			if (!v->IsPrimaryVehicle() || v->vehstatus.Test(VehState::Crashed)) continue;
			/* A vehicle at a stop could let its peeps off there on the way to the depot. */
			if (argv[1] == "park" && v->current_order.IsType(OT_LOADING)) continue;
			uint aboard = 0;
			for (const Vehicle *u = v; u != nullptr; u = u->Next()) aboard += PeepsIn(u->cargo);
			if (aboard > most) {
				most = aboard;
				busiest = v;
			}
		}
		if (busiest == nullptr) {
			IConsolePrint(CC_WARNING, "No vehicle has peeps aboard.");
			return true;
		}
		const VehicleID broken = busiest->index;
		if (argv[1] == "park") {
			AutoRestoreBackup cur_company(_current_company, busiest->owner);
			const CommandCost sent = Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, broken, DepotCommandFlag{}, {});
			IConsolePrint(CC_INFO, "Sending vehicle {} with {} peeps aboard to a depot: {}.", broken, most, sent.Succeeded() ? "ok" : "failed");
			return true;
		}
		if (argv[1] == "crash") {
			busiest->Crash();
		} else if (busiest->type == VehicleType::Train) {
			DeleteVisibleTrain(Train::From(busiest));
		} else {
			delete busiest;
		}
		IConsolePrint(CC_INFO, "{} vehicle {} with {} peeps aboard.", argv[1] == "crash" ? "Crashed" : "Deleted", broken, most);
		return true;
	}
	return false;
}

static bool ConPeepsInfo(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Show peep counts, trips and tick cost. 'peeps_info reset' clears the timing and trip counters. Usage: 'peeps_info [reset]'.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "reset") {
		_peep_tick_stats = {};
		_peep_trip_stats = {};
		_peep_trip_stats.since = _scaled_tick_counter;
		_walk_zone_stats = {};
		return true;
	}

	std::array<uint64_t, to_underlying(PeepState::End)> per_state{};
	std::array<uint64_t, to_underlying(PeepHabit::End)> per_habit{};
	std::array<uint64_t, PEEP_APPETITES> per_appetite{};
	uint64_t homeless = 0;
	uint64_t seekers = 0;
	uint64_t employed = 0;
	uint64_t with_family = 0;
	uint64_t night_owls = 0;
	uint64_t night_owls_idle = 0;
	uint64_t night_workers = 0;
	uint64_t checking_rides = 0;
	std::array<uint64_t, to_underlying(PeepAge::End)> per_age{};
	for (const Peep &peep : _peep_world.peeps) {
		per_state[to_underlying(peep.state)]++;
		if (peep.state == PeepState::Free) continue;
		per_habit[peep.habit]++;
		per_age[peep.age]++;
		per_appetite[peep.appetite]++;
		if (peep.night_owl) night_owls++;
		if (peep.night_owl && peep.work == INVALID_TILE) night_owls_idle++;
		if (peep.night_shift) night_workers++;
		if (peep.checks_rides) checking_rides++;
		if (peep.family != TownID::Invalid()) with_family++;
		if (peep.home == INVALID_TILE) homeless++;
		if (peep.seeks_work) seekers++;
		if (peep.work != INVALID_TILE) employed++;
	}
	uint64_t jobs = 0;
	uint64_t night_jobs = 0;
	uint64_t night_workplaces = 0;
	uint64_t workplaces = 0;
	uint64_t homes = 0;
	for (const auto &[tile, building] : _peep_world.buildings) {
		jobs += building.jobs;
		night_jobs += building.night_jobs;
		if (building.night_jobs > 0) night_workplaces++;
		if (building.jobs > 0) workplaces++;
		if (building.places > 0) homes++;
	}
	const size_t wheel_bytes = (_peep_world.wheel_heads.capacity() + _peep_world.wheel_next.capacity() + _peep_world.due.capacity()) * sizeof(uint32_t);
	const size_t peep_bytes = _peep_world.peeps.capacity() * sizeof(Peep);

	uint64_t town_population = 0;
	for (const Town *town : Town::Iterate()) town_population += town->cache.population;

	const uint64_t living = _peep_world.peeps.size() - per_state[to_underlying(PeepState::Free)];
	IConsolePrint(CC_INFO, "Peeps: {} in {} homes, towns hold {} residents{}", living - homeless, homes, town_population, _peep_world.populated ? "" : " (peeps move in on the first tick)");
	IConsolePrint(CC_INFO, "  {} riding on after their home was removed, {} free slots", homeless, per_state[to_underlying(PeepState::Free)]);
	IConsolePrint(CC_INFO, "  work: {} look for work, {} employed, {} unemployed, {} jobs in {} workplaces, {} open",
			seekers, employed, seekers - employed, jobs, workplaces, jobs - employed);
	uint64_t depot_jobs = 0;
	uint64_t depot_workers = 0;
	for (const auto &[id, counted] : _peep_world.depots) {
		depot_jobs += counted.jobs;
		depot_workers += _peep_world.buildings.find(Depot::Get(id)->xy)->second.workers;
	}
	IConsolePrint(CC_INFO, "  depots: {} mechanic jobs in {} depots, {} filled, {} vehicles based, {} refused visits",
			depot_jobs, _peep_world.depots.size(), depot_workers, _peep_world.depot_bases.size(), _peep_world.depot_refusals.size());
	uint64_t hq_jobs = 0;
	uint64_t hq_workers = 0;
	for (const auto &[company, hq] : _peep_world.hqs) {
		hq_jobs += hq.jobs;
		hq_workers += _peep_world.buildings.find(hq.tile)->second.workers;
	}
	IConsolePrint(CC_INFO, "  HQs: {} office jobs in {} HQs, {} filled", hq_jobs, _peep_world.hqs.size(), hq_workers);
	uint64_t station_jobs = 0;
	uint64_t station_mechanics = 0;
	uint64_t station_workers = 0;
	uint64_t short_stations = 0;
	for (const auto &[id, counted] : _peep_world.stations) {
		station_jobs += counted.jobs;
		station_mechanics += counted.mechanics;
		const PeepBuilding &workplace = _peep_world.buildings.find(counted.tile)->second;
		station_workers += workplace.workers;
		if (workplace.HasOpenJob()) short_stations++;
	}
	IConsolePrint(CC_INFO, "  stations: {} jobs in {} stations ({} hangar mechanics), {} filled, {} short, {} aircraft based",
			station_jobs, _peep_world.stations.size(), station_mechanics, station_workers, short_stations, _peep_world.aircraft_bases.size());
	IConsolePrint(CC_INFO, "  ages: {} adults, {} kids, {} retired, {} students; school runs: {} walked ({} with a parent), {} rode ({} to another town's school), {} rode home, {} with no school in any town, {} with no way there and back",
			per_age[to_underlying(PeepAge::Adult)], per_age[to_underlying(PeepAge::Kid)], per_age[to_underlying(PeepAge::Retired)], per_age[to_underlying(PeepAge::Student)],
			_peep_trip_stats.school_walked,
			_peep_trip_stats.school_escorted, _peep_trip_stats.school_rode, _peep_trip_stats.school_rode_away, _peep_trip_stats.school_rode_home, _peep_trip_stats.school_none,
			_peep_trip_stats.school_no_way);
	IConsolePrint(CC_INFO, "  university runs: {} walked, {} rode, {} reached class, {} rode home, {} with none in reach, {} with rides untimed or past the outing limit, {} with no ride there and back ({} with one there but none back)",
			_peep_trip_stats.study_walked, _peep_trip_stats.study_rode, _peep_trip_stats.study_arrived, _peep_trip_stats.study_rode_home, _peep_trip_stats.study_none,
			_peep_trip_stats.study_far, _peep_trip_stats.study_no_way, _peep_trip_stats.study_no_back);
	uint64_t crew_jobs = 0;
	uint64_t crew_workers = 0;
	uint64_t crew_turnout = 0;
	uint64_t crew_local = 0;
	uint64_t crew_contractors = 0;
	uint64_t crew_output = 0;
	uint64_t crews_full = 0;
	uint64_t crews_floor = 0;
	for (const auto &[industry, crew] : _peep_world.crews) {
		crew_jobs += crew.jobs;
		crew_workers += _peep_world.buildings.find(crew.tile)->second.workers;
		crew_turnout += crew.turnout;
		crew_local += crew.local_turnout;
		crew_contractors += PeepCrewContractors(crew);
		crew_output += crew.output;
		if (crew.output == PEEP_OUTPUT_ONE) crews_full++;
		if (crew.turnout == 0) crews_floor++;
	}
	const size_t crews = std::max<size_t>(1, _peep_world.crews.size());
	IConsolePrint(CC_INFO, "  industries: {} with {} jobs, {} held, last day {} shifts ({} local), {} contractors working, mean output {:.0f}%, {} full, {} with no workers",
			_peep_world.crews.size(), crew_jobs, crew_workers, crew_turnout, crew_local, crew_contractors, crew_output * 100.0 / PEEP_OUTPUT_ONE / crews, crews_full, crews_floor);
	IConsolePrint(CC_INFO, "  industry jobs taken: {} by job seekers, {} by workers leaving a house job, {} peeps want a planned ride after quitting one",
			_peep_trip_stats.industry_hires, _peep_trip_stats.industry_switches, checking_rides);
	IConsolePrint(CC_INFO, "  jobs found online: {} job seekers and {} house job workers hired by a new link or industry, {} of them looking for a way in that day",
			_peep_trip_stats.online_hires, _peep_trip_stats.online_switches, _peep_trip_stats.online_same_day);
	IConsolePrint(CC_INFO, "  broken walks to work: {} kept walks failed their daily check, then {} rode, {} took another job, {} skipped the day; {} near a job with no walk took another after a skipped day",
			_peep_trip_stats.walks_broken, _peep_trip_stats.walks_broke_ride, _peep_trip_stats.walk_job_switches[0], _peep_trip_stats.walks_broke_skipped,
			_peep_trip_stats.walk_job_switches[1]);
	uint64_t stocked = 0;
	uint64_t in_stock = 0;
	uint64_t warehouses = 0;
	uint64_t closed_intakes = 0;
	uint64_t waiting_for_main = 0;
	for (const auto &[id, crew] : _peep_world.crews) {
		if (crew.stocks.empty()) continue;
		stocked++;
		const Industry *industry = Industry::Get(id);
		for (size_t input = 0; input < crew.stocks.size(); input++) {
			const std::optional<PeepStockView> view = PeepIndustryStock(industry, input);
			if (!IsValidCargoType(industry->Accepted()[input].cargo) || !view.has_value()) continue;
			in_stock += industry->Accepted()[input].waiting;
			warehouses += view->warehouse;
			if (view->closed) closed_intakes++;
			if (view->needed) waiting_for_main++;
		}
	}
	IConsolePrint(CC_INFO, "  stock: {} factories hold {} of {} warehouse room, {} intakes closed ({} closed since reset), {} spoiled, {} out of their main input",
			stocked, in_stock, warehouses, closed_intakes, _peep_trip_stats.intakes_closed, _peep_trip_stats.spoiled, waiting_for_main);
	uint64_t above_founding = 0;
	uint64_t towns_held = 0;
	for (const Town *town : Town::Iterate()) {
		if (town->cache.population > town->peep_founding) above_founding += town->cache.population - town->peep_founding;
		if (!PeepTownMayGrow(town)) towns_held++;
	}
	IConsolePrint(CC_INFO, "  homes: {} empty in {} towns, since reset {} emptied ({} for want of power), {} refilled, {} came down, {} towns held from growing, {} residents above founding sizes",
			_peep_world.empty_homes.size(), _peep_world.empty_home_towns.size(), _peep_trip_stats.homes_emptied, _peep_trip_stats.homes_emptied_power,
			_peep_trip_stats.homes_refilled, _peep_trip_stats.homes_demolished, towns_held, above_founding);
	uint64_t waiting = 0;
	for (const auto &[tile, container] : _peep_world.containers) waiting += container.occupants;
	IConsolePrint(CC_INFO, "  displaced: {} waiting in {} container homes, since reset {} displaced, {} containers put up, {} rehoused, {} left the map",
			waiting, _peep_world.containers.size(), _peep_trip_stats.residents_displaced, _peep_trip_stats.containers_built,
			_peep_trip_stats.residents_rehoused, _peep_trip_stats.displaced_left);
	uint64_t corridor_waiting = 0;
	for (const auto &[north, house] : _peep_world.corridor_houses) corridor_waiting += house.residents;
	IConsolePrint(CC_INFO, "  corridors: {} orders, {} houses with {} residents to rehouse, {} tiles cleared, since reset {} rehoused, {} houses cleared",
			_peep_world.corridor_orders.size(), _peep_world.corridor_houses.size(), corridor_waiting, _peep_world.corridor_cleared.size(),
			_peep_trip_stats.corridor_rehoused, _peep_trip_stats.corridor_cleared);
	std::array<uint64_t, PEEP_FOODS> food_stock{};
	uint64_t stocked_stores = 0;
	uint64_t closed_food_intakes = 0;
	for (const auto &[tile, store] : _peep_world.stores) {
		bool any = false;
		for (uint food = 0; food < PEEP_FOODS; food++) {
			food_stock[food] += store.shelves[food].stock;
			if (store.shelves[food].stock > 0) any = true;
			if (store.shelves[food].closed) closed_food_intakes++;
		}
		if (any) stocked_stores++;
	}
	uint64_t fed_towns = 0;
	for (const Town *town : Town::Iterate()) {
		if (PeepTownHasFood(town->index)) fed_towns++;
	}
	/* Stock and flows in resident-days. */
	const auto days = [](uint64_t parts) { return parts / PEEP_FOOD_DAY; };
	IConsolePrint(CC_INFO, "  food: {} groceries, {} with food, in {} towns with food, holding {}/{}/{}/{} resident-days of bread/milk/protein/vegetables, {} intakes closed ({} closed since reset)",
			_peep_world.stores.size(), stocked_stores, fed_towns, days(food_stock[0]), days(food_stock[1]), days(food_stock[2]), days(food_stock[3]), closed_food_intakes,
			_peep_trip_stats.store_intakes_closed);
	uint64_t shop_rides = 0;
	for (const auto &[stations, demand] : _peep_world.shop_demand) shop_rides += demand;
	IConsolePrint(CC_INFO, "  shop demand: {:.0f} rides a day to groceries over {} station pairs, which the plan routes as commutes", shop_rides / 256.0, _peep_world.shop_demand.size());
	IConsolePrint(CC_INFO, "  shopping: {} walked, {} rode, {} no ride to a grocery with food, {} no food in reach, then {} found every food, {} some, {} none; {} resident-days delivered, {} sold, {} spoiled",
			_peep_trip_stats.shop_walked, _peep_trip_stats.shop_ridden, _peep_trip_stats.shop_no_ride, _peep_trip_stats.shop_no_food, _peep_trip_stats.shop_full,
			_peep_trip_stats.shop_short, _peep_trip_stats.shop_empty, days(_peep_trip_stats.food_delivered), days(_peep_trip_stats.food_sold), days(_peep_trip_stats.food_spoiled));
	for (const auto &[name, stats] : {std::pair{"goods trips", _peep_trip_stats.errands[0]}, std::pair{"clinic visits", _peep_trip_stats.errands[1]}, std::pair{"meals out", _peep_trip_stats.errands[2]}}) {
		IConsolePrint(CC_INFO, "  {}: {} walked, {} rode, {} no ride to a store with stock, {} no stock in reach, {} went on to another store, then {} found all, {} some, {} none; {} resident-days taken",
				name, stats.walked, stats.ridden, stats.no_ride, stats.no_stock, stats.went_on, stats.full, stats.some, stats.none, days(stats.taken));
	}
	const PeepTripStats::LunchStats &lunches = _peep_trip_stats.lunches;
	IConsolePrint(CC_INFO, "  lunches: {} ate every food, {} some, {} missed with no stock in walk ({} by industry crews), {} brought from home with no eatery in walk ({} by industry crews), {} walked out; {} resident-days taken",
			lunches.full, lunches.some, lunches.missed, lunches.crew_missed, lunches.brought, lunches.crew_brought, lunches.walked, days(lunches.taken));
	for (uint tapas = 0; tapas < 2; tapas++) {
		const PeepTripStats::BarStats &bar = _peep_trip_stats.bar[tapas];
		IConsolePrint(CC_INFO, "  bar {}: {} walked out, {} ate every food, {} some, {} missed with no stock in walk, {} at home with no eatery in walk",
				tapas ? "tapas" : "breakfasts", bar.walked, bar.full, bar.some, bar.missed, bar.at_home);
	}
	IConsolePrint(CC_INFO, "  bar meals: {} resident-days taken", days(_peep_trip_stats.bar_taken));
	IConsolePrint(CC_INFO, "  founding draws: {} resident-days of food, {} of fuel, goods, medicine and meals, {} short", days(_peep_trip_stats.founding_food),
			days(_peep_trip_stats.founding_wares), days(_peep_trip_stats.founding_short));
	std::array<uint64_t, PEEP_WARES> ware_stock{};
	std::array<uint64_t, 2> shelves{};
	std::array<uint64_t, 2> shelves_stocked{};
	std::array<uint64_t, 2> shelves_closed{};
	std::array<uint64_t, PEEP_WARES - to_underlying(PEEP_FIRST_MEAL_WARE)> menus{};
	btree::btree_set<TileIndex> eateries;
	uint64_t kitchen_shelves = 0;
	uint64_t meals_closed = 0;
	uint64_t menu_digest = 0;
	for (const auto &[key, shelf] : _peep_world.ware_shelves) {
		if (IsPeepMealWare(key.second)) {
			const uint food = to_underlying(key.second) - to_underlying(PEEP_FIRST_MEAL_WARE);
			/* A stale shelf off an industry tile is peeps_check's to report. */
			const bool kitchen = IsTileType(key.first, TileType::Industry) && IsPeepKitchenShelf(key.first, key.second);
			(kitchen ? kitchen_shelves : menus[food])++;
			eateries.insert(key.first);
			ware_stock[to_underlying(key.second)] += shelf.stock;
			if (shelf.closed) meals_closed++;
			menu_digest = MixDigest(menu_digest, static_cast<uint64_t>(key.first.base()) << 8 | food << 1 | kitchen);
			continue;
		}
		const size_t material = IsPeepMaterial(key.second) ? 1 : 0;
		ware_stock[to_underlying(key.second)] += shelf.stock;
		shelves[material]++;
		if (shelf.stock > 0) shelves_stocked[material]++;
		if (shelf.closed) shelves_closed[material]++;
	}
	IConsolePrint(CC_INFO, "  wares: {} shelves, {} stocked, holding {}/{}/{}/{}/{} resident-days of fuel/clothes/furniture/household goods/medicine, {} intakes closed ({} closed since reset); "
			"{} delivered, {} fuel used, {} spoiled", shelves[0], shelves_stocked[0], days(ware_stock[0]), days(ware_stock[1]), days(ware_stock[2]), days(ware_stock[3]),
			days(ware_stock[4]), shelves_closed[0], _peep_trip_stats.ware_intakes_closed, days(_peep_trip_stats.ware_delivered), days(_peep_trip_stats.ware_sold), days(_peep_trip_stats.ware_spoiled));
	const uint64_t meal_stock = std::accumulate(ware_stock.begin() + to_underlying(PEEP_FIRST_MEAL_WARE), ware_stock.end(), uint64_t{0});
	IConsolePrint(CC_INFO, "  meals: {} cafés and restaurants and {} village shops, menus with {}/{}/{}/{}/{}/{}/{} of bread/dairy/meat/eggs/bugs/fish/vegetables and {} kitchen shelves "
			"(digest {:016x}), holding {} resident-days, {} intakes closed", eateries.size(), _peep_world.meal_groceries.size(), menus[0], menus[1], menus[2], menus[3], menus[4], menus[5],
			menus[6], kitchen_shelves, menu_digest, days(meal_stock), meals_closed);
	uint64_t sites = 0;
	for (const auto &[town, list] : _peep_world.building_sites) sites += list.size();
	uint64_t towns_capped = 0;
	for (const Town *town : Town::Iterate()) {
		if (PeepTownSitesFull(town)) towns_capped++;
	}
	/* A person's share of each material is a part of 16, so the stock reads as people the yards could house. */
	IConsolePrint(CC_INFO, "  materials: {} shelves, {} stocked, holding wood/steel/glass for {}/{}/{} people, {} intakes closed; {} delivered, {} used; "
			"{} sites in {} towns, {} towns at their cap; since reset {} started, {} finished at once, {} at the old pace, {} cleared",
			shelves[1], shelves_stocked[1], days(ware_stock[5]), days(ware_stock[6]), days(ware_stock[7]), shelves_closed[1], days(_peep_trip_stats.material_delivered),
			days(_peep_trip_stats.material_used), sites, _peep_world.building_sites.size(), towns_capped, _peep_trip_stats.sites_started, _peep_trip_stats.sites_paid,
			_peep_trip_stats.sites_built, _peep_trip_stats.sites_cleared);
	uint64_t power_need = 0;
	uint64_t power_got = 0;
	uint64_t towns_unpowered = 0;
	const uint64_t stations_giving = std::ranges::count_if(_peep_world.power_stations, [](const auto &entry) {
		return std::ranges::any_of(entry.second.towns, [](const PeepPowerTown &town) { return town.burned > 0; });
	});
	for (const auto &[town, power] : _peep_world.town_power) {
		power_need += power.need;
		power_got += power.got;
		if (power.got == 0) towns_unpowered++;
	}
	uint64_t towns_waiting = 0;
	uint64_t towns_losing = 0;
	for (const Town *town : Town::Iterate()) {
		const std::optional<uint> share = PeepTownPowerShare(town);
		if (!share.has_value() || *share >= PEEP_GROW_POWER) continue;
		towns_waiting++;
		if (*share < PEEP_LEAVE_POWER && town->cache.population > town->peep_founding) towns_losing++;
	}
	IConsolePrint(CC_INFO, "  power: {} towns need {:.1f} t of coal a day, got {:.1f} t from {} power stations, {} towns none, "
			"{} towns wait for power, {} of them under half; {:.1f} t burned ({:.1f} t by residents up to the founding sizes), {:.1f} t short since reset",
			_peep_world.town_power.size(), power_need / 1000.0, power_got / 1000.0, stations_giving, towns_unpowered, towns_waiting, towns_losing,
			_peep_trip_stats.power_burned / 1000.0, _peep_trip_stats.power_founding / 1000.0, _peep_trip_stats.power_short / 1000.0);
	IConsolePrint(CC_INFO, "  home {}, walking {}, to a station {}, riding {}, at work {}, out visiting {}, stranded {}, in an employer's car {}, staying over {}, in a company van {}, "
			"in their own car {}",
			per_state[to_underlying(PeepState::Home)], per_state[to_underlying(PeepState::Walking)], per_state[to_underlying(PeepState::ToStation)],
			per_state[to_underlying(PeepState::Riding)], per_state[to_underlying(PeepState::AtWork)], per_state[to_underlying(PeepState::Visiting)],
			per_state[to_underlying(PeepState::Stranded)], per_state[to_underlying(PeepState::Driven)], per_state[to_underlying(PeepState::Away)],
			per_state[to_underlying(PeepState::InVan)], per_state[to_underlying(PeepState::InCar)]);
	IConsolePrint(CC_INFO, "  habits: {} regular, {} outgoing, {} partygoers, {} night owls ({} without a job)",
			per_habit[to_underlying(PeepHabit::Regular)], per_habit[to_underlying(PeepHabit::Outgoing)], per_habit[to_underlying(PeepHabit::Partygoer)],
			night_owls, night_owls_idle);
	IConsolePrint(CC_INFO, "  appetite: {} homebodies, {} normal, {} adventurers",
			per_appetite[to_underlying(PeepAppetite::Homebody)], per_appetite[to_underlying(PeepAppetite::Normal)], per_appetite[to_underlying(PeepAppetite::Adventurer)]);
	IConsolePrint(CC_INFO, "  memory: peeps {:.1f} MB, schedule {:.1f} MB", peep_bytes / 1048576.0, wheel_bytes / 1048576.0);

	const auto &commutes = _peep_commute_stats.last;
	uint64_t riders = 0;
	for (const auto &[stations, peeps] : _peep_world.commutes) riders += peeps;
	IConsolePrint(CC_INFO, "  commutes: {} ride, {} walk, {} no station, {} no link path, over {} station pairs ({} riders matrix)",
			commutes[to_underlying(CommuteMode::Ride)], commutes[to_underlying(CommuteMode::Walk)], commutes[to_underlying(CommuteMode::NoStation)],
			commutes[to_underlying(CommuteMode::NoRoute)], _peep_world.commutes.size(), riders);

	const PeepTripStats &trips = _peep_trip_stats;
	const uint64_t trip_ticks = _scaled_tick_counter > trips.since ? _scaled_tick_counter - trips.since : 1;
	IConsolePrint(CC_INFO, "  trips over {} ticks: {} on foot, {} boarded ({:.2f} per tick), {} arrived, {} let off elsewhere",
			trip_ticks, trips.walked, trips.boarded, static_cast<double>(trips.boarded) / trip_ticks, trips.arrived, trips.elsewhere);
	const CargoType peep_cargo = PeepCargo();
	uint64_t buses = 0;
	for (const RoadVehicle *v : RoadVehicle::Iterate()) {
		if (v->IsFrontEngine() && v->cargo_type == peep_cargo) buses++;
	}
	IConsolePrint(CC_INFO, "  bus fares: {} paid to {} buses, {:.3f} a bus a tick", trips.bus_fares, buses, static_cast<double>(trips.bus_fares) / std::max<uint64_t>(buses, 1) / trip_ticks);
	IConsolePrint(CC_INFO, "  skipped at home: {} no station near home or job, {} no planned ride there, {} no planned ride back, then {} looks again and {} rode late",
			trips.no_station, trips.no_route, trips.no_return, trips.retries, trips.late_rides);
	const auto average = [](uint64_t ticks, uint64_t walks) { return walks == 0 ? 0.0 : static_cast<double>(ticks) / walks; };
	IConsolePrint(CC_INFO, "  stop walks by zone: {} to a stop {:.0f} ticks avg ({:.0f} in a line), {} from one {:.0f} ({:.0f}), in a line past the zone {} to and {} from",
			trips.zone_walks[0], average(trips.zone_walk_ticks[0], trips.zone_walks[0]), average(trips.zone_walk_line_ticks[0], trips.zone_walks[0]),
			trips.zone_walks[1], average(trips.zone_walk_ticks[1], trips.zone_walks[1]), average(trips.zone_walk_line_ticks[1], trips.zone_walks[1]),
			trips.line_stop_walks[0], trips.line_stop_walks[1]);
	IConsolePrint(CC_INFO, "  walks on from a stop the zone changed: {} gained, {} lost, {} of them shoppers'", trips.zone_walks_gained, trips.zone_walks_lost, trips.zone_walks_lost_shopping);
	IConsolePrint(CC_INFO, "  outings: {} near home, {} on foot to a station's area, {} set off to ride, {} dropped for want of a ride, {} stayed home with nowhere near",
			trips.outings_near, trips.outings_walked, trips.outings_ridden, trips.outings_no_ride, trips.outings_stayed);
	IConsolePrint(CC_INFO, "  strolls: {} to a park, {} round the block, {} stayed home with nowhere in walk; {} of them dog walks",
			trips.strolls_park, trips.strolls_block, trips.strolls_stayed, trips.dog_walks);
	uint64_t outings_counted = 0;
	for (const auto &[station, outings] : _peep_world.leisure) outings_counted += outings;
	uint64_t choices = 0;
	for (const auto &[station, table] : _peep_world.leisure_tables) choices += table.size();
	IConsolePrint(CC_INFO, "  leisure: {:.0f} outings a day counted at {} stations, {} stations hold {} choices",
			outings_counted / 100.0, _peep_world.leisure.size(), _peep_world.leisure_tables.size(), choices);
	uint64_t visits_counted = 0;
	for (const auto &[key, visits] : _peep_world.family) visits_counted += visits;
	uint64_t family_choices = 0;
	for (const auto &[station, table] : _peep_world.family_tables) family_choices += table.size();
	IConsolePrint(CC_INFO, "  family: {} of {} peeps have family in another town, {} visits set off, {} no route there, {} put off as too late, {} trips planned for family too far for a day",
			with_family, living, trips.family_visits, trips.family_no_route, trips.family_late, trips.family_trips);
	IConsolePrint(CC_INFO, "  family plan: {:.0f} visits a day counted over {} station and town pairs, {} stations hold {} choices",
			visits_counted / 10000.0, _peep_world.family.size(), _peep_world.family_tables.size(), family_choices);
	IConsolePrint(CC_INFO, "  night shift: {} working of {} night jobs in {} workplaces, {} trips driven from home or work, {} picked up after a failed ride",
			night_workers, night_jobs, night_workplaces, trips.driven, trips.picked_up);
	IConsolePrint(CC_INFO, "  rosters: {} sites, {} in by their duty's start, {} late by {:.0f} minutes on average, {} staff over an hour late, {} quit over it, {} trips driven ({} for want of a service at that hour), {} rest days planned, {} duties missed, {} plant duties skipped ({} early)",
			_peep_world.rosters.size(), trips.roster_on_time, trips.roster_late, trips.roster_late == 0 ? 0.0 : static_cast<double>(trips.roster_late_ticks) / trips.roster_late / PEEP_TICKS_PER_MINUTE,
			trips.roster_very_late, trips.roster_late_quits, trips.roster_driven, trips.roster_unserved, trips.roster_rest_days, trips.roster_missed, trips.roster_skipped, trips.roster_skipped_early);
	size_t drivers_aboard = _peep_world.driver_aboard.size();
	IConsolePrint(CC_INFO, "  drivers: {} vehicles crewed, {} drivers aboard, {} hired, {} let go out of reach, {} reliefs, {} standby covers, {} first duties, {} bases nobody can reach, {} in 3 h or more late, {} kept on 3 h or more, {} holidays, {} trips refused, {} duties away, {} covered, {} handovers, home from a stop {} on foot and {} by van, {} on at a stop on time and {} late",
			_peep_world.vehicle_crews.size(), drivers_aboard, trips.drivers_hired, trips.drivers_let_go, trips.driver_reliefs, trips.standby_covers, trips.first_duties, _peep_world.driver_unreachable.size(),
			trips.drivers_late_in, trips.drivers_kept_on, trips.driver_holidays, trips.driver_trips_refused, trips.away_duties, trips.away_covers,
			trips.driver_handovers, trips.home_from_stop_walked, trips.home_from_stop_van, trips.parked_on_time, trips.parked_late);
	IConsolePrint(CC_INFO, "  trips: {} day trips and {} with a stay set off ({} at the family's), {} dropped for a full town, {} for want of a ride, {} with nowhere to go made outings, {} turned back before their bed",
			trips.tours_day, trips.tours_overnight, trips.family_stays, trips.tours_full, trips.tours_no_ride, trips.tours_none, trips.tours_turned_back);
	IConsolePrint(CC_INFO, "  days away: {} days off taken by workers, {} workdays away in all, {} nights stayed, {} outings from a bed, {} stays given up",
			trips.days_off, trips.worker_days_away, trips.nights, trips.guest_outings, trips.stays_given_up);
	std::array<uint64_t, 4> festival_tally{};
	for (const auto &[town, tally] : trips.festival_trips) {
		if (tally[1] == 0) continue;
		for (size_t i = 0; i < tally.size(); i++) festival_tally[i] += tally[i];
	}
	IConsolePrint(CC_INFO, "  festivals: {} strolls, {} guests from their beds and {} day-trippers to a centre, {} reached one, {} trips set off for a festival town; to its towns {:.1f} trips a day over {} festival days, {:.1f} over {} other days",
			trips.festival_strolls, trips.festival_guests, trips.festival_day_trippers, trips.festival_arrivals, trips.tours_festival, festival_tally[0] / std::max<double>(festival_tally[1], 1), festival_tally[1],
			festival_tally[2] / std::max<double>(festival_tally[3], 1), festival_tally[3]);
	IConsolePrint(CC_INFO, "  festival day-trippers: {} visits on a festival day, {} held for the evening; left a crowd {} on foot, {} by ride, {} with no way",
			trips.festival_day_trip_visits, trips.festival_day_trip_evenings, trips.festival_crowd_leaves[0], trips.festival_crowd_leaves[1], trips.festival_crowd_leaves[2]);
	auto by_weekday = [](const std::array<uint64_t, PEEP_WEEK_DAYS> &counts) {
		std::string text;
		for (const uint64_t count : counts) text += fmt::format("{}{}", text.empty() ? "" : "/", count);
		return text;
	};
	IConsolePrint(CC_INFO, "  week, Monday to Sunday: {} days begun, {} work trips, {} outings, {} school runs, {} university runs",
			by_weekday(trips.week_days), by_weekday(trips.work_trips), by_weekday(trips.outings_out), by_weekday(trips.school_runs), by_weekday(trips.study_runs));
	IConsolePrint(CC_INFO, "  shops with homes above, Monday to Sunday: {} work trips, {} of them from elsewhere; kids: {} rides from home to another town, {} of them errands, {} to a clinic with an adult, {} errands skipped with no stocked store in town ({} clinic visits with no adult free)",
			by_weekday(trips.shop_work_trips), by_weekday(trips.shop_outside_trips), trips.kids_away, trips.kids_away_errands, trips.kids_clinic_escorted, trips.kids_errands_skipped, trips.kids_clinic_no_adult);
	IConsolePrint(CC_INFO, "  summer: {} workers set off on holiday, {} holidays with a stay booked", trips.holidays, trips.holiday_stays);
	uint64_t beds = 0;
	uint64_t full_towns = 0;
	uint64_t coast_towns = 0;
	uint64_t mountain_towns = 0;
	for (const Town *town : Town::Iterate()) {
		const uint32_t town_beds = PeepTownBeds(town);
		beds += town_beds;
		auto booked = _peep_world.guests.find(town->index);
		if (booked != _peep_world.guests.end() && booked->second >= town_beds) full_towns++;
		const uint8_t tags = PeepTownTags(town);
		if (tags & PEEP_TOWN_COAST) coast_towns++;
		if (tags & PEEP_TOWN_MOUNTAIN) mountain_towns++;
	}
	uint64_t parks = 0;
	uint64_t stadiums = 0;
	uint64_t hotel_beds = 0;
	uint64_t park_towns = 0;
	for (const auto &[town, sights] : _peep_world.sights) {
		parks += sights.parks;
		stadiums += sights.stadiums;
		hotel_beds += sights.hotel_beds;
		if (sights.parks > 0) park_towns++;
	}
	const auto checked_in = std::ranges::count_if(_peep_world.stays, [](const auto &entry) { return entry.second.bed != INVALID_TILE; });
	const auto hosted = std::ranges::count_if(_peep_world.stays, [](const auto &entry) { return entry.second.with_family; });
	IConsolePrint(CC_INFO, "  guests: {} staying over, {} of them checked in, {} at the family's, {} beds booked in {} towns, {} beds in all ({} in hotels), {} towns full, {} interest pairs",
			_peep_world.stays.size(), checked_in, hosted, _peep_world.stays.size() - hosted, _peep_world.guests.size(), beds, hotel_beds, full_towns, _peep_world.interest.size());
	uint64_t demand_trips = 0;
	uint64_t demand_towns = 0;
	uint64_t demand_cities = 0;
	for (const auto &[town, demand] : _peep_world.hotel_demand) {
		demand_trips += demand;
		const uint32_t residents = Town::Get(town)->cache.population;
		if (residents >= PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS) demand_towns++;
		if (residents >= PEEP_HOTEL_MIN_TOWN_RESIDENTS) demand_cities++;
	}
	IConsolePrint(CC_INFO, "  hotels: {} started, {:.0f} turned-away trips no hotel answers yet in {} towns, {} of them past {} residents, {} past {}",
			trips.hotels_started, demand_trips / 256.0, _peep_world.hotel_demand.size(), demand_towns, PEEP_GUESTHOUSE_MIN_TOWN_RESIDENTS, demand_cities,
			PEEP_HOTEL_MIN_TOWN_RESIDENTS);
	uint64_t stores_standing = 0;
	uint64_t stores_missing = 0;
	uint64_t towns_short = 0;
	const std::vector<uint32_t> town_jobs = PeepJobsByTown();
	for (const Town *town : Town::Iterate()) {
		const auto [standing, missing] = PeepStoreTotals(town, town_jobs[town->index.base()]);
		stores_standing += standing;
		stores_missing += missing;
		if (missing > 0) towns_short++;
	}
	IConsolePrint(CC_INFO, "  stores: {} standing, {} more due in {} towns, {} started by towns, {} of them groceries for homes past the walk, {} over homes and workplaces, "
			"{} steps found no site, {} for homes past the walk", stores_standing, stores_missing, towns_short, trips.stores_started, trips.far_groceries, trips.stores_replacing,
			trips.stores_no_site, trips.far_groceries_no_site);
	IConsolePrint(CC_INFO, "  satellites: {} searches in {} growth steps of towns with room and no liked line, {} started by a station and {} on a road. "
			"Where the town likes a company's line there, {} steps, {} looks by the liked stations that started {}, then {} searches by any station, {} started by a station and {} on a road",
			trips.satellite_searches[0], trips.satellite_steps[0], trips.satellites_started[0][1], trips.satellites_started[0][0],
			trips.satellite_steps[1], trips.satellite_liked_looks, trips.satellites_liked,
			trips.satellite_searches[1], trips.satellites_started[1][1], trips.satellites_started[1][0]);
	uint64_t restaurants = 0;
	uint64_t restaurant_towns = 0;
	for (const Town *town : Town::Iterate()) {
		const uint16_t drawing = PeepTownDrawingRestaurants(town->index);
		restaurants += drawing;
		if (drawing > 0) restaurant_towns++;
	}
	IConsolePrint(CC_INFO, "  sights: {} parks in {} of {} towns, {} stadiums, {} coast towns, {} mountain towns, {} restaurants drawing visitors in {} towns", parks, park_towns,
			Town::GetNumItems(), stadiums, coast_towns, mountain_towns, restaurants, restaurant_towns);
	IConsolePrint(CC_INFO, "  tasting meals: {} eaten by tourists, {:.1f} portions taken", _peep_trip_stats.tastings, _peep_trip_stats.tasting_taken / static_cast<double>(PEEP_MEAL_PORTION));
	std::array<uint64_t, PEEP_APPETITES> tours_counted{};
	for (const auto &[station, counts] : _peep_world.tours) {
		for (uint appetite = 0; appetite < PEEP_APPETITES; appetite++) tours_counted[appetite] += counts[appetite];
	}
	std::array<uint64_t, PEEP_APPETITES> tour_choices{};
	for (const auto &[station, table] : _peep_world.tour_tables) {
		for (const TourChoice &choice : table) tour_choices[to_underlying(choice.appetite)]++;
	}
	IConsolePrint(CC_INFO, "  tourism plan: {:.0f}/{:.0f}/{:.0f} trips a day counted by appetite at {} stations, {} stations hold {}/{}/{} choices",
			tours_counted[0] / 10000.0, tours_counted[1] / 10000.0, tours_counted[2] / 10000.0, _peep_world.tours.size(), _peep_world.tour_tables.size(),
			tour_choices[0], tour_choices[1], tour_choices[2]);
	IConsolePrint(CC_INFO, "  later stops: {} outing, {} family and {} trip draws read a stop past the one they count at, which the plan has not reached",
			trips.later_stops[to_underlying(PeepRideKind::Outing)], trips.later_stops[to_underlying(PeepRideKind::Family)], trips.later_stops[to_underlying(PeepRideKind::Trip)]);
	IConsolePrint(CC_INFO, "  lost: {} gave up waiting, {} station removed, {} vehicle removed, {} crashed, then {} stranded, {} walked home",
			trips.lost[to_underlying(PeepLoss::GaveUp)], trips.lost[to_underlying(PeepLoss::StationGone)], trips.lost[to_underlying(PeepLoss::Removed)],
			trips.lost[to_underlying(PeepLoss::Crash)], trips.stranded, trips.walked_home);
	std::array<uint64_t, PEEP_RIDE_KINDS> rides_wanted{};
	std::array<uint64_t, PEEP_RIDE_KINDS> rides_met{};
	for (const auto &[town, mood] : _peep_world.moods) {
		for (uint kind = 0; kind < PEEP_RIDE_KINDS; kind++) {
			rides_wanted[kind] += mood.wanted[kind];
			rides_met[kind] += mood.met[kind];
		}
	}
	const auto ride_share = [&](PeepRideKind kind) {
		const uint k = to_underlying(kind);
		return rides_wanted[k] == 0 ? 100.0 : rides_met[k] * 100.0 / rides_wanted[k];
	};
	const auto rides = [&](PeepRideKind kind) { return rides_wanted[to_underlying(kind)] / 256.0; };
	const auto trips_of = [&](PeepRideKind kind) { return rides(kind) * 256 / PeepTripWeight(kind); };
	IConsolePrint(CC_INFO, "  mood: rides that got there, fading by half every 2 peep days: work {:.0f}% of {:.0f}, shopping {:.0f}% of {:.0f}, outings {:.0f}% of {:.0f}, family {:.0f}% of {:.0f}, trips {:.0f}% of {:.0f}, "
			"goods {:.0f}% of {:.0f}, clinic {:.0f}% of {:.0f} visits, meals {:.0f}% of {:.0f}, in {} towns with {} reasons for misses",
			ride_share(PeepRideKind::Work), rides(PeepRideKind::Work), ride_share(PeepRideKind::Shop), rides(PeepRideKind::Shop), ride_share(PeepRideKind::Outing), rides(PeepRideKind::Outing),
			ride_share(PeepRideKind::Family), rides(PeepRideKind::Family), ride_share(PeepRideKind::Trip), rides(PeepRideKind::Trip), ride_share(PeepRideKind::Goods), trips_of(PeepRideKind::Goods),
			ride_share(PeepRideKind::Clinic), trips_of(PeepRideKind::Clinic), ride_share(PeepRideKind::Meal), trips_of(PeepRideKind::Meal), _peep_world.moods.size(), _peep_world.misses.size());
	uint64_t visitors = 0;
	uint64_t visitors_staying = 0;
	for (const auto &[town, counts] : _peep_world.visitors) {
		visitors += counts.visitors;
		visitors_staying += counts.staying;
	}
	IConsolePrint(CC_INFO, "  visitors: {} out in other towns at the last commute pass, {} of them staying over", visitors, visitors_staying);
	int64_t debt_points = 0;
	int64_t credit_points = 0;
	for (const auto &[key, debt] : _peep_world.stranding_debts) (debt > 0 ? debt_points : credit_points) += debt;
	IConsolePrint(CC_INFO, "  stranding: {} stranded days charged, {} peeps brought back by another company, {} debts of {:.0f} rating points and {:.0f} credit fading, {} ride searches moved to another stop by ratings",
			trips.stranded_days, trips.rescued, _peep_world.stranding_debts.size(), debt_points / 256.0, -credit_points / 256.0, trips.rating_moved);
	std::vector<const Town *> biggest;
	for (const Town *town : Town::Iterate()) biggest.push_back(town);
	std::ranges::sort(biggest, [](const Town *a, const Town *b) { return std::make_pair(b->cache.population, a->index) < std::make_pair(a->cache.population, b->index); });
	static constexpr std::string_view MISS_NAMES[] = {
		"no station near", "no stop near homes in", "no route to", "no ride back from", "beds full in", "ride fell through in", "stranded in", "crash near",
		"no food in", "no bread in", "no milk in", "no protein in", "no vegetables in", "no goods in", "no clothes in", "no furniture in", "no household goods in",
		"no medicine in", "no doctor for", "no meal in", "no ride by shift start to", "no ride home after shifts in", "ride too long to", "home too late from",
	};
	static_assert(std::size(MISS_NAMES) == to_underlying(PeepMiss::End));
	const auto describe = [&](TownID town, const std::optional<PeepMissTotal> &top) -> std::string {
		if (!top.has_value()) return {};
		const std::string_view name = IsAcrossMiss(top->miss) && top->subject == town ? (top->miss == PeepMiss::NoRoute ? "no route across" : "no ride back across") : MISS_NAMES[to_underlying(top->miss)];
		const std::string others = top->other_towns > 0 ? fmt::format(" and {} other town{}", top->other_towns, top->other_towns > 1 ? "s" : "") : std::string{};
		return fmt::format(", {:.0f} {} {}{}", top->count / 256.0, name, Town::Get(top->subject)->GetCachedName(), others);
	};
	for (size_t i = 0; i < std::min<size_t>(biggest.size(), 5); i++) {
		const Town *town = biggest[i];
		const TownVisitors town_visitors = PeepTownVisitors(town->index);
		IConsolePrint(CC_INFO, "    {} ({} residents): needs met {:.1f}%{}, wishes met {:.1f}%{}, {} visitors ({} staying)",
				town->GetCachedName(), town->cache.population, PeepRideShare(town->index, PEEP_NEEDS) / 10.0, describe(town->index, PeepTopMiss(town->index, PEEP_NEEDS)),
				PeepRideShare(town->index, PEEP_WISHES) / 10.0, describe(town->index, PeepTopMiss(town->index, PEEP_WISHES)), town_visitors.visitors, town_visitors.staying);
		const TownStationCompanies companies = GetTownStationCompanies(town);
		std::string ratings;
		for (const Company *c : Company::Iterate()) {
			if (!town->have_ratings.Test(c->index)) continue;
			const int debt = PeepStrandingDebt(town->index, c->index);
			ratings += fmt::format(" company {} at {}", c->index + 1, town->ratings[c->index]);
			if (companies.present.Test(c->index)) {
				const bool active = companies.active.Test(c->index);
				const PeepRatingHalves halves = PeepCompanyHalves(PeepCompanyShares(town->index, c->index));
				ratings += fmt::format(" aiming {} (rides {} food {}{})", PeepRatingAim(town, c->index, companies), halves.rides, halves.food, active ? "" : ", idle");
			}
			if (debt != 0) ratings += fmt::format(" owing {}", debt);
		}
		IConsolePrint(CC_INFO, "      ratings:{}", ratings.empty() ? std::string{" none"} : ratings);
	}
	uint64_t ledger_riders = 0;
	for (const auto &[trip, riders_of_trip] : _peep_world.ledger) ledger_riders += riders_of_trip.Count();
	IConsolePrint(CC_INFO, "  ledger: {} riders on {} trips", ledger_riders, _peep_world.ledger.size());
	IConsolePrint(CC_INFO, "  commute pass at peep {} of {}", _peep_world.commute_cursor, _peep_world.peeps.size());

	const CargoType cargo = PeepCargo();
	if (IsValidCargoType(cargo)) {
		uint64_t produced = 0;
		uint64_t transported = 0;
		for (const Town *town : Town::Iterate()) {
			auto supplied = town->GetCargoSupplied(cargo);
			if (supplied == std::end(town->supplied)) continue;
			produced += supplied->history[LAST_MONTH].production;
			transported += supplied->history[LAST_MONTH].transported;
		}
		IConsolePrint(CC_INFO, "  towns made {} passengers last month, {} reached a station{}", produced, transported,
				PeepsMakePassengers(cargo) ? " (made by peep trips)" : "");

		btree::btree_map<StationID, btree::btree_set<StationID>> partners;
		for (const auto &[stations, peeps] : _peep_world.commutes) {
			partners[stations.first].insert(stations.second);
			partners[stations.second].insert(stations.first);
		}
		uint64_t partner_flow = 0;
		uint64_t total_flow = 0;
		for (const auto &[station, partner_set] : partners) {
			const Station *st = Station::GetIfValid(station);
			if (st == nullptr || st->goods[cargo].data == nullptr) continue;
			for (const auto &[id, route] : st->goods[cargo].data->routes) {
				if (!route.Usable()) continue;
				total_flow += route.flow;
				if (partner_set.contains(route.Destination())) partner_flow += route.flow;
			}
		}
		if (total_flow > 0) {
			IConsolePrint(CC_INFO, "  planned flow from commute stations: {:.1f}% to a commute partner ({} of {})", 100.0 * partner_flow / total_flow, partner_flow, total_flow);
		}
	}

	const PeepTickStats &stats = _peep_tick_stats;
	if (stats.ticks == 0) return true;
	IConsolePrint(CC_INFO, "  over {} ticks: {:.1f} events/tick avg, {} peak", stats.ticks, (double)stats.events / stats.ticks, stats.max_events);
	const WalkZoneStats &walks = _walk_zone_stats;
	IConsolePrint(CC_INFO, "  walk zones: {} stations, since reset {} tiles marked, {} floods, {} changed, {} fixed by the daily pass", WalkZoneCount(), walks.marks, walks.refloods, walks.changed, walks.daily_fixes);
	const auto &parts = stats.max_parts_us;
	IConsolePrint(CC_INFO, "  cost: {:.1f} us/tick avg, {:.1f} us peak, power pass {:.1f} us last, {:.1f} us peak, walk zones {:.2f} us/tick, "
			"peak tick {} with {} events: events {:.0f} us, sweeps {:.0f}, commute pass {:.0f}, town homes {:.0f}, rest {:.0f}, company jobs {:.0f} us peak, at midnight {:.0f}",
			stats.total_us / stats.ticks, stats.max_us, stats.power_us, stats.power_max_us, walks.flood_us / stats.ticks, stats.max_tick, stats.max_tick_events,
			parts[0], parts[1], parts[2], parts[3], parts[4], stats.company_max_us, stats.midnight_jobs_max_us);
	const auto mean = [](double total, uint64_t count) { return count > 0 ? total / count : 0.0; };
	IConsolePrint(CC_INFO, "  cost: daily, {} home steps {:.1f} us avg, {:.1f} us peak; {} power passes {:.1f} us avg", stats.home_steps,
			mean(stats.homes_total_us, stats.home_steps), stats.homes_max_us, stats.power_passes, mean(stats.power_total_us, stats.power_passes));
	return true;
}


void RegisterPeepConsoleCommands()
{
	IConsole::CmdRegister("cargodest_info",    ConCargoDestInfo);
	IConsole::CmdRegister("cargodest_reorder", ConCargoDestReorder, ConHookPeepsNoNetwork);
	IConsole::CmdRegister("peeps_info",        ConPeepsInfo);
	IConsole::CmdRegister("peeps_check",       ConPeepsCheck);
	IConsole::CmdRegister("peeps_break",       ConPeepsBreak, ConHookPeepsNoNetwork);
}
