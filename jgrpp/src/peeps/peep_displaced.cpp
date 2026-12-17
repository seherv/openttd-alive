/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_displaced.cpp Residents a company or their town cleared out of their homes, and those a shedding town sends to another. The town they wait
 * in puts up container homes at its edge and rehouses them as it builds, and a company that cleared them owes the town rating while they wait
 * (DESIGN.md Displaced residents, Moving house).
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../cheat_type.h"
#include "../clear_map.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../core/backup_type.hpp"
#include "../house.h"
#include "../newgrf_house.h"
#include "../road_map.h"
#include "../town.h"
#include "../town_map.h"
#include "peep_town.h"

#include <algorithm>

#include "../safeguards.h"

/** Peep days residents wait in container homes before they give up and leave the map. */
static constexpr uint8_t CONTAINER_WAIT_DAYS = 30;
/** Tiles past the town's outer zone a container block can start, so a town whose edge is built up still finds land beside it. */
static constexpr uint CONTAINER_EDGE_MARGIN = 2;
/** A town too small to have an outer zone yet looks this far from its centre for container land. */
static constexpr uint CONTAINER_MIN_REACH = 6;

/** Residents waiting for a container home, with the home each one lost, so a trip headed there heads for the container instead. */
struct DisplacedBatch {
	TownID town;
	CompanyID company; ///< Company that owes the town for them, Invalid when none.
	uint8_t days;      ///< Peep days they waited already, from a container cleared again.
	bool charge;       ///< Whether the company is yet to be charged for them.
	int32_t debt;      ///< Rating the company already owes for them, in 256ths of a point.
	std::vector<std::pair<uint32_t, TileIndex>> peeps;
};

static std::vector<DisplacedBatch> _displaced_batches;
static uint _displace_hold_depth = 0;
static uint _town_clearing_depth = 0;

uint PeepHousePlaces(TileIndex north, const HouseSpec *hs)
{
	if (const std::optional<uint> corridor = PeepCorridorPlaces(north); corridor.has_value()) return *corridor;
	if (!IsPeepContainerHouse(hs->Index())) return HouseResidents(hs);
	auto it = _peep_world.containers.find(north);
	return it != _peep_world.containers.end() ? it->second.occupants : 0;
}

bool IsContainerHome(TileIndex tile)
{
	return _peep_world.containers.contains(tile);
}

uint PeepTownContainerOccupants(TownID town)
{
	uint occupants = 0;
	for (auto it = _peep_world.town_containers.lower_bound({town, TileIndex{0}}); it != _peep_world.town_containers.end() && it->first == town; ++it) {
		occupants += _peep_world.containers.find(it->second)->second.occupants;
	}
	return occupants;
}

bool PeepTownOwesHomes(TownID town)
{
	auto it = _peep_world.town_containers.lower_bound({town, TileIndex{0}});
	return (it != _peep_world.town_containers.end() && it->first == town) || PeepTownOwesCorridor(town);
}

/** Residents of @p town waiting in container homes or in houses ordered cleared: the homes the town owes them. */
uint PeepTownOwedHomes(TownID town)
{
	return PeepTownCorridorResidents(town) + PeepTownContainerOccupants(town);
}

/** The container homes of @p town, those waiting longest first, the order it rehouses them in. */
static std::vector<TileIndex> TownContainersOldestFirst(TownID town)
{
	std::vector<std::pair<int, TileIndex>> listed;
	for (auto it = _peep_world.town_containers.lower_bound({town, TileIndex{0}}); it != _peep_world.town_containers.end() && it->first == town; ++it) {
		listed.emplace_back(-static_cast<int>(_peep_world.containers.find(it->second)->second.days), it->second);
	}
	std::ranges::sort(listed);
	std::vector<TileIndex> tiles;
	for (const auto &[days, tile] : listed) tiles.push_back(tile);
	return tiles;
}

/** Link @p index, who lost its home at @p old_home, into the home at @p tile, so a trip that ends at the old home ends at the new one. */
void LinkIntoHome(uint32_t index, TileIndex old_home, TileIndex tile, PeepBuilding &building)
{
	Peep &peep = _peep_world.peeps[index];
	peep.home = tile;
	peep.next_resident = building.first_resident;
	building.first_resident = index;
	building.residents++;
	if (peep.target == old_home) peep.target = tile;
	if (peep.place == old_home) peep.place = tile;
	/* The way to work starts somewhere else now. */
	peep.commute = PEEP_COMMUTE_UNSET;
}

/** Drop the record of the container home at @p tile. When the town took it down, its residents left the map, and what they cost the company fades as stranding does. */
static PeepContainer ForgetContainer(TileIndex tile, bool residents_left)
{
	auto it = _peep_world.containers.find(tile);
	const PeepContainer container = it->second;
	_peep_world.containers.erase(it);
	_peep_world.town_containers.erase({GetTownIndex(tile), tile});
	if (residents_left && Company::IsValidID(container.company)) TurnDisplacedDebtToStranding(GetTownIndex(tile), container.company, container.debt);
	return container;
}

/** The town took down the container home at @p tile, and its residents left the map with it. */
void ForgetRemovedContainer(TileIndex tile)
{
	ForgetContainer(tile, true);
}

/**
 * The residents of @p building, whose house at @p tile a company or no one cleared, keep their jobs and wait for a container home, which goes up once the
 * last #PeepDisplaceHold goes. Residents of a container cleared again wait on with the days they waited, and stay on the company that owes for them
 * unless another company cleared them now. Of the town's own removals only those under a #PeepTownClearing come here, and renewal's residents leave the map.
 */
void DisplaceResidents(TileIndex tile, PeepBuilding &building)
{
	const std::vector<uint32_t> residents = ListMembers(building.first_resident, &Peep::next_resident);
	const bool container = IsContainerHome(tile);
	if (residents.empty()) {
		if (container) ForgetContainer(tile, true);
		return;
	}
	const CompanyID clearer = Company::IsValidID(_current_company) ? _current_company : CompanyID::Invalid();
	DisplacedBatch batch{GetTownIndex(tile), clearer, 0, true, 0, {}};
	if (container) {
		const PeepContainer was = ForgetContainer(tile, false);
		batch.days = was.days;
		if (clearer == CompanyID::Invalid() || clearer == was.company) {
			batch.company = was.company;
			batch.charge = false;
			batch.debt = was.debt;
		} else if (Company::IsValidID(was.company)) {
			/* The company that first cleared them is no longer the one they wait on. */
			TurnDisplacedDebtToStranding(batch.town, was.company, was.debt);
		}
	}
	for (const uint32_t index : residents) {
		Peep &peep = _peep_world.peeps[index];
		peep.home = INVALID_TILE;
		peep.next_resident = PEEP_NONE;
		batch.peeps.emplace_back(index, tile);
	}
	building.first_resident = PEEP_NONE;
	building.residents = 0;
	_displaced_batches.push_back(std::move(batch));
	_peep_trip_stats.residents_displaced += residents.size();
}

/**
 * The residents of @p building, the home at @p tile its town sheds, keep their jobs and wait for a container home in @p to, the town they move to. The
 * town left becomes their family town, and each carries the moved mark (DESIGN.md Moving house). The caller empties the home.
 */
void MoveResidentsAway(TileIndex tile, PeepBuilding &building, TownID to)
{
	const TownID left = GetTownIndex(tile);
	DisplacedBatch batch{to, CompanyID::Invalid(), 0, false, 0, {}};
	for (const uint32_t index : ListMembers(building.first_resident, &Peep::next_resident)) {
		Peep &peep = _peep_world.peeps[index];
		peep.home = INVALID_TILE;
		peep.next_resident = PEEP_NONE;
		peep.family = left;
		peep.moved = 1;
		batch.peeps.emplace_back(index, tile);
	}
	_peep_trip_stats.residents_moved += batch.peeps.size();
	building.first_resident = PEEP_NONE;
	building.residents = 0;
	_displaced_batches.push_back(std::move(batch));
}

PeepTownMoving PeepTownMovers(TownID town)
{
	btree::btree_map<TownID, uint> waiting;
	for (const auto &[at, tile] : _peep_world.town_containers) {
		if (at == town) continue;
		const PeepBuilding &building = _peep_world.buildings.find(tile)->second;
		for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.moved && peep.family == town) waiting[at]++;
		}
	}
	PeepTownMoving moving;
	for (const auto &[at, people] : waiting) {
		if (people <= moving.people) continue;
		moving.people = people;
		moving.to = at;
	}
	return moving;
}

/** The container house types the house sets offer. */
static std::vector<HouseID> ContainerTypes()
{
	std::vector<HouseID> types;
	for (const HouseSpec &spec : HouseSpec::Specs()) {
		if (spec.enabled && IsPeepContainerHouse(spec.Index())) types.push_back(spec.Index());
	}
	return types;
}

static bool IsTownRoadTile(const Town *town, TileIndex tile)
{
	return IsValidTile(tile) && IsTileType(tile, TileType::Road) && IsNormalRoad(tile) && GetTownIndex(tile) == town->index;
}

/** Whether @p tile is bare ground a bulldozer left, which grows back to grass within a few tile loops. Kept free for the player who cleared it to build on. */
static bool IsFreshlyCleared(TileIndex tile)
{
	return IsTileType(tile, TileType::Clear) && IsClearGround(tile, ClearGround::Grass) && GetClearDensity(tile) < 3;
}

/** Whether @p town can put a container home on @p tile: open land its growth can build a house on. */
static bool IsContainerLand(Town *town, TileIndex tile)
{
	if (!IsValidTile(tile) || !IsTownOpenLand(tile)) return false;
	if (IsFreshlyCleared(tile)) return false;
	return CanTownPlaceContainer(town, tile);
}

/** Free land beside the container block of @p town, the tile with the most containers round it first, so a town's containers stand as one block. */
static TileIndex FindTileBesideContainers(Town *town)
{
	btree::btree_map<TileIndex, uint> beside;
	for (auto it = _peep_world.town_containers.lower_bound({town->index, TileIndex{0}}); it != _peep_world.town_containers.end() && it->first == town->index; ++it) {
		for (const DiagDirection dir : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
			const TileIndex next = TileAddByDiagDir(it->second, dir);
			if (IsValidTile(next) && !_peep_world.containers.contains(next)) beside[next]++;
		}
	}
	std::vector<std::pair<int, TileIndex>> ranked;
	for (const auto &[tile, count] : beside) ranked.emplace_back(-static_cast<int>(count), tile);
	std::ranges::sort(ranked);
	for (const auto &[count, tile] : ranked) {
		if (IsContainerLand(town, tile)) return tile;
	}
	return INVALID_TILE;
}

/** Free land by a road of @p town at its edge: the farthest from its centre within its outer zone and a little past it, and never in the inner half. */
static TileIndex FindTileAtTownEdge(Town *town)
{
	const uint reach = std::max(IntSqrt(town->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]), CONTAINER_MIN_REACH) + CONTAINER_EDGE_MARGIN;
	const int cx = TileX(town->xy);
	const int cy = TileY(town->xy);
	std::vector<std::pair<int, TileIndex>> ranked;
	for (int dy = -static_cast<int>(reach); dy <= static_cast<int>(reach); dy++) {
		for (int dx = -static_cast<int>(reach); dx <= static_cast<int>(reach); dx++) {
			const int distance = dx * dx + dy * dy;
			if (distance > static_cast<int>(reach * reach) || distance * 4 < static_cast<int>(reach * reach)) continue;
			const int x = cx + dx;
			const int y = cy + dy;
			if (x <= 0 || y <= 0 || x >= static_cast<int>(Map::MaxX()) || y >= static_cast<int>(Map::MaxY())) continue;
			const TileIndex tile = TileXY(x, y);
			if (!IsTownOpenLand(tile)) continue;
			const bool by_road = IsTownRoadTile(town, tile + TileDiffXY(1, 0)) || IsTownRoadTile(town, tile + TileDiffXY(-1, 0)) ||
					IsTownRoadTile(town, tile + TileDiffXY(0, 1)) || IsTownRoadTile(town, tile + TileDiffXY(0, -1));
			if (by_road) ranked.emplace_back(-distance, tile);
		}
	}
	std::ranges::sort(ranked);
	for (const auto &[distance, tile] : ranked) {
		if (!IsFreshlyCleared(tile) && CanTownPlaceContainer(town, tile)) return tile;
	}
	return INVALID_TILE;
}

/** Put up container homes for @p batch at the edge of its town, as many as it needs and the town has land for. The rest leave the map. */
static void HouseBatch(DisplacedBatch &batch, const std::vector<HouseID> &types)
{
	std::erase_if(batch.peeps, [](const auto &entry) {
		const Peep &peep = _peep_world.peeps[entry.first];
		return peep.state == PeepState::Free || peep.home != INVALID_TILE;
	});
	Town *town = Town::GetIfValid(batch.town);
	if (town == nullptr) {
		for (const auto &[index, old_home] : batch.peeps) MoveOut(index);
		return;
	}
	const CompanyID company = Company::IsValidID(batch.company) ? batch.company : CompanyID::Invalid();
	const bool cheat = _cheats.town_rating.value || _cheats.magic_bulldozer.value;
	if (batch.charge && company != CompanyID::Invalid() && !batch.peeps.empty() && !cheat) {
		town->have_ratings.Set(company);
		batch.debt += ChangeDisplacedDebt(town, company, DisplacedRating(town, static_cast<uint>(batch.peeps.size())), false);
	}
	int32_t debt_left = company != CompanyID::Invalid() ? batch.debt : 0;
	size_t next = 0;
	while (next < batch.peeps.size() && !types.empty()) {
		TileIndex tile = FindTileBesideContainers(town);
		if (tile == INVALID_TILE) tile = FindTileAtTownEdge(town);
		if (tile == INVALID_TILE) break;
		const HouseID house = types[_peep_world.random.Next(static_cast<uint32_t>(types.size()))];
		const HouseSpec *hs = HouseSpec::Get(house);
		const size_t left = batch.peeps.size() - next;
		const uint take = static_cast<uint>(std::min<size_t>(std::max(HouseResidents(hs), 1U), left));
		const int32_t share = static_cast<int32_t>(static_cast<int64_t>(debt_left) * take / left);
		debt_left -= share;
		/* The record goes first, since the house reads its population and places from it. */
		_peep_world.containers[tile] = PeepContainer{static_cast<uint16_t>(take), batch.days, company, share};
		_peep_world.town_containers.emplace(town->index, tile);
		BuildTownHouse(town, tile, hs, house, static_cast<uint8_t>(_peep_world.random.Next(256)), true, false);
		PeepBuilding &building = _peep_world.buildings.find(tile)->second;
		for (size_t i = next; i < next + take; i++) LinkIntoHome(batch.peeps[i].first, batch.peeps[i].second, tile, building);
		next += take;
		_peep_trip_stats.containers_built++;
	}
	/* A batch whose peeps all went elsewhere still carries their debt, which fades as stranding does. */
	if (next == batch.peeps.size() && next > 0) return;
	/* No land in reach: the rest leave the map, and what they cost the company fades as stranding does. */
	/* The cleared house took them off the town's population already. */
	_peep_trip_stats.displaced_left += batch.peeps.size() - next;
	if (company != CompanyID::Invalid()) TurnDisplacedDebtToStranding(town->index, company, debt_left);
	for (size_t i = next; i < batch.peeps.size(); i++) MoveOut(batch.peeps[i].first);
}

/** House every resident waiting for a container home, those of one town, company and wait together so they share tiles. */
static void HouseDisplaced()
{
	if (_displaced_batches.empty()) return;
	_displace_hold_depth++;
	/* The town puts the containers up, on land it clears itself. */
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	const std::vector<HouseID> types = ContainerTypes();
	while (!_displaced_batches.empty()) {
		std::vector<DisplacedBatch> batches = std::move(_displaced_batches);
		_displaced_batches.clear();
		const auto key = [](const DisplacedBatch &batch) { return std::tuple(batch.town, batch.company, batch.days, batch.charge); };
		std::ranges::stable_sort(batches, {}, key);
		for (size_t i = 0; i < batches.size();) {
			DisplacedBatch merged = std::move(batches[i]);
			size_t j = i + 1;
			for (; j < batches.size() && key(batches[j]) == key(merged); j++) {
				merged.debt += batches[j].debt;
				merged.peeps.insert(merged.peeps.end(), batches[j].peeps.begin(), batches[j].peeps.end());
			}
			std::ranges::sort(merged.peeps);
			HouseBatch(merged, types);
			i = j;
		}
	}
	_displace_hold_depth--;
}

PeepDisplaceHold::PeepDisplaceHold()
{
	_displace_hold_depth++;
}

PeepDisplaceHold::~PeepDisplaceHold()
{
	if (--_displace_hold_depth == 0) HouseDisplaced();
}

PeepTownClearing::PeepTownClearing()
{
	_town_clearing_depth++;
}

/* The hold member goes after this body, so the containers go up once the town no longer counts as clearing. */
PeepTownClearing::~PeepTownClearing()
{
	_town_clearing_depth--;
}

/** Whether the town's own removal of a lived-in home now sends its residents to container homes, as under a #PeepTownClearing. */
bool PeepTownClearsHomes()
{
	return _town_clearing_depth > 0;
}

/** Town-side removal of the container home at @p tile: its residents left the map with it, so drop its record. */
static void TakeDownContainer(Town *town, TileIndex tile)
{
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);
	ClearTownHouse(town, tile);
}

/**
 * The new home at @p home of @p town, @p building, takes residents waiting in the town's container homes first, those waiting longest first, and the
 * containers it empties come down. What the residents cost the company that displaced them goes back to its rating as they move in.
 */
void RehouseFromContainers(Town *town, TileIndex home, PeepBuilding &building)
{
	if (!PeepTownOwesHomes(town->index)) return;
	std::vector<TileIndex> emptied;
	for (const TileIndex tile : TownContainersOldestFirst(town->index)) {
		if (building.residents >= building.places) break;
		PeepContainer &container = _peep_world.containers.find(tile)->second;
		PeepBuilding &shelter = _peep_world.buildings.find(tile)->second;
		const std::vector<uint32_t> waiting = ListMembers(shelter.first_resident, &Peep::next_resident);
		const uint take = std::min<uint>(building.places - building.residents, static_cast<uint>(waiting.size()));
		for (uint i = 0; i < take; i++) {
			Unlink(shelter.first_resident, waiting[i], &Peep::next_resident);
			LinkIntoHome(waiting[i], tile, home, building);
		}
		const int32_t share = container.occupants > 0 ? static_cast<int32_t>(static_cast<int64_t>(container.debt) * take / container.occupants) : container.debt;
		container.debt -= share;
		if (share != 0 && Company::IsValidID(container.company)) ChangeDisplacedDebt(town, container.company, -share, true);
		container.occupants -= take;
		shelter.places -= take;
		shelter.residents -= take;
		ChangeTownPopulation(town, -static_cast<int>(take));
		_peep_trip_stats.residents_rehoused += take;
		if (shelter.residents == 0) emptied.push_back(tile);
	}
	/* Clearing erases from the building map, which the references above point into. */
	for (const TileIndex tile : emptied) TakeDownContainer(town, tile);
	RehouseFromCorridor(town, home, _peep_world.buildings.find(home)->second);
}

/** Age every container home a peep day at midnight. Residents who waited #CONTAINER_WAIT_DAYS give up and leave the map, and their containers come down. */
void AgeContainers()
{
	std::vector<TileIndex> expired;
	for (auto &[tile, container] : _peep_world.containers) {
		if (container.days < UINT8_MAX) container.days++;
		if (container.days >= CONTAINER_WAIT_DAYS) expired.push_back(tile);
	}
	for (const TileIndex tile : expired) {
		_peep_trip_stats.displaced_left += _peep_world.containers.find(tile)->second.occupants;
		TakeDownContainer(Town::GetByTile(tile), tile);
	}
}

/** Whether @p town keeps its founding size without the residents of the container at @p tile. */
static bool TownSparesContainer(const Town *town, TileIndex tile)
{
	return town->cache.population >= static_cast<uint64_t>(town->peep_founding) + _peep_world.containers.find(tile)->second.occupants;
}

/**
 * @p town sheds people from its container homes before its other homes, since their residents are its least happy, the longest waiting first.
 * @param town The town.
 * @param budget Residents it loses today, in thousandths.
 * @return What is left of the budget for its other homes.
 */
uint64_t ShedTownContainers(Town *town, uint64_t budget)
{
	for (const TileIndex tile : TownContainersOldestFirst(town->index)) {
		if (budget == 0) break;
		if (!TownSparesContainer(town, tile)) continue;
		const uint64_t cost = static_cast<uint64_t>(_peep_world.containers.find(tile)->second.occupants) * 1000;
		if (budget < cost) {
			if (_peep_world.random.Next(static_cast<uint32_t>(cost)) >= budget) return 0;
			budget = cost;
		}
		budget -= cost;
		_peep_trip_stats.displaced_left += cost / 1000;
		TakeDownContainer(town, tile);
	}
	return budget;
}

/** @p town, short of power, loses the residents of its longest waiting container home instead of emptying a home. Returns whether it had one to spare. */
bool TakeDownOldestContainer(Town *town)
{
	for (const TileIndex tile : TownContainersOldestFirst(town->index)) {
		if (!TownSparesContainer(town, tile)) continue;
		_peep_trip_stats.displaced_left += _peep_world.containers.find(tile)->second.occupants;
		TakeDownContainer(town, tile);
		return true;
	}
	return false;
}

/**
 * Nothing is owed for the displaced residents of @p town, or of every town when nullopt, any more by @p company, or by any company when it is invalid:
 * the company went, or something set its rating outright. Their containers stand on, owed by no one.
 */
void ForgetContainerDebts(std::optional<TownID> town, CompanyID company)
{
	const auto matches = [&](TownID at, CompanyID owner) {
		return (!town.has_value() || at == *town) && (company == CompanyID::Invalid() || owner == company);
	};
	for (auto &[tile, container] : _peep_world.containers) {
		if (!matches(GetTownIndex(tile), container.company)) continue;
		container.debt = 0;
		if (company != CompanyID::Invalid()) container.company = CompanyID::Invalid();
	}
	for (auto it = _peep_world.displaced_debts.begin(); it != _peep_world.displaced_debts.end();) {
		it = matches(it->first.first, it->first.second) ? _peep_world.displaced_debts.erase(it) : std::next(it);
	}
}

/** In a merger, @p to took over the rating of @p from with @p town, so the residents @p from displaced there are owed by @p to, in place of its own. */
void HandOverContainerDebts(TownID town, CompanyID from, CompanyID to)
{
	for (auto &[tile, container] : _peep_world.containers) {
		if (GetTownIndex(tile) != town) continue;
		if (container.company == to) container.debt = 0;
		if (container.company == from) container.company = to;
	}
	const auto it = _peep_world.displaced_debts.find({town, from});
	const int32_t debt = it != _peep_world.displaced_debts.end() ? it->second : 0;
	if (it != _peep_world.displaced_debts.end()) _peep_world.displaced_debts.erase(it);
	if (debt == 0) {
		_peep_world.displaced_debts.erase({town, to});
	} else {
		_peep_world.displaced_debts[{town, to}] = debt;
	}
}

/**
 * Rebuild each town's container list and the displaced debts from the loaded containers, and drop a record whose tile holds no container home of a
 * town now, as after a change of house sets.
 */
void AfterLoadContainers()
{
	_peep_world.town_containers.clear();
	_peep_world.displaced_debts.clear();
	for (auto it = _peep_world.containers.begin(); it != _peep_world.containers.end();) {
		const TileIndex tile = it->first;
		if (!IsTileType(tile, TileType::House) || !IsPeepContainerHouse(GetHouseType(tile)) || !IsHouseCompleted(tile)) {
			it = _peep_world.containers.erase(it);
			continue;
		}
		PeepContainer &container = it->second;
		if (!Company::IsValidID(container.company)) {
			container.company = CompanyID::Invalid();
			container.debt = 0;
		}
		_peep_world.town_containers.emplace(GetTownIndex(tile), tile);
		if (container.debt != 0) _peep_world.displaced_debts[{GetTownIndex(tile), container.company}] += container.debt;
		++it;
	}
}
