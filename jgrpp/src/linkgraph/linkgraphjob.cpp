/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file linkgraphjob.cpp Definition of link graph job classes used for cargo distribution. */

#include "../stdafx.h"
#include "../core/pool_func.hpp"
#include "../window_func.h"
#include "linkgraphjob.h"
#include "linkgraphschedule.h"
#include "../peeps/peep.h"
#include "../town.h"
#include "../vehicle_base.h"

#include "../safeguards.h"

/* Initialize the link-graph-job-pool */
LinkGraphJobPool _link_graph_job_pool("LinkGraphJob");
INSTANTIATE_POOL_METHODS(LinkGraphJob)

/**
 * Static instance of an invalid path.
 * Note: This instance is created on task start.
 *       Lazy creation on first usage results in a data race between the CDist threads.
 */
/* static */ Path *Path::invalid_path = new Path(INVALID_NODE, true);

static ScaledTickCounter GetLinkGraphJobJoinTick(uint duration_multiplier)
{
	ScaledTickCounter ticks = (_settings_game.linkgraph.recalc_time * DAY_TICKS * duration_multiplier) / SECONDS_PER_DAY;
	return ticks + _scaled_tick_counter;
}

/**
 * Create a link graph job from a link graph. The link graph will be copied so
 * that the calculations don't interfere with the normal operations on the
 * original. The job is immediately started.
 * @param index Index into the LinkGraphJob pool.
 * @param orig Original LinkGraph to be copied.
 */
LinkGraphJob::LinkGraphJob(LinkGraphJobID index, const LinkGraph &orig, uint duration_multiplier) :
		PoolItemBase(index),
		/* Copying the link graph here also copies its index member.
		 * This is on purpose. */
		link_graph(orig),
		settings(_settings_game.linkgraph),
		join_tick(GetLinkGraphJobJoinTick(duration_multiplier)),
		start_tick(_scaled_tick_counter),
		day_length_factor(::DayLengthFactor()),
		job_completed(false),
		job_aborted(false)
{
	this->GatherPeepDemand();
	this->GatherFreightWants();
	this->GatherHeadways();
}

void LinkGraphJob::SetJobGroup(std::shared_ptr<LinkGraphJobGroup> group)
{
	this->group = std::move(group);
}

/**
 * Join the calling thread with this job's thread if threading is enabled.
 */
void LinkGraphJob::JoinThread()
{
	if (this->group != nullptr) {
		this->group->JoinThread();
		this->group.reset();
	}
}

/**
 * Join the link graph job thread, if not already joined.
 */
LinkGraphJob::~LinkGraphJob()
{
	this->JoinThread();
}

/**
 * Join the link graph job thread, then merge/apply it.
 */
void LinkGraphJob::FinaliseJob()
{
	this->JoinThread();

	/* If the job has been aborted, the job state is invalid.
	 * This should never be reached, as once the job has been marked as aborted
	 * the only valid job operation is to clear the LinkGraphJob pool. */
	assert(!this->IsJobAborted());

	/* Link graph has been merged into another one. */
	if (!LinkGraph::IsValidID(this->link_graph.index)) return;

	const CargoType cargo = this->Cargo();
	const uint16_t size = this->Size();
	const LinkGraph *lg = LinkGraph::Get(this->link_graph.index);

	/* Nodes whose station was deleted or moved to another graph during the job carry nothing over. */
	std::vector<bool> stale(size);
	for (NodeID node_id = 0; node_id < size; ++node_id) {
		const Station *st = Station::GetIfValid((*this)[node_id].Station());
		stale[node_id] = st == nullptr || st->goods[cargo].link_graph != this->link_graph.index || st->goods[cargo].node != node_id;
	}
	auto link_alive = [&](NodeID from, NodeID to) {
		return !stale[from] && !stale[to] && lg->GetConstEdge(from, to).LastUpdate() != EconTime::INVALID_DATE;
	};

	/* Routes over a link that died during the job are dropped. The rest become
	 * the station plan, and feed the per-station next hop summary shown in the GUI. */
	std::vector<std::vector<CargoRoute>> plans(size);
	std::vector<btree::btree_map<StationID, uint>> planned(size);
	for (NodeID node_id = 0; node_id < size; ++node_id) {
		if (stale[node_id]) continue;
		for (const auto &[hops, flow] : (*this)[node_id].Routes()) {
			bool alive = true;
			NodeID prev = node_id;
			for (NodeID hop : hops) {
				if (!link_alive(prev, hop)) {
					alive = false;
					break;
				}
				prev = hop;
			}
			if (!alive) continue;

			CargoRoute route;
			route.flow = flow;
			prev = node_id;
			for (NodeID hop : hops) {
				route.hops.push_back((*this)[hop].Station());
				planned[prev][(*this)[hop].Station()] += flow;
				prev = hop;
			}
			planned[prev][(*this)[prev].Station()] += flow;
			plans[node_id].push_back(std::move(route));
		}
	}

	/* Packets still following a route keep it alive across plans. */
	std::vector<bool> in_graph(Station::GetPoolSize());
	for (NodeID node_id = 0; node_id < size; ++node_id) {
		if (!stale[node_id]) in_graph[(*this)[node_id].Station().base()] = true;
	}
	btree::btree_map<StationID, btree::btree_set<RouteID>> referenced;
	auto reference = [&](const CargoPacket *cp) {
		const StationID route_station = cp->GetRouteStation();
		if (route_station == StationID::Invalid() || !in_graph[route_station.base()]) return;
		referenced[route_station].insert(cp->GetRouteID());
	};
	for (const Station *st : Station::Iterate()) {
		const GoodsEntryData *ged = st->goods[cargo].data.get();
		if (ged == nullptr) continue;
		for (StationCargoList::ConstIterator it = ged->cargo.Packets()->begin(); it != ged->cargo.Packets()->end(); ++it) reference(*it);
	}
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->cargo_type != cargo) continue;
		for (const CargoPacket *cp : *v->cargo.Packets()) reference(cp);
	}

	for (NodeID node_id = 0; node_id < size; ++node_id) {
		if (stale[node_id]) continue;
		Station *st = Station::Get((*this)[node_id].Station());
		GoodsEntry &ge = st->goods[cargo];
		GoodsEntryData &ged = ge.CreateData();

		ged.routes.Install(std::move(plans[node_id]), referenced[st->index]);
		ged.planned_via = std::move(planned[node_id]);
		ged.cargo.RouteUnrouted(&ge, cargo, st->index);
		ged.arrivals.Prune();

		ge.RemoveDataIfUnused();
		InvalidateWindowData(WindowClass::StationView, st->index, cargo);

		if (!this->peep_demand) continue;
		std::vector<LeisureChoice> choices;
		if (node_id < this->leisure_choices.size()) {
			for (const LeisureWeight &choice : this->leisure_choices[node_id]) {
				if (!stale[choice.node]) choices.push_back({(*this)[choice.node].Station(), choice.weight, choice.ride_ticks});
			}
		}
		InstallPeepLeisureTable(st->index, std::move(choices));

		std::vector<FamilyChoice> family;
		if (node_id < this->family_choices.size()) {
			for (const FamilyWeight &choice : this->family_choices[node_id]) {
				if (!stale[choice.node] && Town::IsValidID(choice.town)) family.push_back({choice.town, (*this)[choice.node].Station(), choice.weight, choice.ride_ticks});
			}
		}
		InstallPeepFamilyTable(st->index, std::move(family));

		std::vector<TourChoice> tours;
		if (node_id < this->tour_choices.size()) {
			for (const TourWeight &choice : this->tour_choices[node_id]) {
				if (!stale[choice.node] && Town::IsValidID(choice.town)) tours.push_back({choice.town, (*this)[choice.node].Station(), choice.appetite, choice.weight, choice.ride_ticks});
			}
		}
		InstallPeepTourTable(st->index, std::move(tours));
	}
}

/**
 * Initialize the link graph job: Resize nodes and edges and populate them.
 * This is done after the constructor so that we can do it in the calculation
 * thread without delaying the main game.
 */
void LinkGraphJob::Init()
{
	uint size = this->Size();
	this->nodes.resize(size);
	for (uint i = 0; i < size; ++i) {
		this->nodes[i].Init(this->link_graph[i].Supply(), this->wants.empty() ? PEEP_WANT_EVEN : this->wants[i]);
	}

	/* Prioritize the fastest route for passengers, mail and express cargo,
	 * and the shortest route for other classes of cargo.
	 * In-between stops are punished with a 1 tile or 1 day penalty. */
	const bool express = IsLinkGraphCargoExpress(this->Cargo());
	const uint16_t aircraft_link_scale = this->Settings().aircraft_link_scale;

	size_t edge_count = 0;
	for (auto &it : this->link_graph.GetEdges()) {
		if (it.first.first == it.first.second) continue;
		edge_count++;
	}

	this->edges.resize(edge_count);
	size_t start_idx = 0;
	size_t idx = 0;
	NodeID last_from = INVALID_NODE;
	auto flush = [&]() {
		if (last_from == INVALID_NODE) return;
		this->nodes[last_from].edges = { this->edges.data() + start_idx, idx - start_idx };
	};
	for (auto &it : this->link_graph.GetEdges()) {
		if (it.first.first == it.first.second) continue;

		if (it.first.first != last_from) {
			flush();
			last_from = it.first.first;
			start_idx = idx;
		}

		LinkGraph::ConstEdge edge(it.second);

		auto calculate_distance = [&]() {
			return DistanceMaxPlusManhattan((*this)[it.first.first].XY(), (*this)[it.first.second].XY()) + 1;
		};

		uint distance_anno;
		if (express) {
			/* Compute a default travel time from the distance and an average speed of 1 tile/day. */
			distance_anno = (edge.TravelTime() != 0) ? edge.TravelTime() + DAY_TICKS : calculate_distance() * DAY_TICKS;
		} else {
			distance_anno = calculate_distance();
		}

		if (edge.LastAircraftUpdate() != EconTime::INVALID_DATE && aircraft_link_scale > 100) {
			distance_anno *= aircraft_link_scale;
			distance_anno /= 100;
		}

		this->edges[idx].InitEdge(it.first.first, it.first.second, ClampTo<uint>(static_cast<uint64_t>(edge.Capacity()) * this->FlowParts()), distance_anno,
				this->headways.empty() ? 0 : this->headways[idx]);
		idx++;
	}
	flush();
}

/**
 * Initialize a Linkgraph job node. The underlying memory is expected to be
 * freshly allocated, without any constructors having been called.
 * @param supply Initial undelivered supply.
 */
void LinkGraphJob::NodeAnnotation::Init(uint supply, uint8_t want)
{
	this->undelivered_supply = supply;
	this->received_demand = 0;
	this->want = want;
}

/**
 * Add this path as a new child to the given base path, thus making this path
 * a "fork" of the base path.
 * @param base Path to fork from.
 * @param cap Maximum capacity of the new leg.
 * @param free_cap Remaining free capacity of the new leg.
 * @param dist Distance of the new leg.
 */
void Path::Fork(Path *base, uint cap, int free_cap, uint dist)
{
	this->capacity = std::min(base->capacity, cap);
	this->free_capacity = std::min(base->free_capacity, free_cap);
	this->distance = base->distance + dist;
	assert(this->distance > 0);
	if (this->GetParent() != base) {
		this->Detach();
		this->SetParent(base);
		base->num_children++;
	}
	this->origin = base->origin;
}

/**
 * Push some flow along a path and register the path in the nodes it passes if
 * successful.
 * @param new_flow Amount of flow to push.
 * @param job Link graph job this node belongs to.
 * @param max_saturation Maximum saturation of edges.
 * @return Amount of flow actually pushed.
 */
uint Path::AddFlow(uint new_flow, LinkGraphJob &job, uint max_saturation)
{
	if (this->GetParent() != nullptr) {
		LinkGraphJob::Edge &edge = job[this->GetParent()->node].GetEdgeTo(this->node);
		if (max_saturation != UINT_MAX) {
			uint usable_cap = ClampTo<uint>(static_cast<uint64_t>(edge.Capacity()) * max_saturation / 100);
			if (usable_cap > edge.Flow()) {
				new_flow = std::min(new_flow, usable_cap - edge.Flow());
			} else {
				return 0;
			}
		}
		new_flow = this->GetParent()->AddFlow(new_flow, job, max_saturation);
		if (this->flow == 0 && new_flow > 0) {
			job[this->GetParent()->node].Paths().push_back(this);
		}
		edge.AddFlow(new_flow);
	}
	this->flow += new_flow;
	return new_flow;
}

/**
 * Create a leg of a path in the link graph.
 * @param n Id of the link graph node this path passes.
 * @param source If true, this is the first leg of the path.
 */
Path::Path(NodeID n, bool source) :
	distance(source ? 0 : UINT_MAX),
	capacity(source ? UINT_MAX : 0),
	free_capacity(source ? INT_MAX : INT_MIN),
	flow(0), node(n), origin(source ? n : INVALID_NODE),
	num_children(0), parent_storage(0)
{}

