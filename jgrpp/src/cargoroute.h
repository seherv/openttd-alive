/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargoroute.h Routes that cargo follows from the station it was created at. */

#ifndef CARGOROUTE_H
#define CARGOROUTE_H

#include "cargo_type.h"
#include "station_type.h"
#include "vehicle_type.h"
#include "3rdparty/cpp-btree/btree_map.h"
#include "3rdparty/cpp-btree/btree_set.h"

#include <functional>
#include <optional>
#include <span>
#include <vector>

struct CargoPacket;
struct GoodsEntry;
struct Station;
class LinkGraph;

typedef uint16_t RouteID;
static const RouteID INVALID_ROUTE = UINT16_MAX;

/**
 * One planned path from an origin station to a destination. The origin is
 * implicit. The hops end at the destination.
 */
struct CargoRoute {
	static const uint16_t NO_BREAK = UINT16_MAX;

	std::vector<StationID> hops{}; ///< Stations after the origin. The last one is the destination.
	uint32_t flow = 0;             ///< Planned monthly flow at the origin.
	uint16_t broken_at = NO_BREAK; ///< Index of the first hop whose link in is gone. Packets before it replan. Packets past it carry on.
	bool stale = false;            ///< Dropped by the latest plan, kept while packets still follow it.

	inline StationID Destination() const { return this->hops.back(); }
	inline StationID FirstHop() const { return this->hops.front(); }
	inline bool IsBroken() const { return this->broken_at != NO_BREAK; }
	inline bool Usable() const { return !this->stale && !this->IsBroken(); }

	StationID NextHop(StationID origin, StationID at) const;
};

/**
 * The routes planned for cargo created at one station. New cargo is spread
 * over them by planned flow.
 */
class CargoRouteTable {
	btree::btree_map<RouteID, CargoRoute> routes;
	std::vector<std::pair<uint64_t, RouteID>> picker; ///< Cumulative flow of the usable routes, for random draws.
	btree::btree_set<StationID> destinations;         ///< Where the usable routes lead, so a lookup does not scan every route.
	RouteID next_id = 0;

	RouteID AllocateID();

public:
	typedef btree::btree_map<RouteID, CargoRoute>::const_iterator const_iterator;

	const_iterator begin() const { return this->routes.begin(); }
	const_iterator end() const { return this->routes.end(); }
	bool empty() const { return this->routes.empty(); }
	size_t size() const { return this->routes.size(); }

	const CargoRoute *Get(RouteID id) const;
	RouteID Pick() const;
	bool Reaches(StationID destination) const { return this->destinations.contains(destination); }
	RouteID NextID() const { return this->next_id; }
	void SetNextID(RouteID id) { this->next_id = id; }

	void Install(std::vector<CargoRoute> &&plan, const btree::btree_set<RouteID> &referenced);
	RouteID Load(RouteID id, CargoRoute &&route);
	void RebuildPicker();
	void MarkBroken(StationID origin, StationID from, StationID to);
	void MarkBrokenVia(StationID station);
	void Clear();
};

/**
 * Finds routes for cargo at one station. Routes of the station's own table
 * come first, then the routes of every other origin in the link graph that
 * pass through here, scanned once and kept for the finder's lifetime.
 */
class RouteFinder {
	struct Candidate {
		StationID origin;
		RouteID id;
		StationID next;
		uint32_t flow;
	};

	const GoodsEntry *ge;
	CargoType cargo;
	StationID station;
	bool scanned = false;
	btree::btree_map<StationID, std::vector<Candidate>> through; ///< Routes of other origins passing here, by destination.

	void Scan();
	bool CanBoard(StationID next, std::span<const StationID> avoid) const;
	bool Takes(StationID home, StationID destination) const;
	template <typename T>
	RouteID PickTaking(const T &takes) const;

public:
	RouteFinder(const GoodsEntry *ge, CargoType cargo, StationID station) : ge(ge), cargo(cargo), station(station) {}

	StationID Find(CargoPacket *cp, StationID destination, std::span<const StationID> avoid, bool through = true);
	StationID Replan(CargoPacket *cp, std::span<const StationID> avoid);
	StationID Pick(CargoPacket *cp, bool stranded);
	bool CanPick(StationID home, std::span<const StationID> except);
};

/**
 * Where a vehicle standing at a station still takes one cargo itself, worked
 * out on first use. Routes follow the plan, which knows nothing of an order
 * edited since, so cargo its own vehicle still brings there stays aboard.
 */
class RideAhead {
	const Vehicle *front;
	CargoType cargo;
	StationID station;
	StationID came_from; ///< Where the vehicle last loaded or kept the cargo, or StationID::Invalid().
	bool stops_next;
	std::optional<std::vector<StationID>> calls;
	btree::btree_map<StationID, bool> driven; ///< Whether another vehicle drives straight to a next hop, by that hop.

public:
	RideAhead(const Vehicle *front, CargoType cargo, StationID station, StationID came_from, bool stops_next) :
		front(front), cargo(cargo), station(station), came_from(came_from), stops_next(stops_next) {}

	bool TakesOn(const CargoPacket *cp, StationID cargo_next);

private:
	bool CallsOnRoute(const CargoPacket *cp) const;
};

void MarkRoutesBroken(const LinkGraph *lg, CargoType cargo, StationID from, StationID to);
void ForEachRouteThrough(StationID station, CargoType cargo, StationID origin, const std::function<void(StationID, StationID, const CargoRoute &)> &visit);
StationID RouteNextHop(const CargoPacket *cp, CargoType cargo, StationID at);
bool HasOwnRoute(const Station *st, CargoType cargo, StationID destination);

#endif /* CARGOROUTE_H */
