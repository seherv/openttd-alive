/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargoroute.cpp Routes that cargo follows from the station it was created at. */

#include "stdafx.h"
#include "cargoroute.h"
#include "cargopacket.h"
#include "core/math_func.hpp"
#include "core/random_func.hpp"
#include "linkgraph/linkgraph.h"
#include "peeps/peep_line.h"
#include "station_base.h"
#include "vehicle_base.h"

#include <map>

#include "safeguards.h"

/**
 * The station after a given one on this route.
 * @param origin Station the route starts at.
 * @param at Station to look up.
 * @return The next hop, or StationID::Invalid() if "at" is the destination, not on the route, or the link on from it is gone.
 */
StationID CargoRoute::NextHop(StationID origin, StationID at) const
{
	if (at == origin) return this->broken_at == NO_BREAK ? this->hops.front() : StationID::Invalid();
	for (size_t i = 0; i + 1 < this->hops.size(); i++) {
		if (this->hops[i] != at) continue;
		/* A dead link further on is found out there. One at the next hop is known now. */
		return this->broken_at <= i + 1 ? StationID::Invalid() : this->hops[i + 1];
	}
	return StationID::Invalid();
}

/**
 * Look up a route by ID.
 * @param id ID of the route.
 * @return The route, or nullptr if no such route exists.
 */
const CargoRoute *CargoRouteTable::Get(RouteID id) const
{
	auto it = this->routes.find(id);
	return it != this->routes.end() ? &it->second : nullptr;
}

/**
 * Draw one usable route at random. Each route's chance is its planned flow.
 * @return A route ID, or INVALID_ROUTE if no route is usable.
 */
RouteID CargoRouteTable::Pick() const
{
	if (this->picker.empty()) return INVALID_ROUTE;
	uint64_t rand = RandomRange(ClampTo<uint32_t>(this->picker.back().first));
	auto it = std::upper_bound(this->picker.begin(), this->picker.end(), rand, [](uint64_t value, const std::pair<uint64_t, RouteID> &entry) { return value < entry.first; });
	return it->second;
}

/** Next free ID. IDs wrap, so one that a lingering route still holds is skipped. */
RouteID CargoRouteTable::AllocateID()
{
	while (this->next_id == INVALID_ROUTE || this->routes.contains(this->next_id)) this->next_id++;
	return this->next_id++;
}

/**
 * Replace the plan. Routes the new plan repeats keep their ID. The rest go
 * stale and drop once no packet refers to them.
 * @param plan Routes of the new plan.
 * @param referenced IDs of routes that packets still follow.
 */
void CargoRouteTable::Install(std::vector<CargoRoute> &&plan, const btree::btree_set<RouteID> &referenced)
{
	std::map<std::vector<StationID>, RouteID> by_hops;
	for (auto &[id, route] : this->routes) {
		route.stale = true;
		by_hops.emplace(route.hops, id);
	}
	for (CargoRoute &route : plan) {
		auto it = by_hops.find(route.hops);
		if (it == by_hops.end()) {
			this->routes.emplace(this->AllocateID(), std::move(route));
			continue;
		}
		CargoRoute &kept = this->routes[it->second];
		kept.stale = false;
		kept.broken_at = CargoRoute::NO_BREAK;
		kept.flow = route.flow;
	}
	for (auto it = this->routes.begin(); it != this->routes.end();) {
		if (it->second.stale && !referenced.contains(it->first)) {
			it = this->routes.erase(it);
		} else {
			++it;
		}
	}
	this->RebuildPicker();
}

/**
 * Add a route read from a savegame under its saved ID.
 * @param id Saved ID of the route.
 * @param route The route.
 * @return The ID it was stored under.
 */
RouteID CargoRouteTable::Load(RouteID id, CargoRoute &&route)
{
	this->routes.emplace(id, std::move(route));
	this->next_id = std::max<RouteID>(this->next_id, id + 1);
	return id;
}

/** Recompute the cumulative flows that Pick() draws from. */
void CargoRouteTable::RebuildPicker()
{
	this->picker.clear();
	this->destinations.clear();
	uint64_t total = 0;
	for (const auto &[id, route] : this->routes) {
		if (!route.Usable() || route.flow == 0) continue;
		total += route.flow;
		this->picker.emplace_back(total, id);
		this->destinations.insert(route.Destination());
	}
}

/**
 * Break every route that travels a link.
 * @param origin Station these routes start at.
 * @param from Start of the dead link.
 * @param to End of the dead link.
 */
void CargoRouteTable::MarkBroken(StationID origin, StationID from, StationID to)
{
	bool changed = false;
	for (auto &[id, route] : this->routes) {
		StationID prev = origin;
		for (size_t i = 0; i < route.hops.size(); i++) {
			if (prev == from && route.hops[i] == to && i < route.broken_at) {
				route.broken_at = static_cast<uint16_t>(i);
				changed = true;
				break;
			}
			prev = route.hops[i];
		}
	}
	if (changed) this->RebuildPicker();
}

/**
 * Break every route that passes through or ends at a station.
 * @param station Station that is going away.
 */
void CargoRouteTable::MarkBrokenVia(StationID station)
{
	bool changed = false;
	for (auto &[id, route] : this->routes) {
		for (size_t i = 0; i < route.hops.size(); i++) {
			if (route.hops[i] != station || i >= route.broken_at) continue;
			route.broken_at = static_cast<uint16_t>(i);
			changed = true;
			break;
		}
	}
	if (changed) this->RebuildPicker();
}

/** Drop every route. */
void CargoRouteTable::Clear()
{
	this->routes.clear();
	this->picker.clear();
	this->destinations.clear();
}

/**
 * Break every route in a link graph that travels a link, so no new cargo
 * takes it and cargo on the way replans at its next station.
 * @param lg Link graph the link belongs to.
 * @param cargo Type of cargo.
 * @param from Start of the dead link.
 * @param to End of the dead link.
 */
void MarkRoutesBroken(const LinkGraph *lg, CargoType cargo, StationID from, StationID to)
{
	for (NodeID node = 0; node < lg->Size(); ++node) {
		Station *st = Station::Get((*lg)[node].Station());
		GoodsEntryData *ged = st->goods[cargo].data.get();
		if (ged != nullptr) ged->routes.MarkBroken(st->index, from, to);
	}
}

/**
 * Visit every planned route of a cargo that passes through or ends at a station.
 * @param station Station the routes pass.
 * @param cargo Type of cargo.
 * @param origin Only routes starting here, or StationID::Invalid() for all origins in the station's link graph.
 * @param visit Called with the origin, the next hop after the station (the station itself when the route ends there) and the route.
 */
void ForEachRouteThrough(StationID station, CargoType cargo, StationID origin, const std::function<void(StationID, StationID, const CargoRoute &)> &visit)
{
	auto visit_origin = [&](const Station *st) {
		const GoodsEntryData *ged = st->goods[cargo].data.get();
		if (ged == nullptr) return;
		for (const auto &[id, route] : ged->routes) {
			if (!route.Usable()) continue;
			StationID next = route.NextHop(st->index, station);
			if (next == StationID::Invalid()) {
				if (route.Destination() != station) continue;
				next = station;
			}
			visit(st->index, next, route);
		}
	};

	if (origin != StationID::Invalid()) {
		const Station *st = Station::GetIfValid(origin);
		if (st != nullptr) visit_origin(st);
		return;
	}
	const Station *here = Station::Get(station);
	const LinkGraph *lg = LinkGraph::GetIfValid(here->goods[cargo].link_graph);
	if (lg == nullptr) return;
	for (NodeID node = 0; node < lg->Size(); ++node) {
		visit_origin(Station::Get((*lg)[node].Station()));
	}
}

/** The route @p cp of @p cargo follows, or nullptr when it is gone. */
static const CargoRoute *RouteOf(const CargoPacket *cp, CargoType cargo)
{
	const Station *st = Station::GetIfValid(cp->GetRouteStation());
	if (st == nullptr) return nullptr;
	const GoodsEntryData *ged = st->goods[cargo].data.get();
	return ged != nullptr ? ged->routes.Get(cp->GetRouteID()) : nullptr;
}

/**
 * The station after a given one on the route a packet follows.
 * @param cp The packet.
 * @param cargo Type of the cargo.
 * @param at Station the packet is at.
 * @return The next hop, or StationID::Invalid() if the route is gone, broken, or does not lead on from here.
 */
StationID RouteNextHop(const CargoPacket *cp, CargoType cargo, StationID at)
{
	const CargoRoute *route = RouteOf(cp, cargo);
	return route != nullptr ? route->NextHop(cp->GetRouteStation(), at) : StationID::Invalid();
}

/** The stops a route from @p first with @p hops has left after @p at, or nothing when @p at is not on it. */
static std::optional<std::span<const StationID>> HopsAfter(std::span<const StationID> hops, StationID first, StationID at)
{
	if (at == first) return hops;
	const auto here = std::ranges::find(hops, at);
	if (here == hops.end()) return std::nullopt;
	return hops.subspan(here - hops.begin() + 1);
}

/** Whether the vehicle still calls at a stop left on the route of @p cp. */
bool RideAhead::CallsOnRoute(const CargoPacket *cp) const
{
	const CargoRoute *route = RouteOf(cp, this->cargo);
	if (route == nullptr) return false;
	const std::span<const StationID> hops{route->hops};
	std::optional<std::span<const StationID>> left = HopsAfter(hops, cp->GetRouteStation(), this->station);
	if (!left.has_value()) left = HopsAfter(hops, cp->GetRouteStation(), this->came_from);
	/* At the second stop in a row off its route, the first one kept it aboard only for a stop still ahead. */
	return std::ranges::any_of(left.value_or(hops), [this](StationID stop) { return std::ranges::find(*this->calls, stop) != this->calls->end(); });
}

/**
 * Whether a packet stays aboard though its vehicle does not go to its next hop next: the vehicle still brings it to its
 * destination or to a stop left on its route, and no other vehicle takes it from here as planned.
 * @param cp The packet, which has a destination.
 * @param cargo_next Its next hop from here, or StationID::Invalid() if its route does not lead on.
 * @return True if it stays aboard.
 */
bool RideAhead::TakesOn(const CargoPacket *cp, StationID cargo_next)
{
	/* With no next stop the vehicle puts everything off, and freight sent back to its pickup has arrived. */
	if (!this->stops_next || cp->GetDestination() == this->station) return false;
	if (!this->calls.has_value()) this->calls = CallsBeforeReturn(this->front, this->front->cur_implicit_order_index, this->station, this->came_from, this->cargo);
	const bool calls_at_destination = std::ranges::find(*this->calls, cp->GetDestination()) != this->calls->end();
	if (!calls_at_destination && !this->CallsOnRoute(cp)) return false;
	/* Sent back to the stop it just came from, it would go in a circle. */
	if (cargo_next == StationID::Invalid() || cargo_next == this->came_from) return true;
	const auto [known, added] = this->driven.try_emplace(cargo_next, false);
	if (added) known->second = IsLinkDriven(this->station, cargo_next, this->cargo, this->front);
	return !known->second;
}

/**
 * Whether only vehicles that do not load here serve the link to a next hop.
 * @param cargo Type of the cargo.
 * @param via Next hop.
 * @return True if cargo cannot board here for that link.
 */
bool GoodsEntry::IsLinkRestricted(CargoType cargo, StationID via) const
{
	const Station *to = Station::GetIfValid(via);
	if (to == nullptr || to->goods[cargo].link_graph != this->link_graph) return false;
	const LinkGraph *lg = LinkGraph::GetIfValid(this->link_graph);
	if (lg == nullptr) return false;
	LinkGraph::ConstEdge edge = lg->GetConstEdge(this->node, to->goods[cargo].node);
	return edge.LastUpdate() != EconTime::INVALID_DATE && edge.LastUnrestrictedUpdate() == EconTime::INVALID_DATE;
}

/** Collect the routes of other origins in the link graph that pass through this station. */
void RouteFinder::Scan()
{
	this->scanned = true;
	const LinkGraph *lg = LinkGraph::GetIfValid(this->ge->link_graph);
	if (lg == nullptr) return;
	for (NodeID node = 0; node < lg->Size(); ++node) {
		const Station *origin = Station::Get((*lg)[node].Station());
		if (origin->index == this->station) continue;
		const GoodsEntryData *ged = origin->goods[this->cargo].data.get();
		if (ged == nullptr) continue;
		for (const auto &[id, route] : ged->routes) {
			if (!route.Usable()) continue;
			const StationID next = route.NextHop(origin->index, this->station);
			if (next == StationID::Invalid()) continue;
			this->through[route.Destination()].push_back({origin->index, id, next, route.flow});
		}
	}
}

/**
 * Whether cargo here can set off towards a next hop.
 * @param next The next hop.
 * @param avoid Stations the cargo may not set off to.
 * @return True if the hop is allowed and its link loads here.
 */
bool RouteFinder::CanBoard(StationID next, std::span<const StationID> avoid) const
{
	if (std::ranges::find(avoid, next) != avoid.end()) return false;
	return !this->ge->IsLinkRestricted(this->cargo, next);
}

/**
 * Put a packet on a route from here to a destination, if one is usable.
 * @param cp The packet.
 * @param destination Where the packet wants to go.
 * @param avoid Stations the route may not start with.
 * @param through Whether routes of other origins passing here count too.
 * @return The route's next hop from here, or StationID::Invalid() if no route fits. The packet is untouched then.
 */
StationID RouteFinder::Find(CargoPacket *cp, StationID destination, std::span<const StationID> avoid, bool through)
{
	if (destination == StationID::Invalid() || destination == this->station) return StationID::Invalid();

	uint64_t total = 0;
	if (this->ge->data != nullptr) {
		for (const auto &[id, route] : this->ge->data->routes) {
			if (route.Usable() && route.Destination() == destination && this->CanBoard(route.FirstHop(), avoid)) total += route.flow;
		}
	}
	if (through && !this->scanned) this->Scan();
	auto through_it = through ? this->through.find(destination) : this->through.end();
	std::span<const Candidate> candidates = through_it != this->through.end() ? std::span<const Candidate>(through_it->second) : std::span<const Candidate>();
	for (const Candidate &candidate : candidates) {
		if (this->CanBoard(candidate.next, avoid)) total += candidate.flow;
	}
	if (total == 0) return StationID::Invalid();

	uint64_t rand = RandomRange(ClampTo<uint32_t>(total));
	if (this->ge->data != nullptr) {
		for (const auto &[id, route] : this->ge->data->routes) {
			if (!route.Usable() || route.Destination() != destination || !this->CanBoard(route.FirstHop(), avoid)) continue;
			if (rand < route.flow) {
				cp->SetRoute(destination, this->station, id);
				return route.FirstHop();
			}
			rand -= route.flow;
		}
	}
	for (const Candidate &candidate : candidates) {
		if (!this->CanBoard(candidate.next, avoid)) continue;
		if (rand < candidate.flow) {
			cp->SetRoute(destination, candidate.origin, candidate.id);
			return candidate.next;
		}
		rand -= candidate.flow;
	}
	NOT_REACHED();
}

/**
 * Give a packet whose route no longer leads on a new way from here. It tries
 * its destination, then home, else it drops its route and waits for the next plan.
 * @param cp The packet, which has a destination.
 * @param avoid Stations the new route may not start with.
 * @return The new next hop, or StationID::Invalid() if the packet waits.
 */
StationID RouteFinder::Replan(CargoPacket *cp, std::span<const StationID> avoid)
{
	StationID next = this->Find(cp, cp->GetDestination(), avoid);
	if (next != StationID::Invalid()) return next;

	/* Peeps get off and find their own way instead of riding back to where they boarded. */
	const StationID home = cp->GetFirstStation();
	if (home != cp->GetDestination() && !cp->GetPeepTrip().IsValid()) next = this->Find(cp, home, avoid);
	if (next != StationID::Invalid()) return next;

	cp->ClearRoute();
	return StationID::Invalid();
}

/** Whether cargo first loaded at @p home can go to @p destination: never back to its origin, nor to a taker that stopped accepting since the plan. */
bool RouteFinder::Takes(StationID home, StationID destination) const
{
	const Station *st = Station::GetIfValid(destination);
	return destination != home && st != nullptr && st->goods[this->cargo].status.Test(GoodsEntry::State::Acceptance);
}

/**
 * Whether Pick has a route from here for stranded cargo.
 * @param home Where the cargo was first loaded.
 * @param except Destinations that do not count.
 * @return True if a planned route leads on to another taker.
 */
bool RouteFinder::CanPick(StationID home, std::span<const StationID> except)
{
	const auto counts = [&](StationID destination, StationID next, uint32_t flow) {
		return flow > 0 && std::ranges::find(except, destination) == except.end() && this->CanBoard(next, {}) && this->Takes(home, destination);
	};
	if (this->ge->data != nullptr) {
		for (const auto &[id, route] : this->ge->data->routes) {
			if (route.Usable() && counts(route.Destination(), route.FirstHop(), route.flow)) return true;
		}
	}
	if (!this->scanned) this->Scan();
	return std::ranges::any_of(this->through, [&](const auto &entry) {
		return std::ranges::any_of(entry.second, [&](const Candidate &candidate) { return counts(entry.first, candidate.next, candidate.flow); });
	});
}

/**
 * Give new or undirected cargo a route from here, drawn by planned flow, to a
 * station that takes the cargo now. The station's own routes are drawn first.
 * Stranded cargo that finds none takes a route passing through. New cargo
 * stays undirected instead, and boards any vehicle until a plan routes it.
 * @param cp The packet.
 * @param stranded Whether the cargo may take a route of another origin.
 * @return The route's next hop, or StationID::Invalid() if the packet stays undirected.
 */
StationID RouteFinder::Pick(CargoPacket *cp, bool stranded)
{
	const StationID home = cp->GetFirstStation();
	const auto takes = [&](StationID destination) { return this->Takes(home, destination); };
	if (this->ge->data != nullptr) {
		RouteID id = this->ge->data->routes.Pick();
		if (id != INVALID_ROUTE && !takes(this->ge->data->routes.Get(id)->Destination())) id = this->PickTaking(takes);
		if (id != INVALID_ROUTE) {
			const CargoRoute *route = this->ge->data->routes.Get(id);
			const StationID destination = route->Destination();
			const StationID first = route->FirstHop();
			if (!this->ge->IsLinkRestricted(this->cargo, first)) {
				cp->SetRoute(destination, this->station, id);
				return first;
			}
			return this->Find(cp, destination, {&first, 1});
		}
	}

	if (!stranded) return StationID::Invalid();
	if (!this->scanned) this->Scan();
	uint64_t total = 0;
	for (const auto &[destination, candidates] : this->through) {
		if (!takes(destination)) continue;
		for (const Candidate &candidate : candidates) total += candidate.flow;
	}
	if (total == 0) return StationID::Invalid();
	uint64_t rand = RandomRange(ClampTo<uint32_t>(total));
	for (const auto &[destination, candidates] : this->through) {
		if (!takes(destination)) continue;
		for (const Candidate &candidate : candidates) {
			if (rand < candidate.flow) return this->Find(cp, destination, {});
			rand -= candidate.flow;
		}
	}
	NOT_REACHED();
}

/**
 * Draw one of the station's own usable routes by planned flow, among those whose destination passes a test.
 * @param takes Test of a destination.
 * @return The route, or #INVALID_ROUTE if none passes.
 */
template <typename T>
RouteID RouteFinder::PickTaking(const T &takes) const
{
	uint64_t total = 0;
	for (const auto &[id, route] : this->ge->data->routes) {
		if (route.Usable() && takes(route.Destination())) total += route.flow;
	}
	if (total == 0) return INVALID_ROUTE;
	uint64_t rand = RandomRange(ClampTo<uint32_t>(total));
	for (const auto &[id, route] : this->ge->data->routes) {
		if (!route.Usable() || !takes(route.Destination())) continue;
		if (rand < route.flow) return id;
		rand -= route.flow;
	}
	NOT_REACHED();
}

/**
 * Whether cargo made at a station has a usable route of its own to a destination, which is all a peep can board for.
 * @param st The station.
 * @param cargo Type of the cargo.
 * @param destination Station the cargo should get off at.
 * @return True if a planned route leads there from @p st.
 */
bool HasOwnRoute(const Station *st, CargoType cargo, StationID destination)
{
	const GoodsEntry &ge = st->goods[cargo];
	if (ge.data == nullptr || !ge.data->routes.Reaches(destination)) return false;
	for (const auto &[id, route] : ge.data->routes) {
		if (route.Usable() && route.flow > 0 && route.Destination() == destination && !ge.IsLinkRestricted(cargo, route.FirstHop())) return true;
	}
	return false;
}
