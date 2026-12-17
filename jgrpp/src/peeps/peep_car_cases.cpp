/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_car_cases.cpp The mishaps of `peeps_cars case`: one per row of the private car blueprint that play does not bring by itself, each done to
 * the first car it fits (docs/design/private-cars.md). `tools/cars/rows.py` reads what came of them from the car trace.
 */

#include "../stdafx.h"
#include "peep_car.h"
#include "peep_internal.h"
#include "peep_world.h"
#include "../cheat_type.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../console_type.h"
#include "../core/backup_type.hpp"
#include "../core/format.hpp"
#include "../house.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../road_map.h"
#include "../roadveh.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../town_map.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "../safeguards.h"

/** Road cleared round a parked car, past the reach of any other kerb. */
static constexpr uint CUT_OFF_TILES = 8;
/** Owners sent on a goods trip at once, and the ticks their starts spread over. */
static constexpr uint ERRAND_OWNERS = 4000;
static constexpr uint ERRAND_SPREAD_TICKS = 1800;

/** Clear the road on @p tile with the bulldozer cheat, so whose it is does not matter. */
static bool ClearRoadTile(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Road)) return false;
	AutoRestoreBackup company(_current_company, CompanyID::Begin());
	AutoRestoreBackup bulldozer(_cheats.magic_bulldozer.value, true);
	return Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute}, tile).Succeeded();
}

/** Clear all road in reach of @p kerb but the tiles vehicles stand on. */
static std::string CutOff(TileIndex kerb)
{
	TileArea area(kerb, 1, 1);
	area.Expand(CUT_OFF_TILES);
	uint cleared = 0;
	uint left = 0;
	for (const TileIndex tile : area) {
		if (!IsTileType(tile, TileType::Road)) continue;
		(ClearRoadTile(tile) ? cleared : left)++;
	}
	return fmt::format("{} road tiles cleared, {} left", cleared, left);
}

/** Take the house @p index lives in down as @p company does, which moves its residents, or as the town does when it renews one, after which they leave. */
static std::string ClearHome(uint32_t index, CompanyID company)
{
	const TileIndex home = _peep_world.peeps[index].home;
	AutoRestoreBackup current(_current_company, company);
	ClearTownHouse(Town::GetByTile(home), home);
	const TileIndex home_after = _peep_world.peeps[index].home;
	if (home_after == INVALID_TILE) return fmt::format("home {} {} gone", TileX(home), TileY(home));
	return fmt::format("home {} {} now {} {}", TileX(home), TileY(home), TileX(home_after), TileY(home_after));
}

/** Send owners with nothing more to do today on a goods trip, so some find their first store short of something and go on to a second. */
static std::string SendOnErrands()
{
	const ScaledTickCounter tomorrow = (PeepToday() + 1) * PEEP_TICKS_PER_DAY;
	uint sent = 0;
	for (uint32_t index = 0; index < _peep_world.peeps.size() && sent < ERRAND_OWNERS; index++) {
		Peep &peep = _peep_world.peeps[index];
		if (peep.state != PeepState::Home || peep.purpose != PeepPurpose::Work || peep.next_event < tomorrow) continue;
		if (!OwnsPeepCar(index) || FindPeepCar(index) != nullptr || IsPeepRosterWorker(peep) || _peep_world.stays.contains(index)) continue;
		UnlinkFromWheel(index);
		peep.purpose = PeepPurpose::Goods;
		WakeAfter(index, 1 + sent % ERRAND_SPREAD_TICKS);
		sent++;
	}
	return fmt::format("{} owners sent", sent);
}

/** The base of some company driver, none while nobody drives. */
static std::optional<TileIndex> AnyDriverBase()
{
	const auto driver = std::ranges::find_if(_peep_world.peeps, [](const Peep &peep) { return peep.state != PeepState::Free && peep.driver; });
	if (driver == _peep_world.peeps.end()) return std::nullopt;
	return driver->work;
}

/** Sell all of @p wanted the store at @p store holds, so the shopper on its way finds none. */
static std::string SellOut(TileIndex store, PeepWares wanted)
{
	PeepCompanyFood found;
	uint shoppers = 0;
	while (BuyWares(store, wanted, found).Any()) shoppers++;
	return fmt::format("{} shoppers emptied its store", shoppers);
}

/** Send @p index, at work with its car parked, to lunch now. Returns whether some place to eat with stock is in walk of the job. */
static bool SendToLunch(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	GroceryWalk any;
	GroceryWalk stocked;
	FindWalkEateries(peep.work, PEEP_WALK_TILES, any, stocked);
	if (stocked.tile == INVALID_TILE || stocked.tile == peep.work) return false;
	UnlinkFromWheel(index);
	peep.target = peep.work;
	WakeAfter(index, 1);
	return true;
}

/** Do the mishap of @p row to @p peep and its @p car, and say what was done. None when the car does not fit the row. */
static std::optional<std::string> DoCarCase(std::string_view row, uint32_t index, PeepCar &car)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.home == INVALID_TILE) return std::nullopt;
	const bool homeward = peep.target == peep.home;
	const bool drives_out = car.phase == PeepCarPhase::Driving && !homeward;
	const bool visits = car.phase == PeepCarPhase::Parked && (peep.state == PeepState::AtWork || peep.state == PeepState::Visiting);
	const bool at_place = visits && DistanceManhattan(peep.place, peep.home) > SHOP_WALK_TILES;
	if (row == "11b" && drives_out && peep.purpose == PeepPurpose::Goods) {
		const auto errand = _peep_world.errands.find(index);
		if (errand == _peep_world.errands.end()) return std::nullopt;
		return SellOut(peep.target, errand->second);
	}
	if (row == "13" && at_place && peep.state == PeepState::AtWork && peep.place == peep.work && !peep.night_shift && !IsPeepRosterWorker(peep)) {
		if (!SendToLunch(index)) return std::nullopt;
		return "sent to lunch";
	}
	if (row == "25" && drives_out) {
		const TileIndex end = car.to;
		if (!ClearRoadTile(end)) return std::nullopt;
		return fmt::format("cleared its end kerb {} {}", TileX(end), TileY(end));
	}
	if (row == "26" && drives_out) {
		car.since = 0;
		return "drives since the dawn of time";
	}
	if (row == "27c" && drives_out) {
		RetirePeepVan(RoadVehicle::Get(car.vehicle), "flooded");
		return "flooded its tile";
	}
	if (row == "27" && drives_out) {
		delete RoadVehicle::Get(car.vehicle);
		return "deleted its vehicle";
	}
	if (row == "28" && at_place) return CutOff(car.kerb);
	if (row == "28b" && at_place) {
		const TileIndex kerb = car.kerb;
		if (!ClearRoadTile(kerb)) return std::nullopt;
		return fmt::format("cleared its kerb {} {}", TileX(kerb), TileY(kerb));
	}
	if (row == "29" && drives_out && peep.purpose == PeepPurpose::Work && peep.work != INVALID_TILE) {
		EndJob(index);
		return "fired";
	}
	if (row == "30" && drives_out && IsTileType(peep.home, TileType::House)) return ClearHome(index, OWNER_TOWN);
	if (row == "31" && drives_out && IsTileType(peep.home, TileType::House)) return ClearHome(index, OWNER_NONE);
	if (row == "31b" && car.phase == PeepCarPhase::Driving && homeward && IsTileType(peep.home, TileType::House)) return ClearHome(index, OWNER_NONE);
	if (row == "32" && at_place && peep.purpose != PeepPurpose::Work) {
		const std::optional<TileIndex> base = AnyDriverBase();
		if (!base.has_value()) return std::nullopt;
		AssignDriver(index, *base);
		return fmt::format("hired at base {} {}", TileX(*base), TileY(*base));
	}
	return std::nullopt;
}

/** Print how many cars on the road wear silver before, while and after the first company turns grey. */
static void RunPaintCase()
{
	Company *company = *Company::Iterate().begin();
	auto count_silver = []() {
		return std::ranges::count_if(_peep_world.car_drivers, [](const auto &entry) { return PeepCarPaint(RoadVehicle::Get(entry.first)) == CarPaint::Silver; });
	};
	const auto before = count_silver();
	const Colours colour = company->colour;
	company->colour = Colours::Grey;
	const auto during = count_silver();
	company->colour = colour;
	IConsolePrint(CC_INFO, "carcase,{},35,-,silver {} of {}, {} with a grey company, {} after", _state_ticks.base(), before, _peep_world.car_drivers.size(), during, count_silver());
}

/** Bring @p row of the blueprint on the first car it fits that no other row took, and print which. */
void RunPeepCarCase(std::string_view row)
{
	if (row == "35") {
		RunPaintCase();
		return;
	}
	if (row == "11") {
		IConsolePrint(CC_INFO, "carcase,{},{},-,{}", _state_ticks.base(), row, SendOnErrands());
		return;
	}
	static btree::btree_set<uint32_t> taken;
	std::vector<uint32_t> owners;
	for (const auto &[peep, car] : _peep_world.cars) {
		if (!taken.contains(peep)) owners.push_back(peep);
	}
	for (const uint32_t peep : owners) {
		const auto car = _peep_world.cars.find(peep);
		if (car == _peep_world.cars.end()) continue;
		const std::optional<std::string> done = DoCarCase(row, peep, car->second);
		if (!done.has_value()) continue;
		taken.insert(peep);
		IConsolePrint(CC_INFO, "carcase,{},{},{},{}", _state_ticks.base(), row, peep, *done);
		return;
	}
	IConsolePrint(CC_ERROR, "carcase,{},{},-,no car fits", _state_ticks.base(), row);
}
