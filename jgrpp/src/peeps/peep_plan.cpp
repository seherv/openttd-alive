/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_plan.cpp What the link graph planner reads from the peeps and what it installs for them: the commute pass with its outings, visits and trips, each town's sights and beds, the leisure, family and tourism tables, and what a gone station or town leaves behind. */

#include "../stdafx.h"
#include "peep_internal.h"
#include "peep_problems.h"
#include "peep_walk.h"
#include "peep_walkpair.h"
#include "../house.h"
#include "../date_func.h"
#include "../industry.h"
#include "../landscape.h"
#include "../linkgraph/linkgraph.h"
#include "../newgrf_house.h"
#include "../settings_type.h"
#include "../station_base.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../water_map.h"

#include <algorithm>
#include <numeric>

#include "../safeguards.h"

/**
 * Travel ticks past which the area of a station in a town of 1,000 residents pulls half as hard, an hour at 11 ticks a minute. It grows with the square root
 * of the residents. Reach stays in ticks at any clock pace (DESIGN.md Longer peep day).
 */
static constexpr uint LEISURE_REACH_TICKS = 660;
static constexpr uint LEISURE_MIN_REACH_TICKS = 330;
/** Leisure mass counts people in sixtieths, so a building split between up to 6 stations divides evenly. */
static constexpr uint64_t LEISURE_MASS_PARTS = 60;

/** Every town puts up one overnight guest per this many residents, besides its hotel beds. */
static constexpr uint TOWN_RESIDENTS_PER_BED = 25;
/** Interest keeps this many 1024ths of itself each peep day, so it halves in about 20 peep days. */
static constexpr uint32_t INTEREST_DAILY_KEEP = 989;
/** Interest below this is dropped. */
static constexpr uint32_t INTEREST_FORGOTTEN = PEEP_INTEREST_PER_VISIT / 16;
/** Hotel demand keeps this many 1024ths of itself each peep day, so it halves in about 2 peep days and stays near the beds a town is short of. */
static constexpr uint32_t HOTEL_DEMAND_DAILY_KEEP = 724;
/** Hotel demand at which a town builds hotels as often as it ever does, half of its new buildings. Below it, proportionally less often. */
static constexpr uint32_t HOTEL_DEMAND_FULL = 100 * HOTEL_DEMAND_PER_TRIP;
static constexpr uint HOTEL_SHARE_MAX = PEEP_HOTEL_SHARE_ONE / 2;
/** Sea tiles within this many tiles of a town centre make it a coast town. */
static constexpr uint COAST_RADIUS = 6;
static constexpr uint COAST_MIN_SEA_TILES = 6;
/** Height level from which a town outside the arctic is a mountain town. In the arctic, a town above the lowest snow line is one. */
static constexpr uint MOUNTAIN_MIN_HEIGHT = 8;

TownSights PeepTownSights(TownID town)
{
	auto it = _peep_world.sights.find(town);
	return it != _peep_world.sights.end() ? it->second : TownSights{};
}

/** Overnight guests @p town can put up, one per so many residents plus its hotel beds. */
uint32_t PeepTownBeds(const Town *town)
{
	return town->cache.population / TOWN_RESIDENTS_PER_BED + PeepTownSights(town->index).hotel_beds;
}

/** Share of the new buildings of @p town that are hotels, in #PEEP_HOTEL_SHARE_ONE parts, from the trips it turned away for full beds. */
uint PeepHotelShare(TownID town)
{
	auto it = _peep_world.hotel_demand.find(town);
	if (it == _peep_world.hotel_demand.end()) return 0;
	return static_cast<uint>(static_cast<uint64_t>(std::min(it->second, HOTEL_DEMAND_FULL)) * HOTEL_SHARE_MAX / HOTEL_DEMAND_FULL);
}

/** @p town started a hotel with @p beds beds, which answers as many trips it turned away. */
void OnPeepHotelStarted(TownID town, uint beds)
{
	_peep_trip_stats.hotels_started++;
	auto it = _peep_world.hotel_demand.find(town);
	if (it == _peep_world.hotel_demand.end()) return;
	const uint64_t answered = static_cast<uint64_t>(beds) * HOTEL_DEMAND_PER_TRIP;
	if (it->second <= answered) {
		_peep_world.hotel_demand.erase(it);
		return;
	}
	it->second -= static_cast<uint32_t>(answered);
}

/** Coast and mountain tags of @p town, worked out from the land around its centre. */
uint8_t PeepTownTags(const Town *town)
{
	return PeepTileTags(town->xy);
}

/** Coast and mountain tags a town centred on @p centre gets, which world generation also places its towns by. */
uint8_t PeepTileTags(TileIndex centre)
{
	uint8_t tags = 0;
	OrthogonalTileArea area(centre, 1, 1);
	area.Expand(COAST_RADIUS);
	uint sea = 0;
	for (const TileIndex tile : area) {
		if (IsTileType(tile, TileType::Water) && (IsSea(tile) || IsCoast(tile))) sea++;
	}
	if (sea >= COAST_MIN_SEA_TILES) tags |= PEEP_TOWN_COAST;
	const bool arctic = _settings_game.game_creation.landscape == LandscapeType::Arctic;
	if (arctic ? TileHeight(centre) > LowestSnowLine() : TileHeight(centre) >= MOUNTAIN_MIN_HEIGHT) tags |= PEEP_TOWN_MOUNTAIN;
	return tags;
}

/** Add or take away what the north tile @p tile of a completed house adds to its town's sights. */
void CountSights(TileIndex tile, bool add)
{
	HouseID house = GetHouseType(tile);
	if (GetHouseNorthPart(house) != 0) return;
	const HouseSpec *hs = HouseSpec::Get(house);
	if (IsPeepParkHouse(hs)) {
		if (add) {
			_peep_world.park_blocks.insert(tile);
		} else {
			_peep_world.park_blocks.erase(tile);
		}
	}
	const TownSights added = HouseSights(hs);
	if (added.parks == 0 && added.stadiums == 0 && added.hotel_beds == 0) return;
	const TownID town = GetTownIndex(tile);
	TownSights &sights = _peep_world.sights[town];
	if (add) {
		sights.parks += added.parks;
		sights.stadiums += added.stadiums;
		sights.hotel_beds += added.hotel_beds;
		return;
	}
	sights.parks -= added.parks;
	sights.stadiums -= added.stadiums;
	sights.hotel_beds -= added.hotel_beds;
	if (sights.parks == 0 && sights.stadiums == 0 && sights.hotel_beds == 0) _peep_world.sights.erase(town);
}

/** Beds booked in @p town by guests who do not sleep at the family's. */
uint32_t PeepTownGuests(TownID town)
{
	auto it = _peep_world.guests.find(town);
	return it != _peep_world.guests.end() ? it->second : 0;
}

TownVisitors PeepTownVisitors(TownID town)
{
	auto it = _peep_world.visitors.find(town);
	return it != _peep_world.visitors.end() ? it->second : TownVisitors{};
}

/** Raise the interest of @p home's peeps in @p place, where one of their adventurers arrived. */
void SpreadWord(TownID home, TownID place)
{
	if (home == TownID::Invalid() || place == TownID::Invalid() || home == place) return;
	uint32_t &interest = _peep_world.interest[{home, place}];
	interest = ClampTo<uint32_t>(static_cast<uint64_t>(interest) + PEEP_INTEREST_PER_VISIT);
}

/** Label every station of @p cargo's link graphs with the part of its graph that the current links join it to, and with the town the planner names its node after. */
static void BuildReachGroups(CargoType cargo)
{
	std::vector<uint32_t> &groups = _peep_world.reach_groups;
	std::vector<TownID> &towns = _peep_world.reach_towns;
	groups.assign(Station::GetPoolSize(), NO_REACH_GROUP);
	towns.assign(Station::GetPoolSize(), TownID::Invalid());
	if (cargo == INVALID_CARGO) {
		BuildGroupTowns();
		return;
	}

	uint32_t next_group = 0;
	std::vector<NodeID> parent;
	std::vector<uint32_t> root_group;
	std::vector<const Station *> stations;
	for (const LinkGraph *lg : LinkGraph::Iterate()) {
		if (lg->Cargo() != cargo) continue;
		parent.resize(lg->Size());
		std::iota(parent.begin(), parent.end(), 0);
		auto find_root = [&](NodeID node) {
			while (parent[node] != node) node = parent[node] = parent[parent[node]];
			return node;
		};
		for (const auto &[nodes, edge] : lg->GetEdges()) {
			parent[find_root(nodes.first)] = find_root(nodes.second);
		}
		root_group.assign(lg->Size(), NO_REACH_GROUP);
		stations.assign(lg->Size(), nullptr);
		for (NodeID node = 0; node < lg->Size(); node++) {
			uint32_t &group = root_group[find_root(node)];
			if (group == NO_REACH_GROUP) group = next_group++;
			groups[(*lg)[node].Station().base()] = group;
			/* As LinkGraphJob::GatherPeepDemand names the nodes, so a stop reaches a town where the plan finds one. */
			if ((*lg)[node].Demand() > 0) stations[node] = Station::GetIfValid((*lg)[node].Station());
		}
		const std::vector<PeepLeisureArea> areas = PeepLeisureAreas(stations);
		for (NodeID node = 0; node < lg->Size(); node++) towns[(*lg)[node].Station().base()] = areas[node].town;
	}
	BuildGroupTowns();
}

/** Gather from the reach groups which towns each group's stations belong to and which groups link two stations or more, which tell what a stop's network reaches. */
void BuildGroupTowns()
{
	std::vector<std::pair<uint32_t, TownID>> &towns = _peep_world.group_towns;
	std::vector<uint32_t> &linked = _peep_world.linked_groups;
	towns.clear();
	linked.clear();
	const std::vector<uint32_t> &groups = _peep_world.reach_groups;
	for (uint32_t station = 0; station < groups.size(); station++) {
		if (groups[station] == NO_REACH_GROUP) continue;
		towns.emplace_back(groups[station], station < _peep_world.reach_towns.size() ? _peep_world.reach_towns[station] : TownID::Invalid());
	}
	std::ranges::sort(towns);
	for (size_t i = 1; i < towns.size(); i++) {
		if (towns[i].first == towns[i - 1].first && (linked.empty() || linked.back() != towns[i].first)) linked.push_back(towns[i].first);
	}
	towns.erase(std::ranges::unique(towns).begin(), towns.end());
	/* A station covering nobody belongs to no town, but still links its group. */
	std::erase_if(towns, [](const auto &entry) { return entry.second == TownID::Invalid(); });
}

/** Whether the passenger network of @p st, as the commute pass last saw it, links it to another station. */
bool HasPeepLink(const Station *st)
{
	const uint32_t group = ReachGroup(st->index);
	return group != NO_REACH_GROUP && std::ranges::binary_search(_peep_world.linked_groups, group);
}

/** Whether the passenger network of @p st, as the commute pass last saw it, holds a station of @p town. */
bool ReachesPeepTown(const Station *st, TownID town)
{
	const uint32_t group = ReachGroup(st->index);
	return group != NO_REACH_GROUP && std::ranges::binary_search(_peep_world.group_towns, std::make_pair(group, town));
}

/** Whether the passenger network of @p st, as the commute pass last saw it, holds a station of a town other than @p home and the stop's own, which the plan leaves out of its trips. */
bool ReachesOtherTown(const Station *st, TownID home)
{
	const uint32_t group = ReachGroup(st->index);
	if (group == NO_REACH_GROUP) return false;
	const TownID own = _peep_world.reach_towns[st->index.base()];
	const auto [first, last] = std::ranges::equal_range(_peep_world.group_towns, group, {}, &std::pair<uint32_t, TownID>::first);
	return std::ranges::any_of(first, last, [home, own](const auto &entry) { return entry.second != home && entry.second != own; });
}

/** List each workplace under the reach groups of the stations peeps can get off at to walk there, industries apart from houses and stores. */
static void BuildGroupJobs(CargoType cargo)
{
	auto &group_jobs = _peep_world.group_jobs;
	auto &group_industries = _peep_world.group_industries;
	group_jobs.clear();
	group_industries.clear();
	if (cargo == INVALID_CARGO) return;
	static std::vector<const Station *> stations;
	for (const auto &[tile, building] : _peep_world.buildings) {
		if (building.jobs == 0) continue;
		auto &list = IsIndustryJob(tile) ? group_industries : group_jobs;
		CollectPeepStations(tile, cargo, true, stations);
		for (const Station *st : stations) {
			const uint32_t group = ReachGroup(st->index);
			if (group != NO_REACH_GROUP) list.emplace_back(group, tile);
		}
	}
	for (auto *list : {&group_jobs, &group_industries}) {
		std::sort(list->begin(), list->end());
		list->erase(std::unique(list->begin(), list->end()), list->end());
	}
}

/** List in @p stops the stations near @p tile that take passengers, in the order peeps of @p town try them. Peeps pick stops as FindRide does, so the plan routes the stops they use. */
static void ListPlannedStops(TileIndex tile, const Town *town, CargoType cargo, std::vector<const Station *> &stops)
{
	CollectPeepStations(tile, cargo, true, stops);
	OrderPeepStations(stops, tile, town, nullptr);
}

/** Pick the first of the stops @p from that is linked to one of the stops @p to, and the first of those it is linked to. */
static CommuteMode MatchPlannedStops(std::span<const Station *const> from, std::span<const Station *const> to, std::pair<StationID, StationID> &commute)
{
	if (from.empty() || to.empty()) return CommuteMode::NoStation;
	for (const Station *board : from) {
		const uint32_t group = ReachGroup(board->index);
		if (group == NO_REACH_GROUP) continue;
		for (const Station *alight : to) {
			if (alight == board || ReachGroup(alight->index) != group) continue;
			commute = {board->index, alight->index};
			return CommuteMode::Ride;
		}
	}
	return CommuteMode::NoRoute;
}

/**
 * Pick the stations a peep of @p home_town riding from @p from to @p target would use once the plan routes it: the station nearest its start that is linked
 * to a station at the target, then the station nearest the target among those. Both must accept passengers, since peeps get off at both. The caller
 * has found no walk there.
 */
static CommuteMode FindPlannedRide(TileIndex from, TileIndex target, TownID home_town, CargoType cargo, std::pair<StationID, StationID> &commute)
{
	static std::vector<const Station *> from_stops;
	static std::vector<const Station *> target_stops;
	const Town *town = Town::GetIfValid(home_town);
	ListPlannedStops(from, town, cargo, from_stops);
	ListPlannedStops(target, town, cargo, target_stops);
	return MatchPlannedStops(from_stops, target_stops, commute);
}

/** Whether the class run of a home's kids, or of its students, counts in the commutes, and by which stops. */
struct ClassRunCount {
	bool known = false;
	bool counts = false;                     ///< Whether no walk reaches class and the rides both ways fit.
	std::pair<StationID, StationID> commute{}; ///< The stops of the ride there.
};

/**
 * What the pass works out for a home, kept for the peeps after the first of a building, since residents of one building sit next to each other.
 * Each part is the same for every resident, and is filled by the first one that needs it.
 */
struct HomeCache {
	TileIndex home = INVALID_TILE;
	TownID town = TownID::Invalid();
	bool listed = false;                ///< Whether the stops, where leisure counts and the park are filled.
	std::vector<const Station *> stops; ///< The stops near home in the order peeps try them.
	const Station *outing = nullptr;    ///< Where outings count, the first stop with a link.
	const Station *trip = nullptr;      ///< Where trips count, the first stop whose network reaches another town.
	bool park = false;
	std::array<uint32_t, PEEP_APPETITES> tours{}; ///< Tourism trips counted for the trip stop and not yet added to the pass.
	ClassRunCount school_run;           ///< The run of its kids.
	ClassRunCount university_run;       ///< The run of its students.
};

static void FlushTours(HomeCache &cache)
{
	if (cache.trip == nullptr || std::ranges::all_of(cache.tours, [](uint32_t trips) { return trips == 0; })) return;
	std::array<uint32_t, PEEP_APPETITES> &counts = _peep_world.tours_next[cache.trip->index];
	for (uint appetite = 0; appetite < PEEP_APPETITES; appetite++) counts[appetite] += cache.tours[appetite];
	cache.tours = {};
}

/** Forget what @p cache holds, so the next peep fills it for its own home. */
static void ForgetHome(HomeCache &cache)
{
	FlushTours(cache);
	cache.home = INVALID_TILE;
	cache.listed = false;
	cache.outing = nullptr;
	cache.trip = nullptr;
	cache.school_run = {};
	cache.university_run = {};
}

/** Point @p cache at the home of @p peep. */
static void EnterHome(const Peep &peep, HomeCache &cache)
{
	if (peep.home == cache.home) return;
	ForgetHome(cache);
	cache.home = peep.home;
	cache.town = PeepHomeTown(peep);
}

/** Fill the stops of @p cache's home, where its leisure counts and whether its town has a park. A home is a house, so its stops are its #LeisureStops. */
static void ListHomeStops(const Peep &peep, CargoType cargo, HomeCache &cache)
{
	if (cache.listed) return;
	ListPlannedStops(cache.home, Town::GetIfValid(cache.town), cargo, cache.stops);
	cache.outing = CountingStop(cache.stops, PeepRideKind::Outing, cache.town);
	cache.trip = CountingStop(cache.stops, PeepRideKind::Trip, cache.town);
	cache.park = HasParkAtHome(peep);
	cache.listed = true;
}

/** Chance in ten-thousandths that a worker sets off on its summer holiday on a peep day, spread over the calendar year. */
static uint32_t HolidayDayChance()
{
	const uint64_t year_ticks = std::max<uint64_t>(1, static_cast<uint64_t>(DAYS_IN_YEAR) * TicksPerCalendarDay());
	return static_cast<uint32_t>(std::min<uint64_t>(HOLIDAY_PERCENT * 100, uint64_t{HOLIDAY_PERCENT} * 100 * PEEP_TICKS_PER_DAY / year_ticks));
}

/** A week's workdays and weekend days, and the family visit percents of each kind summed, so the pass weighs a peep's week without a loop over its days. */
struct WeekSums {
	uint32_t workdays = 0;
	uint32_t weekend_days = 0;
	uint32_t workday_family = 0;
	uint32_t weekend_family = 0;
};

static constexpr WeekSums WEEK_SUMS = [] {
	WeekSums sums;
	for (uint64_t day = 0; day < PEEP_WEEK_DAYS; day++) {
		if (IsPeepWorkday(day)) {
			sums.workdays++;
			sums.workday_family += FamilyVisitPercent(day);
		} else {
			sums.weekend_days++;
			sums.weekend_family += FamilyVisitPercent(day);
		}
	}
	return sums;
}();

/**
 * Count the outings, family visits and trips @p peep expects a day, averaged over the week, each at the first stop near home whose network
 * reaches what it needs, where peeps draw them. The average leaves out summer, which closes the schools for 2 months a year. A kid only walks, so it counts none.
 */
static void CountOutings(const Peep &peep, CargoType cargo, HomeCache &cache)
{
	if (StaysInTown(peep)) return;
	ListHomeStops(peep, cargo, cache);
	/* A student goes out only to class and on errands on a school day. */
	const bool student = AttendsClass(peep);
	const bool busy_workday = PeepBusyOn(peep, true, true);
	const bool busy_weekend = PeepBusyOn(peep, false, false);
	auto outing_rate = [&](bool busy) -> uint32_t {
		if (busy && student) return 0;
		return busy ? OUTING_EVENING_PERCENT[peep.habit] : OUTING_DAY_PERCENT;
	};
	auto tour_chance = [&](bool busy) -> uint32_t { return busy && student ? 0 : TourChance(peep, cache.park, busy); };
	const uint32_t rate_workday = outing_rate(busy_workday);
	const uint32_t rate_weekend = outing_rate(busy_weekend);
	const uint32_t week_outings = WEEK_SUMS.workdays * rate_workday + WEEK_SUMS.weekend_days * rate_weekend;
	const uint32_t week_family = WEEK_SUMS.workday_family * rate_workday + WEEK_SUMS.weekend_family * rate_weekend;
	uint32_t week_tours = WEEK_SUMS.workdays * tour_chance(busy_workday) + WEEK_SUMS.weekend_days * tour_chance(busy_weekend);
	/* A summer holiday draws from the same table, counted spread over the year as the plan counts everything a day. */
	if (peep.work != INVALID_TILE) week_tours += PEEP_WEEK_DAYS * HolidayDayChance();
	if (cache.outing != nullptr) _peep_world.leisure_next[cache.outing->index] += week_outings / PEEP_WEEK_DAYS;
	if (KeepsToClock(peep) && peep.family != TownID::Invalid()) {
		const Station *family = CountingStop(cache.stops, PeepRideKind::Family, peep.family);
		if (family != nullptr) _peep_world.family_next[{family->index, peep.family}] += week_family / PEEP_WEEK_DAYS;
	}
	if (cache.trip != nullptr) cache.tours[peep.appetite] += week_tours / PEEP_WEEK_DAYS;
}

/** Count @p index as a visitor of the town it is out in or staying over in, if it lives elsewhere. A kid or student in class there is no visitor. */
static void CountVisitor(uint32_t index)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state != PeepState::Visiting && peep.state != PeepState::Away) return;
	if (peep.purpose == PeepPurpose::School) return;
	const TownID stay_town = GuestBed(index) != INVALID_TILE ? _peep_world.stays.find(index)->second.town : TownID::Invalid();
	const TownID town = peep.state == PeepState::Away ? stay_town : PlaceTown(peep.place);
	if (town == TownID::Invalid() || town == PeepHomeTown(peep)) return;
	TownVisitors &visitors = _peep_world.visitors_next[town];
	visitors.visitors++;
	if (town == stay_town) visitors.staying++;
}

/**
 * Work out the class run of @p peep's home for a peep of its age: whether it rides, since no walk reaches the school or university, and whether
 * the trip takes the rides, by the planned stops both ways. Where class is and what fits depend only on the home and on kid or student.
 */
static ClassRunCount PlanClassRun(const Peep &peep, CargoType cargo, HomeCache &cache)
{
	ClassRunCount run{.known = true};
	const TileIndex school = peep.Age() == PeepAge::Student ? PeepUniversityFor(peep) : PeepSchoolFor(peep);
	if (school == INVALID_TILE || PlaceWalks(WalkPairSite::PlanCommute, peep.home, school, PEEP_WALK_TILES)) return run;
	ListHomeStops(peep, cargo, cache);
	static std::vector<const Station *> school_stops;
	ListPlannedStops(school, Town::GetIfValid(cache.town), cargo, school_stops);
	std::pair<StationID, StationID> commute_back;
	if (MatchPlannedStops(cache.stops, school_stops, run.commute) != CommuteMode::Ride) return run;
	if (MatchPlannedStops(school_stops, cache.stops, commute_back) != CommuteMode::Ride) return run;
	const PeepRide there{Station::Get(run.commute.first), Station::Get(run.commute.second)};
	const PeepRide back{Station::Get(commute_back.first), Station::Get(commute_back.second)};
	run.counts = ClassRunFits(peep, cargo, there, back);
	return run;
}

/**
 * Count @p peep's ride to class in the commutes the plan routes, where no walk reaches the school or university, since a kid or student rides there as
 * a worker does.
 */
static void CountSchoolRun(const Peep &peep, CargoType cargo, HomeCache &cache)
{
	ClassRunCount &run = peep.Age() == PeepAge::Student ? cache.university_run : cache.school_run;
	if (!run.known) run = PlanClassRun(peep, cargo, cache);
	if (run.counts) _peep_world.commutes_next[run.commute]++;
}

/** Pick the stations @p peep would ride to work by, its home's stops first, so a home with no stop looks for none at work. */
static CommuteMode FindPlannedCommute(const Peep &peep, CargoType cargo, HomeCache &cache, std::pair<StationID, StationID> &commute)
{
	ListHomeStops(peep, cargo, cache);
	if (cache.stops.empty()) return CommuteMode::NoStation;
	static std::vector<const Station *> work_stops;
	ListPlannedStops(peep.work, Town::GetIfValid(cache.town), cargo, work_stops);
	return MatchPlannedStops(cache.stops, work_stops, commute);
}

static void CountPeep(uint32_t index, CargoType cargo, HomeCache &cache)
{
	const Peep &peep = _peep_world.peeps[index];
	if (peep.state == PeepState::Free || peep.home == INVALID_TILE) return;
	EnterHome(peep, cache);
	CountVisitor(index);
	if (const TileIndex bed = GuestBed(index); bed != INVALID_TILE) {
		/* A guest goes out from its bed once a day instead of from home. */
		if (const Station *st = LeisureStation(bed, PeepHomeTown(peep)); st != nullptr) _peep_world.leisure_next[st->index] += 100;
	} else {
		CountOutings(peep, cargo, cache);
	}
	if (AttendsClass(peep)) {
		CountSchoolRun(peep, cargo, cache);
		return;
	}
	if (peep.work == INVALID_TILE) return;

	std::pair<StationID, StationID> commute;
	const bool walks = PeepCommuteWalk(peep, WalkPairSite::PlanCommute).has_value();
	const CommuteMode mode = walks ? CommuteMode::Walk : FindPlannedCommute(peep, cargo, cache, commute);
	_peep_commute_stats.next[to_underlying(mode)]++;
	if (mode == CommuteMode::Ride) _peep_world.commutes_next[commute]++;
}

/** Shop demand keeps this many 1024ths of itself each peep day, so it halves in about 2 peep days. */
static constexpr uint32_t SHOP_DEMAND_DAILY_KEEP = 724;
/** What one shopping trip adds, so the demand settles at the trips a day in 256ths. */
static constexpr uint32_t SHOP_DEMAND_PER_TRIP = 256 * (1024 - SHOP_DEMAND_DAILY_KEEP) / 1024;

/**
 * Count a shopping trip or errand leg from @p home to the store @p grocery with no walk there, in the shop demand between the stations the plan would
 * route it by, so the plan routes the rides shoppers take, as it does commutes.
 */
void NoteShopDemand(TileIndex home, TileIndex grocery, TownID home_town)
{
	std::pair<StationID, StationID> stations;
	if (FindPlannedRide(home, grocery, home_town, PeepCargo(), stations) != CommuteMode::Ride) return;
	uint32_t &demand = _peep_world.shop_demand[stations];
	demand = ClampTo<uint32_t>(static_cast<uint64_t>(demand) + SHOP_DEMAND_PER_TRIP);
}

/** Fade the shop demand once a peep day, dropping pairs nobody shops between any more. */
void FadeShopDemand()
{
	for (auto it = _peep_world.shop_demand.begin(); it != _peep_world.shop_demand.end();) {
		it->second = static_cast<uint32_t>(static_cast<uint64_t>(it->second) * SHOP_DEMAND_DAILY_KEEP / 1024);
		it = it->second < SHOP_DEMAND_PER_TRIP / 4 ? _peep_world.shop_demand.erase(it) : std::next(it);
	}
}

/** Collect in @p linked, sorted, the end stations of each link of @p cargo the reach groups part or left unlabelled, as a service that just started makes. */
static void CollectNewLinkStations(CargoType cargo, std::vector<StationID> &linked)
{
	linked.clear();
	for (const LinkGraph *lg : LinkGraph::Iterate()) {
		if (lg->Cargo() != cargo) continue;
		for (const auto &[nodes, edge] : lg->GetEdges()) {
			const StationID from = (*lg)[nodes.first].Station();
			const StationID to = (*lg)[nodes.second].Station();
			const uint32_t group = ReachGroup(from);
			if (group != NO_REACH_GROUP && group == ReachGroup(to)) continue;
			linked.push_back(from);
			linked.push_back(to);
		}
	}
	std::ranges::sort(linked);
	linked.erase(std::ranges::unique(linked).begin(), linked.end());
}

/** Label the reach groups of the passenger network and the jobs of each, so that a link already running when peeps settle is not new. */
void LabelReachGroups()
{
	const CargoType cargo = PeepCargo();
	BuildReachGroups(cargo);
	BuildGroupJobs(cargo);
}

/** Count a slice of peeps, and publish the counts once every peep was seen. */
void StepCommutePass()
{
	const CargoType cargo = PeepCargo();
	/* A new link relabels at once, which also drops any link lost since, and hires near it. A lost link alone waits for the next pass. */
	const bool pass_start = _peep_world.commute_cursor == 0;
	const bool check = pass_start || _scaled_tick_counter % REACH_LINK_CHECK_TICKS == 0;
	static std::vector<StationID> linked;
	linked.clear();
	if (check) CollectNewLinkStations(cargo, linked);
	if (pass_start || !linked.empty()) LabelReachGroups();
	if (!linked.empty()) HireNearNewLinks(linked);
	/* After the links, so a new industry hires along a line that started the same tick. Its build's walk zones are fresh by then. */
	if (check) HireForNewIndustries();

	const uint32_t count = static_cast<uint32_t>(_peep_world.peeps.size());
	const uint32_t batch = std::min<uint32_t>(COMMUTE_PASS_MAX_PEEPS_PER_TICK, CeilDiv(count, COMMUTE_PASS_TICKS));
	const uint32_t end = std::min(count, _peep_world.commute_cursor + batch);
	/* Kept between calls for its list's memory only: a build or a wrecked house between two ticks can change what a home's stops are. */
	static HomeCache cache;
	for (uint32_t &index = _peep_world.commute_cursor; index < end; index++) {
		CountPeep(index, cargo, cache);
	}
	ForgetHome(cache);
	if (_peep_world.commute_cursor < count) return;

	_peep_world.commutes = std::move(_peep_world.commutes_next);
	_peep_world.commutes_next.clear();
	_peep_world.leisure = std::move(_peep_world.leisure_next);
	_peep_world.leisure_next.clear();
	_peep_world.family = std::move(_peep_world.family_next);
	_peep_world.family_next.clear();
	_peep_world.tours = std::move(_peep_world.tours_next);
	_peep_world.tours_next.clear();
	_peep_world.visitors = std::move(_peep_world.visitors_next);
	_peep_world.visitors_next.clear();
	_peep_world.commute_cursor = 0;
	_peep_commute_stats.last = _peep_commute_stats.next;
	_peep_commute_stats.next = {};
}

/** Remove the family visit counts whose key @p forget picks. */
template <typename F>
static void ForgetFamilyOrigins(F forget)
{
	for (FamilyOrigins *origins : {&_peep_world.family, &_peep_world.family_next}) {
		for (auto it = origins->begin(); it != origins->end();) it = forget(it->first) ? origins->erase(it) : std::next(it);
	}
}

/** Remove the choices @p forget picks from every table of @p tables, and tables left empty. */
template <typename Ttables, typename F>
static void ForgetChoices(Ttables &tables, F forget)
{
	for (auto it = tables.begin(); it != tables.end();) {
		std::erase_if(it->second, forget);
		it = it->second.empty() ? tables.erase(it) : std::next(it);
	}
}

/** Drop a deleted station from the commute counts, so a station that reuses its ID starts clean. */
void ForgetPeepStation(StationID station)
{
	ForgetStrandedNewsStation(station);
	ForgetPeepStopWaits(station);
	ForgetCouncilStation(station);
	auto forget = [station](CommuteMatrix &matrix) {
		for (auto it = matrix.begin(); it != matrix.end();) {
			if (it->first.first == station || it->first.second == station) {
				it = matrix.erase(it);
			} else {
				++it;
			}
		}
	};
	forget(_peep_world.commutes);
	forget(_peep_world.commutes_next);
	forget(_peep_world.shop_demand);
	if (ReachGroup(station) != NO_REACH_GROUP) {
		_peep_world.reach_groups[station.base()] = NO_REACH_GROUP;
		_peep_world.reach_towns[station.base()] = TownID::Invalid();
		BuildGroupTowns();
	}
	_peep_world.leisure.erase(station);
	_peep_world.leisure_next.erase(station);
	_peep_world.leisure_tables.erase(station);
	ForgetChoices(_peep_world.leisure_tables, [station](const LeisureChoice &choice) { return choice.station == station; });
	for (FamilyOrigins *origins : {&_peep_world.family, &_peep_world.family_next}) {
		origins->erase(origins->lower_bound({station, TownID::Begin()}), origins->lower_bound({StationID(station.base() + 1), TownID::Begin()}));
	}
	ForgetChoices(_peep_world.family_tables, [station](const FamilyChoice &choice) { return choice.station == station; });
	_peep_world.family_tables.erase(station);
	_peep_world.tours.erase(station);
	_peep_world.tours_next.erase(station);
	_peep_world.tour_tables.erase(station);
	ForgetChoices(_peep_world.tour_tables, [station](const TourChoice &choice) { return choice.station == station; });
}

/** Drop a deleted town as a family town and a place to travel to, so a town that reuses its ID starts with no family ties, guests, interest or mood. */
void ForgetPeepTown(TownID town)
{
	ForgetPeopleNewsTown(town);
	ForgetCouncilTown(town);
	SetPeepGrowthTest(town, false);
	for (Peep &peep : _peep_world.peeps) {
		if (peep.family == town) peep.family = TownID::Invalid();
	}
	for (auto it = _peep_world.sent_homes.begin(); it != _peep_world.sent_homes.end();) it = it->second == town ? _peep_world.sent_homes.erase(it) : std::next(it);
	if (std::ranges::find(_peep_world.reach_towns, town) != _peep_world.reach_towns.end()) {
		std::ranges::replace(_peep_world.reach_towns, town, TownID::Invalid());
		BuildGroupTowns();
	}
	ForgetFamilyOrigins([town](const std::pair<StationID, TownID> &key) { return key.second == town; });
	ForgetChoices(_peep_world.family_tables, [town](const FamilyChoice &choice) { return choice.town == town; });
	ForgetChoices(_peep_world.tour_tables, [town](const TourChoice &choice) { return choice.town == town; });
	/* Its guests see their stay out wherever they are, without a bed to give back. */
	for (auto it = _peep_world.stays.begin(); it != _peep_world.stays.end();) it = it->second.town == town ? _peep_world.stays.erase(it) : std::next(it);
	_peep_world.guests.erase(town);
	_peep_world.hotel_demand.erase(town);
	for (auto it = _peep_world.interest.begin(); it != _peep_world.interest.end();) {
		it = it->first.first == town || it->first.second == town ? _peep_world.interest.erase(it) : std::next(it);
	}
	_peep_world.sights.erase(town);
	ForgetPeepPowerTown(town);
	ForgetPeepGroceryParts(town);
	ForgetPeepTownSites(town);
	_peep_world.moods.erase(town);
	for (auto it = _peep_world.company_moods.begin(); it != _peep_world.company_moods.end();) {
		it = it->first.first == town ? _peep_world.company_moods.erase(it) : std::next(it);
	}
	for (auto it = _peep_world.misses.begin(); it != _peep_world.misses.end();) {
		it = std::get<0>(it->first) == town || std::get<3>(it->first) == town ? _peep_world.misses.erase(it) : std::next(it);
	}
	MarkPeepProblemsStale();
	_peep_world.visitors.erase(town);
	_peep_world.visitors_next.erase(town);
	for (auto it = _peep_world.stranding_debts.begin(); it != _peep_world.stranding_debts.end();) {
		it = it->first.first == town ? _peep_world.stranding_debts.erase(it) : std::next(it);
	}
	ForgetContainerDebts(town, CompanyID::Invalid());
}

/** The building of peeps @p tile is part of, keyed as #PeepWorld::buildings keys it: a house's north tile or a store's work tile, else INVALID_TILE, since other industries pull no outings. */
static TileIndex LeisureBuilding(TileIndex tile)
{
	if (IsTileType(tile, TileType::House)) {
		HouseID house = GetHouseType(tile);
		return tile + GetHouseNorthPart(house);
	}
	if (!IsTileType(tile, TileType::Industry)) return INVALID_TILE;
	const Industry *industry = Industry::GetByTile(tile);
	if (!IsPeepStoreType(industry->type)) return INVALID_TILE;
	const PeepCrew *crew = PeepIndustryCrew(industry->index);
	return crew != nullptr ? crew->tile : INVALID_TILE;
}

/**
 * Residents and jobs in the houses and stores each of @p stations covers, in sixtieths, which set how hard its area pulls peeps out, and the town most of them belong to.
 * A building several of them cover is split between them, so an area pulls as hard with many stops as with one.
 */
std::vector<PeepLeisureArea> PeepLeisureAreas(std::span<const Station *const> stations)
{
	/* Each building once per station, whichever of its tiles the walk zone reaches. */
	static std::vector<std::pair<TileIndex, uint32_t>> covered;
	covered.clear();
	for (uint32_t i = 0; i < stations.size(); i++) {
		if (stations[i] == nullptr) continue;
		const WalkZone *zone = GetWalkZone(stations[i]->index);
		if (zone == nullptr) continue;
		for (TileIndex tile : zone->area) {
			if (!zone->Contains(tile)) continue;
			const TileIndex building = LeisureBuilding(tile);
			if (building != INVALID_TILE) covered.emplace_back(building, i);
		}
	}
	std::ranges::sort(covered);
	covered.erase(std::ranges::unique(covered).begin(), covered.end());

	std::vector<uint64_t> masses(stations.size());
	static std::vector<std::tuple<uint32_t, TownID, uint64_t>> people;
	people.clear();
	for (size_t first = 0; first < covered.size();) {
		size_t last = first + 1;
		while (last < covered.size() && covered[last].first == covered[first].first) last++;
		auto building = _peep_world.buildings.find(covered[first].first);
		if (building != _peep_world.buildings.end()) {
			const uint64_t shares = last - first;
			const uint64_t mass = (building->second.residents + building->second.jobs) * LEISURE_MASS_PARTS / shares;
			const TownID town = PlaceTown(covered[first].first);
			for (size_t entry = first; entry < last; entry++) {
				masses[covered[entry].second] += mass;
				if (mass > 0) people.emplace_back(covered[entry].second, town, mass);
			}
		}
		first = last;
	}

	std::vector<PeepLeisureArea> areas(stations.size());
	for (size_t i = 0; i < stations.size(); i++) areas[i].mass = ClampTo<uint32_t>(masses[i]);
	/* Sorted by station then town, so a tie goes to the lower town ID. */
	std::ranges::sort(people);
	std::vector<uint64_t> most(stations.size());
	for (size_t first = 0; first < people.size();) {
		const uint32_t station = std::get<0>(people[first]);
		const TownID town = std::get<1>(people[first]);
		uint64_t sum = 0;
		size_t last = first;
		for (; last < people.size() && std::get<0>(people[last]) == station && std::get<1>(people[last]) == town; last++) sum += std::get<2>(people[last]);
		if (sum > most[station]) {
			most[station] = sum;
			areas[station].town = town;
		}
		first = last;
	}
	return areas;
}

/** Travel ticks past which the area of @p st pulls half as hard. Bigger towns reach further. */
uint32_t PeepLeisureReachTicks(const Station *st)
{
	const uint64_t residents = st->town != nullptr ? st->town->cache.population : 0;
	return std::max<uint>(LEISURE_MIN_REACH_TICKS, static_cast<uint>(LEISURE_REACH_TICKS * IntSqrt64(residents * 1000) / 1000));
}

/** Replace the choices of @p station in @p tables with a finished plan's. */
template <typename Ttables, typename Tchoices>
static void InstallTable(Ttables &tables, StationID station, Tchoices &&choices)
{
	if (choices.empty()) {
		tables.erase(station);
	} else {
		tables[station] = std::move(choices);
	}
}

/** Replace the leisure choices of @p station with a finished plan's. */
void InstallPeepLeisureTable(StationID station, std::vector<LeisureChoice> &&choices)
{
	InstallTable(_peep_world.leisure_tables, station, std::move(choices));
}

/** Replace the family choices of @p station with a finished plan's. */
void InstallPeepFamilyTable(StationID station, std::vector<FamilyChoice> &&choices)
{
	InstallTable(_peep_world.family_tables, station, std::move(choices));
}

/** Replace the tourism choices of @p station with a finished plan's. */
void InstallPeepTourTable(StationID station, std::vector<TourChoice> &&choices)
{
	InstallTable(_peep_world.tour_tables, station, std::move(choices));
}

/** Fade each town's interest in the places its adventurers went to and its hotel demand, once a peep day, and drop what faded out. */
void FadeTourMemory()
{
	for (auto it = _peep_world.interest.begin(); it != _peep_world.interest.end();) {
		it->second = static_cast<uint32_t>(static_cast<uint64_t>(it->second) * INTEREST_DAILY_KEEP / 1024);
		it = it->second < INTEREST_FORGOTTEN ? _peep_world.interest.erase(it) : std::next(it);
	}
	for (auto it = _peep_world.hotel_demand.begin(); it != _peep_world.hotel_demand.end();) {
		it->second = static_cast<uint32_t>(static_cast<uint64_t>(it->second) * HOTEL_DEMAND_DAILY_KEEP / 1024);
		it = it->second < HOTEL_DEMAND_PER_TRIP / 16 ? _peep_world.hotel_demand.erase(it) : std::next(it);
	}
}

