/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_moving.cpp Where a shedding town's residents move, and the sleeper town a city sends growth to: the best town in reach by door-to-door time
 * over the link graph's saved travel times (DESIGN.md Moving house).
 */

#include "../stdafx.h"
#include "peep_internal.h"
#include "../house.h"
#include "../industry.h"
#include "../linkgraph/linkgraph.h"
#include "../station_base.h"
#include "../town.h"
#include "../town_map.h"

#include <optional>
#include <set>

#include "../safeguards.h"

/** The longest door-to-door time a move reaches: to the town moved to, and from it to a mover's job. */
static constexpr uint64_t MOVE_REACH_TICKS = 45 * PEEP_TICKS_PER_MINUTE;
/** The reach in force: #MOVE_REACH_TICKS, unless a test widened it for a save with too few rides to reach another town. Unsaved, so a test sets it on every side. */
static uint64_t _move_reach_ticks = MOVE_REACH_TICKS;
/** The mean wait for a departure, counted once a trip, since the link graph keeps no departure times (DESIGN.md Moving house, default). */
static constexpr uint64_t MOVE_MEAN_WAIT_TICKS = 10 * PEEP_TICKS_PER_MINUTE;

/**
 * The towns open to a move from a shedding town with their door-to-door ticks, the ride times from each candidate town's centre, and whether a job tile
 * lies in reach of it, kept over one town's home step, whose homes share them.
 */
static btree::btree_map<TownID, std::vector<std::pair<TownID, uint64_t>>> _towns_in_reach;
static btree::btree_map<TownID, btree::btree_map<StationID, uint64_t>> _centre_times;
static btree::btree_map<std::pair<TownID, TileIndex>, bool> _jobs_in_reach;

/** The walk from @p from to @p to, tile by tile along the axes, uncapped unlike a peep's walk, since the reach limit cuts it. */
static uint64_t StraightWalkTicks(TileIndex from, TileIndex to)
{
	return static_cast<uint64_t>(DistanceManhattan(from, to)) * PEEP_WALK_TICKS_PER_TILE;
}

/**
 * The ticks from @p from to each passenger station a ride arrives at within @p limit: the walk to a station near it, the mean wait, and the rides between.
 * A station only boarded at is left out, since walking through one is no trip a peep makes.
 */
static btree::btree_map<StationID, uint64_t> RideTimes(TileIndex from, CargoType cargo, uint64_t limit = _move_reach_ticks)
{
	static std::vector<const Station *> boards;
	CollectPeepStations(from, cargo, false, boards);
	btree::btree_map<StationID, uint64_t> best;
	btree::btree_map<StationID, uint64_t> ridden;
	std::set<std::pair<uint64_t, StationID>> open;
	for (const Station *st : boards) {
		const uint64_t ticks = StraightWalkTicks(from, st->xy) + MOVE_MEAN_WAIT_TICKS;
		if (ticks >= limit) continue;
		auto [it, added] = best.try_emplace(st->index, ticks);
		if (!added && it->second <= ticks) continue;
		if (!added) open.erase({it->second, st->index});
		it->second = ticks;
		open.emplace(ticks, st->index);
	}
	while (!open.empty()) {
		const auto [ticks, station] = *open.begin();
		open.erase(open.begin());
		const Station *st = Station::Get(station);
		const GoodsEntry &ge = st->goods[cargo];
		const LinkGraph *graph = LinkGraph::GetIfValid(ge.link_graph);
		if (graph == nullptr) continue;
		graph->IterateEdgesFromNode(ge.node, [&](NodeID, NodeID to, LinkGraph::ConstEdge edge) {
			const Station *next = Station::GetIfValid((*graph)[to].Station());
			if (next == nullptr || edge.Capacity() == 0 || ge.IsLinkRestricted(cargo, next->index)) return;
			const uint64_t reached = ticks + LinkTicks(*graph, cargo, st, next);
			if (reached >= limit) return;
			auto [arrival, first] = ridden.try_emplace(next->index, reached);
			if (!first) arrival->second = std::min(arrival->second, reached);
			auto [it, added] = best.try_emplace(next->index, reached);
			if (!added && it->second <= reached) return;
			if (!added) open.erase({it->second, next->index});
			it->second = reached;
			open.emplace(reached, next->index);
		});
	}
	return ridden;
}

/** The door-to-door ticks from where @p times were taken to the place on @p to through the stations @p alights there. */
static uint64_t DoorTicksVia(TileIndex from, const btree::btree_map<StationID, uint64_t> &times, TileIndex to, std::span<const Station *const> alights)
{
	uint64_t ticks = DistanceManhattan(from, to) <= PEEP_WALK_TILES ? StraightWalkTicks(from, to) : _move_reach_ticks;
	for (const Station *st : alights) {
		const auto it = times.find(st->index);
		if (it != times.end()) ticks = std::min(ticks, it->second + StraightWalkTicks(st->xy, to));
	}
	return ticks;
}

/** The door-to-door ticks from where @p times were taken to the place on @p to, walking straight there when it is a walk away, else the reach or more. */
static uint64_t DoorTicks(TileIndex from, const btree::btree_map<StationID, uint64_t> &times, TileIndex to, CargoType cargo)
{
	static std::vector<const Station *> alights;
	alights.clear();
	if (!times.empty()) CollectPeepStations(to, cargo, true, alights);
	return DoorTicksVia(from, times, to, alights);
}

/** The towns of at most @p max_residents with needs met from 75% and growth not held under the reach door to door from the centre of @p left, with their ticks, in index order. */
static std::vector<std::pair<TownID, uint64_t>> TownsInReach(const Town *left, CargoType cargo, uint32_t max_residents = UINT32_MAX)
{
	std::vector<std::pair<TownID, uint64_t>> towns;
	const btree::btree_map<StationID, uint64_t> from_left = RideTimes(left->xy, cargo);
	for (const Town *town : Town::Iterate()) {
		if (town == left || town->cache.population > max_residents || !town->flags.Test(TownFlag::IsGrowing) || !PeepTownMayGrow(town)) continue;
		const uint64_t ticks = DoorTicks(left->xy, from_left, town->xy, cargo);
		if (ticks < _move_reach_ticks) towns.emplace_back(town->index, ticks);
	}
	return towns;
}

/** The ride times from the centre of @p town, kept like the other searches until #ForgetMoveSearches. */
static const btree::btree_map<StationID, uint64_t> &CentreTimes(const Town *town, CargoType cargo)
{
	auto times = _centre_times.find(town->index);
	if (times == _centre_times.end()) times = _centre_times.emplace(town->index, RideTimes(town->xy, cargo)).first;
	return times->second;
}

/**
 * The town @p residents of a home @p left sheds move to: one under 45 minutes door to door from the centre of @p left, with needs met from 75% and its
 * growth not held, and never a town a mover left before. The best has the most of their jobs within 45 minutes of its centre, then the shortest time,
 * then the lower index. Invalid when no town is in reach.
 */
TownID PickMoveTown(const Town *left, std::span<const uint32_t> residents)
{
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo) || residents.empty()) return TownID::Invalid();
	auto in_reach = _towns_in_reach.find(left->index);
	if (in_reach == _towns_in_reach.end()) in_reach = _towns_in_reach.emplace(left->index, TownsInReach(left, cargo)).first;
	btree::btree_set<TownID> left_before;
	for (const uint32_t index : residents) {
		const Peep &peep = _peep_world.peeps[index];
		if (peep.moved) left_before.insert(peep.family);
	}
	TownID best = TownID::Invalid();
	std::pair<uint, uint64_t> best_rank{0, 0};
	for (const auto &[to, ticks] : in_reach->second) {
		if (left_before.contains(to)) continue;
		const Town *town = Town::Get(to);
		const btree::btree_map<StationID, uint64_t> &times = CentreTimes(town, cargo);
		uint jobs = 0;
		for (const uint32_t index : residents) {
			const TileIndex work = _peep_world.peeps[index].work;
			if (work == INVALID_TILE) continue;
			auto [reach, added] = _jobs_in_reach.try_emplace({to, work}, false);
			if (added) reach->second = DoorTicks(town->xy, times, work, cargo) < _move_reach_ticks;
			if (reach->second) jobs++;
		}
		/* More jobs first, then the shorter time. The lower index wins ties, since towns come in index order. */
		const std::pair<uint, uint64_t> rank{jobs, _move_reach_ticks - ticks};
		if (best != TownID::Invalid() && rank <= best_rank) continue;
		best = to;
		best_rank = rank;
	}
	return best;
}

/** The city whose growth step the town growing now builds for, Invalid outside a #PeepSleeperStep. */
static TownID _sending_city = TownID::Invalid();
/** Sent homes noted so far, so a step can tell whether its town started one. */
static uint64_t _sent_homes_noted = 0;

PeepSleeperStep::PeepSleeperStep(TownID city) : was(_sending_city), noted_before(_sent_homes_noted)
{
	_sending_city = city;
}

/** Whether the town started a home for the city during this step, rather than a road, an office or nothing. */
bool PeepSleeperStep::NotedHome() const
{
	return _sent_homes_noted != this->noted_before;
}

PeepSleeperStep::~PeepSleeperStep()
{
	_sending_city = this->was;
}

/** A town started the house with north tile @p north. Under a #PeepSleeperStep it is a home the sending city's workers fill once it is built. */
void NoteSentHome(TileIndex north)
{
	if (_sending_city == TownID::Invalid() || IsHouseCompleted(north) || HouseResidents(HouseSpec::Get(GetHouseType(north))) == 0) return;
	_peep_world.sent_homes[north] = _sending_city;
	_sent_homes_noted++;
}

/** The city the home with north tile @p north was built for, Invalid for any other home or when that city is gone. The home forgets it, since it fills now. */
TownID TakeSentHome(TileIndex north)
{
	const auto it = _peep_world.sent_homes.find(north);
	if (it == _peep_world.sent_homes.end()) return TownID::Invalid();
	const TownID city = it->second;
	_peep_world.sent_homes.erase(it);
	return Town::IsValidID(city) ? city : TownID::Invalid();
}

/** Whether a mover living in @p sleeper, with @p times ridden from its centre, rides to a job on @p work with the stations @p alights within the reach. A job a walk away makes no rider. */
static bool SleeperJobInReach(const Town *sleeper, const btree::btree_map<StationID, uint64_t> &times, TileIndex work, std::span<const Station *const> alights)
{
	return DistanceManhattan(sleeper->xy, work) > PEEP_WALK_TILES && DoorTicksVia(sleeper->xy, times, work, alights) < _move_reach_ticks;
}

/** Whether the home @p tile is one a city worker may leave for a sleeper town: no container, corridor house or empty home, whose places stay apart. */
static bool IsSwappableHome(TileIndex tile)
{
	return !IsContainerHome(tile) && !PeepCorridorPlaces(tile).has_value() && !IsPeepHomeEmpty(tile);
}

/** A job tile in a city with the city workers who hold it and the stations a rider alights at for it. */
struct CityJob {
	TileIndex work;
	uint workers;
	std::vector<const Station *> alights;
};

/** The workers of @p city by the tile of their job in the city, from its homes a worker may leave, in tile order. */
static std::vector<CityJob> CityJobs(const Town *city, CargoType cargo)
{
	btree::btree_map<TileIndex, uint> counts;
	for (auto it = _peep_world.town_homes.lower_bound({city->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == city->index; ++it) {
		if (!IsSwappableHome(it->second)) continue;
		const PeepBuilding &building = _peep_world.buildings.find(it->second)->second;
		for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) {
			const TileIndex work = _peep_world.peeps[index].work;
			if (work != INVALID_TILE) counts[work]++;
		}
	}
	std::vector<CityJob> jobs;
	for (const auto &[work, workers] : counts) {
		if (PeepJobTown(work) != city->index) continue;
		CityJob &job = jobs.emplace_back(work, workers);
		CollectPeepStations(work, cargo, true, job.alights);
	}
	return jobs;
}

/**
 * The sleeper town @p city sends a growth step to: another town with at most half its residents, needs met from 75% and growth not held, in reach of the
 * city's centre, whose centre reaches the most city jobs by ride within the reach, then the lower index. nullptr when none reaches one.
 */
Town *PickSleeperTown(const Town *city)
{
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo) || !_peep_world.populated) return nullptr;
	/* Kept searches may date from another town's home step, which a joining client never ran. */
	ForgetMoveSearches();
	const std::vector<std::pair<TownID, uint64_t>> candidates = TownsInReach(city, cargo, city->cache.population / 2);
	if (candidates.empty()) return nullptr;
	const std::vector<CityJob> jobs = CityJobs(city, cargo);
	Town *best = nullptr;
	uint best_jobs = 0;
	for (const auto &[to, ticks] : candidates) {
		Town *town = Town::Get(to);
		const btree::btree_map<StationID, uint64_t> &times = CentreTimes(town, cargo);
		uint reached = 0;
		for (const CityJob &job : jobs) {
			if (SleeperJobInReach(town, times, job.work, job.alights)) reached += job.workers;
		}
		/* Candidates come in index order, so the lower index wins ties. */
		if (reached <= best_jobs) continue;
		best = town;
		best_jobs = reached;
	}
	return best;
}

/**
 * The city workers who may move into a home @p sleeper built for @p city, in index order: at home with no van booked, with a job in the city that needs a
 * ride from the sleeper's centre and lies within the reach, and never back to a sleeper they left. Drivers stay, since their base sets where they live.
 */
std::vector<uint32_t> ListSleeperMovers(const Town *city, const Town *sleeper)
{
	std::vector<uint32_t> movers;
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return movers;
	ForgetMoveSearches();
	const btree::btree_map<StationID, uint64_t> &times = CentreTimes(sleeper, cargo);
	btree::btree_map<TileIndex, bool> city_jobs;
	std::vector<const Station *> alights;
	for (auto it = _peep_world.town_homes.lower_bound({city->index, TileIndex{0}}); it != _peep_world.town_homes.end() && it->first == city->index; ++it) {
		if (!IsSwappableHome(it->second)) continue;
		const PeepBuilding &building = _peep_world.buildings.find(it->second)->second;
		for (uint32_t index = building.first_resident; index != PEEP_NONE; index = _peep_world.peeps[index].next_resident) {
			const Peep &peep = _peep_world.peeps[index];
			if (peep.state != PeepState::Home || peep.purpose == PeepPurpose::Van || peep.driver || peep.work == INVALID_TILE) continue;
			if (peep.moved && peep.family == sleeper->index) continue;
			auto [job, added] = city_jobs.try_emplace(peep.work, false);
			if (added && PeepJobTown(peep.work) == city->index) {
				alights.clear();
				CollectPeepStations(peep.work, cargo, true, alights);
				job->second = SleeperJobInReach(sleeper, times, peep.work, alights);
			}
			if (job->second) movers.push_back(index);
		}
	}
	std::ranges::sort(movers);
	return movers;
}

/** For the test console: the sleeper town @p city would send a growth step to, with the city jobs its centre reaches and the movers a home there would take now. */
std::string PeepSleeperSearchText(const Town *city)
{
	const Town *sleeper = PickSleeperTown(city);
	if (sleeper == nullptr) return fmt::format("sleeper -1,{}", PeepMoveSearchText(city));
	const std::vector<uint32_t> movers = ListSleeperMovers(city, sleeper);
	return fmt::format("sleeper {},residents {},movers {},{}", sleeper->index, sleeper->cache.population, movers.size(), PeepMoveSearchText(city));
}

/** Moved peeps by home town and family town, with how many of them work in the family town, counted at most once a tick for the windows. */
static btree::btree_map<std::pair<TownID, TownID>, std::pair<uint, uint>> _moves;
static std::optional<ScaledTickCounter> _moves_counted;

PeepTownMoves PeepTownMovesOf(TownID town)
{
	if (_moves_counted != _scaled_tick_counter) {
		_moves_counted = _scaled_tick_counter;
		_moves.clear();
		for (const Peep &peep : _peep_world.peeps) {
			if (!peep.moved || peep.home == INVALID_TILE || peep.family == TownID::Invalid()) continue;
			auto &[movers, riders] = _moves[{GetTownIndex(peep.home), peep.family}];
			movers++;
			if (peep.work != INVALID_TILE && PeepJobTown(peep.work) == peep.family) riders++;
		}
	}
	PeepTownMoves moves;
	for (const auto &[towns, counts] : _moves) {
		const auto &[home, family] = towns;
		if (home == town) {
			moves.moved_in += counts.first;
			if (counts.first > moves.from_count) {
				moves.from_count = counts.first;
				moves.from = family;
				moves.riders = counts.second;
			}
		}
		if (family == town && home != town) {
			moves.moved_out += counts.first;
			if (counts.first > moves.to_count) {
				moves.to_count = counts.first;
				moves.to = home;
			}
		}
	}
	return moves;
}

/** For the test console: the towns open to a move from @p left, the stations reached from its centre, and the nearest town by door-to-door minutes. */
std::string PeepMoveSearchText(const Town *left)
{
	const CargoType cargo = PeepCargo();
	if (!IsValidCargoType(cargo)) return "no passengers";
	const btree::btree_map<StationID, uint64_t> from_left = RideTimes(left->xy, cargo, 8 * _move_reach_ticks);
	uint open = 0;
	std::pair<uint64_t, int> nearest_open{UINT64_MAX, -1};
	std::pair<uint64_t, int> nearest_any{UINT64_MAX, -1};
	for (const Town *town : Town::Iterate()) {
		if (town == left) continue;
		const bool may = PeepTownMayGrow(town);
		if (may) open++;
		if (from_left.empty()) continue;
		/* Uncut by the reach limit, so a town just past it still shows. */
		uint64_t ticks = UINT64_MAX;
		static std::vector<const Station *> alights;
		CollectPeepStations(town->xy, cargo, true, alights);
		for (const Station *st : alights) {
			const auto it = from_left.find(st->index);
			if (it != from_left.end()) ticks = std::min(ticks, it->second + StraightWalkTicks(st->xy, town->xy));
		}
		nearest_any = std::min(nearest_any, {ticks, static_cast<int>(town->index.base())});
		if (may) nearest_open = std::min(nearest_open, {ticks, static_cast<int>(town->index.base())});
	}
	const auto minutes = [](uint64_t ticks) { return ticks == UINT64_MAX ? -1 : static_cast<int64_t>(ticks / PEEP_TICKS_PER_MINUTE); };
	return fmt::format("open towns {},stations reached {},nearest {} at {} min,nearest open {} at {} min", open, from_left.size(), nearest_any.second, minutes(nearest_any.first),
			nearest_open.second, minutes(nearest_open.first));
}

/** Test only: set the reach to @p minutes, so a run can move people where its rides are too slow for the real one. */
void SetPeepMoveReachMinutes(uint minutes)
{
	_move_reach_ticks = static_cast<uint64_t>(minutes) * PEEP_TICKS_PER_MINUTE;
}

/** Drop the ride times kept for the last town's home step, since the link graph and walk zones can change before the next. */
void ForgetMoveSearches()
{
	_towns_in_reach.clear();
	_centre_times.clear();
	_jobs_in_reach.clear();
}

/** Back to the agreed reach for a new game or a load, which a test's wider one must not outlive. */
void ClearPeepMoving()
{
	ForgetMoveSearches();
	_moves_counted.reset();
	_move_reach_ticks = MOVE_REACH_TICKS;
}
