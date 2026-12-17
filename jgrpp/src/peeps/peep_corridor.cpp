/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_corridor.cpp Corridor orders (DESIGN.md Corridor deal). Buy land on a house pays its town to rehouse the residents as it grows, then clear
 * the house into the company's owned land.
 */

#include "../stdafx.h"
#include "peep_corridor.h"
#include "peep_internal.h"
#include "peep_town.h"
#include "../bridge_map.h"
#include "../cheat_type.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../house.h"
#include "../newgrf_house.h"
#include "../newgrf_object.h"
#include "../object.h"
#include "../object_base.h"
#include "../object_cmd.h"
#include "../object_type.h"
#include "../tilearea_type.h"
#include "../town.h"
#include "../town_map.h"
#include "../viewport_func.h"
#include "../window_func.h"

#include "table/strings.h"

#include <algorithm>

#include "../safeguards.h"

/** Peep days an emptied corridor house stands grey before the town clears it, so the player sees it go. */
static constexpr uint16_t CORRIDOR_GREY_DAYS = 2;
/** Ticks a new house takes to build at day length 1: 24 construction steps, one per tile loop visit every 256 ticks. */
static constexpr uint64_t HOUSE_BUILD_TICKS = 24 * 256;

/** Set while the town clears an emptied corridor house, so its removal counts as done, not as an order item lost. */
static bool _corridor_clearing = false;

/** Erase each entry of btree map @p map that @p remove picks, since std::erase_if takes no btree. */
template <typename Map, typename Pred>
static void EraseIf(Map &map, Pred remove)
{
	for (auto it = map.begin(); it != map.end();) {
		it = remove(*it) ? map.erase(it) : std::next(it);
	}
}

static TileIndex HouseNorth(TileIndex tile)
{
	HouseID house = GetHouseType(tile);
	return tile + GetHouseNorthPart(house);
}

/** The bit of @p tile in its house's #PeepCorridorHouse::tiles. */
static uint8_t HouseTileBit(TileIndex north, TileIndex tile)
{
	const uint dx = TileX(tile) - TileX(north);
	const uint dy = TileY(tile) - TileY(north);
	return static_cast<uint8_t>(1U << (dy * 2 + dx));
}

static TileIndex HouseTileOfBit(TileIndex north, uint bit)
{
	return north + TileDiffXY(bit & 1, bit >> 1);
}

/** The tile bits the house at @p north covers. */
static uint8_t HouseFootprintBits(TileIndex north)
{
	const BuildingFlags size = HouseSpec::Get(GetHouseType(north))->building_flags;
	uint8_t bits = 1;
	if (size.Any(BUILDING_2_TILES_X)) bits |= 1 << 1;
	if (size.Any(BUILDING_2_TILES_Y)) bits |= 1 << 2;
	if (size.Any(BUILDING_HAS_4_TILES)) bits |= 1 << 3;
	return bits;
}

bool IsPeepCorridorHouse(TileIndex tile)
{
	if (_peep_world.corridor_houses.empty() || !IsTileType(tile, TileType::House)) return false;
	return _peep_world.corridor_houses.contains(HouseNorth(tile));
}

/** Rebuild the outline tiles and redraw the tiles that join or leave them. */
static void RebuildCorridorTiles()
{
	std::vector<std::pair<TileIndex, CompanyID>> tiles;
	for (const auto &[north, house] : _peep_world.corridor_houses) {
		for (uint bit = 0; bit < 4; bit++) {
			if (HasBit(house.tiles, bit)) tiles.emplace_back(HouseTileOfBit(north, bit), house.company);
		}
	}
	for (const auto &[tile, order] : _peep_world.corridor_cleared) tiles.emplace_back(tile, order.second);
	std::ranges::sort(tiles);
	for (const auto &[tile, company] : _peep_world.corridor_tiles) MarkTileDirtyByTile(tile);
	for (const auto &[tile, company] : tiles) MarkTileDirtyByTile(tile);
	_peep_world.corridor_tiles = std::move(tiles);
}

std::span<const std::pair<TileIndex, CompanyID>> PeepCorridorTiles()
{
	return _peep_world.corridor_tiles;
}

/** Whether @p company has houses of @p town still ordered cleared. */
static bool OrderHasHouses(TownID town, CompanyID company)
{
	for (const auto &[north, house] : _peep_world.corridor_houses) {
		if (house.company == company && GetTownIndex(north) == town) return true;
	}
	return false;
}

/** End the order of @p company with @p town: its row goes, and its cleared land leaves the outline. */
static void EndCorridorOrder(TownID town, CompanyID company)
{
	_peep_world.corridor_orders.erase({town, company});
	EraseIf(_peep_world.corridor_cleared, [&](const auto &entry) { return entry.second == std::pair(town, company); });
	InvalidateWindowData(WindowClass::TownView, town);
}

/** Why a company can't put the house on @p tile in a corridor order, or success. Reads only, so the drag tooltip asks it too. */
static CommandCost CheckCorridorHouse(TileIndex tile, CompanyID company)
{
	const HouseSpec *north_spec = HouseSpec::Get(GetHouseType(HouseNorth(tile)));
	const bool rated_protected = north_spec->remove_rating_decrease > RATING_MAXIMUM && !_cheats.magic_bulldozer.value;
	/* Refused where the company's bulldozer is refused, so a human company may buy a house that towns are barred from removing. */
	if (!CanDeleteHouse(tile) || rated_protected) {
		return CommandCost(STR_ERROR_BUILDING_IS_PROTECTED);
	}
	if (IsBridgeAbove(tile)) return CommandCost(STR_ERROR_MUST_DEMOLISH_BRIDGE_FIRST);
	const TileIndex north = HouseNorth(tile);
	if (IsContainerHome(north)) return CommandCost(STR_ERROR_CORRIDOR_CONTAINER);
	const auto it = _peep_world.corridor_houses.find(north);
	if (it == _peep_world.corridor_houses.end()) return CommandCost();
	if (it->second.company != company) return CommandCost(STR_ERROR_CORRIDOR_OTHER_COMPANY);
	if ((it->second.tiles & HouseTileBit(north, tile)) != 0) return CommandCost(STR_ERROR_CORRIDOR_ALREADY_ORDERED);
	return CommandCost();
}

/** Whether the house at @p north has nobody to rehouse, so buying it clears it at once: still being built, or an empty home. */
static bool ClearsAtOnce(TileIndex north)
{
	if (!IsHouseCompleted(north) || IsPeepHomeEmpty(north)) return true;
	const auto it = _peep_world.buildings.find(north);
	return it == _peep_world.buildings.end() || it->second.residents == 0;
}

bool IsPeepCorridorWorkplace(TileIndex tile)
{
	if (!_peep_world.populated) return false;
	const TileIndex north = HouseNorth(tile);
	if (!IsHouseCompleted(north) || _peep_world.corridor_houses.contains(north)) return false;
	const auto it = _peep_world.buildings.find(north);
	return it != _peep_world.buildings.end() && it->second.residents == 0 && it->second.jobs > 0;
}

/**
 * Buy land on the house tile @p tile for the current company, which pays the house's removal once and @p land for each of its tiles bought. A house
 * with residents joins the company's corridor order with its town, and an empty home or a house still being built is cleared at once. Neither costs
 * rating. A workplace nobody lives in never comes here (#IsPeepCorridorWorkplace).
 */
CommandCost BuyPeepCorridorHouse(DoCommandFlags flags, TileIndex tile, Money land)
{
	const CompanyID company = _current_company;
	if (CommandCost ret = CheckCorridorHouse(tile, company); ret.Failed()) return ret;
	const TileIndex north = HouseNorth(tile);
	const uint8_t bit = HouseTileBit(north, tile);
	const auto ordered = _peep_world.corridor_houses.find(north);
	/* The north tile's spec, since the other tiles' specs carry no population. */
	const HouseSpec *hs = HouseSpec::Get(GetHouseType(north));
	CommandCost cost(ExpensesType::Construction, land);
	if (ordered == _peep_world.corridor_houses.end()) cost.AddCost(CompanyHouseRemovalCost(company, north, hs->GetRemovalCost()));
	if (!flags.Test(DoCommandFlag::Execute)) return cost;

	Town *town = Town::GetByTile(north);
	if (ordered != _peep_world.corridor_houses.end()) {
		ordered->second.tiles |= bit;
		ordered->second.price += cost.GetCost();
		RebuildCorridorTiles();
		return cost;
	}
	if (!_peep_world.populated || ClearsAtOnce(north)) {
		{
			AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
			ClearTownHouse(town, north);
		}
		BuildObject(OBJECT_OWNED_LAND, tile, company);
		return cost;
	}
	PeepBuilding &building = _peep_world.buildings.find(north)->second;
	const uint before = PeepHousePopulation(north, hs);
	PeepCorridorHouse &house = _peep_world.corridor_houses[north];
	house = PeepCorridorHouse{company, bit, static_cast<uint16_t>(building.residents), 0, cost.GetCost()};
	building.places = house.residents;
	_peep_world.town_corridor.emplace(town->index, north);
	_peep_world.corridor_orders.try_emplace({town->index, company}, 0);
	ChangeTownPopulation(town, static_cast<int>(house.residents) - static_cast<int>(before));
	MarkHouseDirty(north);
	RebuildCorridorTiles();
	InvalidateWindowData(WindowClass::TownView, town->index);
	return cost;
}

std::optional<uint> PeepCorridorPlaces(TileIndex north)
{
	if (_peep_world.corridor_houses.empty()) return std::nullopt;
	const auto it = _peep_world.corridor_houses.find(north);
	if (it == _peep_world.corridor_houses.end()) return std::nullopt;
	return it->second.residents;
}

bool IsPeepCorridorGrey(TileIndex north)
{
	const auto it = _peep_world.corridor_houses.find(north);
	return it != _peep_world.corridor_houses.end() && it->second.residents == 0;
}

bool PeepTownOwesCorridor(TownID town)
{
	const auto it = _peep_world.town_corridor.lower_bound({town, TileIndex{0}});
	return it != _peep_world.town_corridor.end() && it->first == town;
}

uint PeepTownCorridorResidents(TownID town)
{
	uint residents = 0;
	for (auto it = _peep_world.town_corridor.lower_bound({town, TileIndex{0}}); it != _peep_world.town_corridor.end() && it->first == town; ++it) {
		residents += _peep_world.corridor_houses.find(it->second)->second.residents;
	}
	return residents;
}

/** The emptied corridor house at @p north leaves the town's homes. A house with jobs stays a workplace, as a load registers it. */
static void RetireCorridorHome(TileIndex north)
{
	const auto it = _peep_world.buildings.find(north);
	if (it == _peep_world.buildings.end()) return;
	if (it->second.jobs == 0) {
		UnregisterBuilding(it);
		return;
	}
	_peep_world.town_homes.erase({GetTownIndex(north), north});
}

/**
 * The new home at @p home of @p town, @p building, takes residents of the town's corridor houses with places left after the containers, from the
 * houses ordered longest ago. A house it empties turns grey.
 */
void RehouseFromCorridor(Town *town, TileIndex home, PeepBuilding &building)
{
	if (!PeepTownOwesCorridor(town->index)) return;
	std::vector<std::pair<int, TileIndex>> listed;
	for (auto it = _peep_world.town_corridor.lower_bound({town->index, TileIndex{0}}); it != _peep_world.town_corridor.end() && it->first == town->index; ++it) {
		listed.emplace_back(-static_cast<int>(_peep_world.corridor_houses.find(it->second)->second.days), it->second);
	}
	std::ranges::sort(listed);
	std::vector<TileIndex> emptied;
	for (const auto &[days, tile] : listed) {
		if (building.residents >= building.places) break;
		PeepCorridorHouse &house = _peep_world.corridor_houses.find(tile)->second;
		PeepBuilding &old_home = _peep_world.buildings.find(tile)->second;
		const std::vector<uint32_t> waiting = ListMembers(old_home.first_resident, &Peep::next_resident);
		const uint take = std::min<uint>(building.places - building.residents, static_cast<uint>(waiting.size()));
		for (uint i = 0; i < take; i++) {
			Unlink(old_home.first_resident, waiting[i], &Peep::next_resident);
			LinkIntoHome(waiting[i], tile, home, building);
		}
		house.residents -= take;
		old_home.places -= take;
		old_home.residents -= take;
		ChangeTownPopulation(town, -static_cast<int>(take));
		_peep_trip_stats.corridor_rehoused += take;
		if (old_home.residents > 0) continue;
		house.residents = 0;
		house.days = 0;
		_peep_world.town_corridor.erase({town->index, tile});
		MarkHouseDirty(tile);
		emptied.push_back(tile);
	}
	/* Unregistering erases from the building map, which the references above point into. */
	for (const TileIndex tile : emptied) RetireCorridorHome(tile);
	if (!emptied.empty()) InvalidateWindowData(WindowClass::TownView, town->index);
}

/** The town clears the emptied corridor house at @p north, and the tiles the company bought become its owned land. */
static void ClearCorridorHouse(TileIndex north)
{
	const PeepCorridorHouse house = _peep_world.corridor_houses.find(north)->second;
	/* A record loaded over a house a set change shrank names tiles that were never the house's. */
	const uint8_t bought = house.tiles & HouseFootprintBits(north);
	Town *town = Town::GetByTile(north);
	{
		AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
		AutoRestoreBackup clearing(_corridor_clearing, true);
		ClearTownHouse(town, north);
	}
	for (uint bit = 0; bit < 4; bit++) {
		if (!HasBit(bought, bit)) continue;
		const TileIndex tile = HouseTileOfBit(north, bit);
		/* A bridge built over it since keeps the tile bare, as owned land can't go under one. */
		if (!IsTileType(tile, TileType::Clear) || IsBridgeAbove(tile) || !Object::CanAllocateItem()) continue;
		BuildObject(OBJECT_OWNED_LAND, tile, house.company);
		_peep_world.corridor_cleared[tile] = {town->index, house.company};
	}
	_peep_trip_stats.corridor_cleared++;
	if (!OrderHasHouses(town->index, house.company)) EndCorridorOrder(town->index, house.company);
	RebuildCorridorTiles();
	InvalidateWindowData(WindowClass::TownView, town->index);
}

/** Age every corridor house a peep day at midnight. One that stood empty #CORRIDOR_GREY_DAYS comes down. */
void AgeCorridors()
{
	std::vector<TileIndex> emptied;
	for (auto &[north, house] : _peep_world.corridor_houses) {
		if (house.days < UINT16_MAX) house.days++;
		if (house.residents == 0 && house.days >= CORRIDOR_GREY_DAYS) emptied.push_back(north);
	}
	for (const TileIndex north : emptied) ClearCorridorHouse(north);
}

bool ClearGreyCorridorHouse(TileIndex north)
{
	if (!IsPeepCorridorGrey(north)) return false;
	ClearCorridorHouse(north);
	return true;
}

/**
 * The house at @p north is coming down. When it was in a corridor order and someone other than the payer took it down before the town did, the payer
 * gets its price back. The residents left go as from any house its remover clears.
 */
void OnCorridorHouseRemoved(TileIndex north)
{
	const auto it = _peep_world.corridor_houses.find(north);
	if (it == _peep_world.corridor_houses.end()) return;
	const PeepCorridorHouse house = it->second;
	const TownID town = GetTownIndex(north);
	_peep_world.corridor_houses.erase(it);
	_peep_world.town_corridor.erase({town, north});
	if (_corridor_clearing) {
		_peep_world.corridor_orders[{town, house.company}]++;
		return;
	}
	if (_current_company != house.company) SubtractMoneyFromCompany(house.company, CommandCost(ExpensesType::Construction, -house.price));
	if (!OrderHasHouses(town, house.company)) EndCorridorOrder(town, house.company);
	RebuildCorridorTiles();
	InvalidateWindowData(WindowClass::TownView, town);
}

/** The corridor house at @p north leaves its order uncleared: it is a home again, refilled to its places, or an empty home when it has nobody left. */
static void RestoreCorridorHouse(TileIndex north)
{
	_peep_world.corridor_houses.erase(north);
	const TownID town_id = GetTownIndex(north);
	_peep_world.town_corridor.erase({town_id, north});
	Town *town = Town::Get(town_id);
	const HouseSpec *hs = HouseSpec::Get(GetHouseType(north));
	const uint places = HouseResidents(hs);
	auto it = _peep_world.buildings.find(north);
	if (it == _peep_world.buildings.end()) {
		RegisterHouse(north);
		it = _peep_world.buildings.find(north);
	}
	MarkHouseDirty(north);
	if (it == _peep_world.buildings.end() || places == 0) return;
	PeepBuilding &building = it->second;
	building.places = places;
	_peep_world.town_homes.emplace(town_id, north);
	if (building.residents == 0) {
		/* As a home the needs loop emptied: the town took its population off, and it refills once the town may grow. */
		_peep_world.empty_homes[north] = PeepEmptyHome{0, false};
		_peep_world.empty_home_towns[town_id]++;
		return;
	}
	const uint missing = places - std::min<uint>(places, building.residents);
	static FamilyWeights weights;
	if (missing > 0) WeighFamilyTowns(town, weights);
	while (building.residents < building.places) MoveIn(north, building, weights);
	ChangeTownPopulation(town, static_cast<int>(missing));
}

/** The houses of the order of @p company with @p town, by north tile. */
static std::vector<TileIndex> OrderHouses(TownID town, CompanyID company)
{
	std::vector<TileIndex> houses;
	for (const auto &[north, house] : _peep_world.corridor_houses) {
		if (house.company == company && GetTownIndex(north) == town) houses.push_back(north);
	}
	return houses;
}

/**
 * Cancel the current company's corridor order with @p town. The houses not cleared yet stay with their residents, and their price comes back.
 * @param flags Type of operation.
 * @param town The town of the order.
 * @return The refund as a negative cost, or an error.
 */
CommandCost CmdCancelCorridor(DoCommandFlags flags, TownID town)
{
	if (!Town::IsValidID(town) || !Company::IsValidID(_current_company)) return CMD_ERROR;
	const CompanyID company = _current_company;
	if (!_peep_world.corridor_orders.contains({town, company})) return CommandCost(STR_ERROR_CORRIDOR_NO_ORDER);
	const std::vector<TileIndex> houses = OrderHouses(town, company);
	Money refund = 0;
	for (const TileIndex north : houses) refund += _peep_world.corridor_houses.find(north)->second.price;
	if (!flags.Test(DoCommandFlag::Execute)) return CommandCost(ExpensesType::Construction, -refund);
	for (const TileIndex north : houses) RestoreCorridorHouse(north);
	EndCorridorOrder(town, company);
	RebuildCorridorTiles();
	return CommandCost(ExpensesType::Construction, -refund);
}

/**
 * @p company went. With a @p successor that bought it, its orders run on as the successor's. Without one they end with no refund, and the houses not
 * cleared yet stay homes.
 */
void ForgetCorridorCompany(CompanyID company, CompanyID successor)
{
	if (successor == INVALID_OWNER) {
		std::vector<TileIndex> houses;
		for (const auto &[north, house] : _peep_world.corridor_houses) {
			if (house.company == company) houses.push_back(north);
		}
		for (const TileIndex north : houses) RestoreCorridorHouse(north);
		EraseIf(_peep_world.corridor_orders, [&](const auto &entry) { return entry.first.second == company; });
		EraseIf(_peep_world.corridor_cleared, [&](const auto &entry) { return entry.second.second == company; });
	} else {
		for (auto &[north, house] : _peep_world.corridor_houses) {
			if (house.company == company) house.company = successor;
		}
		std::vector<std::pair<TownID, uint16_t>> handed;
		for (const auto &[order, cleared] : _peep_world.corridor_orders) {
			if (order.second == company) handed.emplace_back(order.first, cleared);
		}
		for (const auto &[town, cleared] : handed) {
			_peep_world.corridor_orders.erase({town, company});
			_peep_world.corridor_orders[{town, successor}] += cleared;
		}
		for (auto &[tile, order] : _peep_world.corridor_cleared) {
			if (order.second == company) order.second = successor;
		}
	}
	RebuildCorridorTiles();
	InvalidateWindowClassesData(WindowClass::TownView);
}

/**
 * Drop each loaded corridor house that is no longer a finished house of a valid company, as after a change of house sets, and rebuild what the save
 * leaves out. Runs before the houses register, since a corridor house's places come from its record.
 */
void AfterLoadCorridors()
{
	_peep_world.town_corridor.clear();
	for (auto it = _peep_world.corridor_houses.begin(); it != _peep_world.corridor_houses.end();) {
		const TileIndex north = it->first;
		const bool standing = IsTileType(north, TileType::House) && IsHouseCompleted(north) && HouseNorth(north) == north;
		if (!standing || !Company::IsValidID(it->second.company)) {
			it = _peep_world.corridor_houses.erase(it);
			continue;
		}
		if (it->second.residents > 0) _peep_world.town_corridor.emplace(GetTownIndex(north), north);
		++it;
	}
	EraseIf(_peep_world.corridor_orders, [](const auto &entry) { return !OrderHasHouses(entry.first.first, entry.first.second); });
	EraseIf(_peep_world.corridor_cleared, [](const auto &entry) { return !_peep_world.corridor_orders.contains(entry.second); });
	/* The tiles listed before the load can lie off this map. */
	_peep_world.corridor_tiles.clear();
	RebuildCorridorTiles();
}

std::vector<PeepCorridorRow> PeepCorridorRows(TownID town)
{
	std::vector<PeepCorridorRow> rows;
	const Town *t = Town::Get(town);
	const bool waits = !t->flags.Test(TownFlag::IsGrowing) || !PeepTownMayGrow(t);
	for (const auto &[order, cleared] : _peep_world.corridor_orders) {
		if (order.first != town) continue;
		PeepCorridorRow row{order.second, cleared, cleared, 0, 0, false};
		for (const auto &[north, house] : _peep_world.corridor_houses) {
			if (house.company != order.second || GetTownIndex(north) != town) continue;
			row.homes++;
			row.residents += house.residents;
			row.refund += house.price;
		}
		row.waits = waits && row.residents > 0;
		rows.push_back(row);
	}
	return rows;
}

/**
 * About how many months @p town takes to rehouse @p people more than it owes now and clear the last of their houses: its growth at the rehouse
 * speedup, then one house build, as a 1971 test town rehoused 180 people in about that. A town short of builders' materials past its founding size
 * takes longer, since its site cap holds back the builds.
 */
static uint CorridorMonths(const Town *town, uint people)
{
	if (people == 0) return 0;
	const uint owed = PeepTownOwedHomes(town->index) + people;
	const uint per_house = std::max<uint>(1, town->cache.population / std::max<uint>(1, town->cache.num_houses));
	const uint64_t houses = CeilDiv(owed, per_house);
	const uint64_t day_length = DayLengthFactor();
	const uint64_t growth_ticks = houses * (static_cast<uint64_t>(town->growth_rate) + 1) / PEEP_REHOUSE_GROWTH_SPEEDUP * day_length;
	const uint64_t ticks = growth_ticks + HOUSE_BUILD_TICKS * day_length + CORRIDOR_GREY_DAYS * PEEP_TICKS_PER_DAY;
	const uint64_t month_ticks = 30ULL * DAY_TICKS * day_length;
	return static_cast<uint>(std::max<uint64_t>(1, CeilDiv(ticks, month_ticks)));
}

PeepCorridorDrag EstimatePeepCorridor(TileIndex start, TileIndex end, bool diagonal, CompanyID company)
{
	PeepCorridorDrag drag;
	if (!Company::IsValidID(company) || _settings_game.construction.purchase_land_permitted == 0) return drag;
	const Money land = ObjectSpec::Get(OBJECT_OWNED_LAND)->GetBuildCost();
	const DoCommandFlags test_flags = CommandFlagsToDCFlags(GetCommandFlags<Commands::BuildObject>());
	/* The drag buys no more tiles than its land limit allows, as Buy land stops there too. */
	uint limit = GB(Company::Get(company)->purchase_land_limit, 16, 16);
	AutoRestoreBackup cur_company(_current_company, company);
	FarmDragTake fields(end, start, diagonal, {});
	fields.PriceApart();
	btree::btree_set<IndustryID> farms_reached;
	btree::btree_set<TileIndex> houses_seen;
	btree::btree_set<TileIndex> workplaces_bought;
	btree::btree_map<TownID, PeepCorridorEstimate> towns;
	/* From the end, as #CmdPurchaseLandArea walks, so the land limit cuts the drag at the same tile and the buy bulldozes each workplace from the tile priced first. */
	for (OrthogonalOrDiagonalTileIterator iter(end, start, diagonal); *iter != INVALID_TILE && limit > 0; ++iter) {
		const TileIndex tile = *iter;
		const bool house = IsTileType(tile, TileType::House);
		if (house && IsPeepCorridorWorkplace(tile) && workplaces_bought.contains(HouseNorth(tile))) {
			/* The buy of its first tile in the drag bulldozed the building and left bare grass that costs only the land. */
			if (IsBridgeAbove(tile)) continue;
			drag.open_tiles++;
			drag.open_price += land;
			limit--;
			continue;
		}
		if (!house || IsPeepCorridorWorkplace(tile)) {
			/* Asked of the command, since trees, rough land, the objects a company may clear and the bulldozed workplaces each cost their own. */
			const CommandCost open = Command<Commands::BuildObject>::Do(test_flags, tile, OBJECT_OWNED_LAND, 0);
			if (open.Failed()) continue;
			if (house) workplaces_bought.insert(HouseNorth(tile));
			if (const Industry *farm = GetLivingFarm(tile); farm != nullptr) farms_reached.insert(farm->index);
			drag.open_tiles++;
			drag.open_price += open.GetCost();
			limit--;
			continue;
		}
		if (CheckCorridorHouse(tile, company).Failed()) continue;
		limit--;
		const TileIndex north = HouseNorth(tile);
		const TownID town = GetTownIndex(north);
		PeepCorridorEstimate &estimate = towns.try_emplace(town, PeepCorridorEstimate{town, 0, 0, 0, 0, 0, false}).first->second;
		estimate.price += land;
		if (_peep_world.corridor_houses.contains(north) || !houses_seen.insert(north).second) continue;
		estimate.price += CompanyHouseRemovalCost(company, north, HouseSpec::Get(GetHouseType(north))->GetRemovalCost());
		if (!_peep_world.populated || ClearsAtOnce(north)) {
			estimate.at_once++;
			continue;
		}
		estimate.homes++;
		estimate.people += _peep_world.buildings.find(north)->second.residents;
	}
	for (auto &[town, estimate] : towns) {
		const Town *t = Town::Get(town);
		estimate.months = CorridorMonths(t, estimate.people);
		estimate.waits = estimate.people > 0 && (!t->flags.Test(TownFlag::IsGrowing) || !PeepTownMayGrow(t));
		drag.towns.push_back(estimate);
	}
	/* The buy of a farm's first field takes its whole loss, so a farm the land limit stops the drag short of loses nothing. */
	for (const FarmDragLoss &loss : fields.Losses()) {
		if (farms_reached.contains(loss.farm)) drag.farms.push_back(loss);
	}
	return drag;
}
