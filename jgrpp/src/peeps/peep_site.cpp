/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_site.cpp Building sites (DESIGN.md Building materials and power, Builders' yard): the homes a town starts at or past its founding size, how
 * many it keeps, and the wood, steel and glass of its builders' yards that finish them at once. A site its yards cannot pay for builds at the old pace.
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../genworld.h"
#include "../house.h"
#include "../town.h"
#include "../town_map.h"
#include "../core/backup_type.hpp"

#include <algorithm>

#include "../safeguards.h"

/** A town past its founding size keeps one building site, and one more per this many houses. */
static constexpr uint SITE_HOUSES = 100;

static_assert(std::tuple_size_v<decltype(PeepSiteWait::held)> == PEEP_MATERIALS);

/** Set while sites finish, so a site that completes inside the pass does not start another. */
static bool _finishing_sites = false;

/** Tiles of a house of type @p north, its north part, whose parts are the types that follow it. */
uint HousePartCount(HouseID north)
{
	const BuildingFlags flags = HouseSpec::Get(north)->building_flags;
	uint parts = 1;
	if (flags.Any(BUILDING_2_TILES_Y)) parts++;
	if (flags.Any(BUILDING_2_TILES_X)) parts++;
	if (flags.Any(BUILDING_HAS_4_TILES)) parts++;
	return parts;
}

/** People a house of type @p north, its north part, holds once built: residents, jobs and beds alike, over all its tiles. */
static uint32_t PeepHousePersons(HouseID north)
{
	uint32_t persons = 0;
	for (uint part = 0; part < HousePartCount(north); part++) persons += HousePeople(HouseSpec::Get(north + part));
	return persons;
}

/** Parts of each material the house standing unfinished with north tile @p north takes, #PEEP_FOOD_DAY a person. */
static uint64_t PeepSiteNeed(TileIndex north)
{
	return static_cast<uint64_t>(PeepHousePersons(GetHouseType(north))) * PEEP_FOOD_DAY;
}

static std::span<const TileIndex> PeepTownSites(TownID town)
{
	auto it = _peep_world.building_sites.find(town);
	if (it == _peep_world.building_sites.end()) return {};
	return it->second;
}

static uint PeepTownSiteCap(const Town *town)
{
	return 1 + town->cache.num_houses / SITE_HOUSES;
}

/** Whether @p town starts no home because it already keeps as many building sites as its cap allows: from its founding size up. */
bool PeepTownSitesFull(const Town *town)
{
	if (!_peep_world.populated || town->cache.population < town->peep_founding || PeepGrowthTested(town->index)) return false;
	return PeepTownSites(town->index).size() >= PeepTownSiteCap(town);
}

/** Drop the site with north tile @p north from @p town's list. Returns whether it was one. */
static bool DropSite(TownID town, TileIndex north)
{
	auto it = _peep_world.building_sites.find(town);
	if (it == _peep_world.building_sites.end()) return false;
	auto site = std::ranges::find(it->second, north);
	if (site == it->second.end()) return false;
	it->second.erase(site);
	if (it->second.empty()) _peep_world.building_sites.erase(it);
	return true;
}

/**
 * Finish the sites of @p town its builders' yards hold all three materials for, oldest first, stopping at the first they cannot pay for. A payment
 * opens the intakes of what the next site lacks at once. Their stations learn of it at their next acceptance update, since this can run inside
 * unloading, unless @p moved is given, which takes each yard whose intake opened or closed.
 */
void FinishPaidSites(Town *town, std::vector<TileIndex> *moved)
{
	if (_finishing_sites) return;
	AutoRestoreBackup guard(_finishing_sites, true);
	bool paid = false;
	for (;;) {
		auto it = _peep_world.building_sites.find(town->index);
		if (it == _peep_world.building_sites.end()) break;
		const TileIndex north = it->second.front();
		if (!TakePeepMaterials(town->index, PeepSiteNeed(north))) break;
		DropSite(town->index, north);
		_peep_trip_stats.sites_paid++;
		paid = true;
		FinishTownHouse(north);
	}
	if (paid) OpenWantedYardIntakes(town->index, moved);
}

/**
 * A town started the house with north tile @p north. From its founding size up it stands as a building site, unless it holds nobody, as a park does.
 * Renewal and the houses world generation and a new hamlet leave unfinished are no sites.
 */
void OnPeepHouseStarted(Town *town, TileIndex north)
{
	if (!_peep_world.populated || _generating_world || IsHouseCompleted(north)) return;
	NoteSentHome(north);
	if (town->cache.population < town->peep_founding) return;
	const uint32_t persons = PeepHousePersons(GetHouseType(north));
	if (persons == 0) return;
	_peep_world.building_sites[town->index].push_back(north);
	PeepSitePace &pace = _peep_world.site_paces[town->index];
	pace.started = ClampTo<uint32_t>(static_cast<uint64_t>(pace.started) + static_cast<uint64_t>(persons) * PEEP_FOOD_DAY);
	_peep_trip_stats.sites_started++;
	FinishPaidSites(town);
}

/** The house with north tile @p north finished building. A site that took the old pace frees its place, and the next can now be paid for. */
void OnPeepHouseBuilt(TileIndex north)
{
	Town *town = Town::GetByTile(north);
	if (!DropSite(town->index, north)) return;
	_peep_trip_stats.sites_built++;
	FinishPaidSites(town);
}

/** The unfinished house with north tile @p north of @p town came down. The next site waits for the town's home step, since a command clearing several sites must not finish one it clears next. */
void OnPeepSiteCleared(Town *town, TileIndex north)
{
	_peep_world.sent_homes.erase(north);
	if (!DropSite(town->index, north)) return;
	_peep_trip_stats.sites_cleared++;
}

/** People the houses of @p town hold once built, residents, jobs and beds, finished or not. */
static uint64_t TownPersons(const Town *town)
{
	const std::vector<uint16_t> &counts = town->cache.building_counts.id_count;
	uint64_t persons = 0;
	for (size_t house = 0; house < counts.size(); house++) {
		const HouseID type = static_cast<HouseID>(house);
		if (counts[house] != 0 && !IsPeepContainerHouse(type)) persons += static_cast<uint64_t>(counts[house]) * HousePeople(HouseSpec::Get(type));
	}
	return persons + PeepTownContainerOccupants(town->index);
}

/** Parts of each material a peep day the homes @p town starts take, at the pace it started them lately, which its yards make room for. */
uint64_t PeepMaterialUse(const Town *town)
{
	auto it = _peep_world.site_paces.find(town->index);
	return it != _peep_world.site_paces.end() ? it->second.pace : 0;
}

/** End the day of @p town's site pace at its home step: the day's starts move it a quarter of the way, as a shelf's sales pace moves. */
void StepPeepSitePace(TownID town)
{
	auto it = _peep_world.site_paces.find(town);
	if (it == _peep_world.site_paces.end()) return;
	PeepSitePace &pace = it->second;
	pace.pace = ClampTo<uint32_t>(static_cast<uint64_t>(pace.pace) - (pace.pace >> 2) + (pace.started >> 2));
	pace.started = 0;
	/* Taking a quarter rounded down leaves a pace under 4 parts where it is for good, so a town that stopped starting homes drops it there. */
	if (pace.pace < 4) _peep_world.site_paces.erase(it);
}

/** Parts of each material every yard of @p town has room for whatever its share: the oldest site's and the next home's, a mean house of the town. */
uint64_t PeepMaterialFloor(const Town *town)
{
	const uint64_t houses = std::max<uint32_t>(town->cache.num_houses, 1);
	const uint64_t next_home = std::max<uint64_t>(CeilDivT<uint64_t>(TownPersons(town), houses), 1) * PEEP_FOOD_DAY;
	const std::span<const TileIndex> sites = PeepTownSites(town->index);
	return sites.empty() ? next_home : std::max(next_home, PeepSiteNeed(sites.front()));
}

/** The materials the yards of @p town together hold less of than its oldest site needs. None without a site. */
PeepWares PeepSiteShortOf(TownID town)
{
	const std::span<const TileIndex> sites = PeepTownSites(town);
	if (sites.empty()) return {};
	const uint64_t need = PeepSiteNeed(sites.front());
	const PeepMaterialStock held = PeepTownMaterials(town);
	PeepWares short_of{};
	for (uint m = 0; m < PEEP_MATERIALS; m++) {
		if (held[m] < need) short_of.Set(static_cast<PeepWare>(to_underlying(PEEP_FIRST_MATERIAL) + m));
	}
	return short_of;
}

PeepSiteWait PeepTownSiteWait(const Town *town)
{
	PeepSiteWait wait{static_cast<uint>(PeepTownSites(town->index).size()), PeepTownHasYard(town->index), {}};
	const PeepWares short_of = PeepSiteShortOf(town->index);
	for (uint m = 0; m < PEEP_MATERIALS; m++) {
		const PeepWare material = static_cast<PeepWare>(to_underlying(PEEP_FIRST_MATERIAL) + m);
		if (!short_of.Test(material)) {
			wait.held[m] = PeepMaterialHeld::Enough;
		} else {
			wait.held[m] = PeepTownShowsMaterial(town->index, material) ? PeepMaterialHeld::Some : PeepMaterialHeld::None;
		}
	}
	return wait;
}

void ForgetPeepTownSites(TownID town)
{
	_peep_world.building_sites.erase(town);
	_peep_world.site_paces.erase(town);
}

/** Whether @p tile is the north tile of an unfinished house of @p town. */
static bool IsSiteTile(TileIndex tile, TownID town)
{
	if (tile.base() >= Map::Size() || !IsTileType(tile, TileType::House) || GetTownIndex(tile) != town || IsHouseCompleted(tile)) return false;
	HouseID house = GetHouseType(tile);
	return GetHouseNorthPart(house) == TileDiffXY(0, 0);
}

/** After a load, drop each site that is no unfinished house of its town under the loaded NewGRFs, and any listed twice. */
void FitPeepSites()
{
	for (auto it = _peep_world.building_sites.begin(); it != _peep_world.building_sites.end();) {
		std::vector<TileIndex> &sites = it->second;
		std::vector<TileIndex> kept;
		for (const TileIndex tile : sites) {
			if (Town::IsValidID(it->first) && IsSiteTile(tile, it->first) && std::ranges::find(kept, tile) == kept.end()) kept.push_back(tile);
		}
		sites = std::move(kept);
		it = sites.empty() ? _peep_world.building_sites.erase(it) : std::next(it);
	}
}

/** A digest of @p town's sites and pace, for the tick's checksum. */
uint64_t PeepSitesDigest(TownID town)
{
	uint64_t digest = 0;
	for (const TileIndex tile : PeepTownSites(town)) digest = MixDigest(digest, tile.base());
	if (auto it = _peep_world.site_paces.find(town); it != _peep_world.site_paces.end()) {
		digest = MixDigest(digest, static_cast<uint64_t>(it->second.started) << 32 | it->second.pace);
	}
	return digest;
}

/** Sites that disagree with the map: one that is no unfinished house of its town, or listed twice. Counts them. */
uint PeepSitesOff()
{
	uint off = 0;
	for (const auto &[town, sites] : _peep_world.building_sites) {
		if (sites.empty()) off++;
		for (auto it = sites.begin(); it != sites.end(); ++it) {
			if (!Town::IsValidID(town) || !IsSiteTile(*it, town) || std::find(sites.begin(), it, *it) != it) off++;
		}
	}
	return off;
}
