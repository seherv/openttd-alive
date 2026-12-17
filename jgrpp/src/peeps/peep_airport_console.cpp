/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_airport_console.cpp The hidden peeps_airport test command: builds and inspects modular airports through the piece commands. */

#include "../stdafx.h"
#include "peep_console.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "../aircraft_modular.h"
#include "../airport_modular.h"
#include "../newgrf_airport.h"
#include "../road_map.h"
#include "../settings_type.h"
#include "../cargotype.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_cmd.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../network/network.h"
#include "../openttd.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../strings_func.h"
#include "../terraform_cmd.h"
#include "../tile_map.h"
#include "../table/strings.h"
#include "../town.h"
#include "../vehicle_cmd.h"
#include "../water_cmd.h"
#include "../water_map.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "../safeguards.h"

static constexpr std::array<std::string_view, to_underlying(AirportPiece::End)> PIECE_NAMES = {"runway", "taxiway", "terminal", "stand", "hangar", "fuel"};
static constexpr std::array<std::string_view, to_underlying(DiagDirection::End)> SIDE_NAMES = {"ne", "se", "sw", "nw"};
/* In the order of WaterClass. */
static constexpr std::array<std::string_view, 3> WATER_NAMES = {"sea", "canal", "river"};
static constexpr std::array<std::string_view, to_underlying(Direction::End)> WIND_NAMES = {"n", "ne", "e", "se", "s", "sw", "w", "nw"};
/* In the order of Track. */
static constexpr std::array<std::string_view, TRACK_END> TRACK_NAMES = {"x", "y", "upper", "lower", "left", "right"};

/** A runway as its length in pieces, its track (x or y along a straight one, else the half-tile track of its start) and its start. */
static std::string RunwayText(const ModularRunway &runway)
{
	return fmt::format("{}{}@{}_{}", runway.length, TRACK_NAMES[runway.track], TileX(runway.start), TileY(runway.start));
}

template <typename T, size_t N>
static std::optional<T> NamedArgument(const std::array<std::string_view, N> &names, std::string_view arg)
{
	for (size_t i = 0; i < N; i++) {
		if (names[i] == arg) return static_cast<T>(i);
	}
	return std::nullopt;
}

static void PrintResult(std::string_view action, const CommandCost &ret)
{
	if (ret.Failed()) {
		IConsolePrint(CC_ERROR, "airport,{},error,{}", action, ErrorText(ret));
		return;
	}
	IConsolePrint(CC_INFO, "airport,{},ok,cost {}", action, ret.GetCost());
}

static void PrintAirports()
{
	for (const Station *st : Station::Iterate()) {
		if (!st->airport.IsModular()) continue;

		const ModularAirportPieces &pieces = st->airport.modular;
		std::string runways;
		for (const ModularRunway &runway : pieces.runways) {
			runways += fmt::format(" {}", RunwayText(runway));
		}
		const StationRect &rect = st->rect;
		const std::string rect_text = rect.IsEmpty() ? "none" : fmt::format("{} {} {} {}", rect.left, rect.top, rect.right, rect.bottom);
		IConsolePrint(CC_INFO, "airport,{},owner {},at {} {},size {}x{},runways {}{},terminals {},stands {},hangars {},fuel {},rect {},sign {} {},town {},noise {},catchment {}",
				st->index, st->owner.base() + 1, TileX(st->airport.tile), TileY(st->airport.tile), st->airport.w, st->airport.h,
				pieces.runways.size(), runways, pieces.terminals.size(), pieces.stands.size(), pieces.hangars.size(), pieces.fuel_farms.size(),
				rect_text, TileX(st->xy), TileY(st->xy), st->town->index, st->town->noise_reached, st->GetCatchmentRadius());
	}
}

static constexpr std::array<std::string_view, to_underlying(ModularPhase::End)> PHASE_NAMES = {"none", "hangar", "taxi", "pushback", "stand", "roll", "climb", "fly", "approach", "rollout"};

static std::string_view OrderName(const Order &order)
{
	switch (order.GetType()) {
		case OT_NOTHING: return "nothing";
		case OT_GOTO_STATION: return "station";
		case OT_GOTO_DEPOT: return "depot";
		case OT_LOADING: return "loading";
		case OT_LEAVESTATION: return "leaving";
		case OT_DUMMY: return "dummy";
		default: return "other";
	}
}

static std::string TileList(const std::vector<TileIndex> &tiles)
{
	std::string text;
	for (TileIndex tile : tiles) text += fmt::format(" {}_{}", TileX(tile), TileY(tile));
	return text;
}

/** Each plane's phase, place, order and held way, or only those at a stand when @p stand_only, then what each company with planes delivered since it began. */
static void PrintPlanes(bool stand_only)
{
	std::array<uint, MAX_COMPANIES> planes{};
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft()) continue;
		if (stand_only && v->mod_phase != ModularPhase::Stand) continue;

		planes[v->owner.base()]++;
		const bool has_destination = v->current_order.IsType(OT_GOTO_STATION) || v->current_order.IsType(OT_GOTO_DEPOT);
		const std::string destination = has_destination ? fmt::format(" {}", v->current_order.GetDestination().base()) : "";
		const std::string_view status = v->vehstatus.Test(VehState::Crashed) ? "crashed" : v->vehstatus.Test(VehState::Stopped) ? "stopped" : v->breakdown_ctr != 0 ? "broken"
				: v->flags.Test(VehicleAirFlag::DestinationTooFar) ? "too far" : "running";
		const bool diagonal_aim = v->mod_threshold != INVALID_TILE && IsModularAirportTile(v->mod_threshold) && IsDiagonalAirportPiece(v->mod_threshold);
		const std::string_view heading = WIND_NAMES[to_underlying(RollHeading(diagonal_aim, v->mod_dir))];
		const std::string aim = v->mod_threshold == INVALID_TILE ? "none" : fmt::format("{}_{} {}", TileX(v->mod_threshold), TileY(v->mod_threshold), heading);
		IConsolePrint(CC_INFO, "plane,{},unit {},owner {},{},leg {},state {},{},tile {} {},at {} {} {},dir {},speed {},order {}{},target {},last {},cargo {},landings {},path{},runway {},need {},aim {},load ticks {}",
				v->index, v->unitnumber, v->owner.base() + 1, PHASE_NAMES[to_underlying(v->mod_phase)], v->mod_leg, v->state, status,
				TileX(v->tile), TileY(v->tile), v->x_pos, v->y_pos, v->z_pos, to_underlying(v->direction), v->cur_speed, OrderName(v->current_order), destination,
				v->targetairport, v->last_station_visited, v->cargo.StoredCount(), v->mod_landings, TileList(v->mod_path), v->mod_runway.size(),
				GetAircraftRunwayNeed(v->engine_type), aim, v->load_unload_ticks);
	}

	for (const Company *c : Company::Iterate()) {
		if (planes[c->index.base()] == 0) continue;

		uint64_t delivered = c->cur_economy.delivered_cargo.GetSum<uint64_t>();
		for (uint i = 0; i < c->num_valid_stat_ent; i++) delivered += c->old_economy[i].delivered_cargo.GetSum<uint64_t>();
		IConsolePrint(CC_INFO, "planes,company {},count {},delivered {}", c->index.base() + 1, planes[c->index.base()], delivered);
	}
}

/** Each town some airport's approach strips pass over: the homes under each airport's, then what that noise takes from each owner's rating there. */
static void PrintNoise()
{
	for (const Town *town : Town::Iterate()) {
		const std::vector<AirportNoise> noise = GetTownAirportNoise(town);
		const TownStationCompanies companies = GetTownStationCompanies(town);
		CompanyMask owners;
		for (const AirportNoise &airport : noise) {
			IConsolePrint(CC_INFO, "noise,town {},station {},company {},homes {}", town->index, airport.station, airport.owner.base() + 1, airport.homes);
			owners.Set(airport.owner);
		}
		for (const CompanyID owner : owners.IterateSetBits()) {
			IConsolePrint(CC_INFO, "noise,town {},company {},points {},rating {},rated {}", town->index, owner.base() + 1, companies.noise[owner],
					town->ratings[owner], town->have_ratings.Test(owner) ? 1 : 0);
		}
	}
}

/** The wind, then each modular airport's runways: the way planes roll down each into the wind, who used it last and who waits for it. */
static void PrintWind()
{
	IConsolePrint(CC_INFO, "wind,from {},turns in {}", WIND_NAMES[to_underlying(_airport_wind.from)], _airport_wind.ticks_left);
	for (const Station *st : Station::Iterate()) {
		if (!st->airport.IsModular()) continue;

		for (const ModularRunway &runway : st->airport.modular.runways) {
			const ModularRunwayStatus status = GetModularRunwayStatus(st, runway);
			IConsolePrint(CC_INFO, "runway,{},{},tiles {},roll {},last {},held {},landers {},takeoffs {},crossers {}",
					st->index, RunwayText(runway), runway.Tiles(),
					WIND_NAMES[to_underlying(RollHeading(runway.IsDiagonal(), status.wind_roll))], status.landed_last ? "landing" : "ground", status.held ? 1 : 0,
					status.landers, status.departers, status.crossers);
		}
	}
}

/** Each modular airport's held pieces against what its planes' paths say. */
static void PrintHolds()
{
	for (const Station *st : Station::Iterate()) {
		if (!st->airport.IsModular()) continue;

		std::vector<TileIndex> held;
		for (TileIndex tile : st->airport) {
			if (st->TileBelongsToAirport(tile) && HasAirportPieceReservation(tile)) held.push_back(tile);
		}
		const ModularHoldCheck check = CheckModularAircraftHolds(st);
		IConsolePrint(check.stale + check.missing + check.shared == 0 ? CC_INFO : CC_ERROR, "holds,{},usable {},hangar {},held {},stale {},missing {},shared {},tiles{}",
				st->index, st->airport.modular.usable ? 1 : 0, st->airport.modular.hangar_runway, check.held, check.stale, check.missing, check.shared, TileList(held));
	}
}

/** Console lines the 'when' action runs once a plane is in a phase with at least that many tiles of path, and 'after' at a tick. Not saved. */
struct AirportWatch {
	ModularPhase phase;     ///< The phase to wait for, None to wait for the tick.
	uint path;              ///< The fewest tiles of path the plane has.
	ScaledTickCounter tick; ///< The tick to wait for first.
	std::string line;
};
static std::vector<AirportWatch> _airport_watches;

void ClearPeepAirportWatches()
{
	_airport_watches.clear();
}

void RunPeepAirportWatches()
{
	if (_airport_watches.empty()) return;

	std::vector<std::string> due;
	std::erase_if(_airport_watches, [&](const AirportWatch &watch) {
		if (watch.tick > _scaled_tick_counter) return false;
		if (watch.phase == ModularPhase::None) {
			due.push_back(watch.line);
			return true;
		}
		for (const Aircraft *v : Aircraft::Iterate()) {
			if (!v->IsNormalAircraft() || v->mod_phase != watch.phase || v->mod_path.size() < watch.path) continue;
			due.push_back(watch.line);
			return true;
		}
		return false;
	});
	for (const std::string &line : due) RunPeepConsoleLine(line);
}

/**
 * Buys planes in a hangar and starts each on orders to call at two stations in turn.
 * @param hangar The hangar's tile.
 * @param count How many planes.
 * @param stops The two stations.
 * @param plane The plane to buy.
 */
static void BuyTestPlanes(TileIndex hangar, uint count, const std::array<StationID, 2> &stops, EngineID plane)
{
	for (uint i = 0; i < count; i++) {
		const CommandCost ret = Command<Commands::BuildVehicle>::Do({DoCommandFlag::Execute}, hangar, plane, false, INVALID_CARGO, ClientID::Invalid);
		const std::optional<VehicleID> veh = ret.GetResultData<VehicleID>();
		if (ret.Failed() || !veh.has_value()) {
			PrintResult("fly", ret);
			return;
		}

		for (uint k = 0; k < stops.size(); k++) {
			Order order;
			order.MakeGoToStation(stops[k]);
			order.SetNonStopType(ONSF_STOP_EVERYWHERE);
			order.SetStopLocation(OrderStopLocation::FarEnd);
			const InsertOrderCmdData insert(*veh, k, order);
			const CommandCost ordered = CmdInsertOrder({DoCommandFlag::Execute}, insert);
			if (ordered.Failed()) PrintResult("fly order", ordered);
		}
		Command<Commands::StartStopVehicle>::Do({DoCommandFlag::Execute}, *veh, false);
		IConsolePrint(CC_INFO, "airport,fly,ok,plane {},engine {}", *veh, plane);
	}
}

TileArea TestAirportArea(const TestAirportSite &site)
{
	if (DiagDirToAxis(site.side) == Axis::Y) return TileArea(site.origin, site.runway, TEST_AIRPORT_DEPTH);
	return TileArea(site.origin, TEST_AIRPORT_DEPTH, site.runway);
}

/** The tile of a test airport @p depth rows in from its terminal side and @p along tiles down its runway. */
static TileIndex TestAirportTile(const TestAirportSite &site, uint depth, uint along)
{
	const uint depth_flipped = TEST_AIRPORT_DEPTH - 1 - depth;
	switch (site.side) {
		case DiagDirection::NE: return site.origin + TileDiffXY(depth, along);
		case DiagDirection::SW: return site.origin + TileDiffXY(depth_flipped, along);
		case DiagDirection::NW: return site.origin + TileDiffXY(along, depth);
		default: return site.origin + TileDiffXY(along, depth_flipped);
	}
}

/** A test airport's terminal row, the only pieces whose catchment counts. */
static TileArea TestAirportTerminalArea(const TestAirportSite &site)
{
	return TileArea(TestAirportTile(site, 0, 2), TestAirportTile(site, 0, 3));
}

/** One drag of the piece tool that lays part of a test airport. */
struct TestAirportDrag {
	AirportPiece kind;
	TileIndex start;
	TileIndex end;
	DiagDirection dir;
};

/** A test airport's drags, runway first, so the other pieces join its station: runway, taxiway beside it, a hangar and two stands under a terminal. */
static std::array<TestAirportDrag, 4> TestAirportDrags(const TestAirportSite &site)
{
	const DiagDirection runway_side = ReverseDiagDir(site.side);
	const uint last = site.runway - 1;
	return {{
		{AirportPiece::Runway, TestAirportTile(site, 3, 0), TestAirportTile(site, 3, last), DiagDirection::Invalid},
		{AirportPiece::Taxiway, TestAirportTile(site, 2, 0), TestAirportTile(site, 2, last), DiagDirection::Invalid},
		{AirportPiece::Hangar, TestAirportTile(site, 1, 0), TestAirportTile(site, 1, 0), runway_side},
		{AirportPiece::Terminal, TestAirportTile(site, 0, 2), TestAirportTile(site, 0, 3), runway_side},
	}};
}

/** Whether a test airport's rectangle lies on the map, off its void edge. */
static bool TestAirportOnMap(const TestAirportSite &site)
{
	const TileArea area = TestAirportArea(site);
	return TileX(area.tile) + area.w <= Map::MaxX() && TileY(area.tile) + area.h <= Map::MaxY();
}

/** Takes down every airport piece in @p area. */
static void RemoveTestAirportPieces(const TileArea &area)
{
	const TileIndex last = TileAddXY(area.tile, area.w - 1, area.h - 1);
	for (const AirportPiece kind : {AirportPiece::Terminal, AirportPiece::Stand, AirportPiece::Hangar, AirportPiece::Taxiway, AirportPiece::Runway}) {
		Command<Commands::RemoveAirportPieces>::Do({DoCommandFlag::Execute}, last, area.tile, kind, INVALID_TRACK);
	}
	ProcessWalkMarks();
}

void RemoveTestAirport(StationID id)
{
	const Station *st = Station::GetIfValid(id);
	if (st == nullptr || st->airport.tile == INVALID_TILE) return;
	RemoveTestAirportPieces(st->airport);
}

/** Whether an airport lies on @p area or one tile around it, which a piece dragged there joins. */
static bool HasAirportBeside(const TileArea &area)
{
	TileArea ring = area;
	ring.Expand(1);
	for (const TileIndex tile : ring) {
		if (IsTileType(tile, TileType::Station) && IsAirport(tile)) return true;
	}
	return false;
}

TestAirportBuild BuildTestAirport(const TestAirportSite &site)
{
	if (!TestAirportOnMap(site)) return {StationID::Invalid(), "off the map"};
	const TileArea area = TestAirportArea(site);
	for (const TileIndex tile : area) {
		if (IsTileType(tile, TileType::Station)) return {StationID::Invalid(), "station on the site"};
	}
	if (HasAirportBeside(area)) return {StationID::Invalid(), "airport beside the site"};
	StationID st = StationID::Invalid();
	for (const TestAirportDrag &drag : TestAirportDrags(site)) {
		/* Each drag after the runway touches the station and joins it, as a player's drag beside an airport does. */
		const StationID join = st == StationID::Invalid() ? NEW_STATION : StationID::Invalid();
		const CommandCost ret = Command<Commands::BuildAirportPieces>::Do({DoCommandFlag::Execute}, drag.end, drag.start, drag.kind, drag.dir, INVALID_TRACK, join, false, INVALID_TILE);
		if (ret.Succeeded()) {
			if (st == StationID::Invalid()) st = GetStationIndex(drag.start);
			continue;
		}
		std::string error = fmt::format("{} at {} {},{}", PIECE_NAMES[to_underlying(drag.kind)], TileX(drag.start), TileY(drag.start), ErrorText(ret));
		ProcessWalkMarks();
		RemoveTestAirportPieces(area);
		return {StationID::Invalid(), std::move(error)};
	}
	ProcessWalkMarks();
	return {st, {}};
}

/** Whether a test airport can go over @p tile: clear land or trees, and with @p over_town a house or a plain road too. */
static bool TestAirportGround(TileIndex tile, bool over_town)
{
	if (IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees)) return true;
	if (!over_town) return false;
	return IsTileType(tile, TileType::House) || (IsTileType(tile, TileType::Road) && IsNormalRoad(tile));
}

/** Whether @p site lies above sea level and every drag of a test airport there would succeed on its own, with @p over_town as in TestAirportGround. */
static bool CanBuildTestAirport(const TestAirportSite &site, bool over_town)
{
	if (!TestAirportOnMap(site)) return false;
	const TileArea area = TestAirportArea(site);
	/* The site is levelled to its north corner, and flat land at sea level floods from any sea it touches, pieces and planes with it. */
	if (TileHeight(area.tile) == 0) return false;
	for (const TileIndex tile : area) {
		if (!TestAirportGround(tile, over_town)) return false;
	}
	if (HasAirportBeside(area)) return false;
	return std::ranges::all_of(TestAirportDrags(site), [](const TestAirportDrag &drag) {
		return Command<Commands::BuildAirportPieces>::Do({}, drag.end, drag.start, drag.kind, drag.dir, INVALID_TRACK, NEW_STATION, false, INVALID_TILE).Succeeded();
	});
}

/** Whether every tile of @p area is flat at one height. */
static bool IsTestAirportLevel(const TileArea &area)
{
	int height = 0;
	if (!IsTileFlat(area.tile, &height)) return false;
	for (const TileIndex tile : area) {
		int tile_height = 0;
		if (!IsTileFlat(tile, &tile_height) || tile_height != height) return false;
	}
	return true;
}

/** Whether every corner of @p area that is not at @p height can be raised or lowered towards it, so a level never stops part way. */
static bool CanLevelTestAirportSite(const TileArea &area, uint height)
{
	const TileArea corners(area.tile, area.w + 1, area.h + 1);
	for (const TileIndex corner : corners) {
		const uint corner_height = TileHeight(corner);
		if (corner_height == height) continue;
		if (Command<Commands::TerraformLand>::Do({}, corner, SLOPE_N, corner_height < height).Failed()) return false;
	}
	return true;
}

/** Levels @p site to the height of its north corner. Returns whether it is flat at one height now. */
static bool LevelTestAirportSite(const TestAirportSite &site)
{
	/* Each drag alone estimates as a new station on its own land, but a joining piece levels to the station's height, which a house or object beside the site can refuse. */
	const TileArea area = TestAirportArea(site);
	if (IsTestAirportLevel(area)) return true;
	if (!CanLevelTestAirportSite(area, TileHeight(area.tile))) return false;
	const TileIndex far_corner = TileAddXY(area.tile, area.w, area.h);
	Command<Commands::LevelLand>::Do({DoCommandFlag::Execute}, far_corner, area.tile, false, LevelMode::Level);
	ProcessWalkMarks();
	return IsTestAirportLevel(area);
}

/** The side of a test airport centred on @p middle that faces the nearest town's centre, along the axis where the town lies farther off. */
static DiagDirection TestAirportSide(TileIndex middle)
{
	const Town *town = ClosestTownFromTile(middle, UINT_MAX);
	if (town == nullptr) return DiagDirection::NW;
	const int dx = static_cast<int>(TileX(town->xy)) - static_cast<int>(TileX(middle));
	const int dy = static_cast<int>(TileY(town->xy)) - static_cast<int>(TileY(middle));
	if (std::abs(dx) > std::abs(dy)) return dx < 0 ? DiagDirection::NE : DiagDirection::SW;
	return dy > 0 ? DiagDirection::SE : DiagDirection::NW;
}

StationID BuildTestAirportNear(TileIndex centre, uint radius, uint8_t runway, bool over_town, const std::function<bool(const TileArea &)> &fits)
{
	/* The noise limit refuses most airports in or near a town. */
	_settings_game.economy.station_noise_level = false;
	const int reach = static_cast<int>(radius);
	for (int r = 0; r <= reach; r++) {
		for (int dy = -r; dy <= r; dy++) {
			for (int dx = -r; dx <= r; dx++) {
				if (std::abs(dx) != r && std::abs(dy) != r) continue;
				const TileIndex middle = TileAddWrap(centre, dx, dy);
				if (middle == INVALID_TILE) continue;
				TestAirportSite site{INVALID_TILE, TestAirportSide(middle), runway};
				const TileArea size = TestAirportArea(site);
				site.origin = TileAddWrap(middle, -static_cast<int>(size.w / 2), -static_cast<int>(size.h / 2));
				if (site.origin == INVALID_TILE) continue;
				if (fits && !fits(TestAirportTerminalArea(site))) continue;
				if (!CanBuildTestAirport(site, over_town)) continue;
				if (!LevelTestAirportSite(site)) continue;
				const StationID st = BuildTestAirport(site).station;
				if (st != StationID::Invalid()) return st;
			}
		}
	}
	return StationID::Invalid();
}

uint TestAirportCatchment()
{
	const uint radius = _settings_game.station.modified_catchment ? AirportSpec::Get(AT_MODULAR)->catchment : CA_UNMODIFIED;
	return radius + _settings_game.station.catchment_increase;
}

/** The plane a test action names: a vehicle number, or a phase for the first plane in it that is neither crashed nor broken. */
static Aircraft *PlaneArgument(std::string_view arg)
{
	const std::optional<ModularPhase> phase = NamedArgument<ModularPhase>(PHASE_NAMES, arg);
	if (!phase.has_value()) {
		Aircraft *plane = Aircraft::GetIfValid(ParseArg<uint>(arg).value_or(UINT32_MAX));
		return plane != nullptr && plane->IsNormalAircraft() ? plane : nullptr;
	}

	for (Aircraft *plane : Aircraft::Iterate()) {
		if (plane->IsNormalAircraft() && plane->mod_phase == *phase && !plane->vehstatus.Test(VehState::Crashed) && plane->breakdown_ctr == 0) return plane;
	}
	return nullptr;
}

static bool ConPeepsAirport(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Build and inspect modular airports through the piece commands. Usage: 'peeps_airport <company> build | estimate | post <runway | taxiway | terminal | stand | hangar | fuel> <x1> <y1> <x2> <y2> [ne | se | sw | nw | auto | upper | lower | left | right] [new | <station>]' "
				"(a drag from one tile to the other; the direction is the terminal's stand side, the stand's nose or the door's side, auto lets the game pick as the toolbar does; a half-tile track lays a diagonal runway or taxiway from the first tile's piece on that track, alternating as rail does; new starts a station, a number joins that one; estimate only prices it, post sends it as the toolbar does, in single player only) | "
				"'<company> remove <kind> <x1> <y1> <x2> <y2> [upper | lower | left | right]' (that kind's pieces in the area, or its diagonal pieces along a diagonal drag) | '<company> clear <x> <y>' (demolishes the tile as the bulldozer does) | '<company> water <canal | river> <x1> <y1> <x2> <y2>' (digs a canal, or a river where the enable_build_river setting allows) | '<company> classic <x> <y> [type]' (builds a ready-made airport with its north corner there, small unless an airport type number is given, 2 a heliport) | '<company> small <x> <y> <runway tiles> <ne | se | sw | nw>' (the test lines' airport, its north corner there: a terminal with two stands and a hangar on that side, a taxiway, then a runway that long) | "
				"'info' (each modular airport: its box, runs of runway as length in pieces, track (x, y, or the half-tile track of a diagonal run's first piece) and start, piece counts, station rect, sign, town noise, catchment) | 'tile <x> <y>' (the piece there with its direction or a diagonal piece's half-tile track, a stand's boarding by bridge or remote, or the land's top height, whether it is flat, and a road, water with its kind (sea, canal or river), coast or a home with its town there) | 'find <w> <h> <x> <y> [radius]' (the north corner of flat clear land that size nearest that tile, within 64 tiles unless given) | "
				"'<company> engines' (each runway plane the company can buy: engine, runway tiles needed, top speed, range, seats) | '<company> fly <hangar x> <hangar y> <count> <station a> <station b> [engine]' (buys that many planes in the hangar, the first passenger plane on sale whose range reaches the other station unless an engine is given, and starts each on orders to call at both stations) | "
				"'<company> depot | sell | startstop <vehicle | phase>' (sends the plane to a hangar, sells it, or stops or starts it, as its windows do, a phase names the first sound plane in it) | '<company> close <station>' (closes the airport to landings or opens it again, as the station window's button does) | 'crash <vehicle | phase>' (crashes the plane where it is) | 'break <vehicle | phase> <speed | depot | landing>' (starts that breakdown on a flying plane) | 'bankrupt <company>' (removes the company as a bankruptcy does, single player only) | "
				"'planes [stand]' (each plane, or only those at a stand: phase, loop leg, classic state, status (running, stopped, broken, crashed, or too far when its next stop is out of range), tile, position, order, target, cargo, landings, held path, held runway tiles, the runway tiles it needs, the runway end it aims for and the way it rolls, the ticks left of its loading slice, then each company's plane count and cargo delivered) | "
				"'wind' (the wind and the ticks until it turns, then each runway with its length in whole tiles: the way planes roll down it into the wind, whether a landing or a plane on the ground used it last, whether it is held, planes in the air aiming for it, planes waiting beside it to take off and planes waiting to cross it) | 'wind <n | ne | e | se | s | sw | w | nw> [ticks]' (sets where the wind blows from and the ticks until it turns, only where it runs) | "
				"'noise' (each town under an airport's approach strips: each airport's homes there, then each owner's rating points lost, rating and whether the town rates it) | 'holds' (each modular airport: whether planes can use it, whether they can reach a hangar, pieces held, held for no plane, missing for a plane, the held tiles) | "
				"'when <phase> <path tiles> \"<commands>\" [ticks]' (runs console commands split by ';' once, when a plane is in that phase with at least that many tiles of path, and not before that many ticks from now, single player only) | 'after <ticks> \"<commands>\"' (runs them that many ticks from now, single player only). Companies count from 1. Prints 'airport,<action>,ok,cost <n>' or 'airport,<action>,error,<text>'.");
		return true;
	}

	if (argv[1] == "info") {
		PrintAirports();
		return true;
	}
	if (argv[1] == "tile" && argv.size() == 4) {
		const std::optional<TileIndex> tile = ConsoleTileArgument(argv[2], argv[3]);
		if (!tile.has_value()) return false;
		if (!IsModularAirportTile(*tile)) {
			std::string cover;
			if (IsTileType(*tile, TileType::House)) cover = fmt::format(",home of town {}", GetTownIndex(*tile));
			if (IsTileType(*tile, TileType::Road)) cover = ",road";
			if (IsTileType(*tile, TileType::Water)) cover = IsCoastTile(*tile) ? ",coast" : fmt::format(",water {}", WATER_NAMES[to_underlying(GetWaterClass(*tile))]);
			IConsolePrint(CC_INFO, "tile,{},{},none,height {},{}{}", TileX(*tile), TileY(*tile), GetTileMaxZ(*tile), IsTileFlat(*tile) ? "flat" : "sloped", cover);
			return true;
		}
		const bool stand = IsAirportPieceTile(*tile, AirportPiece::Stand);
		const bool crossing = IsAirportPieceTile(*tile, AirportPiece::Runway) && !IsDiagonalAirportPiece(*tile) && IsRunwayCrossing(*tile);
		const std::string_view boarding = crossing ? ",crossing" : !stand ? "" : IsRemoteStand(*tile) ? ",remote" : ",bridge";
		const std::string_view dir = IsDiagonalAirportPiece(*tile) ? TRACK_NAMES[GetAirportPieceTrack(*tile)] : SIDE_NAMES[to_underlying(GetAirportPieceDirection(*tile))];
		IConsolePrint(CC_INFO, "tile,{},{},{},dir {},station {},height {}{}", TileX(*tile), TileY(*tile), PIECE_NAMES[to_underlying(GetAirportPieceKind(*tile))],
				dir, GetStationIndex(*tile), GetTileMaxZ(*tile), boarding);
		return true;
	}

	if (argv[1] == "find" && argv.size() >= 6) {
		const std::optional<uint> w = ParseArg<uint>(argv[2]);
		const std::optional<uint> h = ParseArg<uint>(argv[3]);
		const std::optional<TileIndex> centre = ConsoleTileArgument(argv[4], argv[5]);
		const uint radius = argv.size() > 6 ? ParseArg<uint>(argv[6]).value_or(0) : 64;
		if (!w.has_value() || !h.has_value() || !centre.has_value() || radius == 0) return false;
		const TileIndex origin = FindFlatClearArea(*centre, *w, *h, radius);
		if (origin == INVALID_TILE) {
			IConsolePrint(CC_INFO, "airport,find,none");
		} else {
			IConsolePrint(CC_INFO, "airport,find,{},{},height {}", TileX(origin), TileY(origin), TileHeight(origin));
		}
		return true;
	}

	if (argv[1] == "planes") {
		PrintPlanes(argv.size() > 2 && argv[2] == "stand");
		return true;
	}
	if (argv[1] == "holds") {
		PrintHolds();
		return true;
	}
	if (argv[1] == "noise") {
		PrintNoise();
		return true;
	}
	if (argv[1] == "wind" && argv.size() == 2) {
		PrintWind();
		return true;
	}
	if (argv[1] == "wind" && (argv.size() == 3 || argv.size() == 4)) {
		const std::optional<Direction> from = NamedArgument<Direction>(WIND_NAMES, argv[2]);
		const std::optional<uint32_t> ticks = argv.size() == 4 ? ParseArg<uint32_t>(argv[3]) : _airport_wind.ticks_left;
		if (!from.has_value() || !ticks.has_value()) return false;
		SetAirportWind(*from, *ticks);
		PrintWind();
		return true;
	}
	if (argv[1] == "when" && (argv.size() == 5 || argv.size() == 6)) {
		const std::optional<ModularPhase> phase = NamedArgument<ModularPhase>(PHASE_NAMES, argv[2]);
		const std::optional<uint> path = ParseArg<uint>(argv[3]);
		const std::optional<uint> ticks = argv.size() == 6 ? ParseArg<uint>(argv[5]) : 0;
		if (_networking || !phase.has_value() || !path.has_value() || !ticks.has_value()) return false;
		_airport_watches.push_back({*phase, *path, _scaled_tick_counter + *ticks, std::string(argv[4])});
		return true;
	}
	if (argv[1] == "after" && argv.size() == 4) {
		const std::optional<uint> ticks = ParseArg<uint>(argv[2]);
		if (_networking || !ticks.has_value()) return false;
		_airport_watches.push_back({ModularPhase::None, 0, _scaled_tick_counter + *ticks, std::string(argv[3])});
		return true;
	}
	if (argv[1] == "crash" && argv.size() == 3) {
		Aircraft *plane = PlaneArgument(argv[2]);
		if (_networking || plane == nullptr || plane->vehstatus.Test(VehState::Crashed)) return false;
		IConsolePrint(CC_INFO, "airport,crash,plane {}", plane->index);
		/* A plane the game crashes in flight loses its airport first, which lets the wreck fall. */
		const bool in_air = plane->state == FLYING || plane->mod_phase == ModularPhase::Climb || plane->mod_phase == ModularPhase::Approach;
		if (in_air) plane->targetairport = StationID::Invalid();
		CrashAirplane(plane);
		return true;
	}
	if (argv[1] == "break" && argv.size() == 4) {
		/* In the order of BREAKDOWN_AIRCRAFT_SPEED, _DEPOT and _EM_LANDING. */
		static constexpr std::array<std::string_view, 3> BREAKDOWN_NAMES = {"speed", "depot", "landing"};
		Aircraft *plane = PlaneArgument(argv[2]);
		const std::optional<uint8_t> type = NamedArgument<uint8_t>(BREAKDOWN_NAMES, argv[3]);
		if (_networking || plane == nullptr || !type.has_value()) return false;
		if (plane->state != FLYING || plane->breakdown_ctr != 0) {
			IConsolePrint(CC_ERROR, "airport,break,error,not flying or already broken");
			return true;
		}
		plane->breakdown_type = *type;
		plane->breakdown_severity = static_cast<uint8_t>(std::max(1, plane->vcache.cached_max_speed >> 4));
		plane->breakdown_ctr = 2;
		IConsolePrint(CC_INFO, "airport,break,plane {}", plane->index);
		return true;
	}
	if (argv[1] == "bankrupt" && argv.size() == 3) {
		const std::optional<uint> gone = ParseArg<uint>(argv[2]);
		if (_networking || !gone.has_value() || *gone == 0 || !Company::IsValidID(*gone - 1)) return false;
		const AutoRestoreBackup<CompanyID> nobody(_current_company, OWNER_NONE);
		PrintResult("bankrupt", Command<Commands::CompanyControl>::Do({DoCommandFlag::Execute}, CompanyCtrlAction::Delete, CompanyID(*gone - 1), CompanyRemoveReason::Bankrupt, ClientID::Invalid, {}));
		ProcessWalkMarks();
		return true;
	}

	if (argv.size() < 3) return false;
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	if (!company.has_value()) return false;
	const ActAs act_as(*company);
	const std::string_view action = argv[2];

	if (action == "engines" && argv.size() == 3) {
		for (const Engine *e : Engine::IterateType(VehicleType::Aircraft)) {
			const AircraftVehicleInfo &info = e->VehInfo<AircraftVehicleInfo>();
			if ((info.subtype & AIR_CTOL) == 0 || !IsEngineBuildable(e->index, VehicleType::Aircraft, _current_company)) continue;
			IConsolePrint(CC_INFO, "engine,{},need {},speed {},range {},seats {}", e->index, GetAircraftRunwayNeed(e->index), info.max_speed, e->GetRange(), info.passenger_capacity);
		}
		return true;
	}

	if (action == "clear" && argv.size() == 5) {
		const std::optional<TileIndex> tile = ConsoleTileArgument(argv[3], argv[4]);
		if (!tile.has_value()) return false;
		PrintResult(action, Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute}, *tile));
		ProcessWalkMarks();
		return true;
	}

	if (action == "water" && argv.size() == 8) {
		const std::optional<TileIndex> start = ConsoleTileArgument(argv[4], argv[5]);
		const std::optional<TileIndex> end = ConsoleTileArgument(argv[6], argv[7]);
		if (!start.has_value() || !end.has_value() || (argv[3] != "canal" && argv[3] != "river")) return false;
		const WaterClass water = argv[3] == "canal" ? WaterClass::Canal : WaterClass::River;
		PrintResult(action, Command<Commands::BuildCanal>::Do({DoCommandFlag::Execute}, *end, *start, water, false));
		ProcessWalkMarks();
		return true;
	}

	if (action == "classic" && (argv.size() == 5 || argv.size() == 6)) {
		const std::optional<TileIndex> tile = ConsoleTileArgument(argv[3], argv[4]);
		const std::optional<uint8_t> type = argv.size() == 6 ? ParseArg<uint8_t>(argv[5]) : std::optional<uint8_t>{AT_SMALL};
		if (!tile.has_value() || !type.has_value()) return false;
		const DoCommandFlags classic_flags{DoCommandFlag::Execute, DoCommandFlag::Auto};
		PrintResult(action, Command<Commands::BuildAirport>::Do(classic_flags, *tile, *type, 0, StationID::Invalid(), false, INVALID_TILE));
		ProcessWalkMarks();
		return true;
	}

	if (action == "small" && argv.size() == 7) {
		const std::optional<TileIndex> tile = ConsoleTileArgument(argv[3], argv[4]);
		const std::optional<uint8_t> runway = ParseArg<uint8_t>(argv[5]);
		const std::optional<DiagDirection> side = NamedArgument<DiagDirection>(SIDE_NAMES, argv[6]);
		if (!tile.has_value() || !runway.has_value() || *runway < MODULAR_RUNWAY_MIN_LENGTH || !side.has_value()) return false;
		const TestAirportBuild built = BuildTestAirport({*tile, *side, *runway});
		if (built.station == StationID::Invalid()) {
			IConsolePrint(CC_ERROR, "airport,small,error,{}", built.error);
			return true;
		}
		IConsolePrint(CC_INFO, "airport,small,ok,station {}", built.station);
		return true;
	}

	if ((action == "depot" || action == "sell" || action == "startstop") && argv.size() == 4) {
		const Aircraft *plane = PlaneArgument(argv[3]);
		if (plane == nullptr) return false;
		if (action == "depot") PrintResult(action, Command<Commands::SendVehicleToDepot>::Do({DoCommandFlag::Execute}, plane->index, {}, {}));
		if (action == "sell") PrintResult(action, Command<Commands::SellVehicle>::Do({DoCommandFlag::Execute}, plane->tile, plane->index, SellVehicleFlags::None, ClientID::Invalid));
		if (action == "startstop") PrintResult(action, Command<Commands::StartStopVehicle>::Do({DoCommandFlag::Execute}, plane->index, false));
		return true;
	}

	if (action == "close" && argv.size() == 4) {
		const std::optional<uint> station = ParseArg<uint>(argv[3]);
		if (!station.has_value()) return false;
		PrintResult(action, Command<Commands::OpenCloseAirport>::Do({DoCommandFlag::Execute}, StationID(*station)));
		return true;
	}

	if (action == "fly" && argv.size() >= 8) {
		const std::optional<TileIndex> hangar = ConsoleTileArgument(argv[3], argv[4]);
		const std::optional<uint> count = ParseArg<uint>(argv[5]);
		const std::optional<uint> first = ParseArg<uint>(argv[6]);
		const std::optional<uint> second = ParseArg<uint>(argv[7]);
		if (!hangar.has_value() || !count.has_value() || !first.has_value() || !second.has_value()) return false;
		if (!Station::IsValidID(*first) || !Station::IsValidID(*second)) return false;

		const std::array<StationID, 2> stops{StationID(*first), StationID(*second)};
		const uint leg_squared = TestLineLegSquared(stops);
		const EngineID plane = argv.size() > 8 ? EngineID(ParseArg<uint>(argv[8]).value_or(UINT16_MAX)) : TestPlane(_current_company, true, leg_squared);
		if (argv.size() <= 8 && plane == EngineID::Invalid()) {
			IConsolePrint(CC_ERROR, "airport,fly,error,no plane on sale flies {} tiles", IntSqrt(leg_squared));
			return true;
		}
		if (!Engine::IsValidID(plane) || !IsEngineBuildable(plane, VehicleType::Aircraft, _current_company)) {
			IConsolePrint(CC_ERROR, "airport,fly,error,no such plane on sale");
			return true;
		}
		BuyTestPlanes(*hangar, *count, stops, plane);
		return true;
	}

	if (argv.size() < 8) return false;
	const std::optional<AirportPiece> kind = NamedArgument<AirportPiece>(PIECE_NAMES, argv[3]);
	const std::optional<TileIndex> start = ConsoleTileArgument(argv[4], argv[5]);
	const std::optional<TileIndex> end = ConsoleTileArgument(argv[6], argv[7]);
	if (!kind.has_value() || !start.has_value() || !end.has_value()) return false;

	/* A half-tile track names the first piece of a diagonal drag. */
	const std::optional<Track> track_given = argv.size() > 8 ? NamedArgument<Track>(TRACK_NAMES, argv[8]) : std::nullopt;
	const Track track = track_given.has_value() && IsHalfTileTrack(*track_given) ? *track_given : INVALID_TRACK;
	if (action == "remove") {
		if (argv.size() > 8 && track == INVALID_TRACK) return false;
		PrintResult(action, Command<Commands::RemoveAirportPieces>::Do({DoCommandFlag::Execute}, *end, *start, *kind, track));
		ProcessWalkMarks();
		return true;
	}
	if (action != "build" && action != "estimate" && action != "post") return false;

	DiagDirection dir = DiagDirection::Invalid;
	if (argv.size() > 8 && argv[8] != "auto" && track == INVALID_TRACK) {
		const std::optional<DiagDirection> given = NamedArgument<DiagDirection>(SIDE_NAMES, argv[8]);
		if (!given.has_value()) return false;
		dir = *given;
	}
	if (dir == DiagDirection::Invalid && *kind == AirportPiece::Terminal) dir = PickTerminalStandSide(*start, *end);

	StationID join = StationID::Invalid();
	if (argv.size() > 9) {
		const std::optional<uint> station = ParseArg<uint>(argv[9]);
		if (argv[9] != "new" && !station.has_value()) return false;
		join = station.has_value() ? StationID(*station) : NEW_STATION;
	}

	if (action == "post") {
		/* Do checks the money against the estimate first, which the toolbar's path skips for this command. A start script runs paused. */
		const AutoRestoreBackup<PauseModes> unpaused(_pause_mode, PauseModes{});
		const bool posted = Command<Commands::BuildAirportPieces>::Post(STR_ERROR_CAN_T_BUILD_AIRPORT_PIECE, CommandCallback::None, *end, *start, *kind, dir, track, join, false, INVALID_TILE);
		IConsolePrint(CC_DEFAULT, "airport,post,{}", posted ? "ok" : "failed");
		ProcessWalkMarks();
		return true;
	}

	const DoCommandFlags flags = action == "build" ? DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto} : DoCommandFlags{DoCommandFlag::Auto};
	PrintResult(action, Command<Commands::BuildAirportPieces>::Do(flags, *end, *start, *kind, dir, track, join, false, INVALID_TILE));
	ProcessWalkMarks();
	return true;
}

void RegisterPeepAirportCommands()
{
	IConsole::CmdRegister("peeps_airport", ConPeepsAirport, ConHookPeepsTest);
}
