/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_test_console.cpp Console commands the headless tests drive the game with. Hidden unless the game started with PEEPS_TEST=1 in its
 * environment, since they read internals, build lines for free and set state outright. A command runs only where it is typed, so in a network
 * game one that changes state keeps the sides alike only when every side runs the same line on the same tick, as sync_test.sh's SYNC_STEPS do.
 */

#include "../stdafx.h"
#include "peep_district.h"
#include "peep_console.h"
#include "peep_council_cmd.h"
#include "peep_council_gui.h"
#include "peep_gui.h"
#include "peep_missed_gui.h"
#include "peep_problems_gui.h"
#include "peep_corridor.h"
#include "peep_freight_wait.h"
#include "peep_internal.h"
#include "peep_linked.h"
#include "peep_list_gui.h"
#include "peep_orders.h"
#include "peep_line.h"
#include "peep_loading.h"
#include "peep_town.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep_walker.h"
#include "peep_route.h"
#include "peep_view.h"
#include "peep_car.h"
#include "peep_van.h"
#include "peep_world.h"
#include "../aircraft.h"
#include "../bridge.h"
#include "../airport_modular.h"
#include "../articulated_vehicles.h"
#include "../cargopacket.h"
#include "../cheat_type.h"
#include "../company_base.h"
#include "../company_cmd.h"
#include "../command_func.h"
#include "../company_func.h"
#include "../coverage_view.h"
#include "../company_gui.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../date_func.h"
#include "../debug.h"
#include "peep_crewboat.h"
#include "../economy_func.h"
#include "../error.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../gfx_func.h"
#include "../graph_gui.h"
#include "../gui.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_cmd.h"
#include "../industry_map.h"
#include "../industry_sizes.h"
#include "../newgrf_industries.h"
#include "../landscape_cmd.h"
#include "../landscape.h"
#include "../terraform_cmd.h"
#include "../linkgraph/linkgraph.h"
#include "../map_func.h"
#include "../motorway.h"
#include "../motorway_ramp.h"
#include "../network/network.h"
#include "../newgrf_roadstop.h"
#include "../newgrf_station.h"
#include "../news_func.h"
#include "../news_gui.h"
#include "../night_grade.h"
#include "../night_lights.h"
#include "../object_base.h"
#include "../object_cmd.h"
#include "../object_map.h"
#include "../object_type.h"
#include "../tree_cmd.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../order_func.h"
#include "../rail.h"
#include "../drag_ghost.h"
#include "../ramp_ghost.h"
#include "../rail_cmd.h"
#include "../road_cmd.h"
#include "../road.h"
#include "../tunnelbridge_cmd.h"
#include "../tunnelbridge.h"
#include "../tunnelbridge_map.h"
#include "../bridge_map.h"
#include "../road_func.h"
#include "../road_bay.h"
#include "../road_map.h"
#include "../roadstop_base.h"
#include "../road_light.h"
#include "../road_trial.h"
#include "../road_yard.h"
#include "../roadveh.h"
#include "../ship_depth.h"
#include "../depth_view.h"
#include "../pathfinder/yapf/yapf.h"
#include "../road_gui.h"
#include "../road_internal.h"
#include "../terraform_gui.h"
#include "../toolbar_gui.h"
#include "../screenshot.h"
#include "../ship.h"
#include "../spritecache.h"
#include "../signal_func.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_func.h"
#include "../depot_base.h"
#include "../depot_func.h"
#include "../depot_map.h"
#include "../widgets/depot_widget.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../tile_cmd.h"
#include "../tile_map.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../town_cmd.h"
#include "../town_map.h"
#include "../townname_func.h"
#include "../worldgen/depth.h"
#include "../worldgen/town_skeleton.h"
#include "../worldgen/towns.h"
#include "../train.h"
#include "../train_cmd.h"
#include "../transparency.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../vehicle_func.h"
#include "../vehicle_gui.h"
#include "../vehiclelist.h"
#include "../vehicle_gui_base.h"
#include "../querystring_gui.h"
#include "../video/video_driver.hpp"
#include "../viewport_func.h"
#include "../water_cmd.h"
#include "../water_depth.h"
#include "../water_depth_look.h"
#include "../water_map.h"
#include "../worldgen/industry_regions.h"
#include "../waypoint_cmd.h"
#include "../widgets/build_vehicle_widget.h"
#include "../textfile_type.h"
#include "../widgets/settings_widget.h"
#include "../settingentry_gui.h"
#include "../widgets/misc_widget.h"
#include "../widgets/station_widget.h"
#include "../widgets/terraform_widget.h"
#include "../widgets/peep_council_widget.h"
#include "../widgets/peep_problems_widget.h"
#include "../widgets/town_widget.h"
#include "../widgets/vehicle_widget.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../3rdparty/cpp-btree/btree_map.h"
#include "../3rdparty/cpp-btree/btree_set.h"
#include "../table/strings.h"
#include "../industry_fields.h"

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <map>

#include "../safeguards.h"

void ShowIndustryViewWindow(IndustryID industry);
void TriggerDeliveredIndustries();

/** Towns by residents, the biggest first. */
static std::vector<const Town *> TownsByResidents()
{
	std::vector<const Town *> towns;
	for (const Town *t : Town::Iterate()) towns.push_back(t);
	std::ranges::sort(towns, [](const Town *a, const Town *b) { return a->cache.population > b->cache.population; });
	return towns;
}

/** The local company, or a new one in a headless game, which has none. */
CompanyID TestCompany()
{
	const Company *company = Company::GetIfValid(_local_company);
	if (company == nullptr) company = DoStartupNewCompany(DSNC_NONE);
	return company->index;
}

uint TestLineLegSquared(std::span<const StationID> stops)
{
	uint longest = 0;
	for (size_t i = 0; i < stops.size(); i++) {
		const TileIndex from = Station::Get(stops[i])->airport.tile;
		const TileIndex to = Station::Get(stops[(i + 1) % stops.size()])->airport.tile;
		if (from == INVALID_TILE || to == INVALID_TILE) continue;
		longest = std::max(longest, DistanceSquare(from, to));
	}
	return longest;
}

EngineID TestPlane(CompanyID owner, bool passengers, uint leg_squared, uint runway)
{
	for (const Engine *e : Engine::Iterate()) {
		if (e->type != VehicleType::Aircraft || !IsEngineBuildable(e->index, VehicleType::Aircraft, owner)) continue;
		if ((e->VehInfo<AircraftVehicleInfo>().subtype & AIR_CTOL) == 0) continue;
		if (passengers && !CargoSpec::Get(e->GetDefaultCargoType())->classes.Test(CargoClass::Passengers)) continue;
		const uint range = e->GetRange();
		if (range != 0 && range * range < leg_squared) continue;
		if (GetAircraftRunwayNeed(e->index) > runway) continue;
		return e->index;
	}
	return EngineID::Invalid();
}

/**
 * What a test line command puts up for @p owner: its airports, its planes and the company itself when the command made it. Unless the line opens, all of
 * it comes down when the command returns, so a stop or plane that fails part way leaves nothing standing. Declare it before acting as the company, since
 * removing a company that is still the local one hands the player another.
 */
class TestLineBuild {
public:
	TestLineBuild(CompanyID owner, bool made) : owner(owner), made(made) {}
	TestLineBuild(const TestLineBuild &) = delete;
	TestLineBuild &operator=(const TestLineBuild &) = delete;
	~TestLineBuild();

	/** Notes @p airport as the line's own to take down if the line fails, and passes it on. */
	StationID Airport(StationID airport)
	{
		if (airport != StationID::Invalid() && std::ranges::find(this->airports, airport) == this->airports.end()) this->airports.push_back(airport);
		return airport;
	}

	/**
	 * Buys a plane of type @p plane in @p hangar. It stays stopped until the line opens and calls at each of @p stops in turn.
	 * @param plane The plane's engine.
	 * @param stops The stations it calls at, its first order at the first.
	 * @param hangar Where it is bought.
	 * @param cargo The cargo it is forced to carry, or INVALID_CARGO for its own.
	 * @param setup Changes the order at each stop's index before it is inserted, if set.
	 * @return Whether it was built.
	 */
	bool Plane(EngineID plane, std::span<const StationID> stops, TileIndex hangar, CargoType cargo = INVALID_CARGO, const std::function<void(Order &, uint)> &setup = {})
	{
		const CommandCost ret = Command<Commands::BuildVehicle>::Do({DoCommandFlag::Execute}, hangar, plane, false, INVALID_CARGO, ClientID::Invalid);
		const std::optional<VehicleID> veh = ret.GetResultData<VehicleID>();
		if (ret.Failed() || !veh.has_value()) return false;
		this->planes.push_back(*veh);
		if (IsValidCargoType(cargo)) Aircraft::Get(*veh)->cargo_type = cargo;
		for (uint k = 0; k < stops.size(); k++) {
			Order order;
			order.MakeGoToStation(stops[k]);
			order.SetNonStopType(ONSF_STOP_EVERYWHERE);
			order.SetStopLocation(OrderStopLocation::FarEnd);
			if (setup) setup(order, k);
			CmdInsertOrder({DoCommandFlag::Execute}, InsertOrderCmdData(*veh, k, order));
		}
		return true;
	}

	/** Starts the planes and keeps everything the line put up. */
	void Open()
	{
		this->open = true;
		for (const VehicleID plane : this->planes) Command<Commands::StartStopVehicle>::Do({DoCommandFlag::Execute}, plane, false);
	}

private:
	CompanyID owner;
	bool made;
	std::vector<StationID> airports;
	std::vector<VehicleID> planes;
	bool open = false;
};

TestLineBuild::~TestLineBuild()
{
	if (this->open) return;
	{
		const AutoRestoreBackup<CompanyID> acting(_current_company, this->owner);
		for (const VehicleID plane : this->planes) {
			Command<Commands::SellVehicle>::Do({DoCommandFlag::Execute}, Vehicle::Get(plane)->tile, plane, SellVehicleFlags::None, ClientID::Invalid);
		}
		for (const StationID airport : this->airports) RemoveTestAirport(airport);
	}
	if (!this->made) return;
	const AutoRestoreBackup<CompanyID> nobody(_current_company, OWNER_NONE);
	const CommandCost removed = Command<Commands::CompanyControl>::Do({DoCommandFlag::Execute}, CompanyCtrlAction::Delete, this->owner, CompanyRemoveReason::Manual, ClientID::Invalid, {});
	ProcessWalkMarks();
	if (removed.Failed()) IConsolePrint(CC_WARNING, "Kept company {}: a single player game never deletes its only company.", this->owner.base() + 1);
}

/** The runway a test line's airports get, picked before them: long enough for the plane TestPlane picks for a leg of @p leg tiles. */
static uint8_t TestLineRunway(CompanyID owner, bool passengers, uint leg)
{
	const EngineID plane = TestPlane(owner, passengers, leg * leg);
	return plane == EngineID::Invalid() ? MODULAR_RUNWAY_MIN_LENGTH : GetAircraftRunwayNeed(plane);
}

/** The longest leg in tiles of a line calling at airports searched from @p spots in turn, plus @p slack at each end for how far from its spot each can go. */
static uint TestLineLeg(std::span<const TileIndex> spots, uint slack)
{
	uint longest = 0;
	for (size_t i = 0; i < spots.size(); i++) {
		longest = std::max(longest, IntSqrt(DistanceSquare(spots[i], spots[(i + 1) % spots.size()])));
	}
	return longest + 2 * slack;
}

/** A test airport for @p town's own riders within 14 tiles of its centre: on open land, else over its houses and roads, since a big town has no open land that near. */
static StationID BuildTownTestAirport(const Town *town, uint8_t runway)
{
	const StationID open_land = BuildTestAirportNear(town->xy, 14, runway, false);
	if (open_land != StationID::Invalid()) return open_land;
	return BuildTestAirportNear(town->xy, 14, runway, true);
}

/** Whether @p plane can use the runway of every one of @p stops. Prints why not under the command's @p name. */
static bool TestPlaneFitsRunways(std::string_view name, EngineID plane, std::span<const StationID> stops)
{
	for (const StationID stop : stops) {
		if (CanAircraftUseHangar(plane, Station::Get(stop))) continue;
		IConsolePrint(CC_ERROR, "{}: the runway of {} is too short for plane {}", name, stop, plane);
		return false;
	}
	return true;
}

CargoType CargoOfLabel(std::string_view label)
{
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (cs->label.AsString() == label) return cs->Index();
	}
	return INVALID_CARGO;
}

ActAs::ActAs(CompanyID company) : current(_current_company, company), local(_local_company, AutoRestoreBackupNoNewValueTag{})
{
	if (Company::IsValidID(company)) _local_company = company;
}

/* A command run from here leaves its signal updates pending, and another company's rail would assert on them. */
ActAs::~ActAs()
{
	UpdateSignalsInBuffer();
}

std::string ErrorText(CommandCost ret)
{
	if (ret.GetErrorMessage() == INVALID_STRING_ID) return "generic";
	const EncodedString &encoded = ret.GetEncodedMessage();
	return encoded.empty() ? GetString(ret.GetErrorMessage()) : encoded.GetDecodedString();
}

/** Short names of the reasons rides were missed. */
static constexpr std::string_view MISS_LABELS[] = {"station", "home stop", "route", "return", "beds", "failed", "stranded", "crash", "food", "bread", "milk", "protein", "vegetables",
		"goods", "clothes", "furniture", "household", "medicine", "doctor", "meal", "shift start", "shift end", "too long", "too late"};
static_assert(std::size(MISS_LABELS) == to_underlying(PeepMiss::End));

/** The state of both randomizers the game state draws from, so two runs or two sides can be compared for drift. */
static bool ConPeepsDigest(std::span<std::string_view>)
{
	IConsolePrint(CC_INFO, "digest,tick {},random {:08x} {:08x},peeps {:08x} {:08x}", _scaled_tick_counter, _random.state[0], _random.state[1], _peep_world.random.state[0], _peep_world.random.state[1]);
	return true;
}

static bool ConPeepsSpeed(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Set the game speed in percent of real time, 0 for as fast as the game runs. It works on a dedicated server too, "
				"where fast forward is never offered, so a sync test's months pass faster than real time. Usage: 'peeps_speed <percent>'.");
		return true;
	}
	const std::optional<uint32_t> speed = ParseArg<uint32_t>(argv[1]);
	if (!speed.has_value() || *speed > UINT16_MAX) return false;
	_game_speed = static_cast<uint16_t>(*speed);
	IConsolePrint(CC_INFO, "speed,{}", _game_speed);
	return true;
}

/** A tile given as `x,y`, or nothing when it is malformed or off the map. */
static std::optional<TileIndex> ParseVanTile(std::string_view arg)
{
	const size_t comma = arg.find(',');
	if (comma == std::string_view::npos) return std::nullopt;
	return ConsoleTileArgument(arg.substr(0, comma), arg.substr(comma + 1));
}

/** How many vans the company road vehicle lists and the van depots' lists and windows show, which must be none. */
static void PrintListedVans()
{
	auto count_vans = [](const VehicleList &list) { return std::ranges::count_if(list, [](const Vehicle *v) { return v->IsCompanyVan(); }); };
	size_t company_listed = 0;
	for (const Company *c : Company::Iterate()) {
		VehicleList list;
		const VehicleListIdentifier company_list(VehicleListType::Company, VehicleType::Road, c->index);
		if (GenerateVehicleSortList(&list, company_list)) company_listed += count_vans(list);
	}
	size_t depot_listed = 0;
	for (const auto &[id, van] : _peep_world.vans) {
		const Depot *depot = Depot::GetIfValid(van.depot);
		const RoadVehicle *v = RoadVehicle::GetIfValid(id);
		if (depot == nullptr || v == nullptr) continue;
		VehicleList list;
		const VehicleListIdentifier depot_list(VehicleListType::Depot, VehicleType::Road, v->owner, depot->index);
		if (GenerateVehicleSortList(&list, depot_list)) depot_listed += count_vans(list);
		VehicleList engines;
		VehicleList wagons;
		BuildDepotVehicleList(VehicleType::Road, depot->xy, &engines, &wagons);
		depot_listed += count_vans(engines);
	}
	IConsolePrint(CC_INFO, "vanlisted,company lists {},depot lists and windows {}", company_listed, depot_listed);
}

static void PrintPeepVans()
{
	IConsolePrint(CC_INFO, "vans,{},state tick {}", _peep_world.vans.size(), _state_ticks.base());
	PrintListedVans();
	for (const auto &[id, van] : _peep_world.vans) {
		const RoadVehicle *v = RoadVehicle::GetIfValid(id);
		if (v == nullptr) continue;
		IConsolePrint(CC_INFO, "van,{},company {},at {},{},stop {} of {},halt {},speed {},depot {},dest {},{},riders {}", id.base(), v->owner.base() + 1, TileX(v->tile), TileY(v->tile),
				van.current + 1, van.stops.size(), van.halt, v->cur_speed, van.depot == DepotID::Invalid() ? -1 : static_cast<int>(van.depot.base()), TileX(v->dest_tile), TileY(v->dest_tile),
				van.riders.size());
		for (const uint32_t rider : van.riders) IConsolePrint(CC_INFO, "vanrider,{},{}", id.base(), rider);
		for (size_t i = 0; i < van.stops.size(); i++) {
			const PeepVanStop &stop = van.stops[i];
			IConsolePrint(CC_INFO, "vanstop,{},{},{},{},{},{},peeps {}", id.base(), i + 1, static_cast<int>(stop.kind), TileX(stop.tile), TileY(stop.tile), stop.label, stop.peeps.size());
		}
	}
}

/** Plain road tiles within @p radius of @p centre, by index, for a van's stops. */
static std::vector<TileIndex> VanStopTilesNear(TileIndex centre, uint radius)
{
	std::vector<TileIndex> tiles;
	for (TileIndex tile : SpiralTileSequence(centre, radius * 2 + 1)) {
		if (IsPeepVanStopTile(tile) && IsNormalRoadTile(tile)) tiles.push_back(tile);
	}
	std::ranges::sort(tiles);
	return tiles;
}

/** Send @p count vans out of the road depots near @p town, 3 stops each on its streets, drawn from a fixed seed so every side sends the same. */
static void SendManyVans(uint count, const Town *town)
{
	std::vector<TileIndex> depots;
	for (const Depot *depot : Depot::Iterate()) {
		if (!IsRoadDepotTile(depot->xy) || !Company::IsValidID(GetTileOwner(depot->xy))) continue;
		if (DistanceManhattan(depot->xy, town->xy) <= 24) depots.push_back(depot->xy);
	}
	const std::vector<TileIndex> streets = VanStopTilesNear(town->xy, 12);
	if (streets.size() < 3) {
		IConsolePrint(CC_ERROR, "van many: too few streets near {}", town->index.base());
		return;
	}
	Randomizer randomizer;
	randomizer.SetSeed(0x7A45 + town->index.base());
	uint sent = 0;
	std::string error;
	for (uint i = 0; i < count; i++) {
		const bool from_depot = !depots.empty() && (i % 2 == 0);
		const TileIndex start = from_depot ? depots[randomizer.Next(static_cast<uint32_t>(depots.size()))] : streets[randomizer.Next(static_cast<uint32_t>(streets.size()))];
		std::vector<PeepVanStop> stops;
		for (uint k = 0; k < 3; k++) {
			const TileIndex tile = streets[randomizer.Next(static_cast<uint32_t>(streets.size()))];
			const PeepVanStopKind kind = k == 2 ? PeepVanStopKind::DropOff : PeepVanStopKind::PickUp;
			stops.push_back(PeepVanStop{tile, kind, {}, fmt::format("street {}", k + 1), 0});
		}
		CompanyID owner = from_depot ? GetTileOwner(start) : CompanyID::Invalid();
		if (!from_depot) {
			for (const Company *c : Company::Iterate()) {
				owner = c->index;
				break;
			}
		}
		if (SpawnPeepVan(owner, start, std::move(stops), error) != VehicleID::Invalid()) sent++;
	}
	IConsolePrint(CC_INFO, "vanmany,town {},sent {},of {},depots {},streets {}{}", town->index.base(), sent, count, depots.size(), streets.size(), sent < count ? ",last error " + error : "");
}

/** The level crossings 'peeps_van crossings' sent vans over, for 'crossings look'. Console display only, never game state. */
static std::vector<TileIndex> _van_crossings;

/** The plain road tile @p steps tiles from @p crossing toward @p dir, or #INVALID_TILE when the road is not plain all the way. */
static TileIndex VanCrossingSide(TileIndex crossing, DiagDirection dir, uint steps)
{
	TileIndex tile = crossing;
	for (uint i = 0; i < steps; i++) {
		tile = TileAddByDiagDir(tile, dir);
		if (!IsValidTile(tile) || !IsNormalRoadTile(tile)) return INVALID_TILE;
	}
	return tile;
}

/** Send 2 vans back and forth over each of up to @p count level crossings within 16 tiles of a train, so trains meet them. */
static void SendCrossingVans(uint count)
{
	std::vector<TileIndex> crossings;
	for (const Train *t : Train::Iterate()) {
		if (!t->IsFrontEngine() || t->IsInDepot()) continue;
		for (TileIndex tile : SpiralTileSequence(t->tile, 33)) {
			if (IsLevelCrossingTile(tile)) crossings.push_back(tile);
		}
	}
	std::ranges::sort(crossings);
	const auto [dup_first, dup_last] = std::ranges::unique(crossings);
	crossings.erase(dup_first, dup_last);
	CompanyID owner = CompanyID::Invalid();
	for (const Company *c : Company::Iterate()) {
		owner = c->index;
		break;
	}
	_van_crossings.clear();
	uint sent = 0;
	std::string error;
	for (TileIndex crossing : crossings) {
		if (_van_crossings.size() >= count) break;
		const DiagDirection dir = AxisToDiagDir(GetCrossingRoadAxis(crossing));
		const TileIndex side_a = VanCrossingSide(crossing, dir, 2);
		const TileIndex side_b = VanCrossingSide(crossing, ReverseDiagDir(dir), 2);
		if (side_a == INVALID_TILE || side_b == INVALID_TILE) continue;
		_van_crossings.push_back(crossing);
		for (const auto &[from, to] : {std::pair{side_a, side_b}, std::pair{side_b, side_a}}) {
			std::vector<PeepVanStop> stops;
			for (uint k = 0; k < 8; k++) stops.push_back(PeepVanStop{k % 2 == 0 ? to : from, PeepVanStopKind::PickUp, {}, fmt::format("side {}", k % 2), 0});
			if (SpawnPeepVan(owner, from, std::move(stops), error) != VehicleID::Invalid()) sent++;
		}
		IConsolePrint(CC_INFO, "vancross,{},{},rail company {}", TileX(crossing), TileY(crossing), GetTileOwner(crossing).base() + 1);
	}
	IConsolePrint(CC_INFO, "vancrossings,crossings {},of {} near trains,vans {}{}", _van_crossings.size(), crossings.size(), sent, error.empty() ? "" : ",last error " + error);
}

/** For each crossing 'peeps_van crossings' used: whether its barriers are down, and the vans within 2 tiles along its road, standing or not. */
static void LookAtVanCrossings()
{
	for (TileIndex crossing : _van_crossings) {
		if (!IsLevelCrossingTile(crossing)) continue;
		uint nearby = 0;
		uint standing = 0;
		uint on = 0;
		for (const auto &[id, van] : _peep_world.vans) {
			const RoadVehicle *v = RoadVehicle::GetIfValid(id);
			if (v == nullptr || DistanceManhattan(v->tile, crossing) > 2) continue;
			nearby++;
			if (v->tile == crossing) on++;
			if (v->cur_speed == 0 && van.halt == 0) standing++;
		}
		if (nearby == 0 && !IsCrossingBarred(crossing)) continue;
		IConsolePrint(CC_INFO, "vancrosslook,{},{},barred {},vans near {},on it {},standing not halting {}", TileX(crossing), TileY(crossing), IsCrossingBarred(crossing) ? 1 : 0, nearby, on, standing);
	}
}

/** Print the tiles within @p radius of @p centre as one text row per tile row, north row first. Legend: r road a van halts on, D road depot, S other road, H house, . anything else. */
static void PrintVanMap(TileIndex centre, uint radius)
{
	const TileArea box = TileArea(centre, 1, 1).Expand(radius);
	IConsolePrint(CC_INFO, "vanmap,from {},{},to {},{}", TileX(box.tile), TileY(box.tile), TileX(box.tile) + box.w - 1, TileY(box.tile) + box.h - 1);
	for (uint y = TileY(box.tile); y < TileY(box.tile) + box.h; y++) {
		std::string row;
		for (uint x = TileX(box.tile); x < TileX(box.tile) + box.w; x++) {
			const TileIndex tile = TileXY(x, y);
			if (IsRoadDepotTile(tile)) {
				row += 'D';
			} else if (IsPeepVanStopTile(tile)) {
				row += 'r';
			} else if (IsTileType(tile, TileType::Road) || IsTileType(tile, TileType::Station)) {
				row += 'S';
			} else {
				row += IsTileType(tile, TileType::House) ? 'H' : '.';
			}
		}
		IConsolePrint(CC_INFO, "vanmap,{},{}", y, row);
	}
}

/** The next tick at peep clock time @p text, HH:MM, after @p after. */
static std::optional<ScaledTickCounter> ParseVanClock(std::string_view text, ScaledTickCounter after)
{
	const size_t colon = text.find(':');
	if (colon == std::string_view::npos) return std::nullopt;
	const std::optional<uint> hours = ParseArg<uint>(text.substr(0, colon));
	const std::optional<uint> minutes = ParseArg<uint>(text.substr(colon + 1));
	if (!hours.has_value() || !minutes.has_value() || *hours >= 24 || *minutes >= 60) return std::nullopt;
	const ScaledTickCounter in_day = (*hours * 60 + *minutes) * PEEP_TICKS_PER_MINUTE;
	ScaledTickCounter at = after / PEEP_TICKS_PER_DAY * PEEP_TICKS_PER_DAY + in_day;
	if (at <= after) at += PEEP_TICKS_PER_DAY;
	return at;
}

/**
 * Plan van rounds for the day workers at home who live nearest the place but beyond a walk from it, and book them.
 * @param depot The depot whose vans carry them.
 * @param place Where they go.
 * @param arrive Their arrive-by time.
 * @param count How many to take.
 * @param finish When they finish there, for a round home. None means no round home.
 * @param walkers Take only those with no road beside home, who walk to the van.
 */
static void PlanTestVanRounds(TileIndex depot, TileIndex place, ScaledTickCounter arrive, uint count, std::optional<ScaledTickCounter> finish, bool walkers)
{
	std::vector<std::pair<uint, uint32_t>> nearest;
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || peep.work == INVALID_TILE || peep.night_shift) continue;
		const uint distance = DistanceManhattan(peep.home, place);
		if (distance <= PEEP_WALK_TILES) continue;
		nearest.emplace_back(distance, index);
	}
	std::ranges::sort(nearest);
	if (walkers) {
		/* Nearest first, stopping at the count, since each check runs a walk search. */
		std::vector<std::pair<uint, uint32_t>> walking;
		for (const auto &entry : nearest) {
			if (walking.size() == count) break;
			const TileIndex home = _peep_world.peeps[entry.second].home;
			const TileIndex pick_up = PeepVanPickUpTile(home);
			if (pick_up != INVALID_TILE && !IsPeepVanStopBesideHome(home, pick_up)) walking.push_back(entry);
		}
		nearest = std::move(walking);
	}
	if (nearest.size() > count) nearest.resize(count);
	std::vector<PeepDriverTrip> trips;
	for (const auto &[distance, index] : nearest) {
		trips.push_back({index, depot, place, arrive, false});
		if (finish.has_value()) trips.push_back({index, depot, place, *finish, true});
	}
	const PeepVanPlan plan = PlanPeepVanRounds(trips);
	IConsolePrint(CC_INFO, "vanplan,rounds {},drivers {},walkers {},unreachable {},refused {},walk {},arrive by {} day {}{}", plan.rounds, plan.drivers, plan.walkers, plan.unreachable,
			plan.refused, plan.walk, arrive % PEEP_TICKS_PER_DAY / PEEP_TICKS_PER_MINUTE, arrive / PEEP_TICKS_PER_DAY, plan.error.empty() ? std::string{} : fmt::format(",{}", plan.error));
	for (const auto &[distance, index] : nearest) {
		const Peep &peep = _peep_world.peeps[index];
		IConsolePrint(CC_INFO, "vandriver,{},home {},{},distance {}", index, TileX(peep.home), TileY(peep.home), distance);
	}
	PrintPeepVanRounds();
}

/** List the private cars out, trace them, or bring the mishaps of their blueprint (docs/design/private-cars.md). */
static bool ConPeepsCars(std::span<std::string_view> argv)
{
	if (argv.size() == 1) {
		PrintPeepCars();
		return true;
	}
	if (argv.size() == 3 && argv[1] == "trace") {
		SetPeepCarTrace(argv[2] == "on");
		return true;
	}
	if (argv.size() == 3 && argv[1] == "hold") {
		SetPeepCarHold(argv[2] == "on");
		return true;
	}
	if (argv.size() == 3 && argv[1] == "case") {
		RunPeepCarCase(argv[2]);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "owners") {
		PrintPeepCarOwners();
		return true;
	}
	if (argv.size() == 3 && argv[1] == "way") {
		const std::optional<uint32_t> peep = ParseArg<uint32_t>(argv[2]);
		if (!peep.has_value() || *peep >= _peep_world.peeps.size()) return false;
		PrintPeepCarWay(*peep);
		return true;
	}
	IConsolePrint(CC_HELP, "Private cars. Usage: 'peeps_cars' lists them and their trips, 'peeps_cars trace on|off' prints every step of each car, "
			"'peeps_cars owners' counts owners by town, 'peeps_cars way <peep>' prints that peep's way to work by car, "
			"'peeps_cars hold on|off' lets no car pull out, 'peeps_cars case <row>' does the mishap of that blueprint row (25 to 32, 35) to the first car it fits.");
	return true;
}

/**
 * Send a company van from a road depot or a road tile through the given stops and back, or list the vans out (DESIGN.md Drivers and company vans).
 * The van belongs to the depot's owner, or on a road tile to the first company, so every side builds the same van.
 */
static bool ConPeepsVan(std::span<std::string_view> argv)
{
	if (argv.size() == 2 && argv[1] == "list") {
		PrintPeepVans();
		return true;
	}
	if ((argv.size() == 2 || argv.size() == 3) && argv[1] == "win") {
		const std::optional<uint> id = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::optional<uint>{};
		const VehicleID first = _peep_world.vans.empty() ? VehicleID::Invalid() : _peep_world.vans.begin()->first;
		const RoadVehicle *v = RoadVehicle::GetIfValid(id.has_value() ? VehicleID{*id} : first);
		if (v == nullptr || !v->IsCompanyVan()) return false;
		ShowVehicleViewWindow(v);
		IConsolePrint(CC_INFO, "vanwin,{}", v->index.base());
		return true;
	}
	if (argv.size() == 3 && argv[1] == "trace") {
		SetPeepVanTrace(argv[2] == "on");
		return true;
	}
	if ((argv.size() == 3 || (argv.size() == 5 && argv[2] == "base")) && (argv[1] == "hold" || argv[1] == "go" || argv[1] == "giveup")) {
		std::vector<RoadVehicle *> targets;
		if (argv.size() == 5) {
			/* A test of rounds the game plans names the base, since it cannot know the van's index ahead. */
			const std::optional<uint> x = ParseArg<uint>(argv[3]);
			const std::optional<uint> y = ParseArg<uint>(argv[4]);
			if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
			for (const auto &[id, van] : _peep_world.vans) {
				RoadVehicle *v = RoadVehicle::GetIfValid(id);
				if (v != nullptr && van.base == TileXY(*x, *y) && !van.gone) targets.push_back(v);
			}
		} else {
			const std::optional<uint> id = ParseArg<uint>(argv[2]);
			RoadVehicle *v = id.has_value() ? RoadVehicle::GetIfValid(VehicleID{*id}) : nullptr;
			if (v == nullptr || !v->IsCompanyVan() || GetPeepVan(v->index) == nullptr) return false;
			targets.push_back(v);
		}
		for (RoadVehicle *v : targets) {
			/* A stopped van stands where it is and its route waits. A van given up must run its next tick to be deleted. */
			if (argv[1] == "hold") {
				v->vehstatus.Set(VehState::Stopped);
			} else {
				v->vehstatus.Reset(VehState::Stopped);
			}
			if (argv[1] == "giveup") RetirePeepVan(v, "given up");
			IConsolePrint(CC_INFO, "van{},{},{},at {},{}", argv[1], _state_ticks.base(), v->index.base(), TileX(v->tile), TileY(v->tile));
		}
		if (targets.empty()) IConsolePrint(CC_WARNING, "van{},{},no van out", argv[1], _state_ticks.base());
		return true;
	}
	if (argv.size() == 3 && argv[1] == "depots") {
		const std::optional<uint> town_id = ParseArg<uint>(argv[2]);
		const Town *town = town_id.has_value() ? Town::GetIfValid(*town_id) : nullptr;
		if (town == nullptr) return false;
		for (const Depot *depot : Depot::Iterate()) {
			if (!IsRoadDepotTile(depot->xy) || DistanceManhattan(depot->xy, town->xy) > 24) continue;
			IConsolePrint(CC_INFO, "vandepot,{},{},company {},distance {}", TileX(depot->xy), TileY(depot->xy), GetTileOwner(depot->xy).base() + 1, DistanceManhattan(depot->xy, town->xy));
		}
		IConsolePrint(CC_INFO, "vantown,{},{}", TileX(town->xy), TileY(town->xy));
		return true;
	}
	if (argv.size() >= 3 && argv[1] == "peep") {
		for (size_t i = 2; i < argv.size(); i++) {
			const std::optional<uint32_t> index = ParseArg<uint32_t>(argv[i]);
			if (!index.has_value() || *index >= _peep_world.peeps.size()) return false;
			const Peep &peep = _peep_world.peeps[*index];
			const bool scheduled = !IsPeepOffSchedule(peep.state);
			const int64_t wake = scheduled ? (static_cast<int64_t>(peep.next_event) - static_cast<int64_t>(_scaled_tick_counter)) / PEEP_TICKS_PER_MINUTE : -1;
			auto xy = [](TileIndex tile) { return tile == INVALID_TILE ? std::string("-") : fmt::format("{} {}", TileX(tile), TileY(tile)); };
			IConsolePrint(CC_INFO, "vanpeep,{},state {},purpose {},home {},place {},target {},wakes in {} min", *index, to_underlying(peep.state), to_underlying(peep.purpose),
					xy(peep.home), xy(peep.place), xy(peep.target), wake);
		}
		return true;
	}
	if (argv.size() == 4 && argv[1] == "map") {
		const std::optional<TileIndex> centre = ParseVanTile(argv[2]);
		const std::optional<uint> radius = ParseArg<uint>(argv[3]);
		if (!centre.has_value() || !radius.has_value() || *radius > 24) return false;
		PrintVanMap(*centre, *radius);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "rounds") {
		PrintPeepVanRounds();
		return true;
	}
	if (argv.size() == 4 && argv[1] == "reaches") {
		const std::optional<TileIndex> place = ParseVanTile(argv[2]);
		const std::optional<TileIndex> base = ParseVanTile(argv[3]);
		if (!place.has_value() || !base.has_value()) return false;
		IConsolePrint(CC_INFO, "reaches,{},{},from {},{},{}", TileX(*place), TileY(*place), TileX(*base), TileY(*base), PeepVanReaches(*place, *base) ? "yes" : "no");
		return true;
	}
	if (argv.size() == 3 && argv[1] == "pickup") {
		const std::optional<TileIndex> home = ParseVanTile(argv[2]);
		if (!home.has_value()) return false;
		const TileIndex pick_up = PeepVanPickUpTile(*home);
		if (pick_up == INVALID_TILE) {
			IConsolePrint(CC_INFO, "vanpickup,{},{},none", TileX(*home), TileY(*home));
			return true;
		}
		IConsolePrint(CC_INFO, "vanpickup,{},{},at {},{},beside {}", TileX(*home), TileY(*home), TileX(pick_up), TileY(pick_up), IsPeepVanStopBesideHome(*home, pick_up) ? "yes" : "no");
		return true;
	}
	if (argv.size() >= 6 && argv.size() <= 8 && argv[1] == "round") {
		const bool walkers = argv.back() == "walkers";
		const size_t args = walkers ? argv.size() - 1 : argv.size();
		const std::optional<TileIndex> depot = ParseVanTile(argv[2]);
		const std::optional<TileIndex> place = ParseVanTile(argv[3]);
		const std::optional<ScaledTickCounter> arrive = ParseVanClock(argv[4], _scaled_tick_counter);
		const std::optional<uint> count = ParseArg<uint>(argv[5]);
		const bool home_round = args == 7;
		const std::optional<ScaledTickCounter> finish = home_round && arrive.has_value() ? ParseVanClock(argv[6], *arrive) : std::nullopt;
		if (args < 6 || args > 7 || !depot.has_value() || !place.has_value() || !arrive.has_value() || !count.has_value() || (home_round && !finish.has_value())) return false;
		PlanTestVanRounds(*depot, *place, *arrive, *count, finish, walkers);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "many") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		const std::optional<uint> town_id = ParseArg<uint>(argv[3]);
		const Town *town = town_id.has_value() ? Town::GetIfValid(*town_id) : nullptr;
		if (!count.has_value() || town == nullptr) return false;
		SendManyVans(*count, town);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "crossings") {
		if (argv[2] == "look") {
			LookAtVanCrossings();
			return true;
		}
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		if (!count.has_value()) return false;
		SendCrossingVans(*count);
		return true;
	}
	if (argv.size() < 3) {
		IConsolePrint(CC_HELP, "Send a company van out of a road depot, or from a road tile, through stops and back: picks up at each stop, drops off at the last. "
				"Tiles are x,y. Usage: 'peeps_van <depot x,y> <x,y> [<x,y> ...]', 'peeps_van many <count> <town>' (half from road depots within 24 tiles, half from its streets, "
				"3 stops each within 12 tiles of its centre), 'peeps_van list', 'peeps_van win [vehicle]' to open its window, the first van's by default, through the vehicle window's entry, "
				"'peeps_van crossings <count>' (2 vans back and forth 4 times over each of up to count level crossings within 16 tiles of a train), 'peeps_van crossings look' (their barriers and the vans near them), "
				"'peeps_van round <depot x,y> <to x,y> <HH:MM> <count> [<HH:MM>] [walkers]' to plan van rounds taking the count day workers at home living nearest the place, past a walk from it, "
				"only those with no road beside home with 'walkers', "
				"there by the first time and with the second home from there at that time, 'peeps_van rounds' to list the planned rounds, 'peeps_van depots <town>' to list road depots within 24 tiles of it, 'peeps_van map <x,y> <radius>' to print the roads around a tile, 'peeps_van reaches <place x,y> <base x,y>' to print whether a van from the base reaches the place and back, as a far overnight handover asks, 'peeps_van pickup <home x,y>' to print where a driver living there gets in, 'peeps_van peep <index> ...' to print a peep's state and purpose numbers, "
				"'peeps_van hold <vehicle>' to stop a van where it stands, 'peeps_van go <vehicle>' to let it drive on, "
				"'peeps_van giveup <vehicle>' to cut its round there as a van with no road does (each of the three takes 'base <x> <y>' for every van out of that base), "
				"or 'peeps_van trace <on | off>' to print each halt, leave, end, leg and round arrival.");
		return true;
	}
	const std::optional<TileIndex> start = ParseVanTile(argv[1]);
	if (!start.has_value()) return false;
	std::vector<PeepVanStop> stops;
	for (size_t i = 2; i < argv.size(); i++) {
		const std::optional<TileIndex> tile = ParseVanTile(argv[i]);
		if (!tile.has_value()) return false;
		const PeepVanStopKind kind = i + 1 == argv.size() ? PeepVanStopKind::DropOff : PeepVanStopKind::PickUp;
		stops.push_back(PeepVanStop{*tile, kind, {}, fmt::format("stop {}", i - 1), 0});
	}
	CompanyID owner = CompanyID::Invalid();
	if (IsRoadDepotTile(*start)) {
		owner = GetTileOwner(*start);
	} else {
		for (const Company *c : Company::Iterate()) {
			owner = c->index;
			break;
		}
	}
	std::string error;
	const VehicleID van = SpawnPeepVan(owner, *start, std::move(stops), error);
	if (van == VehicleID::Invalid()) {
		IConsolePrint(CC_ERROR, "van: {}", error);
		return true;
	}
	IConsolePrint(CC_INFO, "van,{}", van.base());
	return true;
}

/** Print the night grade's minute and level, or show a fixed peep clock minute's grade for screenshots. Draw only, so it runs anywhere. */
static bool ConPeepsNight(std::span<std::string_view> argv)
{
	if (argv.size() == 3 && argv[1] == "lights" && (argv[2] == "on" || argv[2] == "off")) {
		SetNightLightsHidden(argv[2] == "off");
		MarkWholeScreenDirty();
		return true;
	}
	if (argv.empty() || argv.size() > 2) {
		IConsolePrint(CC_HELP, "Print the night grade's peep clock minute and level, or with a minute of the day show that minute's grade until 'clock' brings back the peep clock's, "
				"or hide the night lights over the grade to time them. Usage: 'peeps_night [<minute> | clock | lights <on | off>]'.");
		return true;
	}
	if (argv.size() == 2) {
		if (argv[1] == "clock") {
			SetNightGradeMinute(std::nullopt);
		} else {
			const std::optional<uint> minute = ParseArg<uint>(argv[1]);
			if (!minute.has_value() || *minute >= PEEP_DAY_MINUTES) return false;
			SetNightGradeMinute(minute);
		}
		UpdateNightGrade();
	}
	IConsolePrint(CC_INFO, "night,minute {},clock {},level {}", NightGradeMinute(), PeepClockMinute(), CurrentNightGrade().level);
	return true;
}

/* Town window screenshots. */

/** Open the town windows of the biggest towns, or of one town after "town", and with a last word "authority" their Local authority windows, "catchment" their coverage, "problems" their Problems window, else their Needs windows. */
static bool ConPeepsTownWin(std::span<std::string_view> argv)
{
	if (argv.size() < 2) return true;
	std::vector<const Town *> towns;
	size_t extra_at = 2;
	if (argv[1] == "town") {
		const std::optional<uint> id = argv.size() > 2 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		towns.push_back(Town::Get(*id));
		extra_at = 3;
	} else {
		towns = TownsByResidents();
		towns.resize(std::min<size_t>(towns.size(), ParseArg<uint32_t>(argv[1]).value_or(1)));
	}
	std::optional<WidgetID> extra;
	if (argv.size() > extra_at) {
		const std::string_view word = argv[extra_at];
		extra = word == "authority" ? WID_TV_SHOW_AUTHORITY : word == "catchment" ? WID_TV_CATCHMENT : word == "problems" ? WID_TV_PROBLEMS : WID_TV_PEOPLE;
	}
	for (const Town *town : towns) {
		ShowTownViewWindow(town->index);
		Window *w = FindWindowById(WindowClass::TownView, town->index);
		if (w != nullptr && extra.has_value()) w->OnClick({}, *extra, 1);
		/* The Coverage button is one pin for the whole map, so a second press would lift it. */
		if (extra == WID_TV_CATCHMENT) extra.reset();
	}
	return true;
}

/** Prints where @p w sits on the screen, to crop a shot to it. */
static void PrintWindowRect(const Window *w)
{
	if (w == nullptr) return;
	IConsolePrint(CC_INFO, "window {} {} {} {}", w->left, w->top, w->width, w->height);
}

/** Prints the outlined target's area, so a test can clear what a picked row points at. */
static void PrintCouncilTarget()
{
	const CouncilTarget *target = CouncilHoverTarget();
	if (target == nullptr || target->area.tile == INVALID_TILE) return;
	IConsolePrint(CC_INFO, "target {} {} {} {}", TileX(target->area.tile), TileY(target->area.tile), target->area.w, target->area.h);
}

/** Prints the old centres the map outlines for a clearing tool, an open road toolbar or a truck's orders window. */
static void PrintCouncilCentreTargets()
{
	const std::span<const CouncilTarget> targets = CouncilCentreTargets();
	IConsolePrint(CC_INFO, "centre outlines {}", targets.size());
	for (const CouncilTarget &target : targets) {
		IConsolePrint(CC_INFO, "centre outline {} {} {} {}", TileX(target.area.tile), TileY(target.area.tile), target.area.w, target.area.h);
	}
}

/** Open council windows without their town windows, so a shot holds only them. */
static std::optional<CouncilKind> ParseCouncilKind(std::string_view name);

/** Print the open dropdown's left, top, width and height, so a test can find its rows. */
static void PrintDropdownRect()
{
	const Window *dropdown = FindWindowById(WindowClass::DropdownMenu, 0);
	if (dropdown == nullptr) {
		IConsolePrint(CC_INFO, "no dropdown");
		return;
	}
	IConsolePrint(CC_INFO, "dropdown {} {} {} {}", dropdown->left, dropdown->top, dropdown->width, dropdown->height);
}

static bool ConPeepsCouncilWin(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Open the council window of each town given, or the Councils list. 'pick <row>' clicks an item row of the last window opened, outlining its target. "
				"'pays <row>' clicks an item row's Pays cell, opening its tender. 'lobby' and 'sponsor' click the council window's dropdowns and print the dropdown's rect, 'buylobby <row>' and 'buysponsor <row>' click and pick a row of their offers. "
				"'offers' works the sponsor offers out again as an invalidation does, then clicks Sponsor, which searches industry sites, times both, prints each row with its target, price, outline and tooltip, "
				"and whether the game's random draws moved, and leaves the list open. 'hoversponsor <row>' hovers a sponsor row as the dropdown does, clicking Sponsor first when its list is shut. "
				"'noerror' closes and drops the error messages, a load's warning among them. 'at <x> <y>' moves the last council window's top left corner there. "
				"'tender <town> <kind> [less|more|bid|sum <typed>]...' opens a tender window and clicks its buttons, sum typing in the number box. "
				"'list' takes a grouping (town, kind, none), 'fold' folds the first group, 'foldall' clicks every group's fold arrow, 'end' scrolls to the last row, 'filter <text>' types in the filter box, 'tenders' toggles Tenders. "
				"Each prints the last window's left, top, width and height, and a pick the outlined area's corner and size. 'road' opens the road toolbar and 'orders <vehicle>' a vehicle's orders, the first truck's or bus's with 'truck' or 'bus', "
				"and both print the old centres outlined for them. 'clear' opens the landscaping toolbar and picks its dynamite, printing every old centre outlined. 'close' closes all three. 'spectate', typed in single player, makes the local side a spectator. "
				"Usage: 'peeps_councilwin <town>... [pick <row>] [pays <row>] [lobby|sponsor] [buylobby|buysponsor <row>] [offers] [hoversponsor <row>] [noerror] [at <x> <y>]', 'peeps_councilwin tender <town> <kind> [less|more|bid|sum <typed>]...', "
				"'peeps_councilwin list [town|kind|none] [fold] [foldall] [end] [filter <text>] [tenders] [pick <row>]', "
				"'peeps_councilwin road|orders <vehicle|truck|bus>|clear|close|spectate'.");
		return true;
	}
	if (argv[1] == "spectate" && argv.size() == 2) {
		/* A month script runs as no company, which SetLocalCompany asserts against, and a client would desync its commands. */
		if (_networking || !IsLocalCompany()) {
			IConsolePrint(CC_ERROR, "Spectate only by typing it in a single player game.");
			return true;
		}
		SetLocalCompany(COMPANY_SPECTATOR);
		IConsolePrint(CC_INFO, "spectating");
		return true;
	}
	if (argv[1] == "road" && argv.size() == 2) {
		PrintWindowRect(ShowBuildRoadToolbar(_last_built_roadtype));
		PrintCouncilCentreTargets();
		return true;
	}
	if (argv[1] == "orders" && argv.size() == 3) {
		const Vehicle *v = nullptr;
		if (argv[2] == "truck" || argv[2] == "bus") {
			const bool truck = argv[2] == "truck";
			for (const RoadVehicle *rv : RoadVehicle::IterateFrontOnly()) {
				if (IsCouncilTruckOrdersVehicle(rv) == truck && (truck || rv->IsBus())) {
					v = rv;
					break;
				}
			}
		} else {
			const std::optional<uint> id = ParseArg<uint>(argv[2]);
			v = id.has_value() ? Vehicle::GetIfValid(VehicleID(*id)) : nullptr;
		}
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		IConsolePrint(CC_INFO, "orders of vehicle {}", v->index);
		ShowOrdersWindow(v);
		PrintWindowRect(FindWindowById(WindowClass::VehicleOrders, v->index));
		PrintCouncilCentreTargets();
		return true;
	}
	if (argv[1] == "clear" && argv.size() == 2) {
		Window *toolbar = ShowTerraformToolbar();
		if (toolbar == nullptr) return false;
		if (!toolbar->IsWidgetLowered(WID_TT_DEMOLISH)) toolbar->OnClick({}, WID_TT_DEMOLISH, 1);
		PrintWindowRect(toolbar);
		PrintCouncilCentreTargets();
		return true;
	}
	if (argv[1] == "close" && argv.size() == 2) {
		CloseWindowByClass(WindowClass::BuildToolbar);
		CloseWindowByClass(WindowClass::VehicleOrders);
		CloseWindowByClass(WindowClass::ScenarioGenerateLandscape);
		PrintCouncilCentreTargets();
		return true;
	}
	if (argv[1] == "tender") {
		if (argv.size() < 4) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value()) return false;
		ShowCouncilTender(TownID(*id), *kind);
		const Window *w = FindWindowById(WindowClass::CouncilTender, *id * COUNCIL_KINDS + to_underlying(*kind));
		if (w == nullptr) return false;
		for (size_t i = 4; i < argv.size(); i++) {
			const std::string_view button = argv[i];
			const std::string_view typed = button == "sum" && i + 1 < argv.size() ? argv[++i] : std::string_view{};
			if (!ClickCouncilTender(TownID(*id), *kind, button, typed)) return false;
		}
		PrintWindowRect(w);
		return true;
	}
	if (argv[1] == "list") {
		ShowCouncilsList();
		Window *w = FindWindowById(WindowClass::CouncilList, 0);
		if (w == nullptr) return false;
		for (size_t i = 2; i < argv.size(); i++) {
			const std::string_view word = argv[i];
			if (word == "town" || word == "kind" || word == "none") {
				w->OnDropdownSelect(WID_CCL_GROUP_BY, word == "town" ? 0 : (word == "kind" ? 1 : 2), 0);
			} else if (word == "fold") {
				const NWidgetBase *list_widget = w->GetWidget<NWidgetBase>(WID_CCL_LIST);
				const Rect list = list_widget->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
				/* The first row sits under the column names. */
				w->OnClick({list.left + 1, list.top + static_cast<int>(list_widget->resize_y) + 1}, WID_CCL_LIST, 1);
			} else if (word == "foldall") {
				size_t heads = 0;
				while (ClickCouncilListHeadFold(heads)) heads++;
				IConsolePrint(CC_INFO, "folds clicked {}", heads);
			} else if (word == "end") {
				Scrollbar *scroll = w->GetScrollbar(WID_CCL_SCROLLBAR);
				scroll->SetPosition(scroll->GetCount());
				IConsolePrint(CC_INFO, "rows {} at {} showing {}", scroll->GetCount(), scroll->GetPosition(), scroll->GetCapacity());
			} else if (word == "filter" && i + 1 < argv.size()) {
				QueryString *query = w->querystrings[WID_CCL_FILTER];
				query->text.Assign(argv[++i]);
				w->OnEditboxChanged(WID_CCL_FILTER);
			} else if (word == "tenders") {
				w->OnClick({}, WID_CCL_TENDERS, 1);
			} else if (word == "pick" && i + 1 < argv.size()) {
				const std::optional<uint> row = ParseArg<uint>(argv[++i]);
				if (!row.has_value()) return false;
				const NWidgetBase *list_widget = w->GetWidget<NWidgetBase>(WID_CCL_LIST);
				const Rect list = list_widget->GetCurrentRect().Shrink(WidgetDimensions::scaled.framerect);
				const int row_height = static_cast<int>(list_widget->resize_y);
				w->OnClick({list.left + list.Width() / 2, list.top + static_cast<int>(*row + 1) * row_height + 1}, WID_CCL_LIST, 1);
			} else {
				return false;
			}
		}
		w->SetDirty();
		PrintWindowRect(w);
		PrintCouncilTarget();
		return true;
	}
	TownID last = TownID::Invalid();
	bool dropdown = false;
	for (size_t i = 1; i < argv.size(); i++) {
		const std::string_view word = argv[i];
		if (word == "offers") {
			if (last == TownID::Invalid()) return false;
			const uint32_t random_before = _random.state[0] ^ _random.state[1];
			const uint32_t peeps_before = _peep_world.random.state[0] ^ _peep_world.random.state[1];
			for (const std::string &line : DescribeCouncilSponsorOffers(last)) IConsolePrint(CC_INFO, "{}", line);
			const bool moved = random_before != (_random.state[0] ^ _random.state[1]) || peeps_before != (_peep_world.random.state[0] ^ _peep_world.random.state[1]);
			IConsolePrint(CC_INFO, "random {}", moved ? "moved" : "kept");
			continue;
		}
		if (word == "noerror") {
			/* A load's warning, such as compatible sets loaded, would cover a shot. Clearing leaves the error system off, so it is turned on again. */
			ClearErrorMessages();
			ShowFirstError();
			continue;
		}
		if (word == "at" && i + 2 < argv.size()) {
			const std::optional<int> x = ParseArg<int>(argv[++i]);
			const std::optional<int> y = ParseArg<int>(argv[++i]);
			Window *w = FindWindowById(WindowClass::TownAuthority, last);
			if (!x.has_value() || !y.has_value() || w == nullptr) return false;
			w->left = *x;
			w->top = *y;
			MarkWholeScreenDirty();
			continue;
		}
		if (word == "hoversponsor" && i + 1 < argv.size()) {
			const std::optional<uint> row = ParseArg<uint>(argv[++i]);
			if (!row.has_value() || last == TownID::Invalid() || !HoverCouncilSponsorOffer(last, *row)) return false;
			continue;
		}
		if ((word == "pick" || word == "pays" || word == "buylobby" || word == "buysponsor") && i + 1 < argv.size()) {
			const std::optional<uint> row = ParseArg<uint>(argv[++i]);
			if (!row.has_value() || last == TownID::Invalid()) return false;
			bool clicked = false;
			if (word == "pick") clicked = ClickCouncilRow(last, *row);
			if (word == "pays") clicked = ClickCouncilPays(last, *row);
			if (word == "buylobby" || word == "buysponsor") clicked = PickCouncilOffer(last, word == "buysponsor", *row);
			if (!clicked) return false;
			continue;
		}
		if (word == "lobby" || word == "sponsor") {
			if (last == TownID::Invalid()) return false;
			if (!OpenCouncilOffers(last, word == "sponsor")) IConsolePrint(CC_INFO, "{} disabled", word);
			dropdown = true;
			continue;
		}
		const std::optional<uint> id = ParseArg<uint>(argv[i]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		last = TownID(*id);
		ShowCouncilWindow(last);
	}
	PrintWindowRect(FindWindowById(WindowClass::TownAuthority, last));
	if (dropdown) PrintDropdownRect();
	PrintCouncilTarget();
	return true;
}

/** Open the land info window on a tile and scroll the main view to it. */
static bool ConPeepsLandInfo(std::span<std::string_view> argv)
{
	if (argv.size() != 3) {
		IConsolePrint(CC_HELP, "Open the land info window on a tile. Usage: 'peeps_landinfo <x> <y>'.");
		return true;
	}
	const std::optional<uint> x = ParseArg<uint>(argv[1]);
	const std::optional<uint> y = ParseArg<uint>(argv[2]);
	if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	ScrollMainWindowToTile(TileXY(*x, *y), true);
	/* The window asserts the local company acts, which a scheduled month script, run as no company, breaks. */
	AutoRestoreBackup cur_company(_current_company, _local_company);
	ShowLandInfo(TileXY(*x, *y));
	return true;
}

/**
 * Write the industry region map for tools/worldgen/regions.py: each tile's region bits as two bytes to `<file>.bits`, and to `<file>.txt` the map size, each industry with its
 * region and crew, and each station ring (DESIGN.md Industries by region).
 */
static bool ConPeepsRegions(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Write each tile's industry region bits to <file>.bits, and the industries, station rings, green strips and town zones to <file>.txt. Usage: 'peeps_regions <file>'.");
		return true;
	}
	const std::string bits_path = fmt::format("{}.bits", argv[1]);
	const std::string text_path = fmt::format("{}.txt", argv[1]);
	std::optional<FileHandle> bits_file = FileHandle::Open(bits_path, "wb");
	std::optional<FileHandle> text_file = FileHandle::Open(text_path, "w");
	if (!bits_file.has_value() || !text_file.has_value()) {
		IConsolePrint(CC_ERROR, "Cannot write {} or {}.", bits_path, text_path);
		return true;
	}
	worldgen::IndustryRegionScope regions;
	std::vector<uint16_t> bits(Map::Size());
	for (size_t index = 0; index < bits.size(); index++) bits[index] = worldgen::IndustryRegionBits(TileIndex{static_cast<uint32_t>(index)});
	std::fwrite(bits.data(), sizeof(uint16_t), bits.size(), *bits_file);
	fmt::print(*text_file, "map {} {}\n", Map::SizeX(), Map::SizeY());
	for (const Industry *ind : Industry::Iterate()) {
		if (IsPeepStoreType(ind->type)) continue;
		const auto crew = _peep_world.crews.find(ind->index);
		const bool has_crew = crew != _peep_world.crews.end();
		const uint64_t daily = ind->Produced().empty() ? 0 : PeepDailyProduction(ind, 0);
		const std::string_view rule = worldgen::IndustryRegionName(worldgen::IndustryRegionOf(ind->type));
		const std::string_view placed = worldgen::IndustryRegionName(worldgen::EffectiveIndustryRegion(ind->type));
		fmt::print(*text_file, "industry {} {} {} {}|{}|{}|{}|{}|{}|{}|{}\n", ind->index, TileX(ind->location.tile), TileY(ind->location.tile), ind->type,
				GetString(GetIndustrySpec(ind->type)->name), rule, placed, bits[ind->location.tile.base()], has_crew && crew->second.island ? 1 : 0,
				has_crew ? crew->second.jobs : 0, daily >> 16);
	}
	for (const TileArea &ring : ListStationRings()) {
		fmt::print(*text_file, "ring {} {} {} {}\n", TileX(ring.tile), TileY(ring.tile), ring.w, ring.h);
	}
	/* A strip's built counts its houses and town roads, which town growth should never lay there. A zone's counts the houses of its kind. */
	for (size_t i = 0; i < _town_zones.size(); i++) {
		const TownZone &zone = _town_zones[i];
		const TileArea &area = zone.area;
		if (zone.kind != TownZoneKind::Green) {
			const TownZoneTiles tiles = CountTownZoneTiles(i);
			fmt::print(*text_file, "zone {} {} {} {} {} {} {} {}\n", zone.town, TownZoneKindName(zone.kind), TileX(area.tile), TileY(area.tile), area.w, area.h, tiles.built, tiles.off);
			continue;
		}
		uint built = 0;
		for (TileIndex tile : area) {
			if (IsTileType(tile, TileType::House) || (IsTileType(tile, TileType::Road) && IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN))) built++;
		}
		fmt::print(*text_file, "strip {} {} {} {} {} {}\n", zone.town, TileX(area.tile), TileY(area.tile), area.w, area.h, built);
	}
	IConsolePrint(CC_DEFAULT, "regions written to {} and {}", bits_path, text_path);
	return true;
}

/**
 * Print the People news items, the acceptance ones with "acceptance", the council ones with "councils", the economy ones with "economy", a town's Shops, Clinic and power news state with "town", or post the longest Shops and power
 * items about the town with the longest name with "long", the power items with "show power", or one People item of each kind with another argument.
 */
static bool ConPeepsNews(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "town") {
		const std::optional<uint> id = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		IConsolePrint(CC_INFO, "{}", PeepShopsNewsState(Town::Get(*id)));
		IConsolePrint(CC_INFO, "{}", PeepClinicNewsState(Town::Get(*id)));
		IConsolePrint(CC_INFO, "{}", PeepPowerNewsState(Town::Get(*id)));
		return true;
	}
	if (argv.size() > 1 && argv[1] == "long") {
		const Town *longest = nullptr;
		for (const Town *town : Town::Iterate()) {
			if (longest == nullptr || GetStringBoundingBox(town->GetCachedName(), FontSize::Large).width > GetStringBoundingBox(longest->GetCachedName(), FontSize::Large).width) longest = town;
		}
		if (longest == nullptr) return false;
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_FOOD_SHORT_MORE_UNREACHED, longest->index, STR_PEOPLE_FOODS_4, STR_PEOPLE_FOOD_BREAD, STR_PEOPLE_FOOD_MILK,
				STR_PEOPLE_FOOD_PROTEIN, STR_PEOPLE_FOOD_VEGETABLES), NewsType::People, longest->xy);
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_FOOD_SHORT_SOME_UNREACHED, longest->index, STR_PEOPLE_FOODS_3, STR_PEOPLE_FOOD_MILK, STR_PEOPLE_FOOD_PROTEIN,
				STR_PEOPLE_FOOD_VEGETABLES, STR_EMPTY), NewsType::People, longest->xy);
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_FOOD_BACK_REACHED, longest->index, STR_PEOPLE_FOODS_4, STR_PEOPLE_FOOD_BREAD, STR_PEOPLE_FOOD_MILK,
				STR_PEOPLE_FOOD_PROTEIN, STR_PEOPLE_FOOD_VEGETABLES), NewsType::People, longest->xy);
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_POWER_LOST_SHORT, longest->index), NewsType::People, longest->xy);
		return true;
	}
	if (argv.size() > 1 && (argv[1] == "acceptance" || argv[1] == "councils" || argv[1] == "economy" || argv[1] == "people")) {
		const NewsType type = argv[1] == "acceptance" ? NewsType::Acceptance : argv[1] == "councils" ? NewsType::Councils : argv[1] == "economy" ? NewsType::Economy : NewsType::People;
		uint count = 0;
		for (const NewsItem &ni : GetNews()) {
			if (ni.type != type) continue;
			count++;
			IConsolePrint(CC_INFO, "  {} news {}: {}", argv[1], ni.date.base(), StrMakeValid(ni.headline.GetDecodedString(), {}));
		}
		IConsolePrint(CC_INFO, "  {} {} news items, local company {}", count, argv[1], _local_company.base() + 1);
		return true;
	}
	if (argv.size() > 1) {
		const std::vector<const Town *> towns = TownsByResidents();
		const auto power_items = [&]() {
			for (const StringID power : {STR_NEWS_PEOPLE_POWER_LOST_NO_STATION, STR_NEWS_PEOPLE_POWER_LOST_NO_COAL, STR_NEWS_PEOPLE_POWER_LOST_SHORT, STR_NEWS_PEOPLE_POWER_LOST_FEW_WORKERS,
					STR_NEWS_PEOPLE_POWER_BACK}) {
				AddTileNewsItem(GetEncodedString(power, towns[0]->index), NewsType::People, towns[0]->xy);
			}
		};
		/* A news window shows each item about 17 seconds, so a screenshot of the power items skips the others. */
		if (argv.size() > 2 && argv[2] == "power") {
			power_items();
			return true;
		}
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_SHOPS_UNREACHED, towns[0]->index), NewsType::People, towns[0]->xy);
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_SHOPS_REACHED, towns[0]->index), NewsType::People, towns[0]->xy);
		const auto foods = [&](StringID headline, StringID list, StringID first, StringID second) {
			AddTileNewsItem(GetEncodedString(headline, towns[0]->index, list, first, second, STR_EMPTY, STR_EMPTY), NewsType::People, towns[0]->xy);
		};
		foods(STR_NEWS_PEOPLE_FOOD_SHORT, STR_JUST_STRING, STR_PEOPLE_FOOD_MILK, STR_EMPTY);
		foods(STR_NEWS_PEOPLE_FOOD_SHORT_SOME_UNREACHED, STR_JUST_STRING, STR_PEOPLE_FOOD_MILK, STR_EMPTY);
		foods(STR_NEWS_PEOPLE_FOOD_SHORT_MORE_UNREACHED, STR_PEOPLE_FOODS_2, STR_PEOPLE_FOOD_MILK, STR_PEOPLE_FOOD_PROTEIN);
		foods(STR_NEWS_PEOPLE_FOOD_BACK, STR_JUST_STRING, STR_PEOPLE_FOOD_MILK, STR_EMPTY);
		foods(STR_NEWS_PEOPLE_FOOD_BACK_REACHED, STR_PEOPLE_FOODS_2, STR_PEOPLE_FOOD_MILK, STR_PEOPLE_FOOD_PROTEIN);
		for (const Industry *plant : Industry::Iterate()) {
			AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_QUIT, 40, GetString(STR_INDUSTRY_NAME, plant->index)), NewsType::People, plant->location.tile);
			break;
		}
		AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_HAMLET_FOUNDED, towns[0]->index, towns.back()->index), NewsType::People, towns.back()->xy);
		power_items();
		for (const Station *st : Station::Iterate()) {
			if (st->owner != _local_company || st->town != towns[0]) continue;
			AddTileNewsItem(GetEncodedString(STR_NEWS_PEOPLE_STRANDED_AT_STATION, 48, 3, st->index), NewsType::People, st->xy, st->index);
			break;
		}
		return true;
	}
	uint count = 0;
	for (const NewsItem &ni : GetNews()) {
		if (ni.type != NewsType::People) continue;
		count++;
		IConsolePrint(CC_INFO, "  people news {}: {}", ni.date.base(), StrMakeValid(ni.headline.GetDecodedString(), {}));
	}
	IConsolePrint(CC_INFO, "  {} people news items, local company {}", count, _local_company.base() + 1);
	return true;
}

/** A miss end for a test log: a stop's ID, a block's north tile, or a dash for none. */
static std::string MissPlaceText(PeepMissPlace place)
{
	if (place.IsNowhere()) return "-";
	if (place.IsStop()) return fmt::format("stop {}", place.GetStop());
	return fmt::format("tile {}x{}", TileX(place.GetBlock()), TileY(place.GetBlock()));
}

/** The town a Problems form names: its ID, or an invalid one for "all". Nothing when it parses as neither. */
static std::optional<TownID> ProblemsTownArg(std::string_view arg)
{
	if (arg == "all") return TownID::Invalid();
	const std::optional<uint> id = ParseArg<uint>(arg);
	if (!id.has_value() || !Town::IsValidID(*id)) return std::nullopt;
	return Town::Get(*id)->index;
}

/** An entry for #AddMissCases, its store key less the home town. */
struct MissCase {
	PeepRideKind kind;
	PeepMiss miss;
	TownID subject;
	PeepMissPlace from;
	PeepMissPlace to;
	uint32_t count; ///< Trips, or 0 for the faded tail of one.
};

/**
 * Replace the misses of @p town by one cause per form a place takes, so one screenshot shows them all (REDESIGN.md Problems window).
 * @return Whether the map has the stops, homes, store and second town they need.
 */
static bool AddMissCases(const Town *town)
{
	const Town *other = nullptr;
	for (const Town *t : Town::Iterate()) {
		if (t != town && (other == nullptr || DistanceManhattan(t->xy, town->xy) < DistanceManhattan(other->xy, town->xy))) other = t;
	}
	std::vector<const Station *> stops;
	for (const Station *st : Station::Iterate()) stops.push_back(st);
	std::ranges::sort(stops, {}, [town](const Station *st) { return std::pair{DistanceManhattan(st->xy, town->xy), st->index}; });
	std::vector<TileIndex> served;
	std::vector<TileIndex> unserved;
	HomeStops home_stops;
	TileIndex deserted = INVALID_TILE;
	for (const auto &[tile, building] : _peep_world.buildings) {
		if (ClosestTownFromTile(tile, UINT_MAX) != town) continue;
		if (building.residents == 0) {
			const TileIndex north = PeepMissPlace::Block(tile).GetBlock();
			if (home_stops.Of(town->index, north) == BlockHomes::Empty && (deserted == INVALID_TILE || north < deserted)) deserted = north;
			continue;
		}
		(LeisureStation(tile, town->index) != nullptr ? served : unserved).push_back(tile);
	}
	std::ranges::sort(served);
	std::ranges::sort(unserved);
	TileIndex store = INVALID_TILE;
	for (const auto &[tile, stock] : _peep_world.stores) {
		const TileIndex at{tile};
		if (ClosestTownFromTile(at, UINT_MAX) == town && (store == INVALID_TILE || at < store)) store = at;
	}
	if (other == nullptr || stops.size() < 2 || served.empty() || unserved.size() < 2 || store == INVALID_TILE || deserted == INVALID_TILE) return false;

	const PeepMissPlace near_stop = PeepMissPlace::Stop(stops[0]->index);
	const PeepMissPlace far_stop = PeepMissPlace::Stop(stops[1]->index);
	const PeepMissPlace bare = PeepMissPlace::Block(unserved.front());
	const PeepMissPlace bare_too = PeepMissPlace::Block(unserved.back());
	const PeepMissPlace covered = PeepMissPlace::Block(served.front());
	const PeepMissPlace other_centre = PeepMissPlace::Block(other->xy);
	const MissCase cases[] = {
		{PeepRideKind::Work, PeepMiss::NoRoute, town->index, near_stop, far_stop, 170},
		{PeepRideKind::Goods, PeepMiss::RideTooLong, town->index, near_stop, far_stop, 160},
		{PeepRideKind::Meal, PeepMiss::HomeTooLate, town->index, near_stop, far_stop, 155},
		{PeepRideKind::Family, PeepMiss::NoRoute, other->index, near_stop, other_centre, 150},
		{PeepRideKind::School, PeepMiss::NoRoute, town->index, near_stop, bare, 140},
		{PeepRideKind::Outing, PeepMiss::NoRoute, town->index, bare, bare_too, 130},
		{PeepRideKind::Outing, PeepMiss::NoReturn, town->index, bare, bare, 120},
		{PeepRideKind::School, PeepMiss::NoHomeStop, town->index, bare, {}, 110},
		{PeepRideKind::Work, PeepMiss::NoHomeStop, town->index, covered, {}, 60},
		{PeepRideKind::Work, PeepMiss::NoHomeStop, town->index, bare_too, {}, 40},
		{PeepRideKind::Outing, PeepMiss::NoHomeStop, town->index, covered, {}, 90},
		{PeepRideKind::Shop, PeepMiss::NoMilk, town->index, PeepMissPlace::Block(store), {}, 80},
		{PeepRideKind::Shop, PeepMiss::NoFood, town->index, bare, {}, 70},
		{PeepRideKind::Outing, PeepMiss::Stranded, town->index, far_stop, {}, 60},
		{PeepRideKind::Trip, PeepMiss::BedsFull, other->index, {}, {}, 50},
		{PeepRideKind::Work, PeepMiss::NoStation, other->index, other_centre, {}, 40},
		{PeepRideKind::Trip, PeepMiss::NoRoute, other->index, {}, {}, 30},
		{PeepRideKind::Family, PeepMiss::NoHomeStop, town->index, PeepMissPlace::Block(deserted), {}, 25},
		{PeepRideKind::Shop, PeepMiss::NoBread, town->index, bare, {}, 20},
		{PeepRideKind::Meal, PeepMiss::NoStation, town->index, bare, {}, 15},
		{PeepRideKind::Meal, PeepMiss::NoStation, town->index, bare_too, {}, 5},
		{PeepRideKind::Clinic, PeepMiss::NoDoctor, town->index, bare, {}, 0},
	};
	for (auto it = _peep_world.misses.begin(); it != _peep_world.misses.end();) it = std::get<0>(it->first) == town->index ? _peep_world.misses.erase(it) : std::next(it);
	for (const MissCase &entry : cases) {
		const uint32_t parts = entry.count * PeepMissPart(entry.miss);
		_peep_world.misses[{town->index, entry.kind, entry.miss, entry.subject, entry.from, entry.to}] = entry.count > 0 ? parts : PeepMissPart(entry.miss) / 2;
	}
	return true;
}

/** Count the faults under @p filter: a row that does not add up to its entries in the store, or a map mark with no entry behind it, for the whole list and for each of the first rows alone. */
static uint CheckProblems(const ProblemFilter &filter)
{
	uint faults = 0;
	const std::vector<Problem> rows = ListProblems(filter);
	btree::btree_map<ProblemKey, uint64_t> listed;
	for (const Problem &row : rows) listed[row.key] = row.missed;
	btree::btree_map<ProblemKey, uint64_t> stored;
	btree::btree_map<std::tuple<PeepMiss, PeepMissPlace, PeepMissPlace>, std::pair<uint64_t, uint16_t>> places;
	for (const auto &[entry, parts] : _peep_world.misses) {
		const auto &[town, kind, miss, subject, from, to] = entry;
		if (subject == TownID::Invalid()) continue;
		const ProblemKey key{town, kind, miss};
		stored[key] += parts;
		if (!listed.contains(key)) continue;
		auto &[place_parts, kinds] = places[{miss, from, to}];
		place_parts += parts;
		kinds |= 1U << to_underlying(kind);
	}
	const bool everything = filter.town == TownID::Invalid() && filter.need == ProblemNeed::All && !filter.group.has_value() && !filter.company.has_value();
	for (const auto &[key, parts] : stored) {
		const auto row = listed.find(key);
		const uint64_t shown = row == listed.end() ? 0 : row->second;
		const uint64_t whole = parts / PeepMissPart(key.miss);
		if (everything ? shown != whole : shown > whole) faults++;
	}
	const auto check_marks = [&faults, &places](std::span<const PeepMissMark> marks, uint16_t kinds_allowed) {
		for (const PeepMissMark &mark : marks) {
			const auto place = places.find({mark.miss, mark.where.from, mark.where.to});
			const bool backed = place != places.end() && mark.count <= place->second.first && (mark.kinds & ~(place->second.second & kinds_allowed)) == 0;
			if (!backed) faults++;
		}
	};
	check_marks(ProblemMarks(filter, rows), UINT16_MAX);
	for (size_t i = 0; i < std::min<size_t>(rows.size(), 20); i++) check_marks(ProblemMarks(filter, std::span{&rows[i], 1}), 1U << to_underlying(rows[i].key.kind));
	return faults;
}

/** Run #CheckProblems over every choice of the filters, for all towns and the biggest ones. */
static void CheckAllProblems()
{
	std::vector<TownID> towns{TownID::Invalid()};
	for (const Town *t : TownsByResidents()) {
		if (towns.size() > 5) break;
		towns.push_back(t->index);
	}
	uint filters = 0;
	uint faults = 0;
	for (const TownID town : towns) {
		for (uint8_t need = 0; need < to_underlying(ProblemNeed::End); need++) {
			for (uint8_t group = 0; group <= to_underlying(ProblemGroup::End); group++) {
				for (const bool mine : {false, true}) {
					ProblemFilter filter{.town = town, .need = static_cast<ProblemNeed>(need), .group = std::nullopt, .company = std::nullopt};
					if (group < to_underlying(ProblemGroup::End)) filter.group = static_cast<ProblemGroup>(group);
					if (mine && Company::IsValidID(_local_company)) filter.company = _local_company;
					filters++;
					faults += CheckProblems(filter);
				}
			}
		}
	}
	IConsolePrint(faults == 0 ? CC_INFO : CC_ERROR, "missed,check filters {},faults {}", filters, faults);
}

/** Microseconds one refresh of the Problems window on all towns takes, by step. */
static void TimeProblems()
{
	static constexpr uint RUNS = 50;
	using Clock = std::chrono::steady_clock;
	Clock::duration listing{};
	Clock::duration marking{};
	Clock::duration layering{};
	Clock::duration placing{};
	Clock::duration covering{};
	size_t rows = 0;
	size_t marks_drawn = 0;
	for (uint i = 0; i < RUNS; i++) {
		const ProblemFilter filter{};
		const Clock::time_point start = Clock::now();
		const std::vector<Problem> problems = ListProblems(filter);
		const Clock::time_point listed = Clock::now();
		std::vector<PeepMissMark> marks = ProblemMarks(filter, problems);
		const Clock::time_point marked = Clock::now();
		marks_drawn = marks.size();
		/* The layer skips marks that did not change, so an empty one in between makes each run the worst case. */
		SetMissedLayer({});
		const Clock::time_point cleared = Clock::now();
		SetMissedLayer(std::move(marks));
		const Clock::time_point layered = Clock::now();
		HomeStops home_stops;
		for (size_t row = 0; row < std::min<size_t>(problems.size(), 12); row++) ProblemWhereOf(problems[row], home_stops);
		const Clock::time_point placed = Clock::now();
		/* The slowest case: with a stop at every home, a row about missing stops checks each block of homes before it can say so. */
		HomeStops all_stops;
		for (const auto &[town, home] : _peep_world.town_homes) all_stops.Of(town, PeepMissPlace::Block(home).GetBlock());
		covering += Clock::now() - placed;
		rows = problems.size();
		listing += listed - start;
		marking += marked - listed;
		layering += layered - cleared;
		placing += placed - layered;
	}
	SetMissedLayer({});
	MarkPeepProblemsStale();
	const auto micros = [](Clock::duration took) { return std::chrono::duration<double, std::micro>(took).count() / RUNS; };
	IConsolePrint(CC_INFO, "missed,time entries {},rows {},marks {},list {:.0f} us,marks {:.0f} us,layer {:.0f} us,12 places {:.0f} us,homes {} in {:.0f} us", _peep_world.misses.size(), rows, marks_drawn,
			micros(listing), micros(marking), micros(layering), micros(placing), _peep_world.town_homes.size(), micros(covering));
}

/** The miss store's entries by reason and by what they were for. */
static void CountMisses()
{
	btree::btree_set<std::tuple<TownID, PeepRideKind, PeepMiss, TownID>> reasons;
	std::array<uint32_t, std::size(MISS_LABELS)> by_miss{};
	std::array<uint32_t, PEEP_MISS_KINDS> by_kind{};
	for (const auto &[key, amount] : _peep_world.misses) {
		reasons.insert({std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key)});
		by_miss[to_underlying(std::get<2>(key))]++;
		by_kind[to_underlying(std::get<1>(key))]++;
	}
	std::string split;
	for (size_t miss = 0; miss < by_miss.size(); miss++) {
		if (by_miss[miss] > 0) split += fmt::format(",{} {}", MISS_LABELS[miss], by_miss[miss]);
	}
	for (uint8_t kind = 0; kind < PEEP_MISS_KINDS; kind++) split += fmt::format(",{} {}", GetString(ProblemKindString(static_cast<PeepRideKind>(kind))), by_kind[kind]);
	IConsolePrint(CC_INFO, "missed,entries {},reasons {}{}", _peep_world.misses.size(), reasons.size(), split);
}

/** Print the rows @p filter lists, with their places. */
static void PrintProblems(const ProblemFilter &filter)
{
	const std::vector<Problem> problems = ListProblems(filter);
	HomeStops home_stops;
	for (const Problem &problem : problems) {
		const ProblemWhere where = ProblemWhereOf(problem, home_stops);
		const std::string place = where.to.empty() ? where.from : GetString(STR_PROBLEMS_WHERE_PAIR, where.from, where.to);
		const std::string text = fmt::format("{},{},{}", GetString(ProblemKindString(problem.key.kind)), GetString(ProblemMissString(problem.key.miss)), StrMakeValid(place, {}));
		IConsolePrint(CC_INFO, "missed,town {},{},at {}x{},missed {},places {},worst {} to {}", problem.key.town, text, TileX(where.tile), TileY(where.tile), problem.missed, problem.places,
				MissPlaceText(problem.worst.from), MissPlaceText(problem.worst.to));
	}
	IConsolePrint(CC_INFO, "missed,rows {}", problems.size());
}

/** Press toggle or pick filter @p argv[1] of the open Problems window as a player does. @return Whether it parsed. */
static bool SetProblemsFilter(std::span<std::string_view> argv)
{
	Window *w = FindWindowById(WindowClass::PeepProblems, 0);
	if (argv[1] == "mine" || argv[1] == "map") {
		const WidgetID widget = argv[1] == "mine" ? WID_PRB_MINE : WID_PRB_ON_MAP;
		if (w != nullptr && !w->IsWidgetDisabled(widget)) w->OnClick({}, widget, 1);
		return true;
	}
	if (argv.size() != 3) return false;
	int index = 0;
	WidgetID widget = WID_PRB_TOWN;
	if (argv[1] == "town") {
		const std::optional<TownID> town = ProblemsTownArg(argv[2]);
		if (!town.has_value()) return false;
		index = *town == TownID::Invalid() ? 0 : town->base() + 1;
	} else {
		const std::optional<uint> choice = ParseArg<uint>(argv[2]);
		const uint choices = argv[1] == "need" ? to_underlying(ProblemNeed::End) : to_underlying(ProblemGroup::End) + 1;
		if (!choice.has_value() || *choice >= choices) return false;
		widget = argv[1] == "need" ? WID_PRB_NEED : WID_PRB_GROUP;
		index = *choice;
	}
	if (w != nullptr) w->OnDropdownSelect(widget, index, 0);
	return true;
}

/** Open the Problems window and work it as a player does, or list, check and time what it shows (REDESIGN.md Problems window). */
static bool ConPeepsMissed(std::span<std::string_view> argv)
{
	if (argv.size() < 2 || argv.size() > 4) {
		IConsolePrint(CC_HELP, "Open the Problems window and work it as clicks do, each time printing what it lists and how many marks the map shows. "
				"Usage: 'peeps_missed open <town | all> [0-12]' (a need or wish: all, all needs, work and school, work, school, food, clinic, all wishes, outings, family, trips, goods, meals), "
				"'peeps_missed people <town> <0-9>' (click that share row of its Needs window), "
				"'peeps_missed town <town | all>', 'peeps_missed need <0-12>', "
				"'peeps_missed problem <0-7>' (all, no stop, no route, no ride back, shift times, too long, fell through, out of stock), "
				"'peeps_missed mine', 'peeps_missed map' (press the toggles), 'peeps_missed row <n>' (click a row, from 0), 'peeps_missed close', 'peeps_missed state', "
				"'peeps_missed list <town | all>' (the rows with their places), 'peeps_missed count' (the miss store's entries by reason and need), "
				"'peeps_missed check' (the rows and marks of every filter against the store), 'peeps_missed time' (a refresh on all towns), "
				"'peeps_missed cases <town>' (replace the town's misses by one cause per form of place, so it desyncs a network game), "
				"'peeps_missed clear' (empty the store, desyncs too), "
				"'peeps_missed hover <station id | off>' (light that stop's arcs as pointing at it does, whatever the mouse does, or hand the hover back to the mouse).");
		return true;
	}
	if (argv[1] == "count") {
		CountMisses();
		return true;
	}
	if (argv[1] == "check") {
		CheckAllProblems();
		return true;
	}
	if (argv[1] == "time") {
		TimeProblems();
		return true;
	}
	if (argv[1] == "hover") {
		if (argv.size() != 3) return false;
		if (argv[2] == "off") {
			ForceMissedLayerHover(std::nullopt);
			IConsolePrint(CC_INFO, "missed,hover off");
			return true;
		}
		const std::optional<uint> stop = ParseArg<uint>(argv[2]);
		if (!stop.has_value() || !Station::IsValidID(*stop)) return false;
		ForceMissedLayerHover(StationID(*stop));
		IConsolePrint(CC_INFO, "missed,hover {},lit {}", *stop, MissedLayerHoverStop() == StationID(*stop));
		return true;
	}
	if (argv[1] == "list") {
		const std::optional<TownID> town = argv.size() == 3 ? ProblemsTownArg(argv[2]) : std::nullopt;
		if (!town.has_value()) return false;
		ProblemFilter filter{};
		filter.town = *town;
		PrintProblems(filter);
		return true;
	}
	if (argv[1] == "clear" || argv[1] == "cases") {
		if (argv[1] == "clear") {
			_peep_world.misses.clear();
		} else {
			const std::optional<TownID> town = argv.size() == 3 ? ProblemsTownArg(argv[2]) : std::nullopt;
			if (!town.has_value() || *town == TownID::Invalid()) return false;
			if (!AddMissCases(Town::Get(*town))) IConsolePrint(CC_ERROR, "missed,cases need two stops, a home with a stop and two without, a block nobody lives in, a grocery and another town");
		}
		MarkPeepProblemsStale();
	} else if (argv[1] == "open") {
		const std::optional<TownID> town = argv.size() > 2 ? ProblemsTownArg(argv[2]) : std::nullopt;
		const std::optional<uint> need = argv.size() == 4 ? ParseArg<uint>(argv[3]) : 0;
		if (!town.has_value() || !need.has_value() || *need >= to_underlying(ProblemNeed::End)) return false;
		ShowProblemsWindow(*town, static_cast<ProblemNeed>(*need));
	} else if (argv[1] == "people") {
		const std::optional<TownID> town = argv.size() == 4 ? ProblemsTownArg(argv[2]) : std::nullopt;
		const std::optional<uint> row = argv.size() == 4 ? ParseArg<uint>(argv[3]) : std::nullopt;
		if (!town.has_value() || *town == TownID::Invalid() || !row.has_value() || *row > WID_TP_MEALS - WID_TP_NEEDS) return false;
		ShowTownPeopleWindow(*town);
		Window *people = FindWindowById(WindowClass::TownPeople, *town);
		if (people != nullptr) people->OnClick({}, WID_TP_NEEDS + static_cast<WidgetID>(*row), 1);
	} else if (argv[1] == "row") {
		const std::optional<uint> row = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (!row.has_value()) return false;
		if (!ClickProblemRow(*row)) IConsolePrint(CC_ERROR, "missed,no row {}", *row);
	} else if (argv[1] == "close") {
		CloseWindowById(WindowClass::PeepProblems, 0);
	} else if (argv[1] != "state") {
		const bool filter = argv[1] == "town" || argv[1] == "need" || argv[1] == "problem" || argv[1] == "mine" || argv[1] == "map";
		if (!filter || !SetProblemsFilter(argv)) return false;
	}
	IConsolePrint(CC_INFO, "missed,{}", ProblemsWindowState());
	return true;
}

/** The held jobs of the company workplace at @p tile, each shift's highest of each held day, today first. */
static std::string HeldText(TileIndex tile)
{
	const auto held = _peep_world.company_held.find(tile);
	if (held == _peep_world.company_held.end()) return "none";
	const PeepHeldJobs &days = held->second;
	return fmt::format("day {}/{}/{} night {}/{}/{}", days.day[0], days.day[1], days.day[2], days.night[0], days.night[1], days.night[2]);
}

/** Print one line for depot @p depot: its tile, type, owner, town, jobs, staff, what is based there and its service credit in visits. */
static void PrintPeepDepot(const Depot *depot)
{
	static constexpr std::string_view TYPE_NAMES[] = {"rail", "road", "ship", "air"};
	const VehicleType type = GetDepotVehicleType(depot->xy);
	const std::optional<PeepStaffView> view = PeepDepotWorkers(depot->index);
	const auto counted = _peep_world.depots.find(depot->index);
	const double credit = counted == _peep_world.depots.end() ? 0.0 : static_cast<double>(counted->second.credit) / DEPOT_CREDIT_FULL;
	const PeepStaffView shown = view.value_or(PeepStaffView{});
	IConsolePrint(CC_INFO, "depot {} at {},{} {} company {} town {}: {}, jobs {}, workers {} ({} local, {} not here yet, {} leaving in {} days), van drivers {}, held {}, vehicles {}, credit {:.3f}",
			depot->index, TileX(depot->xy), TileY(depot->xy), TYPE_NAMES[to_underlying(type)], GetTileOwner(depot->xy).base() + 1, depot->town == nullptr ? -1 : static_cast<int>(depot->town->index.base()),
			view.has_value() ? "counted" : "uncounted", shown.jobs, shown.workers, shown.locals, shown.starting, shown.leaving, shown.leave_days, shown.van_drivers, HeldText(depot->xy), shown.vehicles, credit);
	for (const PeepShiftFill &shift : shown.shifts) {
		IConsolePrint(CC_INFO, "  shift {:02}:{:02}: {} of {} duties filled today", shift.minute / 60, shift.minute % 60, shift.filled, shift.duties);
	}
}

/** Units of @p cargo waiting or aboard that the HQ of @p company made, read from every station and vehicle. */
static uint64_t HqCargoUnits(CompanyID company, CargoType cargo)
{
	if (!IsValidCargoType(cargo)) return 0;
	const auto from_hq = [&](const CargoPacket *cp) {
		const Source source = cp->GetSource();
		return source.type == SourceType::Headquarters && source.id == company.base() ? cp->Count() : 0;
	};
	uint64_t units = 0;
	for (const Station *st : Station::Iterate()) {
		const GoodsEntry &ge = st->goods[cargo];
		if (ge.data == nullptr) continue;
		for (StationCargoList::ConstIterator it = ge.data->cargo.Packets()->begin(); it != ge.data->cargo.Packets()->end(); it++) units += from_hq(*it);
	}
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->cargo_type != cargo) continue;
		for (const CargoPacket *cp : *v->cargo.Packets()) units += from_hq(cp);
	}
	return units;
}

/** Print one line for the HQ of @p c: its tile, town, jobs, staff, and the passengers and mail it made that are still on their way. */
static void PrintPeepHq(const Company *c)
{
	const std::optional<PeepStaffView> view = PeepHqWorkers(c->index);
	const PeepStaffView shown = view.value_or(PeepStaffView{});
	const TileIndex tile = c->location_of_HQ;
	const Town *town = tile == INVALID_TILE ? nullptr : Object::GetByTile(tile)->town;
	const uint64_t passengers = HqCargoUnits(c->index, PeepCargo());
	const uint64_t mail = HqCargoUnits(c->index, GetCargoTypeByLabel(CT_MAIL));
	IConsolePrint(CC_INFO, "hq company {} at {},{} town {}: {}, jobs {}, workers {} ({} local, {} not here yet, {} leaving in {} days), held {}, vehicles {}, made passengers {} mail {}",
			c->index.base() + 1, tile == INVALID_TILE ? -1 : static_cast<int>(TileX(tile)), tile == INVALID_TILE ? -1 : static_cast<int>(TileY(tile)),
			town == nullptr ? -1 : static_cast<int>(town->index.base()), tile == INVALID_TILE ? "none" : (view.has_value() ? "counted" : "uncounted"), shown.jobs, shown.workers,
			shown.locals, shown.starting, shown.leaving, shown.leave_days, HeldText(tile), shown.vehicles, passengers, mail);
}

/** Print the roster of the company site at @p tile: its opening, team, duties and shifts, then each seat's worker with its state, pinned duty and next duty. */
static void PrintPeepRoster(PeepRosterKey key)
{
	const TileIndex tile = key.tile;
	const PeepRoster *roster = PeepRosterAt(key);
	if (roster == nullptr) {
		IConsolePrint(CC_INFO, "roster at {},{}: none", TileX(tile), TileY(tile));
		return;
	}
	const ScaledTickCounter now = _scaled_tick_counter;
	IConsolePrint(CC_INFO, "roster at {},{}: opens {:02}:{:02}, team {}, {} duties a day, {} slots, now {} (day {} {:02}:{:02})", TileX(tile), TileY(tile), roster->open / 60, roster->open % 60,
			roster->team, roster->duties.size(), roster->seats.size(), now, now / PEEP_TICKS_PER_DAY, PeepClockMinute() / 60, PeepClockMinute() % 60);
	IConsolePrint(CC_INFO, "  current rota from roster day {}, phase {}", roster->live_from, roster->phase);
	for (const PeepRota &rota : roster->kept) {
		IConsolePrint(CC_INFO, "  kept rota from roster day {}: opens {:02}:{:02}, {} duties, {} slots, phase {}", rota.from, rota.open / 60, rota.open % 60, rota.duties.size(), rota.slots, rota.phase);
	}
	const std::vector<PeepShiftFill> shifts = PeepRosterShifts(*roster, now);
	for (const PeepShiftFill &shift : shifts) {
		IConsolePrint(CC_INFO, "  shift {:02}:{:02}: {} of {} duties filled today", shift.minute / 60, shift.minute % 60, shift.filled, shift.duties);
	}
	const PeepShiftNow shift_now = PeepRosterNow(*roster, now);
	IConsolePrint(CC_INFO, "  share now {:.3f}, {} of {} duties {}", PeepRosterShare(*roster, now) / 65536.0, shift_now.filled, shift_now.duties, shift_now.under_way ? "under way" : "of the last shift");
	for (size_t slot = 0; slot < roster->seats.size(); slot++) {
		const PeepSeat &seat = roster->seats[slot];
		if (seat.peep == PEEP_NONE) continue;
		const Peep &peep = _peep_world.peeps[seat.peep];
		const std::optional<PeepDutyTime> next = NextPeepDuty(seat.peep, now);
		const auto aboard = _peep_world.driver_aboard.find(seat.peep);
		const std::string at = peep.state == PeepState::AtWork && peep.place != INVALID_TILE ? fmt::format(" at {},{}", TileX(peep.place), TileY(peep.place)) : std::string{};
		const bool given_up = seat.duty_end != 0 && seat.duty_place == INVALID_TILE;
		const std::string held_place = given_up ? std::string{" given up"} : fmt::format(" at {},{}", TileX(seat.duty_place), TileY(seat.duty_place));
		IConsolePrint(CC_INFO, "  slot {} peep {}: state {}{} purpose {} wakes {}, holds {} to {}{}, came for {}, next duty {} to {}{}{}", slot, seat.peep, to_underlying(peep.state), at,
				to_underlying(peep.purpose), peep.next_event, seat.duty_start, seat.duty_end, seat.duty_end != 0 ? held_place : std::string{}, seat.came_start,
				next.has_value() ? next->start : 0, next.has_value() ? next->end : 0, PeepRestsAt(seat.peep, now) ? ", rests today" : "",
				aboard != _peep_world.driver_aboard.end() ? fmt::format(", aboard vehicle {}", aboard->second) : (key.staff == PeepStaff::Drivers ? fmt::format(", duty vehicle {}", seat.duty_vehicle == VehicleID::Invalid() ? -1 : static_cast<int>(seat.duty_vehicle.base())) : std::string{}));
	}
}

/** Print one line for station @p st: its tile, owner, town, the facilities counted, jobs and staff, loading speed and hangar credit in visits. */
static void PrintPeepStation(const Station *st)
{
	const std::optional<PeepStationStaffView> view = PeepStationStaff(st->index);
	const PeepStationStaffView shown = view.value_or(PeepStationStaffView{});
	const auto counted = _peep_world.stations.find(st->index);
	const double credit = counted == _peep_world.stations.end() ? 0.0 : static_cast<double>(counted->second.credit) / DEPOT_CREDIT_FULL;
	const TileIndex tile = counted == _peep_world.stations.end() ? st->xy : counted->second.tile;
	const uint posts = counted == _peep_world.stations.end() ? 0 : counted->second.posts;
	IConsolePrint(CC_INFO, "station {} at {},{} company {} town {}: {}, platforms {}, road stops {}, docks {}, airport posts {}, stands {}, posts {}, heads {} for {} passengers and {} t "
			"a day, aircraft {}, jobs {} (mechanics {}), workers {} ({} local, {} not here yet, {} leaving in {} days), held {}, speed {}%, share {:.3f}, credit {:.3f}",
			st->index, TileX(tile), TileY(tile), st->owner.base() + 1, st->town->index, view.has_value() ? "counted" : "uncounted", shown.platforms, shown.road_stops, shown.docks,
			shown.airport_posts, shown.stands, posts, shown.heads, shown.passengers, shown.tonnes, shown.staff.vehicles, shown.staff.jobs, shown.mechanics, shown.staff.workers, shown.staff.locals,
			shown.staff.starting, shown.staff.leaving, shown.staff.leave_days, HeldText(tile), shown.speed_percent, PeepStationStaffShare(st->index) / 65536.0, credit);
	for (const PeepShiftFill &shift : shown.staff.shifts) {
		IConsolePrint(CC_INFO, "  shift {:02}:{:02}: {} of {} duties filled today", shift.minute / 60, shift.minute % 60, shift.filled, shift.duties);
	}
}

/** The peep clock time of tick @p tick, as HH:MM. */
static std::string TickClock(ScaledTickCounter tick)
{
	const uint minute = static_cast<uint>((tick % PEEP_TICKS_PER_DAY) / PEEP_TICKS_PER_MINUTE);
	return fmt::format("{:02}:{:02}", minute / 60, minute % 60);
}

/** Print vehicle @p v's crew: its need, base, relief stop and drivers aboard, what its status bar shows, and today's duties with whose turn each is. */
static void PrintVehicleCrew(const Vehicle *v)
{
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end()) {
		IConsolePrint(CC_INFO, "crew vehicle {}: none, needs {}", v->index, PeepCrewNeed(v));
		return;
	}
	const PeepVehicleCrew &crew = it->second;
	const PeepCrewWait wait = GetPeepCrewWait(v);
	static constexpr std::string_view WAIT_NAMES[] = {"none", "due", "unknown", "unreachable"};
	static constexpr std::string_view DELAY_NAMES[] = {"next shift", "late", "on the way", "on foot", "walks in", "boarding", "van planned", "van out", "van late"};
	static constexpr std::string_view DOING_NAMES[] = {"at home", "out", "away", "stranded", "awaits van", "in van", "on foot", "on the way", "going home", "at work", "aboard"};
	std::string aboard;
	for (const uint32_t index : crew.aboard) aboard += fmt::format(" {}", index);
	uint seats = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap != 0 && IsValidCargoType(u->cargo_type) && IsCargoInClass(u->cargo_type, CargoClass::Passengers)) seats += u->cargo_cap / CargoSpec::Get(u->cargo_type)->UnitsPerBaseUnit();
	}
	const TileIndex depot = DriverDutyPlace(PeepSeat{PEEP_NONE, 0, 0, INVALID_TILE, v->index}, INVALID_TILE);
	const std::string depot_at = v->IsChainInDepot() && depot != INVALID_TILE ? fmt::format(" at {},{}", TileX(depot), TileY(depot)) : std::string{};
	static constexpr std::string_view TYPE_NAMES[] = {"train", "road", "ship", "aircraft"};
	const std::string_view type_name = to_underlying(v->type) < std::size(TYPE_NAMES) ? TYPE_NAMES[to_underlying(v->type)] : "other";
	std::string van;
	if (wait.state == PeepCrewWaitState::Due) van = fmt::format(", {}, {}, home {},{}", DELAY_NAMES[to_underlying(wait.delay)], DOING_NAMES[to_underlying(wait.doing)], TileX(wait.home), TileY(wait.home));
	if (wait.van != VehicleID::Invalid()) van += fmt::format(", van {}", wait.van);
	if (wait.pick_up != INVALID_TILE) van += fmt::format(" pick up {},{}{}", TileX(wait.pick_up), TileY(wait.pick_up), wait.pick_up_home ? " home" : "");
	IConsolePrint(CC_INFO, "crew vehicle {} ({}, {} seats): needs {}, aboard{}, base {},{}, relief {}, gap {} min, fresh {}, in depot {}{}, wait {} {} driver {}{}, parked {}, now {}", v->index, type_name, seats, crew.need,
			aboard.empty() ? " none" : aboard, crew.base == INVALID_TILE ? -1 : static_cast<int>(TileX(crew.base)), crew.base == INVALID_TILE ? -1 : static_cast<int>(TileY(crew.base)),
			crew.relief, crew.visit_gap / PEEP_TICKS_PER_MINUTE, crew.fresh ? 1 : 0, v->IsChainInDepot() ? 1 : 0, depot_at, WAIT_NAMES[to_underlying(wait.state)], wait.due != 0 ? TickClock(wait.due) : "-",
			wait.driver == PEEP_NONE ? -1 : static_cast<int64_t>(wait.driver), van, crew.parked, TickClock(_scaled_tick_counter));
	if (crew.base == INVALID_TILE) return;
	const PeepRosterKey key = DriversKey(crew.base);
	/* The roster day of its current or next duty, so a look before the day opens lists the coming day. */
	const std::optional<PeepVehicleDuty> next = NextPeepVehicleDuty(key, v->index, _scaled_tick_counter);
	const ScaledTickCounter day = next.has_value() ? std::max<ScaledTickCounter>(_scaled_tick_counter, next->time.start) : _scaled_tick_counter;
	for (const VehicleID vehicle : {v->index, VehicleID::Invalid()}) {
		for (const PeepVehicleDuty &duty : PeepVehicleDutiesOn(key, vehicle, day)) {
			IConsolePrint(CC_INFO, "  {} {} to {} at {},{}: peep {}", vehicle == VehicleID::Invalid() ? "standby" : "duty", TickClock(duty.time.start), TickClock(duty.time.end),
					TileX(duty.time.place), TileY(duty.time.place), duty.peep == PEEP_NONE ? -1 : static_cast<int64_t>(duty.peep));
		}
	}
	for (const PeepVehicleShift &shift : PeepVehicleShifts(v)) {
		const std::string_view doing = shift.driver == PEEP_NONE ? "nobody" : DOING_NAMES[to_underlying(PeepDriverDoingNow(shift.driver))];
		IConsolePrint(CC_INFO, "  shown {} to {}, in {} min: peep {} {}", TickClock(shift.start), TickClock(shift.end),
				(static_cast<int64_t>(shift.start) - static_cast<int64_t>(_scaled_tick_counter)) / static_cast<int64_t>(PEEP_TICKS_PER_MINUTE),
				shift.driver == PEEP_NONE ? -1 : static_cast<int64_t>(shift.driver), doing);
	}
}

/** Passengers riding @p v, in whole units. */
static uint PassengersAboard(const Vehicle *v)
{
	uint riders = 0;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || !IsValidCargoType(u->cargo_type) || !IsCargoInClass(u->cargo_type, CargoClass::Passengers)) continue;
		riders += u->cargo.StoredCount() / CargoSpec::Get(u->cargo_type)->UnitsPerBaseUnit();
	}
	return riders;
}

/** Print each driver out on an outing: its state, whether a ride home has it aboard or waiting, and whether it gets home too late for its next duty. */
static void PrintDriversOut()
{
	const ScaledTickCounter now = _scaled_tick_counter;
	uint out = 0;
	uint aboard = 0;
	uint waiting = 0;
	uint riding_out = 0;
	uint late = 0;
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (!peep.driver || peep.state == PeepState::Home || peep.purpose == PeepPurpose::Work || peep.purpose == PeepPurpose::Van) continue;
		const bool moving = peep.state == PeepState::Walking || peep.state == PeepState::Driven;
		if (moving && peep.target == peep.home) continue;
		out++;
		std::string ride = "-";
		if (peep.state == PeepState::Riding && peep.target != peep.home) {
			ride = "riding out";
			riding_out++;
		} else if (peep.state == PeepState::Riding) {
			const std::optional<uint64_t> home_in = PeepAboardHomeTicks(peep);
			ride = home_in.has_value() ? fmt::format("aboard, home in {} min", *home_in / PEEP_TICKS_PER_MINUTE) : std::string{"waiting"};
			(home_in.has_value() ? aboard : waiting)++;
		}
		const std::optional<PeepDutyTime> next = NextPeepDuty(index, now);
		const bool too_late = next.has_value() && PeepHomeTooLate(peep, *next);
		if (too_late) late++;
		IConsolePrint(CC_INFO, "out peep {}: state {} purpose {} {}, next duty {}{}", index, to_underlying(peep.state), to_underlying(peep.purpose), ride,
				next.has_value() ? TickClock(next->start) : std::string{"none"}, too_late ? ", late" : "");
	}
	IConsolePrint(CC_INFO, "drivers out {}, riding aboard {}, riding waiting {}, late {}, riding out {}", out, aboard, waiting, late, riding_out);
}

/**
 * Print each crewed vehicle outside its base depot with a driver aboard: its line, where it stands, whether its line's window holds now, the
 * passengers aboard and its held departure. Then a count, with those standing at a stop with nobody aboard, those waiting for a driver and the vans out.
 */
static void PrintCrewsAway()
{
	uint out = 0;
	uint waiting = 0;
	uint riders_waiting = 0;
	uint empty_at_stop = 0;
	uint crewed = 0;
	uint short_of_driver = 0;
	uint riders_at_stops = 0;
	for (const auto &[id, crew] : _peep_world.vehicle_crews) {
		const Vehicle *v = Vehicle::GetIfValid(id);
		if (v == nullptr || crew.base == INVALID_TILE) continue;
		crewed++;
		if (GetPeepCrewWait(v).state != PeepCrewWaitState::None) short_of_driver++;
		const TileIndex depot = DriverDutyPlace(PeepSeat{PEEP_NONE, 0, 0, INVALID_TILE, v->index}, INVALID_TILE);
		if (v->IsChainInDepot() && depot == crew.base) continue;
		const bool loading = v->current_order.IsType(OT_LOADING);
		if (loading) riders_at_stops += PassengersAboard(v);
		const std::string_view doors = !loading ? "-" : v->current_order.GetLoadType() == OrderLoadType::NoLoad ? "shut" : "open";
		if (crew.aboard.empty()) {
			if (!loading) continue;
			empty_at_stop++;
			const PeepCrewWait wait = GetPeepCrewWait(v);
			IConsolePrint(CC_INFO, "empty,veh {},stop {},riders {},doors {},wait {},due {}", id, v->last_station_visited, PassengersAboard(v), doors, static_cast<int>(wait.state), wait.due != 0 ? TickClock(wait.due) : "-");
			continue;
		}
		out++;
		const Line *line = LineOfVehicle(v);
		const LineVehicle *lv = line != nullptr ? line->FindVehicle(v->index) : nullptr;
		std::string where = "driving";
		if (v->IsChainInDepot()) {
			where = "depot";
		} else if (loading) {
			const bool terminus = line != nullptr && line->stops.size() >= 2 && std::ranges::any_of(std::array<uint8_t, 2>{0, 1}, [&](uint8_t t) {
				return t < line->Termini() && line->TerminusStation(t) == v->last_station_visited;
			});
			where = fmt::format("{} {}", terminus ? "terminus" : "stop", v->last_station_visited);
		} else if (v->current_order.IsType(OT_GOTO_DEPOT)) {
			where = "to depot";
		}
		const uint riders = PassengersAboard(v);
		if (loading) {
			waiting++;
			riders_waiting += riders;
		}
		const bool in_window = line == nullptr || LineRunsAtMinute(*line, LineMinuteOf(_state_ticks));
		const std::string held = lv != nullptr && lv->held.IsValid() ? fmt::format("{:02}:{:02}", LineMinuteOf(lv->held.tick) / 60, LineMinuteOf(lv->held.tick) % 60) : "-";
		const PeepSeat *seat = FindPeepSeat(crew.aboard.front());
		IConsolePrint(CC_INFO, "away,veh {},line {},at {},{},{},window {},riders {},doors {},held {},driver {} until {}", id, line != nullptr ? fmt::format("{}", line->index) : "-",
				TileX(v->tile), TileY(v->tile), where, in_window ? "in" : "out", riders, doors, held, crew.aboard.front(), seat != nullptr ? TickClock(seat->duty_end) : "-");
	}
	IConsolePrint(CC_INFO, "away,now {},out {},waiting {},riders waiting {},empty at stop {},crewed {},waiting for a driver {},vans out {},riders at stops {}", TickClock(_scaled_tick_counter), out,
			waiting, riders_waiting, empty_at_stop, crewed, short_of_driver, _peep_world.vans.size(), riders_at_stops);
}

/** The peep on the next duty of @p v, or with @p standby the next standby duty of its base, none when it has no crew or the duty nobody. */
static uint32_t NextDutyPeep(const Vehicle *v, bool standby)
{
	const auto it = _peep_world.vehicle_crews.find(v->index);
	if (it == _peep_world.vehicle_crews.end() || it->second.base == INVALID_TILE) return PEEP_NONE;
	const std::optional<PeepVehicleDuty> duty = NextPeepVehicleDuty({it->second.base, PeepStaff::Drivers}, standby ? VehicleID::Invalid() : v->index, _scaled_tick_counter);
	return duty.has_value() ? duty->peep : PEEP_NONE;
}

/** The peep a 'peeps_drivers late' or 'cut' names: a peep index, or 'veh <vehicle>' or 'standby <vehicle>' for its next duty's driver. */
static uint32_t DriverArg(std::span<std::string_view> args)
{
	if (args.size() == 2 && (args[0] == "veh" || args[0] == "standby")) {
		const std::optional<uint> id = ParseArg<uint>(args[1]);
		const Vehicle *v = id.has_value() ? Vehicle::GetIfValid(*id) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return PEEP_NONE;
		return NextDutyPeep(v, args[0] == "standby");
	}
	if (args.size() != 1) return PEEP_NONE;
	const std::optional<uint32_t> index = ParseArg<uint32_t>(args[0]);
	return index.has_value() && *index < _peep_world.peeps.size() ? *index : PEEP_NONE;
}

static bool ConPeepsDrivers(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Drivers of company vehicles (DESIGN.md Drivers and company vans). Usage: 'peeps_drivers veh <vehicle>' (its crew need, drivers aboard, base, relief stop, "
				"status bar wait, and today's duties and standby duties with whose turn each is) | 'roster <x> <y>' (the drivers' roster of the base on that tile, as 'peeps_depots roster') | "
				"'bases' (each base's team, drivers seated and whether nobody can reach it) | 'crews [<x> <y>]' ('veh' for each vehicle of the base on that tile, else every crewed vehicle) | "
				"'night' (each vehicle out of its base depot with a driver aboard: line, where it stands, window, riders, doors, held departure, and each one empty at a stop, then a count) | "
				"'out' (each driver out on an outing: state, aboard or waiting on a ride home, its next duty and whether it gets home too late for it) | "
				"'late <driver> <minutes>' (puts the driver's next event that many peep minutes later, so one on its way or about to leave comes in late) | "
				"'cut <driver>' (it can reach no duty, so it is let go at its next departure and never hired to drive) | 'cutsite <x> <y>' (nobody can be hired at the base on that tile "
				"and its drivers are cut) | 'uncut' (clears every cut and unreachable mark) | 'waive' (every vehicle leaves without its crew, for the set line checks, vehicle line-ups, road tests and shows, the money test and their shots, whose depots may have no homes in reach). A driver is a peep index, 'veh <vehicle>' for the driver of its next duty, or 'standby <vehicle>' for the next "
				"standby of its base. Cuts are not saved. Run it on every side.");
		return true;
	}
	if (argv.size() == 3 && argv[1] == "veh") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const Vehicle *v = id.has_value() ? Vehicle::GetIfValid(*id) : nullptr;
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		PrintVehicleCrew(v);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "roster") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		PrintPeepRoster(DriversKey(TileXY(*x, *y)));
		return true;
	}
	if (argv.size() == 2 && argv[1] == "bases") {
		for (const auto &[key, roster] : _peep_world.rosters) {
			if (key.staff != PeepStaff::Drivers) continue;
			size_t seated = 0;
			for (const PeepSeat &seat : roster.seats) seated += seat.peep != PEEP_NONE ? 1 : 0;
			IConsolePrint(CC_INFO, "base {},{}: team {}, {} seated, {} duties{}", TileX(key.tile), TileY(key.tile), roster.team, seated, roster.duties.size(),
					_peep_world.driver_unreachable.contains(key.tile) ? ", nobody can reach" : "");
		}
		return true;
	}
	if (argv.size() == 2 && argv[1] == "crews") {
		for (const auto &[id, crew] : _peep_world.vehicle_crews) {
			if (const Vehicle *v = Vehicle::GetIfValid(id); v != nullptr) PrintVehicleCrew(v);
		}
		return true;
	}
	if (argv.size() == 2 && argv[1] == "night") {
		PrintCrewsAway();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "out") {
		PrintDriversOut();
		return true;
	}
	if (argv.size() == 4 && argv[1] == "crews") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const TileIndex tile = TileXY(*x, *y);
		for (const auto &[id, crew] : _peep_world.vehicle_crews) {
			const Vehicle *v = Vehicle::GetIfValid(id);
			if (crew.base == tile && v != nullptr) PrintVehicleCrew(v);
		}
		return true;
	}
	if ((argv.size() == 4 || argv.size() == 5) && argv[1] == "late") {
		const uint32_t index = DriverArg(argv.subspan(2, argv.size() - 3));
		const std::optional<uint> minutes = ParseArg<uint>(argv.back());
		if (index == PEEP_NONE || !minutes.has_value()) {
			IConsolePrint(CC_INFO, "late: no such driver");
			return true;
		}
		const Peep &peep = _peep_world.peeps[index];
		if (IsPeepOffSchedule(peep.state) || peep.next_event <= _scaled_tick_counter) {
			IConsolePrint(CC_INFO, "late peep {}: not waiting on an event", index);
			return true;
		}
		const ScaledTickCounter at = peep.next_event + static_cast<ScaledTickCounter>(*minutes) * PEEP_TICKS_PER_MINUTE;
		UnlinkFromWheel(index);
		WakeAt(index, at);
		IConsolePrint(CC_INFO, "late peep {}: state {} wakes at {}", index, to_underlying(peep.state), TickClock(at));
		return true;
	}
	if ((argv.size() == 3 || argv.size() == 4) && argv[1] == "cut") {
		const uint32_t index = DriverArg(argv.subspan(2));
		if (index == PEEP_NONE) {
			IConsolePrint(CC_INFO, "cut: no such driver");
			return true;
		}
		_peep_world.driver_test_cut.insert(index);
		IConsolePrint(CC_INFO, "cut peep {}", index);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "cutsite") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const TileIndex tile = TileXY(*x, *y);
		_peep_world.driver_test_cut_sites.insert(tile);
		uint cut = 0;
		if (const PeepRoster *roster = PeepRosterAt(DriversKey(tile)); roster != nullptr) {
			for (const PeepSeat &seat : roster->seats) {
				if (seat.peep == PEEP_NONE) continue;
				_peep_world.driver_test_cut.insert(seat.peep);
				cut++;
			}
		}
		IConsolePrint(CC_INFO, "cutsite {},{}: {} drivers cut", *x, *y, cut);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "waive") {
		_peep_world.driver_test_waived = true;
		IConsolePrint(CC_INFO, "waive");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "uncut") {
		_peep_world.driver_test_cut.clear();
		_peep_world.driver_test_cut_sites.clear();
		/* The next link check hires at once rather than at midnight. */
		_peep_world.driver_unreachable.clear();
		MarkPeepCompanyJobs(PeepCompanyMark::Drivers);
		IConsolePrint(CC_INFO, "uncut");
		return true;
	}
	return false;
}

static bool ConPeepsTugs(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Pilot boats and tugs (docs/design/ports.md Build plan step 4). Usage: 'peeps_tugs' (each big ship's escort: station, pilot, boats, ticks held, "
				"alone or ready, then each boat: its ship, place and leg) | 'escorts <n> [<station> ...]' (each port, or each one named, runs that many escorts at once, whatever its staff, -1 for its staff's count again)");
		return true;
	}
	if (argv.size() >= 3 && argv[1] == "escorts") {
		const std::optional<int> count = ParseArg<int>(argv[2]);
		if (!count.has_value() || *count < -1) return false;
		std::vector<StationID> stations;
		for (const std::string_view arg : argv.subspan(3)) {
			const std::optional<uint16_t> station = ParseArg<uint16_t>(arg);
			if (!station.has_value()) return false;
			stations.push_back(StationID(*station));
		}
		if (stations.empty()) stations.push_back(StationID::Invalid());
		for (const StationID station : stations) {
			if (*count < 0) {
				_peep_world.port_escorts_test.erase(station);
			} else {
				_peep_world.port_escorts_test[station] = static_cast<uint>(*count);
			}
		}
		IConsolePrint(CC_INFO, "escorts {} at {} ports", *count, argv.size() - 3);
		return true;
	}
	if (argv.size() != 1) return false;
	auto id_of = [](VehicleID id) { return id == VehicleID::Invalid() ? -1 : static_cast<int64_t>(id.base()); };
	auto at = [](VehicleID id) {
		const Vehicle *v = Vehicle::GetIfValid(id);
		return v == nullptr ? std::string{"-"} : fmt::format("{}_{}", v->x_pos, v->y_pos);
	};
	for (const auto &[ship, escort] : _peep_world.escorts) {
		IConsolePrint(CC_INFO, "escort ship {} station {} pilot {} boats {} {} {} wait {} at {}{}{}", ship, escort.station, escort.pilot == PEEP_NONE ? -1 : static_cast<int64_t>(escort.pilot),
				id_of(escort.boats[0]), id_of(escort.boats[1]), id_of(escort.boats[2]), escort.wait, at(ship), escort.alone ? " alone" : "", escort.ready ? " ready" : "");
	}
	for (const auto &[id, boat] : _peep_world.port_boats) {
		IConsolePrint(CC_INFO, "boat {} ship {} place {} leg {} at {}{}", id, id_of(boat.ship), to_underlying(boat.place), to_underlying(boat.leg), at(id), boat.gone ? " gone" : "");
	}
	IConsolePrint(CC_INFO, "escorts {} boats {}", _peep_world.escorts.size(), _peep_world.port_boats.size());
	return true;
}

static bool ConPeepsStations(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Station, airport and dock jobs (DESIGN.md Company jobs, Stations). Usage: 'peeps_stations [company]' (each company station, numbered from 1, with "
				"the facilities counted, jobs, staff, loading speed and hangar credit in visits) | 'station <station>' (that one) | "
				"'facilities <station>' (its facilities counted from its tiles now, the posts they give once orders stop there, its airport's area, and the passengers and freight it handled today and on the last whole peep day with the heads they give) | "
				"'hangarvisit' (each aircraft standing in a hangar visits it again now, as on entering, and whether that serviced it) | "
				"'staff <station> <workers>' (lets its workers past that many go now, the highest peep indices first, until the next morning hires again) | "
				"'dwell <station>' (starts logging the stops vehicles leave there, in place of the station logged before; once logging, each stop since, its ticks from arrival, and the load amount and staff share as it left) | "
				"'cut <station>' (removes the platform tile its staff work at, keeping the rail, single player only) | "
				"'served <station>' (each order list with a goto order there: its first vehicle, vehicle count, the rows naming it and its row count) | "
				"'loadticks <station> <ticks>' (the wait a loading slice of that many ticks takes there now) | "
				"'loadamount <engine | all> <amount>' (sets that engine's load amount, or every engine's, single player only) | "
				"'win <station>' (opens its window and prints the staff line's screen centre) | "
				"'roster <station>' (its open hours, roster and shifts, then each seated worker's state, duty set out for, next duty and whether it rests today).");
		return true;
	}
	auto station_arg = [](std::string_view arg) -> Station * {
		const std::optional<uint> id = ParseArg<uint>(arg);
		return id.has_value() ? Station::GetIfValid(*id) : nullptr;
	};
	if (argv.size() <= 2 && (argv.size() == 1 || ParseArg<uint>(argv[1]).has_value())) {
		const std::optional<uint> company = argv.size() == 2 ? ParseArg<uint>(argv[1]) : std::nullopt;
		for (const Station *st : Station::Iterate()) {
			if (!Company::IsValidID(st->owner)) continue;
			if (company.has_value() && static_cast<uint>(st->owner.base()) + 1 != *company) continue;
			PrintPeepStation(st);
		}
		return true;
	}
	if (argv[1] == "station" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		if (st == nullptr) return false;
		PrintPeepStation(st);
		return true;
	}
	if (argv[1] == "facilities" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		if (st == nullptr) return false;
		const PeepStation counted = CountStationFacilities(st);
		const TileArea &airport = st->airport;
		IConsolePrint(CC_INFO, "facilities station {}: platforms {}, road stops {}, docks {}, airport posts {}, stands {}, posts {}, airport area {},{} {}x{}", st->index, counted.platforms,
				counted.road_stops, counted.docks, counted.airport_posts, counted.stands, counted.posts, TileX(airport.tile), TileY(airport.tile), airport.w, airport.h);
		if (const auto traffic = _peep_world.station_traffic.find(st->index); traffic != _peep_world.station_traffic.end()) {
			const auto &[today, last] = traffic->second;
			IConsolePrint(CC_INFO, "  handled today: air {} road {} other {} tenths of passengers, air {} other {} kg; last day: {} {} {}, {} {}, {} heads", today[0], today[1], today[2],
					today[3], today[4], last[0], last[1], last[2], last[3], last[4], TrafficHeads(counted, traffic->second));
		}
		return true;
	}
	if (argv[1] == "roster" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		const auto counted = st == nullptr ? _peep_world.stations.end() : _peep_world.stations.find(st->index);
		if (counted == _peep_world.stations.end()) return false;
		PrintPeepRoster(SiteKey(counted->second.tile));
		const auto hours = _peep_world.station_hours.find(st->index);
		if (hours != _peep_world.station_hours.end()) IConsolePrint(CC_INFO, "  hours: from {:02}:{:02} for {} minutes", hours->second.open / 60, hours->second.open % 60, hours->second.minutes);
		return true;
	}
	if (argv[1] == "hangarvisit" && argv.size() == 2) {
		for (const Vehicle *v : Vehicle::IterateTypeFrontOnly(VehicleType::Aircraft)) {
			if (!v->IsPrimaryVehicle() || !v->IsInDepot()) continue;
			OnPeepDepotVisit(v);
			const StationID id = GetStationIndex(v->tile);
			const auto counted = _peep_world.stations.find(id);
			const double credit = counted == _peep_world.stations.end() ? 0.0 : static_cast<double>(counted->second.credit) / DEPOT_CREDIT_FULL;
			IConsolePrint(CC_INFO, "hangarvisit station {} vehicle {}: {}, share {:.3f}, credit {:.3f}", id, v->index,
					_peep_world.depot_refusals.contains(v->index) ? "refused" : "serviced", PeepStationStaffShare(id) / 65536.0, credit);
		}
		return true;
	}
	if (argv[1] == "staff" && argv.size() == 4) {
		const Station *st = station_arg(argv[2]);
		const std::optional<uint> keep = ParseArg<uint>(argv[3]);
		const auto counted = st == nullptr ? _peep_world.stations.end() : _peep_world.stations.find(st->index);
		if (!keep.has_value() || counted == _peep_world.stations.end()) return false;
		const auto workplace = _peep_world.buildings.find(counted->second.tile);
		if (workplace == _peep_world.buildings.end()) return false;
		const std::vector<uint32_t> workers = ListMembers(workplace->second.first_worker, &Peep::next_worker);
		for (size_t i = *keep; i < workers.size(); i++) EndJob(workers[i]);
		PrintPeepStation(st);
		return true;
	}
	if (argv[1] == "dwell" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		if (st == nullptr) return false;
		if (WatchPeepStationDwells(st->index)) {
			IConsolePrint(CC_INFO, "dwell station {}: watching", st->index);
			return true;
		}
		for (const PeepStationDwell &dwell : PeepStationDwells()) {
			const Vehicle *v = Vehicle::GetIfValid(dwell.vehicle);
			IConsolePrint(CC_INFO, "dwell station {} vehicle {} type {} load amount {}: {} ticks, share {:.3f}", st->index, dwell.vehicle,
					v == nullptr ? -1 : static_cast<int>(v->type), dwell.load_amount, dwell.ticks, dwell.share / 65536.0);
		}
		return true;
	}
	if (argv[1] == "served" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		if (st == nullptr) return false;
		for (const OrderList *list : OrderList::Iterate()) {
			std::string rows;
			for (VehicleOrderID n = 0; n < list->GetNumOrders(); n++) {
				const Order *order = list->GetOrderAt(n);
				if (order->IsType(OT_GOTO_STATION) && order->GetDestination() == st->index) rows += fmt::format(" {}", n);
			}
			if (rows.empty()) continue;
			const Vehicle *first = list->GetFirstSharedVehicle();
			IConsolePrint(CC_INFO, "served {} by vehicle {}, {} vehicles, rows{} of {}", st->index, first->index, list->GetNumVehicles(), rows, list->GetNumOrders());
		}
		return true;
	}
	if (argv[1] == "cut" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		const auto counted = st == nullptr ? _peep_world.stations.end() : _peep_world.stations.find(st->index);
		if (_networking || counted == _peep_world.stations.end() || !HasStationTileRail(counted->second.tile)) return false;
		const TileIndex tile = counted->second.tile;
		AutoRestoreBackup cur_company(_current_company, st->owner);
		const CommandCost result = Command<Commands::RemoveFromRailStation>::Do(DoCommandFlag::Execute, tile, tile, true);
		IConsolePrint(CC_INFO, "cut station {} at {},{}: {}", st->index, TileX(tile), TileY(tile), result.Succeeded() ? "ok" : "failed");
		PrintPeepStation(st);
		return true;
	}
	if (argv[1] == "loadticks" && argv.size() == 4) {
		const Station *st = station_arg(argv[2]);
		const std::optional<uint> ticks = ParseArg<uint>(argv[3]);
		if (st == nullptr || !ticks.has_value()) return false;
		IConsolePrint(CC_INFO, "loadticks station {}: {} ticks take {} at share {:.3f}", st->index, *ticks, PeepStaffedLoadTicks(st, *ticks), PeepStationStaffShare(st->index) / 65536.0);
		return true;
	}
	if (argv[1] == "loadamount" && argv.size() == 4) {
		const bool all = argv[2] == "all";
		const std::optional<uint> engine = all ? std::nullopt : ParseArg<uint>(argv[2]);
		const std::optional<uint16_t> amount = ParseArg<uint16_t>(argv[3]);
		if (_networking || !amount.has_value() || *amount == 0 || *amount > UINT8_MAX) return false;
		if (!all && (!engine.has_value() || !Engine::IsValidID(EngineID(*engine)))) return false;
		for (Engine *e : Engine::Iterate()) {
			if (all || e->index == EngineID(*engine)) e->info.load_amount = static_cast<uint8_t>(*amount);
		}
		IConsolePrint(CC_INFO, "loadamount engine {}: {}", argv[2], *amount);
		return true;
	}
	if (argv[1] == "win" && argv.size() == 3) {
		const Station *st = station_arg(argv[2]);
		if (st == nullptr) return false;
		ShowStationViewWindow(st->index);
		const Window *w = FindWindowById(WindowClass::StationView, st->index);
		if (w == nullptr) return false;
		const NWidgetBase *line = w->GetWidget<NWidgetBase>(WID_SV_STAFF);
		IConsolePrint(CC_INFO, "station window {}: staff line centre {},{}", st->index, w->left + line->pos_x + line->current_x / 2, w->top + line->pos_y + line->current_y / 2);
		return true;
	}
	return false;
}

static bool ConPeepsDepots(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Depot and HQ jobs (DESIGN.md Company jobs). Usage: 'peeps_depots [company]' (each depot of that company, numbered from 1, or every depot, with its jobs, "
				"staff and service credit in visits) | "
				"'based <depot>' (the vehicles the next recount bases there, then those whose last depot it is) | "
				"'staff <depot> <workers>' (lets its workers past that many go now, the highest peep indices first, until the next morning hires again) | "
				"'refused' (each vehicle a depot refused a service, the day, and whether it still holds off looking for a depot) | "
				"'hq [company]' (each company's HQ with its jobs and staff, and the passengers and mail it made still waiting or aboard) | 'hq build <company> <x> <y>' (builds or relocates its HQ there) | 'hq win <company>' (opens its company window) | "
				"'hq remove <company>' (deletes the company as at bankruptcy, the one way an HQ comes down besides a move, not the local one) | "
				"'accept <x> <y> <w> <h> <radius>' (the passenger acceptance of that area as a station's catchment reads it, in eighths, and whether it is always accepted) | "
				"'sell <depot> <count>' (sends that many of the vehicles based there to a depot to be sold, as the vehicle window's Go to depot and sell does) | "
				"'win <depot>' (opens its window and prints the workers line's screen centre) | "
				"'marks' (what changed since the last link check that depot, HQ and station jobs are counted from, and the workplaces waiting to hire at the next) | "
				"'clear <x> <y> [size]' (the north tile of the nearest flat clear square of that size, 1 by default, within 8, where a test depot or HQ can go) | "
				"'workers <x> <y>' (each worker of the workplace on that tile: peep, home, state, purpose, peep minutes to its next event, first shift still due, night shift, commute, skipped days) | "
				"'roster <x> <y>' (the shift roster of the company site on that tile, a depot's or a station's workplace tile: its shifts, each one's share, and each seat's worker and duties).");
		return true;
	}
	if ((argv.size() == 4 || argv.size() == 5) && argv[1] == "clear") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		const uint size = argv.size() == 5 ? ParseArg<uint>(argv[4]).value_or(1) : 1;
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const TileIndex tile = FindFlatClearArea(TileXY(*x, *y), size, size, 8);
		if (tile == INVALID_TILE) {
			IConsolePrint(CC_INFO, "clear none near {},{}", *x, *y);
			return true;
		}
		IConsolePrint(CC_INFO, "clear {},{}", TileX(tile), TileY(tile));
		return true;
	}
	if (argv.size() == 4 && argv[1] == "roster") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		PrintPeepRoster(SiteKey(TileXY(*x, *y)));
		return true;
	}
	if (argv.size() == 4 && argv[1] == "workers") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const auto workplace = _peep_world.buildings.find(TileXY(*x, *y));
		if (workplace == _peep_world.buildings.end()) {
			IConsolePrint(CC_INFO, "workers none at {},{}", *x, *y);
			return true;
		}
		for (uint32_t index = workplace->second.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
			const Peep &peep = _peep_world.peeps[index];
			const bool housed = peep.home != INVALID_TILE;
			const int64_t wakes_in = static_cast<int64_t>(peep.next_event) - static_cast<int64_t>(_scaled_tick_counter);
			IConsolePrint(CC_INFO, "worker {} home {},{} state {} purpose {} wakes in {} min starting {} night {} commute {} skipped {} stranded {}", index,
					housed ? static_cast<int>(TileX(peep.home)) : -1, housed ? static_cast<int>(TileY(peep.home)) : -1, to_underlying(peep.state), to_underlying(peep.purpose),
					wakes_in / static_cast<int64_t>(PEEP_TICKS_PER_MINUTE), peep.starting, peep.night_shift, peep.commute, peep.skipped_days, peep.stranded_days);
		}
		return true;
	}
	if (argv.size() == 2 && argv[1] == "marks") {
		const PeepCompanyMarks marks = _peep_world.company_marks;
		IConsolePrint(CC_INFO, "marks depots {} hqs {} stations {}, {} to hire, tick {}", marks.Test(PeepCompanyMark::Depots), marks.Test(PeepCompanyMark::Hqs),
				marks.Test(PeepCompanyMark::Stations), _peep_world.company_hires.size(), _scaled_tick_counter % REACH_LINK_CHECK_TICKS);
		for (const TileIndex tile : _peep_world.company_hires) IConsolePrint(CC_INFO, "  hire at {},{}", TileX(tile), TileY(tile));
		return true;
	}
	if (argv.size() <= 2 && (argv.size() == 1 || ParseArg<uint>(argv[1]).has_value())) {
		const std::optional<uint> company = argv.size() == 2 ? ParseArg<uint>(argv[1]) : std::nullopt;
		for (const Depot *depot : Depot::Iterate()) {
			if (company.has_value() && static_cast<uint>(GetTileOwner(depot->xy).base()) + 1 != *company) continue;
			PrintPeepDepot(depot);
		}
		return true;
	}
	if (argv[1] == "based" && argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Depot::IsValidID(DepotID(*id))) return false;
		const DepotID depot(*id);
		PrintPeepDepot(Depot::Get(depot));
		for (const PeepVehicleBase &based : CountBasedVehicles()) {
			if (based.depot != depot) continue;
			IConsolePrint(CC_INFO, "  vehicle {} unit {} line {}", based.vehicle->index, based.vehicle->unitnumber,
					based.line == nullptr ? -1 : static_cast<int>(based.line->index.base()));
		}
		for (const auto &[vehicle, base] : _peep_world.depot_bases) {
			if (base == depot) IConsolePrint(CC_INFO, "  last depot of vehicle {}", vehicle);
		}
		return true;
	}
	if (argv[1] == "staff" && argv.size() == 4) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint> keep = ParseArg<uint>(argv[3]);
		if (!id.has_value() || !keep.has_value() || !Depot::IsValidID(DepotID(*id))) return false;
		const Depot *depot = Depot::Get(DepotID(*id));
		const auto workplace = _peep_world.buildings.find(depot->xy);
		if (workplace == _peep_world.buildings.end()) return false;
		const std::vector<uint32_t> workers = ListMembers(workplace->second.first_worker, &Peep::next_worker);
		for (size_t i = *keep; i < workers.size(); i++) EndJob(workers[i]);
		SetWindowDirty(WindowClass::VehicleDepot, depot->xy.base());
		PrintPeepDepot(depot);
		return true;
	}
	if (argv[1] == "refused" && argv.size() == 2) {
		for (const auto &[vehicle, refusal] : _peep_world.depot_refusals) {
			const Vehicle *v = Vehicle::Get(vehicle);
			IConsolePrint(CC_INFO, "refused vehicle {} unit {} on day {} ({} days ago), needed {}, due {}, holds seek {}", vehicle, v->unitnumber, refusal.date.base(),
					(EconTime::CurDate() - refusal.date).base(), refusal.needed ? 1 : 0, v->IsServiceDue() ? 1 : 0, PeepDepotHoldsSeek(v) ? 1 : 0);
		}
		return true;
	}
	if (argv[1] == "hq" && argv.size() <= 3) {
		const std::optional<CompanyID> only = argv.size() == 3 ? CompanyArgument(argv[2]) : std::nullopt;
		if (argv.size() == 3 && !only.has_value()) return false;
		for (const Company *c : Company::Iterate()) {
			if (!only.has_value() || c->index == *only) PrintPeepHq(c);
		}
		return true;
	}
	if (argv[1] == "hq" && argv.size() == 4 && argv[2] == "win") {
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		if (!company.has_value()) return false;
		ShowCompany(*company);
		return true;
	}
	if (argv[1] == "hq" && ((argv[2] == "build" && argv.size() == 6) || (argv[2] == "remove" && argv.size() == 4))) {
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		if (!company.has_value()) return false;
		const Company *c = Company::Get(*company);
		AutoRestoreBackup cur_company(_current_company, *company);
		CommandCost result;
		if (argv[2] == "build") {
			const std::optional<uint> x = ParseArg<uint>(argv[4]);
			const std::optional<uint> y = ParseArg<uint>(argv[5]);
			if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
			result = Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, TileXY(*x, *y), OBJECT_HQ, 0);
		} else {
			if (c->location_of_HQ == INVALID_TILE || *company == _local_company) return false;
			const TileIndex hq_tile = c->location_of_HQ;
			result = Command<Commands::CompanyControl>::Do(DoCommandFlag::Execute, CompanyCtrlAction::Delete, *company, CompanyRemoveReason::Manual, ClientID::Invalid, {});
			const auto workplace = _peep_world.buildings.find(hq_tile);
			const uint workers = workplace == _peep_world.buildings.end() ? 0 : workplace->second.workers;
			IConsolePrint(CC_INFO, "hq remove company {}: {}, HQ listed {}, workplace {}, {} workers at {},{}", company->base() + 1, result.Succeeded() ? "ok" : ErrorText(result),
					_peep_world.hqs.contains(*company) ? 1 : 0, workplace == _peep_world.buildings.end() ? "gone" : "left", workers, TileX(hq_tile), TileY(hq_tile));
			return true;
		}
		IConsolePrint(CC_INFO, "hq {} company {}: {}", argv[2], c->index.base() + 1, result.Succeeded() ? "ok" : ErrorText(result));
		PrintPeepHq(c);
		return true;
	}
	if (argv[1] == "accept" && argv.size() == 7) {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		const std::optional<uint> w = ParseArg<uint>(argv[4]);
		const std::optional<uint> h = ParseArg<uint>(argv[5]);
		const std::optional<uint> radius = ParseArg<uint>(argv[6]);
		if (!x.has_value() || !y.has_value() || !w.has_value() || !h.has_value() || !radius.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const CargoType workers = PeepCargo();
		if (!IsValidCargoType(workers)) return false;
		const auto [acceptance, always] = GetAcceptanceAroundTiles(TileXY(*x, *y), *w, *h, *radius);
		IConsolePrint(CC_INFO, "accept {},{} {}x{} radius {}: passengers {}/8, always {}", *x, *y, *w, *h, *radius, acceptance[workers], always.Test(workers) ? 1 : 0);
		return true;
	}
	if (argv[1] == "sell" && argv.size() == 4) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint> count = ParseArg<uint>(argv[3]);
		if (!id.has_value() || !count.has_value() || !Depot::IsValidID(DepotID(*id))) return false;
		const DepotID depot(*id);
		uint sent = 0;
		for (const PeepVehicleBase &based : CountBasedVehicles()) {
			if (sent == *count) break;
			if (based.depot != depot) continue;
			const ActAs acting(based.vehicle->owner);
			const CommandCost result = Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, based.vehicle->index, DepotCommandFlag::Sell, {});
			IConsolePrint(CC_INFO, "  sell vehicle {}: {}", based.vehicle->index, result.Succeeded() ? "sent" : ErrorText(result));
			if (result.Succeeded()) sent++;
		}
		return true;
	}
	if (argv[1] == "win" && argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Depot::IsValidID(DepotID(*id))) return false;
		const Depot *depot = Depot::Get(DepotID(*id));
		ShowDepotWindow(depot->xy, GetDepotVehicleType(depot->xy));
		const Window *w = FindWindowById(WindowClass::VehicleDepot, depot->xy.base());
		if (w == nullptr) return false;
		const NWidgetBase *line = w->GetWidget<NWidgetBase>(WID_D_WORKERS);
		IConsolePrint(CC_INFO, "depot window {}: workers line centre {},{}", depot->index, w->left + line->pos_x + line->current_x / 2, w->top + line->pos_y + line->current_y / 2);
		return true;
	}
	return false;
}

/** Found a company with nothing built and play it, so a test can watch what a company without ratings hears. */
static bool ConPeepsNewCompany(std::span<std::string_view> argv)
{
	if (argv.empty() || argv.size() > 2) {
		IConsolePrint(CC_HELP, "Found a company with nothing built and play it, named as given. Usage: 'peeps_newcompany [name]'.");
		return true;
	}
	const Company *company = DoStartupNewCompany(DSNC_NONE);
	if (company == nullptr) {
		IConsolePrint(CC_ERROR, "newcompany: no room for a company");
		return true;
	}
	SetLocalCompany(company->index);
	if (argv.size() == 2) Command<Commands::RenameCompany>::Do({DoCommandFlag::Execute}, std::string{argv[1]});
	IConsolePrint(CC_INFO, "newcompany,company {}", company->index.base() + 1);
	return true;
}

/** Rename a company, so a window test can show a long name on any company's row. */
static bool ConPeepsRename(std::span<std::string_view> argv)
{
	if (argv.size() != 3) {
		IConsolePrint(CC_HELP, "Rename a company, counted from 1. Usage: 'peeps_rename <company> <name>'.");
		return true;
	}
	const std::optional<uint> number = ParseArg<uint>(argv[1]);
	if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
	AutoRestoreBackup cur_company(_current_company, CompanyID(*number - 1));
	return Command<Commands::RenameCompany>::Do({DoCommandFlag::Execute}, std::string{argv[2]}).Succeeded();
}

/** Farthest a station name test looks for a house, past the built-up reach. */
static constexpr uint STNAMES_HOUSE_SEARCH = 12;

/** Distance from @p tile to the nearest house within #STNAMES_HOUSE_SEARCH, else that limit plus one. */
static uint NearestHouseDistance(TileIndex tile)
{
	for (TileIndex around : SpiralTileSequence(tile, STNAMES_HOUSE_SEARCH * 2 + 1)) {
		if (IsTileType(around, TileType::House)) return DistanceMax(tile, around);
	}
	return STNAMES_HOUSE_SEARCH + 1;
}

/** Rename every station the player never renamed by the station name generator, as if founded in index order, and print why each got its name. */
static bool ConPeepsStNames(std::span<std::string_view> argv)
{
	if (argv.empty() || argv.size() > 2) {
		IConsolePrint(CC_HELP, "Name every station that has no player name afresh by the name generator, in index order, and print each one's kind, rule, the landmark that picked it, the nearest house and the name. "
				"With 'list', print each station's name and sign as they stand, renaming none. Usage: 'peeps_stnames [town]', 'peeps_stnames list'.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "list") {
		for (const Station *st : Station::Iterate()) {
			const StationSignWord word = st->GetSignWord();
			const std::string sign = word.normal != STR_NULL ? GetString(word.small, word.param) : std::string{"-"};
			IConsolePrint(CC_INFO, "station,{},town {},{},sign {}", st->index, st->town->index, GetString(STR_STATION_NAME, st->index), sign);
		}
		return true;
	}
	std::optional<TownID> only;
	if (argv.size() == 2) {
		const std::optional<uint> id = ParseArg<uint>(argv[1]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		only = Town::Get(*id)->index;
	}
	std::vector<Station *> stations;
	for (Station *st : Station::Iterate()) {
		if (!st->name.empty() || st->industry != nullptr) continue;
		if (only.has_value() && st->town->index != *only) continue;
		st->string_id = STR_SV_STNAME_FALLBACK;
		st->indtype = IT_INVALID;
		st->extra_name_index = UINT16_MAX;
		stations.push_back(st);
	}
	std::map<std::string, uint> counts;
	for (Station *st : stations) {
		const StationNameNote note = RegenerateStationName(st);
		const std::string at = note.tile != INVALID_TILE ? fmt::format("{}x{},distance {}", TileX(note.tile), TileY(note.tile), DistanceMax(st->xy, note.tile)) : std::string{"-,-"};
		const StationSignWord word = st->GetSignWord();
		const std::string sign = word.normal != STR_NULL ? GetString(word.small, word.param) : std::string{"-"};
		IConsolePrint(CC_INFO, "stname,{},{},town {},{},{},{},house {},{},sign {}", st->index, note.kind, st->town->index, note.rule, note.what.empty() ? "-" : note.what, at,
				NearestHouseDistance(st->xy), GetString(STR_STATION_NAME, st->index), sign);
		counts[fmt::format("{} {}", note.kind, note.rule)]++;
	}
	IConsolePrint(CC_INFO, "stnames,renamed {}", stations.size());
	for (const auto &[key, count] : counts) IConsolePrint(CC_INFO, "stnames,{},{}", key, count);
	return true;
}
/** A short name for the outcome of naming a station by a word, for the test console. */
static std::string StationWordOutcome(const CommandCost &ret)
{
	if (ret.Succeeded()) return "ok";
	if (ret.GetErrorMessage() == STR_ERROR_STATION_WORD_DOES_NOT_FIT) return "unfit";
	if (ret.GetErrorMessage() == STR_ERROR_STATION_WORD_TAKEN) return "taken";
	return fmt::format("refused {}", ret.GetErrorMessage().base());
}

/** Name @p station by @p idea through the rename box's command, acting as @p company. */
static CommandCost SetTestStationWord(CompanyID company, StationID station, const StationWordIdea &idea, DoCommandFlags flags)
{
	const ActAs acting(company);
	return Command<Commands::SetStationWord>::Do(flags, station, idea.word, idea.district, idea.neighbour);
}

/** Print the words that fit @p st, numbered as 'peeps_stwords apply' takes them. */
static void PrintStationWords(const Station *st, const std::vector<StationWordIdea> &ideas)
{
	for (size_t index = 0; index < ideas.size(); index++) {
		const StationWordIdea &idea = ideas[index];
		IConsolePrint(CC_INFO, "stword,{},{},{},{},{},{}", st->index, index, GetStationWordIdeaLabel(st, idea), idea.current ? "current" : "-",
				idea.free ? "free" : "taken", GetStationWordIdeaName(st, idea));
	}
}

/** Words a station is tried with in 'peeps_stwords check' when they do not fit it: the first of them that is not in its list. */
static constexpr StringID STWORDS_UNFIT_TRIES[] = {STR_SV_STNAME_PLAZA, STR_SV_STNAME_DEPOT, STR_SV_STNAME_HARBOUR, STR_SV_STNAME_AIRFIELD, STR_SV_STNAME_GOODS};

/** Name every company station by its first free word through the rename box's command, after trying it with words it must refuse, and count what held. */
static void CheckStationWords()
{
	std::map<std::string, uint> counts;
	std::vector<StationID> stations;
	for (const Station *st : Station::Iterate()) {
		if (Company::IsValidID(st->owner)) stations.push_back(st->index);
	}
	for (const StationID id : stations) {
		const Station *st = Station::Get(id);
		const std::vector<StationWordIdea> ideas = ListStationWordIdeas(st);
		PrintStationWords(st, ideas);
		counts["stations"]++;
		counts["words listed"] += static_cast<uint>(ideas.size());
		auto try_refused = [&](std::string_view what, CompanyID company, const StationWordIdea &idea, std::string_view want) {
			const std::string outcome = StationWordOutcome(SetTestStationWord(company, id, idea, {}));
			counts[fmt::format("{} tried", what)]++;
			if (outcome.starts_with(want)) {
				counts[fmt::format("{} refused", what)]++;
			} else {
				IConsolePrint(CC_ERROR, "stword check,{},{} gave {}", id, what, outcome);
			}
		};
		const auto taken = std::ranges::find_if(ideas, [](const StationWordIdea &idea) { return !idea.free; });
		if (taken != ideas.end()) try_refused("taken", st->owner, *taken, "taken");
		for (const StringID word : STWORDS_UNFIT_TRIES) {
			const StationWordIdea unfit{.word = word};
			if (std::ranges::any_of(ideas, [&](const StationWordIdea &idea) { return idea.SameWord(unfit); })) continue;
			try_refused("unfit", st->owner, unfit, "unfit");
			break;
		}
		const auto pick = std::ranges::find_if(ideas, [](const StationWordIdea &idea) { return idea.free && !idea.current; });
		if (pick == ideas.end()) {
			counts["no free word"]++;
			continue;
		}
		for (const Company *other : Company::Iterate()) {
			if (other->index == st->owner) continue;
			try_refused("other company", other->index, *pick, "refused");
			break;
		}
		const std::string expected = GetStationWordIdeaName(st, *pick);
		const std::string outcome = StationWordOutcome(SetTestStationWord(st->owner, id, *pick, DoCommandFlag::Execute));
		const std::string name = GetString(STR_STATION_NAME, id);
		const StationSignWord sign = st->GetSignWord();
		const std::string sign_text = sign.normal != STR_NULL ? GetString(sign.small, sign.param) : std::string{"-"};
		IConsolePrint(CC_INFO, "stword apply,{},{},{},{},sign {}", id, GetStationWordIdeaLabel(st, *pick), outcome, name, sign_text);
		if (outcome != "ok") {
			counts["apply failed"]++;
			continue;
		}
		counts["applied"]++;
		if (name == expected) counts["name as listed"]++;
		const std::vector<StationWordIdea> after = ListStationWordIdeas(st);
		if (std::ranges::any_of(after, [&](const StationWordIdea &idea) { return idea.current && idea.SameWord(*pick); })) counts["current after"]++;
		const bool stop_only = st->facilities.Any({StationFacility::BusStop, StationFacility::TruckStop}) &&
				!st->facilities.Any({StationFacility::Train, StationFacility::Airport, StationFacility::Dock});
		if (!stop_only) continue;
		if (sign.normal == STR_NULL) {
			counts["stop sign full name"]++;
		} else if (sign_text == GetStationWordIdeaLabel(st, *pick)) {
			counts["stop sign word"]++;
		} else {
			counts["stop sign wrong"]++;
		}
	}

	std::map<std::tuple<TownID, uint32_t, uint8_t, TownID>, std::vector<StationID>> holders;
	for (const Station *st : Station::Iterate()) {
		if (!st->name.empty() || st->indtype != IT_INVALID || st->extra_name_index != UINT16_MAX || st->string_id == STR_SV_STNAME_FALLBACK) continue;
		const uint8_t district = st->string_id == STR_SV_STNAME_DISTRICT ? st->name_district : 0;
		const TownID neighbour = st->string_id == STR_SV_STNAME_ROAD ? st->name_neighbour : TownID::Invalid();
		holders[{st->town->index, st->string_id.base(), district, neighbour}].push_back(st->index);
	}
	counts.try_emplace("repeated words", 0);
	for (const auto &[key, held_by] : holders) {
		if (held_by.size() < 2) continue;
		counts["repeated words"]++;
		IConsolePrint(CC_ERROR, "stword repeat,town {},{} stations,{}", std::get<0>(key), held_by.size(), GetString(STR_STATION_NAME, held_by.front()));
	}
	for (const auto &[key, count] : counts) IConsolePrint(CC_INFO, "stwords,{},{}", key, count);
}

/** List the words that fit a station as its rename box offers them, or name it by one through the box's command. */
static bool ConPeepsStWords(std::span<std::string_view> argv)
{
	if (argv.empty() || argv.size() > 6) {
		IConsolePrint(CC_HELP, "List the words that fit each station or one, numbered, with whether each is current and free in its town and the full name it gives. "
				"'apply' names a station by word <index> of station <from> (default itself) acting as <company> (from 1, default its owner), 'post' sends it over the network as the local company or <company>, 'gui' opens the station's rename box with its ideas list open. "
				"'check' tries every company station with a taken word, a word that does not fit and another company, then names it by its first free word and counts what held. "
				"Usage: 'peeps_stwords [station]', 'peeps_stwords apply <station> <index> [company] [from]', 'peeps_stwords post <station> <index> [company]', 'peeps_stwords gui <station>', 'peeps_stwords check'.");
		return true;
	}
	const bool local_change = argv.size() > 1 && (argv[1] == "apply" || argv[1] == "check");
	if (local_change && _networking) {
		IConsolePrint(CC_ERROR, "'apply' and 'check' change one side only, so they are single player. 'post' works in a network game.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "check") {
		CheckStationWords();
		return true;
	}
	if (argv.size() <= 2) {
		std::optional<StationID> only;
		if (argv.size() == 2) {
			const std::optional<uint> id = ParseArg<uint>(argv[1]);
			if (!id.has_value() || !Station::IsValidID(*id)) return false;
			only = StationID(*id);
		}
		for (const Station *st : Station::Iterate()) {
			if (only.has_value() && st->index != *only) continue;
			PrintStationWords(st, ListStationWordIdeas(st));
		}
		return true;
	}
	if (argv.size() == 3 && argv[1] == "gui") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Station::IsValidID(*id)) return false;
		ShowStationViewWindow(StationID(*id));
		Window *view = FindWindowById(WindowClass::StationView, *id);
		if (view == nullptr) return false;
		view->OnClick({}, WID_SV_RENAME, 1);
		Window *rename = FindWindowByClass(WindowClass::QueryString);
		if (rename == nullptr) return false;
		rename->OnClick({}, WID_QS_IDEAS, 1);
		return true;
	}
	if (argv[1] != "apply" && argv[1] != "post") return false;
	const std::optional<uint> station = ParseArg<uint>(argv[2]);
	const std::optional<uint> index = argv.size() > 3 ? ParseArg<uint>(argv[3]) : std::nullopt;
	if (!station.has_value() || !Station::IsValidID(*station) || !index.has_value()) return false;
	const Station *st = Station::Get(*station);
	const Station *from = st;
	if (argv.size() > 5) {
		const std::optional<uint> from_id = ParseArg<uint>(argv[5]);
		if (!from_id.has_value() || !Station::IsValidID(*from_id)) return false;
		from = Station::Get(*from_id);
	}
	const std::vector<StationWordIdea> ideas = ListStationWordIdeas(from);
	if (*index >= ideas.size()) return false;
	const StationWordIdea &idea = ideas[*index];
	CompanyID company = argv[1] == "post" ? _local_company : st->owner;
	if (argv.size() > 4) {
		const std::optional<uint> number = ParseArg<uint>(argv[4]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
		company = CompanyID(*number - 1);
	}
	if (argv[1] == "post") {
		/* A server may send a command as any company, which lets an rcon line test the network path on an AI's station. */
		const ActAs acting(company);
		Command<Commands::SetStationWord>::Post(STR_ERROR_CAN_T_RENAME_STATION, st->index, idea.word, idea.district, idea.neighbour);
		IConsolePrint(CC_INFO, "stword post,{},{}", st->index, GetStationWordIdeaLabel(from, idea));
		return true;
	}
	const std::string outcome = StationWordOutcome(SetTestStationWord(company, st->index, idea, DoCommandFlag::Execute));
	IConsolePrint(CC_INFO, "stword apply,{},{},{},{}", st->index, GetStationWordIdeaLabel(from, idea), outcome, GetString(STR_STATION_NAME, st->index));
	return true;
}

/** What stands on the label tile of @p district of @p t: the zone it names, or the satellite it names while it grows apart. */
static std::string DistrictLabelSite(const Town *t, const TownDistrict &district)
{
	if (district.source == TownDistrictSource::Satellite) {
		const bool growing = std::ranges::any_of(t->satellites, [&](const TownSatellite &satellite) { return satellite.xy == district.label; });
		return growing ? "satellite" : "former satellite";
	}
	const TownZone *zone = TownZoneOn(district.label);
	if (zone == nullptr) return "no zone";
	if (zone->town != t->index) return "another town's zone";
	return fmt::format("zone {}", TownZoneKindName(zone->kind));
}

/** Whether a drive-through stop fits @p tile: a straight town-owned road, where a stop on a town street stands. */
static bool IsTestStopRoad(TileIndex tile)
{
	if (!IsNormalRoadTile(tile) || !IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN)) return false;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	return bits == ROAD_X || bits == ROAD_Y;
}

/** Most stops the stop test founds for one target, since each landmark the town has not used yet names one before the target can. */
static constexpr uint DISTRICT_TEST_STOPS = 4;

/**
 * Founds drive-through bus stops for the test company on @p tiles, each at least 3 tiles from the last, until one takes rule @p want or
 * #DISTRICT_TEST_STOPS stand. Prints the name each was founded with beside the one it takes when named again once built, which must match.
 */
static void FoundTestStop(const Town *t, std::string_view why, std::string_view want, std::span<const TileIndex> tiles)
{
	std::vector<TileIndex> founded_at;
	for (const TileIndex tile : tiles) {
		if (founded_at.size() >= DISTRICT_TEST_STOPS) break;
		if (std::ranges::any_of(founded_at, [&](TileIndex other) { return DistanceManhattan(tile, other) < 3; })) continue;
		const Axis axis = GetRoadBits(tile, RoadTramType::Road) == ROAD_X ? Axis::X : Axis::Y;
		const CommandCost ret = Command<Commands::BuildRoadStop>::Do({DoCommandFlag::Execute}, tile, 1, 1, RoadStopType::Bus, true, AxisToDiagDir(axis),
				GetRoadTypeRoad(tile), ROADSTOP_CLASS_DFLT, 0, NEW_STATION, false, INVALID_TILE);
		if (ret.Failed()) continue;
		founded_at.push_back(tile);
		Station *st = Station::GetByTile(tile);
		const std::string founded = GetString(STR_STATION_NAME, st->index);
		const StationNameNote note = RegenerateStationName(st);
		const std::string again = GetString(STR_STATION_NAME, st->index);
		const StationSignWord word = st->GetSignWord();
		const std::string sign = word.normal != STR_NULL ? GetString(word.small, word.param) : std::string{"-"};
		IConsolePrint(CC_INFO, "stop,{},town {},{},{}x{},{},{},sign {},{}", st->index, t->index, why, TileX(tile), TileY(tile), note.rule, founded, sign,
				founded == again ? "same" : fmt::format("DIFFER {}", again));
		if (note.rule == want) return;
	}
	if (founded_at.empty()) IConsolePrint(CC_INFO, "stop,-,town {},{},no road took a stop", t->index, why);
}

/** Found stops in each district of @p t, on each main road out of it and on its ring, to show the names stops take there. */
static void FoundTestStops(const Town *t)
{
	const ActAs acting(TestCompany());
	Company::Get(_current_company)->money = 1'000'000'000;
	for (size_t index = 0; index < t->districts.size(); index++) {
		const TownDistrict &district = t->districts[index];
		std::vector<TileIndex> tiles;
		for (const TileIndex tile : SpiralTileSequence(district.label, std::max(district.reach.w, district.reach.h) * 2 + 1)) {
			if (district.reach.Contains(tile) && IsTestStopRoad(tile)) tiles.push_back(tile);
		}
		FoundTestStop(t, fmt::format("district {}", index), "district", tiles);
	}
	const RoadType main = GetTownMainRoadType();
	for (const Town *neighbour : MainRoadNeighbours(t)) {
		std::vector<TileIndex> tiles;
		for (const TileIndex tile : SpiralTileSequence(t->xy, 41)) {
			const uint distance = DistanceMax(tile, t->xy);
			if (distance < 8 || distance > 20 || !IsTestStopRoad(tile) || GetRoadTypeRoad(tile) != main) continue;
			const std::vector<TownID> leads = StopRoadNeighbours(t, TileArea(tile, 1, 1));
			if (std::ranges::find(leads, neighbour->index) != leads.end()) tiles.push_back(tile);
		}
		FoundTestStop(t, fmt::format("road to {} {}", neighbour->index, GetString(STR_TOWN_NAME, neighbour->index)), "road", tiles);
	}
	if (!t->larger_town) return;
	std::vector<TileIndex> tiles;
	for (const TileIndex tile : SpiralTileSequence(t->xy, 81)) {
		if (IsTestStopRoad(tile) && GetRoadTypeRoad(tile) == main && IsStopOnRing(t, TileArea(tile, 1, 1))) tiles.push_back(tile);
	}
	FoundTestStop(t, "ring", "ring", tiles);
}

/** List each town's districts, or found test stops in a town's districts. */
static bool ConPeepsDistricts(std::span<std::string_view> argv)
{
	const bool stops = argv.size() == 3 && argv[1] == "stops";
	if (stops) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) {
			IConsolePrint(CC_ERROR, "No such town.");
			return true;
		}
		FoundTestStops(Town::Get(*id));
		return true;
	}
	if (argv.empty() || argv.size() > 2) {
		IConsolePrint(CC_HELP, "Print one line per district: town, index, name, label tile, source, residents level of a zone district, its reach, what stands on its label and its "
				"distance from the centre. With 'stops', found drive-through bus stops for the test company in each district of a town, "
				"on each main road out to a neighbour and on a city's ring, up to 4 each until one takes the word of its place, and print the name each was founded with, its sign "
				"and whether it takes the same name once built. Usage: 'peeps_districts [town]', 'peeps_districts stops <town>'.");
		return true;
	}
	std::optional<TownID> only;
	if (argv.size() == 2) {
		const std::optional<uint> id = ParseArg<uint>(argv.back());
		if (!id.has_value() || !Town::IsValidID(*id)) {
			IConsolePrint(CC_ERROR, "No such town.");
			return true;
		}
		only = Town::Get(*id)->index;
	}
	uint total = 0;
	for (Town *t : Town::Iterate()) {
		if (only.has_value() && t->index != *only) continue;
		for (size_t index = 0; index < t->districts.size(); index++) {
			const TownDistrict &district = t->districts[index];
			const TileArea &reach = district.reach;
			IConsolePrint(CC_INFO, "district,{},{},{},{}x{},{},level {},reach {}x{}+{}x{},{},distance {}", t->index, index, GetString(DistrictNameString(district.name)),
					TileX(district.label), TileY(district.label), TownDistrictSourceName(district.source), district.level, TileX(reach.tile), TileY(reach.tile), reach.w, reach.h,
					DistrictLabelSite(t, district), IntSqrt(DistanceSquare(district.label, t->xy)));
		}
		total += static_cast<uint>(t->districts.size());
	}
	IConsolePrint(CC_INFO, "districts,total {}", total);
	return true;
}

/** Farthest from a town's centre the dock test looks for a slope a dock fits on. */
static constexpr uint STNAMES_DOCK_SEARCH = 24;

/** Build a dock for the test company on the slope nearest each town's centre, and print the name it was founded with beside the one it takes again once built. */
static bool ConPeepsDock(std::span<std::string_view> argv)
{
	if (argv.empty() || argv.size() > 2) {
		IConsolePrint(CC_HELP, "Build a dock on the slope nearest each town's centre, or one town's, and print the name it was founded with and the name it takes when named again, which must match. Usage: 'peeps_dock [town]'.");
		return true;
	}
	std::optional<TownID> only;
	if (argv.size() == 2) {
		const std::optional<uint> id = ParseArg<uint>(argv[1]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		only = Town::Get(*id)->index;
	}
	const ActAs acting(TestCompany());
	Company::Get(_current_company)->money = 1'000'000'000;
	uint built = 0;
	uint differ = 0;
	for (const Town *t : Town::Iterate()) {
		if (only.has_value() && t->index != *only) continue;
		for (TileIndex tile : SpiralTileSequence(t->xy, STNAMES_DOCK_SEARCH * 2 + 1)) {
			if (GetInclinedSlopeDirection(GetTileSlope(tile)) == DiagDirection::Invalid) continue;
			if (Command<Commands::BuildDock>::Do({}, tile, NEW_STATION, true, INVALID_TILE).Failed()) continue;
			if (Command<Commands::BuildDock>::Do({DoCommandFlag::Execute}, tile, NEW_STATION, true, INVALID_TILE).Failed()) break;
			Station *st = Station::GetByTile(tile);
			const std::string founded = GetString(STR_STATION_NAME, st->index);
			const StationNameNote note = RegenerateStationName(st);
			const std::string again = GetString(STR_STATION_NAME, st->index);
			built++;
			if (founded != again) differ++;
			IConsolePrint(CC_INFO, "dock,{},town {},{}x{},{},{},{},{},{}", st->index, t->index, TileX(tile), TileY(tile), note.rule, note.what.empty() ? "-" : note.what,
					founded, again, founded == again ? "same" : "DIFFER");
			break;
		}
	}
	IConsolePrint(CC_INFO, "docks,{} built,{} named differently once built", built, differ);
	return true;
}

/* Needs loop. */

/** Run @p set on the town argv[1] names, or on every town for "all". */
template <typename F>
static bool ForTownArgument(std::string_view argument, F set)
{
	if (argument == "all") {
		for (Town *town : Town::Iterate()) set(town);
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argument);
	if (!id.has_value() || !Town::IsValidID(*id)) return false;
	set(Town::Get(*id));
	return true;
}

static bool ConPeepsNeeds(std::span<std::string_view> argv)
{
	if (argv.size() != 3 && !(argv.size() == 4 && argv[3] == "shops")) {
		IConsolePrint(CC_HELP, "Set a town's needs met share by filling its work rides, each company keeping its part of those met, or with 'shops' its Shops share by filling its shopping trips. "
				"Usage: 'peeps_needs <town | all> <permille> [shops]'.");
		return true;
	}
	const std::optional<uint> permille = ParseArg<uint>(argv[2]);
	if (!permille.has_value() || *permille > 1000) return false;
	const uint kind = to_underlying(argv.size() == 4 ? PeepRideKind::Shop : PeepRideKind::Work);
	return ForTownArgument(argv[1], [&](const Town *town) {
		TownMood &mood = _peep_world.moods[town->index];
		mood.wanted[kind] = 2'000'000'000;
		mood.met[kind] = 2'000'000 * *permille;
		if (kind != to_underlying(PeepRideKind::Work)) return;
		/* Each company keeps its part of the met rides, so its rides half follows the share set. */
		auto &parts = _peep_world.company_moods;
		const auto first = parts.lower_bound({town->index, CompanyID::Begin()});
		uint64_t carried = 0;
		for (auto it = first; it != parts.end() && it->first.first == town->index; ++it) carried += it->second.rides[kind];
		if (carried == 0) return;
		for (auto it = first; it != parts.end() && it->first.first == town->index; ++it) {
			it->second.rides[kind] = static_cast<uint32_t>(static_cast<uint64_t>(it->second.rides[kind]) * mood.met[kind] / carried);
		}
	});
}

static bool ConPeepsFounding(std::span<std::string_view> argv)
{
	if (argv.size() != 3) {
		IConsolePrint(CC_HELP, "Set founding sizes to a percentage of today's residents. Usage: 'peeps_founding <town | all> <percent>'.");
		return true;
	}
	const std::optional<uint> percent = ParseArg<uint>(argv[2]);
	if (!percent.has_value()) return false;
	return ForTownArgument(argv[1], [&](Town *town) { town->peep_founding = static_cast<uint32_t>(static_cast<uint64_t>(town->cache.population) * *percent / 100); });
}

static constexpr std::array<std::string_view, to_underlying(TownNameSite::End)> TOWN_NAME_SITE_NAMES = {"land", "port", "coast", "island", "river", "valley", "pass", "plain"};

/** Draws Bugos names per site from a fixed seed through each style's founding check, and counts the names too long to found. */
static void PrintBugosNameSamples(uint count, uint shown)
{
	const std::array<TownNameParams, 2> styles = {TownNameParams(TOWNNAME_BUGOS_SPANISH), TownNameParams(TOWNNAME_BUGOS_ENGLISH)};
	for (uint8_t site_index = 0; site_index < to_underlying(TownNameSite::End); site_index++) {
		const TownNameSite site = static_cast<TownNameSite>(site_index);
		Randomizer randomizer;
		randomizer.SetSeed(0xB1C405 + site_index);
		std::array<TownNames, 2> names;
		std::array<uint, 2> kept{};
		std::array<uint, 2> too_long{};
		for (uint tried = 0; tried < count; tried++) {
			const uint32_t seed = SetBugosTownNameSite(randomizer.Next(), site);
			const std::array<std::string, 2> rendered = {GetBugosTownName(seed, TownNameLanguage::Spanish), GetBugosTownName(seed, TownNameLanguage::English)};
			bool long_name = false;
			for (size_t language = 0; language < 2; language++) {
				if (Utf8StringLength(rendered[language]) >= MAX_LENGTH_TOWN_NAME_CHARS) {
					too_long[language]++;
					long_name = true;
				}
				if (VerifyTownName(seed, &styles[language], &names[language])) kept[language]++;
			}
			if (tried < shown || long_name) {
				IConsolePrint(CC_INFO, "  {} {} | {} | {}{}", TOWN_NAME_SITE_NAMES[site_index], GetBugosTownNameShape(seed), rendered[0], rendered[1], long_name ? " LONG" : "");
			}
		}
		IConsolePrint(CC_INFO, "site {}: {} seeds, Spanish {} founded and {} too long, English {} founded and {} too long",
				TOWN_NAME_SITE_NAMES[site_index], count, kept[0], too_long[0], kept[1], too_long[1]);
		/* Seeds from before the sibling bits existed carry bit 28 at random, and a tail must not end up on a multi-word name. */
		uint legacy_bad = 0;
		for (uint tried = 0; tried < count; tried++) {
			const uint32_t seed = SetBugosTownNameSite(randomizer.Next(), site) | (1U << 28);
			const std::string_view shape = GetBugosTownNameShape(seed);
			const std::string name = GetBugosTownName(seed, TownNameLanguage::Spanish);
			const bool tailed = name.ends_with(" Pueblo") || name.ends_with(" Costa");
			if (tailed && (shape == "headof" || shape == "saint" || shape == "abstract" || shape == "hyphen")) legacy_bad++;
		}
		IConsolePrint(CC_INFO, "site {}: {} of {} old seeds with bit 28 set put a tail on a multi-word name", TOWN_NAME_SITE_NAMES[site_index], legacy_bad, count);
	}
}

/** Founds a hamlet from each of the @p count towns with the most residents, so a sync test names hamlets without waiting on growth. */
static void FoundTestHamlets(uint count)
{
	std::vector<Town *> towns;
	for (Town *t : Town::Iterate()) towns.push_back(t);
	/* Both sides of a sync test must pick the same towns, so ties go by index. */
	std::ranges::sort(towns, [](const Town *a, const Town *b) { return std::tie(b->cache.population, a->index) < std::tie(a->cache.population, b->index); });
	towns.resize(std::min<size_t>(towns.size(), count));
	for (Town *t : towns) {
		const Town *hamlet = FoundHamlet(t);
		if (hamlet == nullptr) {
			IConsolePrint(CC_INFO, "  {} found no hamlet site", t->GetCachedName());
			continue;
		}
		IConsolePrint(CC_INFO, "  {} founded hamlet {} {}", t->GetCachedName(), hamlet->index, hamlet->GetCachedName());
	}
}

/** Lists every town by its name and flags names two towns share or of 32 characters or more. */
static void PrintTownNames()
{
	std::map<std::string, uint, std::less<>> uses;
	for (const Town *t : Town::Iterate()) uses[std::string{t->GetCachedName()}]++;
	uint duplicates = 0;
	uint too_long = 0;
	for (const Town *t : Town::Iterate()) {
		const std::string_view name = t->GetCachedName();
		const TownNameParams par(t);
		const bool bugos = t->name.empty() && par.grfid.Empty() && IsBugosTownNameStyle(par.type - SPECSTR_TOWNNAME_START);
		const std::string_view site = bugos ? TOWN_NAME_SITE_NAMES[to_underlying(GetBugosTownNameSite(t->townnameparts))] : "-";
		const bool duplicate = uses.find(name)->second > 1;
		const bool long_name = Utf8StringLength(name) >= MAX_LENGTH_TOWN_NAME_CHARS;
		if (duplicate) duplicates++;
		if (long_name) too_long++;
		IConsolePrint(CC_INFO, "  town {} {} | {}{}{}", t->index, site, name, duplicate ? " DUP" : "", long_name ? " LONG" : "");
	}
	IConsolePrint(CC_INFO, "towns {}: {} sharing a name, {} of 32 characters or more", Town::GetNumItems(), duplicates, too_long);
}

static bool ConPeepsTownNames(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Print Bugos town names. 'sample' draws <count> seeds per site, shows the first [shown] (default 5) with their shape in Spanish and English, "
				"and counts the names each style founds and those of 32 characters or more. 'towns' lists every town with its site, flagging names two towns share (DUP) "
				"or of 32 characters or more (LONG). 'hamlet' founds a hamlet from each of the <count> biggest towns, past the odds and size checks, "
				"so run it on both sides of a sync test. Usage: 'peeps_townnames sample <count> [shown]', 'peeps_townnames towns' or 'peeps_townnames hamlet <count>'.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "towns") {
		PrintTownNames();
		return true;
	}
	if (argv.size() == 3 && argv[1] == "hamlet") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		if (!count.has_value()) return false;
		FoundTestHamlets(*count);
		return true;
	}
	if ((argv.size() == 3 || argv.size() == 4) && argv[1] == "sample") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		const std::optional<uint> shown = argv.size() == 4 ? ParseArg<uint>(argv[3]) : std::optional<uint>(5);
		if (!count.has_value() || !shown.has_value()) return false;
		PrintBugosNameSamples(*count, *shown);
		return true;
	}
	return false;
}

/** The text of a council command's @p refusal, with its figure or company. */
static std::string CouncilRefusalText(const CouncilRefusal &refusal)
{
	if (refusal.text == INVALID_STRING_ID) return {};
	if (refusal.param.has_value()) return GetString(refusal.text, *refusal.param);
	return GetString(refusal.text);
}

/** Print where @p item of @p t stands in the rivalry: its state, what the council pays now, each company's bid range, the bids, and the hold or bonus year. */
static void PrintCouncilTender(const Town *t, const CouncilItem &item)
{
	static constexpr std::string_view STATES[] = {"closed", "open", "in tender", "held", "bonus"};
	const CouncilTenderState state = CouncilItemTenderState(t, item);
	std::string ranges;
	if (state == CouncilTenderState::Open || state == CouncilTenderState::InTender) {
		for (const Company *c : Company::Iterate()) {
			const CouncilBidRange range = CouncilMayBid(t, item, c->index);
			if (range.refusal.text != INVALID_STRING_ID) {
				ranges += fmt::format(" c{}=no", c->index.base() + 1);
				continue;
			}
			ranges += fmt::format(" c{}={}..{}", c->index.base() + 1, range.least, range.most);
		}
	}
	std::string bids;
	for (const CouncilBid &bid : item.bids) bids += fmt::format(" c{}={}@{}", bid.company.base() + 1, bid.sum, bid.date.base());
	std::string tender = fmt::format("    tender: {}, pays now {}", STATES[to_underlying(state)], CouncilPaysNow(t, item));
	if (!ranges.empty()) tender += fmt::format(", may bid{}", ranges);
	if (!item.bids.empty()) tender += fmt::format(", bids{}, closes {} (today {})", bids, item.tender_close.base(), EconTime::CurDate().base());
	if (item.holder != CompanyID::Invalid()) tender += fmt::format(", holder c{} at {}, {} months left, short {}", item.holder.base() + 1, item.held_sum, item.held_months, item.short_months);
	if (item.bonus_months > 0) {
		const std::string former = item.former == CompanyID::Invalid() ? std::string("none") : fmt::format("c{}", item.former.base() + 1);
		tender += fmt::format(", bonus {} months, former {}", item.bonus_months, former);
	}
	IConsolePrint(CC_INFO, "{}", tender);
}

/** The notes land information shows on @p tile, joined, or "none". */
static std::string TileNotesText(TileIndex tile)
{
	TileDesc td{};
	GetTileDesc(tile, td);
	std::string notes;
	for (const std::string &note : td.notes) notes += fmt::format("{}\"{}\"", notes.empty() ? "" : " ", StrMakeValid(note, {}));
	return notes.empty() ? std::string("none") : notes;
}

/** Tiles from a town's centre within which the council print looks for a company's stations to offer a district by. */
static constexpr uint DISTRICT_PRINT_TILES = 64;

/** The land information of @p sponsorship's site: a district's first house in its area, else the area's first tile. */
static std::string SponsoredHouseNotes(const CouncilSponsorship &sponsorship)
{
	if (sponsorship.site != CouncilSite::District) return TileNotesText(sponsorship.area.tile);
	for (TileIndex tile : sponsorship.area) {
		if (IsTileType(tile, TileType::House) && GetTownIndex(tile) == sponsorship.town) return fmt::format("{} at {},{}", TileNotesText(tile), TileX(tile), TileY(tile));
	}
	return "no house";
}

/** Print each company's rating of @p t with its aim and lift and the sites it may pay for, then the sites paid for with the months left and their land information. */
static void PrintCouncilSponsors(const Town *t)
{
	const TownStationCompanies companies = GetTownStationCompanies(t);
	for (const Company *c : Company::Iterate()) {
		std::string sites;
		for (const CouncilSponsorOption &option : CouncilSponsorOptions(t, c->index)) {
			const std::string refused = CouncilRefusalText(option.refusal);
			const std::string plot = fmt::format("{}x{} at {},{}", option.area.w, option.area.h, TileX(option.area.tile), TileY(option.area.tile));
			sites += fmt::format(" {} price {} {}", CouncilSiteName(option.site), option.price, refused.empty() ? plot : refused);
		}
		IConsolePrint(CC_INFO, "  sponsor c{}: rating {} aim {} lift {},{}", c->index.base() + 1, t->ratings[c->index], PeepRatingAim(t, c->index, companies),
				CouncilSponsorLift(t->index, c->index), sites);
		std::string districts;
		for (const Station *st : Station::Iterate()) {
			if (st->owner != c->index || DistanceManhattan(st->xy, t->xy) > DISTRICT_PRINT_TILES) continue;
			TileIndex centre = INVALID_TILE;
			const CouncilRefusal refusal = CouncilDistrictRefusal(t, c->index, st, centre);
			if (refusal.text == STR_ERROR_COUNCIL_DISTRICT_NO_SITE || refusal.text == STR_ERROR_COUNCIL_DISTRICT_NO_STOP) continue;
			const TileIndex site = TownDistrictCentre(t, st);
			if (site == INVALID_TILE) continue;
			const std::string refused = CouncilRefusalText(refusal);
			districts += fmt::format(" st{} centre {},{} {}", st->index, TileX(site), TileY(site), refused.empty() ? std::string("ok") : refused);
		}
		if (!districts.empty()) IConsolePrint(CC_INFO, "  district sites c{}:{}", c->index.base() + 1, districts);
	}
	const auto industry_rest = _peep_world.councils.industry_rests.find(t->index);
	if (industry_rest != _peep_world.councils.industry_rests.end()) IConsolePrint(CC_INFO, "  co-funds its next industry in {} reviews", industry_rest->second);
	for (const CouncilSponsorship &sponsorship : CouncilSponsorshipsOf(t->index)) {
		const TileArea &area = sponsorship.area;
		std::string district;
		if (sponsorship.site == CouncilSite::District) {
			const auto satellite = std::ranges::find(t->satellites, sponsorship.centre, &TownSatellite::xy);
			const std::string houses = satellite != t->satellites.end() ? fmt::format("{}", satellite->houses) : std::string("gone");
			district = fmt::format(", district by station {} centre {},{}, satellite houses {}, homes {} of {}, clock {} reviews, homes paid {}", sponsorship.station.base(),
					TileX(sponsorship.centre), TileY(sponsorship.centre), houses, sponsorship.homes, COUNCIL_DISTRICT_HOMES, sponsorship.reviews, sponsorship.refund_base);
		}
		if (sponsorship.site == CouncilSite::Industry) {
			const Industry *ind = Industry::GetIfValid(sponsorship.industry);
			district = fmt::format(", industry {} {}, company share paid {}", sponsorship.industry.base(), ind == nullptr ? std::string("gone") : fmt::format("type {}", ind->type),
					sponsorship.refund_base);
		}
		IConsolePrint(CC_INFO, "  sponsored by c{}: {} {}x{} at {},{}, {} months left, land info {}{}", sponsorship.company.base() + 1, CouncilSiteName(sponsorship.site), area.w, area.h,
				TileX(area.tile), TileY(area.tile), sponsorship.months, SponsoredHouseNotes(sponsorship), district);
	}
}

/** Tiles and cargo age periods of the trip #PrintIndustryFundPrices values each industry's cargo at. */
static constexpr uint FUND_VALUE_TILES = 50;
static constexpr uint16_t FUND_VALUE_PERIODS = 20;

/** Units and their value at #FUND_VALUE_TILES summed over the last 12 months of an industry's history. */
struct IndustryYearCargo {
	uint64_t units = 0;
	Money value = 0;
};

/** The last 12 valid months of @p i: what it made, what stations took from it and what it accepted, valued as one 50 tile trip each. */
static std::array<IndustryYearCargo, 3> IndustryLastYear(const Industry *i, uint &months)
{
	std::array<IndustryYearCargo, 3> year{};
	months = 0;
	for (uint month = LAST_MONTH; month <= 12; month++) {
		if (HasBit(i->valid_history, month)) months++;
	}
	const auto add = [](IndustryYearCargo &sum, uint32_t units, CargoType cargo) {
		sum.units += units;
		sum.value += GetTransportedGoodsIncome(units, FUND_VALUE_TILES, FUND_VALUE_PERIODS, cargo);
	};
	for (const Industry::ProducedCargo &p : i->Produced()) {
		if (!IsValidCargoType(p.cargo)) continue;
		for (uint month = LAST_MONTH; month <= 12; month++) {
			if (!HasBit(i->valid_history, month)) continue;
			add(year[0], p.history[month].production, p.cargo);
			add(year[1], p.history[month].transported, p.cargo);
		}
	}
	for (const Industry::AcceptedCargo &a : i->Accepted()) {
		if (!IsValidCargoType(a.cargo) || a.history == nullptr) continue;
		for (uint month = LAST_MONTH; month <= 12; month++) {
			if (HasBit(i->valid_history, month)) add(year[2], (*a.history)[month].accepted, a.cargo);
		}
	}
	return year;
}

/** Print each fundable industry type's fund price now, with the last year of the type's busiest industry, or of @p only (DESIGN.md Council sponsor sites, Money on the standing save). */
static void PrintIndustryFundPrices(const Industry *only)
{
	IConsolePrint(CC_INFO, "fund: raw_industry_construction {}, inflation prices {}, values at {} tiles {} periods", _settings_game.construction.raw_industry_construction,
			_economy.inflation_prices, FUND_VALUE_TILES, FUND_VALUE_PERIODS);
	for (IndustryType type = 0; type < NUM_INDUSTRYTYPES; type++) {
		const IndustrySpec *spec = GetIndustrySpec(type);
		if (!spec->enabled || spec->layouts.empty()) continue;
		if (only != nullptr && only->type != type) continue;
		const Industry *busiest = only;
		uint64_t most = 0;
		uint count = 0;
		for (const Industry *i : Industry::Iterate()) {
			if (i->type != type) continue;
			count++;
			if (only != nullptr) continue;
			uint months = 0;
			const std::array<IndustryYearCargo, 3> sums = IndustryLastYear(i, months);
			const uint64_t made = sums[0].units + sums[2].units;
			if (busiest == nullptr || made > most) {
				busiest = i;
				most = made;
			}
		}
		std::string year = "none on map";
		if (busiest != nullptr) {
			uint months = 0;
			const std::array<IndustryYearCargo, 3> sums = IndustryLastYear(busiest, months);
			year = fmt::format("#{} over {} months: made {} worth {}, taken {} worth {}, accepted {} worth {}", busiest->index, months, sums[0].units, sums[0].value,
					sums[1].units, sums[1].value, sums[2].units, sums[2].value);
		}
		const bool callback_allows = GetIndustryProbabilityCallback(type, IndustryAvailabilityCallType::UserCreation, 1) > 0;
		IConsolePrint(CC_INFO, "fund {} {}: price {}, {}{}, {} on map, {}", type, GetString(spec->name), IndustryFundingCost(type), spec->IsRawIndustry() ? "raw" : "processing",
				callback_allows ? "" : ", callback refuses", count, year);
	}
}

/** Print one town's council: its budget, old centre and items, with the month's counters so far. */
static void PrintCouncil(const Town *t)
{
	const PeepCouncils &councils = _peep_world.councils;
	const int64_t budget = PeepCouncilBudget(t);
	const TownZone *centre = TownOldCentre(t->index);
	std::string centre_text = "none";
	if (centre != nullptr) centre_text = fmt::format("{}x{} at {},{}", centre->area.w, centre->area.h, TileX(centre->area.tile), TileY(centre->area.tile));
	IConsolePrint(CC_INFO, "{} (town {}): {} residents, {}, budget {} a month, cap {}, old centre {}", t->GetCachedName(), t->index, t->cache.population,
			TownCharacterName(t->character), budget, PeepCouncilCap(t), centre_text);
	const auto print_counts = [&](std::string_view label, const auto &map) {
		std::string line;
		for (auto it = map.lower_bound({t->index, CompanyID::Begin()}); it != map.end() && it->first.first == t->index; ++it) {
			line += fmt::format(" c{}={}", it->first.second.base() + 1, it->second);
		}
		if (!line.empty()) IConsolePrint(CC_INFO, "  {} this month:{}", label, line);
	};
	print_counts("trucks into the old centre", councils.trucks);
	print_counts("freight delivered", councils.freight);
	print_counts("passenger train passes", councils.passes);
	print_counts("passenger train stops", councils.stops);
	std::string bus_days;
	for (auto it = councils.bus_days.lower_bound({t->index, CompanyID::Begin()}); it != councils.bus_days.end() && it->first.first == t->index; ++it) {
		bus_days += fmt::format(" c{}={}/{}", it->first.second.base() + 1, it->second.diesel, it->second.clean);
	}
	const auto centre_days = councils.centre_days.find(t->index);
	if (centre_days != councils.centre_days.end()) IConsolePrint(CC_INFO, "  peep days closed this month: {}", centre_days->second);
	if (!bus_days.empty()) IConsolePrint(CC_INFO, "  bus days diesel/clean in the old centre this month:{}", bus_days);
	std::string seen;
	for (auto it = councils.buses_seen.lower_bound({t->index, VehicleID::Begin()}); it != councils.buses_seen.end() && it->first.first == t->index; ++it) {
		seen += fmt::format(" v{} {}", it->first.second, it->second ? "clean" : "diesel");
	}
	if (!seen.empty()) IConsolePrint(CC_INFO, "  buses seen in the old centre today:{}", seen);
	std::string events;
	for (auto it = councils.events.lower_bound({t->index, CompanyID::Begin()}); it != councils.events.end() && it->first.first == t->index; ++it) {
		events += fmt::format(" c{}={}/{}", it->first.second.base() + 1, it->second.night, it->second.day);
	}
	if (!events.empty()) IConsolePrint(CC_INFO, "  noise events night/day this month:{}", events);
	std::string crossings;
	for (const auto &[tile, crossing] : councils.crossings) {
		if (crossing.town != t->index) continue;
		const uint64_t ticks = crossing.barred + (crossing.barred_from == COUNCIL_NOT_BARRED ? 0 : _scaled_tick_counter - crossing.barred_from);
		crossings += fmt::format(" {},{} c{} {}min{}", TileX(tile), TileY(tile), crossing.owner.base() + 1, ticks / PEEP_TICKS_PER_MINUTE,
				crossing.barred_from == COUNCIL_NOT_BARRED ? "" : " barred");
	}
	if (!crossings.empty()) IConsolePrint(CC_INFO, "  counted crossings, barred this month:{}", crossings);
	std::string waits;
	for (auto it = councils.waits.lower_bound({t->index, CompanyID::Begin()}); it != councils.waits.end() && it->first.first == t->index; ++it) {
		waits += fmt::format(" c{}={}/{}min", it->first.second.base() + 1, it->second.boarded, it->second.minutes);
	}
	if (!waits.empty()) IConsolePrint(CC_INFO, "  pickups this month:{}", waits);
	std::string boardings;
	for (const auto &[key, count] : councils.boardings) {
		const Station *st = Station::GetIfValid(key.first);
		if (st != nullptr && st->town == t) boardings += fmt::format(" s{}/c{}={}", key.first, key.second.base() + 1, count);
	}
	if (!boardings.empty()) IConsolePrint(CC_INFO, "  stop pickups this month:{}", boardings);
	std::string earned;
	for (auto it = councils.earned.lower_bound({t->index, CompanyID::Begin()}); it != councils.earned.end() && it->first.first == t->index; ++it) {
		earned += fmt::format(" c{}={}", it->first.second.base() + 1, it->second);
	}
	if (!earned.empty()) IConsolePrint(CC_INFO, "  earned at the last review:{}", earned);
	for (const CouncilItem &item : councils.items) {
		if (item.town != t->index) continue;
		std::string riders;
		for (const auto &[company, count] : item.riders) riders += fmt::format(" c{}={}", company.base() + 1, count);
		std::string item_earned;
		for (const auto &[company, amount] : item.earned) item_earned += fmt::format(" c{}={}", company.base() + 1, amount);
		const std::string met_age = item.met_age == COUNCIL_NEVER_MET ? std::string("never") : fmt::format("{}", item.met_age);
		std::string subject;
		if (item.kind == CouncilKind::Train) subject = fmt::format(" (town {})", item.named);
		if (item.kind == CouncilKind::Workers) subject = fmt::format(" (industry {}{})", item.industry, item.cofunded ? ", co-funded" : "");
		if (item.kind == CouncilKind::Stop) subject = fmt::format(" (cell {},{} of {} residents)", item.cell_x, item.cell_y, item.figure_of);
		IConsolePrint(CC_INFO, "  {}: {}{} | now {} | wanted {} worth {} age {} met {} last {} unmet {} paid {}{}{}", CouncilKindName(item.kind), CouncilItemTitle(item), subject,
				CouncilItemNow(item), item.wanted, CouncilItemWorth(t, item), item.age, met_age, item.met ? "met" : "unmet", item.unmet, item.paid,
				item_earned.empty() ? std::string() : " earned" + item_earned, riders.empty() ? std::string() : " riders" + riders);
		const CouncilTarget target = CouncilItemTarget(item);
		if (!target.rings.empty()) {
			std::string rings;
			for (const TileArea &ring : target.rings) rings += fmt::format(" {}x{} at {},{}", ring.w, ring.h, TileX(ring.tile), TileY(ring.tile));
			IConsolePrint(CC_INFO, "    rings:{}", rings);
		}
		if (item.idle_months > 0) IConsolePrint(CC_INFO, "    idle {} months", item.idle_months);
		PrintCouncilTender(t, item);
	}
	std::string lobby;
	for (const CouncilLobbyOption &option : CouncilLobbyOptions(t)) {
		const std::string refused = CouncilRefusalText(option.refusal);
		lobby += fmt::format(" {} price {} {}", CouncilKindName(option.kind), option.price, refused.empty() ? std::string("open") : refused);
	}
	IConsolePrint(CC_INFO, "  lobby: rest {} months,{}", CouncilLobbyRest(t->index), lobby);
	PrintCouncilSponsors(t);
	for (auto it = councils.rests.lower_bound({t->index, static_cast<CouncilKind>(0), 0}); it != councils.rests.end() && std::get<0>(it->first) == t->index; ++it) {
		const auto &[town, kind, subject] = it->first;
		std::string want = fmt::format("industry {}", subject);
		if (kind == CouncilKind::Train) want = fmt::format("town {}", subject);
		if (kind == CouncilKind::Stop) want = fmt::format("cell {},{}", static_cast<int8_t>(subject >> 8), static_cast<int8_t>(subject & 0xFF));
		IConsolePrint(CC_INFO, "  rests: {} ({}), {} {} left", CouncilKindName(kind), want, it->second, it->second == 1 ? "month" : "months");
	}
}

/** Clear the house on @p tile as @p company, printing its base removal cost, the town's estimate, the company's estimate and its charge. */
static void ClearCouncilHouse(std::string_view label, TileIndex tile, CompanyID company)
{
	HouseID north_type = GetHouseType(tile);
	const TileIndex north = tile + GetHouseNorthPart(north_type);
	const Money base = HouseSpec::Get(GetHouseType(tile))->GetRemovalCost();
	const bool inside = HouseInOldCentre(north);
	CommandCost town_estimate;
	{
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		town_estimate = Command<Commands::LandscapeClear>::Do(DoCommandFlag::QueryCost, tile);
	}
	const std::string town_text = town_estimate.Succeeded() ? fmt::format("{}", town_estimate.GetCost()) : GetString(town_estimate.GetErrorMessage());
	AutoRestoreBackup cur_company(_current_company, company);
	const CommandCost estimate = Command<Commands::LandscapeClear>::Do(DoCommandFlag::QueryCost, tile);
	const CommandCost charged = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
	IConsolePrint(charged.Succeeded() ? CC_INFO : CC_ERROR, "{} house type {} at {},{} north {},{} in old centre {}: base {} town estimate {} company estimate {} charged {} {}", label, north_type,
			TileX(tile), TileY(tile), TileX(north), TileY(north), inside ? 1 : 0, base, town_text, estimate.GetCost(), charged.GetCost(), charged.Succeeded() ? "ok" : "failed");
}

/** Find and clear, as @p company, one house in an old centre and one of the same type outside, or with @p edge one house that straddles an old centre's edge. */
static void ClearCouncilHouses(CompanyID company, bool edge)
{
	btree::btree_map<HouseID, TileIndex> outside;
	std::vector<TileIndex> inside;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House) || !IsHouseCompleted(tile)) continue;
		HouseID type = GetHouseType(tile);
		if (GetHouseNorthPart(type) != 0) continue;
		const BuildingFlags size = HouseSpec::Get(type)->building_flags;
		const TileArea house(tile, size.Any(BUILDING_2_TILES_X) ? 2 : 1, size.Any(BUILDING_2_TILES_Y) ? 2 : 1);
		int tiles_in = 0;
		for (const TileIndex part : house) tiles_in += InOldCentre(part) ? 1 : 0;
		if (edge && tiles_in > 0 && tiles_in < house.w * house.h) {
			TileIndex part_outside = tile;
			for (const TileIndex part : house) {
				if (!InOldCentre(part)) part_outside = part;
			}
			ClearCouncilHouse("edge", part_outside, company);
			return;
		}
		if (tiles_in == 0) {
			outside.try_emplace(type, tile);
		} else {
			inside.push_back(tile);
		}
	}
	if (edge) {
		IConsolePrint(CC_WARNING, "No house straddles an old centre's edge.");
		return;
	}
	for (const TileIndex tile : inside) {
		const auto twin = outside.find(GetHouseType(tile));
		if (twin == outside.end()) continue;
		ClearCouncilHouse("inside", tile, company);
		ClearCouncilHouse("outside", twin->second, company);
		return;
	}
	IConsolePrint(CC_WARNING, "No house in an old centre has a twin of its type outside one.");
}

/** Run @p command as @p company, as a command from that company's player would run on the server. */
template <typename Tcommand>
static CommandCost ExecuteCouncilCommandAs(CompanyID company, Tcommand command)
{
	AutoRestoreBackup cur_company(_current_company, company);
	return command();
}

/** "ok", or the error of a council command: @p refused, rebuilt with its figure, when the command's own text carries no parameters for a company not local. */
static std::string CouncilResultText(CommandCost result, std::string_view refused)
{
	if (result.Succeeded()) return "ok";
	if (result.GetEncodedMessage().empty() && !refused.empty()) return std::string(refused);
	return ErrorText(result);
}

static std::optional<CouncilSite> ParseCouncilSite(std::string_view name)
{
	for (const CouncilSite site : {CouncilSite::SportsField, CouncilSite::Allotments}) {
		if (CouncilSiteName(site) == name) return site;
	}
	return std::nullopt;
}

static std::optional<CouncilKind> ParseCouncilKind(std::string_view name)
{
	for (uint kind = 0; kind < COUNCIL_KINDS; kind++) {
		if (CouncilKindName(static_cast<CouncilKind>(kind)) == name) return static_cast<CouncilKind>(kind);
	}
	return std::nullopt;
}

static bool ConPeepsCouncil(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Print a town council's budget, old centre, items, this month's counters and the wants it gave up with the months each rests, or every town holding items with 'list'. "
				"'review' runs the town's monthly review now, paying and fining as at a month's end, though stop pickups stay for the month's own review. 'raise' forces an item: kind train (subject: the named town), "
				"waits, stop (subject: a station, for the cell where it reaches most residents, else the cell most unreached), workers (subject: the industry, else the one most short), trucks (subject: the trucks a peep day allowed), "
				"nights (subject: the night events a night allowed), barriers (subject: the barred minutes an hour allowed) stopping (subject: the stops a day wanted) or clean (subject: the diesel buses a day allowed). "
				"'count' adds a company's night or day noise events, passenger train passes or stops, or diesel or clean bus days, to a town's counts this month, as trains, landings and buses do. "
				"'enter' drives a road vehicle into a town's old centre from outside it, as its front does, printing the town's bus days and the buses seen there today. A bus is seen only in a town from 9,000 residents or holding the rule, and counts at the next peep midnight. "
				"'centre' gives a town with no old centre one around a tile, to drive trucks into. 'stops' lists the stations whose walk reaches a town's homes, with the town each is filed under, the residents reached and the stop pickups this month, and with no town only those filed under another town, in every town. 'riders' adds a company's riders (numbered from 1, as the counters print) to a train or workers item, or its trucks into the old centre to a trucks item, as if this month. 'pickups' adds a company's pickups at a station, as boarding there does. 'forget' drops a town's items, the items naming it and its counters, as deleting the town does, since a town with a station cannot be deleted. 'trip' runs the train item counting for riders of a trip who change from one of a company's trains to another at a station on the way. "
				"'unmet' sets an item's unmet months in a row, so the next review gives it up or withdraws it. 'freight' delivers freight at a station as a company, printing the trucks towns it counts for. "
				"'want' sets what a held item wants: a train's riders a month, a workers item's jobs, a trucks item's trucks a day, or a rule's limit or stops. "
				"'clear' clears houses as a company (numbered from 1), printing the town's and the company's costs: 'pair' one in an old centre and one of its type outside, 'edge' one straddling a centre's edge, or the house on a tile. "
				"'list' ends with each company's Council payments row this year and last, and its vehicle revenue this year. Run a forcing command on every side of a sync test. "
				"'bid' bids as a company in an item's tender, the first bid opening it, with the sum in base money a month, or hundredths of base money a rider for a train or workers. "
				"'close' closes an item's open tender now, as its 30th day does. 'lobby' lobbies a town for a rule as a company, paying its price. 'pickups' takes the minutes each pickup waited, so they count for a waits item. "
				"'sponsor' pays a town for a site as a company, field or allotments, which the town lays at once, a district by a station of the company, which the town grows as a satellite, "
				"or an industry of a type, which the town builds at once and pays its share of. 'sponsor_remove' removes a town's standing co-funded industry as a company with the magic bulldozer, or as water as a flood does, printing every company's money, or marks it for the game to close at month end. 'fund' prints each fundable industry type's price and the last 12 months of its busiest industry, or of one industry, valued as one 50 tile trip. 'sponsor_age' counts down a company's running sponsorship of a town by that many reviews. "
				"'grows' lets a town start homes past every peep hold, or holds it again, for tests on saves where no town grows, not saved. 'band' lists the town roads in a town's satellite band where a drive-through stop fits. "
				"Usage: 'peeps_council <town> [review]', 'peeps_council list', 'peeps_council raise <town> <kind> [subject]', 'peeps_council centre <town> <x> <y> <radius>', "
				"'peeps_council stops [town]', 'peeps_council riders <town> <kind> <company> <count>', 'peeps_council pickups <station> <company> <count> [minutes]', 'peeps_council forget <town>', "
				"'peeps_council bid <town> <kind> <company> <sum>', 'peeps_council close <town> <kind>', 'peeps_council lobby <town> <kind> <company>', "
				"'peeps_council sponsor <town> field|allotments <company>', 'peeps_council sponsor <town> district <company> <station>', 'peeps_council sponsor <town> industry <company> <type>', "
				"'peeps_council sponsor_remove <town> <company>|water|close', 'peeps_council sponsor_age <town> <company> <reviews>', 'peeps_council fund [industry]', 'peeps_council grows <town> on|off', 'peeps_council band <town>', "
				"'peeps_council trip <from station> <change station> <to station> <company> <count>', 'peeps_council want <town> <kind> <count>', "
				"'peeps_council unmet <town> <kind> <months>', 'peeps_council freight <station> <company> <count>', 'peeps_council count <town> night|day|pass|stop|diesel|clean <company> <count>', 'peeps_council enter <vehicle> <town>' or "
				"'peeps_council clear <company> pair|edge|<x> <y>'.");
		return true;
	}
	if (argv[1] == "clear") {
		if (argv.size() != 4 && argv.size() != 5) return false;
		const std::optional<uint> number = ParseArg<uint>(argv[2]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(CompanyID(*number - 1))) return false;
		const CompanyID company = CompanyID(*number - 1);
		if (argv.size() == 4) {
			if (argv[3] != "pair" && argv[3] != "edge") return false;
			ClearCouncilHouses(company, argv[3] == "edge");
			return true;
		}
		const std::optional<uint> x = ParseArg<uint>(argv[3]);
		const std::optional<uint> y = ParseArg<uint>(argv[4]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const TileIndex tile = TileXY(*x, *y);
		if (!IsTileType(tile, TileType::House)) return false;
		ClearCouncilHouse("tile", tile, company);
		return true;
	}
	if (argv[1] == "centre") {
		if (argv.size() != 6) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint> x = ParseArg<uint>(argv[3]);
		const std::optional<uint> y = ParseArg<uint>(argv[4]);
		const std::optional<uint> radius = ParseArg<uint>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !x.has_value() || !y.has_value() || !radius.has_value()) return false;
		if (*x >= Map::SizeX() || *y >= Map::SizeY() || *radius > 16) return false;
		const Town *t = Town::Get(*id);
		if (TownOldCentre(t->index) != nullptr) {
			IConsolePrint(CC_ERROR, "{} has an old centre already.", t->GetCachedName());
			return true;
		}
		const TileArea area = TileArea(TileXY(*x, *y), 1, 1).Expand(*radius);
		AddTownZone({t->index, TownZoneKind::OldCentre, area});
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "stops") {
		if (argv.size() > 3) return false;
		const std::optional<uint> id = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (argv.size() == 3 && (!id.has_value() || !Town::IsValidID(*id))) return false;
		std::vector<const Station *> reaching;
		for (const Town *t : Town::Iterate()) {
			if (id.has_value() && t->index != *id) continue;
			btree::btree_map<StationID, uint64_t> reached;
			for (auto it = _peep_world.town_homes.lower_bound({t->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == t->index; ++it) {
				const auto building = _peep_world.buildings.find(it->second);
				if (building == _peep_world.buildings.end()) continue;
				WalkStationsReaching(it->second, reaching);
				for (const Station *st : reaching) reached[st->index] += building->second.residents;
			}
			for (const auto &[station, residents] : reached) {
				const Station *st = Station::Get(station);
				if (!id.has_value() && st->town == t) continue;
				uint64_t pickups = 0;
				const auto &boardings = _peep_world.councils.boardings;
				for (auto it = boardings.lower_bound({station, CompanyID::Begin()}); it != boardings.end() && it->first.first == station; ++it) pickups += it->second;
				IConsolePrint(CC_INFO, "  town {}: s{} of town {} at {},{} reaches {} residents, {} stop pickups this month", t->index, station, st->town->index, TileX(st->xy), TileY(st->xy), residents, pickups);
			}
		}
		return true;
	}
	if (argv[1] == "list") {
		for (const Town *t : Town::Iterate()) {
			const bool items = std::ranges::find(_peep_world.councils.items, t->index, &CouncilItem::town) != _peep_world.councils.items.end();
			const bool sponsored = std::ranges::find(_peep_world.councils.sponsors, t->index, &CouncilSponsorship::town) != _peep_world.councils.sponsors.end();
			if (!items && !sponsored) continue;
			PrintCouncil(t);
		}
		const auto removed = std::ranges::count_if(_peep_world.councils.boardings, [](const auto &entry) { return !Station::IsValidID(entry.first.first); });
		IConsolePrint(CC_INFO, "{} council items in all, stop pickups kept for {} stations, {} of them removed", _peep_world.councils.items.size(), _peep_world.councils.boardings.size(), removed);
		std::string payments;
		for (const Company *c : Company::Iterate()) {
			const Expenses &year = c->yearly_expenses[0];
			const Money revenue = year[ExpensesType::TrainRevenue] + year[ExpensesType::RoadVehRevenue] + year[ExpensesType::AircraftRevenue] + year[ExpensesType::ShipRevenue];
			payments += fmt::format(" c{}={}/{} vehicles {}", c->index.base() + 1, year[ExpensesType::CouncilPayments], c->yearly_expenses[1][ExpensesType::CouncilPayments], revenue);
		}
		IConsolePrint(CC_INFO, "council payments this year/last and vehicle revenue this year, as the rows store income below 0:{}", payments);
		return true;
	}
	if (argv[1] == "want") {
		if (argv.size() != 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<uint> count = ParseArg<uint>(argv[4]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || !count.has_value() || *count == 0) return false;
		auto item = std::ranges::find_if(_peep_world.councils.items, [&](const CouncilItem &it) { return it.town == TownID(*id) && it.kind == *kind; });
		const bool counted = CouncilPaysPerRider(*kind) || IsCouncilRule(*kind);
		if (item == _peep_world.councils.items.end() || !counted) {
			IConsolePrint(CC_ERROR, "No train, workers or rule item of that kind in the town.");
			return true;
		}
		item->wanted = *count;
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "count") {
		if (argv.size() != 6) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		const std::optional<uint> count = ParseArg<uint>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !company.has_value() || !count.has_value()) return false;
		PeepCouncils &councils = _peep_world.councils;
		const std::pair<TownID, CompanyID> key{TownID(*id), *company};
		const auto add = [&count](uint32_t &to) { to = ClampTo<uint32_t>(static_cast<uint64_t>(to) + *count); };
		if (argv[3] == "night") {
			add(councils.events[key].night);
		} else if (argv[3] == "day") {
			add(councils.events[key].day);
		} else if (argv[3] == "pass") {
			add(councils.passes[key]);
		} else if (argv[3] == "stop") {
			add(councils.stops[key]);
		} else if (argv[3] == "diesel") {
			add(councils.bus_days[key].diesel);
		} else if (argv[3] == "clean") {
			add(councils.bus_days[key].clean);
		} else {
			return false;
		}
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "enter") {
		if (argv.size() != 4) return false;
		const std::optional<uint> vehicle = ParseArg<uint>(argv[2]);
		const std::optional<uint> id = ParseArg<uint>(argv[3]);
		if (!vehicle.has_value() || !id.has_value() || !Town::IsValidID(*id)) return false;
		const RoadVehicle *rv = RoadVehicle::GetIfValid(VehicleID(*vehicle));
		const TownZone *centre = TownOldCentre(TownID(*id));
		if (rv == nullptr || !rv->IsFrontEngine() || centre == nullptr || TileX(centre->area.tile) == 0) return false;
		const TileIndex inside = centre->area.tile;
		OnPeepCouncilRoadEntered(rv, TileAddXY(inside, -1, 0), inside);
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "riders") {
		if (argv.size() != 6) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		const std::optional<uint> count = ParseArg<uint>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || !company.has_value() || !count.has_value()) return false;
		auto item = std::ranges::find_if(_peep_world.councils.items, [&](const CouncilItem &it) { return it.town == TownID(*id) && it.kind == *kind; });
		if (item == _peep_world.councils.items.end() || *kind == CouncilKind::Waits || *kind == CouncilKind::Stop || *kind == CouncilKind::CleanCentre) {
			IConsolePrint(CC_ERROR, "No train, workers or trucks item of that kind in the town.");
			return true;
		}
		if (*kind == CouncilKind::Trucks) {
			_peep_world.councils.trucks[{TownID(*id), *company}] += *count;
		} else {
			item->riders[*company] += *count;
		}
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "pickups") {
		if (argv.size() != 5 && argv.size() != 6) return false;
		const std::optional<uint> station = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		const std::optional<uint> count = ParseArg<uint>(argv[4]);
		const std::optional<uint> minutes = argv.size() == 6 ? ParseArg<uint>(argv[5]) : std::optional<uint>(0);
		if (!station.has_value() || !Station::IsValidID(*station) || !company.has_value() || !count.has_value() || !minutes.has_value()) return false;
		const Station *st = Station::Get(*station);
		const uint waited = *minutes > 0 ? *count : 0;
		OnPeepCouncilBoarding(st->town->index, *company, st->index, *count, waited, static_cast<uint64_t>(waited) * *minutes);
		const auto kept = _peep_world.councils.boardings.find({st->index, *company});
		const uint32_t total = kept != _peep_world.councils.boardings.end() ? kept->second : 0;
		IConsolePrint(CC_INFO, "picked up {} at s{}, {} stop pickups there this month", *count, *station, total);
		return true;
	}
	if (argv[1] == "unmet") {
		if (argv.size() != 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<uint> months = ParseArg<uint>(argv[4]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || !months.has_value() || *months > UINT8_MAX) return false;
		auto item = std::ranges::find_if(_peep_world.councils.items, [&](const CouncilItem &it) { return it.town == TownID(*id) && it.kind == *kind; });
		if (item == _peep_world.councils.items.end()) {
			IConsolePrint(CC_ERROR, "No item of that kind in the town.");
			return true;
		}
		item->unmet = static_cast<uint8_t>(*months);
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "freight") {
		if (argv.size() != 5) return false;
		const std::optional<uint> station = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		const std::optional<uint> count = ParseArg<uint>(argv[4]);
		if (!station.has_value() || !Station::IsValidID(*station) || !company.has_value() || !count.has_value()) return false;
		CargoType cargo = INVALID_CARGO;
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			if (IsCargoInClass(cs->Index(), CargoClass::Passengers) || IsCargoInClass(cs->Index(), CargoClass::Mail)) continue;
			cargo = cs->Index();
			break;
		}
		if (!IsValidCargoType(cargo)) return false;
		const btree::btree_map<std::pair<TownID, CompanyID>, uint32_t> before = _peep_world.councils.freight;
		OnPeepCouncilFreight(StationID(*station), *company, cargo, *count);
		std::string towns;
		for (const auto &[key, units] : _peep_world.councils.freight) {
			const auto was = before.find(key);
			const uint32_t added = units - (was == before.end() ? 0 : was->second);
			if (added > 0) towns += fmt::format(" town {} +{}", key.first, added);
		}
		IConsolePrint(CC_INFO, "delivered {} freight at s{} of town {}, counted for{}", *count, *station, Station::Get(*station)->town->index, towns.empty() ? std::string(" no town") : towns);
		return true;
	}
	if (argv[1] == "forget") {
		if (argv.size() != 3) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		ForgetCouncilTown(TownID(*id));
		IConsolePrint(CC_INFO, "forgot town {} as its deletion does, {} council items left", *id, _peep_world.councils.items.size());
		return true;
	}
	if (argv[1] == "trip") {
		if (argv.size() != 7) return false;
		const std::optional<uint> from = ParseArg<uint>(argv[2]);
		const std::optional<uint> via = ParseArg<uint>(argv[3]);
		const std::optional<uint> to = ParseArg<uint>(argv[4]);
		const std::optional<CompanyID> company = CompanyArgument(argv[5]);
		const std::optional<uint> count = ParseArg<uint>(argv[6]);
		if (!from.has_value() || !via.has_value() || !to.has_value() || !company.has_value() || !count.has_value() || *count == 0 || *count > CargoPacket::MAX_COUNT) return false;
		if (!Station::IsValidID(*from) || !Station::IsValidID(*via) || !Station::IsValidID(*to)) return false;
		const Vehicle *front = nullptr;
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (v->type != VehicleType::Train || !v->IsPrimaryVehicle() || v->owner != *company) continue;
			front = v;
			break;
		}
		if (front == nullptr) {
			IConsolePrint(CC_ERROR, "The company runs no train.");
			return true;
		}
		if (!CargoPacket::CanAllocateItem()) return false;
		const Source source{Source::Invalid, SourceType::Industry};
		CargoPacket *cp = CargoPacket::Create(StationID(*from), static_cast<uint16_t>(*count), source);
		cp->SetPeepTrip({StationID(*from), StationID(*to)});
		OnPeepCouncilAlighted(cp, *count, StationID(*via), front, true);
		const bool counted = cp->IsCouncilCounted();
		OnPeepCouncilAlighted(cp, *count, StationID(*to), front, false);
		delete cp;
		IConsolePrint(CC_INFO, "trip of {} from s{} by train {} to s{}, changing trains there{}, on by train to s{}", *count, *from, front->index, *via, counted ? " and counted" : "", *to);
		return true;
	}
	if (argv[1] == "bid") {
		if (argv.size() != 6) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		const std::optional<uint64_t> sum = ParseArg<uint64_t>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || !company.has_value() || !sum.has_value() || *sum > INT64_MAX) return false;
		const Town *t = Town::Get(*id);
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::CouncilBid>::Do(DoCommandFlag::Execute, t->index, *kind, static_cast<int64_t>(*sum));
		});
		const auto item = std::ranges::find_if(PeepCouncilItemsOf(t->index), [&](const CouncilItem &it) { return it.kind == *kind; });
		const std::string refused = item == PeepCouncilItemsOf(t->index).end() ? std::string() : CouncilRefusalText(CouncilMayBid(t, *item, *company).refusal);
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "bid {} by c{} on {} {}: {}", *sum, company->base() + 1, t->index, CouncilKindName(*kind), CouncilResultText(result, refused));
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "close") {
		if (argv.size() != 4) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value()) return false;
		if (!ClosePeepCouncilTender(TownID(*id), *kind)) {
			IConsolePrint(CC_ERROR, "No open tender on that item.");
			return true;
		}
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "lobby") {
		if (argv.size() != 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || !company.has_value()) return false;
		const Town *t = Town::Get(*id);
		std::string refused;
		for (const CouncilLobbyOption &option : CouncilLobbyOptions(t)) {
			if (option.kind == *kind) refused = CouncilRefusalText(option.refusal);
		}
		const Money before = Company::Get(*company)->money;
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::CouncilLobby>::Do(DoCommandFlag::Execute, t->index, *kind);
		});
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "lobby {} for {} by c{}: {}, price {}, money {} -> {}", t->index, CouncilKindName(*kind), company->base() + 1,
				CouncilResultText(result, refused), result.GetCost(), before, Company::Get(*company)->money);
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "sponsor" && argv.size() == 6 && argv[3] == "industry") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		const std::optional<uint> type = ParseArg<uint>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !company.has_value() || !type.has_value() || *type > std::numeric_limits<uint16_t>::max()) return false;
		const Town *t = Town::Get(*id);
		const bool known_type = *type < NUM_INDUSTRYTYPES;
		TileIndex site = INVALID_TILE;
		const CouncilRefusal refusal = known_type ? CouncilIndustryRefusal(t, *company, static_cast<IndustryType>(*type), site) : CouncilRefusal{};
		const int64_t share = known_type ? CouncilIndustryShare(t, static_cast<IndustryType>(*type)) : 0;
		const Money fund_price = known_type ? IndustryFundingCost(static_cast<IndustryType>(*type)) : Money(0);
		const Money before = Company::Get(*company)->money;
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::CouncilSponsor>::Do(DoCommandFlag::Execute, t->index, CouncilSite::Industry, static_cast<uint16_t>(*type));
		});
		const std::string site_text = site == INVALID_TILE ? std::string("none") : fmt::format("{},{}", TileX(site), TileY(site));
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "sponsor {} industry type {} by c{}: {}, site {}, fund price {}, council share {}, price {}, money {} -> {}", t->index, *type,
				company->base() + 1, CouncilResultText(result, CouncilRefusalText(refusal)), site_text, fund_price, share,
				result.GetCost(), before, Company::Get(*company)->money);
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "sponsor_remove" && argv.size() == 4) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		const TownID town = TownID(*id);
		const auto cofunded = std::ranges::find_if(_peep_world.councils.sponsors, [&](const CouncilSponsorship &sponsorship) {
			return sponsorship.town == town && sponsorship.site == CouncilSite::Industry && Industry::IsValidID(sponsorship.industry);
		});
		if (cofunded == _peep_world.councils.sponsors.end()) {
			IConsolePrint(CC_ERROR, "No standing co-funded industry in that town.");
			return true;
		}
		Industry *ind = Industry::Get(cofunded->industry);
		if (argv[3] == "close") {
			ind->prod_level = PRODLEVEL_CLOSURE;
			IConsolePrint(CC_INFO, "sponsor_remove industry {}: the game closes it at month end", ind->index);
			return true;
		}
		const std::optional<CompanyID> company = argv[3] == "water" ? std::optional<CompanyID>(OWNER_WATER) : CompanyArgument(argv[3]);
		if (!company.has_value()) return false;
		const IndustryID industry = ind->index;
		const TileIndex tile = ind->location.tile;
		std::string money_before;
		for (const Company *c : Company::Iterate()) money_before += fmt::format(" c{}={}", c->index.base() + 1, c->money);
		AutoRestoreBackup bulldozer(_cheats.magic_bulldozer.value, true);
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
		});
		std::string money_after;
		for (const Company *c : Company::Iterate()) money_after += fmt::format(" c{}={}", c->index.base() + 1, c->money);
		const std::string remover = *company == OWNER_WATER ? std::string("water") : fmt::format("c{}", company->base() + 1);
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "sponsor_remove industry {} as {}: {}, industry {}, cost {}, money{} ->{}", industry, remover,
				result.Succeeded() ? "ok" : ErrorText(result), Industry::IsValidID(industry) ? "left" : "gone", result.GetCost(), money_before, money_after);
		PrintCouncil(Town::Get(town));
		return true;
	}
	if (argv[1] == "sponsor" && argv.size() == 6 && argv[3] == "district") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		const std::optional<uint> station = ParseArg<uint>(argv[5]);
		if (!id.has_value() || !Town::IsValidID(*id) || !company.has_value() || !station.has_value()) return false;
		if (*station > std::numeric_limits<uint16_t>::max()) return false;
		const Town *t = Town::Get(*id);
		TileIndex centre = INVALID_TILE;
		const CouncilRefusal refusal = CouncilDistrictRefusal(t, *company, Station::GetIfValid(*station), centre);
		const Money before = Company::Get(*company)->money;
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::CouncilSponsor>::Do(DoCommandFlag::Execute, t->index, CouncilSite::District, static_cast<uint16_t>(*station));
		});
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "sponsor {} district by station {} by c{}: {}, price {}, money {} -> {}", t->index, *station, company->base() + 1,
				CouncilResultText(result, CouncilRefusalText(refusal)), result.GetCost(), before, Company::Get(*company)->money);
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "sponsor") {
		if (argv.size() != 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilSite> site = ParseCouncilSite(argv[3]);
		const std::optional<CompanyID> company = CompanyArgument(argv[4]);
		if (!id.has_value() || !Town::IsValidID(*id) || !site.has_value() || !company.has_value()) return false;
		const Town *t = Town::Get(*id);
		std::string refused;
		for (const CouncilSponsorOption &option : CouncilSponsorOptions(t, *company)) {
			if (option.site == *site) refused = CouncilRefusalText(option.refusal);
		}
		const Money before = Company::Get(*company)->money;
		const CommandCost result = ExecuteCouncilCommandAs(*company, [&] {
			return Command<Commands::CouncilSponsor>::Do(DoCommandFlag::Execute, t->index, *site, 0);
		});
		IConsolePrint(result.Succeeded() ? CC_INFO : CC_ERROR, "sponsor {} {} by c{}: {}, price {}, money {} -> {}", t->index, CouncilSiteName(*site), company->base() + 1,
				CouncilResultText(result, refused), result.GetCost(), before, Company::Get(*company)->money);
		PrintCouncil(t);
		return true;
	}
	if (argv[1] == "fund") {
		if (argv.size() > 3) return false;
		const std::optional<uint> id = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (argv.size() == 3 && (!id.has_value() || !Industry::IsValidID(*id))) return false;
		PrintIndustryFundPrices(id.has_value() ? Industry::Get(*id) : nullptr);
		return true;
	}
	if (argv[1] == "grows" && argv.size() == 4 && (argv[3] == "on" || argv[3] == "off")) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		SetPeepGrowthTest(TownID(*id), argv[3] == "on");
		const Town *t = Town::Get(*id);
		IConsolePrint(CC_INFO, "grows {} {}: {}", *id, argv[3], PeepTownMayGrow(t) ? std::string("grows") : StrMakeValid(PeepGrowthCauseText(t), {}));
		return true;
	}
	if (argv[1] == "band" && argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		const Town *t = Town::Get(*id);
		const std::vector<TileIndex> sites = TownSatelliteRoadSites(t);
		std::string stops;
		for (const TileIndex tile : sites) {
			if (IsTestStopRoad(tile)) stops += fmt::format(" {},{}", TileX(tile), TileY(tile));
		}
		IConsolePrint(CC_INFO, "band {}: {} road sites, stop roads{}", *id, sites.size(), stops.empty() ? std::string(" none") : stops);
		return true;
	}
	if (argv[1] == "sponsor_age") {
		if (argv.size() != 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		const std::optional<uint> reviews = ParseArg<uint>(argv[4]);
		if (!id.has_value() || !Town::IsValidID(*id) || !company.has_value() || !reviews.has_value()) return false;
		if (!AgePeepCouncilSponsorship(TownID(*id), *company, *reviews)) {
			IConsolePrint(CC_ERROR, "No running sponsorship of that town by that company.");
			return true;
		}
		PrintCouncil(Town::Get(*id));
		return true;
	}
	if (argv[1] == "raise") {
		if (argv.size() < 4 || argv.size() > 5) return false;
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<CouncilKind> kind = ParseCouncilKind(argv[3]);
		const std::optional<uint> subject = argv.size() == 5 ? ParseArg<uint>(argv[4]) : std::nullopt;
		if (!id.has_value() || !Town::IsValidID(*id) || !kind.has_value() || (argv.size() == 5 && !subject.has_value())) return false;
		Town *t = Town::Get(*id);
		const CouncilItem *item = RaisePeepCouncilItem(t, *kind, subject);
		if (item == nullptr) {
			IConsolePrint(CC_ERROR, "{} raised no {} item: one is held, or nothing fits.", t->GetCachedName(), CouncilKindName(*kind));
			return true;
		}
		PrintCouncil(t);
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argv[1]);
	if (!id.has_value() || !Town::IsValidID(*id) || argv.size() > 3) return false;
	Town *t = Town::Get(*id);
	if (argv.size() == 3) {
		if (argv[2] != "review") return false;
		ReviewPeepCouncil(t);
	}
	PrintCouncil(t);
	return true;
}

/** List container homes and what their companies owe, or age them so the wait runs out sooner. */
static bool ConPeepsContainers(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "List each town's container homes: tile, residents waiting, peep days waited, the company owing for them (from 1, 0 for none) and its debt in rating points, "
				"then each company's displaced debt and stranding debt with the town, with each container's movers and the town they left. 'age <days>' adds peep days to every container, "
				"'towns' lists each town's centre and residents, 'homes' a town's homes nearest its centre, 'move' the town the residents of a town's first lived-in home would move to if it shed it, and the search from the town's centre behind it. 'reach' sets the minutes a shed home's people may ride to another town, on every side, unsaved. "
				"'sleeper' the sleeper town a town's growth would go to with the city workers a home there would take now, then the town's moves in and out, and every sent home still to fill. "
				"'cut' cuts a side street through a town's house as a boxed town does, single player only. "
				"Usage: 'peeps_containers [town | age <days> | towns | homes <town> <count> | move <town> | sleeper <town> | reach <minutes> | cut <town>]'.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "towns") {
		for (const Town *t : Town::Iterate()) IConsolePrint(CC_INFO, "towns,{},{}x{},residents {}", t->index, TileX(t->xy), TileY(t->xy), t->cache.population);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "homes") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint> count = ParseArg<uint>(argv[3]);
		if (!id.has_value() || !Town::IsValidID(*id) || !count.has_value()) return false;
		const Town *t = Town::Get(*id);
		std::vector<std::pair<uint, TileIndex>> homes;
		for (auto it = _peep_world.town_homes.lower_bound({t->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == t->index; ++it) {
			homes.emplace_back(DistanceManhattan(it->second, t->xy), it->second);
		}
		std::ranges::sort(homes);
		if (homes.size() > *count) homes.resize(*count);
		for (const auto &[distance, tile] : homes) {
			const PeepBuilding &building = _peep_world.buildings.find(tile)->second;
			const BuildingFlags size = HouseSpec::Get(GetHouseType(tile))->building_flags;
			IConsolePrint(CC_INFO, "home,{}x{},distance {},residents {},places {},tiles {}", TileX(tile), TileY(tile), distance, building.residents, building.places,
					size.Test(BuildingFlag::Size2x2) ? 4 : size.Any(BUILDING_HAS_2_TILES) ? 2 : 1);
		}
		return true;
	}
	if (argv.size() == 3 && argv[1] == "reach") {
		const std::optional<uint> minutes = ParseArg<uint>(argv[2]);
		if (!minutes.has_value() || *minutes == 0) return false;
		SetPeepMoveReachMinutes(*minutes);
		IConsolePrint(CC_INFO, "reach,{} minutes", *minutes);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "sleeper") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		const Town *t = Town::Get(*id);
		const PeepTownMoves moves = PeepTownMovesOf(t->index);
		IConsolePrint(CC_INFO, "sleeper,town {},residents {},{},moved in {},from {},riders {},moved out {},to {}", t->index, t->cache.population, PeepSleeperSearchText(t), moves.moved_in,
				moves.from == TownID::Invalid() ? -1 : static_cast<int>(moves.from.base()), moves.riders, moves.moved_out, moves.to == TownID::Invalid() ? -1 : static_cast<int>(moves.to.base()));
		for (const auto &[tile, city] : _peep_world.sent_homes) IConsolePrint(CC_INFO, "sent home,{}x{},town {},city {}", TileX(tile), TileY(tile), GetTownIndex(tile), city);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "move") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		const Town *t = Town::Get(*id);
		for (auto it = _peep_world.town_homes.lower_bound({t->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == t->index; ++it) {
			const PeepBuilding &building = _peep_world.buildings.find(it->second)->second;
			if (building.residents == 0 || IsContainerHome(it->second)) continue;
			const std::vector<uint32_t> residents = ListMembers(building.first_resident, &Peep::next_resident);
			const TownID to = PickMoveTown(t, residents);
			IConsolePrint(CC_INFO, "move,town {},home {}x{},residents {},to {},{}", t->index, TileX(it->second), TileY(it->second), residents.size(),
					to == TownID::Invalid() ? -1 : static_cast<int>(to.base()), PeepMoveSearchText(t));
			return true;
		}
		IConsolePrint(CC_INFO, "move,town {},no lived-in home", t->index);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "cut") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		if (_networking) {
			IConsolePrint(CC_ERROR, "peeps_containers cut works in single player only.");
			return true;
		}
		Town *t = Town::Get(*id);
		const uint32_t population = t->cache.population;
		const uint64_t displaced = _peep_trip_stats.residents_displaced;
		bool cut;
		{
			AutoRestoreBackup town_company(_current_company, OWNER_TOWN);
			cut = CutBoxedTownStreet(t);
		}
		IConsolePrint(CC_INFO, "cut,{},residents {} to {},displaced {}", cut ? "ok" : "none", population, t->cache.population, _peep_trip_stats.residents_displaced - displaced);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "age") {
		const std::optional<uint> days = ParseArg<uint>(argv[2]);
		if (!days.has_value()) return false;
		for (auto &[tile, container] : _peep_world.containers) container.days = static_cast<uint8_t>(std::min<uint>(container.days + *days, UINT8_MAX));
		return true;
	}
	std::optional<TownID> only;
	if (argv.size() > 1) {
		const std::optional<uint> id = ParseArg<uint>(argv[1]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		only = static_cast<TownID>(*id);
	}
	const auto company_number = [](CompanyID company) { return Company::IsValidID(company) ? company.base() + 1 : 0; };
	IConsolePrint(CC_INFO, "containers,total {},displaced {},moved {},built {},rehoused {},left {},sleeper steps {},sleeper movers {},sent homes {},full steps {}", _peep_world.containers.size(),
			_peep_trip_stats.residents_displaced, _peep_trip_stats.residents_moved, _peep_trip_stats.containers_built, _peep_trip_stats.residents_rehoused, _peep_trip_stats.displaced_left,
			_peep_trip_stats.sleeper_steps, _peep_trip_stats.sleeper_movers, _peep_world.sent_homes.size(), _peep_trip_stats.full_home_steps);
	std::optional<TownID> last;
	for (const auto &[town, tile] : _peep_world.town_containers) {
		if (only.has_value() && town != *only) continue;
		if (last != town) {
			const Town *t = Town::Get(town);
			IConsolePrint(CC_INFO, "town,{},residents {},owed {},grows {}", town, t->cache.population, PeepTownOwedHomes(town), PeepTownMayGrow(t) ? "yes" : "no");
			last = town;
		}
		const PeepContainer &container = _peep_world.containers.find(tile)->second;
		const PeepBuilding &building = _peep_world.buildings.find(tile)->second;
		uint movers = 0;
		TownID left = TownID::Invalid();
		for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) {
			const Peep &peep = _peep_world.peeps[index];
			if (!peep.moved || peep.family == town) continue;
			movers++;
			left = peep.family;
		}
		IConsolePrint(CC_INFO, "container,{}x{},occupants {},residents {},places {},days {},company {},debt {},movers {},from {}", TileX(tile), TileY(tile), container.occupants,
				building.residents, building.places, container.days, company_number(container.company), container.debt / 256, movers,
				left == TownID::Invalid() ? -1 : static_cast<int>(left.base()));
	}
	for (const auto &[key, debt] : _peep_world.displaced_debts) {
		if (only.has_value() && key.first != *only) continue;
		IConsolePrint(CC_INFO, "debt,town {},company {},displaced {},all {},rating {}", key.first, company_number(key.second), debt / 256, PeepStrandingDebt(key.first, key.second),
				Town::Get(key.first)->ratings[key.second]);
	}
	return true;
}

/* Groceries and food. */

/** The groceries of @p town, by work tile. */
static std::vector<TileIndex> TownGroceries(TownID town)
{
	std::vector<TileIndex> groceries;
	const auto &stores = _peep_world.town_stores;
	for (auto it = stores.lower_bound({town, TileIndex{0}}); it != stores.end() && it->first == town; ++it) groceries.push_back(it->second);
	return groceries;
}

/** The stores of @p town that keep a shelf of @p ware, by work tile. */
static std::vector<TileIndex> TownWareStores(TownID town, PeepWare ware)
{
	std::vector<TileIndex> stores;
	const auto &index = _peep_world.town_ware_shelves;
	for (auto it = index.lower_bound({town, ware, TileIndex{0}}); it != index.end() && std::get<0>(*it) == town && std::get<1>(*it) == ware; ++it) {
		stores.push_back(std::get<2>(*it));
	}
	return stores;
}

/** Deliver food or a ware straight to every store of a town that keeps it, as a station would, unless the store's intake for it is closed. */
static bool ConPeepsFeed(std::span<std::string_view> argv)
{
	if (argv.size() != 4 && argv.size() != 5) {
		IConsolePrint(CC_HELP, "Deliver food or a ware straight to each store of a town that keeps it, groceries and the eateries that take the food alike, as a station would, of a company (counted from 1) or of none. "
				"Usage: 'peeps_feed <town | all> <LABEL> <amount> [company]'.");
		return true;
	}
	const CargoType cargo = CargoOfLabel(argv[2]);
	const std::optional<uint16_t> amount = ParseArg<uint16_t>(argv[3]);
	if (!IsValidCargoType(cargo) || !amount.has_value()) return false;
	CompanyID company = CompanyID::Invalid();
	if (argv.size() == 5) {
		const std::optional<uint> number = ParseArg<uint>(argv[4]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
		company = Company::Get(*number - 1)->index;
	}
	uint64_t taken = 0;
	uint stores = 0;
	const std::optional<PeepWare> ware = PeepWareOf(cargo);
	const std::optional<PeepWare> meal_ware = PeepMealWareOf(cargo);
	const bool found = ForTownArgument(argv[1], [&](const Town *town) {
		std::vector<TileIndex> fed = ware.has_value() ? TownWareStores(town->index, *ware) : TownGroceries(town->index);
		/* A food goes to the eateries that take it, kitchens included, as well as to the groceries. */
		if (meal_ware.has_value()) std::ranges::copy(TownWareStores(town->index, *meal_ware), std::back_inserter(fed));
		for (const TileIndex store : fed) {
			taken += DeliverPeepStoreCargo(Industry::GetByTile(store), cargo, *amount, company);
			stores++;
		}
	});
	if (!found) return false;
	IConsolePrint(CC_INFO, "feed,{},{} stores,{} taken", argv[2], stores, taken);
	return true;
}

/** Each ware shelf of a town, or of every town with stock or an intake closed: its stock, its use, the days its stock and room last, its sales and whether its intake is closed. */
static bool ConPeepsWares(std::span<std::string_view> argv)
{
	static constexpr std::string_view WARE_NAMES[] = {"fuel", "clothes", "furniture", "household", "medicine", "wood", "steel", "glass",
			"meal bread", "meal dairy", "meal meat", "meal eggs", "meal bugs", "meal fish", "meal vegetables"};
	static constexpr std::string_view WARE_UNITS[] = {"L", "kg", "kg", "kg", "kg", "kg", "kg", "kg", "kg", "L", "kg", "kg", "kg", "kg", "kg"};
	static_assert(std::size(WARE_NAMES) == PEEP_WARES && std::size(WARE_UNITS) == PEEP_WARES);
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "List a town's ware shelves in resident-days: stock, the use a day (the store's share of the use by all residents, "
				"the next house's, or a kitchen's tasting meals) and the room, for the residents the store is built for or a kitchen's week of tastings, the days stock and room last at it, the sales pace and whether its intake is closed, marking a restaurant's kitchen shelves, or every town's with stock or an intake closed. Usage: 'peeps_wares <town | all>'.");
		return true;
	}
	const bool every = argv[1] == "all";
	return ForTownArgument(argv[1], [&](const Town *town) {
		const uint32_t shoppers = PeepWareShoppers(town);
		std::string none;
		std::vector<std::string> lines;
		bool busy = false;
		for (uint w = 0; w < PEEP_WARES; w++) {
			const PeepWare ware = static_cast<PeepWare>(w);
			const std::vector<TileIndex> stores = TownWareStores(town->index, ware);
			if (stores.empty()) {
				none += fmt::format(" {}", WARE_NAMES[w]);
				continue;
			}
			for (const TileIndex tile : stores) {
				const PeepShelf &shelf = _peep_world.ware_shelves.find({tile, ware})->second;
				const Industry *industry = Industry::GetByTile(tile);
				const double use = static_cast<double>(shelf.use) / PEEP_FOOD_DAY;
				const auto days = [&](uint64_t resident_days) { return use > 0 ? fmt::format("{:.1f}", resident_days / use) : std::string("-"); };
				const uint64_t stock = shelf.stock / PEEP_FOOD_DAY;
				const uint64_t room = PeepShelfWarehouse(shelf, industry->type, PeepWareShelfGoods(industry, ware), PeepWareDays(ware)) / PEEP_FOOD_DAY;
				const double amount = static_cast<double>(shelf.stock) * PeepWareGramsPerHead(ware) / PEEP_FOOD_DAY / 1000;
				if (shelf.stock > 0 || shelf.closed) busy = true;
				const std::string medicine = ware == PeepWare::Medicine ? fmt::format(",held {},{}", shelf.held ? "yes" : "no", IsPeepStoreGrey(industry) ? "grey" : "lit") : std::string{};
				const std::string_view kitchen = IsPeepKitchenWare(industry, ware) ? ",kitchen" : "";
				lines.push_back(fmt::format("ware,town {},{},industry {},{},stock {} ({:.1f} {}),use {:.1f} a day,{} days,room {} ({} days),sold {},{}{}{}", town->index, WARE_NAMES[w],
						industry->index, GetString(GetIndustrySpec(industry->type)->name), stock, amount, WARE_UNITS[w], use, days(stock), room, days(room),
						shelf.sales / PEEP_FOOD_DAY, shelf.closed ? "shut" : "open", medicine, kitchen));
			}
		}
		if (every && !busy) return;
		IConsolePrint(CC_INFO, "wares,town {},{},residents {},founding {},shoppers {},no store for{}", town->index, town->GetCachedName(), town->cache.population, town->peep_founding, shoppers,
				none.empty() ? std::string(" -") : none);
		for (const std::string &line : lines) IConsolePrint(CC_INFO, "{}", line);
	});
}

/** One power station's coal, room, intake and the towns that wanted its coal at the last pass, with what each burned and its share of the town's need. */
static void PrintPowerStation(const Industry *industry)
{
	const size_t input = *PeepPowerInput(industry);
	const PeepCrew *crew = PeepIndustryCrew(industry->index);
	const std::optional<PeepStockView> view = PeepIndustryStock(industry, input);
	auto station = _peep_world.power_stations.find(industry->index);
	const uint32_t credit = station != _peep_world.power_stations.end() ? station->second.credit : 0;
	uint64_t burned = 0;
	if (station != _peep_world.power_stations.end()) {
		for (const PeepPowerTown &town : station->second.towns) burned += town.burned;
	}
	/* The stations that can bring it coal, each with its owner numbered from 1 as the companies command does. */
	std::string close_by;
	for (const Station *st : industry->stations_near) close_by += fmt::format(" {}:{}", st->index, st->owner.base() + 1);
	const auto &coal = industry->Accepted()[input];
	const double units = CargoSpec::Get(coal.cargo)->UnitsPerBaseUnit();
	IConsolePrint(CC_INFO, "power,industry {},{},at {} {},coal {:.1f} t,credit {} kg,burned {:.3f} t,wanted {:.3f} t,room {:.1f} t,{},crew output {},towns {},stations{}", industry->index,
			GetString(GetIndustrySpec(industry->type)->name), TileX(crew->tile), TileY(crew->tile), coal.waiting / units, credit, burned / 1000.0,
			PeepPowerWanted(industry) / 1000.0, view->warehouse / units, view->closed ? "shut" : "open", crew->output, station != _peep_world.power_stations.end() ? station->second.towns.size() : 0,
			close_by.empty() ? std::string(" none") : close_by);
	if (station == _peep_world.power_stations.end()) return;
	for (const PeepPowerTown &entry : station->second.towns) {
		const Town *town = Town::Get(entry.town);
		const TownPower power = PeepTownPower(entry.town);
		const std::string share = power.need > 0 ? fmt::format("{}% of its need", static_cast<uint64_t>(entry.burned) * 100 / power.need) : std::string("asked before everyone burned");
		IConsolePrint(CC_INFO, "power,industry {},town {},{},distance {},{:.3f} t,wanted {:.3f} t,{}", industry->index, entry.town, town->GetCachedName(),
				DistanceManhattan(crew->tile, town->xy), entry.burned / 1000.0, entry.wanted / 1000.0, share);
	}
}

/**
 * One town's need of power and what it got, its share as the needs loop reads it, whether it waits, its growth cause row, the station its Power row
 * names, then each power station it draws from with what it gave the town. Game state only, so a sync test can log it, and `peeps_news town` prints the power news.
 */
static void PrintTownPower(const Town *town)
{
	const TownPower power = PeepTownPower(town->index);
	const TownPower growth_power = PeepTownGrowthPower(town);
	const std::optional<uint> share = PeepTownPowerShare(town);
	const std::string growth = PeepTownMayGrow(town) ? std::string("grows") : StrMakeValid(PeepGrowthCauseText(town), {});
	const std::optional<PeepPowerFeeder> feeder = PeepTownPowerFeeder(town);
	IConsolePrint(CC_INFO, "power,town {},{},residents {},founding {},need {:.3f} t,got {:.3f} t,growth need {:.3f} t,growth got {:.3f} t,share {},waits {},empty homes {},row '{}',feeder {}",
			town->index, town->GetCachedName(), town->cache.population, town->peep_founding, power.need / 1000.0, power.got / 1000.0, growth_power.need / 1000.0,
			growth_power.got / 1000.0, share.has_value() ? fmt::format("{}", *share) : std::string("none"), PeepTownWaitsForPower(town), PeepTownEmptyHomes(town->index), growth,
			feeder.has_value() ? fmt::format("{}", feeder->industry) : std::string("none"));
	for (const auto &[distance, id] : PeepTownPowerStations(town->xy)) {
		const Industry *industry = Industry::Get(id);
		auto station = _peep_world.power_stations.find(id);
		uint32_t given = 0;
		uint32_t wanted = 0;
		if (station != _peep_world.power_stations.end()) {
			for (const PeepPowerTown &entry : station->second.towns) {
				if (entry.town != town->index) continue;
				given = entry.burned;
				wanted = entry.wanted;
			}
		}
		const auto &coal = industry->Accepted()[*PeepPowerInput(industry)];
		IConsolePrint(CC_INFO, "power,town {},industry {},{},distance {},coal {:.1f} t,gave {:.3f} t,wanted {:.3f} t", town->index, id, GetString(GetIndustrySpec(industry->type)->name), distance,
				static_cast<double>(coal.waiting) / CargoSpec::Get(coal.cargo)->UnitsPerBaseUnit(), given / 1000.0, wanted / 1000.0);
	}
}

/** The power pass's record for the test scripts, and coal for power stations delivered as a station would, which works in a network game. */
static bool ConPeepsPower(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Show power stations and the towns that wanted their coal at the last daily pass, a town's need, share, growth row, news state, the station its Power row names and the stations it draws from, "
				"or every town past its founding size, deliver coal to a power station or every one as a station would, set its stock with no delivery counted, close one, or run the pass now. "
				"Feed, stock, close and pass change the game only where they run, so in a network game every side runs them on the same tick. "
				"Usage: 'peeps_power <industry | all | town <id> | towns | feed <industry | all> <amount> | stock <industry | all> <amount> | close <industry> | pass>'.");
		return true;
	}
	if (argv[1] == "towns") {
		for (const auto &[id, power] : _peep_world.town_power) PrintTownPower(Town::Get(id));
		return true;
	}
	if (argv[1] == "town" && argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		PrintTownPower(Town::Get(*id));
		return true;
	}
	if (argv[1] == "pass") {
		/* Pools surveyed earlier this tick miss what the test just built. */
		_peep_world.coal_pools_tick.reset();
		UpdatePeepPower();
		IConsolePrint(CC_INFO, "power,pass,{:.1f} us", _peep_tick_stats.power_us);
		return true;
	}
	if (argv[1] == "close" && argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const Industry *industry = id.has_value() ? Industry::GetIfValid(*id) : nullptr;
		if (industry == nullptr || !PeepPowerInput(industry).has_value()) return false;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		/* Only the scenario editor or this cheat clears an industry, as closing one would. */
		AutoRestoreBackup bulldozer(_cheats.magic_bulldozer.value, true);
		/* The work tile is the industry's own, where a layout's north corner can be land outside it. */
		const CommandCost cleared = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, PeepIndustryCrew(industry->index)->tile);
		IConsolePrint(CC_INFO, "power,close,industry {},{}", *id, cleared.Succeeded() && !Industry::IsValidID(*id) ? "closed" : "failed");
		return true;
	}
	const bool feed = argv[1] == "feed";
	const bool set_stock = argv[1] == "stock";
	if ((feed || set_stock) && argv.size() != 4) return false;
	const std::string_view which = feed || set_stock ? argv[2] : argv[1];
	const std::optional<uint> amount = feed || set_stock ? ParseArg<uint>(argv[3]) : std::optional<uint>{0};
	if (!amount.has_value() || *amount > 0xFFFF) return false;
	std::vector<Industry *> stations;
	if (which == "all") {
		for (const auto &[id, crew] : _peep_world.crews) {
			if (PeepPowerInput(Industry::Get(id)).has_value()) stations.push_back(Industry::Get(id));
		}
	} else {
		const std::optional<uint> id = ParseArg<uint>(which);
		Industry *industry = id.has_value() ? Industry::GetIfValid(*id) : nullptr;
		if (industry == nullptr || !PeepPowerInput(industry).has_value()) return false;
		stations.push_back(industry);
	}
	for (Industry *industry : stations) {
		const size_t input = *PeepPowerInput(industry);
		auto &accepted = industry->Accepted()[input];
		if (set_stock) {
			accepted.waiting = static_cast<uint16_t>(*amount);
			SetWindowDirty(WindowClass::IndustryView, industry->index);
			IConsolePrint(CC_INFO, "power,stock,industry {},{}", industry->index, accepted.waiting);
			continue;
		}
		if (!feed) {
			PrintPowerStation(industry);
			continue;
		}
		if (PeepIndustryRefusals(industry).Test(accepted.cargo)) {
			IConsolePrint(CC_INFO, "power,feed,industry {},refused", industry->index);
			continue;
		}
		const uint taken = std::min(*amount, PeepIndustryRoom(industry, input));
		accepted.waiting += taken;
		accepted.GetOrCreateHistory()[THIS_MONTH].accepted += taken;
		OnPeepIndustryDelivery(industry, input, taken, CompanyID::Invalid());
		IConsolePrint(CC_INFO, "power,feed,industry {},{} taken", industry->index, taken);
	}
	return true;
}

/** Throw out a grocery's stock of one food or of every food as if it spoiled, or that of every grocery of a town. */
static bool ConPeepsSpoil(std::span<std::string_view> argv)
{
	static constexpr std::string_view FOOD_NAMES[] = {"bread", "milk", "protein", "vegetables"};
	static_assert(std::size(FOOD_NAMES) == PEEP_FOODS);
	const bool eatery = argv.size() > 1 && argv[1] == "eatery";
	if (eatery ? argv.size() != 4 : argv.size() != 3 && !(argv.size() == 4 && argv[1] == "town")) {
		IConsolePrint(CC_HELP, "Throw out a grocery's stock of a food as if it spoiled, or that of every grocery of a town, or with medicine every clinic's of a town, or with 'eatery' a café's or "
				"restaurant's shelf of one meal food. Usage: 'peeps_spoil <industry | town <id>> <bread | milk | protein | vegetables | all | medicine>' or "
				"'peeps_spoil eatery <industry> <bread | dairy | meat | eggs | bugs | fish | vegetables>'.");
		return true;
	}
	if (eatery) {
		static constexpr std::string_view MEAL_NAMES[] = {"bread", "dairy", "meat", "eggs", "bugs", "fish", "vegetables"};
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Industry::IsValidID(*id)) return false;
		const auto crew = _peep_world.crews.find(Industry::Get(*id)->index);
		const auto meal = std::ranges::find(MEAL_NAMES, argv[3]);
		if (crew == _peep_world.crews.end() || meal == std::end(MEAL_NAMES)) return false;
		const PeepWare ware = static_cast<PeepWare>(to_underlying(PEEP_FIRST_MEAL_WARE) + (meal - std::begin(MEAL_NAMES)));
		IConsolePrint(CC_INFO, "spoil,eatery {},{},{}", *id, argv[3], SpoilPeepMealShelf(crew->second.tile, ware) ? "spoiled" : "no shelf");
		return true;
	}
	const std::string_view food_arg = argv.back();
	if (food_arg == "medicine") {
		const std::optional<uint> id = argv.size() == 4 ? ParseArg<uint>(argv[2]) : std::nullopt;
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		uint spoiled = 0;
		for (const TileIndex clinic : TownWareStores(Town::Get(*id)->index, PeepWare::Medicine)) spoiled += SpoilPeepMedicine(clinic) ? 1 : 0;
		IConsolePrint(CC_INFO, "spoil,medicine,{} shelves", spoiled);
		return true;
	}
	PeepFoods foods{};
	for (uint food = 0; food < PEEP_FOODS; food++) {
		if (food_arg == "all" || food_arg == FOOD_NAMES[food]) foods.Set(static_cast<PeepFood>(food));
	}
	if (foods.None()) return false;
	std::vector<const Industry *> groceries;
	if (argv.size() == 4) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		for (const TileIndex grocery : TownGroceries(Town::Get(*id)->index)) groceries.push_back(Industry::GetByTile(grocery));
	} else {
		const std::optional<uint> id = ParseArg<uint>(argv[1]);
		if (!id.has_value() || !Industry::IsValidID(*id)) return false;
		groceries.push_back(Industry::Get(*id));
	}
	uint spoiled = 0;
	for (const Industry *industry : groceries) {
		for (uint food = 0; food < PEEP_FOODS; food++) {
			if (foods.Test(static_cast<PeepFood>(food)) && SpoilPeepShelf(industry, static_cast<PeepFood>(food))) spoiled++;
		}
	}
	IConsolePrint(CC_INFO, "spoil,{},{} shelves", food_arg, spoiled);
	return true;
}

/** Each grocery of a town and its shelves, in resident-days, or without a town the biggest towns' food figures. */
static bool ConPeepsStore(std::span<std::string_view> argv)
{
	if (argv.empty() || argv.size() > 3) {
		IConsolePrint(CC_HELP, "Print a town's groceries and their shelves in resident-days (stock/use a day/sales a day/room), each town's part of that use, with its shopping misses, the food figures of 10 towns from a population rank, "
				"or of the towns whose Shops share is under 75%. Usage: 'peeps_store [town | rank <first> | short]'.");
		return true;
	}
	static constexpr std::array<PeepRideKind, 1> SHOPS = {PeepRideKind::Shop};
	const auto print_town = [](const Town *town) {
		const uint shopping = PeepKindShare(town->index, PeepRideKind::Shop, PEEP_NEEDS);
		/* The foods a grocery of the town held and ran out of, by initial, then 'all' when one that held food holds none. */
		std::string ran_out;
		for (uint food = 0; food < PEEP_FOODS; food++) ran_out += PeepTownRanOut(town->index, static_cast<PeepFood>(food)) ? "bmpv"[food] : '-';
		if (PeepTownRanOut(town->index, std::nullopt)) ran_out += " all";
		IConsolePrint(CC_INFO, "store,town {},residents {},founding {},houses {},needs {},shopping {},has food {},ran out {},grows {},groceries {},rated {},{}", town->index,
				town->cache.population, town->peep_founding, town->cache.num_houses, PeepRideShare(town->index, PEEP_NEEDS), shopping, PeepTownHasFood(town->index),
				ran_out, PeepTownMayGrow(town), TownGroceries(town->index).size(), Company::IsValidID(_local_company) && town->have_ratings.Test(_local_company),
				PeepCauseText(town->index, SHOPS));
	};
	if (argv.size() == 2 && argv[1] == "short") {
		uint count = 0;
		for (const Town *town : TownsByResidents()) {
			if (PeepKindShare(town->index, PeepRideKind::Shop, PEEP_NEEDS) >= PEEP_GROW_NEEDS || !PeepTopMiss(town->index, SHOPS).has_value()) continue;
			if (count++ < 20) print_town(town);
		}
		IConsolePrint(CC_INFO, "store,{} towns with a Shops share under 75%", count);
		return true;
	}
	if (argv.size() == 1 || argv[1] == "rank") {
		const std::vector<const Town *> towns = TownsByResidents();
		const size_t first = argv.size() == 3 ? ParseArg<uint>(argv[2]).value_or(0) : 0;
		for (size_t i = first; i < std::min<size_t>(towns.size(), first + 10); i++) print_town(towns[i]);
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argv[1]);
	if (!id.has_value() || !Town::IsValidID(*id)) return false;
	print_town(Town::Get(*id));
	/* The shopping misses the cause row weighs, in trips: the ride and food sums, then each reason and the town it names. Each ride reason weighs against the food sum. */
	uint64_t rides = 0;
	uint64_t foods = 0;
	std::string reasons;
	const TownID town = Town::Get(*id)->index;
	const auto &misses = _peep_world.misses;
	const PeepMissKey first_shop{town, PeepRideKind::Shop, PeepMiss{}, TownID::Begin(), PeepMissPlace{0}, PeepMissPlace{0}};
	for (auto it = misses.lower_bound(first_shop); it != misses.end() && std::get<0>(it->first) == town && std::get<1>(it->first) == PeepRideKind::Shop; ++it) {
		const PeepMiss miss = std::get<2>(it->first);
		const TownID subject = std::get<3>(it->first);
		if (subject == TownID::Invalid()) continue;
		(IsFoodMiss(miss) ? foods : rides) += it->second;
		reasons += fmt::format(",{} {} {:.1f}", MISS_LABELS[to_underlying(miss)], subject, it->second / 256.0);
	}
	IConsolePrint(CC_INFO, "store,misses,rides {:.1f},foods {:.1f}{}", rides / 256.0, foods / 256.0, reasons);
	for (const TileIndex grocery : TownGroceries(town)) {
		std::string shelves;
		const IndustryType type = Industry::GetByTile(grocery)->type;
		for (const PeepShelf &shelf : _peep_world.stores.find(grocery)->second.shelves) {
			shelves += fmt::format(",{}/{}/{}/{}{}{}", shelf.stock / PEEP_FOOD_DAY, shelf.use / PEEP_FOOD_DAY, shelf.sales / PEEP_FOOD_DAY, PeepShelfWarehouse(shelf, type, PeepShelfGoods::Food, PeepFoodShelfDays()) / PEEP_FOOD_DAY,
					shelf.closed ? " shut" : "", shelf.held ? "" : " never");
		}
		/* Each town's part of its use, other towns' homes included. */
		std::string parts;
		for (const auto &[key, part] : _peep_world.grocery_parts) {
			if (key.second == grocery) parts += fmt::format(" {}:{}", key.first, part / PEEP_FOOD_DAY);
		}
		const Industry *industry = Industry::GetByTile(grocery);
		IConsolePrint(CC_INFO, "store,{}x{},industry {},{}{}{},use by town{}", TileX(grocery), TileY(grocery), industry->index, GetString(GetIndustrySpec(industry->type)->name), shelves,
				IsPeepStoreGrey(industry) ? ",grey" : "", parts.empty() ? " none" : parts);
	}
	return true;
}

/** A restaurant's draws flag and what its kitchen lacks now, as a tail of its eatery line, or nothing for a café or village shop. */
static std::string RestaurantState(const Industry *industry)
{
	static constexpr std::string_view FOOD_NAMES[] = {"bread", "dairy", "meat", "eggs", "bugs", "fish", "vegetables"};
	const auto crew = _peep_world.crews.find(industry->index);
	if (crew == _peep_world.crews.end()) return {};
	for (const PeepRestaurantView &view : PeepTownRestaurants(industry->town->index)) {
		if (view.tile != crew->second.tile) continue;
		std::string state = view.draws ? ",draws" : "";
		if (!view.stocked) return state + ",no food yet";
		if (view.full) return state + ",lacks none";
		state += ",lacks";
		for (uint food = 0; food < PEEP_MEAL_KINDS; food++) {
			if (HasBit(view.staples_missing, food)) fmt::format_to(std::back_inserter(state), " {}", FOOD_NAMES[food]);
		}
		if (view.proteins_short > 0) fmt::format_to(std::back_inserter(state), " {} proteins", view.proteins_short);
		return state;
	}
	return {};
}

/** The menu and kitchen foods of a café or restaurant, in the order it takes them, and the foods made near its town, or nothing for another store. Its own line, so a script reading store lines needs no change. */
static std::string EateryFoods(const Industry *industry)
{
	static constexpr std::string_view FOOD_NAMES[] = {"bread", "dairy", "meat", "eggs", "bugs", "fish", "vegetables"};
	static_assert(std::size(FOOD_NAMES) == PEEP_WARES - to_underlying(PEEP_FIRST_MEAL_WARE));
	const PeepStoreKinds kinds = PeepStoreKindsOf(industry->type);
	if (!kinds.Test(PeepStoreKind::Restaurant) || kinds.Test(PeepStoreKind::Grocery)) return {};
	const auto name = [&](PeepWare ware) { return FOOD_NAMES[to_underlying(ware) - to_underlying(PEEP_FIRST_MEAL_WARE)]; };
	std::array<std::string, 3> lists{};
	for (const auto &a : industry->Accepted()) {
		const std::optional<PeepWare> ware = PeepMealWareOf(a.cargo);
		if (!ware.has_value()) continue;
		std::string &list = lists[IsPeepKitchenWare(industry, *ware) ? 1 : 0];
		fmt::format_to(std::back_inserter(list), "{}{}", list.empty() ? "" : "/", name(*ware));
	}
	for (const PeepWare ware : PeepLocalMealFoods(industry->town).IterateSetBits()) fmt::format_to(std::back_inserter(lists[2]), "{}{}", lists[2].empty() ? "" : "/", name(ware));
	const auto shown = [](const std::string &list) { return list.empty() ? std::string_view{"none"} : std::string_view{list}; };
	return fmt::format("eatery,{},menu {},kitchen {},local {}{}", industry->index, shown(lists[0]), shown(lists[1]), shown(lists[2]), RestaurantState(industry));
}

/** Each store industry of a town, or of every town, with what the town has and is due. */
static bool ConPeepsStores(std::span<std::string_view> argv)
{
	if (argv.size() != 2 && !(argv.size() == 3 && argv[1] == "close") && !(argv.size() >= 4 && argv.size() <= 5 && argv[1] == "due")) {
		IConsolePrint(CC_HELP, "List a town's stores with their type, north tile, founder and grey state, an eatery line under each café or restaurant with its menu, kitchen and the foods made near its town, then for a restaurant ',draws' while it draws visitors and what its kitchen lacks now ('lacks none', 'lacks <foods> <n> proteins' or 'no food yet'), and its standing and due counts, or close a store industry as its "
				"closure would, or list the store kinds and looks a town would be short of at <residents> and [jobs] (default its own), furthest behind first. "
				"Usage: 'peeps_stores <town | all | close <industry> | due <town> <residents> [jobs]>'.");
		return true;
	}
	if (argv.size() >= 4 && argv[1] == "due") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<uint32_t> residents = ParseArg<uint32_t>(argv[3]);
		Town *town = id.has_value() ? Town::GetIfValid(*id) : nullptr;
		if (town == nullptr || !residents.has_value()) return false;
		const std::optional<uint32_t> jobs = argv.size() == 5 ? ParseArg<uint32_t>(argv[4]) : PeepTownJobs(town->index);
		if (!jobs.has_value()) return false;
		AutoRestoreBackup population(town->cache.population, *residents);
		std::string slots;
		for (const PeepStoreSlot &slot : PeepStoresDue(town, *jobs)) {
			const std::string_view look = slot.look == PeepStoreLook::Town ? "town" : slot.look == PeepStoreLook::City ? "city" : "village";
			fmt::format_to(std::back_inserter(slots), ",{}/{}", PeepStoreKindLabel(slot.kind), look);
		}
		IConsolePrint(CC_INFO, "stores,due,town {},residents {},jobs {},churches {}{}", town->index, *residents, *jobs, town->church_count, slots);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "close") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const Industry *industry = id.has_value() ? Industry::GetIfValid(*id) : nullptr;
		const PeepCrew *crew = industry != nullptr ? PeepIndustryCrew(industry->index) : nullptr;
		if (crew == nullptr) return false;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		AutoRestoreBackup bulldozer(_cheats.magic_bulldozer.value, true);
		const CommandCost cleared = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, crew->tile);
		IConsolePrint(CC_INFO, "stores,close,industry {},{}", *id, cleared.Succeeded() && !Industry::IsValidID(*id) ? "closed" : "failed");
		return true;
	}
	const std::vector<uint32_t> town_jobs = PeepJobsByTown();
	return ForTownArgument(argv[1], [&](const Town *town) {
		const auto [standing, missing] = PeepStoreTotals(town, town_jobs[town->index.base()]);
		IConsolePrint(CC_INFO, "stores,town {},residents {},standing {},due {}", town->index, town->cache.population, standing, missing);
		for (const IndustryLocationCacheEntry &entry : town->industry_cache) {
			if (!IsPeepStoreType(entry.type)) continue;
			const Industry *industry = Industry::Get(entry.id);
			const std::string founder = Company::IsValidID(industry->founder) ? fmt::format("company {}", industry->founder.base() + 1) : std::string("town");
			IConsolePrint(CC_INFO, "store,{},type {},{},at {}x{},founder {},town {}{}", industry->index, industry->type, GetString(GetIndustrySpec(industry->type)->name),
					TileX(industry->location.tile), TileY(industry->location.tile), founder, town->index, IsPeepStoreGrey(industry) ? ",grey" : "");
			const std::string foods = EateryFoods(industry);
			if (!foods.empty()) IConsolePrint(CC_INFO, "{}", foods);
		}
	});
}

/** A town's Restaurants list rows, with the pull its drawing restaurants make and the tourist demand and tasting meals it has. */
static bool ConPeepsRestaurants(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Print a town's Restaurants list rows as its Needs window shows them, or every town's, each town headed by its restaurants drawing visitors, their share of its "
				"tourist pull in 65536ths, the tourist demand into it as summed tour choice weights and its tasting meals eaten. Each row ends with its tiles' "
				"animation frames, 1 while it draws. Usage: 'peeps_restaurants <town | all>'.");
		return true;
	}
	return ForTownArgument(argv[1], [](const Town *town) {
		const std::vector<PeepRestaurantRow> rows = PeepRestaurantRows(town);
		uint64_t demand = 0;
		uint64_t choices = 0;
		for (const auto &[station, table] : _peep_world.tour_tables) {
			for (const TourChoice &choice : table) {
				if (choice.town != town->index) continue;
				demand += choice.weight;
				choices++;
			}
		}
		const auto tastings = _peep_trip_stats.town_tastings.find(town->index);
		IConsolePrint(CC_INFO, "restaurants,town {},{},drawing {},pull share {},tour demand {} in {} choices,tastings {},rows {}", town->index, town->GetCachedName(),
				PeepTownDrawingRestaurants(town->index), PeepRestaurantPullShare(town->index), demand, choices,
				tastings == _peep_trip_stats.town_tastings.end() ? 0 : tastings->second, rows.size());
		for (const PeepRestaurantRow &row : rows) {
			const Industry *industry = Industry::GetByTile(row.tile);
			std::string frames;
			for (const TileIndex tile : industry->location) {
				if (industry->TileBelongsToIndustry(tile)) fmt::format_to(std::back_inserter(frames), " {}x{}={}", TileX(tile), TileY(tile), GetAnimationFrame(tile));
			}
			IConsolePrint(CC_INFO, "restaurant,town {},at {}x{},{},{},{},frames{}", town->index, TileX(row.tile), TileY(row.tile), StrMakeValid(row.place, {}),
					StrMakeValid(row.menu, {}), StrMakeValid(row.state, {}), frames);
		}
	});
}

/** Tiles a test tries for a store, nearest @p centre first, up to @p radius out. */
static std::vector<TileIndex> SpiralTiles(TileIndex centre, int radius)
{
	std::vector<TileIndex> tiles;
	for (int r = 0; r <= radius; r++) {
		for (int dy = -r; dy <= r; dy++) {
			for (int dx = -r; dx <= r; dx++) {
				if (std::abs(dx) != r && std::abs(dy) != r) continue;
				const TileIndex tile = TileAddWrap(centre, dx, dy);
				if (tile != INVALID_TILE) tiles.push_back(tile);
			}
		}
	}
	return tiles;
}

/**
 * A company founds a store as a player would: at a tile, at the first tile round a town that takes it, or at the first clear tile
 * 30 tiles or more from every town, which must be refused. Prints the refusals by reason.
 */
static bool ConPeepsFoundStore(std::span<std::string_view> argv)
{
	if (argv.size() < 4 || argv.size() > 6) {
		IConsolePrint(CC_HELP, "Found a store of an industry type as a company, numbered from 1, at a tile, near a tile, round a town, or away from every town. "
				"Usage: 'peeps_foundstore <company> <type> <x> <y>', 'peeps_foundstore <company> <type> near <x> <y>', 'peeps_foundstore <company> <type> town <town>' "
				"or 'peeps_foundstore <company> <type> wild'.");
		return true;
	}
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	const std::optional<uint> type = ParseArg<uint>(argv[2]);
	if (!company.has_value() || !type.has_value() || *type >= NUM_INDUSTRYTYPES) return false;
	std::vector<TileIndex> tiles;
	if (argv.size() == 5 && argv[3] == "town") {
		const std::optional<uint> town = ParseArg<uint>(argv[4]);
		if (!town.has_value() || !Town::IsValidID(*town)) return false;
		tiles = SpiralTiles(Town::Get(*town)->xy, 20);
	} else if (argv.size() == 4 && argv[3] == "wild") {
		for (const TileIndex tile : SpiralTiles(TileXY(Map::SizeX() / 2, Map::SizeY() / 2), Map::SizeX() / 2)) {
			const Town *nearest = CalcClosestTownFromTile(tile);
			if (!IsTileType(tile, TileType::Clear) || GetTileSlope(tile) != SLOPE_FLAT || (nearest != nullptr && DistanceManhattan(tile, nearest->xy) < 30)) continue;
			tiles.push_back(tile);
			break;
		}
	} else if (argv.size() == 5 || (argv.size() == 6 && argv[3] == "near")) {
		const bool close_by = argv.size() == 6;
		const std::optional<uint> x = ParseArg<uint>(argv[close_by ? 4 : 3]);
		const std::optional<uint> y = ParseArg<uint>(argv[close_by ? 5 : 4]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		if (close_by) {
			tiles = SpiralTiles(TileXY(*x, *y), 8);
		} else {
			tiles.push_back(TileXY(*x, *y));
		}
	} else {
		return false;
	}
	btree::btree_set<IndustryID> before;
	for (const Industry *ind : Industry::Iterate()) before.insert(ind->index);
	const ActAs acting(*company);
	std::map<std::string, uint> refusals;
	for (const TileIndex tile : tiles) {
		const CommandCost ret = Command<Commands::BuildIndustry>::Do({DoCommandFlag::Execute}, tile, static_cast<IndustryType>(*type), ANY_INDUSTRY_LAYOUT, false, Random());
		if (ret.Failed()) {
			refusals[ErrorText(ret)]++;
			continue;
		}
		for (const Industry *ind : Industry::Iterate()) {
			if (before.contains(ind->index)) continue;
			IConsolePrint(CC_INFO, "foundstore,ok,industry {},at {}x{},town {},cost {}", ind->index, TileX(ind->location.tile), TileY(ind->location.tile), ind->town->index, ret.GetCost());
		}
		break;
	}
	for (const auto &[reason, count] : refusals) IConsolePrint(CC_INFO, "foundstore,refused {},{}", count, reason);
	return true;
}

/** A company clears a tile as a player would, with its rating in the tile's town before and after. */
static bool ConPeepsClear(std::span<std::string_view> argv)
{
	const bool magic = argv.size() > 1 && argv.back() == "magic";
	const size_t arg_count = argv.size() - (magic ? 1 : 0);
	if (arg_count != 4 && arg_count != 6) {
		IConsolePrint(CC_HELP, "Clear a tile, or the area from it to a second tile as the area tool does, as a company, numbered from 1, and print its rating in the tile's town "
				"before and after. 'magic' clears with the magic bulldozer cheat on. Usage: 'peeps_clear <company> <x> <y> [<x2> <y2>] [magic]'.");
		return true;
	}
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	const std::optional<uint> x = ParseArg<uint>(argv[2]);
	const std::optional<uint> y = ParseArg<uint>(argv[3]);
	if (!company.has_value() || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	const TileIndex tile = TileXY(*x, *y);
	TileIndex start_tile = INVALID_TILE;
	if (arg_count == 6) {
		const std::optional<uint> x2 = ParseArg<uint>(argv[4]);
		const std::optional<uint> y2 = ParseArg<uint>(argv[5]);
		if (!x2.has_value() || !y2.has_value() || *x2 >= Map::SizeX() || *y2 >= Map::SizeY()) return false;
		start_tile = TileXY(*x2, *y2);
	}
	const TownID town_id = PlaceTown(tile);
	if (town_id == TownID::Invalid()) return false;
	Town *town = Town::Get(town_id);
	const int before = town->ratings[*company];
	const ActAs acting(*company);
	CommandCost ret;
	{
		AutoRestoreBackup bulldozer(_cheats.magic_bulldozer.value, magic || _cheats.magic_bulldozer.value);
		ret = start_tile == INVALID_TILE ? Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute}, tile)
				: Command<Commands::ClearArea>::Do({DoCommandFlag::Execute}, tile, start_tile, false);
	}
	ProcessWalkMarks();
	const std::string result = ret.Failed() ? fmt::format("refused,{}", ErrorText(ret)) : fmt::format("ok,cost {}", ret.GetCost());
	IConsolePrint(CC_INFO, "clear,{},town {},rating {} to {}", result, town->index, before, town->ratings[*company]);
	return true;
}

/** Build a road waypoint as a company, since scripts have no call for one. */
static bool ConPeepsRoadWaypoint(std::span<std::string_view> argv)
{
	if (argv.size() != 5) {
		IConsolePrint(CC_HELP, "Build a one-tile road waypoint on a straight road as a company, numbered from 1, along an axis. Single player only. Usage: 'peeps_roadwaypoint <company> <x> <y> <x | y>'.");
		return true;
	}
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	const std::optional<uint> x = ParseArg<uint>(argv[2]);
	const std::optional<uint> y = ParseArg<uint>(argv[3]);
	if (!company.has_value() || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	if (argv[4] != "x" && argv[4] != "y") return false;
	if (_networking) {
		IConsolePrint(CC_ERROR, "peeps_roadwaypoint works in single player only.");
		return true;
	}
	const Axis axis = argv[4] == "x" ? Axis::X : Axis::Y;
	const ActAs acting(*company);
	const CommandCost ret = Command<Commands::BuildRoadWaypoint>::Do({DoCommandFlag::Execute}, TileXY(*x, *y), axis, 1, 1, ROADSTOP_CLASS_WAYP, 0, StationID::Invalid(), false);
	IConsolePrint(CC_INFO, "roadwaypoint,{}", ret.Failed() ? fmt::format("refused,{}", ErrorText(ret)) : "ok");
	return true;
}

/** Builds lights on @p tile as the deity, so no company pays, and returns whether they went up. */
static bool LightTileAsDeity(TileIndex tile)
{
	AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
	return Command<Commands::BuildRoadLights>::Do({DoCommandFlag::Execute}, tile, false).Succeeded();
}

/**
 * Lights every junction of a town's own roads that can take lights, in tile order, and with @p zebras a zebra two tiles
 * out on each arm of each lit junction where the road runs straight. Returns the junctions and zebras lit.
 */
static std::pair<uint, uint> LightTownJunctions(const Town *town, bool zebras)
{
	std::vector<TileIndex> junctions;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsNormalRoadTile(tile) || !HasTownOwnedRoad(tile) || GetTownIndex(tile) != town->index) continue;
		if (GetAllRoadBits(tile).Count() < 3) continue;
		if (LightTileAsDeity(tile)) junctions.push_back(tile);
	}
	uint zebra_count = 0;
	if (!zebras) return {static_cast<uint>(junctions.size()), zebra_count};
	for (TileIndex junction : junctions) {
		for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
			if (!GetAllRoadBits(junction).Any(DiagDirToRoadBits(arm))) continue;
			const TileIndexDiffC diff = TileIndexDiffCByDiagDir(arm);
			const TileIndex close_by = TileAddWrap(junction, diff.x, diff.y);
			const TileIndex distant = close_by == INVALID_TILE ? INVALID_TILE : TileAddWrap(close_by, diff.x, diff.y);
			if (distant == INVALID_TILE || !IsNormalRoadTile(close_by) || !IsNormalRoadTile(distant)) continue;
			const RoadBits straight = AxisToRoadBits(DiagDirToAxis(arm));
			if (GetAllRoadBits(close_by) != straight || GetAllRoadBits(distant) != straight) continue;
			if (LightTileAsDeity(distant)) zebra_count++;
		}
	}
	return {static_cast<uint>(junctions.size()), zebra_count};
}

static std::string TileText(TileIndex tile)
{
	return tile == INVALID_TILE ? std::string("none") : fmt::format("{}x{}", TileX(tile), TileY(tile));
}

/**
 * Check the junction crosswalks over the whole map. On every edge two junctions share, exactly one draws its crosswalk,
 * and a junction beside a zebra draws none there. Prints the counts, the cost of deciding a junction's crosswalks, and
 * with 'list' each shared edge, so a screenshot can find one. Reads the map only.
 */
static bool ConPeepsCrosswalks(std::span<std::string_view> argv)
{
	const bool list = argv.size() == 2 && argv[1] == "list";
	if (argv.size() > 1 && !list) {
		IConsolePrint(CC_HELP, "Print the junction crosswalk counts and faults: shared edges where both or neither junction draws, zebra edges the junction draws. 'list' adds each shared edge and zebra edge.");
		return true;
	}
	std::vector<TileIndex> junctions;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (JunctionCrosswalkArms(tile).Any()) junctions.push_back(tile);
	}
	uint arms = 0;
	uint drawn = 0;
	uint shared = 0;
	uint zebra_edges = 0;
	uint faults = 0;
	for (TileIndex tile : junctions) {
		const RoadBits own = JunctionCrosswalkArms(tile);
		const RoadBits own_drawn = DrawnCrosswalkArms(tile);
		arms += own.Count();
		drawn += own_drawn.Count();
		for (DiagDirection arm : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
			if (!own.Any(DiagDirToRoadBits(arm))) continue;
			const TileIndex next = TileBeside(tile, arm);
			if (next == INVALID_TILE) continue;
			const RoadBits back = DiagDirToRoadBits(ReverseDiagDir(arm));
			const bool mine = own_drawn.Any(DiagDirToRoadBits(arm));
			const bool own_lit = IsRoadLightTile(tile);
			if (JunctionCrosswalkArms(next).Any(back)) {
				if (next < tile) continue;
				shared++;
				const bool theirs = DrawnCrosswalkArms(next).Any(back);
				if (!CrosswalkEdgeMeets(tile, arm)) {
					if (!mine || !theirs) faults++;
					continue;
				}
				if (mine == theirs) faults++;
				if (list || mine == theirs) {
					IConsolePrint(CC_INFO, "crosswalk,edge,{},{}{},{},{}{},kept,{}", TileText(tile), own.Count() == 4 ? "X" : "T", own_lit ? "lit" : "",
							TileText(next), JunctionCrosswalkArms(next).Count() == 4 ? "X" : "T", IsRoadLightTile(next) ? "lit" : "", mine == theirs ? "fault" : TileText(mine ? tile : next));
				}
				continue;
			}
			if (!IsRoadLightTile(next) || !IsZebraRoadBits(next) || !GetAllRoadBits(next).Any(back)) continue;
			/* A tramway zebra draws no stripes, and one at another height touches nothing, so the junction keeps its crosswalk. */
			if (GetRoadTypeRoad(next) == INVALID_ROADTYPE || !CrosswalkEdgeMeets(tile, arm)) continue;
			zebra_edges++;
			if (mine && !own_lit) faults++;
			if (list || (mine && !own_lit)) {
				IConsolePrint(CC_INFO, "crosswalk,zebra,{},{},junction_draws,{}", TileText(tile), TileText(next), mine ? "yes" : "no");
			}
		}
	}
	constexpr int ROUNDS = 20;
	uint checksum = 0;
	const auto start = std::chrono::steady_clock::now();
	for (int round = 0; round < ROUNDS; round++) {
		for (TileIndex tile : junctions) checksum += DrawnCrosswalkArms(tile).base();
	}
	const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
	const double per_junction = junctions.empty() ? 0.0 : static_cast<double>(ns) / (ROUNDS * junctions.size());
	IConsolePrint(CC_INFO, "crosswalks,junctions,{},arms,{},drawn,{},shared_edges,{},zebra_edges,{},faults,{},ns_per_junction,{:.1f},check,{}",
			junctions.size(), arms, drawn, shared, zebra_edges, faults, per_junction, checksum % 10);
	return true;
}

std::vector<std::pair<ScaledTickCounter, std::string>> _peeps_later_lines;

void RunPeepsLaterLines()
{
	const ScaledTickCounter now = _scaled_tick_counter;
	std::vector<std::string> due;
	std::erase_if(_peeps_later_lines, [&](const auto &entry) {
		if (entry.first > now) return false;
		due.push_back(entry.second);
		return true;
	});
	for (const std::string &line : due) IConsoleCmdExec(line);
}

/** The console line @p argv names from its word @p first on, quoted again where it has spaces. */
static std::string ConsoleLineFrom(std::span<std::string_view> argv, size_t first)
{
	std::string line;
	for (std::string_view word : argv.subspan(first)) {
		if (!line.empty()) line += ' ';
		const bool quote = word.find(' ') != std::string_view::npos;
		if (quote) line += '"';
		line += word;
		if (quote) line += '"';
	}
	return line;
}

/** Where @p v is on its wait without a line, as peeps_when names it. */
static std::string_view FreightWaitWord(const Vehicle *v)
{
	const std::optional<FreightWaitState> state = FreightWaitOf(v);
	if (!state.has_value()) return "none";
	static constexpr std::array<std::string_view, to_underlying(FreightWaitState::End)> WORDS = {"leaving", "todepot", "indepot", "nodepot"};
	return WORDS[to_underlying(*state)];
}

/** Runs a console line once a vehicle's wait comes to a state, so a test acts on it there. */
static bool ConPeepsWhen(std::span<std::string_view> argv)
{
	const std::optional<uint> vehicle = argv.size() >= 2 ? ParseArg<uint>(argv[1]) : std::nullopt;
	if (!vehicle.has_value() || argv.size() == 3) {
		IConsolePrint(CC_HELP, "Runs a console line once a vehicle's wait without a line comes to a state, on this side only. Usage: 'peeps_when <vehicle> [<leaving | todepot | indepot | nodepot | none> <command> [args...]]'. With the vehicle alone it prints the state now and why it stays in.");
		return true;
	}
	const Vehicle *v = Vehicle::GetIfValid(*vehicle);
	if (v == nullptr || !v->IsPrimaryVehicle()) return false;
	if (argv.size() == 2) {
		const std::optional<FreightStay> stay = FreightStayOf(v);
		IConsolePrint(CC_INFO, "when,{},{},{},{}", v->index, FreightWaitWord(v), v->vehstatus.Test(VehState::Stopped) ? "stopped" : "running", stay.has_value() ? FreightStayText(*stay, true) : "-");
		return true;
	}
	if (FreightWaitWord(v) == argv[2]) {
		IConsoleCmdExec(ConsoleLineFrom(argv, 3));
	} else {
		_peeps_later_lines.emplace_back(_scaled_tick_counter + 1, ConsoleLineFrom(argv, 0));
	}
	return true;
}

/** Queues a console line to run some ticks from now on this side, so a test reads the game a set time after a load. */
static bool ConPeepsLater(std::span<std::string_view> argv)
{
	/* 'at' names a scaled tick, so a client typing it before its map loads runs it on the same tick as the server. */
	const bool at = argv.size() >= 4 && argv[1] == "at";
	const size_t first = at ? 2 : 1;
	const std::optional<ScaledTickCounter> ticks = argv.size() >= first + 2 ? ParseArg<ScaledTickCounter>(argv[first]) : std::nullopt;
	if (!ticks.has_value()) {
		IConsolePrint(CC_HELP, "Runs a console line some ticks from now, or at a game tick, on this side only. Usage: 'peeps_later [at] <ticks> <command> [args...]'. A 'script' log left open catches its output.");
		return true;
	}
	_peeps_later_lines.emplace_back(at ? *ticks : _scaled_tick_counter + *ticks, ConsoleLineFrom(argv, first + 1));
	return true;
}

/**
 * Light or unlight a tile through the real command as a company, light a town's junctions, press a light, or print the
 * lights' counts and each light's state. Works in a network game when both sides run it on the same tick, or on the
 * server before a join, except 'presser', which is not saved, so a joining client would not press.
 */
static bool ConPeepsLights(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "reset") {
		_road_light_stats = {};
		_road_light_stats.counting = true;
		_road_light_stats.since = _scaled_tick_counter;
		for (auto &[tile, light] : _road_lights) {
			light.stopped_ticks = 0;
			light.refused = 0;
			light.entries = 0;
		}
		return true;
	}
	if (argv.size() >= 3 && argv[1] == "town") {
		const bool zebras = argv.back() == "zebras";
		std::vector<const Town *> towns;
		if (argv[2] == "top" && argv.size() >= 4) {
			const std::optional<uint> count = ParseArg<uint>(argv[3]);
			if (!count.has_value()) return false;
			for (const Town *town : Town::Iterate()) towns.push_back(town);
			std::ranges::sort(towns, [](const Town *a, const Town *b) { return a->cache.population != b->cache.population ? a->cache.population > b->cache.population : a->index < b->index; });
			if (towns.size() > *count) towns.resize(*count);
		} else {
			const std::optional<uint> id = ParseArg<uint>(argv[2]);
			if (!id.has_value() || !Town::IsValidID(*id)) return false;
			towns.push_back(Town::Get(*id));
		}
		for (const Town *town : towns) {
			const auto [junctions, zebra_count] = LightTownJunctions(town, zebras);
			IConsolePrint(CC_INFO, "lights,town,{},{},residents,{},junctions,{},zebras,{}", town->index, town->GetCachedName(), town->cache.population, junctions, zebra_count);
		}
		return true;
	}
	if (argv.size() == 4 && argv[1] == "press") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		PressRoadLight(TileXY(*x, *y), _scaled_tick_counter);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "tile") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(TileXY(*x, *y))) {
			const RoadVehicle *front = u->First();
			IConsolePrint(CC_INFO, "lightveh,{},front,{},fronttile,{},order,{},speed,{},state,{},frame,{},length,{},blocked,{},x,{},y,{},dir,{},flags,{},turn,{}", u->index, front->index, TileText(front->tile),
					to_underlying(front->current_order.GetType()), front->cur_speed, u->state, u->frame, front->gcache.cached_total_length, front->blocked_ctr, u->x_pos, u->y_pos, to_underlying(u->direction), front->rvflags,
					PlansSceneTurn(front, front->tile));
		}
		return true;
	}
	if (argv.size() == 5 && argv[1] == "presser") {
		if (_networking) return false;
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		const std::optional<uint> every = ParseArg<uint>(argv[4]);
		if (!x.has_value() || !y.has_value() || !every.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		if (*every == 0) {
			_road_light_test_pressers.erase(TileXY(*x, *y));
		} else {
			_road_light_test_pressers[TileXY(*x, *y)] = *every;
		}
		return true;
	}
	if (argv.size() == 6 && argv[1] == "relighter") {
		if (_networking) return false;
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<uint> x = ParseArg<uint>(argv[3]);
		const std::optional<uint> y = ParseArg<uint>(argv[4]);
		const std::optional<uint> every = ParseArg<uint>(argv[5]);
		if (!company.has_value() || !x.has_value() || !y.has_value() || !every.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		if (*every == 0) {
			_road_light_test_relighters.erase(TileXY(*x, *y));
		} else {
			_road_light_test_relighters[TileXY(*x, *y)] = {*every, *company, 0};
		}
		return true;
	}
	if (argv.size() == 4 && argv[1] == "room") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		for (const std::string &line : RoadLightRoomLines(TileXY(*x, *y))) IConsolePrint(CC_INFO, "lights,{}", line);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "frames") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		for (const std::string &line : RoadLightArmFrameLines(TileXY(*x, *y))) IConsolePrint(CC_INFO, "lights,{}", line);
		return true;
	}
	if (argv.size() >= 4) {
		const std::optional<CompanyID> company = CompanyArgument(argv[1]);
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!company.has_value() || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const bool remove = argv.size() > 4 && argv[4] == "remove";
		const ActAs acting(*company);
		const CommandCost ret = Command<Commands::BuildRoadLights>::Do({DoCommandFlag::Execute}, TileXY(*x, *y), remove);
		IConsolePrint(CC_INFO, "lights,{},{},{},{}", *x, *y, remove ? "remove" : "build", ret.Failed() ? fmt::format("refused,{}", ErrorText(ret)) : "ok");
		return true;
	}
	/* A failed command is called again with no arguments for its help. */
	if (argv.empty() || (argv.size() != 1 && argv[1] != "list" && argv[1] != "time" && argv[1] != "armgaps")) {
		IConsolePrint(CC_HELP, "Print the traffic light counts, 'list' adds each light, with the arms a vehicle comes in by as bits in DiagDirection order. 'reset' clears the counts and counts faults and timings from then on, 'time' prints the timings, 'armgaps' each arm's kind, gap and held fronts' gaps to the bar by model, 'frames <x> <y>' each scene arm's line and drive frames there, 'room <x> <y>' the room each arm leaves to the next light and the room it needs. 'peeps_lights <company> <x> <y> [remove]' lights or unlights a tile as a company, numbered from 1. "
				"'peeps_lights town <town | top <count>> [zebras]' lights every junction of a town, or of the biggest towns, with 'zebras' a zebra 2 tiles out on each straight arm. "
				"'peeps_lights press <x> <y>' presses a light now, 'peeps_lights tile <x> <y>' prints the road vehicles on a tile. 'peeps_lights presser <x> <y> <ticks>' presses it every that many ticks, 0 to stop, single player only and not saved. "
				"'peeps_lights relighter <company> <x> <y> <ticks>' keeps it dark until a vehicle stands past a line, then lights it round that one for that many ticks, 0 to stop, single player only and not saved.");
		return true;
	}
	const RoadLightStats &stats = _road_light_stats;
	if (argv.size() > 1 && argv[1] == "armgaps") {
		for (const std::string &line : RoadLightArmGapLines()) IConsolePrint(CC_INFO, "lights,{}", line);
		return true;
	}
	if (argv.size() > 1 && argv[1] == "time") {
		/* Apart from the counts, since a client's clock differs from the server's. */
		IConsolePrint(CC_INFO, "lights,time,ticks,{},tickns,{},walkns,{},walkcalls,{},awakesteps,{},zonewalkns,{},zonewalkcalls,{},zonetraces,{}", _scaled_tick_counter - stats.since, stats.tick_ns,
				stats.walk_ns, stats.walk_calls, stats.awake_steps, stats.zone_walk_ns, stats.zone_walk_calls, stats.zone_traces);
		return true;
	}
	uint zebras = 0;
	for (const auto &[tile, light] : _road_lights) {
		if (CanHaveRoadLights(tile) && IsZebraRoadBits(tile)) zebras++;
	}
	/* Each arm's held fronts should stand within one drive step of each other: 1 unit, 1.41 on a piece lane. */
	struct { int spread = 0; TileIndex tile = INVALID_TILE; } widest_arm;
	uint arms_over_step = 0;
	for (const auto &[arm, gaps] : stats.arm_bar_gaps) {
		const int spread = gaps.second - gaps.first;
		if (spread > (std::get<2>(arm) ? 142 : 100)) arms_over_step++;
		if (spread > widest_arm.spread || widest_arm.tile == INVALID_TILE) widest_arm = {spread, std::get<0>(arm)};
	}
	std::string backstop_tiles;
	for (const auto &[tile, count] : stats.backstop_tiles) backstop_tiles += fmt::format("{}{}:{}", backstop_tiles.empty() ? "" : "/", TileText(tile), count);
	if (backstop_tiles.empty()) backstop_tiles = "none";
	IConsolePrint(CC_INFO, "lights,count,{},zebras,{},ticks,{},asks,{},refused,{},entries,{},holds,{},flips,{},conflicts,{},conflicttile,{},stopped,{},stoppedtile,{},backstops,{},removed,{},longestwait,{},waittile,{},"
			"walks,{},presses,{},dropped,{},walkturns,{},walkinside,{},walkinsidetile,{},giveups,{},giveuptile,{},presswait,{},walkgap,{},linestands,{},linegap,{},lineoff,{},lineofftile,{},overbarfronts,{},turnheldfronts,{},turnheld,{},overbar,{},overbartile,{},edgebar,{},edgebartile,{},edgewaits,{},bargaps,{},bargap,{},"
			"armgaps,{},armspread,{},armspreadtile,{},armsover,{},edgegaps,{},edgegap,{},crossfronts,{},crosslit,{},crosslittile,{},crossunlit,{},crossunlittile,{},stoppastfronts,{},stoppast,{},stoppasttile,{},unknownin,{},unknowncross,{},freshpast,{},freshpastturning,{},planbreak,{},planbreaktile,{},planremap,{},beforeturns,{},beforewait,{},beforewaittile,{},beforemeet,{},beforemeettile,{},backstopbefore,{},backstoptiles,{}",
			_road_lights.size(), zebras, _scaled_tick_counter - stats.since, stats.asks, stats.refused, stats.entries, stats.holds, stats.flips, stats.conflicts, TileText(stats.conflict_tile),
			stats.stopped_inside, TileText(stats.stopped_tile), stats.backstops, stats.removed, stats.longest_wait, TileText(stats.longest_wait_tile),
			stats.walks, stats.presses, stats.dropped_presses, stats.walk_turns, stats.walk_inside, TileText(stats.walk_inside_tile), stats.clear_giveups, TileText(stats.clear_giveup_tile), stats.longest_press_wait,
			stats.shortest_walk_gap == UINT64_MAX ? std::string("none") : fmt::format("{}", stats.shortest_walk_gap),
			stats.line_stands, stats.line_stands == 0 ? std::string("none") : fmt::format("{}-{}", stats.line_gap_min, stats.line_gap_max), stats.line_off, TileText(stats.line_off_tile), stats.over_bar_fronts, stats.turn_held_fronts, stats.turn_held, stats.over_bar, TileText(stats.over_bar_tile), stats.edge_bar, TileText(stats.edge_bar_tile), stats.edge_waits,
			stats.bar_gaps, stats.bar_gaps == 0 ? std::string("none") : fmt::format("{}-{}", stats.bar_gap_min, stats.bar_gap_max),
			stats.arm_bar_gaps.size(), widest_arm.spread, TileText(widest_arm.tile), arms_over_step, stats.edge_gaps, stats.edge_gaps == 0 ? std::string("none") : fmt::format("{}-{}", stats.edge_gap_min, stats.edge_gap_max),
			stats.cross_fronts, stats.cross_lit, TileText(stats.cross_lit_tile), stats.cross_unlit, TileText(stats.cross_unlit_tile),
			stats.stop_past_fronts, stats.stop_past, TileText(stats.stop_past_tile), stats.unknown_in, stats.unknown_cross, stats.fresh_past, stats.fresh_past_turning,
			stats.plan_breaks, TileText(stats.plan_break_tile), stats.plan_remaps, stats.before_turns, stats.before_waits, TileText(stats.before_wait_tile),
			stats.before_meets, TileText(stats.before_meet_tile), stats.backstop_before, backstop_tiles);
	for (const auto &[key, load] : stats.stop_loads) {
		IConsolePrint(CC_INFO, "stopload,{},length,{},ticks,{},behind,{},tailoff,{}", TileText(key.first), key.second, load[0], load[1], load[2]);
	}
	for (uint i = 0; i < ROADTYPE_END; i++) {
		const RoadType rt = static_cast<RoadType>(i);
		if (RoadTypeRoom(rt) == 0) continue;
		const std::string name = GetString(GetRoadTypeInfo(rt)->strings.name);
		IConsolePrint(CC_INFO, "lightroom,{},{},{},{}", i, name, RoadTypeIsTram(rt) ? "tram" : "road", RoadTypeRoom(rt));
		IConsolePrint(CC_INFO, "stopneed,{},{},bus,{},lorry,{}", i, name, RoadTypeStopLength(rt, RoadStopType::Bus), RoadTypeStopLength(rt, RoadStopType::Truck));
	}
	for (const auto &[tile, light] : _road_lights) {
		for (const StopRoom &room : LitStopRooms(tile)) {
			IConsolePrint(CC_INFO, "stoproom,{},light,{},gap,{},tiles,{},room,{},need,{},toward,{},away,{}", TileText(room.first), TileText(tile), room.gap, room.tiles, room.room, room.need,
					room.toward == INT_MAX ? std::string("trails") : fmt::format("{}", room.toward), room.away);
		}
	}
	if (argv.size() > 1) {
		for (const auto &[tile, light] : _road_lights) {
			const RoadBits arms = CanHaveRoadLights(tile) ? GetAllRoadBits(tile) : ROAD_NONE;
			IConsolePrint(CC_INFO, "light,{},{},arms,{},phase,{},hold,{},pending,{},owner,{},stopped,{},refused,{},entries,{},waysin,{}", TileX(tile), TileY(tile), arms.Count(), to_underlying(light.phase), to_underlying(light.hold),
					light.press_pending ? 1 : 0, light.owner, light.stopped_ticks, light.refused, light.entries, light.ways_in);
		}
	}
	return true;
}

/** What a ramp changes on a tile, to compare its trial with its build. */
struct RampTileLook {
	TileType type;
	RoadBits bits;
	DisallowedRoadDirections drd;
	RoadType roadtype;
	Owner owner;
	bool under_bridge;

	explicit RampTileLook(TileIndex tile) : type(GetTileType(tile)), bits(MayHaveRoad(tile) ? GetAnyRoadBits(tile, RoadTramType::Road, true) : RoadBits{}),
			drd(GetOneWayRoadTileDisallowedRoadDirections(tile)), roadtype(MayHaveRoad(tile) ? GetRoadTypeRoad(tile) : INVALID_ROADTYPE),
			owner(roadtype == INVALID_ROADTYPE ? INVALID_OWNER : GetRoadOwner(tile, RoadTramType::Road)), under_bridge(IsBridgeAbove(tile)) {}
	bool operator==(const RampTileLook &) const = default;
};

uint64_t WholeMapDigest()
{
	uint64_t digest = 0xcbf29ce484222325;
	auto add = [&](const void *data, size_t size) {
		const uint8_t *bytes = static_cast<const uint8_t *>(data);
		for (size_t i = 0; i < size; i++) digest = (digest ^ bytes[i]) * 0x100000001b3;
	};
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		add(&_m[tile], sizeof(Tile));
		add(&_me[tile], sizeof(TileExtended));
	}
	return digest;
}

/** Every motorway ramp whose slip draws as a lane, with the way it runs. */
static std::vector<std::pair<TileIndex, DiagDirection>> AllMotorwayPeels()
{
	std::vector<std::pair<TileIndex, DiagDirection>> peels;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsMotorwayRoadTile(tile)) continue;
		const DiagDirection out = MotorwayPeelOut(tile);
		if (out != DiagDirection::Invalid) peels.emplace_back(tile, out);
	}
	return peels;
}

/** What a planned ramp tile lacks once built: its road, or the road it was to lose. */
static std::string RampStepMiss(const RampTile &step)
{
	const RoadBits bits = MayHaveRoad(step.tile) ? GetAnyRoadBits(step.tile, RoadTramType::Road, true) : RoadBits{};
	const bool as_planned = step.cut ? !bits.Any(step.bits) : bits.All(step.bits);
	return as_planned ? std::string{} : fmt::format(" {}:planned{}{}got{}", TileText(step.tile), step.cut ? "-" : "+", step.bits.base(), bits.base());
}

/** Prints what the ramp tool's ghost @p plan shows, its tooltip on one line. */
static void PrintRampGhost(const DragGhostPlan &plan)
{
	static constexpr std::array<std::string_view, 4> MARK_NAMES = {"none", "end", "cut", "refused"};
	std::string label = plan.label;
	std::ranges::replace(label, '\n', '|');
	std::string marks;
	for (const auto &[tile, mark] : plan.marks) marks += fmt::format(" {}:{}", MARK_NAMES[to_underlying(mark)], TileText(tile));
	IConsolePrint(CC_INFO, "ghost,sprites,{},marks,{},label,{}", plan.scene.size(), marks, label);
}

/** Ramps as the ramp tool builds them, as the first company, each checked against its own trial. */
static bool ConPeepsRamp(std::span<std::string_view> argv)
{
	auto coord = [&](size_t index) -> std::optional<TileIndex> {
		if (index + 1 >= argv.size()) return std::nullopt;
		const std::optional<uint> x = ParseArg<uint>(argv[index]);
		const std::optional<uint> y = ParseArg<uint>(argv[index + 1]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return std::nullopt;
		return TileXY(*x, *y);
	};
	const bool drag = argv.size() >= 6 && argv[1] == "drag";
	const bool crossing = argv.size() >= 4 && argv[1] == "crossing";
	const bool road = argv.size() >= 6 && argv[1] == "road";
	if (!drag && !crossing && !road) {
		IConsolePrint(CC_HELP, "Build ramps as the ramp tool does, as the first company. 'peeps_ramp drag <x0> <y0> <x1> <y1> [ctrl]' drags from the motorway to a road (an exit) or from a road to the motorway (an entry), "
				"ctrl keeping a road that runs past whole. 'peeps_ramp crossing <x> <y> [<corner>|here]' builds the ramps at the road bridge near the tile: every corner that fits, the one of corners 0 to 3, or the one the tile points at. "
				"'peeps_ramp road <x0> <y0> <x1> <y1> [oneway]' drags an ordinary road as the road tool does, which bridges a motorway, and prints its price and how many sprites of its bridges the ghost draws. "
				"Each prints the ramp or the refusal, its join, the tile it cuts, how long choosing took, its estimate and price, and 'bad' with what differs when the trial left the map changed, a refusal built something, the build differs from its trial or a lane does not draw as one.");
		return true;
	}
	CompanyID company = CompanyID::Invalid();
	for (const Company *c : Company::Iterate()) {
		company = c->index;
		break;
	}
	if (company == CompanyID::Invalid()) return false;
	const ActAs acting(company);
	const DoCommandFlags flags_test{DoCommandFlag::Auto, DoCommandFlag::NoWater};
	const DoCommandFlags flags_build = DoCommandFlags{flags_test}.Set(DoCommandFlag::Execute);
	std::string bad;
	const uint64_t digest_before = WholeMapDigest();
	const std::vector<std::pair<TileIndex, DiagDirection>> peels_before = AllMotorwayPeels();

	/* Runs a command on a trial and for real, and compares what each leaves. */
	auto build = [&](auto &&run) {
		std::vector<std::pair<TileIndex, RampTileLook>> looks;
		CommandCost estimate;
		{
			RoadBuildTrial trial;
			estimate = run(flags_test);
			for (const TileIndex tile : trial.Tiles()) looks.emplace_back(tile, RampTileLook(tile));
		}
		if (WholeMapDigest() != digest_before) bad += " trial-left-map-changed";
		const CommandCost ret = run(flags_build);
		ProcessWalkMarks();
		if (ret.Failed() != estimate.Failed() || ret.GetCost() != estimate.GetCost()) bad += fmt::format(" estimate {} built {}", estimate.GetCost(), ret.GetCost());
		if (ret.Failed() && WholeMapDigest() != digest_before) bad += " refusal-built";
		if (ret.Succeeded()) {
			for (const auto &[tile, look] : looks) {
				const RampTileLook built(tile);
				if (built != look) bad += fmt::format(" {}:type{}/{}bits{}/{}drd{}/{}owner{}/{}under{}/{}", TileText(tile), to_underlying(look.type), to_underlying(built.type), look.bits.base(), built.bits.base(), look.drd.base(), built.drd.base(), look.owner, built.owner, look.under_bridge, built.under_bridge);
			}
		}
		for (const auto &[tile, out] : peels_before) {
			if (MotorwayPeelOut(tile) != out) bad += " lost-lane-" + TileText(tile);
		}
		return ret;
	};

	if (road) {
		const std::optional<TileIndex> start = coord(2);
		const std::optional<TileIndex> end = coord(4);
		if (!start.has_value() || !end.has_value()) return false;
		const bool one_way = argv.size() > 6 && argv[6] == "oneway";
		const Track track = TileY(*start) == TileY(*end) ? TRACK_X : TRACK_Y;
		const DragGhostPlan ghost = PlanRoadGhost({.start = *start, .end = *end, .roadtype = ROADTYPE_ROAD, .track = track, .one_way = one_way});
		PrintRampGhost(ghost);
		if (WholeMapDigest() != digest_before) bad += " ghost-left-map-changed";
		const DisallowedRoadDirections drd = one_way ? DRD_NORTHBOUND : DRD_NONE;
		const CommandCost ret = build([&](DoCommandFlags flags) {
			return Command<Commands::BuildRoadLong>::Do(flags, *end, *start, ROADTYPE_ROAD, track == TRACK_X ? Axis::X : Axis::Y, drd, false, false, false, BridgeType{0});
		});
		if (ghost.scene.empty() == ret.Succeeded()) bad += " ghost-scene";
		const auto bridge_sprites = std::ranges::count(ghost.scene, true, &TileSceneSprite::standing);
		IConsolePrint(CC_INFO, "ramp,road,{},cost,{},bridge sprites,{},{}", ret.Failed() ? "refused " + ErrorText(ret) : "built", ret.GetCost(), bridge_sprites, bad.empty() ? std::string("ok") : "bad" + bad);
		return true;
	}
	if (drag) {
		const std::optional<TileIndex> start = coord(2);
		const std::optional<TileIndex> end = coord(4);
		if (!start.has_value() || !end.has_value()) return false;
		const bool ctrl = argv.size() > 6 && argv[6] == "ctrl";
		const auto clock_start = std::chrono::steady_clock::now();
		RampChoice choice = ChooseRamp({*start, *end, ROADTYPE_ROAD, ctrl});
		const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - clock_start);
		if (WholeMapDigest() != digest_before) bad += " chooser-left-map-changed";
		const RampAsk &ask = choice.ask;
		const std::string_view way = ask.entry ? "entry" : "exit";
		const DragGhostPlan ghost = PlanRampGhost({*start, *end, ROADTYPE_ROAD, ctrl});
		PrintRampGhost(ghost);
		if (WholeMapDigest() != digest_before) bad += " ghost-left-map-changed";
		if (ghost.build.has_value() != (ask.join != INVALID_TILE) || (ghost.build.has_value() && std::get<RampAsk>(*ghost.build) != ask)) bad += " ghost-asks-other";
		if (ghost.scene.empty() == choice.cost.Succeeded()) bad += " ghost-scene";
		if (choice.cost.Failed()) {
			IConsolePrint(CC_INFO, "ramp,{},refused,{},us,{},{}", way, ErrorText(choice.cost), took.count(), bad.empty() ? std::string("ok") : "bad" + bad);
			return true;
		}
		const RampPlan plan = PlanRamp(ask);
		const bool cut_marked = std::ranges::find(ghost.marks, std::pair{plan.cut, GhostMark::Cut}) != ghost.marks.end();
		if (cut_marked != (plan.cut != INVALID_TILE) || std::ranges::count(ghost.marks, GhostMark::Cut, &std::pair<TileIndex, GhostMark>::second) > 1) bad += " ghost-cut";
		const CommandCost ret = build([&](DoCommandFlags flags) { return Command<Commands::BuildRamp>::Do(flags, ask.join, ask.target, ask.roadtype, ask.entry, ask.square); });
		if (ret.Failed()) bad += " refused " + ErrorText(ret);
		if (ret.Succeeded() && !ask.square && MotorwayPeelOut(ask.join) != plan.out) bad += " no-peel";
		/* The steps on one tile follow each other, the cut first, so only the last cut and the road laid must show. */
		for (const RampTile &step : plan.tiles) bad += RampStepMiss(step);
		IConsolePrint(CC_INFO, "ramp,{},{},join,{},target,{},cut,{},tiles,{},cost,{},us,{},{}{}", way, ask.square ? "square" : "lane", TileText(ask.join), TileText(ask.target),
				plan.cut == INVALID_TILE ? std::string("none") : TileText(plan.cut), plan.tiles.size(), ret.GetCost(), took.count(), bad.empty() ? std::string("ok") : "bad" + bad,
				choice.lane_refusal.Failed() ? "," + ErrorText(choice.lane_refusal) : std::string{});
		return true;
	}
	const std::optional<TileIndex> spot = coord(2);
	if (!spot.has_value()) return false;
	uint corners = (1U << RAMP_CORNERS) - 1;
	const std::optional<RampCrossing> found = FindRampCrossing(*spot);
	if (found.has_value()) {
		if (argv.size() > 4) corners = 1U << (argv[4] == "here" ? RampCornerAt(*found, *spot) : ParseArg<uint>(argv[4]).value_or(0) % RAMP_CORNERS);
		std::vector<RampCorner> planned;
		const auto clock_start = std::chrono::steady_clock::now();
		{
			const RoadBuildTrial trial;
			planned = PlanRampCorners(*found, ROADTYPE_ROAD, corners);
		}
		const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - clock_start);
		static constexpr std::array<std::string_view, 3> STATE_NAMES = {"free", "built", "blocked"};
		for (const RampCorner &corner : planned) {
			IConsolePrint(CC_INFO, "ramp,corner,{},{},{},join,{},target,{}{}", corner.corner, corner.ask.entry ? "entry" : "exit", STATE_NAMES[to_underlying(corner.state)], TileText(corner.ask.join),
					corner.ask.target == INVALID_TILE ? std::string("none") : TileText(corner.ask.target), corner.error.Failed() ? "," + ErrorText(corner.error) : std::string{});
		}
		IConsolePrint(CC_INFO, "ramp,corners,{},us,{}", planned.size(), took.count());
		if (argv.size() == 4 || argv[4] == "here") {
			const std::optional<RampHover> hover = RampHoverAt(*spot, ROADTYPE_ROAD, argv.size() == 4);
			const DragGhostPlan ghost = PlanRampHoverGhost(*hover);
			PrintRampGhost(ghost);
			if (WholeMapDigest() != digest_before) bad += " ghost-left-map-changed";
			uint fitting = 0;
			for (const RampCorner &corner : planned) {
				if (corner.state == RampCornerState::Free) SetBit(fitting, corner.corner);
			}
			corners = std::get<CornerRampsAsk>(*ghost.build).corners;
			if (fitting != 0 && corners != fitting) bad += " ghost-asks-other";
		}
	}
	const CommandCost ret = build([&](DoCommandFlags flags) { return Command<Commands::BuildCrossingRamps>::Do(flags, *spot, ROADTYPE_ROAD, static_cast<uint8_t>(corners)); });
	IConsolePrint(CC_INFO, "ramp,crossing,{},cost,{},{}", ret.Failed() ? "refused " + ErrorText(ret) : "built", ret.GetCost(), bad.empty() ? std::string("ok") : "bad" + bad);
	return true;
}

/** Motorway tiles as the drag, bridge and tunnel tools lay them, and the commands that motorway rules refuse, as the first company. */
static bool ConPeepsMotorway(std::span<std::string_view> argv)
{
	auto coord = [&](size_t index) -> std::optional<TileIndex> {
		if (index + 1 >= argv.size()) return std::nullopt;
		const std::optional<uint> x = ParseArg<uint>(argv[index]);
		const std::optional<uint> y = ParseArg<uint>(argv[index + 1]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return std::nullopt;
		return TileXY(*x, *y);
	};
	const RoadType motorway = GetRoadTypeByLabel(ROADTYPE_LABEL_MOTORWAY, false);
	const bool info = argv.size() == 4 && argv[1] == "info";
	const bool drag = argv.size() >= 5 && ParseArg<uint>(argv[1]).has_value();
	const bool attempt = argv.size() >= 4 && argv[1] == "try";
	const bool other = argv.size() >= 4 && (argv[1] == "bridge" || argv[1] == "tunnel" || attempt);
	const bool ways = argv.size() == 2 && argv[1] == "ways";
	/* A try of ordinary road or a house needs no motorway type, so it runs on saves without the road set. */
	if ((motorway == INVALID_ROADTYPE && !attempt) || (!info && !drag && !other && !ways)) {
		IConsolePrint(CC_HELP, "Lay one motorway side as the first company, one-way the way of the drag, as the motorway drag does: 'peeps_motorway <x0> <y0> <x1> <y1> [ne|se|sw|nw] [remove]', the direction for a one-tile drag (south west if not given). "
				"'peeps_motorway bridge <x0> <y0> <x1> <y1>' builds a motorway bridge of the plain type for its length, 'peeps_motorway tunnel <x> <y>' a tunnel. "
				"'peeps_motorway info <x> <y>' prints a tile's road type, bits, one-way bits, cached one-way state, its kind (straight, waypoint, bend, ramp, merge, split, bridge, tunnel or none), "
				"its flow as a DiagDirection, its median edges as DiagDirection bits, the way a ramp, merge or split's slip runs on as a DiagDirection where it draws as a long peel, its crosswalk arms and those it draws as road bits, and what walk zones read on it. "
				"'peeps_motorway ways' counts the normal motorway road tiles with diagonal pieces, the pairs among them, and the tiles without, each with a digest of the trackdirs it drives, which a road side change must leave alone. "
				"'peeps_motorway try <what> <x0> <y0> [<x1> <y1>]' runs what motorway rules refuse, with ordinary road unless named: "
				"road and roadremove (a road drag, with the player's last road bridge type after the end tile, none if not given), roadremovesouth (the south half of x0 y0's road), roadcost (a road drag that first prints its estimate and then what it spent), stub (a road drag whose end tiles are whole), scriptroad (a script's road drag, half tiles at both ends, which sets no slip one-way), townroad (a straight piece on x0 y0 facing x1 y1, built as the nearest town grows), pave (paved roadsides on every plain road tile in the rectangle, until the road's tile loop changes them back), mwayroad (an ordinary road drag in motorway type), oneway, tram, stop (a drive-through stop, along x1 y1 if given), truckstop (the same for lorries), stoprun, truckrun and tramrun (a drive-through bus, lorry or tram stop dragged over the rectangle, joining a stop beside it), stopremove (the road stops in the rectangle, road kept), bay (a bus bay stop facing x1 y1), tunnel (an ordinary road tunnel from x0 y0's slope), canal (over the rectangle), depot (in motorway type, facing x1 y1), roaddepot (the same in ordinary road), tramdepot (the same in tram), raildepot (the same in the company's rail), land (bought land), tree (trees over the rectangle, as a player plants them), clear (the bulldozer), waypoint, waypointremove, roadbridge (an ordinary road bridge, of the bridge type after the end tile, the plain one for its length if not given), roadbridgeforce (the same, clearing what stands on its heads as a player's build does), house (a 1x1 house, if the place_houses setting allows), bighouse (the first home bigger than a tile that fits, north tile at the start), lights, rail (across the road, or across the line to x1 y1 if given), convert (to road), convertto (to motorway), level (the rectangle levelled to x0 y0's height). "
				"Each prints ok or refused with the error. The map setters mark and walk zones follow each subcommand that changes the map at once, as after a player's command. Needs the motorway road type from our road set.");
		return true;
	}
	if (ways) {
		uint piece_tiles = 0;
		uint pair_tiles = 0;
		uint straight_tiles = 0;
		uint64_t piece_digest = 0xcbf29ce484222325;
		uint64_t straight_digest = 0xcbf29ce484222325;
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsNormalRoadTile(tile) || !IsMotorwayRoadTile(tile)) continue;
			const TrackdirBits trackdirs = GetTileTrackStatus(tile, TransportType::Road, to_underlying(RoadTramType::Road)).trackdirs;
			const uint64_t entry = (static_cast<uint64_t>(tile.base()) << 16) | trackdirs;
			const bool pieces = HasRoadHalfPieces(tile);
			uint64_t &digest = pieces ? piece_digest : straight_digest;
			digest = (digest ^ entry) * 0x100000001b3;
			(pieces ? piece_tiles : straight_tiles)++;
			if (pieces && IsRoadHalfPiecePairTile(tile)) pair_tiles++;
		}
		IConsolePrint(CC_INFO, "motorway,ways,pieces,{},pairs,{},{:016x},straights,{},{:016x}", piece_tiles, pair_tiles, piece_digest, straight_tiles, straight_digest);
		return true;
	}
	if (info) {
		const std::optional<TileIndex> tile = coord(2);
		if (!tile.has_value()) return false;
		const RoadType rt = MayHaveRoad(*tile) ? GetRoadTypeRoad(*tile) : INVALID_ROADTYPE;
		const std::string label = rt == INVALID_ROADTYPE ? std::string("none") : GetRoadTypeInfo(rt)->label.AsString();
		uint drd = 0;
		if (IsNormalRoadTile(*tile)) drd = GetDisallowedRoadDirections(*tile).base();
		if (IsRoadBridgeTile(*tile)) drd = GetBridgeDisallowedRoadDirections(*tile).base();
		if (IsRoadWaypointTile(*tile)) drd = GetDriveThroughStopDisallowedRoadDirections(*tile).base();
		const DiagDirection flow = MotorwayFlow(*tile);
		const DiagDirection side = MotorwayJoinSide(*tile);
		std::string_view kind = "none";
		if (IsTileType(*tile, TileType::TunnelBridge) && IsMotorwayRoadTile(*tile)) {
			kind = IsBridge(*tile) ? "bridge" : "tunnel";
		} else if (side != DiagDirection::Invalid) {
			const TileIndex joining = TileAddByDiagDir(*tile, side);
			kind = !IsMotorwayRoadTile(joining) ? "ramp" : (MotorwayFlow(joining) == side ? "split" : "merge");
		} else if (IsMotorwayRoadTile(*tile) && IsRoadWaypointTile(*tile)) {
			kind = "waypoint";
		} else if (IsMotorwayRoadTile(*tile)) {
			kind = flow == DiagDirection::Invalid ? "bend" : "straight";
		}
		uint medians = 0;
		for (DiagDirection edge : EnumRange(DiagDirection::Begin, DiagDirection::End)) {
			if (IsMotorwayMedianEdge(*tile, edge)) medians |= 1U << to_underlying(edge);
		}
		const DiagDirection peel = side == DiagDirection::Invalid ? DiagDirection::Invalid : MotorwayPeelOut(*tile);
		IConsolePrint(CC_INFO, "motorway,info,{},{},type,{},bits,{},drd,{},rcows,{},kind,{},flow,{},median,{},peel,{},crosswalks,{},drawn,{},walk,{}", TileX(*tile), TileY(*tile), label,
				GetAnyRoadBits(*tile, RoadTramType::Road).base(), drd, MayHaveRoad(*tile) ? static_cast<uint>(GetRoadCachedOneWayState(*tile)) : 0,
				kind, to_underlying(flow), medians, peel == DiagDirection::Invalid ? std::string("none") : fmt::format("{}", to_underlying(peel)), JunctionCrosswalkArms(*tile).base(), DrawnCrosswalkArms(*tile).base(), DescribeWalkTile(*tile));
		return true;
	}

	CompanyID company = CompanyID::Invalid();
	for (const Company *c : Company::Iterate()) {
		company = c->index;
		break;
	}
	if (company == CompanyID::Invalid()) return false;
	const ActAs acting(company);
	auto report = [&](std::string_view what, const CommandCost &ret) {
		IConsolePrint(CC_INFO, "motorway,{},{}", what, ret.Failed() ? fmt::format("refused,{}", ErrorText(ret)) : "ok");
	};

	if (drag) {
		const std::optional<TileIndex> start = coord(1);
		const std::optional<TileIndex> end = coord(3);
		if (!start.has_value() || !end.has_value()) return false;
		const bool remove = std::ranges::find(argv.begin() + 5, argv.end(), "remove") != argv.end();
		/* A one-tile drag runs south west unless told, as a player's drag runs the way the mouse went. */
		DiagDirection one_tile = DiagDirection::SW;
		static constexpr std::array<std::string_view, 4> DIR_NAMES = {"ne", "se", "sw", "nw"};
		for (size_t i = 5; i < argv.size(); i++) {
			const auto named = std::ranges::find(DIR_NAMES, argv[i]);
			if (named != DIR_NAMES.end()) one_tile = static_cast<DiagDirection>(named - DIR_NAMES.begin());
		}
		const DiagDirection dir = *start == *end ? one_tile : DiagdirBetweenTiles(*start, *end);
		if (!IsValidDiagDirection(dir)) return false;
		const CommandCost ret = Command<Commands::BuildMotorway>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, *end, *start, motorway, dir, remove);
		ProcessWalkMarks();
		report(fmt::format("{},{},{},{},{},{}", remove ? "remove" : "build", TileX(*start), TileY(*start), TileX(*end), TileY(*end), DiagDirToRoadBits(dir).base()), ret);
		return true;
	}
	if (argv[1] == "tunnel") {
		const std::optional<TileIndex> start = coord(2);
		if (!start.has_value()) return false;
		const CommandCost ret = Command<Commands::BuildTunnel>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, *start, TransportType::Road, motorway);
		ProcessWalkMarks();
		report(fmt::format("tunnel,{},{}", TileX(*start), TileY(*start)), ret);
		return true;
	}
	auto plain_bridge = [](TileIndex start, TileIndex end) { return GetPlainBridgeType(GetTunnelBridgeLength(start, end)); };
	if (argv[1] == "bridge") {
		const std::optional<TileIndex> start = coord(2);
		const std::optional<TileIndex> end = coord(4);
		if (!start.has_value() || !end.has_value()) return false;
		const CommandCost ret = Command<Commands::BuildBridge>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, *end, *start, TransportType::Road, plain_bridge(*start, *end), motorway, BuildBridgeFlags::None);
		ProcessWalkMarks();
		report(fmt::format("bridge,{},{},{},{}", TileX(*start), TileY(*start), TileX(*end), TileY(*end)), ret);
		return true;
	}

	const std::string_view what = argv[2];
	const std::optional<TileIndex> tile = coord(3);
	if (!tile.has_value()) return false;
	const TileIndex end = coord(5).value_or(*tile);
	const DoCommandFlags flags{DoCommandFlag::Execute, DoCommandFlag::Auto};
	const Axis axis = TileY(*tile) == TileY(end) && *tile != end ? Axis::X : Axis::Y;
	const Axis road_axis = IsNormalRoadTile(*tile) && GetAllRoadBits(*tile).Any(ROAD_X) ? Axis::X : Axis::Y;
	CommandCost ret;
	if (what == "road" || what == "roadcost" || what == "stub" || what == "scriptroad" || what == "mwayroad" || what == "oneway" || what == "tram") {
		const RoadType rt = what == "mwayroad" ? motorway : (what == "tram" ? ROADTYPE_TRAM : ROADTYPE_ROAD);
		const DisallowedRoadDirections drd = what == "oneway" ? DRD_NORTHBOUND : DRD_NONE;
		const BridgeType bridge_type = argv.size() > 7 ? ParseArg<uint>(argv[7]).value_or(INVALID_BRIDGE_TYPE) : INVALID_BRIDGE_TYPE;
		/* An AI's drag lays whole tiles at both ends, so a stub's end faces on even with nothing there to join. A script
		 * road's halves keep each end tile to its inward half, after the command orders the ends. */
		const bool script = what == "stub" || what == "scriptroad";
		const bool reversed = *tile > end;
		const bool start_half = what == "scriptroad" && !reversed;
		const bool end_half = what == "scriptroad" && reversed;
		auto drag = [&](DoCommandFlags drag_flags) {
			return Command<Commands::BuildRoadLong>::Do(drag_flags, end, *tile, rt, axis, drd, start_half, end_half, script, bridge_type);
		};
		/* The estimate a shift drag shows is the drag's test run. */
		const CommandCost estimate = what == "roadcost" ? drag(DoCommandFlags{flags}.Reset(DoCommandFlag::Execute)) : CommandCost();
		ret = drag(flags);
		if (what == "roadcost") IConsolePrint(CC_INFO, "motorway,cost,estimate,{},spent,{}", estimate.GetCost(), ret.GetCost());
	} else if (what == "house" || what == "bighouse") {
		/* The first house of the asked size that fits there, placed as a player can when the setting allows. */
		const bool one_tile = what == "house";
		ret = CMD_ERROR;
		for (const HouseSpec &spec : HouseSpec::Specs()) {
			/* A bigger house's other tiles have specs of their own with no size flag, never placed alone. */
			const BuildingFlags size = one_tile ? BuildingFlags{BuildingFlag::Size1x1} : BUILDING_HAS_2_TILES;
			if (!spec.enabled || !spec.building_flags.Any(size) || (!one_tile && PeepHousePlaces(*tile, &spec) == 0)) continue;
			ret = Command<Commands::PlaceHouse>::Do(flags, *tile, spec.Index(), false, TownID::Invalid(), false);
			if (ret.Succeeded()) break;
		}
	} else if (what == "townroad") {
		const DiagDirection toward = DiagdirBetweenTiles(*tile, end);
		if (!IsValidDiagDirection(toward)) return false;
		const Town *town = CalcClosestTownFromTile(*tile);
		AutoRestoreBackup town_company(_current_company, OWNER_TOWN);
		ret = Command<Commands::BuildRoad>::Do(flags, *tile, AxisToRoadBits(DiagDirToAxis(toward)), ROADTYPE_ROAD, {}, town != nullptr ? town->index : TownID::Invalid(), BuildRoadFlags::None);
	} else if (what == "pave") {
		for (TileIndex paved : TileArea(*tile, end)) {
			if (!IsNormalRoadTile(paved)) continue;
			SetRoadside(paved, Roadside::Paved);
			HalfPieceNeighboursChanged(paved);
		}
		ret = CommandCost();
	} else if (what == "roadremove") {
		ret = Command<Commands::RemoveRoadLong>::Do(flags, end, *tile, ROADTYPE_ROAD, axis, false, false);
	} else if (what == "roadremovesouth") {
		/* A one-tile drag held in the tile's south half at both ends takes up only that half of its road. */
		ret = Command<Commands::RemoveRoadLong>::Do(flags, *tile, *tile, ROADTYPE_ROAD, road_axis, true, true);
	} else if (what == "stop" || what == "truckstop") {
		const RoadStopType stop = what == "stop" ? RoadStopType::Bus : RoadStopType::Truck;
		ret = Command<Commands::BuildRoadStop>::Do(flags, *tile, 1, 1, stop, true, AxisToDiagDir(*tile != end ? axis : road_axis), ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, NEW_STATION, false, INVALID_TILE);
	} else if (what == "stoprun" || what == "truckrun" || what == "tramrun") {
		const TileArea run(*tile, end);
		const RoadStopType stop = what == "truckrun" ? RoadStopType::Truck : RoadStopType::Bus;
		const RoadType stop_rt = what == "tramrun" ? ROADTYPE_TRAM : ROADTYPE_ROAD;
		const Axis run_axis = *tile != end ? axis : road_axis;
		ret = Command<Commands::BuildRoadStop>::Do(flags, run.tile, run.w, run.h, stop, true, AxisToDiagDir(run_axis), stop_rt, ROADSTOP_CLASS_DFLT, 0, NEW_STATION, false, INVALID_TILE);
	} else if (what == "stopremove") {
		const TileArea run(*tile, end);
		const RoadStopType stop = IsTileType(*tile, TileType::Station) && IsStationRoadStop(*tile) ? GetRoadStopType(*tile) : RoadStopType::Bus;
		ret = Command<Commands::RemoveRoadStop>::Do(flags, run.tile, run.w, run.h, stop, false);
	} else if (what == "bay") {
		const DiagDirection facing = *tile == end ? DiagDirection::NE : DiagdirBetweenTiles(*tile, end);
		ret = Command<Commands::BuildRoadStop>::Do(flags, *tile, 1, 1, RoadStopType::Bus, false, IsValidDiagDirection(facing) ? facing : DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, NEW_STATION, false, INVALID_TILE);
	} else if (what == "tunnel") {
		ret = Command<Commands::BuildTunnel>::Do(flags, *tile, TransportType::Road, ROADTYPE_ROAD);
	} else if (what == "canal") {
		ret = Command<Commands::BuildCanal>::Do(flags, end, *tile, WaterClass::Canal, false);
	} else if (what == "depot") {
		const DiagDirection facing = *tile == end ? DiagDirection::NE : DiagdirBetweenTiles(*tile, end);
		ret = Command<Commands::BuildRoadDepot>::Do(flags, *tile, motorway, IsValidDiagDirection(facing) ? facing : DiagDirection::NE);
	} else if (what == "roaddepot" || what == "tramdepot") {
		const DiagDirection facing = *tile == end ? DiagDirection::NE : DiagdirBetweenTiles(*tile, end);
		ret = Command<Commands::BuildRoadDepot>::Do(flags, *tile, what == "tramdepot" ? ROADTYPE_TRAM : ROADTYPE_ROAD, IsValidDiagDirection(facing) ? facing : DiagDirection::NE);
	} else if (what == "raildepot") {
		const DiagDirection facing = *tile == end ? DiagDirection::NE : DiagdirBetweenTiles(*tile, end);
		ret = Command<Commands::BuildRailDepot>::Do(flags, *tile, TestRailType(_current_company), IsValidDiagDirection(facing) ? facing : DiagDirection::NE);
		UpdateSignalsInBuffer();
	} else if (what == "land") {
		ret = Command<Commands::BuildObject>::Do(flags, *tile, OBJECT_OWNED_LAND, 0);
	} else if (what == "tree") {
		ret = Command<Commands::PlantTree>::Do(flags, end, *tile, TreeTypes{}, 1, false);
	} else if (what == "clear") {
		ret = Command<Commands::LandscapeClear>::Do(DoCommandFlags{DoCommandFlag::Execute}, *tile);
	} else if (what == "waypoint") {
		ret = Command<Commands::BuildRoadWaypoint>::Do(flags, *tile, road_axis, 1, 1, ROADSTOP_CLASS_WAYP, 0, StationID::Invalid(), false);
	} else if (what == "roadbridge" || what == "roadbridgeforce") {
		/* A forced bridge clears what stands on its heads, as a player's build does, so a head can go where a road runs on. */
		const BridgeType bridge_type = argv.size() > 7 ? ParseArg<uint>(argv[7]).value_or(INVALID_BRIDGE_TYPE) : plain_bridge(*tile, end);
		const DoCommandFlags bridge_flags = what == "roadbridgeforce" ? DoCommandFlags{DoCommandFlag::Execute} : flags;
		ret = Command<Commands::BuildBridge>::Do(bridge_flags, end, *tile, TransportType::Road, bridge_type, ROADTYPE_ROAD, BuildBridgeFlags::None);
	} else if (what == "waypointremove") {
		ret = Command<Commands::RemoveFromRoadWaypoint>::Do(flags, *tile, end);
	} else if (what == "lights") {
		ret = Command<Commands::BuildRoadLights>::Do(flags, *tile, false);
	} else if (what == "rail") {
		const Axis across = *tile != end ? axis : road_axis;
		ret = Command<Commands::BuildRail>::Do(flags, *tile, TestRailType(_current_company), AxisToTrack(OtherAxis(across)), BuildRailTrackFlags::None);
	} else if (what == "level") {
		ret = Command<Commands::LevelLand>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, end, *tile, false, LevelMode::Level);
	} else if (what == "convert" || what == "convertto") {
		ret = Command<Commands::ConvertRoad>::Do(flags, end, *tile, what == "convert" ? ROADTYPE_ROAD : motorway, false);
	} else {
		return false;
	}
	ProcessWalkMarks();
	report(fmt::format("try,{},{},{},{},{}", what, TileX(*tile), TileY(*tile), TileX(end), TileY(end)), ret);
	return true;
}

/** Lays, takes up and inspects diagonal road pieces as the first company, as the Road N-S and E-W drags do (DESIGN.md Diagonal roads). */
static bool ConPeepsDiagRoad(std::span<std::string_view> argv)
{
	auto coord = [&](size_t index) -> std::optional<TileIndex> {
		if (index + 1 >= argv.size()) return std::nullopt;
		const std::optional<uint> x = ParseArg<uint>(argv[index]);
		const std::optional<uint> y = ParseArg<uint>(argv[index + 1]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return std::nullopt;
		return TileXY(*x, *y);
	};
	const bool info = argv.size() == 4 && argv[1] == "info";
	const bool run = argv.size() >= 7 && (argv[1] == "build" || argv[1] == "remove" || argv[1] == "oneway" || argv[1] == "broke");
	const bool terraform = argv.size() == 5 && (argv[1] == "raise" || argv[1] == "lower");
	if (argv.size() == 4 && argv[1] == "ends") {
		const std::optional<TileIndex> tile = coord(2);
		if (!tile.has_value()) return false;
		std::string line = fmt::format("diagroad,ends,{},{}", TileX(*tile), TileY(*tile));
		if (IsRoadHalfPieceTile(*tile)) {
			static constexpr std::array<std::string_view, to_underlying(RoadPieceEnd::End)> end_names = {
				"run_on", "diagonal", "taper", "open", "straight", "v", "capped", "capped_through", "stock"};
			for (Track track : SetTrackBitIterator(GetRoadHalfPieces(*tile))) {
				const std::array<RoadPieceEnd, 2> ends = GetRoadPieceEnds(*tile, track);
				fmt::format_to(std::back_inserter(line), ",track,{},ends,{},{},drive,{},{}", to_underlying(track), end_names[to_underlying(ends[0])],
						end_names[to_underlying(ends[1])], to_underlying(GetRoadPieceDriveEnd(ends[0])), to_underlying(GetRoadPieceDriveEnd(ends[1])));
				if (!IsDiagonalMotorwayTile(*tile)) continue;
				/* Variants 2 and 3 draw beside a partner, 0 and 1 lone. */
				const auto [variant, slot] = GetMotorwayPieceVariant(*tile, track);
				if (variant != UINT_MAX) fmt::format_to(std::back_inserter(line), ",cut,{},{}", variant, slot);
			}
		}
		if (IsRoadHalfPiecePairTile(*tile)) {
			const uint cap = PairCapIndex(*tile);
			uint turns = 0;
			for (DiagDirection edge : EnumRange(DiagDirection::End)) {
				if (RoadHalfPiecePairTurnsAt(*tile, edge)) SetBit(turns, to_underlying(edge));
			}
			fmt::format_to(std::back_inserter(line), ",cap,{},turns,{}", cap == NO_PAIR_CAP ? -1 : static_cast<int>(cap), turns);
		}
		const RoadStraightBends bends = GetRoadStraightBends(*tile);
		for (uint edge = 0; edge < bends.size(); edge++) {
			if (bends[edge] != INVALID_TRACK) fmt::format_to(std::back_inserter(line), ",bend,{},{}", edge, to_underlying(bends[edge]));
		}
		if (!IsTileType(*tile, TileType::Road)) {
			fmt::format_to(std::back_inserter(line), ",roadcast,{}", TakesRoadCast(*tile) ? 1 : 0);
			if (IsTileType(*tile, TileType::Trees)) line += ",trees";
		}
		IConsolePrint(CC_INFO, "{}", line);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "nubs" && (argv[2] == "keep" || argv[2] == "take")) {
		_road_keep_dead_half_pieces = argv[2] == "keep";
		/* A test command that lays a straight runs no command, so its dead pieces wait for the tick. */
		TakeUpDeadRoadHalfPieces();
		IConsolePrint(CC_INFO, "diagroad,nubs,{}", argv[2]);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "count") {
		uint tiles = 0;
		uint pieces = 0;
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsRoadHalfPieceTile(tile)) continue;
			tiles++;
			pieces += CountBits(GetRoadHalfPieces(tile));
		}
		IConsolePrint(CC_INFO, "diagroad,count,tiles,{},pieces,{}", tiles, pieces);
		return true;
	}
	if (argv.size() >= 7 && argv.size() <= 9 && argv[1] == "look") {
		/* A shot's roadside without a town: the tile loop takes it back toward the town zone's, so shoot it paused. */
		static constexpr std::pair<std::string_view, Roadside> looks[] = {{"barren", Roadside::Barren}, {"grass", Roadside::Grass}, {"paved", Roadside::Paved},
				{"lights", Roadside::StreetLights}, {"trees", Roadside::Trees}};
		const std::optional<TileIndex> start = coord(2);
		const std::optional<TileIndex> end = coord(4);
		const auto look = std::ranges::find(looks, argv[6], &std::pair<std::string_view, Roadside>::first);
		const std::span<const std::string_view> flags = argv.subspan(7);
		const bool snow = std::ranges::find(flags, "snow") != flags.end();
		const bool works = std::ranges::find(flags, "works") != flags.end();
		const bool flags_known = std::ranges::all_of(flags, [](std::string_view flag) { return flag == "snow" || flag == "works"; });
		if (!start.has_value() || !end.has_value() || look == std::end(looks) || !flags_known) return false;
		uint changed = 0;
		/* Roadside and snow both change the walk, so each tile marks its zones as the tile loop's would. */
		const AutoRestoreBackup marking(_walk_zone_marking, true);
		for (TileIndex tile : TileArea(*start, *end)) {
			if (!IsNormalRoadTile(tile)) continue;
			MarkWalkTile(tile);
			/* Ended first, since the roadside holds the works and SetRoadside would drop them with their counter still set. */
			if (HasRoadWorks(tile)) TerminateRoadWorks(tile);
			SetRoadside(tile, look->second);
			if (IsOnSnowOrDesert(tile) != snow) ToggleSnowOrDesert(tile);
			if (works && !HasRoadWorks(tile) && !HasRoadHalfPieces(tile)) StartRoadWorks(tile);
			HalfPieceNeighboursChanged(tile);
			MarkTileDirtyByTile(tile);
			changed++;
		}
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "diagroad,look,{},{}", argv[6], changed);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "break") {
		/* Wear replaced breakdowns, so a test that needs one on a piece starts it by hand, as an emergency stop. */
		for (RoadVehicle *v : RoadVehicle::Iterate()) {
			if (!v->IsFrontEngine() || v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || v->breakdown_ctr != 0 || v->cur_speed == 0) continue;
			if (v->state > RVSB_TRACKDIR_MASK || !IsRoadHalfPieceTile(v->tile)) continue;
			v->breakdown_type = BREAKDOWN_EM_STOP;
			v->breakdown_delay = 100;
			v->breakdown_ctr = 2;
			IConsolePrint(CC_INFO, "diagroad,break,{},{},{}", v->index, TileX(v->tile), TileY(v->tile));
			return true;
		}
		IConsolePrint(CC_INFO, "diagroad,break,none");
		return true;
	}
	if (!info && !run && !terraform) {
		IConsolePrint(CC_HELP, "Diagonal road pieces as the first company. 'peeps_diagroad <build | remove> <x0> <y0> <x1> <y1> <upper | lower | left | right> [road | street | motorway | tram]' "
				"lays or takes up the run from x0 y0, whose piece lies on that half-tile track, to x1 y1, as a Road N-S or E-W drag does, in Road unless named, Street as a town. "
				"'peeps_diagroad oneway' with the same arguments drags with the one-way button down, laying what is missing and toggling each tile's way from x0 y0 toward x1 y1, "
				"on one tile the way the piece's first trackdir runs, or the other way with 'back' after the road type, as a click on either half of the piece. "
				"'peeps_diagroad broke' with the same arguments posts a build drag as the GUI does, from a company with no money and infinite money off, and prints what it spent. "
				"'peeps_diagroad info <x> <y>' prints the tile's pieces as half-tile track bits from TRACK_BIT_UPPER, its road bits, slope, foundation, the road tracks it offers, the trackdirs it offers, what walk zones read on it, the way set on its pieces as DisallowedRoadDirections and the RoadBits of the crosswalks it draws. "
				"'peeps_diagroad <raise | lower> <x> <y> <n | e | s | w>' raises or lowers that corner of the tile. Each change prints ok or refused with the error. "
				"'peeps_diagroad ends <x> <y>' prints each piece's end kinds by RoadPieceEnd name (stock on a lone piece or pair) and its drive table ends by RoadPieceDriveEnd, "
				"a diagonal motorway piece also its cut variant and slot (cut,<variant>,<slot>, variants 2 and 3 beside a partner), "
				"on a pair tile its joined cap by PairCapIndex (-1 for none) and the edges a vehicle turns at as a mask by DiagDirection, "
				"on a straight road each edge a piece's bend spreads across, with that piece's track, and on a tile with no road whether a neighbour's scene lays its road layer there (roadcast) and trees if it holds trees. "
				"'peeps_diagroad count' prints how many tiles on the map hold pieces, and how many pieces. "
				"'peeps_diagroad nubs <keep | take>' keeps dead pieces on junction tiles for a shot of the open stub, or has the game take them up again as in play, at once on the roads changed since the last tick. Single player only, and not saved. "
				"'peeps_diagroad look <x0> <y0> <x1> <y1> <barren | grass | paved | lights | trees> [snow] [works]' sets that roadside, and snow or none, and starts road works off the pieces when asked, on every normal road tile in the area, for a shot taken paused. "
				"'peeps_diagroad break' stops the first moving road vehicle on a piece with a breakdown and prints it, or none.");
		return true;
	}
	if (info) {
		const std::optional<TileIndex> tile = coord(2);
		if (!tile.has_value()) return false;
		const TrackBits pieces = IsNormalRoadTile(*tile) ? GetRoadHalfPieces(*tile) : TRACK_BIT_NONE;
		const Slope tileh = GetTileSlope(*tile);
		const Foundation foundation = pieces != TRACK_BIT_NONE ? GetRoadHalfFoundation(tileh, pieces) : Foundation::None;
		const RoadBits bits = MayHaveRoad(*tile) ? GetAnyRoadBits(*tile, RoadTramType::Road) : ROAD_NONE;
		const TrackdirBits ways = GetTileTrackStatus(*tile, TransportType::Road, to_underlying(RoadTramType::Road)).trackdirs;
		const TrackBits tracks = TrackdirBitsToTrackBits(ways);
		const uint way = pieces != TRACK_BIT_NONE ? GetRoadHalfPieceWay(*tile).base() : 0;
		IConsolePrint(CC_INFO, "diagroad,info,{},{},pieces,{},bits,{},slope,{},foundation,{},tracks,{},ways,{},walk,{},way,{},crosswalks,{}", TileX(*tile), TileY(*tile),
				static_cast<uint>(pieces) >> TRACK_UPPER, bits.base(), static_cast<uint>(tileh), to_underlying(foundation), static_cast<uint>(tracks),
				static_cast<uint>(ways), DescribeWalkTile(*tile), way, DrawnCrosswalkArms(*tile).base());
		return true;
	}

	CompanyID company = CompanyID::Invalid();
	for (const Company *c : Company::Iterate()) {
		company = c->index;
		break;
	}
	if (company == CompanyID::Invalid()) return false;
	/* Street is hidden from companies, so its pieces are laid as a town lays them, the town's. */
	const bool street = run && argv.size() > 7 && argv[7] == "street";
	const ActAs acting(street ? OWNER_TOWN : company);
	/* The game loop marks while it runs a command, and a console command runs outside it. */
	const AutoRestoreBackup marking(_walk_zone_marking, true);
	auto report = [&](std::string_view what, const CommandCost &ret) {
		/* As a command's end does, which a command run from the console skips. */
		TakeUpDeadRoadHalfPieces();
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "diagroad,{},{}", what, ret.Failed() ? fmt::format("refused,{}", ErrorText(ret)) : "ok");
	};

	if (terraform) {
		const std::optional<TileIndex> tile = coord(2);
		static const std::map<std::string_view, Slope> corners = {{"n", SLOPE_N}, {"e", SLOPE_E}, {"s", SLOPE_S}, {"w", SLOPE_W}};
		const auto corner = corners.find(argv[4]);
		if (!tile.has_value() || corner == corners.end()) return false;
		const CommandCost ret = Command<Commands::TerraformLand>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, *tile, corner->second, argv[1] == "raise");
		report(fmt::format("{},{},{},{}", argv[1], TileX(*tile), TileY(*tile), argv[4]), ret);
		return true;
	}

	const std::optional<TileIndex> start = coord(2);
	const std::optional<TileIndex> end = coord(4);
	static const std::map<std::string_view, Track> tracks = {{"upper", TRACK_UPPER}, {"lower", TRACK_LOWER}, {"left", TRACK_LEFT}, {"right", TRACK_RIGHT}};
	const auto track = tracks.find(argv[6]);
	if (!start.has_value() || !end.has_value() || track == tracks.end()) return false;
	static const std::map<std::string_view, RoadTypeLabel> labels = {{"road", ROADTYPE_LABEL_ROAD}, {"street", ROADTYPE_LABEL_STREET}, {"motorway", ROADTYPE_LABEL_MOTORWAY}, {"tram", ROADTYPE_LABEL_TRAM}};
	const auto label = labels.find(argv.size() > 7 ? argv[7] : std::string_view("road"));
	if (label == labels.end()) return false;
	const RoadType rt = GetRoadTypeByLabel(label->second, false);
	if (rt == INVALID_ROADTYPE) {
		IConsolePrint(CC_ERROR, "diagroad,no road type {}", argv[7]);
		return true;
	}
	const bool remove = argv[1] == "remove";
	DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildDiagonalRoad>());
	flags.Set(DoCommandFlag::Execute);
	const bool back = argv.size() > 8 && argv[8] == "back";
	if (argv[1] == "broke") {
		Company *c = Company::Get(company);
		const AutoRestoreBackup money(c->money, Money{0});
		const AutoRestoreBackup infinite(_settings_game.difficulty.infinite_money, false);
		const bool posted = Command<Commands::BuildDiagonalRoad>::Post(GetRoadTypeInfo(rt)->strings.err_build_road, *end, *start, rt, track->second, false, false, false);
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "diagroad,broke,{},{},{},{},{},{},{},spent {}", TileX(*start), TileY(*start), TileX(*end), TileY(*end), argv[6], label->first,
				posted ? "ok" : "refused", -c->money);
		return true;
	}
	const CommandCost ret = Command<Commands::BuildDiagonalRoad>::Do(flags, *end, *start, rt, track->second, remove, argv[1] == "oneway", back);
	report(fmt::format("{},{},{},{},{},{},{}", argv[1], TileX(*start), TileY(*start), TileX(*end), TileY(*end), argv[6], label->first), ret);
	return true;
}

/** Road tiles by road type and owner, so a test sees which type towns, companies and public roads laid (DESIGN.md Highways). */
static bool ConPeepsRoadTypes(std::span<std::string_view> argv)
{
	const bool list = argv.size() == 2 && argv[1] == "list";
	if (argv.empty() || (argv.size() > 1 && !list)) {
		IConsolePrint(CC_HELP, "Count road tiles by road type and owner: 'roadtypes,<label>,<speed limit as the game shows km/h>,town,<n>,company,<n>,none,<n>' a type. "
				"'peeps_roadtypes list' adds 'roadtile,<x>,<y>,<label>,<town | company | none>,<road bits>,<town ID | ->,<piece track bits>' a road tile, "
				"'onewaytile,<x>,<y>,<one-way bits>,<cached state>' a road tile with one-way bits or a cached state, and "
				"'oneway,flagged,<n>,stale,<n>,side,<n>,far,<n>' the one-way road tiles, the stale ones, and the kerb and far side junctions. Usage: 'peeps_roadtypes [list]'.");
		return true;
	}
	struct Owners { uint town = 0; uint company = 0; uint none = 0; };
	std::map<RoadType, Owners> counts;
	struct OneWays { uint flagged = 0; uint stale = 0; uint side = 0; uint far_side = 0; };
	OneWays one_ways;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!MayHaveRoad(tile)) continue;
		const RoadType rt = GetRoadTypeRoad(tile);
		if (rt == INVALID_ROADTYPE) continue;
		if (list && IsNormalRoadTile(tile)) {
			const DisallowedRoadDirections drd = GetDisallowedRoadDirections(tile);
			const RoadCachedOneWayState rcows = GetRoadCachedOneWayState(tile);
			if (rcows == RCOWS_SIDE_JUNCTION || rcows == RCOWS_SIDE_JUNCTION_NO_EXIT) one_ways.side++;
			if (rcows == RCOWS_SIDE_JUNCTION_FAR || rcows == RCOWS_SIDE_JUNCTION_FAR_NO_EXIT) one_ways.far_side++;
			if (drd.Any()) one_ways.flagged++;
			if (drd.Any() && static_cast<uint>(rcows) != drd.base()) one_ways.stale++;
			if (drd.Any() || rcows != RCOWS_NORMAL) IConsolePrint(CC_INFO, "onewaytile,{},{},{},{}", TileX(tile), TileY(tile), drd.base(), static_cast<uint>(rcows));
		}
		const Owner owner = GetRoadOwner(tile, RoadTramType::Road);
		Owners &owners = counts[rt];
		std::string_view kind = "company";
		if (owner == OWNER_TOWN) {
			owners.town++;
			kind = "town";
		} else if (owner == OWNER_NONE) {
			owners.none++;
			kind = "none";
		} else {
			owners.company++;
		}
		if (!list) continue;
		const std::string town = IsTileType(tile, TileType::Road) ? fmt::format("{}", GetTownIndex(tile)) : "-";
		const uint8_t bits = GetAnyRoadBits(tile, RoadTramType::Road, true).base();
		const TrackBits pieces = IsNormalRoadTile(tile) ? GetRoadHalfPieces(tile) : TRACK_BIT_NONE;
		IConsolePrint(CC_INFO, "roadtile,{},{},{},{},{},{},{}", TileX(tile), TileY(tile), GetRoadTypeInfo(rt)->label.AsString(), kind, bits, town, static_cast<uint>(pieces));
	}
	for (const auto &[rt, owners] : counts) {
		const RoadTypeInfo *rti = GetRoadTypeInfo(rt);
		IConsolePrint(CC_INFO, "roadtypes,{},{},town,{},company,{},none,{}", rti->label.AsString(), rti->max_speed / 2, owners.town, owners.company, owners.none);
	}
	if (list) IConsolePrint(CC_INFO, "oneway,flagged,{},stale,{},side,{},far,{}", one_ways.flagged, one_ways.stale, one_ways.side, one_ways.far_side);
	return true;
}

/** A company buys the free land round a tile, so nobody else can build on it, as a player would to keep a town off it. */
static bool ConPeepsOwnLand(std::span<std::string_view> argv)
{
	if (argv.size() != 5) {
		IConsolePrint(CC_HELP, "Buy every clear or wooded tile within a radius of a tile as a company, numbered from 1, so towns cannot build there. Usage: 'peeps_ownland <company> <x> <y> <radius>'.");
		return true;
	}
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	const std::optional<uint> x = ParseArg<uint>(argv[2]);
	const std::optional<uint> y = ParseArg<uint>(argv[3]);
	const std::optional<uint> radius = ParseArg<uint>(argv[4]);
	if (!company.has_value() || !x.has_value() || !y.has_value() || !radius.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	AutoRestoreBackup cur_company(_current_company, *company);
	/* A player buys a few tiles a frame, and a test buys the whole area at once. */
	AutoRestoreBackup land_limit(Company::Get(*company)->purchase_land_limit, UINT32_MAX);
	OrthogonalTileArea area(TileXY(*x, *y), 1, 1);
	area.Expand(*radius);
	uint bought = 0;
	for (TileIndex tile : area) {
		if (!IsTileType(tile, TileType::Clear) && !IsTileType(tile, TileType::Trees)) continue;
		if (Command<Commands::BuildObject>::Do({DoCommandFlag::Execute}, tile, OBJECT_OWNED_LAND, 0).Succeeded()) bought++;
	}
	IConsolePrint(CC_INFO, "ownland,{} tiles bought", bought);
	return true;
}

/** Each company's money, numbered from 1, for a corridor line to show who paid and who got paid back. */
static std::string CorridorMoney()
{
	std::string text;
	for (const Company *c : Company::Iterate()) text += fmt::format(",money {} {}", c->index.base() + 1, c->money);
	return text;
}

/** The corridor area command @p argv names from index 2: company, two corner tiles and an optional "diag". */
struct CorridorArea {
	CompanyID company;
	TileIndex start;
	TileIndex end;
	bool diagonal;
};

static std::optional<CorridorArea> CorridorAreaArgument(std::span<std::string_view> argv)
{
	if (argv.size() != 7 && !(argv.size() == 8 && argv[7] == "diag")) return std::nullopt;
	const std::optional<CompanyID> company = CompanyArgument(argv[2]);
	const std::array<std::optional<uint>, 4> coords = {ParseArg<uint>(argv[3]), ParseArg<uint>(argv[4]), ParseArg<uint>(argv[5]), ParseArg<uint>(argv[6])};
	if (!company.has_value() || std::ranges::any_of(coords, [](const std::optional<uint> &c) { return !c.has_value(); })) return std::nullopt;
	if (*coords[0] >= Map::SizeX() || *coords[2] >= Map::SizeX() || *coords[1] >= Map::SizeY() || *coords[3] >= Map::SizeY()) return std::nullopt;
	return CorridorArea{*company, TileXY(*coords[0], *coords[1]), TileXY(*coords[2], *coords[3]), argv.size() == 8};
}

/** Town characters (DESIGN.md Town character): list them with what they were scored from, set one, or found a town as a game script would. */
static bool ConPeepsCharacter(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Town characters. 'list' prints each town with its character, what it was scored from (residents, sea tiles near and wide, bay in thousandths, river mouth, river, "
				"height, spread of heights, coast and mountain tags, industries in reach) and the town it split off from, then each character's share in percent. "
				"'set <town> <character>' sets one, where character is country, trade, port, works, resort or university. 'found <x> <y> <name>' founds a small town there as a game "
				"script would and prints the character it took, the first in generation's order short of its share that its place fits. Usage: 'peeps_character list | set <town> <character> | found <x> <y> <name>'.");
		return true;
	}
	if (argv[1] == "list") {
		std::array<uint, to_underlying(TownCharacter::End)> counts{};
		for (const Town *town : Town::Iterate()) {
			const TownCharacterPlace place = ReadTownCharacterPlace(town);
			counts[to_underlying(town->character)]++;
			IConsolePrint(CC_INFO, "character,town {},{}x{},{},residents {},sea near {},sea wide {},bay {},mouth {},river {},height {},rough {},coast {},mountain {},works {},founder {}",
					town->index, TileX(town->xy), TileY(town->xy), TownCharacterName(town->character), place.population, place.sea_near, place.sea_wide, place.bay,
					place.mouth ? 1 : 0, place.river ? 1 : 0, place.height, place.rough, (place.tags & PEEP_TOWN_COAST) != 0 ? 1 : 0, (place.tags & PEEP_TOWN_MOUNTAIN) != 0 ? 1 : 0,
					place.works, Town::IsValidID(town->founder) ? static_cast<int>(town->founder.base()) : -1);
		}
		const uint total = std::max<uint>(1, static_cast<uint>(Town::GetNumItems()));
		std::string shares = "character,shares";
		for (uint c = 0; c < to_underlying(TownCharacter::End); c++) {
			shares += fmt::format(",{} {} ({}%)", TownCharacterName(static_cast<TownCharacter>(c)), counts[c], (counts[c] * 100 + total / 2) / total);
		}
		IConsolePrint(CC_INFO, "{}", shares);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "set") {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		const std::optional<TownCharacter> character = ParseTownCharacter(argv[3]);
		if (!id.has_value() || !character.has_value() || !Town::IsValidID(*id)) return false;
		Town *town = Town::Get(*id);
		town->character = *character;
		SetWindowDirty(WindowClass::TownView, town->index);
		SetWindowDirty(WindowClass::TownAuthority, town->index);
		IConsolePrint(CC_INFO, "character,set,town {},{}", town->index, TownCharacterName(town->character));
		return true;
	}
	if (argv.size() == 5 && argv[1] == "found") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const std::string name{argv[4]};
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		const CommandCost result = Command<Commands::FoundTown>::Do(DoCommandFlag::Execute, TileXY(*x, *y), TownSize::Small, false, _settings_game.economy.town_layout, false, 0, name);
		if (result.Failed()) {
			IConsolePrint(CC_INFO, "character,found,{}x{},failed", *x, *y);
			return true;
		}
		for (const Town *town : Town::Iterate()) {
			if (town->GetCachedName() != name) continue;
			IConsolePrint(CC_INFO, "character,found,town {},{}x{},{}", town->index, TileX(town->xy), TileY(town->xy), TownCharacterName(town->character));
		}
		return true;
	}
	return false;
}

/** Corridor orders (DESIGN.md Corridor deal): list them, and buy, cancel or bulldoze as a company the way its player would. */
static bool ConPeepsCorridor(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Corridor orders. 'list' prints each order (town, company from 1, homes cleared and ordered, residents left, refund, waits) and each ordered house "
				"(north tile, tile bits, residents, places, peep days grey, price, grey). 'towns' lists towns by residents with whether they grow or why not, 'multi <count>' lists buildings of more than one tile, 'bighouse <x> <y> [type]' places the first building bigger than a tile that fits there over the houses there, homes first, or the type given, 'tile <x> <y>' prints a tile's house (with its removal rating and whether towns may not remove it), owned land owner or bare ground, 'clear <x> <y>' has the town clear a grey house's north tile now, 'estimate' prints the drag tooltip's numbers, 'buy' prints them and buys the area "
				"as Buy land does with the rate limit lifted, with the company's rating in each town whose houses it covers before and after, 'cancel' cancels a company's order with a town, 'bulldoze' clears a tile as a company, 'protect' sets or clears one house type's protected flag, as a set that flags only a big house's north tile would. Each change prints every "
				"company's money after. Usage: 'peeps_corridor list | towns | multi <count> | bighouse <x> <y> [type] | tile|clear <x> <y> | estimate|buy <company> <x1> <y1> <x2> <y2> [diag] | cancel <company> <town> | bulldoze <company> <x> <y> | protect <type> <0|1>'.");
		return true;
	}
	if (argv[1] == "towns") {
		for (const Town *town : TownsByResidents()) {
			IConsolePrint(CC_INFO, "corridor,town {},{}x{},residents {},houses {},growing {},{}", town->index, TileX(town->xy), TileY(town->xy), town->cache.population,
					town->cache.num_houses, town->flags.Test(TownFlag::IsGrowing) ? 1 : 0, PeepTownMayGrow(town) ? std::string("grows") : StrMakeValid(PeepGrowthCauseText(town), {}));
		}
		return true;
	}
	if (argv.size() == 4 && argv[1] == "tile") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const TileIndex tile = TileXY(*x, *y);
		std::string kind;
		if (IsTileType(tile, TileType::House)) {
			HouseID north_type = GetHouseType(tile);
			[[maybe_unused]] const TileIndexDiff to_north = GetHouseNorthPart(north_type);
			const HouseSpec *north_spec = HouseSpec::Get(north_type);
			const bool town_protected = north_spec->extra_flags.Test(HouseExtraFlag::BuildingIsProtected) || IsHousePlayerProtected(tile);
			kind = fmt::format("house {},town {},grey {},removal rating {},town protected {}", GetHouseType(tile), GetTownIndex(tile), IsPeepCorridorGrey(tile) ? 1 : 0,
					north_spec->remove_rating_decrease, town_protected ? 1 : 0);
		} else if (IsTileType(tile, TileType::Object) && GetObjectType(tile) == OBJECT_OWNED_LAND) {
			kind = fmt::format("owned land,company {}", GetTileOwner(tile).base() + 1);
		} else if (IsTileType(tile, TileType::Clear)) {
			kind = "bare";
		} else {
			kind = fmt::format("tile type {}", to_underlying(GetTileType(tile)));
		}
		IConsolePrint(CC_INFO, "corridor,tile,{}x{},{}", *x, *y, kind);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "clear") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		IConsolePrint(CC_INFO, "corridor,clear,{}x{},{}", *x, *y, ClearGreyCorridorHouse(TileXY(*x, *y)) ? "ok" : "not grey");
		return true;
	}
	if ((argv.size() == 4 || argv.size() == 5) && argv[1] == "bighouse") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const std::optional<uint> wanted = argv.size() == 5 ? ParseArg<uint>(argv[4]) : std::nullopt;
		AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
		AutoRestoreBackup place(_settings_game.economy.place_houses, PlaceHouses::AllowedConstructed);
		std::string refusals;
		/* Homes first, though the sets here have no home bigger than a tile: the bigger buildings are workplaces and hotels. */
		std::vector<const HouseSpec *> specs;
		for (const HouseSpec &spec : HouseSpec::Specs()) {
			if (wanted.has_value() && spec.Index() != *wanted) continue;
			if (spec.enabled && spec.building_flags.Any(BUILDING_HAS_2_TILES)) specs.push_back(&spec);
		}
		std::ranges::stable_sort(specs, std::greater{}, [](const HouseSpec *spec) { return HouseResidents(spec) > 0; });
		for (const HouseSpec *spec : specs) {
			const CommandCost ret = Command<Commands::PlaceHouse>::Do({DoCommandFlag::Execute}, TileXY(*x, *y), spec->Index(), false, TownID::Invalid(), true);
			if (ret.Failed()) {
				refusals += fmt::format(",{} {}", spec->Index(), ErrorText(ret));
				continue;
			}
			IConsolePrint(CC_INFO, "corridor,bighouse,{}x{},type {},residents {},jobs {},beds {}", *x, *y, spec->Index(), HouseResidents(spec), HouseJobs(spec), HouseBeds(spec));
			return true;
		}
		IConsolePrint(CC_INFO, "corridor,bighouse,{}x{},none fits{}", *x, *y, refusals);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "multi") {
		const uint count = ParseArg<uint>(argv[2]).value_or(0);
		uint found = 0;
		for (const auto &[north, building] : _peep_world.buildings) {
			if (found >= count) break;
			if (!IsTileType(north, TileType::House)) continue;
			const BuildingFlags size = HouseSpec::Get(GetHouseType(north))->building_flags;
			if (!size.Any(BUILDING_HAS_2_TILES)) continue;
			IConsolePrint(CC_INFO, "corridor,multi,{}x{},town {},residents {},jobs {},size {}", TileX(north), TileY(north), GetTownIndex(north), building.residents, building.jobs,
					size.Test(BuildingFlag::Size2x2) ? "2x2" : size.Test(BuildingFlag::Size2x1) ? "2x1" : "1x2");
			found++;
		}
		return true;
	}
	if (argv[1] == "list") {
		for (const Town *town : Town::Iterate()) {
			for (const PeepCorridorRow &row : PeepCorridorRows(town->index)) {
				IConsolePrint(CC_INFO, "corridor,order,town {},company {},cleared {},homes {},residents {},refund {},waits {}", town->index, row.company.base() + 1, row.cleared,
						row.homes, row.residents, row.refund, row.waits ? 1 : 0);
			}
		}
		for (const auto &[north, house] : _peep_world.corridor_houses) {
			const auto building = _peep_world.buildings.find(north);
			const uint places = building == _peep_world.buildings.end() ? 0 : building->second.places;
			IConsolePrint(CC_INFO, "corridor,house,{}x{},town {},company {},tiles {},residents {},places {},days {},price {},grey {}", TileX(north), TileY(north), GetTownIndex(north),
					house.company.base() + 1, house.tiles, house.residents, places, house.days, house.price, IsPeepHouseGrey(north) ? 1 : 0);
		}
		IConsolePrint(CC_INFO, "corridor,totals,houses {},cleared tiles {},outline tiles {},rehoused {},cleared {}", _peep_world.corridor_houses.size(),
				_peep_world.corridor_cleared.size(), PeepCorridorTiles().size(), _peep_trip_stats.corridor_rehoused, _peep_trip_stats.corridor_cleared);
		return true;
	}
	if (argv[1] == "estimate" || argv[1] == "buy") {
		const std::optional<CorridorArea> area = CorridorAreaArgument(argv);
		if (!area.has_value()) return false;
		/* A player buys a few tiles a frame, and a test buys the whole area at once. */
		AutoRestoreBackup land_limit(Company::Get(area->company)->purchase_land_limit, UINT32_MAX);
		const PeepCorridorDrag drag = EstimatePeepCorridor(area->start, area->end, area->diagonal, area->company);
		for (const PeepCorridorEstimate &estimate : drag.towns) {
			IConsolePrint(CC_INFO, "corridor,estimate,town {},homes {},at once {},people {},price {},months {},waits {}", estimate.town, estimate.homes, estimate.at_once,
					estimate.people, estimate.price, estimate.months, estimate.waits ? 1 : 0);
		}
		IConsolePrint(CC_INFO, "corridor,estimate,open land {},price {}", drag.open_tiles, drag.open_price);
		for (const FarmDragLoss &loss : drag.farms) {
			IConsolePrint(CC_INFO, "corridor,estimate,farm {},dragged {},lost {},price {},output -{},closes {}", loss.farm, loss.dragged, loss.lost.size(),
					loss.Price(), loss.OutputDropPercent(), loss.Closes() ? 1 : 0);
		}
		if (argv[1] == "estimate") return true;
		btree::btree_map<TownID, int> ratings_before;
		for (OrthogonalOrDiagonalTileIterator iter(area->start, area->end, area->diagonal); *iter != INVALID_TILE; ++iter) {
			if (!IsTileType(*iter, TileType::House)) continue;
			const TownID town = GetTownIndex(*iter);
			ratings_before.try_emplace(town, Town::Get(town)->ratings[area->company]);
		}
		AutoRestoreBackup cur_company(_current_company, area->company);
		/* With the flags a player's command runs with, so it refuses what Buy land refuses. */
		const DoCommandFlags buy_flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::PurchaseLandArea>()).Set(DoCommandFlag::Execute);
		const CommandCost ret = Command<Commands::PurchaseLandArea>::Do(buy_flags, area->end, area->start, area->diagonal);
		std::string ratings;
		for (const auto &[town, before] : ratings_before) ratings += fmt::format(",town {} rating {} to {}", town, before, Town::Get(town)->ratings[area->company]);
		IConsolePrint(CC_INFO, "corridor,buy,{},cost {}{}{}", ret.Succeeded() ? "ok" : ErrorText(ret), ret.GetCost(), ratings, CorridorMoney());
		return true;
	}
	if (argv.size() == 4 && argv[1] == "cancel") {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<uint> town = ParseArg<uint>(argv[3]);
		if (!company.has_value() || !town.has_value() || !Town::IsValidID(*town)) return false;
		AutoRestoreBackup cur_company(_current_company, *company);
		const CommandCost ret = Command<Commands::CancelCorridor>::Do({DoCommandFlag::Execute}, static_cast<TownID>(*town));
		IConsolePrint(CC_INFO, "corridor,cancel,{},cost {}{}", ret.Succeeded() ? "ok" : ErrorText(ret), ret.GetCost(), CorridorMoney());
		return true;
	}
	if (argv.size() == 4 && argv[1] == "protect") {
		const std::optional<uint> type = ParseArg<uint>(argv[2]);
		const std::optional<uint> on = ParseArg<uint>(argv[3]);
		if (!type.has_value() || !on.has_value() || *type >= HouseSpec::Specs().size()) return false;
		HouseSpec *spec = HouseSpec::Get(*type);
		spec->extra_flags.Set(HouseExtraFlag::BuildingIsProtected, *on != 0);
		IConsolePrint(CC_INFO, "corridor,protect,type {},{}", *type, *on != 0 ? 1 : 0);
		return true;
	}
	if (argv.size() == 5 && argv[1] == "bulldoze") {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<uint> x = ParseArg<uint>(argv[3]);
		const std::optional<uint> y = ParseArg<uint>(argv[4]);
		if (!company.has_value() || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		AutoRestoreBackup cur_company(_current_company, *company);
		const CommandCost ret = Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute}, TileXY(*x, *y));
		IConsolePrint(CC_INFO, "corridor,bulldoze,{},cost {}{}", ret.Succeeded() ? "ok" : ErrorText(ret), ret.GetCost(), CorridorMoney());
		return true;
	}
	return false;
}

/* Industry crews and stocks. */

/** A plane line from the town at a population rank to the nearest industry 16 to 64 tiles out. Prints the industry ID. */
static bool ConPeepsWorkline(std::span<std::string_view> argv)
{
	if (argv.empty()) return true;
	const uint rank = argv.size() > 1 ? ParseArg<uint32_t>(argv[1]).value_or(0) : 0;
	const uint planes = argv.size() > 2 ? ParseArg<uint32_t>(argv[2]).value_or(3) : 3;
	const std::vector<const Town *> ranked = TownsByResidents();
	if (rank >= ranked.size()) return true;
	const Town *town = ranked[rank];
	const Industry *best = nullptr;
	uint best_distance = UINT_MAX;
	for (const Industry *ind : Industry::Iterate()) {
		const PeepCrew *crew = PeepIndustryCrew(ind->index);
		if (crew == nullptr || IsPeepStoreType(ind->type)) continue;
		const uint distance = DistanceManhattan(crew->tile, town->xy);
		if (distance < 16 || distance > 64 || distance >= best_distance) continue;
		best = ind;
		best_distance = distance;
	}
	if (best == nullptr) {
		IConsolePrint(CC_ERROR, "workline: no industry");
		return true;
	}
	const bool made = !Company::IsValidID(_local_company);
	const CompanyID owner = TestCompany();
	TestLineBuild build(owner, made);
	const ActAs acting(owner);
	Company::Get(owner)->money = 1'000'000'000;
	const std::array<TileIndex, 2> spots = {town->xy, PeepIndustryCrew(best->index)->tile};
	const std::array<uint, 2> radii = {14, 6};
	const uint8_t runway = TestLineRunway(owner, true, TestLineLeg(spots, radii[0]));
	std::array<StationID, 2> stations;
	for (uint i = 0; i < 2; i++) {
		stations[i] = build.Airport(BuildTestAirportNear(spots[i], radii[i], runway, false));
		if (stations[i] == StationID::Invalid()) {
			IConsolePrint(CC_ERROR, "workline: no land for airport {}", i);
			return true;
		}
	}
	if (!best->stations_near.contains(Station::Get(stations[1]))) IConsolePrint(CC_ERROR, "workline: the airport misses the industry");
	const uint leg_squared = TestLineLegSquared(stations);
	const EngineID plane = TestPlane(owner, true, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "workline: no plane flies {} tiles", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("workline", plane, stations)) return true;
	for (uint i = 0; i < planes; i++) {
		if (build.Plane(plane, stations, Station::Get(stations[i % 2])->airport.GetHangarTile(0))) continue;
		IConsolePrint(CC_ERROR, "workline: plane {} not built", i);
		return true;
	}
	build.Open();
	IConsolePrint(CC_INFO, "workline,{},{},{},{},{}", best->index, town->index, best_distance, stations[0], stations[1]);
	return true;
}

/** Duties of @p roster's day that start at night, from 20:00 to 03:59, and how many of them have a worker today. */
static std::pair<uint, uint> RosterNightDuties(const PeepRoster &roster)
{
	uint duties = 0;
	uint filled = 0;
	for (const PeepShiftFill &shift : PeepRosterShifts(roster, _scaled_tick_counter)) {
		if (!IsPeepNightShiftStart(shift.minute)) continue;
		duties += shift.duties;
		filled += shift.filled;
	}
	return {duties, filled};
}

/**
 * Each industry type's crews: how many industries, their mean, least and most jobs, the type's figure, the workers held, the last day's shifts, the mean
 * output and last month's production, and the workers on night shifts or seated on today's night duties. Then the night workers of every workplace against
 * all workers.
 */
static void PrintCrewTypes()
{
	struct TypeJobs {
		uint industries = 0;
		uint64_t jobs = 0;
		uint least = UINT_MAX;
		uint most = 0;
		uint64_t held = 0;
		uint64_t turnout = 0;
		uint64_t output = 0;
		uint64_t produced = 0;
		uint64_t night = 0;
	};
	std::map<IndustryType, TypeJobs> types;
	for (const Industry *ind : Industry::Iterate()) {
		const PeepCrew *crew = PeepIndustryCrew(ind->index);
		if (crew == nullptr) continue;
		TypeJobs &type = types[ind->type];
		type.industries++;
		type.jobs += crew->jobs;
		type.least = std::min<uint>(type.least, crew->jobs);
		type.most = std::max<uint>(type.most, crew->jobs);
		const PeepBuilding &workplace = _peep_world.buildings.find(crew->tile)->second;
		type.held += workplace.workers;
		type.turnout += crew->turnout;
		type.output += crew->output;
		for (const auto &p : ind->Produced()) type.produced += p.history[LAST_MONTH].production;
		type.night += workplace.night_workers;
		if (const PeepRoster *roster = PeepRosterAt(SiteKey(crew->tile)); roster != nullptr) type.night += RosterNightDuties(*roster).second;
	}
	for (const auto &[type, jobs] : types) {
		const uint16_t figure = PeepStoreJobs(type).value_or(PeepCrewFigure(type));
		IConsolePrint(CC_INFO, "crewtype,{},{},industries {},jobs mean {:.1f} least {} most {},figure {},held {},turnout {},output {:.0f}%,produced {},night {}", type,
				GetString(GetIndustrySpec(type)->name), jobs.industries, static_cast<double>(jobs.jobs) / jobs.industries, jobs.least, jobs.most, figure, jobs.held,
				jobs.turnout, jobs.output * 100.0 / PEEP_OUTPUT_ONE / jobs.industries, jobs.produced, jobs.night);
	}
	uint64_t workers = 0;
	uint64_t night = 0;
	for (const auto &[tile, building] : _peep_world.buildings) {
		workers += building.workers;
		night += building.night_workers;
	}
	for (const auto &[tile, roster] : _peep_world.rosters) night += RosterNightDuties(roster).second;
	IConsolePrint(CC_INFO, "crewnight,night workers {},workers {},share {:.1f}%", night, workers, workers == 0 ? 0.0 : night * 100.0 / workers);
}

/** Print each offshore platform's crew aboard and food stock, for the platform scene (tools/platform). */
/** A minute of the day as HH:MM, or --:-- for none. */
static std::string ClockText(uint16_t minute)
{
	if (minute == UINT16_MAX) return "--:--";
	return fmt::format("{:02}:{:02}", minute / 60, minute % 60);
}

/** Print the water depth bands and coast reach, as tools/worldgen/depth_model.py prints them, or one tile's depth. */
static bool ConPeepsDepth(std::span<std::string_view> argv)
{
	if (argv.size() == 2 || argv.size() > 3) {
		IConsolePrint(CC_HELP, "Print each depth band's share of the water, the share of coast tiles with shallow, medium and deep water within 3 tiles and the share of flat water and shore tiles that draw sand, "
				"or the depth of one tile in metres. 'bench <n>' times <n> whole screen redraws with the depth shading and without, once the console is closed. "
				"Usage: 'peeps_depth [<x> <y> | bench <n>]'.");
		return true;
	}
	if (argv.size() == 3 && argv[1] == "bench") {
		const std::optional<uint32_t> redraws = ParseInteger<uint32_t>(argv[2]);
		if (!redraws.has_value() || *redraws == 0) {
			IConsolePrint(CC_ERROR, "Give a number of redraws.");
			return true;
		}
		QueueWaterShadeBench(*redraws);
		IConsolePrint(CC_INFO, "depth bench queued, close the console");
		return true;
	}
	if (argv.size() == 3) {
		const std::optional<uint32_t> x = ParseInteger<uint32_t>(argv[1]);
		const std::optional<uint32_t> y = ParseInteger<uint32_t>(argv[2]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) {
			IConsolePrint(CC_ERROR, "No such tile.");
			return true;
		}
		const TileIndex tile = TileXY(*x, *y);
		IConsolePrint(CC_INFO, "depth,{},{},water {},{:.1f} m", *x, *y, HasTileWaterGround(tile) ? "yes" : "no", GetWaterDepth(tile) / 10.0);
		return true;
	}
	const worldgen::DepthStats stats = worldgen::MeasureWaterDepth();
	const auto share = [](uint64_t part, uint64_t whole) { return whole == 0 ? 0.0 : part * 100.0 / whole; };
	static constexpr std::array<std::string_view, 4> BANDS = {"flats 0-3 m", "shallow 3-7 m", "medium 7-12 m", "deep 12 m and more"};
	for (size_t b = 0; b < BANDS.size(); b++) {
		IConsolePrint(CC_INFO, "depth,band,{},{:.1f}% of {} water tiles", BANDS[b], share(stats.band[b], stats.water), stats.water);
	}
	static constexpr std::array<std::string_view, 3> REACH = {"shallow or deeper", "medium or deeper", "deep"};
	for (size_t k = 0; k < REACH.size(); k++) {
		IConsolePrint(CC_INFO, "depth,coast,{} water within 3 tiles,{:.1f}% of {} coast tiles", REACH[k], share(stats.reach[k], stats.coast), stats.coast);
	}
	/* The tiles the look can draw sand on, flat water and shores, by their corners. */
	uint64_t water = 0;
	uint64_t sand = 0;
	uint64_t flats = 0;
	for (uint y = 0; y < Map::SizeY(); y++) {
		for (uint x = 0; x < Map::SizeX(); x++) {
			const TileIndex tile = TileXY(x, y);
			const bool flat_water = HasTileWaterGround(tile) && GetTileSlope(tile) == SLOPE_FLAT;
			const bool shore = IsTileType(tile, TileType::Water) && IsCoast(tile);
			if (!flat_water && !shore) continue;
			const WaterCorners corners = GetWaterCorners(x, y);
			const uint8_t shallowest = *std::min_element(corners.depth.begin(), corners.depth.end());
			water++;
			if (WaterSandMask(corners) != 0) sand++;
			if (GetDepthBand(shallowest) == DepthBand::Flats) flats++;
		}
	}
	IConsolePrint(CC_INFO, "depth,look,sand on {:.1f}% of {} flat water and shore tiles, a flats corner on {:.1f}%", share(sand, water), water, share(flats, water));
	return true;
}

/** Ship drafts against water depth: carve test depths, list each ship's need, and time the water regions and paths. */
static bool ConPeepsShipDepth(std::span<std::string_view> argv)
{
	if (argv.size() == 7 && argv[1] == "set") {
		const std::optional<uint32_t> x0 = ParseInteger<uint32_t>(argv[2]);
		const std::optional<uint32_t> y0 = ParseInteger<uint32_t>(argv[3]);
		const std::optional<uint32_t> x1 = ParseInteger<uint32_t>(argv[4]);
		const std::optional<uint32_t> y1 = ParseInteger<uint32_t>(argv[5]);
		const std::optional<uint32_t> dm = ParseInteger<uint32_t>(argv[6]);
		if (!x0 || !y0 || !x1 || !y1 || !dm || *x1 >= Map::SizeX() || *y1 >= Map::SizeY() || *x0 > *x1 || *y0 > *y1 || *dm > WATER_DEPTH_MAX) {
			IConsolePrint(CC_ERROR, "shipdepth: bad area or depth");
			return true;
		}
		uint changed = 0;
		for (uint32_t y = *y0; y <= *y1; y++) {
			for (uint32_t x = *x0; x <= *x1; x++) {
				const TileIndex tile = TileXY(x, y);
				if (!HasTileWaterGround(tile)) continue;
				ChangeWaterDepth(tile, static_cast<uint8_t>(*dm));
				changed++;
			}
		}
		/* Unlike a dredge this can make water shallower, so every loading ship works its cap out again, capped or not. */
		for (const Ship *v : Ship::IterateFrontOnly()) MarkShipLoadCapStale(v);
		IConsolePrint(CC_INFO, "shipdepth,set,{} water tiles at {:.1f} m", changed, *dm / 10.0);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "regions") {
		const auto start = std::chrono::steady_clock::now();
		const WaterRegionDepthStats stats = RebuildAllWaterRegions();
		const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
		IConsolePrint(CC_INFO, "shipdepth,regions,{}x{},{} with water,{} split by depth,{} labellings,{} bytes,{} ms", Map::SizeX(), Map::SizeY(), stats.regions, stats.split_regions,
				stats.labellings, stats.bytes, us / 1000.0);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "path") {
		const uint rounds = ParseInteger<uint>(argv[2]).value_or(1);
		uint ships = 0;
		uint found = 0;
		const auto start = std::chrono::steady_clock::now();
		for (uint round = 0; round < rounds; round++) {
			for (const Ship *v : Ship::Iterate()) {
				if (!v->IsPrimaryVehicle() || v->dest_tile == INVALID_TILE || v->vehstatus.Test(VehState::Hidden)) continue;
				ShipPathCache cache;
				bool path_found = false;
				YapfShipChooseTrack(v, v->tile, path_found, cache);
				ships++;
				if (path_found) found++;
			}
		}
		const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
		IConsolePrint(CC_INFO, "shipdepth,path,{} searches,{} found,{:.1f} us each", ships, found, ships == 0 ? 0.0 : static_cast<double>(us) / ships);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "industries") {
		std::map<IndustryType, std::array<uint, 3>> types;
		for (const Industry *ind : Industry::Iterate()) {
			if (!IsPeepBoatCrewType(ind->type) && !IsPeepPlatformType(ind->type) && !IsPeepFishFarmType(ind->type)) continue;
			auto [entry, fresh] = types.try_emplace(ind->type, std::array<uint, 3>{0, WATER_DEPTH_MAX, 0});
			std::array<uint, 3> &row = entry->second;
			row[0]++;
			for (const TileIndex tile : ind->location) {
				if (!IsTileType(tile, TileType::Industry) || GetIndustryIndex(tile) != ind->index || !IsTileOnWater(tile)) continue;
				row[1] = std::min<uint>(row[1], GetWaterDepth(tile));
				row[2] = std::max<uint>(row[2], GetWaterDepth(tile));
			}
		}
		for (const auto &[type, row] : types) {
			IConsolePrint(CC_INFO, "shipdepth,industry,{},{} built,depth {:.1f} to {:.1f} m", GetString(GetIndustrySpec(type)->name), row[0], row[1] / 10.0, row[2] / 10.0);
		}
		return true;
	}
	if (argv.size() == 5 && argv[1] == "refit") {
		const std::optional<uint> index = ParseInteger<uint>(argv[2]);
		const std::optional<uint> part = ParseInteger<uint>(argv[3]);
		const CargoType cargo = CargoOfLabel(argv[4]);
		const Ship *front = index.has_value() ? Ship::GetIfValid(*index) : nullptr;
		if (front == nullptr || !front->IsPrimaryVehicle() || !part.has_value() || *part == 0 || !IsValidCargoType(cargo)) {
			IConsolePrint(CC_ERROR, "shipdepth: bad ship, hold or cargo");
			return true;
		}
		const Vehicle *hold = front;
		for (uint i = 1; i < *part && hold != nullptr; i++) hold = hold->Next();
		if (hold == nullptr) {
			IConsolePrint(CC_ERROR, "shipdepth: ship {} has no hold {}", *index, *part);
			return true;
		}
		const AutoRestoreBackup<CompanyID> current(_current_company, front->owner);
		const CommandCost ret = Command<Commands::RefitVehicle>::Do({DoCommandFlag::Execute}, hold->index, cargo, 0, false, false, 1);
		IConsolePrint(CC_INFO, "shipdepth,refit,{},hold {},{},{}", *index, *part, argv[4], ret.Succeeded() ? "ok" : "refused");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "port") {
		const Town *port = Town::GetIfValid(0);
		if (port == nullptr) {
			IConsolePrint(CC_ERROR, "shipdepth: no town 0");
			return true;
		}
		IConsolePrint(CC_INFO, "shipdepth,port,{},{},coast water {:.1f} m deep within 3 tiles of shore", port->GetCachedName(), TileText(port->xy), CoastDepthNear(port->xy, 6) / 10.0);
		return true;
	}
	if (argv.size() != 1) {
		IConsolePrint(CC_HELP, "Ship drafts against water depth. Plain: each ship's drafts, need now, load cap, tile and its depth, the water region patches it can sail from and whether it is lost. "
				"'set' gives the water tiles of an area a depth in decimetres, 'regions' labels every water region afresh and prints what the depth steps keep and the time, "
				"'path' times each running ship's path search over that many rounds, 'industries' counts each sea industry type and the depth under it, "
				"'port' prints the deepest water near town 0's shore, 'refit' refits one hold of a ship in its depot as its owner. "
				"Usage: 'peeps_shipdepth [set <x0> <y0> <x1> <y1> <dm> | regions | path <rounds> | industries | port | refit <vehicle> <hold> <cargo label>]'.");
		return true;
	}
	uint parts = 0;
	uint holds_built = 0;
	for (const Ship *v : Ship::Iterate()) {
		parts++;
		if (v->IsPrimaryVehicle()) holds_built += std::max(ShipEngineHolds(v->engine_type), 1U);
	}
	IConsolePrint(CC_INFO, "shipdepth,parts,{} ship vehicles,{} holds", parts, holds_built);
	for (const Ship *v : Ship::Iterate()) {
		if (!v->IsPrimaryVehicle()) continue;
		const ShipDraft draft = ShipEngineDraft(v->engine_type);
		uint load = 0;
		uint capacity = 0;
		std::string holds;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			load += u->cargo.StoredCount();
			capacity += u->cargo_cap;
			const std::string label = IsValidCargoType(u->cargo_type) ? CargoSpec::Get(u->cargo_type)->label.AsString() : std::string("-");
			holds += fmt::format(" {} {}/{}", label, u->cargo.StoredCount(), u->cargo_cap);
		}
		IConsolePrint(CC_INFO, "shipdepth,ship,{},draft {:.1f}/{:.1f} m,need {:.1f} m,cap {:.1f} m,load {}/{},order {},tile {},depth {:.1f} m,starts {},lost {},{},holds{}", v->unitnumber,
				draft.loaded / 10.0, draft.empty / 10.0, ShipDepthNeed(v) / 10.0, Ship::From(v)->load_cap_need / 10.0, load, capacity,
				to_underlying(v->current_order.GetType()), TileText(v->tile),
				ShipTileDepth(v->tile) / 10.0, ShipStartPatches(v, v->tile).size(), v->vehicle_flags.Test(VehicleFlag::PathfinderLost) ? "yes" : "no",
				v->vehstatus.Test(VehState::Hidden) ? "depot" : "afloat", holds);
	}
	return true;
}

static bool ConPeepsFishFarm(std::span<std::string_view> argv)
{
	if (argv.size() > 1) {
		IConsolePrint(CC_HELP, "Print each fish farm: whether its workboat has a way between its shore base and its pens, the crew it took out and brought back since it was built, "
				"the times of day of its last drop at the pens and last landing ashore, its workboats on the map, and the tiles its workboat lies on ashore and moors on at the pens. Usage: 'peeps_fishfarm'.");
		return true;
	}
	for (const Industry *farm : Industry::Iterate()) {
		if (!IsPeepFishFarmType(farm->type)) continue;
		const PeepWorkboat *boat = GetPeepWorkboat(farm->index);
		const bool afloat = boat != nullptr && Ship::IsValidID(boat->vehicle);
		const TileIndex landing = PeepFishFarmLandingTile(farm);
		const TileIndex mooring = farm->neutral_station == nullptr ? INVALID_TILE : WorkboatMooringTile(farm->neutral_station, farm, landing, false);
		IConsolePrint(CC_INFO, "fishfarm,{},reaches {},out {},back {},last out {},last back {},boats {},landing {},mooring {}", farm->index, PeepWorkboatReaches(farm) ? "yes" : "no",
				boat != nullptr ? boat->out : 0, boat != nullptr ? boat->back : 0, ClockText(boat != nullptr ? boat->last_out : UINT16_MAX),
				ClockText(boat != nullptr ? boat->last_back : UINT16_MAX), afloat ? 1 : 0, TileText(landing), TileText(mooring));
	}
	return true;
}

static bool ConPeepsPlatform(std::span<std::string_view> argv)
{
	if (argv.size() == 4 && argv[2] == "field") {
		const IndustryID id{ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX)};
		const uint16_t field = std::min<uint16_t>(ParseArg<uint16_t>(argv[3]).value_or(PEEP_PLATFORM_FIELD_ONE), PEEP_PLATFORM_FIELD_ONE);
		IConsolePrint(CC_INFO, "platformfield,{},{}", id, SetPeepPlatformField(id, field) ? field : 0);
		return true;
	}
	if (argv.size() > 2) {
		IConsolePrint(CC_HELP, "Print each offshore platform: its crew aboard, who boarded and left it by crew boat since it opened, its food stock, its crew boats out, its type's jobs figure, whether its food ran out, its field's output share in 10,000ths and whether it drilled at the last midnight. "
				"Given a platform, print each rota slot: its peep, whether on duty, the peep's state and purpose numbers and where it is. With 'field', set its field's output share. Usage: 'peeps_platform [<industry>]' or 'peeps_platform <industry> field <10,000ths>'.");
		return true;
	}
	if (argv.size() == 2) {
		const IndustryID id{ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX)};
		const PeepPlatform *rota = GetPeepPlatform(id);
		if (rota == nullptr) {
			IConsolePrint(CC_ERROR, "platform: no rota");
			return true;
		}
		for (size_t slot = 0; slot < rota->slots.size(); slot++) {
			const uint32_t index = rota->slots[slot];
			if (index == PEEP_NONE) {
				IConsolePrint(CC_INFO, "platform,{},slot {},open", id, slot);
				continue;
			}
			const Peep &peep = _peep_world.peeps[index];
			const std::optional<PeepPlatformDuty> duty = PeepPlatformDutyOf(index);
			const bool on_duty = duty.has_value() && duty->on_duty;
			std::string_view where = "away";
			if (OnPeepCrewBoat(index)) {
				where = "boat";
			} else if (duty.has_value() && peep.state == PeepState::AtWork && peep.place == duty->crew_tile) {
				where = "aboard";
			} else if (peep.state == PeepState::AtWork && IsTileType(peep.place, TileType::Station)) {
				where = "dock";
			} else if (peep.state == PeepState::Home) {
				where = "home";
			}
			IConsolePrint(CC_INFO, "platform,{},slot {},peep {},{},state {},purpose {},{}", id, slot, index, on_duty ? "on" : "off", to_underlying(peep.state),
					to_underlying(peep.purpose), where);
		}
		return true;
	}
	for (const Industry *ind : Industry::Iterate()) {
		if (!IsPeepPlatformType(ind->type)) continue;
		const PeepPlatform *rota = GetPeepPlatform(ind->index);
		const uint boarded = rota != nullptr ? rota->boarded : 0;
		const uint left = rota != nullptr ? rota->left : 0;
		const PeepDrill drill = rota != nullptr ? rota->drill : PeepDrill::Full;
		static constexpr std::array<std::string_view, 3> DRILL_NAMES = {"short", "full", "part"};
		IConsolePrint(CC_INFO, "platform,{},aboard {},boarded {},left {},food {},boats {},figure {},hungry {},field {},drilled {},drill {}", ind->index,
				PeepPlatformAboard(ind->index), boarded, left, PeepPlatformFood(ind), PeepCrewBoatsOut(ind->index), PeepCrewFigure(ind->type),
				PeepPlatformHungry(ind->index) ? "yes" : "no", PeepPlatformField(ind->index), drill != PeepDrill::Short ? "yes" : "no",
				DRILL_NAMES[to_underlying(drill)]);
	}
	return true;
}

/** Run company commands on @p platform's crew boat out as its owner, as a raw command or a script would, and print that each was refused. */
static void RunRawCommandsOnCrewBoat(IndustryID platform)
{
	const Ship *v = nullptr;
	for (const Ship *ship : Ship::Iterate()) {
		const PeepCrewBoat *boat = GetPeepCrewBoat(ship->index);
		if (boat != nullptr && boat->platform == platform) {
			v = ship;
			break;
		}
	}
	if (v == nullptr) {
		IConsolePrint(CC_ERROR, "crewboat: no boat out");
		return;
	}
	const VehicleID id = v->index;
	const AutoRestoreBackup<CompanyID> acting(_current_company, v->owner);
	const DoCommandFlags exec{DoCommandFlag::Execute};
	const std::pair<std::string_view, CommandCost> results[] = {
		{"startstop", Command<Commands::StartStopVehicle>::Do(exec, id, false)},
		{"depot", Command<Commands::SendVehicleToDepot>::Do(exec, id, {}, INVALID_TILE)},
		{"service", Command<Commands::ChangeServiceInterval>::Do(exec, id, 50, false, false)},
		{"refit", Command<Commands::RefitVehicle>::Do(exec, id, CargoType{0}, 0, false, false, 0)},
		{"skip", Command<Commands::SkipToOrder>::Do(exec, id, 0)},
		{"clone", Command<Commands::CloneVehicle>::Do(exec, v->tile, id, false)},
		{"sell", Command<Commands::SellVehicle>::Do(exec, v->tile, id, SellVehicleFlags::None, ClientID::Invalid)},
	};
	for (const auto &[name, ret] : results) IConsolePrint(CC_INFO, "crewboat,raw,{},{}", name, ret.Failed() ? "refused" : "ran");
	const Vehicle *after = Vehicle::GetIfValid(id);
	IConsolePrint(CC_INFO, "crewboat,raw,vehicle {},{}", id, after == nullptr ? "gone" : (after->vehstatus.Test(VehState::Stopped) ? "stopped" : "running"));
}

/** Where a platform's crew boats come from, and with 'send' one sails its run now. */
static bool ConPeepsCrewBoat(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Print the ship depot and crew dock an offshore platform's crew boats come from. 'send' sails one from there now, to the dock, the platform "
				"and back. 'raw' runs company commands on its crew boat out as the boat's owner and prints whether each was refused. "
				"Usage: 'peeps_crewboat <industry> [send|raw]'.");
		return true;
	}
	const Industry *ind = Industry::GetIfValid(IndustryID{ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX)});
	if (ind == nullptr || !IsPeepPlatformType(ind->type)) {
		IConsolePrint(CC_ERROR, "crewboat: not a platform");
		return true;
	}
	if (argv.size() >= 3 && argv[2] == "raw") {
		RunRawCommandsOnCrewBoat(ind->index);
		return true;
	}
	const std::optional<PeepCrewBoatBase> base = FindPeepCrewBoatBase(ind);
	if (!base.has_value()) {
		IConsolePrint(CC_INFO, "crewboat,{},base none", ind->index);
		return true;
	}
	IConsolePrint(CC_INFO, "crewboat,{},base,company {},depot {} {},dock {}", ind->index, base->owner, TileX(base->depot), TileY(base->depot), base->dock);
	if (argv.size() < 3 || argv[2] != "send") return true;
	std::string error;
	const VehicleID id = SpawnPeepCrewBoat(ind, *base, error);
	if (id == VehicleID::Invalid()) {
		IConsolePrint(CC_ERROR, "crewboat: {}", error);
		return true;
	}
	IConsolePrint(CC_INFO, "crewboat,{},sent,vehicle {}", ind->index, id);
	return true;
}

/** One industry's crew and its roster, each type's crews with types, or the first industries of a type. Close changes state where typed. */
static bool ConPeepsCrew(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Print an industry's crew and a shift plant's roster, each type's crews, or the first industries of a type. 'close' closes it at "
				"month end. Usage: 'peeps_crew <industry> [close] | types | type <name>'.");
		return true;
	}
	if (argv[1] == "types") {
		PrintCrewTypes();
		return true;
	}
	if (argv[1] == "type" && argv.size() > 2) {
		/* The first few industries of a type, so a test can pick one by its kind. */
		uint listed = 0;
		for (const Industry *ind : Industry::Iterate()) {
			if (GetString(GetIndustrySpec(ind->type)->name) != argv[2] || ++listed > 5) continue;
			IConsolePrint(CC_INFO, "crewof,{},{},at {} {}", argv[2], ind->index, TileX(ind->location.tile), TileY(ind->location.tile));
		}
		return true;
	}
	const IndustryID id{ParseArg<uint16_t>(argv[1]).value_or(0)};
	Industry *ind = Industry::GetIfValid(id);
	const PeepCrew *crew = PeepIndustryCrew(id);
	if (ind == nullptr || crew == nullptr) {
		IConsolePrint(CC_ERROR, "crew: none");
		return true;
	}
	/* A closure the monthly loop carries out, so a test sees a shift plant's roster close with it. */
	if (argv.size() > 2 && argv[2] == "close") {
		ind->prod_level = PRODLEVEL_CLOSURE;
		IConsolePrint(CC_INFO, "crewclose,{},at month end", id);
		return true;
	}
	uint produced = 0;
	for (const auto &p : ind->Produced()) {
		if (IsValidCargoType(p.cargo)) produced += p.history[LAST_MONTH].production;
	}
	const PeepBuilding &workplace = _peep_world.buildings.find(crew->tile)->second;
	uint local_held = 0;
	for (const uint32_t index : ListMembers(workplace.first_worker, &Peep::next_worker)) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.home != INVALID_TILE && PeepCommuteWalk(peep, WalkPairSite::Console).has_value()) local_held++;
	}
	IConsolePrint(CC_INFO, "crew,{},{},jobs {},held {} (local {}),today {},turnout {},local {},contractors {},output {},short {},stay {},shortage {},produced last month {},supplies passengers {},starting {},firsts {},counted {}", id,
			GetString(GetIndustrySpec(ind->type)->name), crew->jobs, workplace.workers, local_held, crew->shifts, crew->turnout, crew->local_turnout, crew->contractors, crew->output, crew->short_days, crew->contractor_days,
			to_underlying(PeepIndustryShortage(ind)), produced, PeepIndustrySuppliesPassengers(id) ? "yes" : "no", PeepCrewStarting(*crew),
			crew->firsts, PeepCrewToday(*crew).shifts);
	if (const PeepRoster *roster = PeepRosterAt(SiteKey(crew->tile)); roster != nullptr) {
		std::string shifts;
		for (const PeepShiftFill &shift : PeepRosterShifts(*roster, _scaled_tick_counter)) {
			shifts += fmt::format(" {:02}:{:02} {}/{}", shift.minute / 60, shift.minute % 60, shift.filled, shift.duties);
		}
		IConsolePrint(CC_INFO, "crewroster,{},team {},day {},lit {},shifts{}", id, roster->team, PeepCrewDayShifts(*crew), PeepIndustryWorksNights(id) ? "yes" : "no", shifts);
	}
	return true;
}

/** Opens industry windows, or with a first word graph their cargo graphs. The word directory opens the industry directory, and cheat turns on the production cheat, so each window can change production. */
static bool ConPeepsIndWin(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "directory") {
		ShowIndustryDirectory();
		return true;
	}
	if (argv.size() > 1 && argv[1] == "cheat") {
		_cheats.setup_prod.value = true;
		InvalidateWindowClassesData(WindowClass::IndustryView);
		return true;
	}
	const bool graph = argv.size() > 1 && argv[1] == "graph";
	for (size_t i = graph ? 2 : 1; i < argv.size(); i++) {
		const IndustryID id{ParseArg<uint16_t>(argv[i]).value_or(0)};
		if (!Industry::IsValidID(id)) continue;
		if (graph) {
			ShowIndustryProductionGraph(id);
		} else {
			ShowIndustryViewWindow(id);
		}
	}
	return true;
}

/** A new depot of the local company for @p type, road or rail on flat land near the map centre and ship on the first open water, or INVALID_TILE. */
static TileIndex BuildTestDepot(VehicleType type)
{
	if (!Company::IsValidID(_local_company)) return INVALID_TILE;
	AutoRestoreBackup cur_company(_current_company, _local_company);
	Company::Get(_local_company)->money = 1'000'000'000;
	if (type == VehicleType::Ship) {
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsWaterTile(tile)) continue;
			if (Command<Commands::BuildShipDepot>::Do({DoCommandFlag::Execute}, tile, Axis::X).Succeeded()) return tile;
		}
		return INVALID_TILE;
	}
	const TileIndex centre = TileXY(Map::SizeX() / 2, Map::SizeY() / 2);
	const TileIndex tile = FindFlatClearArea(centre, 1, 1, 32);
	if (tile == INVALID_TILE) return INVALID_TILE;
	const CommandCost ret = type == VehicleType::Train
			? Command<Commands::BuildRailDepot>::Do({DoCommandFlag::Execute}, tile, TestRailType(_local_company), DiagDirection::NE)
			: Command<Commands::BuildRoadDepot>::Do({DoCommandFlag::Execute}, tile, ROADTYPE_ROAD, DiagDirection::NE);
	UpdateSignalsInBuffer();
	return ret.Succeeded() ? tile : INVALID_TILE;
}

/**
 * Open the purchase list of a vehicle type, filtered to a cargo when one is given, and print where it opened.
 * A last word depot opens it from a new depot of the local company, since only there does the list show refit capacity. Single player only.
 */
static bool ConPeepsBuyWin(std::span<std::string_view> argv)
{
	if (argv.size() < 2) return true;
	static const std::map<std::string_view, VehicleType> TYPES = {{"rail", VehicleType::Train}, {"road", VehicleType::Road}, {"ship", VehicleType::Ship}, {"air", VehicleType::Aircraft}};
	const auto type = TYPES.find(argv[1]);
	if (type == TYPES.end()) return true;
	const bool from_depot = argv.back() == "depot";
	if (from_depot && _networking) {
		IConsolePrint(CC_ERROR, "buywin: depot works in single player only");
		return true;
	}
	if (from_depot) argv = argv.first(argv.size() - 1);
	TileIndex depot = INVALID_TILE;
	if (from_depot && type->second != VehicleType::Aircraft) depot = BuildTestDepot(type->second);
	if (from_depot && depot == INVALID_TILE) {
		IConsolePrint(CC_ERROR, "buywin: no depot");
		return true;
	}
	ShowBuildVehicleWindow(depot, type->second);
	Window *w = depot == INVALID_TILE ? FindWindowById(WindowClass::BuildVehicle, to_underlying(type->second)) : FindWindowById(WindowClass::BuildVehicle, depot.base());
	if (w == nullptr) return true;
	if (argv.size() > 2) {
		const CargoType cargo = CargoOfLabel(argv[2]);
		const bool dual = type->second == VehicleType::Train && _settings_client.gui.dual_pane_train_purchase_window;
		if (IsValidCargoType(cargo)) w->OnDropdownSelect(dual ? WID_BV_CARGO_FILTER_DROPDOWN_WAGON : WID_BV_CARGO_FILTER_DROPDOWN, cargo, 0);
	}
	IConsolePrint(CC_INFO, "buywin,{},{}x{},at {} {}", argv[1], w->width, w->height, w->left, w->top);
	return true;
}

/** Open the cargo payment rates graph and print where it opened. */
static bool ConPeepsPayWin(std::span<std::string_view>)
{
	ShowCargoPaymentRates();
	const Window *w = FindWindowByClass(WindowClass::CargoPaymentRatesGraph);
	if (w != nullptr) IConsolePrint(CC_INFO, "paywin,{}x{},at {} {}", w->width, w->height, w->left, w->top);
	return true;
}

/** A year of the money table, 48 peep days, in running cost years of 74 by 365 ticks. */
static constexpr double MONEY_YEAR_OF_RUNNING_YEARS = 48.0 * PEEP_TICKS_PER_DAY / (DAYS_IN_YEAR * DAY_TICKS);

/** Income per unit of a cargo over a distance at the fastest delivery, in pence so small rates show. */
static int64_t PenceAUnit(CargoType cargo, uint tiles)
{
	return (GetTransportedGoodsIncome(10000, tiles, 0, cargo) / 100).base();
}

static void PrintMoneyEngines()
{
	static constexpr std::string_view TYPES = "trsa";
	for (const Engine *e : Engine::Iterate()) {
		if (!e->info.climates.Test(_settings_game.game_creation.landscape)) continue;
		const CargoType cargo = e->GetDefaultCargoType();
		const uint capacity = IsValidCargoType(cargo) ? e->DetermineCapacity(nullptr, nullptr, cargo) : 0;
		const std::string name = GetString(STR_ENGINE_NAME, PackEngineNameDParam(e->index, EngineNameContext::Generic));
		const Money running = e->GetRunningCost();
		const int64_t load_pence = IsValidCargoType(cargo) ? PenceAUnit(cargo, 30) * capacity : 0;
		IConsolePrint(CC_INFO, "engine,{},{},{},intro {},cost {},running {} a running year,{} a money year,{} {},speed {} km/h,load over 30 tiles {},{}",
				e->index, TYPES[to_underlying(e->type)], name, CalTime::ConvertDateToYMD(e->intro_date).year, e->GetCost(), running,
				static_cast<int64_t>(running.base() * MONEY_YEAR_OF_RUNNING_YEARS), capacity, IsValidCargoType(cargo) ? CargoSpec::Get(cargo)->label.AsString() : "none",
				e->GetDisplayMaxSpeed(), load_pence / 100, e->company_avail.Any() ? "sold" : "off sale");
	}
}

/** The median of @p values, sorting them, or 0 when there are none. */
static int64_t MedianOf(std::vector<int64_t> &values)
{
	if (values.empty()) return 0;
	std::sort(values.begin(), values.end());
	return values[values.size() / 2];
}

/**
 * A company's vehicles by front engine, each with its new price and its profit last year, to show how many months a vehicle
 * takes to earn its price back. A train's price counts its wagons.
 */
static void PrintMoneyLinesByEngine(const Company *c)
{
	struct Group {
		uint count = 0;
		std::vector<int64_t> prices;
		std::vector<int64_t> runnings;
		std::vector<int64_t> profits;
	};
	std::map<EngineID, Group> groups;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != c->index || !v->IsPrimaryVehicle()) continue;
		Group &group = groups[v->engine_type];
		group.count++;
		int64_t price = 0;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (!u->IsArticulatedPart()) price += Engine::Get(u->engine_type)->GetCost().base();
		}
		group.prices.push_back(price);
		group.runnings.push_back((v->GetRunningCost() >> 8).base() * DayLengthFactor());
		if (v->age < CalTime::DateDelta{DAYS_IN_YEAR + 31} || v->IsStoppedInDepot()) continue;
		group.profits.push_back(v->GetDisplayProfitLastYear().base());
	}
	for (auto &[engine, group] : groups) {
		const std::string name = GetString(STR_ENGINE_NAME, PackEngineNameDParam(engine, EngineNameContext::Generic));
		const size_t full_year = group.profits.size();
		const int64_t median_profit = MedianOf(group.profits);
		const int64_t top_profit = full_year == 0 ? 0 : group.profits.back();
		IConsolePrint(CC_INFO, "engine lines,{},{},{},vehicles {},price {},running {} a year,full year vehicles {},profit last year median {},highest {}",
				c->index + 1, engine, name, group.count, MedianOf(group.prices), MedianOf(group.runnings), full_year, median_profit, top_profit);
	}
}

/** Each company's revenue and running costs last year per vehicle type, over its vehicles that ran the whole year. */
static void PrintMoneyLines()
{
	static constexpr std::array<std::pair<ExpensesType, ExpensesType>, 4> KINDS = {{
		{ExpensesType::TrainRevenue, ExpensesType::TrainRun}, {ExpensesType::RoadVehRevenue, ExpensesType::RoadVehRun},
		{ExpensesType::ShipRevenue, ExpensesType::ShipRun}, {ExpensesType::AircraftRevenue, ExpensesType::AircraftRun}}};
	static constexpr std::string_view TYPES = "trsa";
	for (const Company *c : Company::Iterate()) {
		for (VehicleType type : {VehicleType::Train, VehicleType::Road, VehicleType::Ship, VehicleType::Aircraft}) {
			std::vector<int64_t> incomes;
			int64_t value = 0;
			int64_t fuel = 0;
			uint count = 0;
			for (const Vehicle *v : Vehicle::Iterate()) {
				if (v->owner != c->index || v->type != type || !v->IsPrimaryVehicle()) continue;
				count++;
				value += v->value.base();
				fuel += (v->fuel.cost >> 8).base();
				if (v->age < CalTime::DateDelta{DAYS_IN_YEAR + 31} || v->IsStoppedInDepot()) continue;
				const int64_t running = (v->GetRunningCost() >> 8).base() * DayLengthFactor();
				incomes.push_back(v->GetDisplayProfitLastYear().base() + running);
			}
			if (count == 0) continue;
			std::sort(incomes.begin(), incomes.end());
			const auto kind = KINDS[to_underlying(type)];
			const int64_t median = incomes.empty() ? 0 : incomes[incomes.size() / 2];
			/* Profit is after fuel, so each vehicle's income is too, since last year's fuel is not kept. */
			IConsolePrint(CC_INFO, "lines,{},{},vehicles {},revenue last year {},running {},this year {},running {},fuel {},value {},full year vehicles {},income each lowest {},median {},highest {}",
					c->index + 1, TYPES[to_underlying(type)], count, -c->yearly_expenses[1][kind.first], c->yearly_expenses[1][kind.second],
					-c->yearly_expenses[0][kind.first], c->yearly_expenses[0][kind.second], fuel, value, incomes.size(), incomes.empty() ? 0 : incomes.front(), median,
					incomes.empty() ? 0 : incomes.back());
		}
		PrintMoneyLinesByEngine(c);
	}
}

/**
 * The money table's figures as the game holds them (DESIGN.md Money): start money, construction prices and each cargo's income per unit over 30
 * tiles. With engines, every engine of the climate with its prices and a full load's income. With lines, each company's revenue last year per type,
 * then its vehicles by front engine with their price and profit last year.
 */
static bool ConPeepsMoney(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "engines") {
		PrintMoneyEngines();
		return true;
	}
	if (argv.size() > 1 && argv[1] == "lines") {
		PrintMoneyLines();
		return true;
	}
	const Company *local = Company::GetIfValid(_local_company);
	const std::string company = local != nullptr ? fmt::format("cash {},loan {}", local->money, local->current_loan) : "no local company";
	IConsolePrint(CC_INFO, "money,{},start loan {},max loan {},interest {}%,day length {}", company, INITIAL_LOAN, _economy.max_loan,
			_settings_game.difficulty.initial_interest, DayLengthFactor());
	Money bridge = 0;
	for (BridgeType type = 0; type < MAX_BRIDGES; type++) {
		const BridgeSpec *spec = GetBridgeSpec(type);
		if (spec->avail_year > CalTime::CurYear()) continue;
		const Money tile = static_cast<int64_t>(_price[Price::BuildBridge].base()) * spec->price >> 8;
		if (bridge == 0 || tile < bridge) bridge = tile;
	}
	IConsolePrint(CC_INFO, "prices,road tile {},rail tile {},signal {},cheapest bridge tile {},tunnel tile {},bus stop {},truck stop {},road depot {},rail depot {}",
			2 * RoadBuildCost(ROADTYPE_ROAD), RailBuildCost(RAILTYPE_RAIL), _price[Price::BuildSignals], bridge, _price[Price::BuildTunnel],
			_price[Price::BuildStationBus], _price[Price::BuildStationTruck], _price[Price::BuildDepotRoad], _price[Price::BuildDepotTrain]);
	IConsolePrint(CC_INFO, "prices,station rail {},station rail length {},airport tile {},dock {},clear grass {},terraform {},clear house {},build industry {}",
			_price[Price::BuildStationRail], _price[Price::BuildStationRailLength], _price[Price::BuildStationAirport], _price[Price::BuildStationDock],
			_price[Price::ClearGrass], _price[Price::Terraform], _price[Price::ClearHouse], _price[Price::BuildIndustry]);
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		const int64_t pence = PenceAUnit(cs->Index(), 30);
		IConsolePrint(CC_INFO, "cargo,{},{}.{:02} a unit over 30 tiles,multiplier {},days {} {}", cs->label.AsString(), pence / 100, pence % 100,
				cs->multiplier, cs->transit_periods[0], cs->transit_periods[1]);
	}
	return true;
}

/** Each input's stock, pace, intake and ages. */
static bool ConPeepsStock(std::span<std::string_view> argv)
{
	if (argv.size() < 2) return true;
	const IndustryID id{ParseArg<uint16_t>(argv[1]).value_or(0)};
	const Industry *ind = Industry::GetIfValid(id);
	if (ind == nullptr) {
		IConsolePrint(CC_ERROR, "stock: none");
		return true;
	}
	for (const auto &p : ind->Produced()) {
		if (!IsValidCargoType(p.cargo)) continue;
		IConsolePrint(CC_INFO, "store,{},{},waiting {},stored {},ready {}", id, CargoSpec::Get(p.cargo)->label.AsString(), p.waiting, p.stored, IndustryReadyCargo(ind, p));
	}
	const PeepCrew *crew = PeepIndustryCrew(id);
	if (crew == nullptr) {
		IConsolePrint(CC_ERROR, "stock: none");
		return true;
	}
	uint produced = 0;
	for (const auto &p : ind->Produced()) {
		if (IsValidCargoType(p.cargo)) produced += p.history[LAST_MONTH].production + p.history[THIS_MONTH].production;
	}
	IConsolePrint(CC_INFO, "stock,{},jobs {},output {},stocks {},produced last and this month {}", id, crew->jobs, crew->output, crew->stocks.size(), produced);
	for (size_t input = 0; input < crew->stocks.size(); input++) {
		const auto &acc = ind->Accepted()[input];
		if (!IsValidCargoType(acc.cargo)) continue;
		const PeepStock &stock = crew->stocks[input];
		const std::optional<PeepStockView> view = PeepIndustryStock(ind, input);
		std::string ages;
		for (const uint16_t age : stock.ages) ages += fmt::format(" {}", age);
		IConsolePrint(CC_INFO, "stock,{},{},waiting {},pace {},delivered {},warehouse {},closed {},needed {},ages{}", id, CargoSpec::Get(acc.cargo)->label.AsString(), acc.waiting,
				stock.average / 16, stock.delivered, view->warehouse, view->closed, view->needed, ages);
	}
	return true;
}

/**
 * Hand the stations serving an industry an amount of a cargo, as its production does, so test vehicles there load full.
 * With station and a name or an id, hand it to that station as its town's houses would, so a test AI's named stop needs no industry.
 */
static bool ConPeepsSupply(std::span<std::string_view> argv)
{
	if (argv.size() >= 5 && argv[1] == "station") {
		const CargoType cargo = CargoOfLabel(argv[3]);
		const uint amount = ParseArg<uint32_t>(argv[4]).value_or(0);
		if (!IsValidCargoType(cargo)) {
			IConsolePrint(CC_ERROR, "supply,no cargo {}", argv[3]);
			return true;
		}
		bool found = false;
		const Station *numbered = Station::GetIfValid(ParseArg<uint16_t>(argv[2]).value_or(UINT16_MAX));
		for (Station *st : Station::Iterate()) {
			if (st != numbered && st->name != argv[2]) continue;
			found = true;
			StationList stations;
			stations.insert(st);
			const uint moved = MoveGoodsToStation(cargo, amount, Source::Make<SourceType::Town>(st->town->index), stations);
			IConsolePrint(CC_INFO, "supply,station {},{} of {}", st->index, moved, amount);
		}
		if (!found) IConsolePrint(CC_ERROR, "supply,no station named {}", argv[2]);
		return true;
	}
	if (argv.size() < 4) return true;
	const Industry *ind = Industry::GetIfValid(IndustryID{ParseArg<uint16_t>(argv[1]).value_or(0)});
	const CargoType cargo = CargoOfLabel(argv[2]);
	const uint amount = ParseArg<uint32_t>(argv[3]).value_or(0);
	if (ind == nullptr || !IsValidCargoType(cargo)) return true;
	const uint moved = MoveGoodsToStation(cargo, amount, Source::Make<SourceType::Industry>(ind->index), ind->stations_near, ind->exclusive_consumer);
	IConsolePrint(CC_INFO, "supply,{},{} of {}", ind->index, moved, amount);
	return true;
}

/** Deliver straight to an industry input, as a station would, up to its room and nothing while its intake is closed. */
static bool ConPeepsDeliver(std::span<std::string_view> argv)
{
	if (argv.size() < 4) return true;
	const IndustryID id{ParseArg<uint16_t>(argv[1]).value_or(0)};
	const size_t input = ParseArg<uint32_t>(argv[2]).value_or(0);
	const uint amount = ParseArg<uint32_t>(argv[3]).value_or(0);
	Industry *ind = Industry::GetIfValid(id);
	if (ind == nullptr || input >= ind->Accepted().size()) return true;
	auto &acc = ind->Accepted()[input];
	if (PeepIndustryRefusals(ind).Test(acc.cargo)) {
		IConsolePrint(CC_INFO, "deliver,{},{},refused", id, input);
		return true;
	}
	const uint taken = std::min(amount, PeepIndustryRoom(ind, input));
	acc.waiting += taken;
	acc.GetOrCreateHistory()[THIS_MONTH].accepted += taken;
	OnPeepIndustryDelivery(ind, input, taken, CompanyID::Invalid());
	IConsolePrint(CC_INFO, "deliver,{},{},{},closed {}", id, input, taken, PeepIndustryRefusals(ind).Test(acc.cargo));
	return true;
}

/** A figure in #PEEP_PACE_ONE parts as units with one decimal, for test output. */
static std::string PaceUnits(uint64_t pace)
{
	return fmt::format("{}.{}", pace / PEEP_PACE_ONE, pace % PEEP_PACE_ONE * 10 / PEEP_PACE_ONE);
}

/** What a taker of @p cargo holds of it for peeps_stationfeed: a store its shelf, any other industry its waiting cargo. */
static uint TakerHolds(const Industry *ind, CargoType cargo)
{
	if (const std::optional<PeepShelfView> view = PeepStoreShelf(ind, cargo)) return view->stock;
	return ind->Accepted()[ind->GetCargoAcceptedIndex(cargo)].waiting;
}

/** Deliver at a station as its unloading would, or list the stations near an industry. */
static bool ConPeepsStationFeed(std::span<std::string_view> argv)
{
	if (argv.size() == 3 && argv[1] == "near") {
		const Industry *ind = Industry::GetIfValid(ParseArg<uint16_t>(argv[2]).value_or(UINT16_MAX));
		if (ind == nullptr) return false;
		for (const Station *st : ind->stations_near) IConsolePrint(CC_INFO, "stationfeed,near {},station {},{}", ind->index, st->index, st->GetCachedName());
		return true;
	}
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Deliver an amount of a cargo at a station as its unloading would, by the stores' own days, then need, then evenly, and print the station's ask of the "
				"freight planner before and after, then each industry near it that takes the cargo: what it held before and after (a store's shelf in units, else its stock), "
				"its need a day before the delivery, its room left and whether its intake is closed. Houses that take the cargo get what the industries leave. "
				"Or list the stations near an industry. Usage: 'peeps_stationfeed <station> <LABEL> <amount>' or 'peeps_stationfeed near <industry>'.");
		return true;
	}
	const Station *st = Station::GetIfValid(ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX));
	const CargoType cargo = CargoOfLabel(argv[2]);
	const std::optional<uint16_t> amount = ParseArg<uint16_t>(argv[3]);
	if (st == nullptr || !IsValidCargoType(cargo) || !amount.has_value()) return false;
	const uint8_t want_before = StationCargoWant(st, cargo);
	struct Before {
		const Industry *ind;
		uint held;
		uint64_t need;
	};
	std::vector<Before> before;
	for (const auto &close_by : st->industries_near) {
		const int input = close_by.industry->GetCargoAcceptedIndex(cargo);
		if (input < 0) continue;
		before.push_back({close_by.industry, TakerHolds(close_by.industry, cargo), PeepIndustryNeed(close_by.industry, input)});
	}
	const uint taken = DeliverGoodsToIndustry(st, cargo, *amount, IndustryID::Invalid(), st->owner);
	TriggerDeliveredIndustries();
	IConsolePrint(CC_INFO, "stationfeed,station {},{},{} of {} taken,houses {},want {} then {}", st->index, argv[2], taken, *amount, st->always_accepted.Test(cargo) ? 1 : 0,
			want_before, StationCargoWant(st, cargo));
	for (const Before &taker : before) {
		const int input = taker.ind->GetCargoAcceptedIndex(cargo);
		IConsolePrint(CC_INFO, "stationfeed,industry {},{},{} then {},need {},room {}{}", taker.ind->index, GetString(GetIndustrySpec(taker.ind->type)->name), taker.held,
				TakerHolds(taker.ind, cargo), PaceUnits(taker.need), PeepIndustryRoom(taker.ind, input), PeepIndustryRefusals(taker.ind).Test(cargo) ? ",shut" : "");
	}
	return true;
}

/** Put cargo waiting at a station as an industry beside it would, for a test that needs a load with no town or industry. */
static bool ConPeepsWaiting(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Put an amount of a cargo waiting at a station, by its index or custom name, as an industry beside it would send it, and print what the station took "
				"and now holds. A station takes it only once a vehicle tried to load it there. Usage: 'peeps_waiting <station | name> <LABEL> <amount>'.");
		return true;
	}
	Station *st = Station::GetIfValid(ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX));
	for (Station *named : Station::Iterate()) {
		if (st != nullptr) break;
		if (named->name == argv[1]) st = named;
	}
	const CargoType cargo = CargoOfLabel(argv[2]);
	const std::optional<uint16_t> amount = ParseArg<uint16_t>(argv[3]);
	if (st == nullptr || !IsValidCargoType(cargo) || !amount.has_value()) return false;
	StationList stations;
	stations.insert(st);
	const Source source{Source::Invalid, SourceType::Industry};
	const uint taken = MoveGoodsToStation(cargo, *amount, source, stations);
	IConsolePrint(CC_INFO, "waiting,station {},{},{} of {} taken,now {}", st->index, argv[2], taken, *amount, st->goods[cargo].CargoTotalCount());
	return true;
}

/** Switch whether a station delivers a cargo to an industry near it, through the station window's command. */
static bool ConPeepsTaker(std::span<std::string_view> argv)
{
	if (argv.size() == 2 && argv[1] == "list") {
		for (const auto &[station, cargo, industry] : _peep_world.takers_off) {
			IConsolePrint(CC_INFO, "taker,station {},{},industry {},off", station, CargoSpec::Get(cargo)->label.AsString(), industry);
		}
		IConsolePrint(CC_INFO, "taker,list,{} off", _peep_world.takers_off.size());
		return true;
	}
	if (argv.size() != 5 || (argv[4] != "on" && argv[4] != "off")) {
		IConsolePrint(CC_HELP, "Switch whether a station delivers a cargo to an industry near it, as its owner's click in the station window does, or list every taker switched off. "
				"In a network game only the server posts it, so a SYNC_STEPS line switches once. Usage: 'peeps_taker <station> <LABEL> <industry> on|off' or 'peeps_taker list'.");
		return true;
	}
	const Station *st = Station::GetIfValid(ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX));
	const CargoType cargo = CargoOfLabel(argv[2]);
	const std::optional<uint16_t> industry = ParseArg<uint16_t>(argv[3]);
	if (st == nullptr || !IsValidCargoType(cargo) || !industry.has_value()) return false;
	if (_networking && !_network_server) return true;
	const bool on = argv[4] == "on";
	const ActAs acting(st->owner);
	const bool posted = Command<Commands::SetStationTaker>::Post(STR_ERROR_CAN_T_DO_THIS, st->index, cargo, IndustryID{*industry}, on);
	IConsolePrint(CC_INFO, "taker,station {},{},industry {},{},{}", st->index, argv[2], *industry, argv[4], posted ? "posted" : "refused");
	return true;
}

/** @p parts of 65536ths of a unit as units with one decimal. */
static std::string PartsUnits(uint64_t parts)
{
	return fmt::format("{}.{}", parts >> OUTPUT_PART_BITS, (parts & ((1ULL << OUTPUT_PART_BITS) - 1)) * 10 >> OUTPUT_PART_BITS);
}

/** A linked survey taker as the console names it: input, tank or credit, with what identifies it. */
static std::string PeepTakerName(const PeepLinkedTaker &taker)
{
	switch (taker.type) {
		case PeepTakerType::Tank: return fmt::format("tank {}", taker.tank);
		case PeepTakerType::Credit: return fmt::format("credit {} company {}", taker.industry, taker.company);
		case PeepTakerType::Input: break;
	}
	return fmt::format("input {}:{}", taker.industry, taker.input);
}

static std::string_view LinkStateName(PeepLinkState state)
{
	switch (state) {
		case PeepLinkState::Unset: return "unset";
		case PeepLinkState::NoStop: return "nostop";
		case PeepLinkState::NoBuyer: return "nobuyer";
		case PeepLinkState::NoNeed: return "noneed";
		case PeepLinkState::Linked: return "linked";
		default: return "?";
	}
}

/** One product's saved linked rate, what its crew can make now, its producer store and what its production changes read, for peeps_linked. */
static void PrintLinkedProduct(const Industry *ind, const PeepCrew &crew, size_t slot)
{
	const Industry::ProducedCargo &p = ind->Produced()[slot];
	const PeepLinkRate &link = crew.linked[slot];
	const std::string_view held_back = IsPeepProductHeldBack(ind, slot) ? "yes" : "no";
	IConsolePrint(CC_INFO, "linked,{},{},{},rate {},asked {},buyers {},can make {},stored {},waiting {},held back {},prod rate {},level {},last prod year {}", ind->index,
			CargoSpec::Get(p.cargo)->label.AsString(), LinkStateName(link.state), PartsUnits(link.rate), PartsUnits(link.asked), link.buyers,
			PartsUnits(PeepCanMakeDay(ind, crew, slot)), p.stored, p.waiting, held_back, p.rate, ind->prod_level, ind->last_prod_year);
}

static bool ConPeepsLinked(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Print each product's linked rate and asked from the last rate pass, its buyers, what its crew can make now, and its store, all in units a peep day "
				"with one decimal, then whether its buyers hold it back, its production rate, the industry's level and its last year of production. "
				"Then what a pass now would set: its state, rate, asked, key and capacity, and the key pass's rounds, and each network its stops are in: its need, "
				"the supply its suppliers can make, its takers, and whether houses take the cargo. "
				"'all' prints every product's rate. Usage: 'peeps_linked <industry>' or 'peeps_linked all'.");
		return true;
	}
	if (argv[1] == "all") {
		uint products = 0;
		for (const Industry *ind : Industry::Iterate()) {
			const PeepCrew *crew = PeepIndustryCrew(ind->index);
			if (crew == nullptr) continue;
			const auto produced = ind->Produced();
			for (size_t slot = 0; slot < produced.size() && slot < crew->linked.size(); slot++) {
				if (!IsValidCargoType(produced[slot].cargo)) continue;
				PrintLinkedProduct(ind, *crew, slot);
				products++;
			}
		}
		IConsolePrint(CC_INFO, "linked,all,{} products", products);
		return true;
	}
	const Industry *ind = Industry::GetIfValid(ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX));
	const PeepCrew *crew = ind != nullptr ? PeepIndustryCrew(ind->index) : nullptr;
	if (crew == nullptr) return false;
	PeepLinkedNetworks survey = PeepLinkedSurvey();
	const std::vector<PeepLinkRate> links = SplitPeepLinkedNeed(survey);
	for (size_t i = 0; i < survey.suppliers.size(); i++) {
		const PeepLinkedSupplier &supplier = survey.suppliers[i];
		if (supplier.industry != ind->index) continue;
		PrintLinkedProduct(ind, *crew, supplier.slot);
		const PeepLinkRate &now = links[i];
		IConsolePrint(CC_INFO, "linked,{},now {},rate {},asked {},key {},capacity {},rounds {},stops {}", ind->index, LinkStateName(now.state), PartsUnits(now.rate),
				PartsUnits(now.asked), PartsUnits(supplier.key), PartsUnits(supplier.capacity), survey.rounds, supplier.any_stop ? "yes" : "none");
		for (LinkGraphID id : supplier.networks) {
			const LinkGraph *graph = LinkGraph::Get(id);
			std::string stops;
			for (NodeID node = 0; node < graph->Size(); node++) fmt::format_to(std::back_inserter(stops), " {}", (*graph)[node].Station());
			IConsolePrint(CC_INFO, "network,{},houses {},stops{}", id, survey.houses.contains(id) ? "yes" : "no", stops);
		}
		for (const PeepLinkedTaker &taker : survey.takers) {
			if (!std::ranges::binary_search(taker.suppliers, i)) continue;
			std::string stops;
			for (const auto &[net, stop] : taker.stops) fmt::format_to(std::back_inserter(stops), " {}:{}", net, stop);
			IConsolePrint(CC_INFO, "buyer,{},need {},suppliers {},stops{}", PeepTakerName(taker), PartsUnits(taker.need), taker.suppliers.size(), stops);
		}
	}
	return true;
}

static bool ConPeepsLinkPass(std::span<std::string_view> argv)
{
	if (argv.size() != 1) {
		IConsolePrint(CC_HELP, "Run the linked rate pass now, which otherwise runs at the start of each peep hour, and print how many products it set. "
				"It changes state only where it runs. Usage: 'peeps_linkpass'.");
		return true;
	}
	IConsolePrint(CC_INFO, "linkpass,{} products", UpdatePeepLinkedRates());
	return true;
}

/** Print one product's asked share, rate and buyers, in units with one decimal. */
static void PrintAsked(const Industry *ind, const PeepCrew &crew, size_t slot)
{
	const PeepLinkRate &link = crew.linked[slot];
	IConsolePrint(CC_INFO, "asked,{},{},asked {},rate {},buyers {},kind {}", ind->index, CargoSpec::Get(ind->Produced()[slot].cargo)->label.AsString(), PartsUnits(link.asked),
			PartsUnits(link.rate), link.buyers, to_underlying(link.buyer_kind));
}

/** Set or print what an industry's buyers ask of its products, and what its inputs need. */
static bool ConPeepsAsked(std::span<std::string_view> argv)
{
	if (argv.size() != 2 && argv.size() != 4) {
		IConsolePrint(CC_HELP, "Print what the buyers ask of an industry's products a day, its rates and buyers, and each input's need a day with its delivery pace, stock, room and intake state, all in units with one "
				"decimal, or set a product's asked share to a figure a day until the next rate pass. 'all' prints every product asked any. "
				"Usage: 'peeps_asked <industry>', 'peeps_asked <industry> <LABEL> <units a day>' or 'peeps_asked all'.");
		return true;
	}
	if (argv[1] == "all") {
		uint asked = 0;
		for (const Industry *ind : Industry::Iterate()) {
			const PeepCrew *crew = PeepIndustryCrew(ind->index);
			if (crew == nullptr) continue;
			const auto produced = ind->Produced();
			for (size_t slot = 0; slot < produced.size() && slot < crew->linked.size(); slot++) {
				if (!IsValidCargoType(produced[slot].cargo) || crew->linked[slot].asked == 0) continue;
				PrintAsked(ind, *crew, slot);
				asked++;
			}
		}
		IConsolePrint(CC_INFO, "asked,all,{} products asked", asked);
		return true;
	}
	Industry *ind = Industry::GetIfValid(ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX));
	const PeepCrew *crew = ind != nullptr ? PeepIndustryCrew(ind->index) : nullptr;
	if (crew == nullptr) return false;
	if (argv.size() == 4) {
		const CargoType cargo = CargoOfLabel(argv[2]);
		const int slot = IsValidCargoType(cargo) ? ind->GetCargoProducedIndex(cargo) : -1;
		const std::optional<uint> units = ParseArg<uint>(argv[3]);
		if (slot < 0 || !units.has_value()) return false;
		SetPeepIndustryAsked(ind, slot, static_cast<uint64_t>(*units) * PEEP_PACE_ONE);
	}
	const auto produced = ind->Produced();
	for (size_t slot = 0; slot < produced.size() && slot < crew->linked.size(); slot++) {
		if (IsValidCargoType(produced[slot].cargo)) PrintAsked(ind, *crew, slot);
	}
	const auto accepted = ind->Accepted();
	for (size_t input = 0; input < accepted.size(); input++) {
		if (!IsValidCargoType(accepted[input].cargo)) continue;
		const std::optional<PeepStockView> view = PeepIndustryStock(ind, input);
		const std::string_view intake = !view.has_value() ? "-" : (view->closed ? "closed" : "open");
		IConsolePrint(CC_INFO, "need,{},input {},{},{},pace {},stock {},room {},{}", ind->index, input, CargoSpec::Get(accepted[input].cargo)->label.AsString(), PaceUnits(PeepIndustryNeed(ind, input)),
				view.has_value() ? PaceUnits(view->pace) : "-", accepted[input].waiting, view.has_value() ? view->warehouse : 0, intake);
	}
	return true;
}

/** Industries taking a cargo label, with the north tile of each, or with a last word made, those making it and their stop count. */
static bool ConPeepsInds(std::span<std::string_view> argv)
{
	if (argv.size() < 2 || argv[1].size() != 4) return true;
	if (argv.size() >= 3 && argv[2] == "made") {
		for (const Industry *ind : Industry::Iterate()) {
			for (const auto &p : ind->Produced()) {
				if (!IsValidCargoType(p.cargo) || CargoSpec::Get(p.cargo)->label.AsString() != argv[1]) continue;
				uint tiles = 0;
				for (TileIndex tile : ind->location) {
					if (IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == ind->index) tiles++;
				}
				IConsolePrint(CC_INFO, "inds,{},type {},made,stops {},at {} {},rate {},tiles {}", ind->index, ind->type, ind->stations_near.size(), TileX(ind->location.tile),
						TileY(ind->location.tile), p.rate, tiles);
			}
		}
		return true;
	}
	for (const Industry *ind : Industry::Iterate()) {
		for (size_t input = 0; input < ind->Accepted().size(); input++) {
			const CargoType cargo = ind->Accepted()[input].cargo;
			if (!IsValidCargoType(cargo) || CargoSpec::Get(cargo)->label.AsString() != argv[1]) continue;
			IConsolePrint(CC_INFO, "inds,{},type {},slot {},inputs {},at {} {}", ind->index, ind->type, input, ind->Accepted().size(), TileX(ind->location.tile), TileY(ind->location.tile));
		}
	}
	return true;
}

/** Tonnes, or 1,000 litres, in @p amount of @p cargo counted in #PeepDailyProduction's 65536ths of a unit. */
static double ProductionTonnes(CargoType cargo, uint64_t amount)
{
	return static_cast<double>(amount) / 65536.0 / CargoSpec::Get(cargo)->UnitsPerBaseUnit();
}

/** What the producers of @p cargo make a peep day, in #PeepDailyProduction's parts: at their rates and full output, at their crews' output, and last month's production in units. */
struct CargoSupply {
	uint producers = 0;
	uint64_t rates = 0;
	uint64_t starting_rates = 0;
	uint64_t at_rate = 0;
	uint64_t at_output = 0;
	uint64_t month = 0;
};

/** Set the production rate of an industry's produced slots, or of one, and print each slot's rate and what it makes a peep day at full output. */
static bool ConPeepsSetRate(std::span<std::string_view> argv)
{
	if (argv.size() < 3) {
		IConsolePrint(CC_HELP, "Set an industry's production rate. Usage: 'peeps_setrate <industry> <rate 0-255> [slot]'.");
		return true;
	}
	Industry *ind = Industry::GetIfValid(IndustryID{ParseArg<uint16_t>(argv[1]).value_or(UINT16_MAX)});
	const std::optional<uint8_t> rate = ParseArg<uint8_t>(argv[2]);
	const std::optional<size_t> only = argv.size() > 3 ? ParseArg<size_t>(argv[3]) : std::nullopt;
	if (ind == nullptr || !rate.has_value()) {
		IConsolePrint(CC_ERROR, "setrate: no such industry or rate");
		return true;
	}
	for (size_t slot = 0; slot < ind->Produced().size(); slot++) {
		auto &p = ind->Produced()[slot];
		if (!IsValidCargoType(p.cargo)) continue;
		if (!only.has_value() || *only == slot) p.rate = *rate;
		IConsolePrint(CC_INFO, "setrate,{},slot {},{},rate {},makes {:.3f} t a peep day", ind->index, slot, CargoSpec::Get(p.cargo)->label.AsString(), p.rate,
				ProductionTonnes(p.cargo, PeepDailyProduction(ind, slot)));
	}
	if (IsFieldFarm(ind)) ind->farm_size = FarmSizeFromRates(ind);
	SetWindowDirty(WindowClass::IndustryView, ind->index);
	return true;
}

/** Whether a test airport whose terminal row is @p area serves @p ind: a tile of it is in the catchment, and no neutral station holds it. */
static bool AirportCovers(const TileArea &area, const Industry *ind)
{
	if (!_settings_game.station.serve_neutral_industries && ind->neutral_station != nullptr) return false;
	const int reach = static_cast<int>(TestAirportCatchment());
	const int x0 = TileX(area.tile) - reach;
	const int y0 = TileY(area.tile) - reach;
	const int x1 = TileX(area.tile) + area.w - 1 + reach;
	const int y1 = TileY(area.tile) + area.h - 1 + reach;
	for (TileIndex t : ind->location) {
		if (!IsTileType(t, TileType::Industry) || GetIndustryIndex(t) != ind->index) continue;
		const int x = TileX(t);
		const int y = TileY(t);
		if (x >= x0 && x <= x1 && y >= y0 && y <= y1) return true;
	}
	return false;
}

/** A test airport with a runway of @p runway tiles on the nearest land whose catchment holds a tile of every one of @p inds, searched from their middle, or nothing. */
static StationID AirportCoveringAll(std::span<const Industry *const> inds, uint8_t runway)
{
	uint x = 0;
	uint y = 0;
	for (const Industry *ind : inds) {
		x += TileX(ind->location.tile) + ind->location.w / 2;
		y += TileY(ind->location.tile) + ind->location.h / 2;
	}
	const TileIndex middle = TileXY(x / static_cast<uint>(inds.size()), y / static_cast<uint>(inds.size()));
	const auto covers_all = [&](const TileArea &area) {
		return std::ranges::all_of(inds, [&](const Industry *ind) { return AirportCovers(area, ind); });
	};
	return BuildTestAirportNear(middle, 12, runway, false, covers_all);
}

/**
 * A test airport by the first listed industry with land beside it. Its acceptance follows the industry's intakes.
 * With a last word all, one airport whose catchment covers every listed industry, so a cargo they share is taken while any of their intakes is open.
 */
static bool ConPeepsIndAirport(std::span<std::string_view> argv)
{
	const CompanyID owner = TestCompany();
	AutoRestoreBackup cur_company(_current_company, owner);
	Company::Get(owner)->money = 1'000'000'000;
	if (argv.size() > 2 && argv.back() == "all") {
		std::vector<const Industry *> inds;
		for (const std::string_view arg : argv.subspan(1, argv.size() - 2)) {
			const Industry *ind = Industry::GetIfValid(IndustryID{static_cast<uint16_t>(ParseArg<uint32_t>(arg).value_or(0))});
			if (ind != nullptr) inds.push_back(ind);
		}
		const StationID st = inds.empty() ? StationID::Invalid() : AirportCoveringAll(inds, MODULAR_RUNWAY_MIN_LENGTH);
		if (st == StationID::Invalid()) {
			IConsolePrint(CC_ERROR, "indairport: no spot covers them all");
			return true;
		}
		IConsolePrint(CC_INFO, "indairport,all,{}", st);
		return true;
	}
	for (size_t i = 1; i < argv.size(); i++) {
		const IndustryID id{static_cast<uint16_t>(ParseArg<uint32_t>(argv[i]).value_or(0))};
		const Industry *ind = Industry::GetIfValid(id);
		const PeepCrew *crew = PeepIndustryCrew(id);
		if (ind == nullptr || crew == nullptr) continue;
		const auto covers = [ind](const TileArea &area) { return AirportCovers(area, ind); };
		const StationID st = BuildTestAirportNear(crew->tile, 6, MODULAR_RUNWAY_MIN_LENGTH, false, covers);
		if (st == StationID::Invalid()) continue;
		IConsolePrint(CC_INFO, "indairport,{},{}", id, st);
		return true;
	}
	IConsolePrint(CC_ERROR, "indairport: none");
	return true;
}

/** Builds a one-tile rail station for the test company on the flat clear tile nearest a point, for a station window test without an airport's wider window. */
static bool ConPeepsRailStation(std::span<std::string_view> argv)
{
	if (argv.size() < 3) return true;
	const TileIndex centre = TileXY(ParseArg<uint32_t>(argv[1]).value_or(0), ParseArg<uint32_t>(argv[2]).value_or(0));
	const TileIndex tile = FindFlatClearArea(centre, 1, 1, 8);
	if (tile == INVALID_TILE) {
		IConsolePrint(CC_ERROR, "railstation: no flat land");
		return true;
	}
	const ActAs acting(TestCompany());
	Company::Get(_current_company)->money = 1'000'000'000;
	const CommandCost ret = Command<Commands::BuildRailStation>::Do({DoCommandFlag::Execute}, tile, TestRailType(_current_company), Axis::X, 1, 1, STAT_CLASS_DFLT, 0, NEW_STATION, true, INVALID_TILE);
	if (ret.Failed()) {
		IConsolePrint(CC_ERROR, "railstation: {}", ErrorText(ret));
		return true;
	}
	/* As a player's command does, so the company takes a name from this town. */
	Company::Get(_current_company)->last_build_coordinate = tile;
	IConsolePrint(CC_INFO, "railstation,{}", Station::GetByTile(tile)->index);
	return true;
}

/** Opens each station's window and prints its view and size. A last word toggle clicks its Accepts or Ratings button first, catchment its Coverage button. A first word list opens a company's station list, and graph the stations' cargo graphs. */
static bool ConPeepsStationWin(std::span<std::string_view> argv)
{
	if (argv.size() > 2 && argv[1] == "list") {
		const CompanyID company{static_cast<uint8_t>(ParseArg<uint32_t>(argv[2]).value_or(1) - 1)};
		if (Company::IsValidID(company)) ShowCompanyStations(company);
		return true;
	}
	if (argv.size() > 1 && argv[1] == "graph") {
		for (size_t i = 2; i < argv.size(); i++) {
			const StationID id{static_cast<uint16_t>(ParseArg<uint32_t>(argv[i]).value_or(0))};
			if (Station::IsValidID(id)) ShowStationCargo(id);
		}
		return true;
	}
	const bool toggle = argv.size() > 1 && argv.back() == "toggle";
	const bool catchment = argv.size() > 1 && argv.back() == "catchment";
	const size_t count = toggle || catchment ? argv.size() - 1 : argv.size();
	for (size_t i = 1; i < count; i++) {
		const StationID id{static_cast<uint16_t>(ParseArg<uint32_t>(argv[i]).value_or(0))};
		if (!Station::IsValidID(id)) continue;
		ShowStationViewWindow(id);
		Window *w = FindWindowById(WindowClass::StationView, id);
		if (w == nullptr) continue;
		if (toggle) w->OnClick({}, WID_SV_ACCEPTS_RATINGS, 1);
		if (catchment) w->OnClick({}, WID_SV_CATCHMENT, 1);
		const bool ratings = w->GetWidget<NWidgetCore>(WID_SV_ACCEPTS_RATINGS)->GetString() == STR_STATION_VIEW_ACCEPTS_BUTTON;
		const Station *st = Station::Get(id);
		IConsolePrint(CC_INFO, "stationwin,{},{},{}x{},at {} {},owner {}{}", id, ratings ? "ratings" : "accepts", w->width, w->height, w->left, w->top, st->owner.base() + 1, st->owner == _local_company ? " local" : "");
	}
	return true;
}

/** Print why each vehicle at the given stations, or at every station, waits there, as its status bar reads. */
static bool ConPeepsLoading(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Print each vehicle at a stop with its fill and loading status, then its status bar tooltip when it has one. Usage: 'peeps_loading [station...]'.");
		return true;
	}
	std::vector<const Station *> stations;
	for (size_t i = 1; i < argv.size(); i++) {
		const Station *st = Station::GetIfValid(StationID{static_cast<uint16_t>(ParseArg<uint32_t>(argv[i]).value_or(UINT16_MAX))});
		if (st != nullptr) stations.push_back(st);
	}
	if (argv.size() == 1) {
		for (const Station *st : Station::Iterate()) stations.push_back(st);
	}
	for (const Station *st : stations) {
		for (const Vehicle *v : st->loading_vehicles) {
			const LoadingStatus status = GetLoadingStatus(v);
			IConsolePrint(CC_INFO, "loading,station {},vehicle {},type {},owner {},at {} {},{}%,{}", st->index, v->index, to_underlying(v->type), v->owner.base() + 1,
					TileX(v->tile), TileY(v->tile), status.percent, status.StatusText());
			const std::string why = status.WhyText();
			if (!why.empty()) IConsolePrint(CC_INFO, "loading,why,vehicle {},{}", v->index, why);
		}
	}
	return true;
}

/**
 * Opens the view window of each vehicle, or with 'at' of each vehicle loading at a station, and prints what it carries. A last word details also opens its details window,
 * which lists the cargo aboard, and drivers the window of its shifts.
 */
static bool ConPeepsVehWin(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Open vehicle windows and print their cargo. Usage: 'peeps_vehwin <vehicle>... | at <station> [details|drivers]'.");
		return true;
	}
	const bool details = argv.back() == "details";
	const bool drivers = argv.back() == "drivers";
	if (details || drivers) argv = argv.first(argv.size() - 1);
	std::vector<const Vehicle *> vehicles;
	if (argv.size() == 3 && argv[1] == "at") {
		const Station *st = Station::GetIfValid(StationID{static_cast<uint16_t>(ParseArg<uint32_t>(argv[2]).value_or(0))});
		if (st == nullptr) return false;
		vehicles.assign(st->loading_vehicles.begin(), st->loading_vehicles.end());
	} else {
		for (size_t i = 1; i < argv.size(); i++) {
			const Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[i]).value_or(UINT32_MAX)});
			if (v != nullptr && v->IsPrimaryVehicle()) vehicles.push_back(v);
		}
	}
	for (const Vehicle *v : vehicles) {
		ShowVehicleViewWindow(v);
		Window *w = FindWindowById(WindowClass::VehicleView, v->index);
		if (details && w != nullptr) w->OnClick({}, WID_VV_SHOW_DETAILS, 1);
		if (drivers && w != nullptr) w->OnClick({}, WID_VV_SHOW_DRIVERS, 1);
		std::string cargo;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_cap == 0) continue;
			cargo += fmt::format(",{} {} of {}", CargoSpec::Get(u->cargo_type)->label.AsString(), u->cargo.StoredCount(), u->cargo_cap);
		}
		IConsolePrint(CC_INFO, "vehwin,{},type {},owner {},last station {},profit {}{}", v->index, to_underlying(v->type), v->owner.base() + 1, v->last_station_visited, v->profit_this_year >> 8, cargo);
	}
	return true;
}

/** Whether any part of a vehicle holds breakdown state, which wear replaced, so a test can show none ever starts. */
static bool HasBreakdownState(const Vehicle *front)
{
	for (const Vehicle *u = front; u != nullptr; u = u->Next()) {
		if (u->breakdown_ctr != 0 || u->breakdowns_since_last_service != 0 || u->breakdown_chance != 0) return true;
		if (u->vehstatus.Test(VehState::AircraftBroken)) return true;
		if (u->type == VehicleType::Train) {
			const Train *t = Train::From(u);
			if (t->flags.Any(VehicleRailFlagsIsBroken) || t->flags.Any({VehicleRailFlag::NeedRepair, VehicleRailFlag::ConsistBreakdown}) || t->critical_breakdown_count != 0) return true;
		}
		if (u->type == VehicleType::Road && RoadVehicle::From(u)->critical_breakdown_count != 0) return true;
		if (u->type == VehicleType::Ship && Ship::From(u)->critical_breakdown_count != 0) return true;
	}
	return false;
}

/** One vehicle's wear line: days worked, the share it adds to the running cost, the cost, and whether its service is due. */
static void PrintVehicleWear(const Vehicle *v, bool parts = false)
{
	std::string part_shares;
	if (parts && v->type == VehicleType::Train) {
		part_shares = ",parts";
		for (const Train *u = Train::From(v); u != nullptr; u = u->GetNextVehicle()) part_shares += fmt::format(" {}%", WearSharePercent(u->GetWearShare()));
	}
	const uint32_t share = ConsistWearShare(v);
	const Money cost = v->GetRunningCost();
	const Money cost_new = cost * WEAR_SHARE_FULL / (WEAR_SHARE_FULL + share);
	const int64_t since_service = (EconTime::CurDate() - v->date_of_last_service).base();
	IConsolePrint(CC_INFO, "wear,{},type {},owner {},engine {},age {},life {},worked {:.2f},share {:.1f}%,cost {},cost new {},due {},serviced {} days ago,interval {}{},stopped {},depot {},broken {},renew {}{}",
			v->index, to_underlying(v->type), v->owner.base() + 1, v->engine_type, v->age.base(), v->max_age.base(),
			static_cast<double>(v->wear) / WEAR_PER_DAY, share * 100.0 / WEAR_SHARE_FULL, cost.base() >> 8, cost_new.base() >> 8,
			v->IsServiceDue() ? 1 : 0, since_service, v->GetServiceInterval(), v->ServiceIntervalIsCustom() ? " custom" : "",
			v->vehstatus.Test(VehState::Stopped) ? 1 : 0, v->IsStoppedInDepot() ? 1 : 0, HasBreakdownState(v) ? 1 : 0,
			Company::IsValidID(v->owner) && v->NeedsAutorenewing(Company::Get(v->owner), true) ? 1 : 0, part_shares);
}

int32_t ClickChangeDateCheat(int32_t new_value, int32_t change_direction);

/** Runs the change date cheat, which shifts every stored economy date by the jump. */
static bool ConPeepsYear(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Change the year as the cheat window does, keeping the month and day and shifting stored dates. Usage: 'peeps_year <year>'.");
		return true;
	}
	const std::optional<int32_t> year = ParseArg<int32_t>(argv[1]);
	if (!year.has_value()) return false;
	const int32_t now = CalTime::CurYear().base();
	const int32_t set = ClickChangeDateCheat(*year, *year < now ? -1 : 1);
	IConsolePrint(CC_INFO, "year,{} to {}", now, set);
	return true;
}

/** Fuel burned by distance: each vehicle's burn and this year's fuel, and each company's fuel row beside its running rows. */
static bool ConPeepsFuel(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Print fuel burned this year, and read or set company fuel. Usage: 'peeps_fuel <vehicle>... | all [company] | company | finances <company> | "
				"tank <x,y> [litres] | tanks | own <vehicle> [litres] | stations | haul <LABEL> <station> <units> <depot x,y> [engine] | win <x,y> | "
				"price [factor | buckets <supply L> <burn L> | month] | credit [<industry> <company> [MWh]] | coal [update] | mix <company>'. "
				"'stations' lists each station whose owner's fuel fills a tank: its truck stops, fuel takers near and tanks. "
				"'win' opens the depot or hangar window there. 'haul' buys a road vehicle carrying the cargo in the depot (the first that can unless an engine is given), loads it with the cargo of the first industry making it as if picked up at the company's farthest station, sends it to unload at the station and starts it. A tank is a depot's or a hangar's airport's fuel farms; setting one to 0 from above leaves it dry. "
				"'price' prints the liquid fuel market: its factor, target and last reported factor in thousandths, each month's supply and burn in litres, this month first, and the diesel price. A factor in thousandths, 700 to 1500, sets it, 'buckets' sets this month's supply and burn and clears the older months, 'month' runs the month's market step now. "
				"'credit' lists each company's power credit at each power station in MWh, or prints or sets one, the company numbered from 1. "
				"'coal' lists each station with a power station near it: whether it accepts coal, whether its owner's credit holds that acceptance, and for each power station whether its coal intake is closed, and the owner's credit in MWh, -1 for none. 'coal update' updates their acceptance first. "
				"'mix' adds to each train of the company standing in a depot an engine of the other kind, power to a liquid burner or a liquid burner to power, so it burns both.");
		return true;
	}
	if (argv[1] == "price") {
		PeepFuelMarket &market = _peep_world.fuel_market;
		if (argv.size() == 3 && argv[2] == "month") {
			UpdatePeepFuelMarket();
		} else if (argv.size() == 5 && argv[2] == "buckets") {
			const std::optional<uint64_t> supply = ParseArg<uint64_t>(argv[3]);
			const std::optional<uint64_t> burn = ParseArg<uint64_t>(argv[4]);
			if (!supply.has_value() || !burn.has_value()) return false;
			market.supply_ml = {*supply * 1000};
			market.burn_ml = {*burn * 1000};
		} else if (argv.size() == 3) {
			const std::optional<uint32_t> factor = ParseArg<uint32_t>(argv[2]);
			if (!factor.has_value() || *factor < 700 || *factor > 1500) return false;
			market.factor = static_cast<uint32_t>(static_cast<uint64_t>(*factor) * PeepFuelMarket::ONE / 1000);
			SetWindowClassesDirty(WindowClass::Finances);
		} else if (argv.size() != 2) {
			return false;
		}
		auto thousandths = [](uint32_t value) { return (static_cast<uint64_t>(value) * 1000 + PeepFuelMarket::ONE / 2) / PeepFuelMarket::ONE; };
		IConsolePrint(CC_INFO, "market,factor {},target {},reported {},supply {} {} {},burn {} {} {},diesel {},{}", thousandths(market.factor), thousandths(market.target),
				thousandths(market.reported), market.supply_ml[0] / 1000, market.supply_ml[1] / 1000, market.supply_ml[2] / 1000, market.burn_ml[0] / 1000,
				market.burn_ml[1] / 1000, market.burn_ml[2] / 1000, PeepDieselPriceText(), GetString(PeepOilSupplyString()));
		return true;
	}
	if (argv[1] == "mix" && argv.size() == 3) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		if (!company.has_value()) return false;
		std::vector<Train *> trains;
		for (Train *t : Train::IterateFrontOnly()) {
			if (t->owner == *company && t->IsPrimaryVehicle() && t->IsInDepot()) trains.push_back(t);
		}
		AutoRestoreBackup cur_company(_current_company, *company);
		for (Train *t : trains) {
			const PeepFuelUse use = PeepConsistFuelUse(t);
			const bool want_power = !use.power;
			EngineID engine = EngineID::Invalid();
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon || PeepEngineBurnsPower(e->index) != want_power) continue;
				if (!IsEngineBuildable(e->index, VehicleType::Train, *company) || !IsCompatibleRail(e->VehInfo<RailVehicleInfo>().railtypes, GetRailType(t->tile))) continue;
				engine = e->index;
				break;
			}
			if (engine == EngineID::Invalid()) {
				IConsolePrint(CC_ERROR, "mix,{},no engine", t->index);
				continue;
			}
			const bool started = !t->vehstatus.Test(VehState::Stopped);
			if (started) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, t->index, false);
			const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, t->tile, engine, true, INVALID_CARGO, ClientID::Invalid);
			const std::optional<VehicleID> bought = built.GetResultData<VehicleID>();
			const CommandCost moved = bought.has_value() ? Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *bought, t->GetLastUnit()->index, MoveRailVehicleFlags::None) : built;
			if (started) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, t->index, false);
			const PeepFuelUse mixed = PeepConsistFuelUse(t);
			IConsolePrint(CC_INFO, "mix,{},engine {},{},liquid {},power {}", t->index, engine, moved.Succeeded() ? std::string("ok") : GetString(moved.GetErrorMessage()), mixed.liquid ? 1 : 0, mixed.power ? 1 : 0);
		}
		return true;
	}
	if (argv[1] == "credit") {
		if (argv.size() == 2) {
			for (const auto &[key, credit] : _peep_world.power_credits) {
				IConsolePrint(CC_INFO, "credit,industry {},company {},wh {},mwh {},draw wh {}", key.first, key.second.base() + 1, credit.wh, credit.wh / 1'000'000, credit.draw_wh);
			}
			return true;
		}
		if (argv.size() != 4 && argv.size() != 5) return false;
		const IndustryID industry{ParseArg<uint16_t>(argv[2]).value_or(UINT16_MAX)};
		const std::optional<CompanyID> company = CompanyArgument(argv[3]);
		if (!company.has_value()) return false;
		if (argv.size() == 5) {
			const std::optional<uint64_t> mwh = ParseArg<uint64_t>(argv[4]);
			if (!mwh.has_value() || !SetPeepPowerCredit(industry, *company, *mwh * 1'000'000)) return false;
		}
		const auto credit = _peep_world.power_credits.find({industry, *company});
		if (credit == _peep_world.power_credits.end()) {
			IConsolePrint(CC_INFO, "credit,industry {},company {},none", industry, company->base() + 1);
			return true;
		}
		IConsolePrint(CC_INFO, "credit,industry {},company {},wh {},mwh {},draw wh {}", industry, company->base() + 1, credit->second.wh, credit->second.wh / 1'000'000, credit->second.draw_wh);
		return true;
	}
	if (argv[1] == "coal" && (argv.size() == 2 || (argv.size() == 3 && argv[2] == "update"))) {
		const CargoType coal = CargoOfLabel("COAL");
		if (!IsValidCargoType(coal)) return false;
		for (Station *st : Station::Iterate()) {
			std::string powers;
			for (const IndustryListEntry &entry : st->industries_near) {
				const Industry *ind = entry.industry;
				if (!PeepPowerInput(ind).has_value()) continue;
				const auto credit = _peep_world.power_credits.find({ind->index, st->owner});
				const int64_t mwh = credit == _peep_world.power_credits.end() ? -1 : static_cast<int64_t>(credit->second.wh / 1'000'000);
				powers += fmt::format(",power {} shut {} credit {}", ind->index, PeepIndustryRefusals(ind).Test(coal) ? 1 : 0, mwh);
			}
			if (powers.empty()) continue;
			if (argv.size() == 3) UpdateStationAcceptance(st, false);
			const bool accepts = st->goods[coal].status.Test(GoodsEntry::State::Acceptance);
			IConsolePrint(CC_INFO, "coalstation,{},owner {},accepts {},held {}{}", st->index, st->owner.base() + 1, accepts ? 1 : 0, _peep_world.credit_holding.contains(st->index) ? 1 : 0, powers);
		}
		return true;
	}
	if (argv[1] == "tank" && (argv.size() == 3 || argv.size() == 4)) {
		const std::optional<TileIndex> tile = ParseVanTile(argv[2]);
		if (!tile.has_value()) return false;
		if (argv.size() == 4) {
			const std::optional<uint64_t> litres = ParseArg<uint64_t>(argv[3]);
			if (!litres.has_value() || !SetPeepFuelTankLevel(*tile, *litres)) return false;
		}
		const std::optional<std::string> line = PeepFuelTankTestLine(*tile);
		if (!line.has_value()) return false;
		IConsolePrint(CC_INFO, "{}", *line);
		return true;
	}
	if (argv[1] == "tanks") {
		for (TileIndex tile : PeepFuelTankTiles()) {
			const std::optional<std::string> line = PeepFuelTankTestLine(tile);
			if (line.has_value()) IConsolePrint(CC_INFO, "{}", *line);
		}
		return true;
	}
	if (argv[1] == "stations") {
		const CargoType fuel = CargoOfLabel("PETR");
		if (!IsValidCargoType(fuel)) return false;
		for (const Station *st : Station::Iterate()) {
			const std::vector<TileIndex> tanks = PeepStationTankTiles(st);
			if (tanks.empty()) continue;
			uint takers = 0;
			for (const IndustryListEntry &entry : st->industries_near) {
				if (entry.industry->GetCargoAcceptedIndex(fuel) >= 0) takers++;
			}
			std::string tiles;
			for (TileIndex tile : tanks) tiles += fmt::format(",{} {}", TileX(tile), TileY(tile));
			IConsolePrint(CC_INFO, "tankstation,{},owner {},truck stops {},takers {},accepts {}{}", st->index, st->owner.base() + 1, st->truck_stops != nullptr ? 1 : 0, takers,
					st->goods[fuel].status.Test(GoodsEntry::State::Acceptance) ? 1 : 0, tiles);
		}
		return true;
	}
	if (argv[1] == "haul" && (argv.size() == 6 || argv.size() == 7)) {
		const CargoType fuel = CargoOfLabel(argv[2]);
		argv = argv.subspan(1);
		const Station *st = Station::GetIfValid(ParseArg<uint16_t>(argv[2]).value_or(UINT16_MAX));
		const std::optional<uint> units = ParseArg<uint>(argv[3]);
		const std::optional<TileIndex> depot = ParseVanTile(argv[4]);
		if (!IsValidCargoType(fuel) || st == nullptr || !units.has_value() || *units == 0 || !depot.has_value() || !IsDepotTile(*depot) || GetDepotVehicleType(*depot) != VehicleType::Road) return false;
		const CompanyID owner = GetTileOwner(*depot);
		const Industry *refinery = nullptr;
		for (const Industry *ind : Industry::Iterate()) {
			if (ind->IsCargoProduced(fuel)) {
				refinery = ind;
				break;
			}
		}
		const std::optional<uint16_t> engine_given = argv.size() == 6 ? ParseArg<uint16_t>(argv[5]) : std::nullopt;
		if (argv.size() == 6 && !engine_given.has_value()) return false;
		EngineID engine = EngineID::Invalid();
		for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
			if (engine_given.has_value() && e->index != EngineID(*engine_given)) continue;
			if (IsEngineBuildable(e->index, VehicleType::Road, owner) && GetUnionOfArticulatedRefitMasks(e->index, true).Test(fuel)) {
				engine = e->index;
				break;
			}
		}
		if (refinery == nullptr || engine == EngineID::Invalid()) return false;
		/* Payment measures from the loading tile, so the load comes from the company's farthest station and a sale pays clearly. */
		StationID from = st->index;
		uint farthest = 0;
		for (const Station *other : Station::Iterate()) {
			if (other->owner != owner) continue;
			const uint distance = DistanceManhattan(other->xy, st->xy);
			if (distance <= farthest) continue;
			farthest = distance;
			from = other->index;
		}
		AutoRestoreBackup cur_company(_current_company, owner);
		const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, *depot, engine, true, fuel, ClientID::Invalid);
		const std::optional<VehicleID> bought = built.GetResultData<VehicleID>();
		if (built.Failed() || !bought.has_value()) return false;
		Vehicle *v = Vehicle::Get(*bought);
		Order order;
		order.MakeGoToStation(st->index);
		order.SetStopLocation(OrderStopLocation::FarEnd);
		order.SetNonStopType(ONSF_NO_STOP_AT_INTERMEDIATE_STATIONS);
		const CommandCost ordered = CmdInsertOrder({DoCommandFlag::Execute}, InsertOrderCmdData(v->index, 0, order));
		uint left = *units;
		for (Vehicle *part = v; part != nullptr && left > 0; part = part->Next()) {
			if (part->cargo_type != fuel || part->cargo_cap == 0) continue;
			const uint count = std::min<uint>({left, part->cargo_cap, UINT16_MAX});
			CargoPacket *cp = CargoPacket::Create(from, count, Source::Make<SourceType::Industry>(refinery->index));
			cp->UpdateLoadingTile(Station::Get(from)->xy);
			part->cargo.Append(cp);
			left -= count;
		}
		v->MarkDirty();
		const CommandCost started = Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
		auto result = [](const CommandCost &cost) { return cost.Succeeded() ? std::string("ok") : GetString(cost.GetErrorMessage()); };
		IConsolePrint(CC_INFO, "haul,{},engine {},owner {},to {},loaded {},left {},ordered {},started {}", v->index, engine, owner.base() + 1, st->index, *units - left, left,
				result(ordered), result(started));
		return true;
	}
	if (argv[1] == "win" && argv.size() == 3) {
		const std::optional<TileIndex> tile = ParseVanTile(argv[2]);
		if (!tile.has_value() || !IsDepotTile(*tile)) return false;
		ShowDepotWindow(*tile, GetDepotVehicleType(*tile));
		return true;
	}
	if (argv[1] == "own" && (argv.size() == 3 || argv.size() == 4)) {
		Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[2]).value_or(UINT32_MAX)});
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		if (argv.size() == 4) {
			const std::optional<uint64_t> litres = ParseArg<uint64_t>(argv[3]);
			if (!litres.has_value()) return false;
			SetPeepOwnFuel(v, *litres);
		}
		IConsolePrint(CC_INFO, "{}", PeepFuelTestLine(v));
		return true;
	}
	if (argv[1] == "finances" && argv.size() == 3) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		if (!company.has_value()) return false;
		ShowCompanyFinances(*company);
		return true;
	}
	if (argv[1] == "company") {
		for (const Company *c : Company::Iterate()) {
			const Expenses &expenses = c->yearly_expenses[0];
			const Money running = expenses[ExpensesType::TrainRun] + expenses[ExpensesType::RoadVehRun] + expenses[ExpensesType::AircraftRun] + expenses[ExpensesType::ShipRun];
			IConsolePrint(CC_INFO, "fuelrow,company {},fuel {},running {}", c->index.base() + 1, expenses[ExpensesType::Fuel].base(), running.base());
		}
		return true;
	}
	if (argv[1] == "all") {
		const std::optional<CompanyID> only = argv.size() > 2 ? CompanyArgument(argv[2]) : std::nullopt;
		for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
			if (!v->IsPrimaryVehicle() || (only.has_value() && v->owner != *only)) continue;
			IConsolePrint(CC_INFO, "{}", PeepFuelTestLine(v));
		}
		return true;
	}
	for (size_t i = 1; i < argv.size(); i++) {
		const Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[i]).value_or(UINT32_MAX)});
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		IConsolePrint(CC_INFO, "{}", PeepFuelTestLine(v));
	}
	return true;
}

/** Vehicle wear: print it, sum it, set it, and drive the vehicles and company settings the wear tests need. */
static bool ConPeepsWear(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Print or set vehicle wear. Usage: 'peeps_wear <vehicle>... | all [company] | summary | set <vehicle> <days> | due <vehicle> | stop <vehicle> | depot <vehicle> | "
				"servint <company> <rail | road | ship | air> <days> | renew <company> [<on | off> [percent [money]]] | list <company> <rail | road | ship | air> [desc] | details <vehicle> | money <company> <amount>'.");
		return true;
	}
	const std::string_view action = argv[1];
	if (action == "all") {
		const std::optional<CompanyID> only = argv.size() > 2 ? CompanyArgument(argv[2]) : std::nullopt;
		for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
			if (!v->IsPrimaryVehicle() || (only.has_value() && v->owner != *only)) continue;
			PrintVehicleWear(v);
		}
		return true;
	}
	if (action == "summary") {
		std::array<uint, 4> count{};
		std::array<uint64_t, 4> share_sum{};
		std::array<uint32_t, 4> share_most{};
		uint broken = 0;
		uint stopped = 0;
		uint due = 0;
		for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
			if (!v->IsPrimaryVehicle()) continue;
			const uint type = to_underlying(v->type);
			const uint32_t share = ConsistWearShare(v);
			count[type]++;
			share_sum[type] += share;
			share_most[type] = std::max(share_most[type], share);
			if (HasBreakdownState(v)) broken++;
			if (v->vehstatus.Test(VehState::Stopped)) stopped++;
			if (v->IsServiceDue()) due++;
		}
		std::string line;
		static constexpr std::string_view NAMES[] = {"rail", "road", "ship", "air"};
		for (uint type = 0; type < 4; type++) {
			const double mean = count[type] == 0 ? 0.0 : share_sum[type] * 100.0 / count[type] / WEAR_SHARE_FULL;
			line += fmt::format(",{} {} mean {:.1f}% most {:.1f}%", NAMES[type], count[type], mean, share_most[type] * 100.0 / WEAR_SHARE_FULL);
		}
		IConsolePrint(CC_INFO, "wearsum{},due {},stopped {},broken {}", line, due, stopped, broken);
		return true;
	}
	if (action == "set" && argv.size() == 4) {
		Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[2]).value_or(UINT32_MAX)});
		const std::optional<uint> days = ParseArg<uint>(argv[3]);
		if (v == nullptr || !v->IsPrimaryVehicle() || !days.has_value()) return false;
		for (Vehicle *u = v; u != nullptr; u = u->Next()) u->wear = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, static_cast<uint64_t>(*days) * WEAR_PER_DAY));
		SetWindowDirty(WindowClass::VehicleDetails, v->index);
		PrintVehicleWear(v, true);
		return true;
	}
	if (action == "due" && argv.size() == 3) {
		Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[2]).value_or(UINT32_MAX)});
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		/* A service a day past its interval, so the vehicle looks for a depot and wears twice as fast until it reaches one. */
		const int64_t interval_days = EconTime::UsingWallclockUnits() ? static_cast<int64_t>(v->GetServiceInterval()) * EconTime::DAYS_IN_ECONOMY_WALLCLOCK_MONTH : v->GetServiceInterval();
		v->date_of_last_service = EconTime::CurDate() - interval_days - 1;
		SetWindowDirty(WindowClass::VehicleDetails, v->index);
		PrintVehicleWear(v);
		return true;
	}
	if ((action == "stop" || action == "depot") && argv.size() == 3) {
		const Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[2]).value_or(UINT32_MAX)});
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		AutoRestoreBackup cur_company(_current_company, v->owner);
		const CommandCost result = action == "stop" ?
				Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false) :
				Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, DepotCommandFlag::DontCancel, {});
		IConsolePrint(CC_INFO, "wear{},{},{}", action, v->index, result.Succeeded() ? "ok" : "failed");
		return true;
	}
	if (action == "servint" && argv.size() == 5) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<VehicleType> type = VehicleTypeArgument(argv[3]);
		const std::optional<uint> days = ParseArg<uint>(argv[4]);
		if (!company.has_value() || !type.has_value() || !days.has_value()) return false;
		Company *c = Company::Get(*company);
		uint16_t &interval = *type == VehicleType::Train ? c->settings.vehicle.servint_trains :
				*type == VehicleType::Road ? c->settings.vehicle.servint_roadveh :
				*type == VehicleType::Ship ? c->settings.vehicle.servint_ships : c->settings.vehicle.servint_aircraft;
		interval = static_cast<uint16_t>(*days);
		uint changed = 0;
		for (Vehicle *v : Vehicle::IterateFrontOnly()) {
			if (v->owner != *company || v->type != *type || !v->IsPrimaryVehicle() || v->ServiceIntervalIsCustom()) continue;
			v->SetServiceInterval(DefaultServiceInterval(c, v));
			SetWindowDirty(WindowClass::VehicleDetails, v->index);
			changed++;
		}
		IConsolePrint(CC_INFO, "wearservint,{},{} days,{} vehicles", argv[2], interval, changed);
		return true;
	}
	if (action == "renew" && argv.size() >= 3 && argv.size() <= 6) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		if (!company.has_value() || (argv.size() >= 4 && argv[3] != "on" && argv[3] != "off")) return false;
		Company *c = Company::Get(*company);
		if (argv.size() >= 4) c->settings.engine_renew = argv[3] == "on";
		if (argv.size() >= 5) c->settings.engine_renew_wear = static_cast<uint8_t>(std::clamp<uint>(ParseArg<uint>(argv[4]).value_or(100), 10, 100));
		if (argv.size() == 6) c->settings.engine_renew_money = ParseArg<uint32_t>(argv[5]).value_or(c->settings.engine_renew_money);
		IConsolePrint(CC_INFO, "wearrenew,{},{},+{}%,keeps {}", argv[2], c->settings.engine_renew ? "on" : "off", c->settings.engine_renew_wear, c->settings.engine_renew_money);
		return true;
	}
	if (action == "money" && argv.size() == 4) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<int64_t> amount = ParseArg<int64_t>(argv[3]);
		if (!company.has_value() || !amount.has_value()) return false;
		Company::Get(*company)->money = *amount;
		IConsolePrint(CC_INFO, "wearmoney,{},{}", argv[2], *amount);
		return true;
	}
	if (action == "details" && argv.size() == 3) {
		const Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[2]).value_or(UINT32_MAX)});
		if (v == nullptr || !v->IsPrimaryVehicle()) return false;
		ShowVehicleViewWindow(v);
		Window *view = FindWindowById(WindowClass::VehicleView, v->index);
		if (view != nullptr) view->OnClick({}, WID_VV_SHOW_DETAILS, 1);
		Window *details = FindWindowById(WindowClass::VehicleDetails, v->index);
		if (details != nullptr && v->type == VehicleType::Train) details->OnClick({}, WID_VD_DETAILS_TRAIN_VEHICLES, 1);
		PrintVehicleWear(v);
		return true;
	}
	if (action == "list" && (argv.size() == 4 || argv.size() == 5)) {
		const std::optional<CompanyID> company = CompanyArgument(argv[2]);
		const std::optional<VehicleType> type = VehicleTypeArgument(argv[3]);
		if (!company.has_value() || !type.has_value()) return false;
		ShowVehicleListWindow(*company, *type);
		const VehicleListIdentifier list_id(VehicleListType::Company, *type, *company, company->base());
		Window *w = FindWindowById(GetWindowClassForVehicleType(*type), list_id.ToWindowNumber());
		if (w == nullptr) {
			IConsolePrint(CC_ERROR, "wearlist: no plain list window, the local company's opens as a group window");
			return true;
		}
		const std::span<const StringID> names = static_cast<BaseVehicleListWindow *>(w)->GetVehicleSorterNames();
		const auto wear_name = std::ranges::find(names, STR_SORT_BY_WEAR);
		if (wear_name == names.end()) return false;
		w->OnDropdownSelect(WID_VL_SORT_BY_PULLDOWN, static_cast<int>(wear_name - names.begin()), 0);
		if (argv.size() == 5 && argv[4] == "desc") w->OnClick({}, WID_VL_SORT_ORDER, 1);
		w->SetDirty();
		IConsolePrint(CC_INFO, "wearlist,{},{}", argv[2], argv[3]);
		return true;
	}
	for (size_t i = 1; i < argv.size(); i++) {
		const Vehicle *v = Vehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[i]).value_or(UINT32_MAX)});
		if (v != nullptr && v->IsPrimaryVehicle()) PrintVehicleWear(v, true);
	}
	return true;
}

/** Opens the settings window on its advanced tab, showing every category, with a filter typed in, so a shot shows which settings match. */
static bool ConPeepsSettingsWin(std::span<std::string_view> argv)
{
	_settings_client.gui.settings_restriction_mode = RM_ALL;
	ShowGameOptions();
	Window *w = FindWindowByClass(WindowClass::GameOptions);
	if (w == nullptr) return false;
	w->OnClick({}, WID_GO_TAB_ADVANCED, 1);
	if (argv.size() > 1) {
		QueryString *filter = w->GetQueryString(WID_GO_FILTER);
		if (filter == nullptr) return false;
		filter->text.Assign(argv[1]);
		w->OnEditboxChanged(WID_GO_FILTER);
	}
	w->SetDirty();
	return true;
}

/** The company's airport by an industry, else a test airport with a runway of @p runway tiles on the nearest spot whose catchment covers it. A taker's must accept the cargo. */
static StationID TestIndustryAirport(const Industry *ind, CargoType cargo, bool taker, uint8_t runway)
{
	const auto fits = [&](const Station *st) {
		if (st->owner != _current_company || !st->facilities.Test(StationFacility::Airport)) return false;
		if (st->airport.IsModular() && st->airport.modular.hangar_runway < runway) return false;
		return !taker || st->goods[cargo].status.Test(GoodsEntry::State::Acceptance);
	};
	for (const Station *st : ind->stations_near) {
		if (fits(st)) return st->index;
	}
	const TileIndex centre = TileXY(TileX(ind->location.tile) + ind->location.w / 2, TileY(ind->location.tile) + ind->location.h / 2);
	const int reach = static_cast<int>(TestAirportCatchment());
	/* The site is clear land or trees, which accept nothing, so the catchment as it stands is what the station will take. */
	const auto covers = [&](const TileArea &area) {
		if (!AirportCovers(area, ind)) return false;
		return !taker || GetAcceptanceAroundTiles(area.tile, area.w, area.h, reach).first[cargo] >= 8;
	};
	return BuildTestAirportNear(centre, 12, runway, false, covers);
}

/**
 * Planes forced to carry a freight cargo, calling in turn at airports by the listed industries. A company of its own owns them, since the save's local company can be an AI's, which sells planes it did not buy.
 * A stop written as industries joined by '+' gets one airport that covers them all. Last words unload, empty (unload and leave empty) or transfer give every stop after the first that order, and full has the first stop wait for a full load of any cargo.
 */
static bool ConPeepsCargoLine(std::span<std::string_view> argv)
{
	OrderUnloadType unload = OrderUnloadType::UnloadIfPossible;
	OrderLoadType load = OrderLoadType::LoadIfPossible;
	bool full = false;
	for (; argv.size() > 1; argv = argv.first(argv.size() - 1)) {
		const std::string_view word = argv.back();
		if (word == "unload") {
			unload = OrderUnloadType::Unload;
		} else if (word == "empty") {
			unload = OrderUnloadType::Unload;
			load = OrderLoadType::NoLoad;
		} else if (word == "transfer") {
			unload = OrderUnloadType::Transfer;
		} else if (word == "full") {
			full = true;
		} else {
			break;
		}
	}
	if (argv.size() < 5) return true;
	const CargoType cargo = CargoOfLabel(argv[1]);
	const uint planes = ParseArg<uint32_t>(argv[2]).value_or(0);
	if (!IsValidCargoType(cargo)) return true;
	const Company *company = DoStartupNewCompany(DSNC_NONE);
	if (company == nullptr) {
		IConsolePrint(CC_ERROR, "cargoline: no room for a company");
		return true;
	}
	const CompanyID owner = company->index;
	TestLineBuild build(owner, true);
	AutoRestoreBackup cur_company(_current_company, owner);
	Company::Get(owner)->money = 1'000'000'000;
	std::vector<std::vector<const Industry *>> stop_industries;
	std::vector<TileIndex> spots;
	for (size_t i = 3; i < argv.size(); i++) {
		std::vector<const Industry *> &inds = stop_industries.emplace_back();
		for (const auto part : std::views::split(argv[i], '+')) {
			const Industry *ind = Industry::GetIfValid(IndustryID{static_cast<uint16_t>(ParseArg<uint32_t>(std::string_view(part.begin(), part.end())).value_or(0))});
			if (ind != nullptr) inds.push_back(ind);
		}
		if (!inds.empty()) spots.push_back(inds[0]->location.tile);
	}
	const uint8_t runway = TestLineRunway(owner, false, TestLineLeg(spots, 12));
	std::vector<StationID> stops;
	std::string line;
	for (size_t i = 3; i < argv.size(); i++) {
		const std::vector<const Industry *> &inds = stop_industries[i - 3];
		StationID st = StationID::Invalid();
		if (inds.size() == 1) {
			st = build.Airport(TestIndustryAirport(inds[0], cargo, i > 3, runway));
		} else if (!inds.empty()) {
			st = build.Airport(AirportCoveringAll(inds, runway));
		}
		if (st == StationID::Invalid()) {
			IConsolePrint(CC_ERROR, "cargoline: no airport by {}", argv[i]);
			return true;
		}
		stops.push_back(st);
		line += fmt::format(",{}", st);
	}
	const uint leg_squared = TestLineLegSquared(stops);
	const EngineID plane = TestPlane(owner, false, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "cargoline: no plane flies {} tiles", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("cargoline", plane, stops)) return true;
	const auto setup = [&](Order &order, uint k) {
		if (k > 0) {
			order.SetUnloadType(unload);
			order.SetLoadType(load);
		} else if (full) {
			order.SetLoadType(OrderLoadType::FullLoadAny);
		}
	};
	for (uint i = 0; i < planes; i++) {
		const TileIndex hangar = Station::Get(stops[i % stops.size()])->airport.GetHangarTile(0);
		if (build.Plane(plane, stops, hangar, cargo, setup)) continue;
		IConsolePrint(CC_ERROR, "cargoline: plane {} not built", i);
		return true;
	}
	build.Open();
	IConsolePrint(CC_INFO, "cargoline{},company {}", line, owner.base() + 1);
	return true;
}

/** A test airport with a runway of @p runway tiles whose catchment covers a grocery of @p town that takes @p cargo, over land or houses beside it. */
static StationID TestGroceryAirport(Town *town, CargoType cargo, uint8_t runway)
{
	const int reach = static_cast<int>(TestAirportCatchment());
	for (const TileIndex grocery : TownGroceries(town->index)) {
		/* A grocery that does not take the cargo would have every site around it built and razed. */
		if (GetAcceptanceAroundTiles(grocery, 1, 1, 0).first[cargo] < 8) continue;
		const int x = TileX(grocery);
		const int y = TileY(grocery);
		const auto covers = [&](const TileArea &area) {
			if (x < static_cast<int>(TileX(area.tile)) - reach || x > static_cast<int>(TileX(area.tile) + area.w - 1) + reach) return false;
			return y >= static_cast<int>(TileY(area.tile)) - reach && y <= static_cast<int>(TileY(area.tile) + area.h - 1) + reach;
		};
		/* The grocery takes the cargo on its own and the site never holds an industry tile, so covering it is enough. */
		const StationID st = BuildTestAirportNear(grocery, reach + runway / 2 + 4, runway, true, covers);
		if (st == StationID::Invalid()) continue;
		IConsolePrint(CC_INFO, "groceryairport,{},{}x{}", st, x, y);
		return st;
	}
	return StationID::Invalid();
}

/**
 * Planes forced to carry a food from an airport by the nearest industry making it, 16 tiles or more from a town, to one by a grocery of the town,
 * so the food reaches the grocery through a station.
 */
static bool ConPeepsFoodLine(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Fly a food from the nearest industry making it to a town's grocery. Usage: 'peeps_foodline <LABEL> <planes> <town>'.");
		return true;
	}
	const CargoType cargo = CargoOfLabel(argv[1]);
	const uint planes = ParseArg<uint32_t>(argv[2]).value_or(0);
	const std::optional<uint> town_id = ParseArg<uint>(argv[3]);
	if (!IsValidCargoType(cargo) || !town_id.has_value() || !Town::IsValidID(*town_id)) return false;
	const Industry *ind = nullptr;
	for (const Industry *candidate : Industry::Iterate()) {
		const uint distance = DistanceManhattan(candidate->location.tile, Town::Get(*town_id)->xy);
		if (distance < 16 || std::ranges::none_of(candidate->Produced(), [cargo](const auto &p) { return p.cargo == cargo; })) continue;
		if (ind == nullptr || distance < DistanceManhattan(ind->location.tile, Town::Get(*town_id)->xy)) ind = candidate;
	}
	if (ind == nullptr) {
		IConsolePrint(CC_ERROR, "foodline: nothing makes {}", argv[1]);
		return true;
	}
	const Company *company = DoStartupNewCompany(DSNC_NONE);
	if (company == nullptr) {
		IConsolePrint(CC_ERROR, "foodline: no room for a company");
		return true;
	}
	const CompanyID owner = company->index;
	TestLineBuild build(owner, true);
	AutoRestoreBackup cur_company(_current_company, owner);
	Company::Get(owner)->money = 1'000'000'000;
	const std::array<TileIndex, 2> spots = {ind->location.tile, Town::Get(*town_id)->xy};
	const uint8_t runway = TestLineRunway(owner, false, TestLineLeg(spots, 12));
	const StationID from = build.Airport(TestIndustryAirport(ind, cargo, false, runway));
	const StationID to = from == StationID::Invalid() ? StationID::Invalid() : build.Airport(TestGroceryAirport(Town::Get(*town_id), cargo, runway));
	if (from == StationID::Invalid() || to == StationID::Invalid()) {
		IConsolePrint(CC_ERROR, "foodline: no {}", from == StationID::Invalid() ? "airport by the industry" : "airport by a grocery");
		return true;
	}
	const std::array<StationID, 2> stops = {from, to};
	const uint leg_squared = TestLineLegSquared(stops);
	const EngineID plane = TestPlane(owner, false, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "foodline: no plane flies {} tiles", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("foodline", plane, stops)) return true;
	const TileIndex hangar = Station::Get(from)->airport.GetHangarTile(0);
	for (uint i = 0; i < planes; i++) {
		if (build.Plane(plane, stops, hangar, cargo)) continue;
		IConsolePrint(CC_ERROR, "foodline: plane {} not built", i);
		return true;
	}
	build.Open();
	IConsolePrint(CC_INFO, "foodline,{},industry {},{},{},company {}", argv[1], ind->index, from, to, owner.base() + 1);
	return true;
}

/** The word peeps_hours uses for receiving hours class @p hours. */
static std::string_view HoursClassWord(PeepIndustryHours hours)
{
	switch (hours) {
		case PeepIndustryHours::Day: return "day";
		case PeepIndustryHours::TwoShifts: return "two";
		case PeepIndustryHours::RoundTheClock: return "clock";
	}
	NOT_REACHED();
}

/** An industry's receiving hours class, whether its door is open now and when it next opens, or force an industry type's class (DESIGN.md Receiving hours). */
static bool ConPeepsHours(std::span<std::string_view> argv)
{
	if (argv.size() == 4 && argv[1] == "force") {
		const uint32_t type_arg = ParseArg<uint32_t>(argv[2]).value_or(NUM_INDUSTRYTYPES);
		if (type_arg >= NUM_INDUSTRYTYPES) return true;
		const IndustryType type = static_cast<IndustryType>(type_arg);
		std::optional<PeepIndustryHours> hours;
		if (argv[3] == "day") hours = PeepIndustryHours::Day;
		if (argv[3] == "two") hours = PeepIndustryHours::TwoShifts;
		if (argv[3] == "clock") hours = PeepIndustryHours::RoundTheClock;
		if (!hours.has_value() && argv[3] != "badge") return true;
		ForcePeepReceivingClass(type, hours);
		IConsolePrint(CC_INFO, "hours,force,type {},{}", type, HoursClassWord(PeepReceivingClass(type)));
		return true;
	}
	const Industry *ind = argv.size() == 2 ? Industry::GetIfValid(IndustryID{static_cast<uint16_t>(ParseArg<uint32_t>(argv[1]).value_or(UINT16_MAX))}) : nullptr;
	if (ind == nullptr) {
		IConsolePrint(CC_HELP, "Print an industry's receiving hours class (day, two or clock), whether its door is open now, and the peep clock time it next opens. "
				"'force' gives an industry type a class over its badges until the next load, or 'badge' gives back the badges' class. Run it on every side of a "
				"network game. Usage: 'peeps_hours <industry>' or 'peeps_hours force <industry type> <day|two|clock|badge>'.");
		return true;
	}
	const uint16_t opens = LineMinuteOf(PeepIndustryOpensAt(ind, _state_ticks));
	IConsolePrint(CC_INFO, "hours,{},type {},{},open {},opens {:02}:{:02},now {:02}:{:02}", ind->index, ind->type, HoursClassWord(PeepReceivingClass(ind->type)),
			PeepIndustryReceivesAt(ind, _state_ticks) ? "yes" : "no", opens / 60, opens % 60, LineMinuteOf(_state_ticks) / 60, LineMinuteOf(_state_ticks) % 60);
	return true;
}

/** Set an input's stock to a share of its room in percent, without counting it as delivered. Not for perishables. 'all shut' closes every intake, store shelves included, and leaves the stocks alone. */
static bool ConPeepsSetStock(std::span<std::string_view> argv)
{
	if (argv.size() == 3 && argv[1] == "all" && argv[2] == "shut") {
		uint intakes = 0;
		uint shelves = 0;
		for (Industry *ind : Industry::Iterate()) {
			for (size_t input = 0; PeepIndustryStock(ind, input).has_value(); input++) {
				ClosePeepIntake(ind, input);
				intakes++;
			}
			shelves += ClosePeepShelves(ind);
		}
		IConsolePrint(CC_INFO, "setstock,all,{} intakes closed,{} shelves closed", intakes, shelves);
		return true;
	}
	if (argv.size() < 4) {
		IConsolePrint(CC_HELP, "Set an input's stock to a percent of its room, and print it with the freight planner's want. 'shut' closes its intake. Its room "
				"follows what its buyers ask, which peeps_asked sets. Usage: 'peeps_setstock <industry> <input> <percent> [shut]' or 'peeps_setstock all shut'.");
		return true;
	}
	Industry *ind = Industry::GetIfValid(IndustryID{static_cast<uint16_t>(ParseArg<uint32_t>(argv[1]).value_or(0))});
	const size_t input = ParseArg<uint32_t>(argv[2]).value_or(0);
	const uint percent = ParseArg<uint32_t>(argv[3]).value_or(0);
	if (ind == nullptr) return true;
	const std::optional<PeepStockView> view = PeepIndustryStock(ind, input);
	if (!view.has_value()) return true;
	ind->Accepted()[input].waiting = ClampTo<uint16_t>(static_cast<uint64_t>(view->warehouse) * percent / 100);
	if (argv.size() > 4 && argv[4] == "shut") ClosePeepIntake(ind, input);
	IConsolePrint(CC_INFO, "setstock,{},{},{} of {},want {}", ind->index, input, ind->Accepted()[input].waiting, view->warehouse, PeepIndustryWant(ind, input));
	return true;
}

/**
 * All freight waiting, and of it what went no further: bound here is what a refusing taker left at the station it was bound for, loose is undirected freight waiting away from its pickup.
 * Given a station, these three count only freight waiting there, and a second line splits its waiting freight by cargo. The counters after them say how much refused
 * freight took a route on, stayed aboard or was put off, how much of it its takers' room left aboard, how much freight station ratings took while it waited away from its pickup,
 * and how much freight stayed aboard for a taker whose door was shut by the hour.
 */
static bool ConPeepsStuck(std::span<std::string_view> argv)
{
	const std::optional<uint32_t> only = argv.size() > 1 ? ParseArg<uint32_t>(argv[1]) : std::nullopt;
	uint64_t waiting = 0;
	uint64_t bound = 0;
	uint64_t loose = 0;
	std::string by_cargo;
	for (const Station *st : Station::Iterate()) {
		if (only.has_value() && st->index != *only) continue;
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			const CargoType cargo = cs->Index();
			if (IsCargoInClass(cargo, CargoClass::Passengers)) continue;
			const GoodsEntryData *ged = st->goods[cargo].data.get();
			if (ged == nullptr) continue;
			uint64_t cargo_waiting = 0;
			for (StationCargoList::ConstIterator it = ged->cargo.Packets()->begin(); it != ged->cargo.Packets()->end(); it++) {
				const CargoPacket *cp = *it;
				cargo_waiting += cp->Count();
				if (cp->GetDestination() == st->index) bound += cp->Count();
				if (!cp->HasDestination() && cp->GetFirstStation() != st->index) loose += cp->Count();
			}
			waiting += cargo_waiting;
			if (only.has_value() && cargo_waiting > 0) by_cargo += fmt::format(",{} {}", cs->label.AsString(), cargo_waiting);
		}
	}
	const CargoDeliveryStats &stats = _cargo_delivery_stats;
	IConsolePrint(CC_INFO, "stuck,waiting {},bound here {},loose {},refused routed {},kept {},dropped {},past room {},rating took away {},at a shut door {}", waiting, bound, loose,
			stats.refused_routed, stats.refused_kept, stats.refused_dropped, stats.over_room, stats.rating_lost_away, stats.door_kept);
	if (only.has_value()) IConsolePrint(CC_INFO, "stuckcargo,{}{}", *only, by_cargo);
	return true;
}

/** Console lines the peeps_at command runs at a tick, in the order given. Not saved. */
static std::vector<std::pair<ScaledTickCounter, std::string>> _peep_clock_lines;

void ClearPeepClockScripts()
{
	_peep_clock_lines.clear();
}

void RunPeepClockScripts()
{
	if (_peep_clock_lines.empty()) return;
	std::vector<std::string> due;
	std::erase_if(_peep_clock_lines, [&](const auto &line) {
		if (line.first > _scaled_tick_counter) return false;
		due.push_back(line.second);
		return true;
	});
	for (const std::string &line : due) RunPeepConsoleLine(line);
}

void RunPeepConsoleLine(std::string_view line)
{
	while (!line.empty()) {
		const size_t end = std::min(line.find(';'), line.size());
		const std::string_view command = StrTrimView(line.substr(0, end), " ");
		if (!command.empty()) IConsoleCmdExec(command);
		line.remove_prefix(std::min(end + 1, line.size()));
	}
}

/** The first buildable engine with power on @p railtype for @p company, a wagon if @p wagon. */
static EngineID SunkTestEngine(CompanyID company, RailType railtype, bool wagon)
{
	for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
		const RailVehicleInfo &info = e->VehInfo<RailVehicleInfo>();
		if ((info.railveh_type == RailVehicleType::Wagon) != wagon) continue;
		if (wagon ? !IsCompatibleRail(info.railtypes, railtype) : !HasPowerOnRail(info.railtypes, railtype)) continue;
		if (IsEngineBuildable(e->index, VehicleType::Train, company)) return e->index;
	}
	return EngineID::Invalid();
}

/** Run console lines at a time on the peep clock, so a test acts at a time of day that a month script cannot pick. */
static bool ConPeepsAt(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Run console commands, split by ';', at a time on the peep clock that many peep days after today. Single player only, not saved. Usage: 'peeps_at <days> <HH:MM> \"<commands>\"'.");
		return true;
	}
	if (_networking) return false;
	const std::optional<uint> days = ParseArg<uint>(argv[1]);
	const size_t colon = argv[2].find(':');
	if (!days.has_value() || colon == std::string_view::npos) return false;
	const std::optional<uint> hours = ParseArg<uint>(argv[2].substr(0, colon));
	const std::optional<uint> minutes = ParseArg<uint>(argv[2].substr(colon + 1));
	if (!hours.has_value() || !minutes.has_value() || *hours >= 24 || *minutes >= 60) return false;
	const ScaledTickCounter at = (PeepToday() + *days) * PEEP_TICKS_PER_DAY + (*hours * 60 + *minutes) * PEEP_TICKS_PER_MINUTE;
	if (at <= _scaled_tick_counter) {
		IConsolePrint(CC_ERROR, "at,already past");
		return true;
	}
	_peep_clock_lines.emplace_back(at, std::string(argv[3]));
	IConsolePrint(CC_INFO, "at,day {},{:02}:{:02},{}", PeepToday() + *days, *hours, *minutes, argv[3]);
	return true;
}

/** Log one industry's jobs and stock each peep day. */
static bool ConPeepsWatch(std::span<std::string_view> argv)
{
	if (argv.size() < 2) return true;
	_peep_watch_industry = IndustryID{static_cast<uint16_t>(ParseArg<uint32_t>(argv[1]).value_or(0))};
	return true;
}

/**
 * Print the road vehicle turns at stops counted since the last reset: orders advanced where a turn was weighed, turns
 * chosen, made and refused by tram track, Turn around commands, the vehicle that turned most, and the drive-through
 * stops with how many a NewGRF draws. 'list' adds each vehicle's turns, 'reset' clears the counts.
 */
static bool ConPeepsUTurns(std::span<std::string_view> argv)
{
	RoadVehTurnStats &stats = _road_veh_turn_stats;
	if (argv.size() > 1 && argv[1] == "reset") {
		stats = {};
		return true;
	}
	uint road_vehicles = 0;
	for (const RoadVehicle *v : RoadVehicle::Iterate()) {
		if (v->IsFrontEngine()) road_vehicles++;
	}
	uint drive_through = 0;
	uint newgrf_drive_through = 0;
	for (const RoadStop *rs : RoadStop::Iterate()) {
		if (!IsDriveThroughStopTile(rs->xy)) continue;
		drive_through++;
		if (GetRoadStopSpec(rs->xy) != nullptr) newgrf_drive_through++;
	}
	uint32_t most = 0;
	VehicleID most_vehicle = VehicleID::Invalid();
	for (const auto &[id, turns] : stats.vehicle_turns) {
		if (turns > most) {
			most = turns;
			most_vehicle = id;
		}
	}
	IConsolePrint(CC_INFO, "uturns,checks,{},chosen,{},turned,{},refused,{},buttons,{},vehicles,{},turning,{},most,{},vehicle,{},dtstops,{},newgrf,{}",
			stats.checks, stats.chosen, stats.turned, stats.refused, stats.buttons, road_vehicles, stats.vehicle_turns.size(), most, most_vehicle,
			drive_through, newgrf_drive_through);
	uint joint_tables = 0;
	const uint joint_table_jumps = CountJointTurnJumps(joint_tables);
	IConsolePrint(CC_INFO, "jointturns,straight,{},piece,{},v,{},jumps,{},tables,{},tablejumps,{},piecejumps,{},hops,{}",
			stats.joint_turns[0], stats.joint_turns[1], stats.joint_turns[2], stats.joint_jumps, joint_tables, joint_table_jumps,
			stats.piece_jumps, stats.piece_hops);
	if (argv.size() > 1 && argv[1] == "list") {
		for (const auto &[id, turns] : stats.vehicle_turns) IConsolePrint(CC_INFO, "uturn,{},{}", id, turns);
	}
	return true;
}

/**
 * Print every road vehicle part on a lay-by stop or a taper beside one: where it is on the tile, its state, whether
 * its vehicle stands in the lay-by and the shift it is drawn with. `time` instead times the shift of every road vehicle
 * part, as each viewport update reckons it.
 */
static bool ConPeepsBays(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "time") {
		std::vector<RoadVehicle *> parts;
		for (RoadVehicle *v : RoadVehicle::Iterate()) parts.push_back(v);
		constexpr int ROUNDS = 100;
		int shifted = 0;
		const auto start = std::chrono::steady_clock::now();
		for (int round = 0; round < ROUNDS; round++) {
			for (RoadVehicle *v : parts) shifted += GetLayByShift(v) != LayByShift{};
		}
		const uint64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
		IConsolePrint(CC_INFO, "bays,time,parts,{},shifted,{},ns_per_part,{:.1f}", parts.size(), shifted / ROUNDS,
				parts.empty() ? 0.0 : static_cast<double>(ns) / (ROUNDS * parts.size()));
		return true;
	}
	uint stops = 0;
	for (const RoadStop *rs : RoadStop::Iterate()) stops += IsLayByTile(rs->xy);
	IConsolePrint(CC_INFO, "bays,stops,{}", stops);
	for (RoadVehicle *v : RoadVehicle::Iterate()) {
		const bool on_stop = IsLayByTile(v->tile);
		if (!on_stop && LayByLeadAxis(v->tile) == Axis::Invalid) continue;
		const RoadVehicle *front = v->First();
		const LayByShift shift = GetLayByShift(v);
		uint part = 0;
		for (const RoadVehicle *u = front; u != v; u = u->Next()) part++;
		IConsolePrint(CC_INFO, "bay,veh,{},part,{},tile,{},{},{},x,{},y,{},state,{},frame,{},speed,{},order,{},layby,{},wait,{},shift,{},{}",
				front->index, part, TileX(v->tile), TileY(v->tile), on_stop ? "stop" : "lead",
				v->x_pos & TILE_UNIT_MASK, v->y_pos & TILE_UNIT_MASK, v->state, v->frame, front->cur_speed,
				to_underlying(front->current_order.GetType()), front->layby_station == StationID::Invalid() ? -1 : static_cast<int>(front->layby_station.base()),
				front->layby_wait, shift.x, shift.y);
	}
	return true;
}

/**
 * Print the lay-by events counted since the last reset: vehicles that stopped in a lay-by, behind another one, or in
 * the lane since they did not fit, pull outs with their waits, passes and ticks passers waited behind a vehicle loading
 * in the lane, the vehicles standing in lay-bys now and the backstops. `reset` clears the counts.
 */
static bool ConPeepsLayBys(std::span<std::string_view> argv)
{
	LayByStats &stats = _layby_stats;
	if (argv.size() > 1 && argv[1] == "reset") {
		stats = {};
		return true;
	}
	uint standing = 0;
	for (const RoadVehicle *v : RoadVehicle::Iterate()) {
		if (v->IsFrontEngine() && v->layby_station != StationID::Invalid()) standing++;
	}
	IConsolePrint(CC_INFO, "laybys,entered,{},queued,{},in_lane,{},merges,{},gave_way,{},merge_mean,{:.1f},merge_longest,{},passes,{},lane_blocks,{},standing,{},backstops,{}",
			stats.entered, stats.queued, stats.in_lane, stats.merges, stats.gave_way,
			stats.merges == 0 ? 0.0 : static_cast<double>(stats.merge_ticks) / stats.merges, stats.merge_longest, stats.passes,
			stats.lane_blocks, standing, _road_light_stats.backstops);
	return true;
}

/** The entry tile of the bay that yard tile @p tile lies in. */
static TileIndex YardBayEntry(TileIndex tile)
{
	const YardTilePlace place = GetYardTilePlace(tile);
	return TileAdd(tile, TileOffsByDiagDir(place.facing) * static_cast<int>(place.from_entry));
}

/**
 * Print the yards: each road leading into a head, which must never exist, each vehicle with a part on a yard tile, each
 * bay with the vehicles loading wholly in it or sticking out into the street, and the turns counted since the last
 * reset by tiles from the entry. `reset` clears the counts.
 */
static bool ConPeepsYards(std::span<std::string_view> argv)
{
	if (argv.size() > 1 && argv[1] == "reset") {
		_yard_stats = {};
		return true;
	}
	struct Bay {
		StationID station;
		StationType type;
		YardTilePlace place;
		uint loading_in = 0;
		uint loading_out = 0;
	};
	btree::btree_map<TileIndex, Bay> bays;
	uint tiles = 0;
	uint head_meets = 0;
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsTileType(t, TileType::Station) || !IsRoadYardTile(t)) continue;
		tiles++;
		const YardTilePlace place = GetYardTilePlace(t);
		if (place.from_entry == 0) bays.insert({t, Bay{GetStationIndex(t), GetStationType(t), place}});
		if (place.depth != YardDepth::Head && place.depth != YardDepth::Single) continue;
		const TileIndex behind = AddTileIndexDiffCWrap(t, TileIndexDiffCByDiagDir(ReverseDiagDir(place.facing)));
		if (behind == INVALID_TILE || !RoadLeadsToward(behind, place.facing)) continue;
		head_meets++;
		IConsolePrint(CC_INFO, "yard,head_meet,{},{}", TileX(behind), TileY(behind));
	}

	std::vector<const RoadVehicle *> fronts;
	for (const RoadVehicle *v : RoadVehicle::Iterate()) {
		if (!v->IsFrontEngine()) continue;
		bool touches = false;
		for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) touches |= IsRoadYardTile(u->tile);
		if (touches) fronts.push_back(v);
	}
	for (const RoadVehicle *v : fronts) {
		const RoadVehicle *in_yard = v;
		while (!IsRoadYardTile(in_yard->tile)) in_yard = in_yard->Next();
		const TileIndex entry = YardBayEntry(in_yard->tile);
		uint parts_in = 0;
		uint parts_out = 0;
		for (const RoadVehicle *u = v; u != nullptr; u = u->Next()) {
			const bool in = IsRoadYardTile(u->tile) && YardBayEntry(u->tile) == entry;
			parts_in += in;
			parts_out += !in;
		}
		const bool loading = v->current_order.IsType(OT_LOADING);
		auto bay = bays.find(entry);
		if (loading && bay != bays.end()) (parts_out == 0 ? bay->second.loading_in : bay->second.loading_out)++;
		const bool front_in = IsRoadYardTile(v->tile);
		IConsolePrint(CC_INFO, "yard,veh,{},bay,{},{},front,{},{},from_entry,{},inbound,{},x,{},y,{},speed,{},blocked,{},order,{},parts_in,{},parts_out,{}",
				v->index, TileX(entry), TileY(entry), TileX(v->tile), TileY(v->tile),
				front_in ? static_cast<int>(GetYardTilePlace(v->tile).from_entry) : -1, front_in && IsYardInbound(v),
				v->x_pos & TILE_UNIT_MASK, v->y_pos & TILE_UNIT_MASK, v->cur_speed, v->blocked_ctr,
				to_underlying(v->current_order.GetType()), parts_in, parts_out);
	}

	for (const auto &[entry, bay] : bays) {
		IConsolePrint(CC_INFO, "yard,bay,{},{},station,{},{},facing,{},depth,{},rightmost,{},loading_in,{},loading_out,{}",
				TileX(entry), TileY(entry), bay.station, bay.type == StationType::Bus ? "bus" : "truck", to_underlying(bay.place.facing),
				bay.place.bay_depth, bay.place.rightmost, bay.loading_in, bay.loading_out);
	}
	const YardStats &stats = _yard_stats;
	IConsolePrint(CC_INFO, "yards,tiles,{},bays,{},head_meets,{},vehicles,{},turns,{},{},{},{},head_turns,{},queued_loads,{}",
			tiles, bays.size(), head_meets, fronts.size(), stats.turns[0], stats.turns[1], stats.turns[2], stats.turns[3], stats.head_turns, stats.queued_loads);
	return true;
}

/* Town set and sprawl evaluation. */

/** House census: every house type and town with counts. */
static bool ConPeepsHouses(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "List every house type and town with counts. Usage: 'peeps_houses'");
		return true;
	}
	struct Row { uint32_t buildings = 0, tiles = 0, population = 0; };
	std::map<HouseID, Row> rows;
	std::map<TownID, std::array<uint32_t, 4>> towns; // house tiles, max distance, buildings, tiles in zone 0
	std::map<std::pair<TownID, HouseID>, uint32_t> town_types; // population per town and house type
	uint32_t land = 0;
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsTileType(t, TileType::Water) && !IsTileType(t, TileType::Void)) land++;
		if (!IsTileType(t, TileType::House)) continue;
		const HouseID id = GetHouseType(t);
		const HouseSpec *hs = HouseSpec::Get(id);
		Row &row = rows[id];
		row.tiles++;
		row.population += HousePeople(hs);
		const bool north = hs->building_flags.Any(BUILDING_HAS_1_TILE);
		if (north) row.buildings++;
		const Town *town = Town::GetByTile(t);
		town_types[{town->index, id}] += HousePeople(hs);
		auto &tw = towns[town->index];
		tw[0]++;
		tw[1] = std::max<uint32_t>(tw[1], DistanceManhattan(t, town->xy));
		if (north) tw[2]++;
		if (DistanceSquare(t, town->xy) <= town->cache.squared_town_zone_radius[0]) tw[3]++;
	}
	IConsolePrint(CC_INFO, "map,{},{}", land, Map::Size());
	for (const auto &[id, row] : rows) {
		const HouseSpec *hs = HouseSpec::Get(id);
		IConsolePrint(CC_INFO, "type,{},{},{},{},{},{},{},{},{},{},{}", id, hs->grf_prop.grfid, hs->grf_prop.local_id, hs->grf_prop.subst_id,
			hs->building_flags.base(), hs->population, row.buildings, row.tiles, row.population, hs->class_id, GetString(hs->building_name));
	}
	for (const auto &[id, tw] : towns) {
		const Town *town = Town::Get(id);
		IConsolePrint(CC_INFO, "town,{},{},{},{},{},{},{},{},{},{},{}", id, town->cache.population, town->cache.num_houses, tw[0], tw[1], tw[2], tw[3], town->larger_town ? 1 : 0,
			TileX(town->xy), TileY(town->xy), GetString(STR_TOWN_NAME, town->index));
	}
	for (const auto &[key, population] : town_types) {
		if (population > 0) IConsolePrint(CC_INFO, "tt,{},{},{}", key.first, key.second, population);
	}
	return true;
}

/** Three letters for what stands on @p tile, for a zone map: a quarter house's kind and front, road, a road depot, a level crossing, open land or another house. */
static std::string ZoneMapCell(TileIndex tile)
{
	static constexpr std::array<std::string_view, 4> FRONTS = {"ne", "se", "sw", "nw"};
	if (IsLevelCrossingTile(tile)) return "X..";
	if (IsRoadDepotTile(tile)) return fmt::format("D{}", FRONTS[to_underlying(GetRoadDepotDirection(tile))]);
	if (IsTileType(tile, TileType::Road)) return "###";
	if (!IsTileType(tile, TileType::House)) return IsOpenTownLand(tile) ? "..." : "~~~";
	if (IsPromenadeHotelTile(tile)) return IsHouseCompleted(tile) ? "O.." : "o..";
	const HouseID house = GetHouseType(tile);
	const std::string_view front = FRONTS[to_underlying(PeepHouseFront(house))];
	std::string cell;
	switch (PeepHouseQuarter(house)) {
		case PeepQuarter::Row: cell = fmt::format("R{}", front); break;
		case PeepQuarter::Warehouse: cell = fmt::format("H{}", front); break;
		case PeepQuarter::Works: cell = fmt::format("W{}", front); break;
		case PeepQuarter::Backyard: cell = "B.."; break;
		case PeepQuarter::Allotment: cell = "A.."; break;
		case PeepQuarter::Pitch: cell = "P.."; break;
		default: cell = "h.."; break;
	}
	if (!IsHouseCompleted(tile)) cell[0] = static_cast<char>(std::tolower(cell[0]));
	return cell;
}

/** How many tiles out ZoneTilesOut searches. A zone with no house of its town outside zones near would cost each tile a search of the town. */
static constexpr int ZONE_OUT_SEARCH = 16;

/**
 * The most tiles a tile of @p zone lies from its nearest house of the zone's town outside every zone, as the larger of the x and y gaps, or
 * `>ZONE_OUT_SEARCH` when a tile has none that close.
 */
static std::string ZoneTilesOut(const TownZone &zone)
{
	const auto town_house = [&zone](int x, int y) {
		if (x < 0 || y < 0 || x > static_cast<int>(Map::MaxX()) || y > static_cast<int>(Map::MaxY())) return false;
		const TileIndex tile = TileXY(x, y);
		return IsTileType(tile, TileType::House) && GetTownIndex(tile) == zone.town && TownZoneOn(tile) == nullptr;
	};
	const auto nearest = [&](TileIndex tile) {
		const int x = TileX(tile);
		const int y = TileY(tile);
		for (int r = 1; r <= ZONE_OUT_SEARCH; r++) {
			for (int i = -r; i <= r; i++) {
				if (town_house(x + i, y - r) || town_house(x + i, y + r) || town_house(x - r, y + i) || town_house(x + r, y + i)) return r;
			}
		}
		return ZONE_OUT_SEARCH + 1;
	};
	int farthest = 0;
	for (const TileIndex tile : zone.area) {
		farthest = std::max(farthest, nearest(tile));
		if (farthest > ZONE_OUT_SEARCH) return fmt::format(">{}", ZONE_OUT_SEARCH);
	}
	return fmt::format("{}", farthest);
}

/** Prints the zones of @p town other than green strips as maps, a tile round each, one console line per map row. */
static void PrintTownZoneMaps(TownID town)
{
	for (size_t i = 0; i < _town_zones.size(); i++) {
		const TownZone &zone = _town_zones[i];
		if (zone.kind == TownZoneKind::Green || zone.town != town) continue;
		const uint x0 = TileX(zone.area.tile);
		const uint y0 = TileY(zone.area.tile);
		IConsolePrint(CC_INFO, "zones,map,{},{},{},{},{},{}", i, TownZoneKindName(zone.kind), x0, y0, zone.area.w, zone.area.h);
		for (uint y = y0 - 1; y <= y0 + zone.area.h; y++) {
			std::string cells;
			for (uint x = x0 - 1; x <= x0 + zone.area.w; x++) {
				if (!cells.empty()) cells += ' ';
				cells += ZoneMapCell(TileXY(x, y));
			}
			IConsolePrint(CC_INFO, "zones,row,{},{}", y, cells);
		}
	}
}

/** Trips turned away for full beds that the promenade commands give a town, enough that its hotel share stays full past several big hotels. */
static constexpr uint32_t PROMENADE_TEST_DEMAND = 4000 * HOTEL_DEMAND_PER_TRIP;

/** The two letters a console line gives @p side. */
static std::string_view SideName(DiagDirection side)
{
	static constexpr std::array<std::string_view, 4> SIDES = {"ne", "se", "sw", "nw"};
	return SIDES[to_underlying(side)];
}

/** Tiles of promenade @p zone that lie on an industry, a station, an old centre, another zone, or water other than the sea or its coast off the road row, which a promenade must never cover. */
static uint PromenadeBadTiles(const TownZone &zone)
{
	const TileArea walk = PromenadeWalk(zone);
	uint bad = 0;
	for (const TileIndex tile : zone.area) {
		const TileType type = GetTileType(tile);
		const bool shore = type == TileType::Water && (IsSea(tile) || IsCoast(tile) || (GetWaterTileType(tile) == WaterTileType::ClearRocks && GetWaterClass(tile) == WaterClass::Sea)) && !walk.Contains(tile);
		const bool covered = (type == TileType::Water && !shore) || type == TileType::Industry || type == TileType::Station;
		if (covered || TownZoneOn(tile) != &zone || InOldCentre(tile)) bad++;
	}
	return bad;
}

/** The seafront of the promenade of @p town as `WxH houses N`, the houses being the tiles that hold one, else `none`. */
static std::string SeafrontLine(TownID town)
{
	for (const TownZone &zone : _town_zones) {
		if (zone.kind != TownZoneKind::Seafront || zone.town != town) continue;
		uint houses = 0;
		for (const TileIndex tile : zone.area) houses += IsTileType(tile, TileType::House) ? 1 : 0;
		return fmt::format("{}x{} at {}x{} houses {}", zone.area.w, zone.area.h, TileX(zone.area.tile), TileY(zone.area.tile), houses);
	}
	return "none";
}

/**
 * Prints each promenade with its seafront, each resort from 300 residents with none, then a line that counts resorts from 300 residents, those
 * with a promenade, a promenade a town of another character holds, hotel buildings on promenades, the big ones among them, their beds, and big
 * hotels standing outside a promenade.
 */
static void PrintPromenades()
{
	std::vector<bool> promenade_of(Town::GetPoolSize(), false);
	uint wrong_character = 0;
	for (const TownZone &zone : _town_zones) {
		if (zone.kind != TownZoneKind::Promenade) continue;
		const Town *t = Town::Get(zone.town);
		promenade_of[zone.town.base()] = true;
		if (t->character != TownCharacter::Resort) wrong_character++;
		uint hotels = 0;
		uint big = 0;
		uint beds = 0;
		for (const TileIndex tile : zone.area) {
			if (!IsPromenadeHotelTile(tile)) continue;
			HouseID house = GetHouseType(tile);
			if (GetHouseNorthPart(house) != TileDiffXY(0, 0)) continue;
			const HouseSpec *hs = HouseSpec::Get(house);
			hotels++;
			if (hs->building_flags.Test(BuildingFlag::Size2x2)) big++;
			beds += HouseBeds(hs);
		}
		const TileArea walk = PromenadeWalk(zone);
		IConsolePrint(CC_INFO, "zones,promenade,{},{},{},{},{},{},{},{},walk {}x{},hotels {},big {},beds {},bad {},seafront {}", zone.town, t->cache.population,
				TownCharacterName(t->character), TileX(zone.area.tile), TileY(zone.area.tile), zone.area.w, zone.area.h, SideName(zone.front), TileX(walk.tile),
				TileY(walk.tile), hotels, big, beds, PromenadeBadTiles(zone), SeafrontLine(zone.town));
	}
	uint resorts = 0;
	uint resorts_laid = 0;
	for (const Town *t : Town::Iterate()) {
		if (t->character != TownCharacter::Resort || t->cache.population < 300) continue;
		resorts++;
		if (promenade_of[t->index.base()]) {
			resorts_laid++;
		} else {
			IConsolePrint(CC_INFO, "zones,promenade,{},{},resort,none", t->index, t->cache.population);
		}
	}
	uint big_total = 0;
	uint big_outside = 0;
	uint beds_total = 0;
	uint hotels_total = 0;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House) || TownZoneAt(tile) != TownZoneKind::Promenade || !IsPromenadeHotelTile(tile)) continue;
		HouseID house = GetHouseType(tile);
		if (GetHouseNorthPart(house) != TileDiffXY(0, 0)) continue;
		hotels_total++;
		beds_total += HouseBeds(HouseSpec::Get(house));
	}
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House)) continue;
		HouseID house = GetHouseType(tile);
		if (GetHouseNorthPart(house) != TileDiffXY(0, 0)) continue;
		const HouseSpec *hs = HouseSpec::Get(house);
		if (!hs->building_flags.Test(BuildingFlag::Size2x2) || HouseBeds(hs) == 0) continue;
		big_total++;
		if (TownZoneAt(tile) != TownZoneKind::Promenade) big_outside++;
	}
	IConsolePrint(CC_INFO, "zones,promenades,resorts {},laid {},other characters {},hotels {},big {},beds {},big outside {}", resorts, resorts_laid, wrong_character,
			hotels_total, big_total, beds_total, big_outside);
}

/** Print each town's zones and the steps it waits on, or lay one town's next step now as play lays it. */
static bool ConPeepsZones(std::span<std::string_view> argv)
{
	if (argv.size() == 2 && argv[1] == "promenades") {
		PrintPromenades();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "demand") {
		for (const Town *t : Town::Iterate()) _peep_world.hotel_demand[t->index] = PROMENADE_TEST_DEMAND;
		IConsolePrint(CC_INFO, "zones,demand,{}", Town::GetNumItems());
		return true;
	}
	if (argv.size() == 3 && (argv[1] == "promenade" || argv[1] == "hotel")) {
		const std::optional<uint32_t> town = ParseArg<uint32_t>(argv[2]);
		if (!town.has_value() || !Town::IsValidID(*town)) {
			IConsolePrint(CC_ERROR, "No such town.");
			return true;
		}
		Town *t = Town::Get(*town);
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		if (argv[1] == "promenade") {
			const PromenadeShape shape = t->character == TownCharacter::Resort ? GivePromenade(t) : PromenadeShape::None;
			ProcessWalkMarks();
			const TownZone *zone = TownPromenade(t->index);
			if (zone == nullptr) {
				IConsolePrint(CC_INFO, "zones,promenade,{},none", t->index);
				return true;
			}
			IConsolePrint(CC_INFO, "zones,promenade,{},{},{},{},{},{},{}", t->index, shape == PromenadeShape::None ? "kept" : PromenadeShapeName(shape), TileX(zone->area.tile),
					TileY(zone->area.tile), zone->area.w, zone->area.h, SideName(zone->front));
			return true;
		}
		const TownZone *zone = TownPromenade(t->index);
		if (zone == nullptr) {
			IConsolePrint(CC_INFO, "zones,hotel,{},no promenade", t->index);
			return true;
		}
		_peep_world.hotel_demand[t->index] = PROMENADE_TEST_DEMAND;
		const TownZone zone_copy = *zone;
		const bool built = BuildPromenadeHotel(t, zone_copy, {INVALID_TILE, true, true, false});
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "zones,hotel,{},{}", t->index, built ? "started" : "no room");
		return true;
	}

	const bool next = argv.size() == 3 && argv[1] == "next";
	const bool remove = argv.size() == 3 && argv[1] == "remove";
	const bool map = argv.size() == 3 && argv[1] == "map";
	if (argv.size() > 2 && !next && !remove && !map) {
		IConsolePrint(CC_HELP, "Print one line per town: residents, steps laid as a bit mask, steps crossed that wait for room, and zones. Then one line per zone "
				"other than green strips: town, kind, box, tiles holding its kind, tiles holding another house, and how many tiles its farthest tile lies from the "
				"nearest house of its town outside zones, or >{} past that. With 'next', lay the town's first step not "
				"yet laid whatever its residents, by the rules of play, so the works quarter is marked done with no zone. With 'remove', delete the town as the scenario editor does, which fails while a station, waypoint or depot belongs to it. "
				"With 'map', print each of the town's zones with a tile round it, three letters a tile: R row, H hall, W works and the side they face, B backyard, A allotment, P pitch, "
				"h another house, O a hotel, the first letter lower case while it is still building, ### road, D a road depot and the side it opens to, X.. a level crossing, "
				"... open land, ~~~ anything else. 'promenades' prints each promenade (town, residents, character, box, the side its road runs, its road's first tile, hotels, big "
				"hotels, beds, tiles on water, an industry, a station or another zone, and its seafront with the tiles that hold a house), each resort from 300 residents with "
				"none, and a count over the map. 'promenade' lays a resort's promenade now whatever its residents, "
				"'hotel' fills the town's hotel demand and builds one hotel on its promenade now, pulling down old houses if it must, and 'demand' fills every town's hotel demand. "
				"Usage: 'peeps_zones [<town>]', 'peeps_zones next|remove|map|promenade|hotel <town>', 'peeps_zones promenades|demand'.", ZONE_OUT_SEARCH);
		return true;
	}
	const std::optional<uint32_t> only = argv.size() >= 2 ? ParseArg<uint32_t>(argv.back()) : std::nullopt;
	if (argv.size() >= 2 && (!only.has_value() || !Town::IsValidID(*only))) {
		IConsolePrint(CC_ERROR, "No such town.");
		return true;
	}
	if (map) {
		PrintTownZoneMaps(Town::Get(*only)->index);
		return true;
	}
	if (remove) {
		CommandCost ret;
		{
			/* Only the scenario editor and world generation may delete a town. */
			AutoRestoreBackup mode(_game_mode, GameMode::Editor);
			AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
			ret = Command<Commands::DeleteTown>::Do(DoCommandFlag::Execute, Town::Get(*only)->index);
		}
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "zones,remove,{},{}", *only, ret.Succeeded() ? std::string("ok") : ErrorText(ret));
		return true;
	}
	if (next) {
		Town *t = Town::Get(*only);
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		const size_t before = _town_zones.size();
		const std::optional<ZoneStepTry> tried = LayNextTownZone(t);
		ProcessWalkMarks();
		if (!tried.has_value()) {
			IConsolePrint(CC_INFO, "zones,next,{},all done", t->index);
		} else if (!tried->laid) {
			IConsolePrint(CC_INFO, "zones,next,{},{},{},no room", t->index, tried->step, ZoneStepName(tried->step));
		} else {
			IConsolePrint(CC_INFO, "zones,next,{},{},{},{} zones", t->index, tried->step, ZoneStepName(tried->step), _town_zones.size() - before);
		}
		return true;
	}
	std::vector<uint> zones(Town::GetPoolSize(), 0);
	for (const TownZone &zone : _town_zones) {
		if (zone.kind != TownZoneKind::Green && zone.kind != TownZoneKind::OldCentre) zones[zone.town.base()]++;
	}
	for (const Town *t : Town::Iterate()) {
		if (only.has_value() && t->index != *only) continue;
		IConsolePrint(CC_INFO, "zones,town,{},{},{:x},{},{}", t->index, t->cache.population, t->zone_steps, TownZoneStepsWaiting(t), zones[t->index.base()]);
	}
	for (size_t i = 0; i < _town_zones.size(); i++) {
		const TownZone &zone = _town_zones[i];
		if (zone.kind == TownZoneKind::Green || (only.has_value() && zone.town != *only)) continue;
		const TownZoneTiles tiles = CountTownZoneTiles(i);
		IConsolePrint(CC_INFO, "zones,zone,{},{},{},{},{},{},{},{},{}", zone.town, TownZoneKindName(zone.kind), TileX(zone.area.tile), TileY(zone.area.tile), zone.area.w,
				zone.area.h, tiles.built, tiles.off, ZoneTilesOut(zone));
	}
	return true;
}

/** Grows every town, or the one given, until its houses rise by a share, and counts the growth steps that took. */
static bool ConPeepsGrow(std::span<std::string_view> argv)
{
	if (argv.size() != 2 && argv.size() != 3) {
		IConsolePrint(CC_HELP, "Usage: 'peeps_grow <percent of houses> [town]'");
		return true;
	}
	const uint percent = ParseArg<uint32_t>(argv[1]).value_or(0);
	const std::optional<uint32_t> only = argv.size() == 3 ? ParseArg<uint32_t>(argv[2]) : std::nullopt;
	if (argv.size() == 3 && (!only.has_value() || !Town::IsValidID(*only))) {
		IConsolePrint(CC_ERROR, "No such town.");
		return true;
	}
	AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
	uint64_t steps = 0;
	int64_t added = 0;
	uint towns = 0;
	/* Houses go up under construction, which the town's population leaves out, so people count each house's full size. */
	const auto count_people = [&only]() {
		uint64_t people = 0;
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (!IsTileType(tile, TileType::House) || (only.has_value() && GetTownIndex(tile) != *only)) continue;
			people += HouseSpec::Get(GetHouseType(tile))->population;
		}
		return people;
	};
	const uint64_t people_start = count_people();
	for (Town *t : Town::Iterate()) {
		if (only.has_value() && t->index != *only) continue;
		const uint start = t->cache.num_houses;
		const uint target = start + start * percent / 100 + 1;
		for (uint i = 0; i < (target - start) * 20 && t->cache.num_houses < target; i++) {
			Command<Commands::ExpandTown>::Do(DoCommandFlag::Execute, t->index, 1, {TownExpandMode::Buildings, TownExpandMode::Roads});
			ProcessWalkMarks();
			steps++;
		}
		towns++;
		added += static_cast<int64_t>(t->cache.num_houses) - start;
		if (t->cache.num_houses < target) {
			IConsolePrint(CC_INFO, "grow,under,{},{},{},{},{}", t->index, TileX(t->xy), TileY(t->xy), t->cache.num_houses, target);
		}
	}
	IConsolePrint(CC_INFO, "grow,{},{}", steps, added);
	IConsolePrint(CC_INFO, "grow,towns,{},people,{},{}", towns, people_start, count_people());
	/* A street edge that points at a diagonal piece tile that does not meet it back is a street dead-ending at a run. */
	uint dead_ends = 0;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsNormalRoadTile(tile) || HasRoadHalfPieces(tile)) continue;
		const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			const TileIndex beyond = TileAddByDiagDir(tile, dir);
			if (!bits.Any(DiagDirToRoadBits(dir)) || !IsValidTile(beyond) || !IsNormalRoadTile(beyond) || !HasRoadHalfPieces(beyond)) continue;
			if (RoadExitsFrom(beyond, DiagDirection::Invalid).Any(DiagDirToRoadBits(ReverseDiagDir(dir)))) continue;
			if (dead_ends++ < 10) IConsolePrint(CC_INFO, "grow,dead end at a piece,{},{}", TileX(tile), TileY(tile));
		}
	}
	IConsolePrint(CC_INFO, "grow,dead ends at pieces,{}", dead_ends);
	return true;
}

/** What stands on @p tile after a backyard test: a house, one still building, a backyard, a road, a footpath or bare land. */
static std::string_view BackyardTestOutcome(TileIndex tile)
{
	if (IsTileType(tile, TileType::House) && IsPeepBackyardHouse(GetHouseType(tile))) return "backyard";
	if (IsTileType(tile, TileType::House)) return IsHouseCompleted(tile) ? "house" : "house building";
	if (IsTileType(tile, TileType::Road)) return "road";
	if (IsTileType(tile, TileType::Object) && GetObjectType(tile) == OBJECT_FOOTPATH) return "footpath";
	return "land";
}

/** The backyards `peeps_backyards mark` noted, which `peeps_backyards since` looks at again. */
static std::vector<TileIndex> _marked_backyards;

/** Every backyard on the map. */
static std::vector<TileIndex> MapBackyards()
{
	std::vector<TileIndex> tiles;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (IsTileType(tile, TileType::House) && IsPeepBackyardHouse(GetHouseType(tile))) tiles.push_back(tile);
	}
	return tiles;
}

/**
 * Prints the backyard and town road tile counts with the backyards that have no way in and examples of each kind, notes the backyards, or prints what
 * stands on the noted ones now and where a road took one.
 */
static void PrintBackyardCensus(std::string_view mode)
{
	if (mode == "since") {
		std::map<std::string_view, uint> outcomes;
		for (TileIndex tile : _marked_backyards) {
			/* The marks outlive a load of a smaller map. */
			if (tile >= Map::Size()) continue;
			const std::string_view outcome = BackyardTestOutcome(tile);
			outcomes[outcome]++;
			if (outcome == "road") IConsolePrint(CC_INFO, "backyards,road,{},{}", TileX(tile), TileY(tile));
		}
		std::string text;
		for (const auto &[outcome, count] : outcomes) text += fmt::format(",{},{}", outcome, count);
		IConsolePrint(CC_INFO, "backyards,since mark,{}{}", _marked_backyards.size(), text);
		return;
	}
	std::vector<TileIndex> backyards = MapBackyards();
	uint town_roads = 0;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (IsTileType(tile, TileType::Road) && HasTownOwnedRoad(tile)) town_roads++;
	}
	uint no_way = 0;
	std::string way_examples;
	std::string no_way_examples;
	for (TileIndex tile : backyards) {
		const bool way_in = PlotHasWayIn(TileArea(tile, 1, 1));
		if (!way_in) no_way++;
		std::string &examples = way_in ? way_examples : no_way_examples;
		if (std::ranges::count(examples, ';') < 8) examples += fmt::format(",{},{};", TileX(tile), TileY(tile));
	}
	IConsolePrint(CC_INFO, "backyards,{},no way in,{},town road tiles,{},way in{},no way in{}", backyards.size(), no_way, town_roads, way_examples, no_way_examples);
	if (mode == "mark") _marked_backyards = std::move(backyards);
}

/** Renews backyards as a town renews an old house, or founds a town store over one, for the backyard break tests (DESIGN.md Quarter tiles and backyards). */
static bool ConPeepsBackyards(std::span<std::string_view> argv)
{
	const bool renew = argv.size() >= 2 && argv[1] == "renew" && (argv.size() == 2 || argv.size() == 4);
	const bool store = argv.size() == 5 && argv[1] == "store";
	const bool census = argv.size() == 2 && (argv[1] == "count" || argv[1] == "mark" || argv[1] == "since");
	if (census) {
		PrintBackyardCensus(argv[1]);
		return true;
	}
	if (!renew && !store) {
		IConsolePrint(CC_HELP, "Renew the backyard at a tile, or every backyard on the map, as a town renews an old house whatever its age, and print what took each plot: "
				"a house, a backyard again, a footpath or bare land, then how many it held back since their town may not grow. Or found a town store of an industry type at a tile over a backyard, as the town's store step does, "
				"after the back-house check it runs, and print both answers. 'count' prints the backyards and town road tiles, 'mark' also notes the backyards, "
				"and 'since' prints what stands on the noted ones now, with each one a road took. 'count' and 'mark' also print how many backyards have no way in, and examples with and without one. "
				"Usage: 'peeps_backyards renew [<x> <y>]', 'peeps_backyards store <type> <x> <y>', 'peeps_backyards <count | mark | since>'.");
		return true;
	}
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	const auto tile_arg = [&](size_t i) -> std::optional<TileIndex> {
		const std::optional<uint> x = ParseArg<uint>(argv[i]);
		const std::optional<uint> y = ParseArg<uint>(argv[i + 1]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return std::nullopt;
		return TileXY(*x, *y);
	};
	if (store) {
		const std::optional<uint> type = ParseArg<uint>(argv[2]);
		const std::optional<TileIndex> tile = tile_arg(3);
		if (!type.has_value() || *type >= NUM_INDUSTRYTYPES || !IsPeepStoreType(static_cast<IndustryType>(*type))) return false;
		if (!tile.has_value() || !IsTileType(*tile, TileType::House)) return false;
		Town *t = Town::GetByTile(*tile);
		const IndustryType store_type = static_cast<IndustryType>(*type);
		const IndustrySpec *spec = GetIndustrySpec(store_type);
		uint w = 1;
		uint h = 1;
		for (const IndustryTileLayoutTile &part : spec->layouts.front()) {
			w = std::max<uint>(w, part.ti.x + 1);
			h = std::max<uint>(h, part.ti.y + 1);
		}
		const bool keeps = PlotKeepsNeighbourWaysIn(TileArea(*tile, w, h), TileArea{});
		const CommandCost ret = BuildTownStore(t, store_type, *tile, true, false, DoCommandFlag::Execute);
		ProcessWalkMarks();
		IConsolePrint(CC_INFO, "backyards,store,keeps ways in,{},{}", keeps ? 1 : 0, ret.Succeeded() ? "built" : fmt::format("refused,{}", ErrorText(ret)));
		return true;
	}

	std::vector<TileIndex> tiles;
	if (argv.size() == 4) {
		const std::optional<TileIndex> tile = tile_arg(2);
		if (!tile.has_value()) return false;
		tiles.push_back(*tile);
	} else {
		tiles = MapBackyards();
	}
	std::map<std::string_view, uint> outcomes;
	uint renewed = 0;
	uint held = 0;
	for (TileIndex tile : tiles) {
		if (!IsTileType(tile, TileType::House) || !IsPeepBackyardHouse(GetHouseType(tile))) continue;
		Town *t = Town::GetByTile(tile);
		if (!PeepTownMayGrow(t)) {
			held++;
			continue;
		}
		RenewTownHouse(t, tile, true);
		ProcessWalkMarks();
		renewed++;
		outcomes[BackyardTestOutcome(tile)]++;
	}
	std::string text;
	for (const auto &[outcome, count] : outcomes) text += fmt::format(",{},{}", outcome, count);
	IConsolePrint(CC_INFO, "backyards,renewed,{}{},held,{}", renewed, text, held);
	return true;
}

/** The industry nearest @p town whose crew works where a satellite of it may start, so a line there carries commuters at once. */
static const Industry *SatelliteWorkplace(const Town *town)
{
	const Industry *best = nullptr;
	uint best_distance = UINT_MAX;
	for (const Industry *ind : Industry::Iterate()) {
		const PeepCrew *crew = PeepIndustryCrew(ind->index);
		if (crew == nullptr || IsPeepStoreType(ind->type) || !IsTownSatelliteSite(town, crew->tile)) continue;
		const uint distance = DistanceSquare(crew->tile, town->xy);
		if (distance >= best_distance) continue;
		best = ind;
		best_distance = distance;
	}
	return best;
}

/**
 * A plane line from the town at a population rank to an airport that many tiles away. With no distance, the far
 * airport serves the nearest industry with a crew in the town's satellite band, else open land just past the edge.
 */
static bool ConPeepsSatLine(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Usage: 'peeps_satline [rank] [distance]'");
		return true;
	}
	const uint rank = argv.size() > 1 ? ParseArg<uint32_t>(argv[1]).value_or(0) : 0;
	const std::vector<const Town *> ranked = TownsByResidents();
	if (rank >= ranked.size()) return true;
	const Town *town = ranked[rank];
	const bool made = !Company::IsValidID(_local_company);
	const CompanyID owner = TestCompany();
	TestLineBuild build(owner, made);
	AutoRestoreBackup cur_company(_current_company, owner);
	Company::Get(owner)->money = 1'000'000'000;
	const uint distance = argv.size() > 2 ? ParseArg<uint32_t>(argv[2]).value_or(0) : 0;
	const int reach = distance > 0 ? static_cast<int>(distance) : std::max<int>(20, IntSqrt(town->cache.num_houses * 2));
	std::vector<TileIndex> far_spots;
	for (int dir = 0; dir < 8; dir++) {
		static const int dxs[] = {1, 1, 0, -1, -1, -1, 0, 1}, dys[] = {0, 1, 1, 1, 0, -1, -1, -1};
		const int x = (int)TileX(town->xy) + dxs[dir] * reach * (dys[dir] != 0 ? 7 : 10) / 10;
		const int y = (int)TileY(town->xy) + dys[dir] * reach * (dxs[dir] != 0 ? 7 : 10) / 10;
		if (x < 8 || y < 8 || x >= (int)Map::SizeX() - 8 || y >= (int)Map::SizeY() - 8) continue;
		const TileIndex spot = TileXY(x, y);
		if (distance == 0 && CalcClosestTownFromTile(spot) != town) continue;
		far_spots.push_back(spot);
	}
	const Industry *workplace = distance == 0 ? SatelliteWorkplace(town) : nullptr;
	const TileIndex workplace_tile = workplace != nullptr ? PeepIndustryCrew(workplace->index)->tile : INVALID_TILE;
	const uint far_reach = workplace != nullptr ? IntSqrt(DistanceSquare(workplace_tile, town->xy)) : static_cast<uint>(reach);
	const uint8_t runway = TestLineRunway(owner, true, far_reach + 2 * 14);
	std::array<StationID, 2> stations = {StationID::Invalid(), StationID::Invalid()};
	if (workplace != nullptr) {
		const auto covers = [workplace](const TileArea &area) { return AirportCovers(area, workplace); };
		stations[1] = build.Airport(BuildTestAirportNear(workplace_tile, 6, runway, false, covers));
	}
	for (const TileIndex spot : far_spots) {
		if (stations[1] != StationID::Invalid()) break;
		stations[1] = build.Airport(BuildTestAirportNear(spot, 5, runway, false));
	}
	if (stations[1] != StationID::Invalid()) stations[0] = build.Airport(BuildTownTestAirport(town, runway));
	if (stations[0] == StationID::Invalid() || stations[1] == StationID::Invalid()) {
		IConsolePrint(CC_ERROR, "satline: no site");
		return true;
	}
	const std::array<TileIndex, 2> tiles = {Station::Get(stations[0])->airport.tile, Station::Get(stations[1])->airport.tile};
	const uint leg_squared = TestLineLegSquared(stations);
	const EngineID plane = TestPlane(owner, true, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "satline: no plane flies {} tiles", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("satline", plane, stations)) return true;
	for (uint i = 0; i < 2; i++) {
		if (build.Plane(plane, stations, Station::Get(stations[0])->airport.GetHangarTile(0))) continue;
		IConsolePrint(CC_ERROR, "satline: plane {} not built", i);
		return true;
	}
	build.Open();
	const bool serves_workplace = workplace != nullptr && workplace->stations_near.contains(Station::Get(stations[1]));
	IConsolePrint(CC_INFO, "satline,{},{},{},{},{},{}", town->index, TileX(tiles[0]), TileY(tiles[0]), TileX(tiles[1]), TileY(tiles[1]),
			serves_workplace ? fmt::format("industry {}", workplace->index) : "open land");
	return true;
}

/** Screenshot centred on a tile. */
static bool ConPeepsShot(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Usage: 'peeps_shot <x> <y> <name>'");
		return true;
	}
	const TileIndex tile = TileXY(ParseArg<uint32_t>(argv[1]).value_or(0), ParseArg<uint32_t>(argv[2]).value_or(0));
	VideoDriver::GetInstance()->QueueOnMainThread([tile] {
		Window *w = GetMainWindow();
		ScrollWindowToTile(tile, w, true);
		UpdateNextViewportPosition(w, 0);
		ApplyNextViewportPosition(w);
	});
	MakeScreenshot(SC_DEFAULTZOOM, argv[3], 1920, 1200);
	return true;
}

/** Drives the coverage view without the GUI, and counts the tiles of each tint. */
static bool ConPeepsCoverage(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Drive the coverage view. Usage: 'peeps_coverage pin' toggles the pin, 'peeps_coverage tool <bus|truck|station> <0|1>' holds or drops a stop tool, "
				"'peeps_coverage count' prints the map's tiles of each tint while the view shows, the tiles in a shown mail square, the outline edges drawn, and the time the pass took with the outlines' neighbour checks, 'peeps_coverage stations' lists the local company's stations.");
		return true;
	}
	if (argv[1] == "pin") {
		ToggleCoverageViewPin();
		return true;
	}
	if (argv[1] == "tool" && argv.size() == 4) {
		const CoverageTool tool = argv[2] == "bus" ? CoverageTool::Bus : argv[2] == "truck" ? CoverageTool::Truck : CoverageTool::Station;
		HoldCoverageTool(tool, argv[3] == "1");
		return true;
	}
	if (argv[1] == "count") {
		std::array<uint, to_underlying(CoverageTint::Reach) + 1> tiles{};
		uint edges = 0;
		uint mail = 0;
		const auto start = std::chrono::steady_clock::now();
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			const CoverageTint tint = GetCoverageViewTint(tile);
			tiles[to_underlying(tint)]++;
			if (IsInCoverageMailSquare(tile)) mail++;
			if (!IsCoverageTintOutlined(tint)) continue;
			for (DiagDirection dir : EnumRange(DiagDirection::End)) {
				const TileIndex neighbour = AddTileIndexDiffCWrap(tile, TileIndexDiffCByDiagDir(dir));
				if (neighbour == INVALID_TILE || !IsCoverageTintShared(tile, tint, neighbour)) edges++;
			}
		}
		const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
		IConsolePrint(CC_INFO, "coverage,served {},unserved {},no goods {},no people {},stop {},zone {},reach {},mail square {},edges {},ms {}", tiles[to_underlying(CoverageTint::Served)],
				tiles[to_underlying(CoverageTint::Unserved)], tiles[to_underlying(CoverageTint::NoGoods)], tiles[to_underlying(CoverageTint::NoPeople)],
				tiles[to_underlying(CoverageTint::Stop)], tiles[to_underlying(CoverageTint::Zone)], tiles[to_underlying(CoverageTint::Reach)], mail, edges, elapsed.count());
		return true;
	}
	if (argv[1] == "stations") {
		for (const Station *st : Station::Iterate()) {
			if (st->owner != _local_company) continue;
			const bool freight = st->facilities.Any({StationFacility::Train, StationFacility::TruckStop, StationFacility::Airport, StationFacility::Dock});
			IConsolePrint(CC_INFO, "coverage,station {},{},{},{}{},{}", st->index, TileX(st->xy), TileY(st->xy), GetWalkZone(st->index) != nullptr ? "zone" : "no zone",
					freight ? " freight" : "", st->GetCachedName());
		}
		return true;
	}
	return false;
}

/** The colour map of a recolour sprite, so a screenshot check can tell a building drawn grey. */
static bool ConPeepsRecolour(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Print the 256 palette entries a recolour sprite maps to, as hex. Usage: 'peeps_recolour <sprite>'.");
		return true;
	}
	const std::optional<uint> sprite = ParseArg<uint>(argv[1]);
	if (!sprite.has_value()) return false;
	const uint8_t *remap = GetNonSprite(*sprite, SpriteType::Recolour);
	std::string line;
	for (uint i = 0; i < 256; i++) line += fmt::format("{:02x}", remap[i]);
	IConsolePrint(CC_INFO, "recolour,{},{}", *sprite, line);
	return true;
}

/** Per town residents, land and what a bus stop on a town road catches, plus the satellite and hamlet rows. */
static bool ConPeepsSprawl(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Per town sprawl numbers. Usage: 'peeps_sprawl'");
		return true;
	}
	struct Row { uint32_t residents = 0, jobs = 0, house_tiles = 0, road_tiles = 0, footprint = 0, max_dist = 0; uint64_t caught = 0; };
	std::map<TownID, Row> rows;
	const uint32_t sx = Map::SizeX(), sy = Map::SizeY();
	std::vector<uint32_t> prefix((sx + 1) * (sy + 1), 0);
	std::vector<uint32_t> residents_at(Map::Size(), 0);
	std::vector<TownID> mark(Map::Size(), TownID::Invalid());
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (IsTileType(t, TileType::House)) {
			const HouseSpec *hs = HouseSpec::Get(GetHouseType(t));
			const Town *town = Town::GetByTile(t);
			Row &r = rows[town->index];
			r.house_tiles++;
			r.max_dist = std::max(r.max_dist, DistanceManhattan(t, town->xy));
			if (hs->building_flags.Any(BUILDING_HAS_1_TILE)) {
				r.residents += HouseResidents(hs);
				r.jobs += HouseJobs(hs);
				residents_at[t.base()] += HouseResidents(hs);
			}
			for (int dy = -3; dy <= 3; dy++) {
				for (int dx = -3; dx <= 3; dx++) {
					const int x = TileX(t) + dx, y = TileY(t) + dy;
					if (x < 0 || y < 0 || x >= (int)sx || y >= (int)sy) continue;
					TownID &m = mark[TileXY(x, y).base()];
					if (m != TownID::Invalid()) continue;
					m = town->index;
					r.footprint++;
				}
			}
		}
	}
	for (uint32_t y = 0; y < sy; y++) {
		for (uint32_t x = 0; x < sx; x++) {
			prefix[(y + 1) * (sx + 1) + x + 1] = residents_at[TileXY(x, y).base()] + prefix[y * (sx + 1) + x + 1] + prefix[(y + 1) * (sx + 1) + x] - prefix[y * (sx + 1) + x];
		}
	}
	auto caught = [&](uint32_t x, uint32_t y) {
		const uint32_t x0 = x >= 3 ? x - 3 : 0, y0 = y >= 3 ? y - 3 : 0, x1 = std::min(sx, x + 4), y1 = std::min(sy, y + 4);
		return prefix[y1 * (sx + 1) + x1] - prefix[y0 * (sx + 1) + x1] - prefix[y1 * (sx + 1) + x0] + prefix[y0 * (sx + 1) + x0];
	};
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsTileType(t, TileType::Road) || !IsNormalRoad(t) || !HasTownOwnedRoad(t)) continue;
		Row &r = rows[GetTownIndex(t)];
		r.road_tiles++;
		r.caught += caught(TileX(t), TileY(t));
	}
	uint32_t land = 0;
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsTileType(t, TileType::Water) && !IsTileType(t, TileType::Void)) land++;
	}
	IConsolePrint(CC_INFO, "map,{},{}", land, Map::Size());
	for (const auto &[id, r] : rows) {
		const Town *town = Town::Get(id);
		IConsolePrint(CC_INFO, "town,{},{},{},{},{},{},{},{},{},{},{},{},{}", id, r.residents, r.jobs, town->cache.num_houses, r.house_tiles, r.road_tiles, r.footprint,
			r.road_tiles > 0 ? r.caught / r.road_tiles : 0, r.max_dist, town->larger_town ? 1 : 0, TileX(town->xy), TileY(town->xy), GetString(STR_TOWN_NAME, town->index));
	}
	struct Ends { uint32_t free = 0, free_housed = 0, stopped = 0, stopped_housed = 0, nubs = 0, free_at_house = 0, free_at_road = 0, free_at_land = 0, free_in_core = 0; };
	std::map<TownID, Ends> ends;
	for (TileIndex t(0); t < Map::Size(); ++t) {
		if (!IsTileType(t, TileType::Road) || !IsNormalRoad(t) || !HasTownOwnedRoad(t)) continue;
		const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
		uint joined = 0;
		DiagDirection back = DiagDirection::Invalid, open = DiagDirection::Invalid;
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			if (!bits.Any(DiagDirToRoadBits(dir))) continue;
			if (RoadMeetsNeighbour(t, dir)) {
				joined++;
				back = dir;
			} else {
				open = dir;
			}
		}
		Ends &e = ends[GetTownIndex(t)];
		if (joined >= 2) {
			if (open != DiagDirection::Invalid) e.nubs++;
			continue;
		}
		if (open == DiagDirection::Invalid) open = ReverseDiagDir(back);
		bool housed = false;
		for (TileIndex close_by : SpiralTileSequence(t, 3)) {
			if (back != DiagDirection::Invalid && close_by == TileAddByDiagDir(t, back)) continue;
			housed |= IsTileType(close_by, TileType::House);
		}
		const bool stopped = StreetStopsAt(TileAddByDiagDir(t, open), open);
		(stopped ? e.stopped : e.free)++;
		if (housed) (stopped ? e.stopped_housed : e.free_housed)++;
		if (!stopped) {
			const TileIndex ahead = TileAddByDiagDir(t, open);
			if (IsTileType(ahead, TileType::House)) e.free_at_house++;
			if (GetAnyRoadBits(ahead, RoadTramType::Road, true).Any()) e.free_at_road++;
			if (IsTileType(ahead, TileType::Clear) || IsTileType(ahead, TileType::Trees)) e.free_at_land++;
			if (TownPlotChance(Town::Get(GetTownIndex(t)), t) == PLOT_CHANCE_MAX) e.free_in_core++;
		}
	}
	for (const auto &[id, e] : ends) {
		IConsolePrint(CC_INFO, "ends,{},{},{},{},{},{},{},{},{},{}", id, e.free, e.free_housed, e.stopped, e.stopped_housed, e.nubs, e.free_at_house, e.free_at_road, e.free_at_land, e.free_in_core);
	}
	for (const Town *town : Town::Iterate()) {
		for (const TownSatellite &satellite : town->satellites) {
			uint close_by = 0;
			for (TileIndex tile : SpiralTileSequence(satellite.xy, 13)) {
				if (IsTileType(tile, TileType::House) && Town::GetByTile(tile) == town) close_by++;
			}
			IConsolePrint(CC_INFO, "sat,{},{},{},{},{},{}", town->index, TileX(satellite.xy), TileY(satellite.xy), satellite.houses, close_by, IntSqrt(DistanceSquare(satellite.xy, town->xy)));
		}
	}
	for (const Town *town : Town::Iterate()) {
		const Town *founder = Town::GetIfValid(town->founder);
		if (founder == nullptr) continue;
		IConsolePrint(CC_INFO, "hamlet,{},{},{},{},{},{},{},{}", town->index, founder->index, TileX(town->xy), TileY(town->xy), town->cache.num_houses, town->cache.population,
			IntSqrt(DistanceSquare(town->xy, founder->xy)), GetString(STR_TOWN_NAME, town->index));
	}
	return true;
}

/** The stations a town's satellite search goes by now: the liked companies' lines first, then every company's, which it searches when those offer no site. */
static bool ConPeepsSatSites(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "List a town's satellites, then the stations its satellite search goes by now and the spot each offers, the liked companies' lines first. "
				"Companies count from 1. Usage: 'peeps_satsites <town>'.");
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argv[1]);
	if (!id.has_value() || !Town::IsValidID(*id)) return false;
	const Town *town = Town::Get(*id);
	const CompanyMask liked = TownLikedLines(town);
	std::string companies;
	for (const CompanyID company : liked.IterateSetBits()) companies += fmt::format("{}{}", companies.empty() ? "" : "+", company.base() + 1);
	IConsolePrint(CC_INFO, "satsites,{},satellites {} of {},liked {}", town->index, town->satellites.size(), TownSatelliteRoom(town), companies.empty() ? "none" : companies);
	for (const TownSatellite &satellite : town->satellites) {
		IConsolePrint(CC_INFO, "satellite,{}x{},houses {},distance {}", TileX(satellite.xy), TileY(satellite.xy), satellite.houses, IntSqrt(DistanceSquare(satellite.xy, town->xy)));
	}
	const auto print_sites = [&](std::string_view walk, CompanyMask lines) {
		for (const auto &[st, centre] : SatelliteStationSites(town, lines)) {
			const uint owner = Company::IsValidID(st->owner) ? st->owner.base() + 1 : 0;
			const std::string site = centre == INVALID_TILE ? "none" : fmt::format("{}x{}", TileX(centre), TileY(centre));
			IConsolePrint(CC_INFO, "satsite,{},{},company {},{}x{},{},rating {}", walk, st->index, owner, TileX(st->xy), TileY(st->xy), site,
					owner > 0 && town->have_ratings.Test(st->owner) ? town->ratings[st->owner] : 0);
		}
	};
	if (liked.Any()) print_sites("liked", liked);
	print_sites("any", {});
	return true;
}

/** Set a town's growth goal for a cargo's effect through the game script command, after what it delivered last month. */
static bool ConPeepsTownGoal(std::span<std::string_view> argv)
{
	if (argv.size() < 4 || argv.size() > 5) {
		IConsolePrint(CC_HELP, "Set a town's growth goal a month for a cargo's town effect. Usage: 'peeps_towngoal <town> <LABEL> <goal> [delivered last month]'.");
		return true;
	}
	Town *town = Town::GetIfValid(ParseArg<uint>(argv[1]).value_or(UINT32_MAX));
	const CargoType cargo = CargoOfLabel(argv[2]);
	const std::optional<uint32_t> goal = ParseArg<uint32_t>(argv[3]);
	const std::optional<uint16_t> delivered = argv.size() == 5 ? ParseArg<uint16_t>(argv[4]) : std::optional<uint16_t>{0};
	if (town == nullptr || !IsValidCargoType(cargo) || !goal.has_value() || !delivered.has_value()) return false;
	const TownAcceptanceEffect effect = CargoSpec::Get(cargo)->town_acceptance_effect;
	if (effect == TownAcceptanceEffect::None) {
		IConsolePrint(CC_ERROR, "towngoal: {} has no town effect", argv[2]);
		return true;
	}
	/* The delivery goes first, since the command updates the town's growth from it. */
	town->received[effect].old_act = *delivered;
	AutoRestoreBackup cur_company(_current_company, OWNER_DEITY);
	const CommandCost result = Command<Commands::TownCargoGoal>::Do({DoCommandFlag::Execute}, town->index, effect, *goal);
	if (result.Failed()) IConsolePrint(CC_ERROR, "towngoal: {} refused", argv[2]);
	return true;
}

/* Company ratings. */

/** Set ratings outright, as a game script would, and drop the stranding debt behind them. It changes state only where it runs, so it suits SYNC_STEPS. */
static bool ConPeepsRating(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Set a company's rating with a town. Companies count from 1. Usage: 'peeps_rating <town | all> <company | all> <rating>'.");
		return true;
	}
	const std::optional<int32_t> rating = ParseInteger<int32_t>(argv[3]);
	if (!rating.has_value()) return false;
	std::vector<CompanyID> companies;
	if (argv[2] == "all") {
		for (const Company *c : Company::Iterate()) companies.push_back(c->index);
	} else {
		const std::optional<uint> number = ParseArg<uint>(argv[2]);
		if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
		companies.push_back(Company::Get(*number - 1)->index);
	}
	const int16_t clamped = static_cast<int16_t>(std::clamp<int32_t>(*rating, RATING_MINIMUM, RATING_MAXIMUM));
	return ForTownArgument(argv[1], [&](Town *town) {
		for (const CompanyID company : companies) {
			town->ratings[company] = clamped;
			town->have_ratings.Set(company);
			ForgetPeepStrandingDebt(town->index, company);
		}
		InvalidateWindowData(WindowClass::TownAuthority, town->index);
	});
}

/** A count of rides such as "3" or "0.4" in 256ths of a ride, rounded, or nothing when it is not one. */
static std::optional<uint64_t> ParseRides(std::string_view arg)
{
	const size_t point = arg.find('.');
	const std::optional<uint64_t> whole = ParseArg<uint64_t>(arg.substr(0, point));
	if (!whole.has_value()) return std::nullopt;
	if (point == std::string_view::npos) return *whole * 256;
	const std::string_view digits = arg.substr(point + 1);
	const std::optional<uint64_t> fraction = ParseArg<uint64_t>(digits);
	if (!fraction.has_value() || digits.empty() || digits.size() > 6) return std::nullopt;
	uint64_t scale = 1;
	for (size_t i = 0; i < digits.size(); i++) scale *= 10;
	return *whole * 256 + (*fraction * 512 + scale) / (2 * scale);
}

/**
 * Set a company's part of a town's needed and wished rides outright. The wants are so large that a month of real rides barely moves the shares, so a
 * test reads the halves of exact shares. Given counts of rides wanted, fractions allowed, replace the large wants, so a test reads the shares of a town
 * that wants few, a trace or none. Every other company keeps its shares. The town's Needs met and Wishes met become every company's parts together,
 * and the needs loop reads them. It suits SYNC_STEPS, as peeps_needs does.
 */
static bool ConPeepsPart(std::span<std::string_view> argv)
{
	/* Wants of each kind no month of real rides moves, in 256ths of a ride. */
	static constexpr uint64_t HUGE_WANT = 1'000'000'000;
	/* Keeps a given count's wants under the huge ones, so rescaling stays under 2^64. */
	static constexpr uint64_t MAX_RIDES = 3'000'000;
	if (argv.size() < 5 || argv.size() > 7) {
		IConsolePrint(CC_HELP, "Set a company's part of a town's needed and wished rides in permille, other companies keeping their shares, against wants too large for real "
				"rides to move, or against the given rides wanted, such as 10 or 0.4, the first count for both kinds unless a second gives the wished rides. "
				"The town's needs and wishes met become the companies' parts together. Companies count from 1. "
				"Usage: 'peeps_part <town> <company> <needs permille> <wishes permille> [rides wanted [wished rides wanted]]'.");
		return true;
	}
	const std::optional<uint> town = ParseArg<uint>(argv[1]);
	const std::optional<uint> number = ParseArg<uint>(argv[2]);
	const std::optional<uint> needs = ParseArg<uint>(argv[3]);
	const std::optional<uint> wishes = ParseArg<uint>(argv[4]);
	const std::optional<uint64_t> needed = argv.size() > 5 ? ParseRides(argv[5]) : std::nullopt;
	const std::optional<uint64_t> wished = argv.size() > 6 ? ParseRides(argv[6]) : needed;
	if (!town.has_value() || !Town::IsValidID(*town) || !number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
	if (!needs.has_value() || *needs > 1000 || !wishes.has_value() || *wishes > 1000) return false;
	const auto too_many = [](std::optional<uint64_t> rides) { return !rides.has_value() || *rides > MAX_RIDES * 256; };
	if (argv.size() > 5 && (too_many(needed) || too_many(wished))) return false;
	const uint64_t needs_target = needed.value_or(HUGE_WANT);
	const uint64_t wishes_target = wished.value_or(HUGE_WANT * PEEP_RIDE_WISHES.size());
	/* A total spread over the wished kinds, the last taking the remainder, so the shares of a few rides come out exact. */
	const auto spread = [](uint64_t total, size_t i) {
		return static_cast<uint32_t>(total / PEEP_RIDE_WISHES.size() + (i + 1 == PEEP_RIDE_WISHES.size() ? total % PEEP_RIDE_WISHES.size() : 0));
	};
	const TownID town_id = Town::Get(*town)->index;
	const uint work = to_underlying(PeepRideKind::Work);
	const uint shop = to_underlying(PeepRideKind::Shop);
	TownMood &mood = _peep_world.moods[town_id];
	const uint goods = to_underlying(PeepRideKind::Goods);
	const uint clinic = to_underlying(PeepRideKind::Clinic);
	const uint meal = to_underlying(PeepRideKind::Meal);
	const uint64_t needs_wanted = static_cast<uint64_t>(mood.wanted[work]) + mood.shop_rides + mood.clinic_rides;
	uint64_t wishes_wanted = mood.goods_meal_rides;
	for (const PeepRideKind kind : PEEP_RIDE_WISHES) wishes_wanted += mood.wanted[to_underlying(kind)];
	/* Both products stay under 2^64: rides at most 3 times the 32-bit limit, times a billion. */
	const auto rescale = [](uint64_t rides, uint64_t wanted, uint64_t target) {
		return wanted == 0 ? 0 : static_cast<uint32_t>(std::min(rides, wanted) * target / wanted);
	};
	auto &parts = _peep_world.company_moods;
	CompanyMood &chosen = parts[{town_id, CompanyID(*number - 1)}];
	for (auto it = parts.lower_bound({town_id, CompanyID::Begin()}); it != parts.end() && it->first.first == town_id; ++it) {
		CompanyMood &part = it->second;
		uint64_t wishes_rides = static_cast<uint64_t>(part.rides[goods]) + part.rides[meal];
		for (const PeepRideKind kind : PEEP_RIDE_WISHES) wishes_rides += part.rides[to_underlying(kind)];
		part.rides[work] = rescale(static_cast<uint64_t>(part.rides[work]) + part.rides[shop] + part.rides[clinic], needs_wanted, needs_target);
		part.rides[shop] = 0;
		part.rides[clinic] = 0;
		part.rides[goods] = 0;
		part.rides[meal] = 0;
		for (size_t i = 0; i < PEEP_RIDE_WISHES.size(); i++) part.rides[to_underlying(PEEP_RIDE_WISHES[i])] = rescale(wishes_rides, wishes_wanted, spread(wishes_target, i));
	}
	/* Rounded, so a few rides wanted still read the permille asked for. */
	const auto permille_of = [](uint64_t target, uint permille) { return (target * permille + 500) / 1000; };
	chosen.rides[work] = static_cast<uint32_t>(permille_of(needs_target, *needs));
	const uint64_t chosen_wishes = permille_of(wishes_target, *wishes);
	for (size_t i = 0; i < PEEP_RIDE_WISHES.size(); i++) chosen.rides[to_underlying(PEEP_RIDE_WISHES[i])] = spread(chosen_wishes, i);
	mood.wanted[work] = static_cast<uint32_t>(needs_target);
	mood.shop_rides = 0;
	mood.goods_meal_rides = 0;
	mood.clinic_rides = 0;
	for (size_t i = 0; i < PEEP_RIDE_WISHES.size(); i++) mood.wanted[to_underlying(PEEP_RIDE_WISHES[i])] = spread(wishes_target, i);
	const auto count_met = [&](uint kind) {
		uint64_t carried = 0;
		for (auto it = parts.lower_bound({town_id, CompanyID::Begin()}); it != parts.end() && it->first.first == town_id; ++it) carried += it->second.rides[kind];
		mood.met[kind] = static_cast<uint32_t>(std::min<uint64_t>(carried, mood.wanted[kind]));
	};
	count_met(work);
	for (const PeepRideKind kind : PEEP_RIDE_WISHES) count_met(to_underlying(kind));
	return true;
}

int GetTargetRating(const Station *st, const CargoSpec *cs, const GoodsEntry *ge);
int GetStatueRating(const Station *st);

/**
 * Three test airports by the three biggest towns and four planes, two on A-B and two on B-C, so passengers from A to C must transfer at B.
 * For testing routing. Headless runs have no player company, so it makes one.
 */
static bool ConCargoDestTestNet(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Build a three airport test network with a transfer in the middle. Usage: 'cargodest_testnet'.");
		return true;
	}
	if (_game_mode != GameMode::Normal) {
		IConsolePrint(CC_ERROR, "Needs a running game.");
		return true;
	}
	const std::vector<const Town *> towns = TownsByResidents();
	if (towns.size() < 3) {
		IConsolePrint(CC_ERROR, "Needs at least three towns.");
		return true;
	}
	const Company *local = Company::GetIfValid(_local_company);
	const Company *company = local != nullptr ? local : DoStartupNewCompany(DSNC_NONE);
	if (company == nullptr) {
		IConsolePrint(CC_ERROR, "No company to build with.");
		return true;
	}
	const CompanyID owner = company->index;
	TestLineBuild build(owner, local == nullptr);
	const ActAs acting(owner);
	Company::Get(owner)->money = 1'000'000'000;
	const std::array<TileIndex, 2> leg_ab = {towns[0]->xy, towns[1]->xy};
	const std::array<TileIndex, 2> leg_bc = {towns[1]->xy, towns[2]->xy};
	const uint8_t runway = TestLineRunway(owner, true, std::max(TestLineLeg(leg_ab, 14), TestLineLeg(leg_bc, 14)));
	std::array<StationID, 3> stations;
	for (uint i = 0; i < 3; i++) {
		stations[i] = build.Airport(BuildTownTestAirport(towns[i], runway));
		if (stations[i] != StationID::Invalid()) continue;
		IConsolePrint(CC_ERROR, "No land for an airport near {}.", towns[i]->GetCachedName());
		return true;
	}
	const std::array<std::array<StationID, 2>, 2> legs = {{{stations[0], stations[1]}, {stations[1], stations[2]}}};
	const uint leg_squared = std::max(TestLineLegSquared(legs[0]), TestLineLegSquared(legs[1]));
	const EngineID plane = TestPlane(owner, true, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "No passenger plane flies {} tiles.", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("cargodest_testnet", plane, stations)) return true;
	for (uint i = 0; i < 4; i++) {
		const std::array<StationID, 2> &leg = legs[i % 2];
		if (build.Plane(plane, leg, Station::Get(leg[0])->airport.GetHangarTile(0))) continue;
		IConsolePrint(CC_ERROR, "Building a plane failed.");
		return true;
	}
	build.Open();
	IConsolePrint(CC_INFO, "Built airports {} - {} - {} with two planes on each leg.", stations[0], stations[1], stations[2]);
	return true;
}

/** A new company's plane line between test airports nearest two tiles, over roads and plain houses if need be, so a second line can sit beside a first one. */
static bool ConPeepsPaxLine(std::span<std::string_view> argv)
{
	if (argv.size() < 5) {
		IConsolePrint(CC_HELP, "Build a new company's plane line between airports near two tiles. Usage: 'peeps_paxline <x> <y> <x> <y> [planes]'.");
		return true;
	}
	std::array<TileIndex, 2> spots;
	for (uint i = 0; i < 2; i++) {
		const std::optional<uint> x = ParseArg<uint>(argv[1 + 2 * i]);
		const std::optional<uint> y = ParseArg<uint>(argv[2 + 2 * i]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		spots[i] = TileXY(*x, *y);
	}
	const uint planes = argv.size() > 5 ? ParseArg<uint32_t>(argv[5]).value_or(2) : 2;
	const Company *company = DoStartupNewCompany(DSNC_NONE);
	if (company == nullptr) {
		IConsolePrint(CC_ERROR, "paxline: no room for a company");
		return true;
	}
	const CompanyID owner = company->index;
	TestLineBuild build(owner, true);
	const ActAs acting(owner);
	Company::Get(owner)->money = 1'000'000'000;
	const uint8_t runway = TestLineRunway(owner, true, TestLineLeg(spots, 16));
	std::array<StationID, 2> stations;
	std::string line;
	for (uint i = 0; i < 2; i++) {
		stations[i] = build.Airport(BuildTestAirportNear(spots[i], 16, runway, true));
		if (stations[i] == StationID::Invalid()) {
			IConsolePrint(CC_ERROR, "paxline: no site near stop {}", i);
			return true;
		}
		const TileIndex tile = Station::Get(stations[i])->airport.tile;
		line += fmt::format(",{},{}x{}", stations[i], TileX(tile), TileY(tile));
	}
	const uint leg_squared = TestLineLegSquared(stations);
	const EngineID plane = TestPlane(owner, true, leg_squared, runway);
	if (plane == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "paxline: no plane flies {} tiles", IntSqrt(leg_squared));
		return true;
	}
	if (!TestPlaneFitsRunways("paxline", plane, stations)) return true;
	for (uint i = 0; i < planes; i++) {
		if (build.Plane(plane, stations, Station::Get(stations[i % 2])->airport.GetHangarTile(0))) continue;
		IConsolePrint(CC_ERROR, "paxline: plane {} not built", i);
		return true;
	}
	build.Open();
	/* Back to the start, which demolition took a varying amount from, so two lines begin alike and a test sets the ratings it means. */
	for (Town *town : Town::Iterate()) {
		if (town->have_ratings.Test(owner)) town->ratings[owner] = RATING_INITIAL;
	}
	IConsolePrint(CC_INFO, "paxline,company {}{}", owner.base() + 1, line);
	return true;
}

/** Clear the orders of every vehicle of a company and send each to a depot to stop, so the links it served go stale. */
static bool ConPeepsParkLine(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Clear the orders of every vehicle of a company and send each to a depot to stop, so its links go stale. Usage: 'peeps_parkline <company>'.");
		return true;
	}
	const std::optional<uint> number = ParseArg<uint>(argv[1]);
	if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
	const CompanyID owner = static_cast<CompanyID>(*number - 1);
	AutoRestoreBackup cur_company(_current_company, owner);
	std::vector<VehicleID> fleet;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->IsPrimaryVehicle() && v->owner == owner && !v->vehstatus.Test(VehState::Crashed)) fleet.push_back(v->index);
	}
	uint sent = 0;
	for (const VehicleID vehicle : fleet) {
		/* A vehicle stopped in a depot keeps refreshing the links its orders name for years. */
		DeleteVehicleOrders(Vehicle::Get(vehicle));
		if (Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, vehicle, DepotCommandFlag::DontCancel, {}).Succeeded()) sent++;
	}
	IConsolePrint(CC_INFO, "parkline,company {},sent {} of {}", *number, sent, fleet.size());
	return true;
}

/** The peeps at the centre of @p town, a festival crowd while its evening runs, and of them the day-trippers from other towns. */
static std::pair<uint32_t, uint32_t> FestivalCrowd(const Town *town)
{
	std::pair<uint32_t, uint32_t> crowd{};
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state != PeepState::Visiting || peep.place != town->xy) continue;
		crowd.first++;
		if (peep.purpose == PeepPurpose::Tour && !_peep_world.stays.contains(index) && PeepHomeTown(peep) != town->index) crowd.second++;
	}
	return crowd;
}

/** A town's next festival, the trips to it and the crowd at its centre, and a festival started there today on request. */
static bool ConPeepsFestival(std::span<std::string_view> argv)
{
	if (argv.size() != 2 && !(argv.size() == 3 && argv[2] == "now")) {
		IConsolePrint(CC_HELP, "Print a town's next festival, its visitors, the trips to it and the crowd at its centre, or with 'now' start one there today, outside network games. "
				"Usage: 'peeps_festival <town> [now]'.");
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argv[1]);
	if (!id.has_value() || !Town::IsValidID(*id)) return false;
	const Town *town = Town::Get(*id);
	if (argv.size() == 3) {
		if (ConHookPeepsNoNetwork(true) != ConsoleHookResult::Allow) return true;
		SetPeepFestivalTest(town->index, PeepToday());
	}
	const std::optional<uint64_t> start = NextPeepFestival(town->index);
	const TownVisitors visitors = PeepTownVisitors(town->index);
	const auto tally = _peep_trip_stats.festival_trips.find(town->index);
	const std::array<uint64_t, 4> days = tally != _peep_trip_stats.festival_trips.end() ? tally->second : std::array<uint64_t, 4>{};
	const uint minute = PeepClockMinute();
	const auto [crowd, day_trippers] = FestivalCrowd(town);
	IConsolePrint(CC_INFO, "festival,town {},residents {},today {},clock {:02}:{:02},start {},evening {},visitors {},staying {},crowd {},day-trippers {},centre {}x{},festival days {} with {} trips,other days {} with {}",
			town->index, town->cache.population, PeepToday(), minute / 60, minute % 60, start.has_value() ? fmt::format("{}", *start) : "none", IsPeepFestivalEvening(town->index),
			visitors.visitors, visitors.staying, crowd, day_trippers, TileX(town->xy), TileY(town->xy), days[1], days[0], days[3], days[2]);
	return true;
}

/** Students riding to class on a map with no town big enough for a university: the class stop's town founds one over its houses, and adults by the home stop study. */
static bool ConPeepsStudents(std::span<std::string_view> argv)
{
	if (argv.size() != 4) {
		IConsolePrint(CC_HELP, "Have a station's town found a finished university over its houses on the nearest site the station's walk zone reaches, then make up to a count of the adults at home "
				"in another station's catchment who neither work nor seek work students, lowest index first. Usage: 'peeps_students <home station> <class station> <count>'.");
		return true;
	}
	const std::optional<uint> home_id = ParseArg<uint>(argv[1]);
	const std::optional<uint> class_id = ParseArg<uint>(argv[2]);
	const std::optional<uint> count = ParseArg<uint>(argv[3]);
	if (!home_id.has_value() || !class_id.has_value() || !count.has_value() || !Station::IsValidID(*home_id) || !Station::IsValidID(*class_id)) return false;
	const Station *home_st = Station::Get(*home_id);
	const Station *class_st = Station::Get(*class_id);
	IndustryType university = IT_INVALID;
	for (const IndustryType type : PeepStoreTypes()) {
		if (PeepStoreKindsOf(type).Test(PeepStoreKind::University)) university = type;
	}
	Town *town = Town::GetIfValid(PlaceTown(class_st->xy));
	if (university == IT_INVALID || town == nullptr) {
		IConsolePrint(CC_ERROR, "students: no university type or no town at station {}", class_st->index);
		return true;
	}
	btree::btree_set<IndustryID> before;
	for (const Industry *ind : Industry::Iterate()) before.insert(ind->index);
	std::vector<const Station *> reaching;
	std::map<std::string, uint> refusals;
	for (const TileIndex tile : SpiralTiles(class_st->xy, 8)) {
		WalkStationsReaching(tile, reaching);
		if (std::ranges::find(reaching, class_st) == reaching.end()) {
			refusals["out of the walk zone"]++;
			continue;
		}
		const CommandCost ret = BuildTownStore(town, university, tile, true, true, DoCommandFlag::Execute);
		if (ret.Succeeded()) break;
		refusals[ErrorText(ret)]++;
	}
	const Industry *founded = nullptr;
	for (const Industry *ind : Industry::Iterate()) {
		if (!before.contains(ind->index)) founded = ind;
	}
	if (founded == nullptr) {
		IConsolePrint(CC_ERROR, "students: no site by station {} takes a university", class_st->index);
		for (const auto &[reason, tiles] : refusals) IConsolePrint(CC_INFO, "students,refused {},{}", tiles, reason);
		return true;
	}
	uint made = 0;
	for (Peep &peep : _peep_world.peeps) {
		if (made == *count) break;
		if (peep.state != PeepState::Home || peep.home == INVALID_TILE || peep.Age() != PeepAge::Adult || peep.work != INVALID_TILE || peep.seeks_work) continue;
		if (!home_st->TileIsInCatchment(peep.home)) continue;
		peep.age = to_underlying(PeepAge::Student);
		peep.night_owl = false;
		made++;
	}
	IConsolePrint(CC_INFO, "students,university {},at {}x{},town {},made {} by station {}", founded->index, TileX(founded->location.tile), TileY(founded->location.tile), town->index, made, home_st->index);
	return true;
}

/** Which stop the outing, family and trip draws of a town's peeps read, so a test sees them count and draw where their stop's network reaches. */
static bool ConPeepsLeisure(std::span<std::string_view> argv)
{
	if (argv.size() != 2) {
		IConsolePrint(CC_HELP, "Count the peeps of a town whose outing, family and trip draws read the stop they count at, a later stop, no stop since none that reaches what they need is planned yet, "
				"or no stop since none reaches it, and guests reading their bed's station, another or none. Usage: 'peeps_leisure <town | all>'.");
		return true;
	}
	std::optional<TownID> only;
	if (argv[1] != "all") {
		const std::optional<uint> id = ParseArg<uint>(argv[1]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		only = Town::Get(*id)->index;
	}
	constexpr std::array<PeepRideKind, 3> kinds = {PeepRideKind::Outing, PeepRideKind::Family, PeepRideKind::Trip};
	std::array<std::array<uint, 4>, kinds.size()> homes{};
	std::array<uint, 3> guests{};
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::Free || peep.home == INVALID_TILE) continue;
		const TownID town = PeepHomeTown(peep);
		if (only.has_value() && town != *only) continue;
		if (const TileIndex bed = GuestBed(index); bed != INVALID_TILE) {
			const std::span<const Station *const> stops = LeisureStops(bed, town);
			const Station *stop = stops.empty() ? nullptr : DrawingStop(stops, stops.front(), peep, PeepRideKind::Outing);
			guests[stop == nullptr ? 2 : stop->xy == bed ? 0 : 1]++;
			continue;
		}
		const std::span<const Station *const> stops = LeisureStops(peep.home, town);
		for (size_t k = 0; k < kinds.size(); k++) {
			if (kinds[k] == PeepRideKind::Family && (peep.family == TownID::Invalid() || !KeepsToClock(peep))) continue;
			const Station *counted = CountingStop(stops, kinds[k], kinds[k] == PeepRideKind::Family ? peep.family : town);
			const Station *drawn = DrawingStop(stops, counted, peep, kinds[k]);
			homes[k][counted == nullptr ? 3 : drawn == nullptr ? 2 : drawn != counted ? 1 : 0]++;
		}
	}
	const auto line = [](const std::array<uint, 4> &counts) { return fmt::format("{} {} {} {}", counts[0], counts[1], counts[2], counts[3]); };
	/* A town's rides met out of those wanted lately, fading as its mood does. */
	std::string rides;
	if (only.has_value()) {
		auto mood = _peep_world.moods.find(*only);
		const TownMood counts = mood != _peep_world.moods.end() ? mood->second : TownMood{};
		for (const PeepRideKind kind : kinds) rides += fmt::format(" {:.0f}/{:.0f}", counts.met[to_underlying(kind)] / 256.0, counts.wanted[to_underlying(kind)] / 256.0);
		rides = ",rides met" + rides;
	}
	IConsolePrint(CC_INFO, "leisure,{},outing {},family {},trip {},guests {} {} {}{}", argv[1], line(homes[0]), line(homes[1]), line(homes[2]), guests[0], guests[1], guests[2], rides);
	return true;
}

/** Where a house stands against a walk zone and a catchment square, and who lives there. */
struct WalkZoneHouse {
	bool in_zone = false;
	bool in_square = false;
	uint residents = 0;
};

/** Print the residents of homes that some peep station's walk zone reaches, against those some catchment square holds, map-wide or in the town argv[2] names. */
static bool PrintWalkZoneResidents(std::span<std::string_view> argv)
{
	std::optional<TownID> town;
	if (argv.size() == 3) {
		const std::optional<uint> id = ParseArg<uint>(argv[2]);
		if (!id.has_value() || !Town::IsValidID(*id)) return false;
		town = TownID(*id);
	}
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return true;
	std::array<uint64_t, 4> residents{}; ///< All, zone, square, both.
	std::array<uint64_t, 4> homes{};
	std::vector<const Station *> reaching;
	for (const auto &[tile, building] : _peep_world.buildings) {
		if (!IsTileType(tile, TileType::House) || building.residents == 0) continue;
		if (town.has_value() && GetTownIndex(tile) != *town) continue;
		WalkStationsReaching(tile, reaching);
		const bool in_zone = std::ranges::any_of(reaching, [&](const Station *st) { return IsPeepStation(st, cargo, true); });
		bool in_square = false;
		for (const Station *st : Town::GetByTile(tile)->stations_near) {
			if (IsPeepStation(st, cargo, true) && st->TileIsInCatchment(tile)) in_square = true;
		}
		const std::array<bool, 4> in = {true, in_zone, in_square, in_zone && in_square};
		for (size_t i = 0; i < in.size(); i++) {
			if (!in[i]) continue;
			residents[i] += building.residents;
			homes[i]++;
		}
	}
	IConsolePrint(CC_INFO, "walkresidents,{},residents {} zone {} square {} both {},homes {} zone {} square {} both {}",
			town.has_value() ? fmt::format("town {} {}", *town, GetString(STR_TOWN_NAME, *town)) : "map", residents[0], residents[1], residents[2], residents[3], homes[0], homes[1], homes[2], homes[3]);
	if (town.has_value()) return true;
	/* The five biggest towns too, by residents, so a run's log names them. */
	std::vector<const Town *> towns(Town::Iterate().begin(), Town::Iterate().end());
	std::ranges::sort(towns, [](const Town *a, const Town *b) { return std::pair{a->cache.population, b->index} > std::pair{b->cache.population, a->index}; });
	for (size_t i = 0; i < std::min<size_t>(towns.size(), 5); i++) {
		std::array<std::string_view, 3> town_argv = {argv[0], argv[1], ""};
		const std::string id = fmt::format("{}", towns[i]->index);
		town_argv[2] = id;
		PrintWalkZoneResidents(town_argv);
	}
	return true;
}

/** Prints the zone the build preview floods for a part of a kind on a selection, and the flood's time, for 'peeps_walkzone preview'. */
static bool PrintWalkZonePreview(std::span<std::string_view> argv)
{
	if (argv.size() != 5 && argv.size() != 7) return false;
	static const std::array<std::pair<std::string_view, StationType>, 5> kinds = {{
		{"bus", StationType::Bus}, {"truck", StationType::Truck}, {"rail", StationType::Rail}, {"dock", StationType::Dock}, {"airport", StationType::Airport}}};
	const auto kind = std::ranges::find(kinds, argv[2], &std::pair<std::string_view, StationType>::first);
	const std::optional<uint> x = ParseArg<uint>(argv[3]);
	const std::optional<uint> y = ParseArg<uint>(argv[4]);
	const std::optional<uint> w = argv.size() == 7 ? ParseArg<uint>(argv[5]) : std::optional<uint>(1);
	const std::optional<uint> h = argv.size() == 7 ? ParseArg<uint>(argv[6]) : std::optional<uint>(1);
	if (kind == kinds.end() || !x.has_value() || !y.has_value() || !w.has_value() || !h.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY() || *w == 0 || *h == 0) return false;
	TileArea selection(TileXY(*x, *y), *w, *h);
	selection.ClampToMap();
	std::vector<double> times;
	WalkZone zone;
	for (int run = 0; run < 101; run++) {
		const auto started = std::chrono::steady_clock::now();
		zone = FloodWalkZonePreview(selection, kind->second);
		times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count());
	}
	const double first = times.front();
	std::ranges::sort(times);
	uint tiles = 0;
	for (TileIndex tile : zone.area) tiles += zone.Contains(tile) ? 1 : 0;
	IConsolePrint(CC_INFO, "walkpreview,{},{},{},{},{},tiles {},first us {:.1f},median us {:.1f}", argv[2], *x, *y, selection.w, selection.h, tiles, first, times[times.size() / 2]);
	return true;
}

/** Prints, for 'peeps_walkzone walk', how a peep walks between a station and a place: by its zone or in a straight line, and the lit tiles it presses each way. */
static bool PrintZoneWalk(std::span<std::string_view> argv)
{
	if (argv.size() != 5) return false;
	const std::optional<uint> station = ParseArg<uint>(argv[2]);
	const std::optional<uint> x = ParseArg<uint>(argv[3]);
	const std::optional<uint> y = ParseArg<uint>(argv[4]);
	if (!station.has_value() || !Station::IsValidID(*station) || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	const Station *st = Station::Get(*station);
	const TileIndex place = TileXY(*x, *y);
	const std::string walk_tile = DescribeWalkTile(place);
	const std::string_view kind = std::string_view(walk_tile).substr(0, walk_tile.find(' '));
	const uint line_tiles = DistanceManhattan(st->xy, place);
	const std::string line = fmt::format("line tiles {} ticks {} walks {}", line_tiles, std::min(line_tiles * PEEP_WALK_TICKS_PER_TILE, PEEP_TICKS_PER_DAY), line_tiles <= PEEP_WALK_TILES ? "yes" : "no");
	const WalkZone *zone = GetWalkZone(st->index);
	const TileIndex nearest = zone != nullptr ? WalkZoneNearestTile(*zone, place) : INVALID_TILE;
	if (nearest == INVALID_TILE) {
		IConsolePrint(CC_INFO, "walkwalk,{},{},{},{},zone none,{}", *station, *x, *y, kind, line);
		return true;
	}
	const uint halves = zone->HalvesTo(nearest);
	std::array<std::string, 2> presses;
	std::vector<std::pair<TileIndex, uint>> crossings;
	for (bool to_stop : {true, false}) {
		ZoneWalkLitCrossings(*zone, nearest, to_stop, crossings);
		std::string &out = presses[to_stop ? 0 : 1];
		for (const auto &[tile, walked] : crossings) out += fmt::format(" {}:{}@{}", TileX(tile), TileY(tile), walked * PEEP_WALK_TICKS_PER_TILE / 2);
	}
	IConsolePrint(CC_INFO, "walkwalk,{},{},{},{},zone at {} {} halves {} ticks {} walks yes,{},presses to{},presses from{}", *station, *x, *y, kind, TileX(nearest), TileY(nearest), halves,
			std::min(halves * PEEP_WALK_TICKS_PER_TILE / 2, PEEP_TICKS_PER_DAY), line, presses[0], presses[1]);
	return true;
}

/** Prints, for 'peeps_walkzone stale', every station whose saved zone differs from a fresh flood, with how. A save from an older flood rule shows what the rule changed. */
static bool PrintStaleWalkZones()
{
	uint stations = 0;
	uint differ = 0;
	uint single_reach = 0;
	uint members_differ = 0;
	for (const Station *st : Station::Iterate()) {
		const WalkZone fresh = FloodWalkZone(st);
		const WalkZone *saved = GetWalkZone(st->index);
		if (saved == nullptr && fresh.halves.empty()) continue;
		stations++;
		if (saved != nullptr && *saved == fresh) continue;
		differ++;
		btree::btree_set<uint> reaches;
		if (!st->rect.IsEmpty()) {
			for (TileIndex tile : TileArea(TileXY(st->rect.left, st->rect.top), TileXY(st->rect.right, st->rect.bottom))) {
				if (!IsTileType(tile, TileType::Station) || GetStationIndex(tile) != st->index) continue;
				const uint reach = StationTypeReachTiles(GetStationType(tile));
				if (reach != 0) reaches.insert(reach);
			}
		}
		if (reaches.size() <= 1) single_reach++;
		bool members_same = saved != nullptr && saved->area == fresh.area;
		uint changed = 0;
		int longest_cut = 0;
		if (members_same) {
			for (TileIndex tile : fresh.area) {
				const uint8_t was = saved->HalvesTo(tile);
				const uint8_t now = fresh.HalvesTo(tile);
				if ((was == WALK_UNREACHED) != (now == WALK_UNREACHED)) members_same = false;
				if (was == now || was == WALK_UNREACHED || now == WALK_UNREACHED) continue;
				changed++;
				longest_cut = std::max(longest_cut, static_cast<int>(was) - static_cast<int>(now));
			}
		}
		if (!members_same) members_differ++;
		IConsolePrint(CC_INFO, "walkstale,{},reaches {},members {},halves changed {},longest cut {}", st->index, reaches.size(), members_same ? "same" : "differ", changed, longest_cut);
	}
	IConsolePrint(CC_INFO, "walkstale,stations {},differ {},single reach {},members differ {}", stations, differ, single_reach, members_differ);
	return true;
}

/** Prints how every worker's kept commute compares with a walk to work searched fresh, for 'peeps_walkpairs kept'. */
static void PrintKeptCommutes()
{
	uint64_t workers = 0;
	uint64_t unset = 0;
	uint64_t walks = 0;
	uint64_t rides = 0;
	std::array<uint64_t, 3> differ{}; ///< Kept walks that ride now, kept rides that walk now, walks of another length.
	std::vector<std::string> examples;
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::Free || peep.home == INVALID_TILE || peep.work == INVALID_TILE) continue;
		workers++;
		if (peep.commute == PEEP_COMMUTE_UNSET) {
			unset++;
			continue;
		}
		const std::optional<uint> fresh = peep.work == peep.home ? std::optional<uint>{0} : FreshPlaceWalkHalves(peep.home, peep.work, PEEP_WALK_TILES);
		const std::optional<uint> kept = peep.commute == PEEP_COMMUTE_RIDE ? std::nullopt : std::optional<uint>{peep.commute};
		(kept.has_value() ? walks : rides)++;
		if (fresh == kept) continue;
		differ[kept.has_value() ? (fresh.has_value() ? 2 : 0) : 1]++;
		if (examples.size() >= 8) continue;
		const auto text = [](std::optional<uint> walk) { return walk.has_value() ? fmt::format("{}", *walk) : std::string("ride"); };
		examples.push_back(fmt::format("walkkept,differs,peep,{},home,{},{},work,{},{},kept,{},fresh,{}", index, TileX(peep.home), TileY(peep.home), TileX(peep.work), TileY(peep.work),
				text(kept), text(fresh)));
	}
	IConsolePrint(CC_INFO, "walkkept,workers,{},unset,{},walks,{},rides,{},walk now rides,{},ride now walks,{},other length,{}", workers, unset, walks, rides, differ[0], differ[1], differ[2]);
	for (const std::string &line : examples) IConsolePrint(CC_INFO, "{}", line);
}

/** Check and count the walks with no stop over the walk graph and their pair cache, for 'peeps_walkpairs'. */
static bool ConPeepsWalkPairs(std::span<std::string_view> argv)
{
	if (argv.size() == 2 && argv[1] == "reset") {
		ResetWalkPairStats();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "kept") {
		PrintKeptCommutes();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "sided") {
		PrintWalkSidedCheck();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "backs") {
		PrintWalkBackHouses();
		return true;
	}
	if (argv.size() == 3 && argv[1] == "verify" && (argv[2] == "on" || argv[2] == "off")) {
		SetWalkPairVerify(argv[2] == "on");
		return true;
	}
	if ((argv.size() == 2 || argv.size() == 3) && argv[1] == "census") {
		std::optional<TownID> town;
		if (argv.size() == 3) {
			const std::optional<uint> id = ParseArg<uint>(argv[2]);
			if (!id.has_value() || !Town::IsValidID(*id)) return false;
			town = Town::Get(*id)->index;
		}
		PrintWalkCensus(town);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "passages") {
		const auto started = std::chrono::steady_clock::now();
		const uint laid = LayTownPassagesAtStart();
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
		IConsolePrint(CC_INFO, "walkpassages,laid,{},ms,{:.0f}", laid, ms);
		return true;
	}
	if ((argv.size() == 6 || argv.size() == 7) && argv[1] == "walk") {
		std::array<uint, 5> args{0, 0, 0, 0, SHOP_WALK_TILES};
		for (size_t i = 2; i < argv.size(); i++) {
			const std::optional<uint> arg = ParseArg<uint>(argv[i]);
			if (!arg.has_value()) return false;
			args[i - 2] = *arg;
		}
		if (args[0] >= Map::SizeX() || args[2] >= Map::SizeX() || args[1] >= Map::SizeY() || args[3] >= Map::SizeY() || args[4] > SHOP_WALK_TILES) return false;
		PrintWalkPair(TileXY(args[0], args[1]), TileXY(args[2], args[3]), args[4]);
		return true;
	}
	if (argv.size() != 1) {
		IConsolePrint(CC_HELP, "Walks with no stop follow the stop zones' walk graph within 10 tiles to work and 20 to the shops, answered from a cache by pair of places. "
				"'peeps_walkpairs' prints since the last reset: lookups and walks, lookups and searches a tick by site, the cache's hits, misses, wider and stale entries, "
				"searches and entries, the marks that reached signed blocks and the tiles they changed, and verify mismatches, then the plots town growth asked the footpath rule about, "
				"the walks round it flooded, the footpath plots it laid and its time. "
				"'peeps_walkpairs verify on|off' checks every cache hit against a fresh search. 'peeps_walkpairs reset' zeroes the counters. "
				"'peeps_walkpairs walk <x> <y> <x> <y> [tiles]' prints one pair's half tiles fresh and cached, within 20 tiles unless given, and maps them. "
				"'peeps_walkpairs census [town]', map-wide also for the 5 biggest towns, searches fresh every home's walks to each workplace near enough for the walk to work, "
				"industries and town workplaces (where outings near home go) apart, and to its groceries near enough for the shopping walk, and prints per kind the walks, "
				"those refused with their share and residents, the pairs searched and refused, and the refused by how far past the limit their shortest walk goes "
				"(up to 2 tiles, 5, double the limit, beyond); a home's grocery walk is refused when no grocery walks. A town's census maps its first refused walks to work and lists its footpaths with the axis each crosses along. "
				"'peeps_walkpairs kept' compares every worker's kept walk or ride to work with a fresh search. 'peeps_walkpairs sided' compares, for every building in the zone of a station "
				"whose parts all board passengers at one reach, the zone's half tiles with a fresh walk graph search from the station, and prints the places checked, those that differ "
				"with examples (station, x, y, both answers) and the stations skipped. 'peeps_walkpairs backs' counts the map's houses and their residents facing a street, back houses "
				"with open land leading to one within 3 tiles, and back houses with no way in, with examples of the last, then the backyards on the map, those still building, with examples and the "
				"backyard types the sets have. "
				"'peeps_walkpairs passages' runs a new game's footpath pass on the map as it stands, clearing the houses it picks with whoever lives there, and prints the footpath plots "
				"it laid and its time. "
				"Usage: 'peeps_walkpairs [reset]', 'peeps_walkpairs verify on|off', 'peeps_walkpairs walk <x> <y> <x> <y> [tiles]', 'peeps_walkpairs census [town]', "
				"'peeps_walkpairs kept', 'peeps_walkpairs sided', 'peeps_walkpairs backs', 'peeps_walkpairs passages'.");
		return true;
	}
	PrintWalkPairStats();
	return true;
}

/** Show a station's walk zone on the map against its catchment square, and print the tiles, houses and residents each holds. */
static bool ConPeepsWalkZone(std::span<std::string_view> argv)
{
	if (argv.size() == 2 && argv[1] == "off") {
		HideWalkZone();
		return true;
	}
	if (argv.size() < 2 || (argv.size() > 3 && argv[1] != "at" && argv[1] != "preview" && argv[1] != "walk")) {
		IConsolePrint(CC_HELP, "Show a station's walk zone on the map, this client alone: station tiles light blue, zone tiles in the catchment square blue, "
				"zone tiles past it white, square tiles out of the zone red. Prints the station's middle tile and kinds (T train, B bus, L truck, A airport, D dock), then tiles, houses and their residents in the zone, the square and both. "
				"Without a reach it shows the saved zone peeps use, each part at its own reach (10 tiles from a train station or airport, 6 from a bus or tram stop or dock), and says whether a fresh flood matches. "
				"A reach floods every part that far. 'peeps_walkzone residents [town]' prints the residents of homes some peep station's zone reaches, against those some catchment square holds, "
				"map-wide or in one town. 'peeps_walkzone at <station> <x> <y>' prints the half tiles walked to a tile in the saved zone, or none, and how the walk graph reads the tile. "
				"'peeps_walkzone preview <bus|truck|rail|dock|airport> <x> <y> [w h]' floods the zone the build preview shows for a part on that selection, 101 times, and prints its tiles and the first and median flood in microseconds. "
				"'peeps_walkzone walk <station> <x> <y>' prints how a peep walks between the station and the place on that tile: how the walk graph reads the tile, in its zone the place's nearest tile, the half tiles and ticks walked, "
				"and the lit tiles pressed on the way to the stop and from it, each as x:y@ticks, or zone none when the zone misses the place, then the straight walk from the station sign either way. "
				"'peeps_walkzone stale' prints each station whose saved zone differs from a fresh flood: its part reaches, whether the same tiles are in it, the tiles whose half tiles changed and the most any fell, then a total. "
				"Usage: 'peeps_walkzone <station> [reach in tiles]', 'peeps_walkzone residents [town]', 'peeps_walkzone at <station> <x> <y>', 'peeps_walkzone preview <kind> <x> <y> [w h]', "
				"'peeps_walkzone walk <station> <x> <y>', 'peeps_walkzone stale', 'peeps_walkzone off'.");
		return true;
	}
	if (argv[1] == "residents") return PrintWalkZoneResidents(argv);
	if (argv[1] == "preview") return PrintWalkZonePreview(argv);
	if (argv[1] == "walk") return PrintZoneWalk(argv);
	if (argv[1] == "stale") return PrintStaleWalkZones();
	if (argv[1] == "at") {
		if (argv.size() != 5) return false;
		const std::optional<uint> station = ParseArg<uint>(argv[2]);
		const std::optional<uint> x = ParseArg<uint>(argv[3]);
		const std::optional<uint> y = ParseArg<uint>(argv[4]);
		if (!station.has_value() || !Station::IsValidID(*station) || !x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const WalkZone *zone = GetWalkZone(StationID(*station));
		const uint8_t halves = zone == nullptr ? WALK_UNREACHED : zone->HalvesTo(TileXY(*x, *y));
		IConsolePrint(CC_INFO, "walkat,{},{},{},{},{}", *station, *x, *y, halves == WALK_UNREACHED ? std::string("none") : fmt::format("{}", halves), DescribeWalkTile(TileXY(*x, *y)));
		return true;
	}
	const std::optional<uint> id = ParseArg<uint>(argv[1]);
	if (!id.has_value() || !Station::IsValidID(*id)) return false;
	const Station *st = Station::Get(*id);
	const std::optional<uint> reach = argv.size() == 3 ? ParseArg<uint>(argv[2]) : std::optional<uint>(WalkReachTiles(st));
	if (!reach.has_value() || *reach > WALK_MAX_REACH_TILES) return false;
	WalkZone zone = FloodWalkZone(st, argv.size() == 3 ? *reach : 0);
	std::string saved;
	if (argv.size() == 2) {
		const WalkZone *kept = GetWalkZone(st->index);
		saved = kept == nullptr ? (zone.halves.empty() ? ",no zone" : ",saved none, fresh differs") : (*kept == zone ? ",saved matches fresh" : ",saved differs from fresh");
		if (kept != nullptr) zone = *kept;
	}

	std::array<uint, 3> tiles{}; ///< Zone, square, both.
	btree::btree_map<TileIndex, WalkZoneHouse> houses;
	auto note_house = [&](TileIndex tile, bool in_zone, bool in_square) {
		if (!IsTileType(tile, TileType::House)) return;
		HouseID house_type = GetHouseType(tile);
		const TileIndex north = tile + GetHouseNorthPart(house_type);
		WalkZoneHouse &house = houses[north];
		house.in_zone |= in_zone;
		house.in_square |= in_square;
		auto building = _peep_world.buildings.find(north);
		house.residents = building != _peep_world.buildings.end() ? building->second.residents : 0;
	};
	for (TileIndex tile : zone.area) {
		if (!zone.Contains(tile)) continue;
		const bool in_square = st->TileIsInCatchment(tile);
		tiles[0]++;
		if (in_square) tiles[2]++;
		note_house(tile, true, in_square);
	}
	if (st->catchment_tiles.tile != INVALID_TILE) {
		BitmapTileIterator it(st->catchment_tiles);
		for (TileIndex tile = it; tile != INVALID_TILE; tile = ++it) {
			tiles[1]++;
			note_house(tile, zone.Contains(tile), true);
		}
	}
	std::array<uint, 3> house_counts{};
	std::array<uint, 3> resident_counts{};
	for (const auto &[north, house] : houses) {
		const std::array<bool, 3> in = {house.in_zone, house.in_square, house.in_zone && house.in_square};
		for (size_t i = 0; i < in.size(); i++) {
			if (!in[i]) continue;
			house_counts[i]++;
			resident_counts[i] += house.residents;
		}
	}
	std::string kinds;
	for (const auto &[facility, letter] : {std::pair{StationFacility::Train, 'T'}, {StationFacility::BusStop, 'B'}, {StationFacility::TruckStop, 'L'},
			{StationFacility::Airport, 'A'}, {StationFacility::Dock, 'D'}}) {
		if (st->facilities.Test(facility)) kinds += letter;
	}
	IConsolePrint(CC_INFO, "walkzone,{},{},at {},{},{},reach {},tiles zone {} square {} both {},houses zone {} square {} both {},residents zone {} square {} both {}{}",
			st->index, GetString(STR_STATION_NAME, st->index), (st->rect.left + st->rect.right) / 2, (st->rect.top + st->rect.bottom) / 2, kinds, *reach, tiles[0], tiles[1], tiles[2],
			house_counts[0], house_counts[1], house_counts[2], resident_counts[0], resident_counts[1], resident_counts[2], saved);
	ShowWalkZone(st, std::move(zone));
	return true;
}

/** The vehicle with the most passengers aboard, for a test of its People list. */
static const Vehicle *FullestVehicle()
{
	const Vehicle *fullest = nullptr;
	uint most = 0;
	for (const Vehicle *v : Vehicle::IterateFrontOnly()) {
		uint aboard = 0;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_type == PeepCargo()) aboard += u->cargo.StoredCount();
		}
		if (aboard > most) {
			most = aboard;
			fullest = v;
		}
	}
	return fullest;
}

static bool ConPeepsList(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "The People list. Usage: 'peeps_list' for what the open list shows and where on screen, 'peeps_list map', 'peeps_list town <id>', 'peeps_list vehicle <id>' or 'peeps_list vehicle fullest', 'peeps_list station <id>' and 'peeps_list tile <x> <y>' to open it on that place.");
		return true;
	}
	if (argv.size() == 1) {
		PrintPeepListInfo();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "map") {
		ShowPeepListWindow({});
		return true;
	}
	if (argv.size() == 3 && argv[1] == "vehicle" && argv[2] == "fullest") {
		if (const Vehicle *v = FullestVehicle(); v != nullptr) ShowPeepListWindow(v->index);
		return true;
	}
	if (argv.size() == 4 && argv[1] == "tile") {
		const std::optional<uint> x = ParseArg<uint>(argv[2]);
		const std::optional<uint> y = ParseArg<uint>(argv[3]);
		if (!x || !y || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
		const std::optional<PeepListPlace> building = PeepBuildingPlace(TileXY(*x, *y));
		if (building.has_value()) {
			ShowPeepListWindow(*building);
		} else {
			IConsolePrint(CC_WARNING, "No building there.");
		}
		return true;
	}
	if (argv.size() != 3) return false;
	const std::optional<uint> id = ParseArg<uint>(argv[2]);
	if (!id.has_value()) return false;
	if (argv[1] == "town") ShowPeepListWindow(static_cast<TownID>(*id));
	if (argv[1] == "vehicle") ShowPeepListWindow(static_cast<VehicleID>(*id));
	if (argv[1] == "station") ShowPeepListWindow(static_cast<StationID>(*id));
	return true;
}

/** The walkers drawn on this client: their counts and timings, a reset of those, or a bench timing whole-screen redraws with and without them. */
static bool ConPeepsWalkers(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Walkers drawn on this client. Usage: 'peeps_walkers' for counts and timings, 'peeps_walkers reset', 'peeps_walkers bench <redraws>' to time that many whole-screen redraws with and without walkers once the console closes, 'peeps_walkers towns <n>' for the biggest towns and the peep clock, 'peeps_walkers list <n>' for figures in the main view at screen points, 'peeps_walkers count <town>' for its peeps walking and waiting at bus stops, 'peeps_walkers stops <n>' for the bus stops with the most peeps waiting, 'peeps_walkers kerbs' for the side of the road they wait on by the stop they ride to next, 'peeps_walkers open <peep>' for its window, 'peeps_walkers window' for the open peep windows, 'peeps_walkers follow' to press the first one's follow button, 'peeps_walkers duties' for how the roster workers at home get to their planned duty, with the first 5 peeps of each way, 'peeps_walkers stage <x1> <y1> <x2> <y2> <n>' for n figures spread along the walk between the places on those tiles, whatever their peeps do, at most gui.max_walkers.");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "reset") {
		ResetWalkerStats();
		return true;
	}
	if (argv.size() == 7 && argv[1] == "stage") {
		const std::optional<uint> x1 = ParseArg<uint>(argv[2]);
		const std::optional<uint> y1 = ParseArg<uint>(argv[3]);
		const std::optional<uint> x2 = ParseArg<uint>(argv[4]);
		const std::optional<uint> y2 = ParseArg<uint>(argv[5]);
		const std::optional<uint> count = ParseArg<uint>(argv[6]);
		if (!x1 || !y1 || !x2 || !y2 || !count || std::max(*x1, *x2) >= Map::SizeX() || std::max(*y1, *y2) >= Map::SizeY()) return false;
		const std::optional<uint> halves = StageWalkers(TileXY(*x1, *y1), TileXY(*x2, *y2), *count);
		if (!halves.has_value()) {
			IConsolePrint(CC_ERROR, "walkerstage,off: no walkers drawn here");
			return true;
		}
		IConsolePrint(CC_INFO, "walkerstage,{},{},{},{},{},{}", *x1, *y1, *x2, *y2, *count, *halves);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "duties") {
		static constexpr std::array WAYS{"none", "walk", "ride", "car", "driven", "no ride in", "no ride home"};
		std::array<std::vector<uint32_t>, WAYS.size()> peeps;
		for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
			if (_peep_world.peeps[index].state == PeepState::Home) peeps[to_underlying(PeekPeepDutyWay(index))].push_back(index);
		}
		for (size_t way = 1; way < WAYS.size(); way++) {
			std::string first;
			for (const uint32_t index : peeps[way] | std::views::take(5)) first += fmt::format(" {}", index);
			IConsolePrint(CC_INFO, "walkerduty,{},{},{}", WAYS[way], peeps[way].size(), first);
		}
		return true;
	}
	if (argv.size() == 3 && argv[1] == "towns") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		if (!count.has_value()) return false;
		const std::vector<const Town *> towns = TownsByResidents();
		const std::string clock = fmt::format("{:02}:{:02}", PeepClockMinute() / 60, PeepClockMinute() % 60);
		for (size_t i = 0; i < std::min<size_t>(*count, towns.size()); i++) {
			IConsolePrint(CC_INFO, "walkertown,{},{},{},{},{},{}", towns[i]->index, TileX(towns[i]->xy), TileY(towns[i]->xy), towns[i]->cache.population, _scaled_tick_counter, clock);
		}
		return true;
	}
	if (argv.size() == 3 && argv[1] == "bench") {
		const std::optional<uint> redraws = ParseArg<uint>(argv[2]);
		if (!redraws.has_value() || *redraws == 0) return false;
		BenchWalkers(*redraws);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "list") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		if (!count.has_value()) return false;
		PrintVisibleWalkers(*count);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "count") {
		const std::optional<uint> town = ParseArg<uint>(argv[2]);
		if (!town.has_value() || !Town::IsValidID(*town)) return false;
		const TownID id{static_cast<TownID::BaseType>(*town)};
		uint walking = 0;
		for (const Peep &peep : _peep_world.peeps) {
			if ((peep.state == PeepState::Walking || peep.state == PeepState::ToStation) && PeepHomeTown(peep) == id) walking++;
		}
		std::vector<PeepWaiting> waiting;
		uint waiting_total = 0;
		for (const Station *st : Station::Iterate()) {
			if (st->town == nullptr || st->town->index != id || st->bus_stops == nullptr) continue;
			PeepsWaitingAt(st, waiting);
			waiting_total += static_cast<uint>(waiting.size());
			const GoodsEntryData *data = st->goods[PeepCargo()].data.get();
			uint peep_units = 0;
			if (data != nullptr) {
				for (StationCargoList::ConstIterator it = data->cargo.Packets()->begin(); it != data->cargo.Packets()->end(); ++it) {
					if ((*it)->GetPeepTrip().IsValid()) peep_units += (*it)->Count();
				}
			}
			if (peep_units > 0 || !waiting.empty()) IConsolePrint(CC_INFO, "walkerstop,{},{},{}", st->index, peep_units, waiting.size());
		}
		IConsolePrint(CC_INFO, "walkercount,{},{},{},{}", *town, fmt::format("{:02}:{:02}", PeepClockMinute() / 60, PeepClockMinute() % 60), walking, waiting_total);
		return true;
	}
	if (argv.size() == 3 && argv[1] == "stops") {
		const std::optional<uint> count = ParseArg<uint>(argv[2]);
		if (!count.has_value()) return false;
		std::vector<std::pair<uint, const Station *>> busiest;
		std::vector<PeepWaiting> waiting;
		for (const Station *st : Station::Iterate()) {
			if (st->bus_stops == nullptr) continue;
			PeepsWaitingAt(st, waiting);
			if (!waiting.empty()) busiest.emplace_back(static_cast<uint>(waiting.size()), st);
		}
		std::ranges::sort(busiest, [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second->index < b.second->index; });
		if (busiest.size() > *count) busiest.resize(*count);
		for (const auto &[peeps, st] : busiest) {
			IConsolePrint(CC_INFO, "walkerstop,{},{},{},{}", st->index, TileX(st->xy), TileY(st->xy), peeps);
		}
		return true;
	}
	if (argv.size() == 3 && argv[1] == "open") {
		const std::optional<uint32_t> peep = ParseArg<uint32_t>(argv[2]);
		if (!peep.has_value() || *peep >= _peep_world.peeps.size() || _peep_world.peeps[*peep].state == PeepState::Free) return false;
		ShowPeepWindow(*peep);
		return true;
	}
	if (argv.size() == 2 && argv[1] == "kerbs") {
		PrintCrowdKerbs();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "window") {
		PrintPeepWindowInfo();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "follow") {
		return ClickPeepWindowFollow();
	}
	if (argv.size() != 1) return false;
	PrintWalkerStats();
	return true;
}

/** A wagon @p company can buy for @p railtype that carries @p cargo. */
static EngineID TestWagonFor(CompanyID company, RailType railtype, CargoType cargo)
{
	for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
		const RailVehicleInfo &info = e->VehInfo<RailVehicleInfo>();
		if (info.railveh_type != RailVehicleType::Wagon || !IsCompatibleRail(info.railtypes, railtype)) continue;
		if (cargo != e->GetDefaultCargoType() && !e->info.refit_mask.Test(cargo)) continue;
		if (IsEngineBuildable(e->index, VehicleType::Train, company)) return e->index;
	}
	return EngineID::Invalid();
}

static constexpr uint TRAIN_LINE_PLATFORM = 4;
static constexpr uint TRAIN_LINE_WAGONS = 2;
static constexpr uint TRAIN_LINE_SITES = 8;

/**
 * Lays a straight freight train line for a company, from a depot and a loading station to a station that reaches an industry.
 * The land is levelled, so only a few sites are tried. 'peeps_supply station <id>' fills the loading station.
 */
static bool ConPeepsTrainLine(std::span<std::string_view> argv)
{
	if (argv.size() != 5 && argv.size() != 6) {
		IConsolePrint(CC_HELP, "Lay a straight freight train line of a length in tiles whose far station reaches an industry, with a train on it that carries the cargo. "
				"A last station joins the far platform to it. Usage: 'peeps_trainline <company> <LABEL> <industry> <length> [station]'.");
		return true;
	}
	const std::optional<uint> number = ParseArg<uint>(argv[1]);
	const CargoType cargo = CargoOfLabel(argv[2]);
	const Industry *taker = Industry::GetIfValid(ParseArg<uint16_t>(argv[3]).value_or(UINT16_MAX));
	const uint length = ParseArg<uint32_t>(argv[4]).value_or(0);
	const StationID join = argv.size() == 6 ? StationID(ParseArg<uint16_t>(argv[5]).value_or(UINT16_MAX)) : NEW_STATION;
	if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1) || !IsValidCargoType(cargo) || taker == nullptr || length < 2 * TRAIN_LINE_PLATFORM + 3) return false;
	if (join != NEW_STATION && !Station::IsValidID(join)) return false;
	const ActAs acting(CompanyID(*number - 1));
	Company::Get(_current_company)->money = 1'000'000'000;
	const RailType railtype = TestRailType(_current_company);
	const EngineID engine = SunkTestEngine(_current_company, railtype, false);
	const EngineID wagon = TestWagonFor(_current_company, railtype, cargo);
	if (engine == EngineID::Invalid() || wagon == EngineID::Invalid()) {
		IConsolePrint(CC_ERROR, "trainline: no engine or no wagon for {}", argv[2]);
		return true;
	}
	auto report = [](std::string_view what, const CommandCost &ret) {
		if (ret.Failed()) IConsolePrint(CC_ERROR, "trainline,{} refused,{}", what, ErrorText(ret));
		return ret.Succeeded();
	};

	struct Site {
		TileIndex buffer; ///< The far platform's last tile.
		DiagDirection back; ///< From there towards the depot.
		uint distance;
	};
	const int reach = static_cast<int>(CA_INDUSTRY);
	const int span = reach + static_cast<int>(TRAIN_LINE_PLATFORM);
	const TileIndex centre = taker->location.GetCenterTile();
	std::vector<Site> sites;
	for (int dy = -span; dy < static_cast<int>(taker->location.h) + span; dy++) {
		for (int dx = -span; dx < static_cast<int>(taker->location.w) + span; dx++) {
			const TileIndex buffer = TileAddWrap(taker->location.tile, dx, dy);
			if (buffer == INVALID_TILE) continue;
			for (DiagDirection back : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) sites.push_back({buffer, back, DistanceManhattan(centre, buffer)});
		}
	}
	std::ranges::stable_sort(sites, {}, &Site::distance);

	uint tried = 0;
	uint open_strips = 0;
	uint gentle_strips = 0;
	for (const Site &site : sites) {
		const TileIndexDiffC step = TileIndexDiffCByDiagDir(site.back);
		auto at = [&](uint k) {
			const int away = static_cast<int>(length - 1 - k);
			return TileAddWrap(site.buffer, step.x * away, step.y * away);
		};
		bool open = true;
		int low = INT_MAX;
		int high = INT_MIN;
		for (uint k = 0; k < length && open; k++) {
			const TileIndex tile = at(k);
			open = tile != INVALID_TILE && (IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees));
			if (!open) break;
			low = std::min(low, GetTileZ(tile));
			high = std::max(high, GetTileMaxZ(tile));
		}
		if (!open) continue;
		open_strips++;
		if (high - low > 3) continue;
		gentle_strips++;
		const TileArea far_platform(at(length - TRAIN_LINE_PLATFORM), at(length - 1));
		/* A full taker shuts its door and accepts nothing, so the test is its tiles in reach, not acceptance. */
		TileArea catchment = far_platform;
		catchment.Expand(reach);
		bool reaches = false;
		for (TileIndex tile : catchment) reaches |= IsTileType(tile, TileType::Industry) && GetIndustryIndex(tile) == taker->index;
		if (!reaches) continue;
		if (++tried > TRAIN_LINE_SITES) break;

		/* Levelling moves tile corners, so the area takes the strip's far corners too. */
		const TileArea strip(at(0), at(length - 1));
		const TileIndex far_corner = TileAddWrap(strip.tile, strip.w, strip.h);
		if (far_corner == INVALID_TILE) continue;
		Command<Commands::LevelLand>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, far_corner, strip.tile, false, LevelMode::Level);
		bool flat = true;
		for (uint k = 0; k < length && flat; k++) flat = IsTileFlat(at(k)) && GetTileZ(at(k)) == GetTileZ(strip.tile);
		if (!flat) continue;
		for (uint k = 0; k < length; k++) Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, at(k));

		const DiagDirection ahead = ReverseDiagDir(site.back);
		const Axis axis = DiagDirToAxis(ahead);
		const TileArea near_platform(at(1), at(TRAIN_LINE_PLATFORM));
		bool laid = report("depot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), railtype, ahead)) &&
				report("station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, near_platform.tile, railtype, axis, 1, TRAIN_LINE_PLATFORM, STAT_CLASS_DFLT, 0, NEW_STATION, false, INVALID_TILE)) &&
				report("station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, far_platform.tile, railtype, axis, 1, TRAIN_LINE_PLATFORM, STAT_CLASS_DFLT, 0, join, true, INVALID_TILE));
		for (uint k = TRAIN_LINE_PLATFORM + 1; laid && k < length - TRAIN_LINE_PLATFORM; k++) {
			laid = report("rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(k), railtype, AxisToTrack(axis), BuildRailTrackFlags::None));
		}
		if (!laid) return true;

		const CommandCost built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), engine, true, INVALID_CARGO, ClientID::Invalid);
		const std::optional<VehicleID> train = built.GetResultData<VehicleID>();
		if (!report("train", built) || !train.has_value()) return true;
		for (uint k = 0; k < TRAIN_LINE_WAGONS; k++) {
			const CommandCost wagon_built = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), wagon, true, cargo, ClientID::Invalid);
			const std::optional<VehicleID> wagon_id = wagon_built.GetResultData<VehicleID>();
			if (!report("wagon", wagon_built) || !wagon_id.has_value()) return true;
			if (!report("wagon", Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, *wagon_id, *train, MoveRailVehicleFlags::None))) return true;
		}
		const std::array<StationID, 2> stops = {GetStationIndex(at(1)), GetStationIndex(at(length - 1))};
		for (uint k = 0; k < stops.size(); k++) {
			Order order;
			order.MakeGoToStation(stops[k]);
			CmdInsertOrder({DoCommandFlag::Execute}, InsertOrderCmdData(*train, k, order));
		}
		Command<Commands::StartStopVehicle>::Do({DoCommandFlag::Execute}, *train, false);
		IConsolePrint(CC_INFO, "trainline,{},{},train {},depot {}x{}", stops[0], stops[1], *train, TileX(at(0)), TileY(at(0)));
		return true;
	}
	IConsolePrint(CC_ERROR, "trainline: no site,{} open strips of {} tiles,{} near level,{} levelled and by a taker of {}", open_strips, length, gentle_strips, tried, argv[2]);
	return true;
}

void RegisterPeepTestCommands()
{
	IConsole::CmdRegister("peeps_digest",      ConPeepsDigest,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_speed",       ConPeepsSpeed,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_townwin",     ConPeepsTownWin,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_councilwin",  ConPeepsCouncilWin,  ConHookPeepsTest);
	IConsole::CmdRegister("peeps_landinfo",    ConPeepsLandInfo,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_regions",     ConPeepsRegions,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_missed",      ConPeepsMissed,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_news",        ConPeepsNews,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_newcompany",  ConPeepsNewCompany,  ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_depots",      ConPeepsDepots,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_drivers",     ConPeepsDrivers,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_tugs",        ConPeepsTugs,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_stations",    ConPeepsStations,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_needs",       ConPeepsNeeds,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_founding",    ConPeepsFounding,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_students",    ConPeepsStudents,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_festival",    ConPeepsFestival,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_containers",  ConPeepsContainers,  ConHookPeepsTest);
	IConsole::CmdRegister("peeps_townnames",   ConPeepsTownNames,   ConHookPeepsTest);
	IConsole::CmdRegister("peeps_feed",        ConPeepsFeed,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_spoil",       ConPeepsSpoil,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_store",       ConPeepsStore,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_stores",      ConPeepsStores,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_wares",       ConPeepsWares,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_power",       ConPeepsPower,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_restaurants", ConPeepsRestaurants, ConHookPeepsTest);
	IConsole::CmdRegister("peeps_foundstore",  ConPeepsFoundStore,  ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_clear",       ConPeepsClear,       ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_ownland",     ConPeepsOwnLand,     ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_corridor",    ConPeepsCorridor,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_character",   ConPeepsCharacter,   ConHookPeepsTest);
	IConsole::CmdRegister("peeps_council",     ConPeepsCouncil,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_foodline",    ConPeepsFoodLine,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_workline",    ConPeepsWorkline,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_crew",        ConPeepsCrew,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_platform",    ConPeepsPlatform,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_fishfarm",    ConPeepsFishFarm,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_depth",       ConPeepsDepth,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_shipdepth",   ConPeepsShipDepth,   ConHookPeepsTest);
	IConsole::CmdRegister("peeps_crewboat",    ConPeepsCrewBoat,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_stock",       ConPeepsStock,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_buywin",      ConPeepsBuyWin,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_paywin",      ConPeepsPayWin,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_indwin",      ConPeepsIndWin,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_money",       ConPeepsMoney,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_deliver",     ConPeepsDeliver,     ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_stationfeed", ConPeepsStationFeed, ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_waiting",     ConPeepsWaiting,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_asked",       ConPeepsAsked,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_linked",      ConPeepsLinked,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_linkpass",    ConPeepsLinkPass,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_taker",       ConPeepsTaker,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_supply",      ConPeepsSupply,      ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_inds",        ConPeepsInds,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_setrate",     ConPeepsSetRate,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_uturns",      ConPeepsUTurns,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_bays",        ConPeepsBays,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_laybys",      ConPeepsLayBys,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_yards",       ConPeepsYards,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_roadwaypoint", ConPeepsRoadWaypoint, ConHookPeepsTest);
	IConsole::CmdRegister("peeps_lights",      ConPeepsLights,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_later",       ConPeepsLater,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_when",        ConPeepsWhen,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_walkers",     ConPeepsWalkers,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_list",        ConPeepsList,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_motorway",    ConPeepsMotorway,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_ramp",        ConPeepsRamp,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_diagroad",    ConPeepsDiagRoad,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_roadtypes",   ConPeepsRoadTypes,   ConHookPeepsTest);
	IConsole::CmdRegister("peeps_crosswalks",  ConPeepsCrosswalks,  ConHookPeepsTest);
	IConsole::CmdRegister("peeps_watch",       ConPeepsWatch,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_at",          ConPeepsAt,          ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_indairport",  ConPeepsIndAirport,  ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_stationwin",  ConPeepsStationWin,  ConHookPeepsTest);
	IConsole::CmdRegister("peeps_vehwin",      ConPeepsVehWin,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_settingswin", ConPeepsSettingsWin, ConHookPeepsTest);
	IConsole::CmdRegister("peeps_loading",     ConPeepsLoading,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_wear",        ConPeepsWear,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_fuel",        ConPeepsFuel,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_year",        ConPeepsYear,        ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_railstation", ConPeepsRailStation, ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_stuck",       ConPeepsStuck,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_cargoline",   ConPeepsCargoLine,   ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_trainline",   ConPeepsTrainLine,   ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_setstock",    ConPeepsSetStock,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_hours",       ConPeepsHours,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_houses",      ConPeepsHouses,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_grow",        ConPeepsGrow,        ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_backyards",   ConPeepsBackyards,   ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_zones",       ConPeepsZones,       ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_satline",     ConPeepsSatLine,     ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_shot",        ConPeepsShot,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_coverage",    ConPeepsCoverage,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_recolour",    ConPeepsRecolour,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_sprawl",      ConPeepsSprawl,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_satsites",    ConPeepsSatSites,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_rating",      ConPeepsRating,      ConHookPeepsTest);
	IConsole::CmdRegister("peeps_towngoal",    ConPeepsTownGoal,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_part",        ConPeepsPart,        ConHookPeepsTest);
	IConsole::CmdRegister("peeps_rename",      ConPeepsRename,      ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_stnames",     ConPeepsStNames,     ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_dock",        ConPeepsDock,        ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_stwords",     ConPeepsStWords,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_districts",   ConPeepsDistricts,   ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_paxline",     ConPeepsPaxLine,     ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("cargodest_testnet", ConCargoDestTestNet, ConHookPeepsNoNetwork);
	IConsole::CmdRegister("peeps_parkline",    ConPeepsParkLine,    ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_leisure",     ConPeepsLeisure,     ConHookPeepsTest);
	IConsole::CmdRegister("peeps_walkzone",    ConPeepsWalkZone,    ConHookPeepsTest);
	IConsole::CmdRegister("peeps_walkpairs",   ConPeepsWalkPairs,   ConHookPeepsTest);
	IConsole::CmdRegister("peeps_night",       ConPeepsNight,       ConHookPeepsTest);
	IConsole::CmdRegister("peeps_van",         ConPeepsVan,         ConHookPeepsTest);
	IConsole::CmdRegister("peeps_cars",        ConPeepsCars,        ConHookPeepsTest);
}
