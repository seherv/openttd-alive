/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep.cpp The peep records and their slots, the jobs and families they hold, the houses they live in, and the tick that wakes them. The other peep modules are listed in peep_internal.h. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "peep_walker.h"
#include "peep_town.h"
/* Before checksum_func.hpp, whose inline functions read _networking. */
#include "../network/network.h"
#include "../cargotype.h"
#include "../core/checksum_func.hpp"
#include "../core/math_func.hpp"
#include "../debug.h"
#include "../depot_base.h"
#include "../depot_map.h"
#include "../house.h"
#include "../industry.h"
#include "../landscape.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../openttd.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_kdtree.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../window_func.h"
#include "../worldgen/industry_regions.h"

#include <algorithm>
#include <chrono>

#include "../safeguards.h"

PeepWorld _peep_world;
PeepTickStats _peep_tick_stats;
PeepCommuteStats _peep_commute_stats;
PeepTripStats _peep_trip_stats;
/* A map can hold millions of peeps, so a new field has to fit the record's spare bits. */
static_assert(sizeof(Peep) == 48);

/** Share in percent of new peeps with each habit other than regular. */
static constexpr uint HABIT_OUTGOING_PERCENT = 20;
static constexpr uint HABIT_PARTYGOER_PERCENT = 10;
/** Share in percent of new adults who are night owls, apart from their habit. */
static constexpr uint NIGHT_OWL_PERCENT = 10;
/** Share in percent of new peeps who are kids and retired: about 18% of the EU is under 18 and 21% is 65 or over (Eurostat 2023). */
static constexpr uint KID_PERCENT = 17;
static constexpr uint ADULT_PERCENT = 100 - KID_PERCENT - RETIRED_PERCENT;
/** Students drawn out of the adults who do not seek work, about 1 in 25 residents (DESIGN.md Universities and students). */
static constexpr uint STUDENT_PERCENT = 4;
/* All job seekers are adults, and the share of residents who seek stays SEEKS_WORK_PERCENT, which meal sizing counts on. */
static_assert(SEEKS_WORK_PERCENT + STUDENT_PERCENT <= ADULT_PERCENT);
/** Distance in tiles at which peeps of a town of 1,000 residents keep a quarter as much family. It grows with the square root of the residents. */
static constexpr uint64_t FAMILY_REACH_TILES = 32;
static constexpr uint64_t FAMILY_MIN_REACH_TILES = 16;
static constexpr uint64_t FAMILY_MAX_REACH_TILES = 4095;
/** Towns further than this many reaches keep under a ten-thousandth as much family, so only nearer ones are weighed. */
static constexpr uint64_t FAMILY_SEARCH_REACHES = 10;
/** Share in percent of new peeps who are homebodies and who are adventurers. The rest travel the normal reach. */
static constexpr uint APPETITE_HOMEBODY_PERCENT = 30;
static constexpr uint APPETITE_ADVENTURER_PERCENT = 15;
uint32_t PeepRiders::Pop()
{
	assert(this->Count() > 0);
	const uint32_t peep = this->peeps[this->head++];
	/* A busy trip may never empty, so drop the taken front now and then. */
	if (this->head >= 64 && this->head * 2 >= this->peeps.size()) {
		this->peeps.erase(this->peeps.begin(), this->peeps.begin() + this->head);
		this->head = 0;
	}
	return peep;
}

/** Take @p index out of the list starting at @p head and linked through @p next. */
void Unlink(uint32_t &head, uint32_t index, uint32_t Peep::*next)
{
	uint32_t *link = &head;
	while (*link != index) {
		assert(*link != PEEP_NONE);
		link = &(_peep_world.peeps[*link].*next);
	}
	*link = _peep_world.peeps[index].*next;
	_peep_world.peeps[index].*next = PEEP_NONE;
}

/** End the stay of @p index on a long trip and give back its bed if it booked one. Returns whether it had a stay. */
bool CheckOut(uint32_t index)
{
	auto it = _peep_world.stays.find(index);
	if (it == _peep_world.stays.end()) return false;
	if (!it->second.with_family) {
		auto guests = _peep_world.guests.find(it->second.town);
		if (guests != _peep_world.guests.end() && --guests->second == 0) _peep_world.guests.erase(guests);
	}
	_peep_world.stays.erase(it);
	return true;
}

void FreePeep(uint32_t index)
{
	ForgetVanPeep(index);
	ForgetVanDriver(index);
	ForgetPeepCar(index);
	ForgetCrewBoatRider(index);
	ForgetPortBoatPilot(index);
	ForgetWorkboatRider(index);
	CheckOut(index);
	_peep_world.strandings.erase(index);
	_peep_world.errands.erase(index);
	Peep &peep = _peep_world.peeps[index];
	peep = {};
	_peep_world.wheel_next[index] = PEEP_NONE;
	peep.state = PeepState::Free;
	_peep_world.free.insert(index);
	/* Closed now, before the slot goes to someone new. */
	CloseWindowById(WindowClass::PeepView, index);
}

static uint32_t AllocatePeep()
{
	if (_peep_world.free.empty()) {
		_peep_world.peeps.emplace_back();
		_peep_world.wheel_next.push_back(PEEP_NONE);
		return static_cast<uint32_t>(_peep_world.peeps.size() - 1);
	}
	const uint32_t index = *_peep_world.free.begin();
	_peep_world.free.erase(_peep_world.free.begin());
	return index;
}

void AssignJob(uint32_t index, TileIndex tile, PeepBuilding &workplace, bool night)
{
	Peep &peep = _peep_world.peeps[index];
	peep.work = tile;
	peep.night_shift = night;
	peep.starting = true;
	peep.next_worker = workplace.first_worker;
	workplace.first_worker = index;
	workplace.workers++;
	if (night) workplace.night_workers++;
	TakePeepSeat(SiteKey(tile), index);
	_peep_world.SetOpenJob(tile, workplace.HasOpenJob());
	if (IsTileType(tile, TileType::Station)) MarkStationStaffDirty(GetStationIndex(tile));
}

/** Whether a peep taking an open job at @p workplace works nights, as often as night jobs are among the open ones. */
bool DrawNightShift(const PeepBuilding &workplace)
{
	assert(workplace.HasOpenJob());
	if (workplace.night_workers >= workplace.night_jobs) return false;
	return _peep_world.random.Next(workplace.OpenJobs()) < static_cast<uint32_t>(workplace.night_jobs - workplace.night_workers);
}

void LoseJob(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	if (peep.work == INVALID_TILE) return;
	if (peep.driver) {
		LoseDriverJob(index);
		return;
	}
	PeepBuilding &workplace = _peep_world.buildings.find(peep.work)->second;
	Unlink(workplace.first_worker, index, &Peep::next_worker);
	workplace.workers--;
	if (peep.night_shift) workplace.night_workers--;
	LeavePeepSeat(SiteKey(peep.work), index);
	_peep_world.SetOpenJob(peep.work, workplace.HasOpenJob());
	if (IsTileType(peep.work, TileType::Station)) MarkStationStaffDirty(GetStationIndex(peep.work));
	peep.work = INVALID_TILE;
	peep.night_shift = false;
	peep.starting = false;
	peep.commute = PEEP_COMMUTE_UNSET;
}

/** @p index loses its job, and a shift in progress ends with it. One out for lunch heads home instead of back, as one on its way to the job does. */
void EndJob(uint32_t index)
{
	LoseJob(index);
	Peep &peep = _peep_world.peeps[index];
	if (peep.purpose == PeepPurpose::Lunch) peep.purpose = PeepPurpose::Work;
	if (peep.state != PeepState::AtWork) return;
	UnlinkFromWheel(index);
	WakeAfter(index, 1);
}

/**
 * A resident leaves the map at once, one in its own car with the car. A rider of a vehicle or a van leaves when cargo handling lets it off, and a
 * driver of one when it gets off (#AdvancePeep).
 * The caller drops it from its home's list.
 */
void MoveOut(uint32_t index)
{
	Peep &peep = _peep_world.peeps[index];
	/* A day worker still looking for a ride to work counts the day's miss only when it gives up, which it now never will. */
	if (peep.purpose == PeepPurpose::Retry) NoteTownTrip(index, false);
	/* A driver aboard keeps its job until relieved, so its vehicle is not left with nobody mid-run. */
	const bool driving = _peep_world.driver_aboard.contains(index);
	if (!driving) LoseJob(index);
	peep.home = INVALID_TILE;
	peep.next_resident = PEEP_NONE;
	if (driving || peep.state == PeepState::Riding || peep.state == PeepState::InVan) return;
	if (!IsPeepOffSchedule(peep.state)) UnlinkFromWheel(index);
	FreePeep(index);
}

static PeepHabit DrawPeepHabit()
{
	const uint roll = _peep_world.random.Next(100);
	if (roll < HABIT_PARTYGOER_PERCENT) return PeepHabit::Partygoer;
	if (roll < HABIT_PARTYGOER_PERCENT + HABIT_OUTGOING_PERCENT) return PeepHabit::Outgoing;
	return PeepHabit::Regular;
}

static PeepAge DrawPeepAge()
{
	const uint roll = _peep_world.random.Next(100);
	if (roll < KID_PERCENT) return PeepAge::Kid;
	if (roll < KID_PERCENT + RETIRED_PERCENT) return PeepAge::Retired;
	return PeepAge::Adult;
}

static bool DrawNightOwl()
{
	return _peep_world.random.Next(100) < NIGHT_OWL_PERCENT;
}

static PeepAppetite DrawPeepAppetite()
{
	const uint roll = _peep_world.random.Next(100);
	if (roll < APPETITE_HOMEBODY_PERCENT) return PeepAppetite::Homebody;
	if (roll < APPETITE_HOMEBODY_PERCENT + APPETITE_ADVENTURER_PERCENT) return PeepAppetite::Adventurer;
	return PeepAppetite::Normal;
}

TownID PeepHomeTown(const Peep &peep)
{
	return peep.home != INVALID_TILE ? GetTownIndex(peep.home) : TownID::Invalid();
}

/** How much family lives @p distance tiles away for peeps whose family has @p reach, in 2^24ths. Squared, so family thins out fast past the reach. */
static uint64_t FamilyFading(uint64_t reach, uint64_t distance)
{
	const uint64_t close_by = reach * reach * 65536 / (reach * reach + distance * distance);
	return close_by * close_by >> 8;
}

/**
 * Weigh the towns peeps of @p home keep family in, by residents, fading with distance past a reach that grows with @p home's residents.
 * A town with no other town in range keeps its family in the nearest one.
 */
void WeighFamilyTowns(const Town *home, FamilyWeights &weights)
{
	weights.clear();
	const uint64_t reach = std::clamp<uint64_t>(FAMILY_REACH_TILES * IntSqrt64(static_cast<uint64_t>(home->cache.population) * 1000) / 1000, FAMILY_MIN_REACH_TILES, FAMILY_MAX_REACH_TILES);
	const uint radius = static_cast<uint>(reach * FAMILY_SEARCH_REACHES);
	const uint x = TileX(home->xy);
	const uint y = TileY(home->xy);
	static std::vector<TownID> nearby;
	nearby.clear();
	_town_kdtree.FindContained(x - std::min(x, radius), y - std::min(y, radius), std::min(x + radius + 1, Map::SizeX()), std::min(y + radius + 1, Map::SizeY()),
			[](TownID town) { nearby.push_back(town); });
	/* The tree's order follows how it was built, so weigh in ID order to draw alike on every client. */
	std::ranges::sort(nearby);
	uint64_t total = 0;
	for (const TownID id : nearby) {
		const Town *town = Town::Get(id);
		if (town == home) continue;
		const uint64_t weight = town->cache.population * FamilyFading(reach, DistanceManhattan(home->xy, town->xy));
		if (weight == 0) continue;
		total += weight;
		weights.emplace_back(total, id);
	}
	if (!weights.empty()) return;

	const Town *nearest = nullptr;
	for (const Town *town : Town::Iterate()) {
		if (town == home || town->cache.population == 0) continue;
		if (nearest == nullptr || DistanceManhattan(home->xy, town->xy) < DistanceManhattan(home->xy, nearest->xy)) nearest = town;
	}
	if (nearest != nullptr) weights.emplace_back(1, nearest->index);
}

static TownID DrawFamilyTown(const FamilyWeights &weights)
{
	if (weights.empty()) return TownID::Invalid();
	const uint64_t random = (static_cast<uint64_t>(_peep_world.random.Next()) << 32) | _peep_world.random.Next();
	const uint64_t roll = random % weights.back().first;
	return std::ranges::upper_bound(weights, roll, {}, &std::pair<uint64_t, TownID>::first)->second;
}

void MoveIn(TileIndex home, PeepBuilding &building, const FamilyWeights &family)
{
	const uint32_t index = AllocatePeep();
	Peep &peep = _peep_world.peeps[index];
	peep = {};
	peep.home = home;
	peep.family = DrawFamilyTown(family);
	peep.state = PeepState::Home;
	peep.happiness = 128;
	PeepAge age = DrawPeepAge();
	const uint adult_roll = age == PeepAge::Adult ? _peep_world.random.Next(ADULT_PERCENT) : ADULT_PERCENT;
	peep.seeks_work = adult_roll < SEEKS_WORK_PERCENT;
	if (adult_roll >= SEEKS_WORK_PERCENT && adult_roll < SEEKS_WORK_PERCENT + STUDENT_PERCENT) age = PeepAge::Student;
	peep.age = to_underlying(age);
	peep.purpose = PeepPurpose::Work;
	peep.habit = to_underlying(DrawPeepHabit());
	peep.night_owl = age == PeepAge::Adult && DrawNightOwl();
	peep.appetite = to_underlying(DrawPeepAppetite());
	_peep_world.wheel_next[index] = PEEP_NONE;
	peep.next_resident = building.first_resident;
	building.first_resident = index;
	building.residents++;
	if (age == PeepAge::Kid || age == PeepAge::Student) {
		WakeAt(index, NextDeparture(peep, _scaled_tick_counter));
		return;
	}
	/* Settling in at a random time of day spreads the first job searches over the day. */
	WakeAfter(index, 1 + _peep_world.random.Next(PEEP_TICKS_PER_DAY));
}

/** Members of the list starting at @p head, in index order, so changes made while walking it reach every client in the same order. */
std::vector<uint32_t> ListMembers(uint32_t head, uint32_t Peep::*next)
{
	std::vector<uint32_t> members;
	for (uint32_t index = head; index != PEEP_NONE; index = _peep_world.peeps[index].*next) members.push_back(index);
	std::sort(members.begin(), members.end());
	return members;
}

/**
 * List the completed house at @p tile with its places and jobs, in the workplace index and its town's homes as they call for.
 * Nothing for a house with neither, or one listed already. Only this, #RegisterIndustryWorkplace and #UnregisterBuilding change those lists, so they agree.
 */
PeepBuilding *RegisterHouse(TileIndex tile)
{
	const HouseSpec *spec = HouseSpec::Get(GetHouseType(tile));
	const uint places = PeepHousePlaces(tile, spec);
	const uint jobs = HouseJobs(spec);
	if (places == 0 && jobs == 0) return nullptr;
	auto [it, inserted] = _peep_world.buildings.try_emplace(tile);
	if (!inserted) return nullptr;
	PeepBuilding &building = it->second;
	building.places = places;
	building.jobs = jobs;
	building.night_jobs = HouseNightJobs(spec);
	_peep_world.SetOpenJob(tile, building.HasOpenJob());
	if (jobs > 0) _peep_world.workplace_blocks.insert(tile);
	if (places > 0) _peep_world.town_homes.emplace(GetTownIndex(tile), tile);
	return &building;
}

/**
 * Whether the workplace at @p tile has jobs no walking local holds, for the Supplies lines. Its commuters ride home from its stations, and a job nobody holds says a stop would bring a worker.
 * A job counts by who holds it. A walking local's day off, which an industry's window shows as an open job, adds none.
 */
bool PeepWorkplaceSuppliesPassengers(TileIndex tile)
{
	const auto workplace = _peep_world.buildings.find(tile);
	if (workplace == _peep_world.buildings.end()) return false;
	const PeepBuilding &building = workplace->second;
	if (building.workers < building.jobs) return true;
	uint non_locals = 0;
	for (uint32_t index = building.first_worker; index != PEEP_NONE; index = _peep_world.peeps[index].next_worker) {
		const Peep &peep = _peep_world.peeps[index];
		/* The industry window's locals, as CountShift counts them. */
		if (peep.home != INVALID_TILE && PeepCommuteWalk(peep, WalkPairSite::Locals).has_value()) continue;
		if (building.workers - ++non_locals < building.jobs) return true;
	}
	return false;
}

/** List the work tile @p tile of an industry with @p jobs jobs, @p night_jobs of them worked at night, in the industry index, or with the houses for a @p store, whose staff are hired as a house's. */
void RegisterIndustryWorkplace(TileIndex tile, uint16_t jobs, uint16_t night_jobs, bool store)
{
	PeepBuilding &workplace = _peep_world.buildings[tile];
	workplace.jobs = jobs;
	workplace.night_jobs = night_jobs;
	_peep_world.SetOpenJob(tile, workplace.HasOpenJob());
	auto &blocks = store ? _peep_world.workplace_blocks : _peep_world.industry_blocks;
	blocks.insert(tile);
}

/** Drop the building at @p it from every list, once its peeps have left. */
void UnregisterBuilding(PeepBuildings::iterator it)
{
	const TileIndex tile = it->first;
	/* A rehoused container home has no places left, so the listing goes without checking its places. Only a house tile has a town index. */
	if (IsTileType(tile, TileType::House)) _peep_world.town_homes.erase({GetTownIndex(tile), tile});
	_peep_world.buildings.erase(it);
	_peep_world.SetOpenJob(tile, false);
	_peep_world.workplace_blocks.erase(tile);
	_peep_world.industry_blocks.erase(tile);
}

/** Take @p index out of the resident list of @p building, its home. */
static void UnlinkResident(PeepBuilding &building, uint32_t index)
{
	Unlink(building.first_resident, index, &Peep::next_resident);
	building.residents--;
}

/**
 * Fills a sleeper town's home built for @p city (DESIGN.md Moving house). If the @p newcomer who just moved into @p building at @p tile is of working
 * age, one of the city's @p movers, drawn at random, takes its place. The newcomer takes the mover's home in the city, with a family drawn by
 * @p city_family. Both towns keep their residents.
 */
static void SwapInSleeperMover(TownID city, uint32_t newcomer, TileIndex tile, PeepBuilding &building, std::vector<uint32_t> &movers, const FamilyWeights &city_family)
{
	const Peep &drawn = _peep_world.peeps[newcomer];
	if (drawn.Age() != PeepAge::Adult || !drawn.seeks_work) return;
	const size_t pick = _peep_world.random.Next(static_cast<uint32_t>(movers.size()));
	const uint32_t mover = movers[pick];
	movers.erase(movers.begin() + pick);
	const TileIndex city_home = _peep_world.peeps[mover].home;
	PeepBuilding &left = _peep_world.buildings.find(city_home)->second;
	UnlinkResident(left, mover);
	UnlinkResident(building, newcomer);
	LinkIntoHome(newcomer, tile, city_home, left);
	_peep_world.peeps[newcomer].family = DrawFamilyTown(city_family);
	LinkIntoHome(mover, city_home, tile, building);
	Peep &moved = _peep_world.peeps[mover];
	moved.family = city;
	moved.moved = 1;
	_peep_trip_stats.sleeper_movers++;
}

/**
 * Record a completed house and move its residents in, those waiting in its town's container homes first, the rest new with @p family weighed for its
 * town, or weighed here when nullptr. A home built for a city's growth swaps its working-age newcomers for city workers. A container home itself is
 * filled by the code that puts it up.
 */
static void SettleHouse(TileIndex tile, const FamilyWeights *family = nullptr)
{
	CountSights(tile, true);
	const TownID city = TakeSentHome(tile);
	PeepBuilding *building = RegisterHouse(tile);
	if (building == nullptr || building->places == 0 || IsContainerHome(tile)) return;
	Town *town = Town::GetByTile(tile);
	RehouseFromContainers(town, tile, *building);
	/* Taking an emptied container down moves the building map's elements. */
	building = &_peep_world.buildings.find(tile)->second;
	if (building->residents >= building->places) return;
	static FamilyWeights weights;
	if (family == nullptr) {
		WeighFamilyTowns(town, weights);
		family = &weights;
	}
	static std::vector<uint32_t> movers;
	static FamilyWeights city_family;
	movers.clear();
	if (city != TownID::Invalid()) {
		movers = ListSleeperMovers(Town::Get(city), town);
		if (!movers.empty()) WeighFamilyTowns(Town::Get(city), city_family);
	}
	while (building->residents < building->places) {
		MoveIn(tile, *building, *family);
		if (!movers.empty()) SwapInSleeperMover(city, building->first_resident, tile, *building, movers, city_family);
	}
}

/** The cargo peeps ride as. Town passengers in every base climate. */
CargoType PeepCargo()
{
	const std::vector<CargoType> &passengers = CargoSpec::town_production_cargoes[TownProductionEffect::Passengers];
	return passengers.empty() ? INVALID_CARGO : passengers.front();
}

/** Whether peep trips make @p cargo instead of the towns' houses. */
bool PeepsMakePassengers(CargoType cargo)
{
	return _peep_world.populated && cargo == PeepCargo();
}

/** Where peeps on a vehicle are, which for an aircraft in flight is the ground under it. */
TileIndex PeepPlace(const Vehicle *v)
{
	return v->type == VehicleType::Aircraft ? TileVirtXYClampedToMap(v->x_pos, v->y_pos) : v->tile;
}

/** The town the jobs on the workplace @p tile count for, Invalid for none. */
TownID PeepJobTown(TileIndex tile)
{
	if (IsTileType(tile, TileType::House)) return GetTownIndex(tile);
	if (IsTileType(tile, TileType::Industry)) return Industry::GetByTile(tile)->town->index;
	/* A depot's, HQ's or station's tile town index is not its town, so they count by the town they were built for. */
	if (IsTileType(tile, TileType::Station)) return Station::GetByTile(tile)->town->index;
	if (IsObjectTypeTile(tile, OBJECT_HQ)) {
		const Town *hq_town = Object::GetByTile(tile)->town;
		return hq_town != nullptr ? hq_town->index : TownID::Invalid();
	}
	if (!IsDepotTile(tile) || IsHangarTile(tile)) return TownID::Invalid();
	const Town *depot_town = Depot::GetByTile(tile)->town;
	return depot_town != nullptr ? depot_town->index : TownID::Invalid();
}

/**
 * Jobs in the houses, stores, depots and HQs of every town, by town index. It is the one count of a town's own jobs.
 * Houses count from the listed ones, or in a game's start pass, before peeps move in, from the map's finished houses, which are not listed yet.
 * Stores count by their crews, or by kind and look before a crew starts. Depots and HQs have jobs only once peeps move in.
 * It reads every building, so ask once for every town in a step, never per town.
 */
std::vector<uint32_t> PeepJobsByTown()
{
	std::vector<uint32_t> jobs(Town::GetPoolSize(), 0);
	if (_peep_world.populated) {
		for (const auto &[tile, building] : _peep_world.buildings) {
			if (building.jobs == 0) continue;
			const TownID town = PeepJobTown(tile);
			if (town != TownID::Invalid()) jobs[town.base()] += building.jobs;
		}
	} else if (_game_mode == GameMode::Normal) {
		/* Peeps never move in on the title screen or in the editor, where this scan would run every month. */
		for (TileIndex tile(0); tile < Map::Size(); ++tile) {
			if (IsTileType(tile, TileType::House) && IsHouseCompleted(tile)) jobs[GetTownIndex(tile).base()] += HouseJobs(HouseSpec::Get(GetHouseType(tile)));
		}
	}
	for (const Industry *industry : Industry::Iterate()) {
		if (!IsPeepStoreType(industry->type)) continue;
		const PeepCrew *crew = PeepIndustryCrew(industry->index);
		jobs[industry->town->index.base()] += crew != nullptr ? crew->jobs : *PeepStoreJobs(industry->type);
	}
	return jobs;
}

/** Jobs in the houses, stores, depots, HQs and stations of @p town. It reads every building, so a window must not ask on every repaint. */
uint32_t PeepTownJobs(TownID town)
{
	return PeepJobsByTown()[town.base()];
}

/** Move peeps into every completed house, once per game, after each town gets the stores it is due. */
static void PopulatePeeps()
{
	_peep_trip_stats = {.since = _scaled_tick_counter};
	/* Before peeps count as moved in, so the stores, the footpaths and the houses they replace are settled once, below. */
	BuildTownStoresAtStart();
	LayTownPassagesAtStart();
	_peep_world.populated = true;
	{
		/* One read of the land tells every crew whether it works on an island. */
		worldgen::IndustryRegionScope regions;
		for (const Industry *industry : Industry::Iterate()) StartCrew(industry);
	}
	/* Town by town, so each town's family weights are worked out once. */
	std::vector<std::pair<TownID, TileIndex>> houses;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (IsTileType(tile, TileType::House) && IsHouseCompleted(tile)) houses.emplace_back(GetTownIndex(tile), tile);
	}
	std::ranges::sort(houses);
	FamilyWeights weights;
	TownID weighed = TownID::Invalid();
	for (const auto &[town, tile] : houses) {
		if (town != weighed) WeighFamilyTowns(Town::Get(town), weights);
		weighed = town;
		SettleHouse(tile, &weights);
	}
	SetFoundingSizes();
	/* The stores registered above take deliveries from the first day, without waiting for their towns' home steps. */
	SetEveryPeepShelfUse();
	LabelReachGroups();
}

void OnPeepHouseCompleted(TileIndex tile)
{
	if (_peep_world.populated) SettleHouse(tile);
}

/**
 * Workers of a removed house lose their jobs. When the town renewed it, its residents leave the map, and when a company, no one, or the town clearing it
 * for a new building did, they keep their jobs and wait for a container home at the town's edge (DESIGN.md Displaced residents, Moving house).
 */
void OnPeepHouseRemoved(TileIndex tile)
{
	if (_peep_world.populated) CountSights(tile, false);
	OnCorridorHouseRemoved(tile);
	auto it = _peep_world.buildings.find(tile);
	if (it == _peep_world.buildings.end()) return;
	const std::vector<uint32_t> workers = ListMembers(it->second.first_worker, &Peep::next_worker);
	for (const uint32_t index : workers) EndJob(index);
	if (_current_company == OWNER_TOWN && !PeepTownClearsHomes()) {
		const std::vector<uint32_t> residents = ListMembers(it->second.first_resident, &Peep::next_resident);
		for (const uint32_t index : residents) MoveOut(index);
		if (IsContainerHome(tile)) ForgetRemovedContainer(tile);
	} else {
		DisplaceResidents(tile, it->second);
	}
	UnregisterBuilding(it);
	ForgetEmptyHome(tile);
}

/**
 * Point the workers of each crew in @p moved, keyed by the tile it left, at its new work tile before the worker lists are rebuilt from them.
 * The job seekers' lists drop the old tiles until the next commute pass lists the new ones.
 */
static void FollowMovedCrews(const btree::btree_map<TileIndex, TileIndex> &moved)
{
	for (Peep &peep : _peep_world.peeps) {
		auto it = moved.find(peep.work);
		if (it == moved.end()) continue;
		/* Only its own workers follow, since the tile left is also the oil rig station's sign tile, where other peeps wait or head. */
		if ((peep.purpose == PeepPurpose::Work || peep.purpose == PeepPurpose::Lunch) && peep.target == peep.work) peep.target = it->second;
		if (peep.state == PeepState::AtWork && peep.place == peep.work) peep.place = it->second;
		peep.work = it->second;
	}
	for (auto *list : {&_peep_world.group_jobs, &_peep_world.group_industries}) {
		std::erase_if(*list, [&](const std::pair<uint32_t, TileIndex> &entry) { return moved.contains(entry.second); });
	}
	Debug(sl, 0, "Moved {} peep industry crews to tiles their industries keep", moved.size());
}

/**
 * Rebuild the buildings, their lists and the free slots from the loaded peeps. Houses that changed under a different
 * NewGRF setup since the save are matched up. Residents beyond a building's places move out, missing ones move in.
 */
void AfterLoadPeeps()
{
	MarkPeepClassPlacesDirty();
	RebuildCouncilNearHomes();
	AfterLoadPeepVans();
	AfterLoadPeepCars();
	AfterLoadPeepCrewBoats();
	AfterLoadPeepPortBoats();
	AfterLoadPeepWorkboats();
	BuildGroupTowns();
	PeepBuildings &buildings = _peep_world.buildings;
	buildings.clear();
	_peep_world.open_jobs.assign(Map::Size() / 64, 0);
	_peep_world.workplace_blocks.clear();
	_peep_world.industry_blocks.clear();
	_peep_world.town_homes.clear();
	_peep_world.free.clear();
	_peep_world.sights.clear();
	_peep_world.park_blocks.clear();
	_peep_world.guests.clear();
	for (const auto &[index, stay] : _peep_world.stays) {
		if (!stay.with_family) _peep_world.guests[stay.town]++;
	}
	const PeepStores loaded_stores = std::exchange(_peep_world.stores, {});
	const PeepWareShelves loaded_wares = std::exchange(_peep_world.ware_shelves, {});
	_peep_world.store_blocks.clear();
	_peep_world.town_stores.clear();
	_peep_world.town_ware_shelves.clear();
	_peep_world.errand_shelves.clear();
	_peep_world.stocked_shelves.clear();
	_peep_world.meal_groceries.clear();
	_peep_world.eatery_blocks.clear();
	if (!_peep_world.populated) {
		_peep_world.crews.clear();
		_peep_world.power_stations.clear();
		_peep_world.town_power.clear();
		_peep_world.empty_homes.clear();
		_peep_world.empty_home_towns.clear();
		_peep_world.containers.clear();
		_peep_world.sent_homes.clear();
		_peep_world.corridor_houses.clear();
		_peep_world.corridor_orders.clear();
		_peep_world.corridor_cleared.clear();
		_peep_world.depots.clear();
		_peep_world.depot_refusals.clear();
		_peep_world.hqs.clear();
		_peep_world.stations.clear();
		_peep_world.aircraft_bases.clear();
		_peep_world.company_held.clear();
		_peep_world.rosters.clear();
		_peep_world.station_hours.clear();
		_peep_world.station_traffic.clear();
		AfterLoadDepotJobs();
		AfterLoadHqJobs();
		AfterLoadContainers();
		AfterLoadCorridors();
		return;
	}

	/* Before the houses, whose places a container's or corridor house's record holds. */
	AfterLoadContainers();
	AfterLoadCorridors();
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::House) || !IsHouseCompleted(tile)) continue;
		CountSights(tile, true);
		RegisterHouse(tile);
	}
	/* An empty home whose house went under a different NewGRF setup houses nobody now, and the town cache counted none there. */
	_peep_world.empty_home_towns.clear();
	for (auto it = _peep_world.empty_homes.begin(); it != _peep_world.empty_homes.end();) {
		auto building = buildings.find(it->first);
		if (building == buildings.end() || building->second.places == 0) {
			it = _peep_world.empty_homes.erase(it);
			continue;
		}
		_peep_world.empty_home_towns[GetTownIndex(it->first)]++;
		++it;
	}
	btree::btree_map<TileIndex, TileIndex> moved_crews;
	for (auto &[industry, crew] : _peep_world.crews) {
		const TileIndex lost = FitCrewTile(crew, Industry::Get(industry));
		if (lost != INVALID_TILE) moved_crews[lost] = crew.tile;
		AddCrewWorkplace(crew, Industry::Get(industry));
		FitStocks(crew, Industry::Get(industry));
	}
	if (!moved_crews.empty()) FollowMovedCrews(moved_crews);
	{
		/* An industry the save holds no crew for starts one. */
		worldgen::IndustryRegionScope regions;
		for (const Industry *industry : Industry::Iterate()) {
			if (!_peep_world.crews.contains(industry->index)) StartCrew(industry);
		}
	}
	KeepLoadedStores(loaded_stores, loaded_wares);
	FitPeepGroceryUse();
	FitPeepPower();
	FitPeepSites();
	/* Before the peeps take their jobs back, so a depot's, HQ's or station's staff find it hiring. */
	AfterLoadDepotJobs();
	AfterLoadHqJobs();
	AfterLoadStationJobs();

	std::vector<uint32_t> homeless;
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		Peep &peep = _peep_world.peeps[index];
		if (peep.state == PeepState::Free) {
			_peep_world.free.insert(index);
			continue;
		}
		peep.next_resident = PEEP_NONE;
		peep.next_worker = PEEP_NONE;
		const bool night = peep.night_shift;
		const bool starting = peep.starting;
		peep.night_shift = false;
		peep.starting = false;
		if (peep.driver && peep.work != INVALID_TILE && IsPeepDriverBase(peep.work) && PeepRosterAt(DriversKey(peep.work)) != nullptr) {
			/* Drivers sit on their base's roster only, never on its workers' list. */
			peep.starting = starting;
		} else if (peep.driver) {
			peep.driver = 0;
			peep.work = INVALID_TILE;
			peep.commute = PEEP_COMMUTE_UNSET;
			if (peep.purpose == PeepPurpose::Lunch) peep.purpose = PeepPurpose::Work;
		} else if (peep.work != INVALID_TILE) {
			auto it = buildings.find(peep.work);
			/* A company site's workers past its jobs stay while its held days keep them, on the server too. */
			const bool overfills = IsPeepCompanyWorkplace(peep.work);
			if (it != buildings.end() && (it->second.HasOpenJob() || overfills)) {
				PeepBuilding &workplace = it->second;
				/* A building with fewer night jobs than the save puts the rest on days. */
				AssignJob(index, peep.work, workplace, night && (workplace.night_workers < workplace.night_jobs || overfills));
				peep.starting = starting;
			} else {
				peep.work = INVALID_TILE;
				peep.commute = PEEP_COMMUTE_UNSET;
				/* As EndJob does, so arriving finds the job gone and heads home. */
				if (peep.purpose == PeepPurpose::Lunch) peep.purpose = PeepPurpose::Work;
			}
		}
		if (peep.home == INVALID_TILE) continue;
		auto it = buildings.find(peep.home);
		if (it == buildings.end() || it->second.residents >= it->second.places || _peep_world.empty_homes.contains(peep.home)) {
			homeless.push_back(index);
			continue;
		}
		PeepBuilding &home = it->second;
		peep.next_resident = home.first_resident;
		home.first_resident = index;
		home.residents++;
	}
	for (const uint32_t index : homeless) MoveOut(index);
	AfterLoadPeepRosters();
	AfterLoadDrivers();
	AfterLoadHeldJobs();
	std::vector<std::pair<TownID, TileIndex>> short_of_residents;
	for (const auto &[tile, building] : buildings) {
		/* A container holds only the displaced, and a corridor house only those left to rehouse, so one short of them stays short. */
		if (building.residents >= building.places || _peep_world.empty_homes.contains(tile) || IsContainerHome(tile) || PeepCorridorPlaces(tile).has_value()) continue;
		short_of_residents.emplace_back(GetTownIndex(tile), tile);
	}
	std::ranges::sort(short_of_residents);
	FamilyWeights weights;
	TownID weighed = TownID::Invalid();
	for (const auto &[town, tile] : short_of_residents) {
		if (town != weighed) WeighFamilyTowns(Town::Get(town), weights);
		weighed = town;
		PeepBuilding &building = buildings.find(tile)->second;
		while (building.residents < building.places) MoveIn(tile, building, weights);
	}
}

void OnTick_Peeps()
{
	RunPeepClockScripts();
	RunPeepAirportWatches();
	if (!_peep_world.populated) {
		if (_game_mode != GameMode::Normal) return;
		PopulatePeeps();
	}
	if (_peep_world.peeps.empty()) {
		if (_scaled_tick_counter % REACH_LINK_CHECK_TICKS == 0) StepCompanyJobs();
		if (_scaled_tick_counter % PEEP_TICKS_PER_DAY == 0) {
			ClosePeepCouncilDay();
			UpdatePeepPower();
			UpdateCrews();
			_peep_world.company_marks = {};
			UpdateDepotJobs(true);
			RollPeepFuelTanks();
			UpdateHqJobs(true);
			UpdateStationJobs(true);
		}
		PrunePeepRotas(_scaled_tick_counter);
		MarkStationStaffLinesDirty(_scaled_tick_counter);
		return;
	}

	const auto start = std::chrono::steady_clock::now();
	const ScaledTickCounter now = _scaled_tick_counter;
	/* Before the due peeps leave their slot, since a van going out takes drivers off the wheel. */
	StepPeepVanRounds(now);

	std::vector<uint32_t> &due = _peep_world.due;
	due.clear();
	uint32_t &head = _peep_world.wheel_heads[now & PEEP_WHEEL_MASK];
	for (uint32_t index = head; index != PEEP_NONE; index = _peep_world.wheel_next[index]) due.push_back(index);
	head = PEEP_NONE;
	/* Slots fill in a different order after a load, so sort to keep every client in lockstep. */
	std::sort(due.begin(), due.end());

	uint64_t digest = due.size();
	for (size_t i = 0; i < due.size(); i++) {
		/* Due peeps lie scattered over the array, so fetch the next one's record while this one runs. */
		if (i + 1 < due.size()) PREFETCH_NTA(&_peep_world.peeps[due[i + 1]]);
		const uint32_t index = due[i];
		const Peep &peep = _peep_world.peeps[index];
		assert(peep.next_event == now);
		AdvancePeep(index);
		digest = MixDigest(digest, index);
		digest = MixDigest(digest, peep.next_event);
		digest = MixDigest(digest, (static_cast<uint64_t>(peep.target.base()) << 8) | to_underlying(peep.state));
	}
	ReplanDeferredDrivers();
	const auto events_done = std::chrono::steady_clock::now();
	SweepStrayPeeps(now);
	SweepVehiclePeeps(now);
	const auto sweeps_done = std::chrono::steady_clock::now();
	StepCommutePass();
	uint64_t company_digest = 0;
	if (now % REACH_LINK_CHECK_TICKS == 0) {
		const auto company_start = std::chrono::steady_clock::now();
		company_digest = StepCompanyJobs();
		const double company_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - company_start).count();
		_peep_tick_stats.company_max_us = std::max(_peep_tick_stats.company_max_us, company_us);
	}
	const auto pass_done = std::chrono::steady_clock::now();
	const uint64_t food_digest = UpdateTownHomes(now);
	const auto homes_done = std::chrono::steady_clock::now();
	uint64_t mood_digest = 0;
	uint64_t power_digest = 0;
	uint64_t crew_digest = 0;
	uint64_t depot_digest = 0;
	uint64_t hq_digest = 0;
	uint64_t station_digest = 0;
	uint64_t driver_digest = 0;
	uint64_t restaurant_digest = 0;
	if (now % PEEP_TICKS_PER_DAY == 0) {
		_peep_trip_stats.week_days[PeepWeekday(now / PEEP_TICKS_PER_DAY)]++;
		FadeTourMemory();
		mood_digest = FadeTownMoods();
		FadeShopDemand();
		FadeStrandingDebts();
		SendStrandedNews();
		SendQuitNews();
		FestivalDay();
		ClosePeepCouncilDay();
		restaurant_digest = CheckPeepRestaurantDraws();
		/* Before the crews close their day, so a power station's intake check counts the coal its towns burned today. */
		power_digest = UpdatePeepPower();
		crew_digest = UpdateCrews();
		const auto midnight_jobs_start = std::chrono::steady_clock::now();
		_peep_world.company_marks = {};
		depot_digest = UpdateDepotJobs(true) ^ RollPeepFuelTanks();
		hq_digest = UpdateHqJobs(true);
		station_digest = UpdateStationJobs(true);
		RollPeepVanPeaks();
		driver_digest = UpdateDriverRosters(true);
		/* A count at midnight that grew hires at the next link check. */
		const double midnight_jobs_us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - midnight_jobs_start).count();
		_peep_tick_stats.midnight_jobs_max_us = std::max(_peep_tick_stats.midnight_jobs_max_us, midnight_jobs_us);
	}
	PrunePeepRotas(now);
	MarkStationStaffLinesDirty(now);
	PlanQueuedDriverTrips();
	DispatchPeepCrewBoats();
	StepPeepWorkboats();
	StepPeepCars();
	/* After the queued van trips, so none booked this tick takes a driver this pass just sent elsewhere. */
	if (now % PEEP_TICKS_PER_HOUR == 0) driver_digest = MixDigest(driver_digest, CoverAwayDrivers());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.random.state[0]) << 32) | _peep_world.random.state[1]);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.commute_cursor) << 32) | _peep_world.commutes.size());
	digest = MixDigest(digest, _peep_world.ledger.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.leisure.size()) << 32) | _peep_world.leisure_tables.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.family.size()) << 32) | _peep_world.family_tables.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.free.size()) << 32) | _peep_world.buildings.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.stays.size()) << 32) | _peep_world.interest.size());
	digest = MixDigest(digest, _peep_world.hotel_demand.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.tours.size()) << 32) | _peep_world.tour_tables.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.moods.size()) << 32) | _peep_world.misses.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.company_moods.size()) << 32) ^ mood_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.stranding_debts.size()) << 32) | _peep_world.strandings.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.crews.size()) << 32) | _peep_world.group_industries.size());
	digest = MixDigest(digest, _peep_world.empty_homes.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.containers.size()) << 32) | _peep_world.displaced_debts.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.corridor_houses.size()) << 32) | (_peep_world.town_corridor.size() << 16) | _peep_world.corridor_cleared.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.stores.size()) << 32) ^ food_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.restaurants.size()) << 32) ^ restaurant_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.ware_shelves.size()) << 32) | _peep_world.building_sites.size());
	digest = MixDigest(digest, _peep_world.shop_demand.size());
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.power_stations.size()) << 32) ^ power_digest);
	digest = MixDigest(digest, crew_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.depot_bases.size()) << 32) ^ depot_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.hqs.size()) << 32) ^ hq_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.stations.size()) << 32) ^ station_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.company_hires.size()) << 32) ^ company_digest);
	digest = MixDigest(digest, (static_cast<uint64_t>(_peep_world.vehicle_crews.size()) << 32 | _peep_world.driver_aboard.size()) ^ driver_digest);
	digest = MixDigest(digest, WalkZonesDigest());
	digest = MixDigest(digest, PeepVansDigest());
	digest = MixDigest(digest, PeepCarsDigest());
	digest = MixDigest(digest, PeepCrewBoatsDigest());
	digest = MixDigest(digest, PeepPortBoatsDigest());
	digest = MixDigest(digest, PeepWorkboatsDigest());
	UpdateStateChecksum(digest);

	const auto done = std::chrono::steady_clock::now();
	const auto us = [](auto from, auto to) { return std::chrono::duration<double, std::micro>(to - from).count(); };
	const double elapsed_us = us(start, done);
	PeepTickStats &stats = _peep_tick_stats;
	stats.ticks++;
	stats.events += due.size();
	stats.max_events = std::max<uint32_t>(stats.max_events, static_cast<uint32_t>(due.size()));
	stats.total_us += elapsed_us;
	const bool peak = elapsed_us > stats.max_us;
	if (peak) {
		stats.max_us = elapsed_us;
		stats.max_parts_us = {us(start, events_done), us(events_done, sweeps_done), us(sweeps_done, pass_done), us(pass_done, homes_done), us(homes_done, done)};
		stats.max_tick_events = static_cast<uint32_t>(due.size());
		stats.max_tick = now;
	}
	EndWalkPairTick(peak);
}

/** Moves the days peeps code stores with the economy date, when a cheat, a setting or the year wrap shifts it. */
void ShiftPeepDates(EconTime::DateDelta interval)
{
	ShiftPeepCouncilDates(interval);
	ShiftDepotRefusalDates(interval);
	ShiftPeepFuelTankDates(interval);
}

void ClearPeeps()
{
	/* A fresh world frees the old one's memory with it, as the old explicit clears and shrinks did. */
	_peep_world = PeepWorld();
	MarkPeepClassPlacesDirty();
	ClearWalkZones();
	ClearWalkers();
	ClearPeepNews();
	ClearPeepFestivalTest();
	ClearPeepGrowthTest();
	ClearPeepClockScripts();
	ClearPeepReceivingClasses();
	ClearPeepAirportWatches();
	ClearPeepMoving();
	_peep_tick_stats = {};
	_peep_commute_stats = {};
	_peep_trip_stats = {};
	_peep_trip_stats.since = _scaled_tick_counter;
}

void RebuildPeepSchedule()
{
	std::ranges::fill(_peep_world.wheel_heads, PEEP_NONE);
	_peep_world.wheel_next.assign(_peep_world.peeps.size(), PEEP_NONE);
	for (uint32_t index = 0; index < _peep_world.peeps.size(); index++) {
		const Peep &peep = _peep_world.peeps[index];
		if (!IsPeepOffSchedule(peep.state)) SchedulePeep(index, peep.next_event);
	}
}

