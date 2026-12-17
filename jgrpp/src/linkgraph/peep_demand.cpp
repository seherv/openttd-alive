/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_demand.cpp Peep demand in the link graph: a job copies the commutes, outings, visits, trips and freight wants from the peeps when it
 * spawns on the main thread, and on its own thread turns them into demand and into the leisure, family and tourism choices the peeps draw from.
 */

#include "../stdafx.h"
#include "demands.h"
#include "linkgraphjob.h"
#include "../economy_func.h"
#include "../map_func.h"
#include "../peeps/peep_line.h"
#include "../peeps/peep_walk.h"
#include "../peeps/peep_walkpair.h"
#include "../peeps/peep_world.h"
#include "../station_base.h"
#include "../town.h"

#include <algorithm>
#include <functional>
#include <queue>
#include <tuple>

#include "../safeguards.h"

/** Copy the peep commutes of this graph's stations as node data, on the main thread at spawn. */
void LinkGraphJob::GatherPeepDemand()
{
	const LinkGraph &lg = this->link_graph;
	if (!PeepsMakePassengers(lg.Cargo())) return;
	this->peep_demand = true;

	const CargoType cargo = lg.Cargo();
	/* Supply and capacity count since the last compression, so trips do too. */
	const uint64_t span = std::max<uint64_t>(_scaled_tick_counter - lg.LastCompression(), DAY_TICKS);
	/* Shoppers ride there and back like commuters, counted in 256ths of a trip a day. One entry per node pair, since the saved job holds at most one per pair. */
	btree::btree_map<std::pair<NodeID, NodeID>, uint64_t> trips;
	const auto add_commutes = [&](NodeID home_node, const CommuteMatrix &matrix, uint64_t parts) {
		const StationID home = lg[home_node].Station();
		for (auto it = matrix.lower_bound({home, StationID::Begin()}); it != matrix.end() && it->first.first == home; ++it) {
			const Station *work = Station::GetIfValid(it->first.second);
			if (work == nullptr || work->goods[cargo].link_graph != lg.index) continue;
			const NodeID work_node = work->goods[cargo].node;
			if (work_node >= lg.Size() || work_node == home_node || lg[work_node].Station() != work->index) continue;
			trips[{home_node, work_node}] += std::max<uint64_t>(1, it->second * span / (PEEP_TICKS_PER_DAY * parts));
		}
	};
	for (NodeID home_node = 0; home_node < lg.Size(); ++home_node) {
		add_commutes(home_node, _peep_world.commutes, 1);
		add_commutes(home_node, _peep_world.shop_demand, 256);
	}
	for (const auto &[nodes, count] : trips) this->commutes.push_back({nodes.first, nodes.second, ClampTo<uint32_t>(count)});

	std::vector<LeisureNode> leisure(lg.Size());
	std::vector<const Station *> stations(lg.Size());
	bool outings = false;
	for (NodeID node = 0; node < lg.Size(); ++node) {
		const Station *st = Station::GetIfValid(lg[node].Station());
		if (st == nullptr) continue;
		/* Peeps only get off where passengers are accepted, so only those stations share the buildings they cover. */
		if (lg[node].Demand() > 0) stations[node] = st;
		auto it = _peep_world.leisure.find(st->index);
		/* The pass counts outings per day in hundredths. */
		if (it != _peep_world.leisure.end()) leisure[node].outings = ClampTo<uint32_t>(CeilDivT<uint64_t>(it->second * span, PEEP_TICKS_PER_DAY * 100));
		leisure[node].reach = PeepLeisureReachTicks(st);
		if (leisure[node].outings > 0) outings = true;
		/* Family visits count at the first stop near home that reaches the family town, which need not count outings. */
		auto visits = _peep_world.family.lower_bound({st->index, TownID::Begin()});
		if (visits != _peep_world.family.end() && visits->first.first == st->index) outings = true;
		auto tours = _peep_world.tours.find(st->index);
		if (tours == _peep_world.tours.end()) continue;
		for (uint appetite = 0; appetite < PEEP_APPETITES; appetite++) {
			/* The pass counts tourism trips per day in ten-thousandths. */
			leisure[node].tours[appetite] = ClampTo<uint32_t>(CeilDivT<uint64_t>(static_cast<uint64_t>(tours->second[appetite]) * span, PEEP_TICKS_PER_DAY * 10000));
			if (leisure[node].tours[appetite] > 0) outings = true;
		}
	}
	if (!outings) return;
	const std::vector<PeepLeisureArea> areas = PeepLeisureAreas(stations);
	for (NodeID node = 0; node < lg.Size(); ++node) {
		leisure[node].mass = areas[node].mass;
		leisure[node].town = areas[node].town;
	}
	this->leisure = std::move(leisure);
	/* The walk graph is read here, on the main thread, since the job thread never reads the map's cache. */
	std::vector<TileIndex> places(lg.Size(), INVALID_TILE);
	for (NodeID node = 0; node < lg.Size(); ++node) {
		if (const Station *st = Station::GetIfValid(lg[node].Station()); st != nullptr) places[node] = StationWalkTile(st);
	}
	FindWalkingPairs(places, PEEP_WALK_TILES, this->walk_pairs);

	for (NodeID node = 0; node < lg.Size(); ++node) {
		const StationID home = lg[node].Station();
		for (auto it = _peep_world.family.lower_bound({home, TownID::Begin()}); it != _peep_world.family.end() && it->first.first == home; ++it) {
			/* The pass counts family visits per day in ten-thousandths. */
			const uint32_t visits = ClampTo<uint32_t>(CeilDivT<uint64_t>(it->second * span, PEEP_TICKS_PER_DAY * 10000));
			this->family.push_back({node, it->first.second, visits});
		}
	}

	/* The tables serve from the join on, so a town pulls as a festival in tables that join on a festival day or the day before one. */
	const uint64_t join_day = this->join_tick / PEEP_TICKS_PER_DAY;
	btree::btree_set<TownID> towns;
	for (const LeisureNode &node : this->leisure) {
		if (node.town != TownID::Invalid()) towns.insert(node.town);
	}
	for (const TownID id : towns) {
		const Town *town = Town::Get(id);
		const TownSights sights = PeepTownSights(id);
		uint8_t tags = PeepTownTags(town);
		if (IsPeepFestivalDay(id, join_day) || IsPeepFestivalDay(id, join_day + 1)) tags |= PEEP_TOWN_FESTIVAL;
		this->tour_towns.push_back({id, town->cache.population, sights.parks, sights.stadiums, tags, PeepTownDrawingRestaurants(id)});
	}
	for (const auto &[pair, interest] : _peep_world.interest) {
		if (towns.contains(pair.first) && towns.contains(pair.second)) this->tour_interest.push_back({pair.first, pair.second, interest});
	}
	this->tour_month = CalTime::CurMonth();
}

/** Copy how much of this graph's freight each node's station asks for, from the stocks of the industries it delivers to, on the main thread at spawn. */
void LinkGraphJob::GatherFreightWants()
{
	const LinkGraph &lg = this->link_graph;
	const CargoType cargo = lg.Cargo();
	if (PeepsMakePassengers(cargo)) return;

	std::vector<uint8_t> wants(lg.Size(), PEEP_WANT_EVEN);
	bool uneven = false;
	for (NodeID node = 0; node < lg.Size(); ++node) {
		if (lg[node].Demand() == 0) continue;
		const Station *st = Station::GetIfValid(lg[node].Station());
		if (st == nullptr) continue;
		wants[node] = StationCargoWant(st, cargo);
		if (wants[node] != PEEP_WANT_EVEN) uneven = true;
	}
	if (uneven) this->wants = std::move(wants);
}

/** Copy how often lines run over each edge of a graph whose riders are peeps, on the main thread at spawn. */
void LinkGraphJob::GatherHeadways()
{
	if (!this->peep_demand) return;
	const LinkGraph &lg = this->link_graph;
	const LineHopHeadways hops = FindLineHopHeadways(lg.Cargo());
	for (const auto &[nodes, edge] : lg.GetEdges()) {
		const auto [from, to] = nodes;
		if (from == to) continue;
		const auto hop = hops.find({lg[from].Station(), lg[to].Station()});
		this->headways.push_back(hop == hops.end() ? 0 : hop->second);
	}
}

/** Whether loaded peep demand and freight wants only name nodes of the graph, since the worker thread indexes node arrays with them. */
bool LinkGraphJob::PeepDemandFitsGraph() const
{
	const uint16_t size = this->Size();
	for (const Commute &commute : this->commutes) {
		if (commute.home >= size || commute.work >= size || commute.home == commute.work) return false;
	}
	for (const FamilyDemand &visit : this->family) {
		if (visit.origin >= size) return false;
	}
	const auto by_town = [](const TourTown &a, const TourTown &b) { return a.town < b.town; };
	if (std::ranges::adjacent_find(this->tour_towns, std::not_fn(by_town)) != this->tour_towns.end()) return false;
	const auto by_pair = [](const TourInterest &a, const TourInterest &b) { return std::tie(a.home, a.place) < std::tie(b.home, b.place); };
	if (std::ranges::adjacent_find(this->tour_interest, std::not_fn(by_pair)) != this->tour_interest.end() || this->tour_month >= 12) return false;
	if (!this->wants.empty() && this->wants.size() != size) return false;
	const auto joins_two = [](const auto &edge) { return edge.first.first != edge.first.second; };
	if (!this->headways.empty() && this->headways.size() != static_cast<size_t>(std::ranges::count_if(this->link_graph.GetEdges(), joins_two))) return false;
	for (size_t i = 0; i < this->walk_pairs.size(); i++) {
		const uint32_t pair = this->walk_pairs[i];
		if ((pair >> 16) >= (pair & 0xFFFF) || (pair & 0xFFFF) >= size || (i > 0 && pair <= this->walk_pairs[i - 1])) return false;
	}
	/* The equal scaler divides by the sum of the wants. A station sums its takers' wants, so any other figure is valid. */
	if (std::ranges::find(this->wants, 0) != this->wants.end()) return false;
	return this->leisure.empty() || this->leisure.size() == size;
}

/** Whether a walk with no stop joins the stations of nodes @p a and @p b, as the walk graph read at spawn says. */
bool LinkGraphJob::NodesWalk(NodeID a, NodeID b) const
{
	if (a == b) return true;
	const uint32_t pair = static_cast<uint32_t>(std::min(a, b)) << 16 | std::max(a, b);
	return std::ranges::binary_search(this->walk_pairs, pair);
}

/**
 * Set demand where peeps make the cargo: every commute both ways, between stations the graph joins.
 * @param job Job to set the demands for.
 * @param components Linked part of the graph each node belongs to.
 */
void DemandCalculator::SetPeepDemand(LinkGraphJob &job, const std::vector<uint32_t> &components)
{
	const uint size = job.Size();
	uint *matrix = job.demand_matrix.get();
	auto add = [&](NodeID from, NodeID to, uint32_t trips) {
		if (components[from] != components[to] || job[to].Demand() == 0) return;
		uint &cell = matrix[static_cast<size_t>(from) * size + to];
		if (cell == 0) job.demand_matrix_count++;
		cell = ClampTo<uint>(static_cast<uint64_t>(cell) + trips);
	};
	for (const LinkGraphJob::Commute &commute : job.Commutes()) {
		add(commute.home, commute.work, commute.trips);
		add(commute.work, commute.home, commute.trips);
	}
	this->SetLeisureDemand(job);
}

/** Places a node's peeps go out to beyond walking range, besides the area near home. */
static constexpr size_t LEISURE_CHOICES = 16;
/** Cap on one choice's weight, so a table's weights add up within 32 bits. */
static constexpr uint64_t LEISURE_MAX_WEIGHT = 1 << 26;
static_assert(LEISURE_MAX_WEIGHT * (LEISURE_CHOICES + 1) <= UINT32_MAX);

/** Stations of a family town that its visitors from one node spread over. */
static constexpr size_t FAMILY_CHOICES = 4;

/** Towns a node's peeps travel to for tourism, for each travel appetite. */
static constexpr size_t TOUR_CHOICES = 8;
static_assert(LEISURE_MAX_WEIGHT * TOUR_CHOICES <= UINT32_MAX);

/** Kinds of sights that pull tourists, each with its own strength and reach. */
enum class Sight : uint8_t {
	City,     ///< Pulls by its residents, with a reach that grows with them.
	Park,     ///< Pulls nearby towns, a town with several parks a little further.
	Stadium,
	Coast,    ///< Pulls in summer.
	Mountain, ///< Pulls in winter.
	Festival, ///< Pulls while the town's festival runs.
	Restaurant, ///< Pulls by its restaurants drawing visitors, a town with several a little further (DESIGN.md Restaurants as attractions).
	End,
};
static constexpr size_t SIGHTS = to_underlying(Sight::End);

/** How hard one kind of sight of a town pulls, and the ride one way past which it pulls half as hard. */
struct SightPull {
	uint64_t strength = 0;
	uint64_t reach = 0;
};

/*
 * The reaches are rides in ticks, so they cover the same distance on the map at any clock pace and more on faster vehicles (DESIGN.md Longer
 * peep day). Each was set as minutes at 11 ticks a minute.
 */
/** Ride past which a city of 1,000 residents pulls half as hard, 2 hours at 11 ticks a minute. It grows with the square root of the residents. */
static constexpr uint64_t TOUR_CITY_REACH_TICKS = 1'320;
static constexpr uint64_t TOUR_CITY_MIN_REACH_TICKS = 330;
static constexpr uint64_t TOUR_PARK_STRENGTH = 500;
/** Ride past which one park pulls half as hard. It grows with the square root of the parks. */
static constexpr uint64_t TOUR_PARK_REACH_TICKS = 495;
static constexpr uint64_t TOUR_STADIUM_STRENGTH = 3000;
static constexpr uint64_t TOUR_STADIUM_REACH_TICKS = 2'640;
/** Strength of a coast town in summer and of a mountain town in winter. */
static constexpr uint64_t TOUR_SEASON_STRENGTH = 2000;
static constexpr uint64_t TOUR_SEASON_REACH_TICKS = 3'960;
/** A festival town pulls with this plus half its residents, as far as its city pull reaches (DESIGN.md Town festivals). */
static constexpr uint64_t TOUR_FESTIVAL_STRENGTH = 1000;
/** A restaurant drawing visitors pulls twice as hard as a park, as far as a city of 1,000 for one. Its reach grows with the square root of their count. */
static constexpr uint64_t TOUR_RESTAURANT_STRENGTH = 1000;
static constexpr uint64_t TOUR_RESTAURANT_REACH_TICKS = 1'320;
/** Share of their season's strength coast and mountain towns pull with in each calendar month from January, in quarters. */
static constexpr std::array<uint64_t, 12> COAST_SEASON_QUARTERS = {1, 1, 1, 2, 3, 4, 4, 4, 3, 2, 1, 1};
static constexpr std::array<uint64_t, 12> MOUNTAIN_SEASON_QUARTERS = {4, 4, 3, 2, 1, 1, 1, 1, 1, 2, 3, 4};
/** Peeps whose own town has a kind of sight mostly skip that kind elsewhere, pulled a quarter as hard. */
static constexpr uint64_t TOUR_OWN_SIGHT_QUARTERS = 1;
/** Reach of each travel appetite, in halves of the normal reach. */
static constexpr std::array<uint64_t, PEEP_APPETITES> TOUR_APPETITE_REACH_HALVES = {1, 2, 6};
/** Interest stretches a town's reach towards a place up to this many times, half of that at one remembered visit per 100 residents. */
static constexpr uint64_t TOUR_INTEREST_MAX_STRETCH = 3;

/** How hard each kind of sight of @p town pulls in calendar month @p month. */
static std::array<SightPull, SIGHTS> TownSightPulls(const LinkGraphJob::TourTown &town, uint8_t month)
{
	std::array<SightPull, SIGHTS> pulls{};
	const uint64_t city_ticks = std::max(TOUR_CITY_MIN_REACH_TICKS, TOUR_CITY_REACH_TICKS * IntSqrt64(static_cast<uint64_t>(town.residents) * 1000) / 1000);
	pulls[to_underlying(Sight::City)] = {town.residents, city_ticks};
	if (town.parks > 0) pulls[to_underlying(Sight::Park)] = {TOUR_PARK_STRENGTH * town.parks, TOUR_PARK_REACH_TICKS * IntSqrt64(static_cast<uint64_t>(town.parks) * 1000000) / 1000};
	if (town.stadiums > 0) pulls[to_underlying(Sight::Stadium)] = {TOUR_STADIUM_STRENGTH * town.stadiums, TOUR_STADIUM_REACH_TICKS};
	if (town.tags & PEEP_TOWN_COAST) pulls[to_underlying(Sight::Coast)] = {TOUR_SEASON_STRENGTH * COAST_SEASON_QUARTERS[month] / 4, TOUR_SEASON_REACH_TICKS};
	if (town.tags & PEEP_TOWN_MOUNTAIN) pulls[to_underlying(Sight::Mountain)] = {TOUR_SEASON_STRENGTH * MOUNTAIN_SEASON_QUARTERS[month] / 4, TOUR_SEASON_REACH_TICKS};
	if (town.tags & PEEP_TOWN_FESTIVAL) pulls[to_underlying(Sight::Festival)] = {TOUR_FESTIVAL_STRENGTH + town.residents / 2, city_ticks};
	if (town.restaurants > 0) {
		const uint64_t reach = TOUR_RESTAURANT_REACH_TICKS * IntSqrt64(static_cast<uint64_t>(town.restaurants) * 1000000) / 1000;
		pulls[to_underlying(Sight::Restaurant)] = {TOUR_RESTAURANT_STRENGTH * town.restaurants, reach};
	}
	return pulls;
}

uint32_t PeepRestaurantPullShare(TownID id)
{
	const uint16_t restaurants = PeepTownDrawingRestaurants(id);
	if (restaurants == 0) return 0;
	const Town *town = Town::Get(id);
	const TownSights sights = PeepTownSights(id);
	uint8_t tags = PeepTownTags(town);
	/* As the job tags it, so the odds share the pull the tourist's table saw. */
	const uint64_t today = _scaled_tick_counter / PEEP_TICKS_PER_DAY;
	if (IsPeepFestivalDay(id, today) || IsPeepFestivalDay(id, today + 1)) tags |= PEEP_TOWN_FESTIVAL;
	const LinkGraphJob::TourTown copy{id, town->cache.population, sights.parks, sights.stadiums, tags, restaurants};
	const std::array<SightPull, SIGHTS> pulls = TownSightPulls(copy, CalTime::CurMonth());
	uint64_t total = 0;
	for (const SightPull &pull : pulls) total += pull.strength;
	return static_cast<uint32_t>(pulls[to_underlying(Sight::Restaurant)].strength * 65536 / total);
}

/** Which kinds of sights @p town has, so its own peeps mostly skip them elsewhere. Every town is a city of some size, so that kind never counts. */
static std::array<bool, SIGHTS> OwnSights(const LinkGraphJob::TourTown &town)
{
	std::array<bool, SIGHTS> own{};
	own[to_underlying(Sight::Park)] = town.parks > 0;
	own[to_underlying(Sight::Stadium)] = town.stadiums > 0;
	own[to_underlying(Sight::Coast)] = (town.tags & PEEP_TOWN_COAST) != 0;
	own[to_underlying(Sight::Mountain)] = (town.tags & PEEP_TOWN_MOUNTAIN) != 0;
	own[to_underlying(Sight::Restaurant)] = town.restaurants > 0;
	return own;
}

/** How far the interest of a town of @p residents in a place stretches its reach towards it, in 1024ths. */
static uint64_t InterestStretch(uint32_t interest, uint32_t residents)
{
	const uint64_t visits_per_100 = static_cast<uint64_t>(interest) * 100 * 1024 / (static_cast<uint64_t>(PEEP_INTEREST_PER_VISIT) * std::max<uint32_t>(residents, 100));
	return 1024 + (TOUR_INTEREST_MAX_STRETCH - 1) * 1024 * visits_per_100 / (visits_per_100 + 1024);
}

/** Links from each node, or into it, with their travel ticks. */
using LeisureLinks = std::vector<std::vector<std::pair<NodeID, uint64_t>>>;

/** Shortest travel ticks from @p origin over @p links to every node within @p max_ticks, UINT64_MAX for the others. */
static void FindRideTicks(const LeisureLinks &links, NodeID origin, uint64_t max_ticks, std::vector<uint64_t> &ticks)
{
	using Reached = std::pair<uint64_t, NodeID>;
	std::priority_queue<Reached, std::vector<Reached>, std::greater<>> queue;
	std::ranges::fill(ticks, UINT64_MAX);
	ticks[origin] = 0;
	queue.push({0, origin});
	while (!queue.empty()) {
		const auto [at, node] = queue.top();
		queue.pop();
		if (at > ticks[node]) continue;
		for (const auto &[to, link_ticks] : links[node]) {
			const uint64_t next = at + link_ticks;
			if (next > max_ticks || next >= ticks[to]) continue;
			ticks[to] = next;
			queue.push({next, to});
		}
	}
}

/**
 * Send each node's peep outings to the places it pulls, and back. A place pulls by the residents and jobs around it,
 * fading with the ride there and back past its reach. Only places with a ride back that fits in an outing count.
 * The node's own area, and places within walking range, keep the outings near home.
 * Family visits go to the biggest nodes of the family town, whatever the pull.
 * @param job Job to set the demands for.
 */
void DemandCalculator::SetLeisureDemand(LinkGraphJob &job)
{
	const std::vector<LinkGraphJob::LeisureNode> &leisure = job.Leisure();
	if (leisure.empty()) return;
	const uint size = job.Size();
	const LinkGraph &graph = job.Graph();
	uint *matrix = job.demand_matrix.get();
	job.leisure_choices.assign(size, {});
	job.family_choices.assign(size, {});

	btree::btree_map<TownID, std::vector<NodeID>> town_nodes;
	for (NodeID node = 0; node < size; node++) {
		if (leisure[node].town != TownID::Invalid() && leisure[node].mass > 0 && job[node].Demand() > 0) town_nodes[leisure[node].town].push_back(node);
	}
	const std::vector<LinkGraphJob::FamilyDemand> &family = job.Family();

	LeisureLinks outbound(size);
	LeisureLinks inbound(size);
	for (const auto &[nodes, edge] : graph.GetEdges()) {
		const auto [from, to] = nodes;
		if (from == to || edge.capacity == 0) continue;
		uint64_t link_ticks = edge.travel_time_sum / edge.capacity;
		if (link_ticks == 0) link_ticks = DistanceManhattan(graph[from].XY(), graph[to].XY()) * PEEP_UNTIMED_LINK_TICKS_PER_TILE;
		link_ticks = std::max<uint64_t>(link_ticks, 1);
		outbound[from].emplace_back(to, link_ticks);
		inbound[to].emplace_back(from, link_ticks);
	}

	/* At least one trip each way, so the plan gives peeps who draw the place a route. */
	const auto add_demand = [&](NodeID origin, NodeID place, uint64_t trips) {
		const uint64_t each_way = std::max<uint64_t>(1, trips);
		for (const auto &[from, to] : {std::pair{origin, place}, std::pair{place, origin}}) {
			uint &cell = matrix[static_cast<size_t>(from) * size + to];
			if (cell == 0) job.demand_matrix_count++;
			cell = ClampTo<uint>(static_cast<uint64_t>(cell) + each_way);
		}
	};

	const std::vector<LinkGraphJob::TourTown> &tour_towns = job.TourTowns();
	const std::vector<LinkGraphJob::TourInterest> &interests = job.TourInterests();
	std::vector<std::array<SightPull, SIGHTS>> sight_pulls;
	sight_pulls.reserve(tour_towns.size());
	for (const LinkGraphJob::TourTown &town : tour_towns) sight_pulls.push_back(TownSightPulls(town, job.TourMonth()));
	const auto find_tour_town = [&tour_towns](TownID town) {
		auto it = std::ranges::lower_bound(tour_towns, town, {}, &LinkGraphJob::TourTown::town);
		return it != tour_towns.end() && it->town == town ? static_cast<size_t>(it - tour_towns.begin()) : tour_towns.size();
	};
	job.tour_choices.assign(size, {});

	std::vector<uint64_t> there(size);
	std::vector<uint64_t> back(size);
	std::vector<LinkGraphJob::LeisureWeight> places;
	std::array<std::vector<LinkGraphJob::TourWeight>, PEEP_APPETITES> trips;
	for (NodeID origin = 0; origin < size; origin++) {
		const bool tours = std::ranges::any_of(leisure[origin].tours, [](uint32_t count) { return count > 0; });
		const auto visits = std::ranges::equal_range(family, origin, {}, &LinkGraphJob::FamilyDemand::origin);
		if ((leisure[origin].outings == 0 && !tours && visits.empty()) || job[origin].Demand() == 0) continue;
		/* Family too far for a day out is found within the tourism search. */
		const uint64_t max_ride = tours || !visits.empty() ? PEEP_TOUR_MAX_RIDE_TICKS : PEEP_OUTING_MAX_RIDE_TICKS;
		FindRideTicks(outbound, origin, max_ride, there);
		FindRideTicks(inbound, origin, max_ride, back);

		if (tours) {
			/* Each town pulls tourists to the node of it with the shortest ride, by the sights it has. */
			const TownID home_town = leisure[origin].town;
			const size_t home = find_tour_town(home_town);
			const std::array<bool, SIGHTS> own = home < tour_towns.size() ? OwnSights(tour_towns[home]) : std::array<bool, SIGHTS>{};
			const uint32_t home_residents = home < tour_towns.size() ? tour_towns[home].residents : 0;
			for (auto &list : trips) list.clear();
			for (const auto &[town, nodes] : town_nodes) {
				if (town == home_town) continue;
				const size_t place = find_tour_town(town);
				if (place == tour_towns.size()) continue;
				NodeID best = INVALID_NODE;
				uint64_t best_ride = UINT64_MAX;
				for (const NodeID to : nodes) {
					if (there[to] == UINT64_MAX || back[to] == UINT64_MAX) continue;
					if (job.NodesWalk(origin, to)) continue;
					const uint64_t ride = there[to] + back[to];
					if (best == INVALID_NODE || ride < best_ride || (ride == best_ride && leisure[to].mass > leisure[best].mass)) {
						best = to;
						best_ride = ride;
					}
				}
				if (best == INVALID_NODE) continue;
				const auto key = std::make_pair(home_town, town);
				auto heard = std::ranges::lower_bound(interests, key, {}, [](const LinkGraphJob::TourInterest &entry) { return std::make_pair(entry.home, entry.place); });
				const bool known = heard != interests.end() && heard->home == home_town && heard->place == town;
				const uint64_t stretch = known ? InterestStretch(heard->interest, home_residents) : 1024;
				const uint64_t time = best_ride / 2;
				for (uint appetite = 0; appetite < PEEP_APPETITES; appetite++) {
					if (leisure[origin].tours[appetite] == 0) continue;
					/* Homebodies never stay over, so they only go where a day is enough. */
					if (static_cast<PeepAppetite>(appetite) == PeepAppetite::Homebody && best_ride > PEEP_TOUR_DAY_MAX_RIDE_TICKS) continue;
					uint64_t weight = 0;
					for (size_t sight = 0; sight < SIGHTS; sight++) {
						const SightPull &pull = sight_pulls[place][sight];
						if (pull.strength == 0) continue;
						/* Capped, and the fading worked out in 1024ths, so the products below fit. */
						const uint64_t reach = std::min<uint64_t>(pull.reach * TOUR_APPETITE_REACH_HALVES[appetite] / 2 * stretch / 1024, 1 << 26);
						const uint64_t fading = (reach * reach * 1024) / std::max<uint64_t>(reach * reach + time * time, 1);
						const uint64_t strength = own[sight] ? pull.strength * TOUR_OWN_SIGHT_QUARTERS / 4 : pull.strength;
						weight += strength * fading / 1024;
					}
					weight = std::min(weight, LEISURE_MAX_WEIGHT);
					if (weight == 0) continue;
					trips[appetite].push_back({town, best, static_cast<PeepAppetite>(appetite), static_cast<uint32_t>(weight), static_cast<uint32_t>(best_ride)});
				}
			}
			const auto heavier = [](const LinkGraphJob::TourWeight &a, const LinkGraphJob::TourWeight &b) {
				return std::make_pair(a.weight, b.town) > std::make_pair(b.weight, a.town);
			};
			for (uint appetite = 0; appetite < PEEP_APPETITES; appetite++) {
				std::vector<LinkGraphJob::TourWeight> &list = trips[appetite];
				if (list.size() > TOUR_CHOICES) {
					std::ranges::partial_sort(list, list.begin() + TOUR_CHOICES, heavier);
					list.resize(TOUR_CHOICES);
				} else {
					std::ranges::sort(list, heavier);
				}
				uint64_t total = 0;
				for (const LinkGraphJob::TourWeight &trip : list) total += trip.weight;
				for (const LinkGraphJob::TourWeight &trip : list) {
					job.tour_choices[origin].push_back(trip);
					add_demand(origin, trip.node, static_cast<uint64_t>(leisure[origin].tours[appetite]) * trip.weight / total);
				}
			}
		}
		for (const LinkGraphJob::FamilyDemand &visit : visits) {
			auto nodes = town_nodes.find(visit.town);
			if (nodes == town_nodes.end()) continue;
			std::vector<LinkGraphJob::FamilyWeight> stops;
			for (const NodeID to : nodes->second) {
				/* Family a walk away needs no ride, so it gets ride time 0 and no demand. */
				const bool walk = job.NodesWalk(origin, to);
				if (!walk && (there[to] == UINT64_MAX || back[to] == UINT64_MAX)) continue;
				const uint64_t ride = walk ? 0 : there[to] + back[to];
				stops.push_back({visit.town, to, static_cast<uint32_t>(std::min<uint64_t>(leisure[to].mass, LEISURE_MAX_WEIGHT)), static_cast<uint32_t>(ride)});
			}
			/* Family too far for a day out is visited on a trip with a stay, found within the tourism search, but only where no stop of the town makes a day out. */
			const auto long_ride = [](const LinkGraphJob::FamilyWeight &stop) { return stop.ride_ticks > PEEP_OUTING_MAX_RIDE_TICKS; };
			if (!std::ranges::all_of(stops, long_ride)) std::erase_if(stops, long_ride);
			const auto bigger = [](const LinkGraphJob::FamilyWeight &a, const LinkGraphJob::FamilyWeight &b) {
				return std::make_pair(a.weight, b.node) > std::make_pair(b.weight, a.node);
			};
			std::ranges::sort(stops, bigger);
			if (stops.size() > FAMILY_CHOICES) stops.resize(FAMILY_CHOICES);
			uint64_t town_total = 0;
			for (const LinkGraphJob::FamilyWeight &stop : stops) town_total += stop.weight;
			for (const LinkGraphJob::FamilyWeight &stop : stops) {
				job.family_choices[origin].push_back(stop);
				if (stop.ride_ticks > 0) add_demand(origin, stop.node, static_cast<uint64_t>(visit.visits) * stop.weight / town_total);
			}
		}
		if (leisure[origin].outings == 0) continue;

		uint64_t near_home = leisure[origin].mass;
		places.clear();
		for (NodeID to = 0; to < size; to++) {
			if (to == origin || there[to] == UINT64_MAX || back[to] == UINT64_MAX || job[to].Demand() == 0) continue;
			const uint64_t ride = there[to] + back[to];
			if (ride > PEEP_OUTING_MAX_RIDE_TICKS) continue;
			/* Capped, and the fading worked out in 1024ths, so the products below fit. */
			const uint64_t reach = std::min<uint64_t>(leisure[to].reach, 1 << 26);
			const uint64_t time = ride / 2;
			const uint64_t fading = (reach * reach * 1024) / std::max<uint64_t>(reach * reach + time * time, 1);
			const uint64_t weight = std::min(leisure[to].mass * fading / 1024, LEISURE_MAX_WEIGHT);
			if (weight == 0) continue;
			if (job.NodesWalk(origin, to)) {
				near_home += weight;
				continue;
			}
			places.push_back({to, static_cast<uint32_t>(weight), static_cast<uint32_t>(ride)});
		}
		const auto heavier = [](const LinkGraphJob::LeisureWeight &a, const LinkGraphJob::LeisureWeight &b) {
			return std::make_pair(a.weight, b.node) > std::make_pair(b.weight, a.node);
		};
		if (places.size() > LEISURE_CHOICES) {
			std::ranges::partial_sort(places, places.begin() + LEISURE_CHOICES, heavier);
			places.resize(LEISURE_CHOICES);
		} else {
			std::ranges::sort(places, heavier);
		}

		near_home = std::min(near_home, LEISURE_MAX_WEIGHT);
		uint64_t total = near_home;
		for (const LinkGraphJob::LeisureWeight &place : places) total += place.weight;
		if (total == 0) continue;

		std::vector<LinkGraphJob::LeisureWeight> &choices = job.leisure_choices[origin];
		if (near_home > 0) choices.push_back({origin, static_cast<uint32_t>(near_home), 0});
		for (const LinkGraphJob::LeisureWeight &place : places) {
			choices.push_back(place);
			add_demand(origin, place.node, static_cast<uint64_t>(leisure[origin].outings) * place.weight / total);
		}
	}
}
