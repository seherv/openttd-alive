/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_home.cpp The needs loop's homes: a town short of rides or power empties homes above its founding size and pulls them down, and one served well
 * fills them again (DESIGN.md Needs loop, Building materials and power).
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../house.h"
#include "../newgrf_house.h"
#include "../town.h"
#include "../town_map.h"
#include "../viewport_func.h"

#include <algorithm>
#include <chrono>

#include "../safeguards.h"

/** Peep days an empty home stands before it comes down, while its town still sheds people. A town short of power empties one home this often. */
static constexpr uint8_t EMPTY_HOME_DAYS = 4;
/** Homes weighed for each one a town empties, the least happy of them going, so a town of many homes reads only a few. */
static constexpr uint HOME_SAMPLE = 8;
/** Residents above the founding size that leave a day at a 0% needs share, in permille, so an unfed town loses its growth over a few peep weeks. */
static constexpr uint LEAVE_DAILY_PERMILLE = 50;
/** Residents a town takes back into its empty homes a day, in permille of its residents. */
static constexpr uint REFILL_DAILY_PERMILLE = 50;

bool IsPeepHomeEmpty(TileIndex tile)
{
	return _peep_world.empty_homes.contains(tile);
}

/** Whether the house whose north tile is @p north is drawn grey: an empty home. It reads saved state only, so a joining client draws what the server draws. */
bool IsPeepHouseGrey(TileIndex north)
{
	return IsPeepHomeEmpty(north) || IsPeepCorridorGrey(north);
}

/**
 * Residents a standing house with north tile @p north of type @p hs holds in its town's population: none while the home stands empty, and in a container
 * home those waiting there. What takes a house's population off the town, or recounts it, reads this.
 */
uint PeepHousePopulation(TileIndex north, const HouseSpec *hs)
{
	return IsPeepHomeEmpty(north) ? 0 : PeepHousePlaces(north, hs);
}

uint PeepTownEmptyHomes(TownID town)
{
	auto it = _peep_world.empty_home_towns.find(town);
	return it != _peep_world.empty_home_towns.end() ? it->second : 0;
}

/** Whether food holds back @p town's growth and refills: from its founding size up, while none of its groceries holds food. Without this, an unfed town would grow, starve, grey and come down over and over. */
bool PeepTownWaitsForFood(const Town *town)
{
	return town->cache.population >= town->peep_founding && !PeepTownHasFood(town->index);
}

/** What holds @p town from replacing an old house, in the order the gates are checked: an empty home to fill first, its needs, and from its founding size up food and power. */
static PeepGrowthHold PeepTownRenewHold(const Town *town)
{
	if (!_peep_world.populated) return PeepGrowthHold::None;
	if (_peep_world.empty_home_towns.contains(town->index)) return PeepGrowthHold::EmptyHomes;
	if (PeepRideShare(town->index, PEEP_NEEDS) < PEEP_GROW_NEEDS) return PeepGrowthHold::Needs;
	if (PeepTownWaitsForFood(town)) return PeepGrowthHold::Food;
	if (PeepTownWaitsForPower(town)) return PeepGrowthHold::Power;
	return PeepGrowthHold::None;
}

/** Towns the test console lets start homes past every peep hold. Not saved, so a reloaded save needs the console line again. */
static btree::btree_set<TownID> _growth_test_towns;

void SetPeepGrowthTest(TownID town, bool lifted)
{
	if (lifted) {
		_growth_test_towns.insert(town);
	} else {
		_growth_test_towns.erase(town);
	}
}

bool PeepGrowthTested(TownID town)
{
	return _growth_test_towns.contains(town);
}

/** Drop the test lifts with the world they were set in, so they never reach the next game. */
void ClearPeepGrowthTest()
{
	_growth_test_towns.clear();
}

/** What holds @p town from starting a home: as for renewal, then from its founding size up a full count of building sites. */
PeepGrowthHold PeepTownGrowthHold(const Town *town)
{
	if (PeepGrowthTested(town->index)) return PeepGrowthHold::None;
	const PeepGrowthHold hold = PeepTownRenewHold(town);
	if (hold != PeepGrowthHold::None) return hold;
	return PeepTownSitesFull(town) ? PeepGrowthHold::Sites : PeepGrowthHold::None;
}

/** Whether peeps let @p town replace an old house. */
bool PeepTownMayRenew(const Town *town)
{
	return PeepTownRenewHold(town) == PeepGrowthHold::None;
}

/** Whether peeps let @p town start a home. */
bool PeepTownMayGrow(const Town *town)
{
	return PeepTownGrowthHold(town) == PeepGrowthHold::None;
}

/** Whether the empty home whose north tile is @p north emptied for want of power, not for unmet needs. */
bool PeepHomeEmptiedForPower(TileIndex north)
{
	auto it = _peep_world.empty_homes.find(north);
	return it != _peep_world.empty_homes.end() && it->second.power;
}

/**
 * Set the founding size of every town in @p area, or of @p only, to its residents and those its unfinished houses will hold.
 * World generation and founding leave some houses under construction, and otherwise their residents count as above the founding size.
 */
static void SetFoundingSizes(OrthogonalTileArea area, Town *only)
{
	btree::btree_map<TownID, uint32_t> building;
	for (TileIndex tile : area) {
		if (!IsTileType(tile, TileType::House) || IsHouseCompleted(tile)) continue;
		const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
		/* The north tile holds the house's population. */
		if (hs->building_flags.Any(BUILDING_HAS_1_TILE)) building[GetTownIndex(tile)] += HouseResidents(hs);
	}
	const auto set = [&](Town *town) {
		auto it = building.find(town->index);
		town->peep_founding = town->cache.population + (it != building.end() ? it->second : 0);
	};
	if (only != nullptr) {
		set(only);
		return;
	}
	for (Town *town : Town::Iterate()) set(town);
}

/** Set every town's founding size, once peeps first move in. */
void SetFoundingSizes()
{
	SetFoundingSizes(OrthogonalTileArea(TileIndex{0}, Map::SizeX(), Map::SizeY()), nullptr);
}

/** Set the founding size of @p town, founded mid-game, whose founding built its houses within @p houses. */
void OnPeepTownFounded(Town *town, const OrthogonalTileArea &houses)
{
	if (_peep_world.populated) SetFoundingSizes(houses, town);
}

/** Redraw every tile of the house whose north tile is @p north, which turned grey or got its colours back. */
void MarkHouseDirty(TileIndex north)
{
	for (const TileIndexDiff diff : {TileDiffXY(0, 0), TileDiffXY(1, 0), TileDiffXY(0, 1), TileDiffXY(1, 1)}) {
		const TileIndex tile = north + diff;
		if (!IsValidTile(tile) || !IsTileType(tile, TileType::House)) continue;
		HouseID type = GetHouseType(tile);
		if (tile + GetHouseNorthPart(type) == north) MarkTileDirtyByTile(tile, VMDF_NOT_MAP_MODE);
	}
}

void ForgetEmptyHome(TileIndex tile)
{
	if (_peep_world.empty_homes.erase(tile) == 0) return;
	auto it = _peep_world.empty_home_towns.find(GetTownIndex(tile));
	if (--it->second == 0) _peep_world.empty_home_towns.erase(it);
}

/** The residents a town's home step sent to another town, with that town, for its news once their containers stand. */
static std::vector<std::pair<uint32_t, TownID>> _movers;

/**
 * Every resident of the home at @p tile moves to a container camp in the best town in reach, or with none in reach leaves the map, for want of power when
 * @p power. The home stands empty, drawn grey, until it refills or comes down.
 */
static void EmptyHome(Town *town, TileIndex tile, PeepBuilding &building, bool power)
{
	const std::vector<uint32_t> residents = ListMembers(building.first_resident, &Peep::next_resident);
	const TownID to = PickMoveTown(town, residents);
	if (to != TownID::Invalid()) {
		for (const uint32_t index : residents) _movers.emplace_back(index, to);
		MoveResidentsAway(tile, building, to);
	} else {
		for (const uint32_t index : residents) MoveOut(index);
	}
	building.first_resident = PEEP_NONE;
	building.residents = 0;
	_peep_world.empty_homes[tile] = PeepEmptyHome{0, power};
	_peep_world.empty_home_towns[town->index]++;
	ChangeTownPopulation(town, -static_cast<int>(building.places));
	MarkHouseDirty(tile);
	_peep_trip_stats.homes_emptied++;
	if (power) _peep_trip_stats.homes_emptied_power++;
}

/** Peeps move into the empty home at @p tile again, those waiting in the town's container homes first, the rest new with @p family weighed for its town. Returns its places. */
static uint RefillHome(Town *town, TileIndex tile, const FamilyWeights &family)
{
	ForgetEmptyHome(tile);
	RehouseFromContainers(town, tile, _peep_world.buildings.find(tile)->second);
	/* Taking an emptied container down moves the building map's elements. */
	PeepBuilding &building = _peep_world.buildings.find(tile)->second;
	while (building.residents < building.places) MoveIn(tile, building, family);
	ChangeTownPopulation(town, static_cast<int>(building.places));
	MarkHouseDirty(tile);
	_peep_trip_stats.homes_refilled++;
	return building.places;
}

/** Mean happiness of the residents of @p building, in 256ths so close homes still differ. */
static uint32_t HomeHappiness(const PeepBuilding &building)
{
	uint64_t sum = 0;
	for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) sum += _peep_world.peeps[index].happiness;
	return static_cast<uint32_t>(sum * 256 / building.residents);
}

/** The homes of @p town, empty ones with the peep days they stood empty. Not its container homes, which it sheds apart. */
static void ListTownHomes(TownID town, std::vector<TileIndex> &full, std::vector<std::pair<uint8_t, TileIndex>> &empty)
{
	full.clear();
	empty.clear();
	for (auto it = _peep_world.town_homes.lower_bound({town, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == town; ++it) {
		if (IsContainerHome(it->second) || PeepCorridorPlaces(it->second).has_value()) continue;
		auto home = _peep_world.empty_homes.find(it->second);
		if (home != _peep_world.empty_homes.end()) {
			empty.emplace_back(home->second.days, it->second);
		} else if (_peep_world.buildings.find(it->second)->second.residents > 0) {
			full.push_back(it->second);
		}
	}
}

/**
 * The next home of @p town to empty: the least happy of a sample of @p candidates whose residents keep the town at or above its founding size.
 * Takes it, and any that would take the town under, out of @p candidates. Returns INVALID_TILE when none is left.
 */
static TileIndex PickHomeToEmpty(const Town *town, std::vector<TileIndex> &candidates)
{
	while (!candidates.empty()) {
		size_t pick = 0;
		uint32_t least = UINT32_MAX;
		const bool all = candidates.size() <= HOME_SAMPLE;
		for (uint i = 0; i < (all ? candidates.size() : HOME_SAMPLE); i++) {
			const size_t at = all ? i : _peep_world.random.Next(static_cast<uint32_t>(candidates.size()));
			const uint32_t happiness = HomeHappiness(_peep_world.buildings.find(candidates[at])->second);
			if (happiness < least) {
				least = happiness;
				pick = at;
			}
		}
		const TileIndex tile = candidates[pick];
		candidates[pick] = candidates.back();
		candidates.pop_back();
		if (town->cache.population >= static_cast<uint64_t>(town->peep_founding) + _peep_world.buildings.find(tile)->second.places) return tile;
	}
	return INVALID_TILE;
}

/** @p town, above its founding size with needs met at @p share under #PEEP_LEAVE_NEEDS, empties homes of @p candidates, the least happy of each sample first. */
static void ShedTownHomes(Town *town, uint share, std::vector<TileIndex> &candidates)
{
	const uint64_t above = town->cache.population - town->peep_founding;
	/* In thousandths of a resident, so a town that should lose part of a home a day loses one that often on average. */
	uint64_t budget = above * LEAVE_DAILY_PERMILLE * (PEEP_LEAVE_NEEDS - share) / PEEP_LEAVE_NEEDS;
	/* Residents waiting in container homes are the least happy. */
	budget = ShedTownContainers(town, budget);
	uint smallest = UINT_MAX;
	for (const TileIndex tile : candidates) smallest = std::min<uint>(smallest, _peep_world.buildings.find(tile)->second.places);
	while (budget > 0 && town->cache.population >= static_cast<uint64_t>(town->peep_founding) + smallest) {
		const TileIndex tile = PickHomeToEmpty(town, candidates);
		if (tile == INVALID_TILE) return;
		PeepBuilding &building = _peep_world.buildings.find(tile)->second;
		const uint64_t cost = static_cast<uint64_t>(building.places) * 1000;
		if (budget < cost) {
			if (_peep_world.random.Next(static_cast<uint32_t>(cost)) < budget) EmptyHome(town, tile, building, false);
			return;
		}
		budget -= cost;
		EmptyHome(town, tile, building, false);
	}
}

/**
 * One town's daily home step. Under #PEEP_LEAVE_NEEDS a town above its founding size sheds people, under #PEEP_LEAVE_POWER powered it empties a home
 * whenever none emptied in the last #EMPTY_HOME_DAYS, and while either holds, homes that stood empty #EMPTY_HOME_DAYS come down. From #PEEP_GROW_NEEDS,
 * #PEEP_GROW_POWER powered and with food in its groceries, its empty homes refill, the ones that emptied last first, since they stand past its founding size.
 * Returns whether it emptied a home for want of power.
 */
static bool StepTownHomes(Town *town)
{
	static std::vector<TileIndex> full;
	static std::vector<std::pair<uint8_t, TileIndex>> empty;
	const uint share = PeepRideShare(town->index, PEEP_NEEDS);
	const bool needs_shed = share < PEEP_LEAVE_NEEDS;
	const bool power_shed = PeepTownShedsForPower(town);
	const bool has_empty = _peep_world.empty_home_towns.contains(town->index);
	if (!needs_shed && !power_shed) {
		if (share < PEEP_GROW_NEEDS || !has_empty || PeepTownWaitsForFood(town) || PeepTownWaitsForPower(town)) return false;
		ListTownHomes(town->index, full, empty);
		std::ranges::sort(empty);
		static FamilyWeights weights;
		WeighFamilyTowns(town, weights);
		uint64_t budget = static_cast<uint64_t>(town->cache.population) * REFILL_DAILY_PERMILLE / 1000;
		for (const auto &[days, tile] : empty) {
			const uint places = RefillHome(town, tile, weights);
			if (budget <= places) break;
			budget -= places;
		}
		return false;
	}
	if (!has_empty && town->cache.population <= town->peep_founding) return false;
	ListTownHomes(town->index, full, empty);
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	bool emptied_lately = false;
	for (const auto &[days, tile] : empty) {
		if (days < EMPTY_HOME_DAYS) emptied_lately = true;
		/* A set's minimum lifetime holds here as it does for renewal, so the house stays grey until then. */
		if (days < EMPTY_HOME_DAYS || !CanDeleteHouse(tile) || GetHouseAge(tile) < HouseSpec::Get(GetHouseType(tile))->minimum_life) continue;
		ClearTownHouse(town, tile);
		_peep_trip_stats.homes_demolished++;
	}
	if (town->cache.population <= town->peep_founding) return false;
	bool power_emptied = false;
	if (power_shed && !emptied_lately) {
		/* Residents waiting in container homes are the least happy, so they go first. */
		if (TakeDownOldestContainer(town)) {
			power_emptied = true;
		} else if (const TileIndex tile = PickHomeToEmpty(town, full); tile != INVALID_TILE) {
			EmptyHome(town, tile, _peep_world.buildings.find(tile)->second, true);
			power_emptied = true;
		}
	}
	if (needs_shed) ShedTownHomes(town, share, full);
	return power_emptied;
}

/** Ticks between home steps. Each step takes the towns whose index falls on it, so a day of leaving spreads over the day however many towns lose people. */
static constexpr uint HOME_STEP_TICKS = 270;
static constexpr uint HOME_STEPS = PEEP_TICKS_PER_DAY / HOME_STEP_TICKS;
static_assert(PEEP_TICKS_PER_DAY % HOME_STEP_TICKS == 0);

/**
 * Age every empty home a day at midnight, and give the towns of this step, if @p now starts one, their home step, which closes their groceries' day first,
 * then counts their residents past the shopping walk and sends their Shops, Clinic and power news. Returns a digest of the stock and counts stepped, for the tick's checksum.
 */
uint64_t UpdateTownHomes(ScaledTickCounter now)
{
	ReadTownNews();
	const uint time = static_cast<uint>(now % PEEP_TICKS_PER_DAY);
	if (time == 0) {
		for (auto &[tile, home] : _peep_world.empty_homes) {
			if (home.days < UINT8_MAX) home.days++;
		}
		AgeContainers();
		AgeCorridors();
	}
	if (time % HOME_STEP_TICKS != 0) return 0;
	const auto start = std::chrono::steady_clock::now();
	const uint step = time / HOME_STEP_TICKS;
	uint64_t digest = 0;
	for (Town *town : Town::Iterate()) {
		if (town->index.base() % HOME_STEPS != step) continue;
		digest = MixDigest(digest, StepTownStores(town));
		_movers.clear();
		ForgetMoveSearches();
		bool power_lost_home;
		{
			/* The residents it sheds to another town move into their containers before the next town's step. */
			PeepDisplaceHold hold;
			power_lost_home = StepTownHomes(town);
		}
		/* Only a move someone made is news: with no land for containers there, the movers left the map. */
		const auto housed = std::ranges::find_if(_movers, [&](const auto &mover) {
			const Peep &peep = _peep_world.peeps[mover.first];
			return peep.state != PeepState::Free && peep.home != INVALID_TILE && GetTownIndex(peep.home) == mover.second;
		});
		if (housed != _movers.end()) SendMovingNews(town, Town::Get(housed->second));
		town->peep_far_shoppers = town->cache.population < FAR_SHOPPERS_FOR_GROCERY ? 0 : FindFarShoppers(town->index, nullptr);
		digest = MixDigest(digest, town->peep_far_shoppers);
		SendShopsNews(town);
		SendClinicNews(town);
		SendPowerNews(town, power_lost_home);
	}
	const double elapsed_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
	_peep_tick_stats.homes_total_us += elapsed_us;
	_peep_tick_stats.homes_max_us = std::max(_peep_tick_stats.homes_max_us, elapsed_us);
	_peep_tick_stats.home_steps++;
	return digest;
}

