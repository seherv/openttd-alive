/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_freight_book.cpp The book of freight on its way and the lap each vehicle plans with it (DESIGN.md Freight waits off a line). */

#include "../stdafx.h"
#include "peep_freight_book.h"
#include "peep_freight_wait.h"
#include "peep.h"
#include "peep_internal.h"
#include "peep_line.h"
#include "peep_loading.h"
#include "peep_world.h"
/* Before checksum_func.hpp, whose inline functions read _networking. */
#include "../network/network.h"
#include "../cargotype.h"
#include "../core/checksum_func.hpp"
#include "../company_base.h"
#include "../date_func.h"
#include "../economy_func.h"
#include "../industry.h"
#include "../linkgraph/linkgraph.h"
#include "../order_base.h"
#include "../ship_depth.h"
#include "../station_base.h"
#include "../vehicle_base.h"

#include <algorithm>
#include <array>

#include "../safeguards.h"

/** Every plan is written again once in this many ticks, for what changes between stops: rooms, stopped vehicles, edited orders. */
static constexpr uint BOOK_SWEEP_TICKS = 300;

/** Whether @p range holds @p value, by @p projection of each element. */
template <class Range, class Value, class Projection = std::identity>
static bool Has(const Range &range, const Value &value, Projection projection = {})
{
	return std::ranges::find(range, value, projection) != std::ranges::end(range);
}

static FreightBook &Book()
{
	return _peep_world.freight;
}

static bool IsOlderThanDays(ScaledTickCounter tick, uint days)
{
	return _scaled_tick_counter - tick > static_cast<ScaledTickCounter>(PEEP_TICKS_PER_DAY) * days;
}

template <class Map>
static void Shift(Map &sums, const typename Map::key_type &key, uint32_t amount, bool add)
{
	const auto sum = sums.try_emplace(key, 0).first;
	sum->second = add ? sum->second + amount : sum->second - amount;
	if (sum->second == 0) sums.erase(sum);
}

void FreightSums::Count(const FreightPlan &plan, bool add)
{
	for (const auto &[buyer, units] : plan.shares) Shift(this->booked, buyer, units, add);
	for (const auto &[pool, units] : plan.claims) Shift(this->claimed, pool, units, add);
	if (plan.short_units == 0) return;
	for (const FreightShortBuyer &buyer : plan.short_buyers) {
		const auto sum = this->shorts.try_emplace(std::make_pair(buyer, plan.company)).first;
		uint64_t &units = plan.waiting ? sum->second.waiting : sum->second.out;
		units = add ? units + plan.short_units : units - plan.short_units;
		if (sum->second == FreightShort{}) this->shorts.erase(sum);
	}
}

const FreightPlan *FreightBook::Find(VehicleID vehicle, CargoType cargo) const
{
	const auto found = this->plans.find(std::make_pair(vehicle, cargo));
	return found != this->plans.end() ? &found->second : nullptr;
}

void FreightBook::Set(VehicleID vehicle, CargoType cargo, FreightPlan &&plan)
{
	FreightPlan &kept = this->plans[std::make_pair(vehicle, cargo)];
	this->sums.Count(kept, false);
	kept = std::move(plan);
	this->sums.Count(kept, true);
}

void FreightBook::Drop(VehicleID vehicle, CargoType cargo)
{
	const auto found = this->plans.find(std::make_pair(vehicle, cargo));
	if (found == this->plans.end()) return;
	this->sums.Count(found->second, false);
	this->plans.erase(found);
}

void FreightBook::Drop(VehicleID vehicle)
{
	for (auto it = this->plans.lower_bound(std::make_pair(vehicle, CargoType{})); it != this->plans.end() && it->first.first == vehicle;) {
		this->sums.Count(it->second, false);
		it = this->plans.erase(it);
	}
}

void FreightBook::Move(VehicleID from, VehicleID to)
{
	std::vector<std::pair<CargoType, FreightPlan>> moved;
	for (auto it = this->plans.lower_bound(std::make_pair(from, CargoType{})); it != this->plans.end() && it->first.first == from; ++it) moved.emplace_back(it->first.second, it->second);
	this->Drop(from);
	this->Drop(to);
	for (auto &[cargo, plan] : moved) this->Set(to, cargo, std::move(plan));
}

bool IsFreightCargo(CargoType cargo)
{
	return !IsCargoInClass(cargo, CargoClass::Passengers) && !IsCargoInClass(cargo, CargoClass::Mail);
}

bool IsCallOrder(const Order &order)
{
	return order.IsType(OT_GOTO_STATION) && (order.GetNonStopType() & ONSF_NO_STOP_AT_DESTINATION_STATION) == 0;
}

/** The station @p order calls at, or nullptr. */
static const Station *CallStation(const Order &order)
{
	return IsCallOrder(order) ? Station::GetIfValid(order.GetDestination().ToStationID()) : nullptr;
}

std::vector<CargoType> FreightCargoesOf(const Vehicle *v)
{
	std::vector<CargoType> cargoes;
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || !IsFreightCargo(u->cargo_type) || Has(cargoes, u->cargo_type)) continue;
		cargoes.push_back(u->cargo_type);
	}
	return cargoes;
}

std::vector<StationID> FreightPickups(const Vehicle *v, CargoType cargo, StationID passed)
{
	std::vector<StationID> pickups;
	if (v->orders == nullptr) return pickups;
	for (const Order &order : v->orders->GetOrderVector()) {
		const Station *st = CallStation(order);
		if (st == nullptr || st->index == passed || order.GetCargoLoadType(cargo) == OrderLoadType::NoLoad) continue;
		if (!Has(pickups, st->index)) pickups.push_back(st->index);
	}
	return pickups;
}

bool StopGivesFreight(const Station *st, const Order &order, CargoType cargo)
{
	if (order.GetCargoLoadType(cargo) == OrderLoadType::NoLoad) return false;
	if (st->goods[cargo].CargoAvailableCount() > 0) return true;
	return std::ranges::any_of(ReachedIndustries(st), [&](IndustryID id) {
		const Industry *ind = Industry::Get(id);
		return ind->IsCargoProduced(cargo) && IndustryFeedsStation(ind, cargo, st);
	});
}

/** Whether anybody at @p st takes freight of @p company, with room now or not. */
static bool TakesFreight(const Station *st, CargoType cargo, CompanyID company)
{
	return st->always_accepted.Test(cargo) || !StationFreightTakers(st, cargo, company).empty();
}

/** Every stop that @p cargo set down at @p hubs can reach along the links other vehicles load it on, never back through @p from, where it was loaded. */
static std::vector<OnwardStop> StopsAlongLinks(std::span<const StationID> hubs, CargoType cargo, StationID from)
{
	std::vector<bool> seen(Station::GetPoolSize(), false);
	if (from != StationID::Invalid()) seen[from.base()] = true;
	std::vector<OnwardStop> stops;
	for (StationID hub : hubs) {
		if (hub == from) continue;
		seen[hub.base()] = true;
		stops.push_back({hub, hub});
	}
	const size_t own_stops = stops.size();
	for (size_t i = 0; i < stops.size(); i++) {
		const OnwardStop at = stops[i];
		const GoodsEntry &ge = Station::Get(at.station)->goods[cargo];
		const LinkGraph *graph = LinkGraph::GetIfValid(ge.link_graph);
		if (graph == nullptr) continue;
		graph->IterateEdgesFromNode(ge.node, [&](NodeID, NodeID to, LinkGraph::ConstEdge) {
			const StationID next = (*graph)[to].Station();
			if (seen[next.base()] || ge.IsLinkRestricted(cargo, next)) return;
			seen[next.base()] = true;
			stops.push_back({at.hub, next});
		});
	}
	stops.erase(stops.begin(), stops.begin() + own_stops);
	return stops;
}

/** How much of @p units others filled leaves, none when they filled more. */
static uint64_t LeftOf(uint64_t units, uint64_t filled)
{
	return units > filled ? units - filled : 0;
}

/** What @p list holds for @p key. */
template <class Key>
static uint32_t UnitsFor(const std::vector<std::pair<Key, uint32_t>> &list, const Key &key)
{
	const auto found = std::ranges::find(list, key, &std::pair<Key, uint32_t>::first);
	return found != list.end() ? found->second : 0;
}

/** What other vehicles than the one with the plan @p own go to fetch from @p pool. */
static uint64_t ClaimedByOthers(const FreightPool &pool, const FreightPlan *own)
{
	const auto &claimed = Book().sums.claimed;
	const auto found = claimed.find(pool);
	if (found == claimed.end()) return 0;
	return found->second - (own != nullptr ? UnitsFor(own->claims, pool) : 0);
}

/** What waits at @p st for one of @p destinations, sorted, or for any stop. Freight another vehicle goes to fetch is left out, since that one has the room set aside for it. */
static uint64_t WaitingFor(const Station *st, CargoType cargo, const std::vector<StationID> &destinations, const FreightPlan *own)
{
	const GoodsEntryData *data = st->goods[cargo].data.get();
	if (data == nullptr) return 0;
	const uint32_t station = st->index.base();
	uint64_t waiting = 0;
	for (const auto &[next, packets] : *data->cargo.Packets()) {
		uint64_t units = 0;
		for (const CargoPacket *cp : packets) {
			if (cp->GetDestination() == StationID::Invalid() || std::ranges::binary_search(destinations, cp->GetDestination())) units += cp->Count();
		}
		const FreightPool pool = next == StationID::Invalid() ? FreightPool{FreightPoolKind::AnyHop, cargo, station} : FreightPool{FreightPoolKind::NextHop, cargo, station, next};
		waiting += LeftOf(units, ClaimedByOthers(pool, own));
	}
	return waiting;
}

FreightLap::FreightLap(const Vehicle *v, CargoType cargo, std::span<const StationID> fetches) : v(v), cargo(cargo)
{
	const bool loading = v->current_order.IsType(OT_LOADING);
	for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
		if (u->cargo_type != cargo || u->cargo_cap == 0) continue;
		/* The cap is worked out at each stop for the way ahead of it, so on the way it is the last stop's. */
		if (loading && this->capacity == 0) this->depth_room = ShipLoadRoom(u);
		this->capacity += u->cargo_cap;
	}
	this->AddBatches();
	if (v->orders == nullptr) return;

	const FreightPlan *own = Book().Find(v->index, cargo);
	this->waits = own != nullptr && own->waiting;
	const std::span<const Order> rows = v->orders->GetOrderVector();
	this->length = static_cast<uint>(rows.size());
	const uint first_row = v->cur_real_order_index < this->length ? v->cur_real_order_index : 0;
	std::vector<IndustryID> stores_seen;
	for (uint position = 0; position < this->length; position++) {
		const Order &order = rows[(first_row + position) % this->length];
		const Station *st = CallStation(order);
		if (st == nullptr) continue;
		if (!Has(this->drops, st->index, &Drop::station)) this->AddDrop(st, position, order.GetCargoUnloadType(cargo), own);
		if (order.GetCargoLoadType(cargo) == OrderLoadType::NoLoad || !Has(fetches, st->index)) continue;
		if (Has(this->pickups, st->index, &Pickup::station)) continue;
		this->AddPickup(st, position, own, stores_seen);
		if (!loading || st->index != v->last_station_visited) this->pickups.back().most = UINT_MAX;
	}
	const size_t lap_takers = this->takers.size();
	for (const Batch &batch : this->batches) this->AddOnward(batch.from, lap_takers, own);
	for (const Batch &batch : this->leaving) this->AddOnward(batch.from, lap_takers, own);
	for (const Pickup &pickup : this->pickups) this->AddOnward(pickup.station, lap_takers, own);
	if (loading) this->AddOnward(v->last_station_visited, lap_takers, own);
	for (Batch &batch : this->batches) batch.goes_on = this->GoesOn(batch);
}

void FreightLap::AddBatches()
{
	const auto add = [](std::vector<Batch> &list, const CargoPacket *cp, uint units) {
		if (units == 0) return;
		const StationID from = cp->GetFirstStation();
		const StationID to = cp->GetDestination();
		const auto batch = std::ranges::find_if(list, [&](const Batch &other) { return other.from == from && other.to == to; });
		if (batch != list.end()) {
			batch->units += units;
		} else {
			list.push_back({from, to, units});
		}
	};
	for (const Vehicle *u = this->v; u != nullptr; u = u->Next()) {
		if (u->cargo_type != this->cargo) continue;
		/* Freight the stop puts off for another vehicle comes first in the list. */
		uint transferred = u->cargo.ActionCount(VehicleCargoList::MoveToAction::Transfer);
		for (const CargoPacket *cp : *u->cargo.Packets()) {
			const uint off = std::min<uint>(transferred, cp->Count());
			transferred -= off;
			const uint units = cp->Count() - off;
			add(this->leaving, cp, off);
			add(this->batches, cp, units);
			this->aboard += units;
		}
	}
	for (std::vector<Batch> *list : {&this->batches, &this->leaving}) std::ranges::sort(*list, {}, [](const Batch &batch) { return std::make_pair(batch.from, batch.to); });
}

/** What other vehicles of @p company have aboard for @p buyer with no room set aside, @p own the asking vehicle's plan. */
static FreightShort ShortsOfOthers(const FreightShortBuyer &buyer, CompanyID company, const FreightPlan *own)
{
	const auto &sums = Book().sums.shorts;
	const auto found = sums.find(std::make_pair(buyer, company));
	if (found == sums.end()) return {};
	FreightShort shorts = found->second;
	/* A sold vehicle's plan counts for its old owner until it is written again. */
	if (own != nullptr && own->company == company && own->short_units > 0 && Has(own->short_buyers, buyer)) (own->waiting ? shorts.waiting : shorts.out) -= own->short_units;
	return shorts;
}

size_t FreightLap::AddTaker(const FreightTaker &found, bool further_on, const FreightPlan *own)
{
	/* Two stops can deliver to one plant, which still takes its room once, by the stop it takes the most at now. */
	const auto known = std::ranges::find(this->takers, found.buyer, [](const Taker &taker) { return taker.buyer; });
	const size_t index = known - this->takers.begin();
	if (known != this->takers.end() && found.room <= known->room) return index;

	const FreightSums &sums = Book().sums;
	const uint32_t own_share = own != nullptr ? UnitsFor(own->shares, found.buyer) : 0;
	const auto booked = sums.booked.find(found.buyer);
	const uint64_t others = booked != sums.booked.end() ? booked->second - own_share : 0;
	FreightShort shorts = ShortsOfOthers({found.buyer, false}, this->v->owner, own);
	if (further_on) {
		const FreightShort same_way = ShortsOfOthers({found.buyer, true}, this->v->owner, own);
		shorts.out += same_way.out;
		shorts.waiting += same_way.waiting;
	}

	Taker taker{found};
	const uint64_t left = LeftOf(found.room, others);
	taker.own_left = LeftOf(found.own_room, others);
	/* Freight on the road goes before freight that waits, and freight aboard before any still to fetch. */
	taker.for_aboard = this->waits ? LeftOf(left, shorts.out) : left;
	taker.for_fetch = std::max(std::min<uint64_t>(own_share, left), LeftOf(left, shorts.out + shorts.waiting));
	if (index == this->takers.size()) {
		this->takers.push_back(taker);
	} else {
		this->takers[index] = taker;
	}
	return index;
}

void FreightLap::AddDrop(const Station *st, uint position, OrderUnloadType unload, const FreightPlan *own)
{
	if (unload == OrderUnloadType::NoUnload) return;
	if (!Has(this->set_downs, st->index)) this->set_downs.push_back(st->index);
	const bool any_amount = unload == OrderUnloadType::Transfer || st->always_accepted.Test(this->cargo);
	const std::vector<FreightTaker> found = any_amount ? std::vector<FreightTaker>{} : StationFreightTakers(st, this->cargo, this->v->owner);
	if (found.empty() && !any_amount && unload != OrderUnloadType::Unload) return;
	Drop &drop = this->drops.emplace_back(position, st->index);
	for (const FreightTaker &taker : found) drop.takers.push_back(this->AddTaker(taker, false, own));
}

/** What the producer @p ind holds of @p cargo in its own stores, which pour into its stop in the first hour a running vehicle's orders load there. */
static uint64_t ProducerStore(const Industry *ind, CargoType cargo)
{
	uint64_t stored = 0;
	for (const Industry::ProducedCargo &produced : ind->Produced()) {
		if (produced.cargo == cargo) stored += produced.stored;
	}
	return stored;
}

void FreightLap::AddPickup(const Station *st, uint position, const FreightPlan *own, std::vector<IndustryID> &stores_seen)
{
	const FreightBook &book = Book();
	const auto ran = book.last_run.find(std::make_pair(st->index, this->cargo));
	const bool idle_day = ran == book.last_run.end() || IsOlderThanDays(ran->second, 1);
	Pickup &pickup = this->pickups.emplace_back(position, st->index, this->depth_room, idle_day);
	const auto add_pool = [&](const FreightPool &pool, uint64_t waiting) {
		if (waiting == 0) return;
		const uint64_t by_others = ClaimedByOthers(pool, own);
		pickup.claimed |= by_others > 0;
		if (waiting > by_others) pickup.pools.emplace_back(pool, waiting - by_others);
	};

	/* The next calls of every row that loads here, so freight for any of them counts and freight with no destination counts once. */
	std::vector<StationID> hops;
	for (VehicleOrderID row = 0; row < this->length; row++) {
		const Order &order = *this->v->GetOrder(row);
		if (CallStation(order) != st || order.GetCargoLoadType(this->cargo) == OrderLoadType::NoLoad) continue;
		for (StationID next : LineNextCalls(this->v, row, this->cargo)) {
			if (!Has(hops, next)) hops.push_back(next);
		}
	}
	const uint32_t station = st->index.base();
	for (StationID hop : hops) add_pool({FreightPoolKind::NextHop, this->cargo, station, hop}, StopWaitingVia(st, this->cargo, hop));
	add_pool({FreightPoolKind::AnyHop, this->cargo, station}, StopWaitingVia(st, this->cargo, StationID::Invalid()));
	for (IndustryID id : ReachedIndustries(st)) {
		if (Has(stores_seen, id)) continue;
		const Industry *ind = Industry::Get(id);
		if (!IndustryFeedsStation(ind, this->cargo, st)) continue;
		stores_seen.push_back(id);
		add_pool({FreightPoolKind::Store, this->cargo, id.base()}, ProducerStore(ind, this->cargo));
	}
}

/** Whether the lap has a drop-off for freight loaded at @p from, which never gets off where it was loaded. */
bool FreightLap::HasDrop(StationID from) const
{
	return std::ranges::any_of(this->drops, [from](const Drop &drop) { return drop.station != from; });
}

/** Whether freight loaded at @p from can get off in any amount, @p onward who takes it further on, if anybody. */
bool FreightLap::TakesAnyAmount(StationID from, const Onward *onward) const
{
	if (onward != nullptr && onward->any_amount) return true;
	return std::ranges::any_of(this->drops, [from](const Drop &drop) { return drop.station != from && drop.takers.empty(); });
}

/** The stops past the lap's own that freight loaded at @p from can go on to, with a taker or not, each once per stop it changes at. */
std::vector<OnwardStop> FreightLap::OnwardStops(StationID from) const
{
	/* Freight follows its stop's planned routes. A stop has none before its first plan and after weeks with no freight, so then the links answer. */
	const Station *origin = Station::GetIfValid(from);
	const GoodsEntryData *data = origin != nullptr ? origin->goods[this->cargo].data.get() : nullptr;
	if (data != nullptr) {
		bool planned = false;
		std::vector<OnwardStop> stops;
		for (const auto &[id, route] : data->routes) {
			if (!route.Usable()) continue;
			planned = true;
			if (Has(this->set_downs, route.Destination()) || !Station::IsValidID(route.Destination())) continue;
			/* It stays aboard while its next hop is a stop of this vehicle. */
			StationID hub = StationID::Invalid();
			for (StationID hop : route.hops) {
				if (hop == from || !Has(this->set_downs, hop)) break;
				hub = hop;
			}
			if (hub != StationID::Invalid()) stops.push_back({hub, route.Destination()});
		}
		if (planned) {
			const auto key = [](const OnwardStop &stop) { return std::make_pair(stop.station, stop.hub); };
			std::ranges::sort(stops, {}, key);
			const auto repeats = std::ranges::unique(stops, {}, key);
			stops.erase(repeats.begin(), repeats.end());
			return stops;
		}
	}
	return StopsAlongLinks(this->set_downs, this->cargo, from);
}

/** Work out who takes freight loaded at @p from further on. The first @p lap_takers of #takers are those at the lap's own drops. */
void FreightLap::AddOnward(StationID from, size_t lap_takers, const FreightPlan *own)
{
	if (this->OnwardFrom(from) != nullptr) return;
	Onward onward;
	onward.from = from;
	onward.stops = this->OnwardStops(from);
	std::vector<StationID> destinations;
	for (const OnwardStop &stop : onward.stops) {
		if (!destinations.empty() && destinations.back() == stop.station) {
			if (!Has(onward.hubs, stop.hub)) onward.hubs.push_back(stop.hub);
			continue;
		}
		const Station *st = Station::Get(stop.station);
		const std::vector<FreightTaker> found = StationFreightTakers(st, this->cargo, this->v->owner);
		const bool any_amount = st->always_accepted.Test(this->cargo);
		if (found.empty() && !any_amount) continue;
		onward.any_amount |= any_amount;
		destinations.push_back(stop.station);
		if (!Has(onward.hubs, stop.hub)) onward.hubs.push_back(stop.hub);
		for (FreightTaker taker : found) {
			/* A route is drawn only to a stop that accepts now. */
			if (!st->goods[this->cargo].status.Test(GoodsEntry::State::Acceptance)) taker.room = taker.own_room = 0;
			const size_t index = this->AddTaker(taker, true, own);
			if (index >= lap_takers && !Has(onward.takers, index)) onward.takers.push_back(index);
		}
	}
	std::ranges::sort(destinations);
	for (StationID hub : onward.hubs) onward.waiting += WaitingFor(Station::Get(hub), this->cargo, destinations, own);
	this->onwards.push_back(std::move(onward));
}

const FreightLap::Onward *FreightLap::OnwardFrom(StationID from) const
{
	const auto found = std::ranges::find(this->onwards, from, &Onward::from);
	return found != this->onwards.end() ? &*found : nullptr;
}

/** What the takers of @p onward have room for past what already waits for them where the freight changes. */
uint64_t FreightLap::OnwardRoom(const Onward &onward, bool fetch, const FreightDraft &draft) const
{
	if (onward.any_amount) return UINT64_MAX;
	uint64_t room = 0;
	for (size_t index : onward.takers) room += LeftOf(fetch ? this->takers[index].for_fetch : this->takers[index].for_aboard, draft.placed[index]);
	return LeftOf(room, onward.waiting);
}

bool FreightLap::HasOutlet(StationID from) const
{
	if (this->HasDrop(from)) return true;
	if (const Onward *onward = this->OnwardFrom(from); onward != nullptr) return onward->any_amount || !onward->takers.empty();
	return std::ranges::any_of(this->OnwardStops(from), [this](const OnwardStop &stop) { return TakesFreight(Station::Get(stop.station), this->cargo, this->v->owner); });
}

/** Whether @p batch rides past every taker on the lap to a stop it changes at. Freight for a stop whose taker is gone looks for another like freight with no destination. */
bool FreightLap::RidesPast(const Batch &batch) const
{
	return batch.to != StationID::Invalid() && !Has(this->set_downs, batch.to);
}

/**
 * Whether @p batch gets off at a stop of the lap for another vehicle to carry on. Freight with no destination does only
 * where a planned route leads on, as VehicleCargoList::Stage asks, so a vehicle never runs for a stop that leaves it aboard.
 */
bool FreightLap::GoesOn(const Batch &batch) const
{
	if (this->RidesPast(batch)) return true;
	const Onward *onward = this->OnwardFrom(batch.from);
	if (onward == nullptr || (onward->takers.empty() && !onward->any_amount)) return false;
	return std::ranges::any_of(this->set_downs, [&](StationID stop) {
		return stop != batch.from && RouteFinder(&Station::Get(stop)->goods[this->cargo], this->cargo, stop).CanPick(batch.from, this->set_downs);
	});
}

/** Whether @p batch needs a buyer's room, rather than get off in any amount or change at another line's stop. */
bool FreightLap::IsBound(const Batch &batch) const
{
	return !this->RidesPast(batch) && !this->TakesAnyAmount(batch.from, this->OnwardOf(batch));
}

/** The stops with a producer or with freight waiting. */
std::vector<StationID> FreightLap::GivingStops() const
{
	std::vector<StationID> stops;
	if (this->v->orders == nullptr) return stops;
	for (const Order &order : this->v->orders->GetOrderVector()) {
		const Station *st = CallStation(order);
		if (st != nullptr && !Has(stops, st->index) && StopGivesFreight(st, order, this->cargo)) stops.push_back(st->index);
	}
	return stops;
}

bool FreightLap::NobodyBuys() const
{
	if (std::ranges::any_of(this->batches, [this](const Batch &batch) { return batch.goes_on || this->HasDrop(batch.from); })) return false;
	const std::vector<StationID> giving = this->GivingStops();
	if (giving.empty() && this->batches.empty()) return this->drops.empty();
	return std::ranges::none_of(giving, [this](StationID from) { return this->HasOutlet(from); });
}

FreightSetDown FreightLap::SetDownAt(const Station *here, const Order &row) const
{
	if (row.GetCargoUnloadType(this->cargo) == OrderUnloadType::NoUnload) return FreightSetDown::None;
	if (Has(this->drops, here->index, &Drop::station)) return FreightSetDown::Taken;
	const auto goes_on = [&](StationID from) {
		return from != here->index && std::ranges::any_of(this->OnwardStops(from), [&](const OnwardStop &stop) {
			return stop.hub == here->index && TakesFreight(Station::Get(stop.station), this->cargo, this->v->owner);
		});
	};
	const bool changes = std::ranges::any_of(this->GivingStops(), goes_on) || std::ranges::any_of(this->batches, [&](const Batch &batch) { return batch.goes_on && goes_on(batch.from); });
	return changes ? FreightSetDown::GoesOn : FreightSetDown::None;
}

/** A taker's part in one split of freight. */
struct SplitPart {
	size_t taker;
	uint64_t room;
	uint64_t weight;
	uint64_t given = 0;
};

/** Split @p units among @p parts by their weights, none past its room, as a delivery splits but with a fixed remainder, since the book never draws a random number. */
static uint64_t SplitByWeight(std::vector<SplitPart> &parts, uint64_t units)
{
	uint64_t left = units;
	while (left > 0) {
		uint64_t total = 0;
		for (const SplitPart &part : parts) {
			if (part.given < part.room) total += part.weight;
		}
		if (total == 0) break;
		const uint64_t round = left;
		bool filled = false;
		for (SplitPart &part : parts) {
			const uint64_t room = part.room - part.given;
			if (room == 0 || part.weight == 0 || round * part.weight / total < room) continue;
			part.given = part.room;
			left -= room;
			filled = true;
		}
		if (filled) continue;
		for (SplitPart &part : parts) {
			if (part.given == part.room || part.weight == 0) continue;
			const uint64_t share = round * part.weight / total;
			part.given += share;
			left -= share;
		}
		/* Each share fell short of its room, so one more unit still fits. */
		for (SplitPart &part : parts) {
			if (left == 0) break;
			if (part.given == part.room || part.weight == 0) continue;
			part.given++;
			left--;
		}
	}
	return units - left;
}

/**
 * Set room aside for @p units at @p takers the way a delivery splits them: stores up to their own shoppers' use, then by need, then evenly.
 * @return What found room.
 */
uint64_t FreightLap::Place(std::span<const size_t> takers, uint64_t units, bool fetch, FreightDraft &draft) const
{
	uint64_t left = units;
	const auto split = [&](const auto &room_of, const auto &weight_of) {
		if (left == 0) return;
		std::vector<SplitPart> parts;
		for (size_t index : takers) {
			const Taker &taker = this->takers[index];
			if (!taker.open) continue;
			const uint64_t room = LeftOf(fetch ? taker.for_fetch : taker.for_aboard, draft.placed[index]);
			if (room == 0) continue;
			draft.low |= taker.low;
			parts.push_back({index, std::min(room, room_of(taker, draft.placed[index])), weight_of(taker)});
		}
		left -= SplitByWeight(parts, left);
		for (const SplitPart &part : parts) {
			draft.placed[part.taker] += part.given;
			draft.running_out |= part.given > 0 && this->takers[part.taker].running_out;
		}
	};
	const auto no_limit = [](const Taker &, uint64_t) { return UINT64_MAX; };
	const auto even = [](const Taker &) -> uint64_t { return 1; };
	split([](const Taker &taker, uint64_t placed) { return LeftOf(taker.own_left, placed); }, even);
	split(no_limit, [](const Taker &taker) { return taker.need; });
	split(no_limit, even);
	return units - left;
}

/**
 * Put @p units from @p from off along the lap, at #drops from index @p first on and round again.
 * @param after The row the freight is at, so a drop before it comes a lap later.
 * @param[in,out] carried What rides on the vehicle until where, added to.
 * @return What found room.
 */
uint64_t FreightLap::PlaceAlong(size_t first, uint after, StationID from, uint64_t units, bool fetch, FreightDraft &draft, std::vector<Carried> &carried) const
{
	uint64_t left = units;
	for (size_t i = 0; i < this->drops.size() && left > 0; i++) {
		const size_t index = (first + i) % this->drops.size();
		const Drop &drop = this->drops[index];
		if (drop.station == from) continue;
		const uint64_t got = drop.takers.empty() ? left : this->Place(drop.takers, left, fetch, draft);
		if (got == 0) continue;
		draft.low |= drop.takers.empty();
		if (!Has(draft.drop_stops, drop.station)) draft.drop_stops.push_back(drop.station);
		const bool next_lap = index < first || drop.position < after;
		carried.push_back({drop.position + (next_lap ? this->length : 0), got});
		left -= got;
	}
	return units - left;
}

/** Set room aside for @p units at the takers of @p onward, if any. @return What found room. */
uint64_t FreightLap::PlaceFurtherOn(const Onward *onward, uint64_t units, bool fetch, FreightDraft &draft) const
{
	if (onward == nullptr) return 0;
	const uint64_t room = std::min(units, this->OnwardRoom(*onward, fetch, draft));
	return onward->any_amount ? room : this->Place(onward->takers, room, fetch, draft);
}

/** Put the @p units no stop of the lap takes off where other vehicles carry them on to the takers of @p onward. @return What found room. */
uint64_t FreightLap::PlaceAtHubs(const Onward *onward, uint64_t units, bool fetch, FreightDraft &draft, std::vector<Carried> &carried) const
{
	const uint64_t got = this->PlaceFurtherOn(onward, units, fetch, draft);
	if (got == 0) return 0;
	draft.low |= onward->any_amount;
	for (StationID hub : onward->hubs) {
		if (!Has(draft.hubs, hub)) draft.hubs.push_back(hub);
	}
	carried.push_back({UINT_MAX, got});
	return got;
}

void FreightLap::PlaceAboard(FreightDraft &draft, std::vector<Carried> &carried) const
{
	/* It is in no stop's pile until it is off, so its room stays set aside until then. */
	for (const Batch &batch : this->leaving) this->PlaceFurtherOn(this->OnwardFrom(batch.from), batch.units, false, draft);
	for (const Batch &batch : this->batches) {
		if (this->RidesPast(batch)) {
			const Onward *onward = this->OnwardFrom(batch.from);
			const uint64_t got = this->PlaceFurtherOn(onward, batch.units, false, draft);
			if (got < batch.units) draft.past_room.emplace_back(batch.from, static_cast<uint32_t>(batch.units - got));
			if (onward != nullptr) {
				for (const OnwardStop &stop : onward->stops) {
					if (stop.station == batch.to && !Has(draft.hubs, stop.hub)) draft.hubs.push_back(stop.hub);
				}
			}
			carried.push_back({UINT_MAX, batch.units});
			draft.aboard += batch.units;
			draft.low = true;
			continue;
		}
		const auto bound_for = std::ranges::find(this->drops, batch.to, &Drop::station);
		const size_t first = bound_for != this->drops.end() && bound_for->station != batch.from ? bound_for - this->drops.begin() : 0;
		uint64_t got = this->PlaceAlong(first, 0, batch.from, batch.units, false, draft, carried);
		got += this->PlaceAtHubs(this->OnwardOf(batch), batch.units - got, false, draft, carried);
		if (got < batch.units) carried.push_back({UINT_MAX, batch.units - got});
		draft.aboard += static_cast<uint>(got);
	}
}

FreightDraft FreightLap::Draft() const
{
	FreightDraft draft;
	draft.placed.resize(this->takers.size(), 0);
	std::vector<Carried> carried;
	this->PlaceAboard(draft, carried);
	for (const Pickup &pickup : this->pickups) {
		if ((pickup.pools.empty() && !pickup.claimed) || !this->HasOutlet(pickup.station)) continue;
		draft.claimed |= pickup.claimed;
		uint64_t riding = 0;
		for (const Carried &part : carried) {
			if (part.until > pickup.position) riding += part.units;
		}
		uint64_t space = std::min<uint64_t>(LeftOf(this->capacity, riding), pickup.most);
		const auto next_drop = std::ranges::find_if(this->drops, [&](const Drop &drop) { return drop.position > pickup.position; });
		const size_t first = next_drop != this->drops.end() ? next_drop - this->drops.begin() : 0;
		for (const auto &[pool, waiting] : pickup.pools) {
			draft.supply = ClampTo<uint>(draft.supply + waiting);
			const uint64_t wanted = std::min(space, waiting);
			if (wanted == 0) continue;
			uint64_t taken = this->PlaceAlong(first, pickup.position, pickup.station, wanted, true, draft, carried);
			taken += this->PlaceAtHubs(this->OnwardFrom(pickup.station), wanted - taken, true, draft, carried);
			if (taken == 0) continue;
			space -= taken;
			draft.idle_day |= pickup.idle_day;
			draft.fetched += static_cast<uint>(taken);
			draft.claims.emplace_back(pool, static_cast<uint32_t>(taken));
			if (!Has(draft.stops, pickup.station)) draft.stops.push_back(pickup.station);
		}
	}
	return draft;
}

IndustryType FreightLap::ShutDoors(const std::function<StateTicks(StationID)> &arrival)
{
	for (Taker &taker : this->takers) taker.open = taker.industry == nullptr;
	for (const Drop &drop : this->drops) {
		if (drop.takers.empty()) continue;
		const StateTicks at = arrival(drop.station);
		for (size_t index : drop.takers) {
			Taker &taker = this->takers[index];
			taker.open |= taker.industry != nullptr && PeepIndustryReceivesAt(taker.industry, at);
		}
	}
	/* When it gets to a taker further on is the next vehicle's to see. */
	for (const Onward &onward : this->onwards) {
		for (size_t index : onward.takers) this->takers[index].open = true;
	}
	const auto shut = std::ranges::find_if(this->takers, [](const Taker &taker) { return !taker.open && std::max(taker.for_aboard, taker.for_fetch) > 0; });
	return shut != this->takers.end() ? shut->industry->type : IT_INVALID;
}

uint FreightLap::Full() const
{
	const uint full = static_cast<uint>(std::min<uint64_t>(this->capacity, static_cast<uint64_t>(this->aboard) + this->depth_room));
	std::vector<std::pair<StationID, const Onward *>> loads;
	for (const Batch &batch : this->batches) loads.emplace_back(batch.from, this->OnwardOf(batch));
	for (const Pickup &pickup : this->pickups) loads.emplace_back(pickup.station, this->OnwardFrom(pickup.station));

	uint64_t holds = 0;
	std::vector<bool> counted(this->takers.size(), false);
	const auto count = [&](const std::vector<size_t> &takers) {
		for (size_t index : takers) {
			if (!counted[index]) holds += this->takers[index].holds;
			counted[index] = true;
		}
	};
	for (const auto &[from, onward] : loads) {
		if (this->TakesAnyAmount(from, onward)) return full;
		for (const Drop &drop : this->drops) {
			if (drop.station != from) count(drop.takers);
		}
		if (onward != nullptr) count(onward->takers);
	}
	return holds == 0 ? full : static_cast<uint>(std::min<uint64_t>(full, holds));
}

uint FreightLap::ToLoadAt(StationID station) const
{
	const Onward *onward = this->OnwardFrom(station);
	if (this->TakesAnyAmount(station, onward)) return UINT_MAX;
	/* With no buyer for any of its freight, one that runs all the same loads as without the book. */
	if (!this->HasOutlet(station)) return this->NobodyBuys() ? UINT_MAX : 0;
	FreightDraft draft;
	draft.placed.resize(this->takers.size(), 0);
	std::vector<Carried> carried;
	this->PlaceAboard(draft, carried);
	uint64_t room = 0;
	for (size_t index = 0; index < this->takers.size(); index++) {
		const bool ahead = std::ranges::any_of(this->drops, [&](const Drop &drop) { return drop.station != station && Has(drop.takers, index); });
		if (ahead) room += LeftOf(this->takers[index].for_fetch, draft.placed[index]);
	}
	if (onward != nullptr) room += this->OnwardRoom(*onward, true, draft);
	/* A stop gives what comes first, for whichever stop, so what it gave for takers with no room uses up the rest. */
	for (const auto &[from, units] : draft.past_room) {
		if (from == station) room = LeftOf(room, units);
	}
	return static_cast<uint>(std::min<uint64_t>(room, UINT_MAX - 1));
}

/** Everyone who can take some of the freight aboard, in order. */
std::vector<FreightShortBuyer> FreightLap::BuyersAboard() const
{
	std::vector<FreightShortBuyer> buyers;
	const auto add = [&](const std::vector<size_t> &takers, bool further_on) {
		for (size_t index : takers) {
			const FreightShortBuyer buyer{this->takers[index].buyer, further_on};
			if (!Has(buyers, buyer)) buyers.push_back(buyer);
		}
	};
	for (const Batch &batch : this->batches) {
		if (!this->IsBound(batch)) continue;
		for (const Drop &drop : this->drops) {
			if (drop.station != batch.from) add(drop.takers, false);
		}
		if (const Onward *onward = this->OnwardOf(batch); onward != nullptr) add(onward->takers, true);
	}
	std::ranges::sort(buyers);
	return buyers;
}

void FreightLap::PlanOut(FreightPlan &plan, const FreightDraft &draft) const
{
	for (size_t index = 0; index < this->takers.size(); index++) {
		if (draft.placed[index] > 0) plan.shares.emplace_back(this->takers[index].buyer, ClampTo<uint32_t>(draft.placed[index]));
	}
	plan.claims = draft.claims;
	plan.short_units = this->aboard - draft.aboard;
	if (plan.short_units > 0) plan.short_buyers = this->BuyersAboard();
}

void FreightLap::PlanWaiting(FreightPlan &plan) const
{
	for (const Batch &batch : this->batches) {
		if (this->IsBound(batch)) plan.short_units += batch.units;
	}
	if (plan.short_units > 0) plan.short_buyers = this->BuyersAboard();
}

static FreightStance FreightStanceOf(const Vehicle *v)
{
	if (v->vehstatus.Test(VehState::Crashed)) return FreightStance::Off;
	const Line *line = LineOfVehicle(v);
	const LineVehicle *lv = line != nullptr ? line->FindVehicle(v->index) : nullptr;
	const std::optional<FreightWaitState> wait = FreightWaitOf(v);
	if (VehicleWaitsInDepot(v)) return FreightStance::Waits;
	if (v->vehstatus.Test(VehState::Stopped)) return FreightStance::Off;
	if (wait == FreightWaitState::Leaving || wait == FreightWaitState::ToDepot) return FreightStance::Waits;
	if (lv == nullptr) return FreightStance::Out;
	if (lv->idle != LineIdle::None && lv->idle != LineIdle::EmptyRun) return FreightStance::Waits;
	/* A skip or an order change can move a stayed in vehicle on without clearing its mark, so only a standing one stays in. */
	const bool stands = v->current_order.IsType(OT_LOADING) || v->IsInDepot();
	return lv->stayed_in && stands ? FreightStance::Waits : FreightStance::Out;
}

bool FreightWaitedDay(const Vehicle *v, CargoType cargo)
{
	const FreightPlan *plan = Book().Find(v->index, cargo);
	return plan != nullptr && plan->waiting && IsOlderThanDays(plan->since, 1);
}

uint FreightLoadRoom(const Vehicle *front, CargoType cargo)
{
	if (front->orders == nullptr) return UINT_MAX;
	return FreightLap(front, cargo, {}).ToLoadAt(front->last_station_visited);
}

bool FreightHasOutlet(const Vehicle *front, CargoType cargo)
{
	return front->orders != nullptr && FreightLap(front, cargo, {}).HasOutlet(front->last_station_visited);
}

/** Whether the book holds plans for @p v: a company's vehicle with orders, not a van the game drives. */
static bool PlansFreight(const Vehicle *v)
{
	return v->IsPrimaryVehicle() && !v->IsCompanyVan() && v->orders != nullptr && Company::IsValidID(v->owner);
}

void PlanFreightRun(const Vehicle *v, StationID passed)
{
	if (!PlansFreight(v)) return;
	FreightBook &book = Book();
	for (CargoType cargo : FreightCargoesOf(v)) {
		FreightPlan plan;
		plan.company = v->owner;
		plan.since = _scaled_tick_counter;
		plan.fetches = FreightPickups(v, cargo, passed);
		const FreightLap lap(v, cargo, plan.fetches);
		if (lap.IsEmpty() && plan.fetches.empty()) {
			book.Drop(v->index, cargo);
			continue;
		}
		const FreightDraft draft = lap.Draft();
		lap.PlanOut(plan, draft);
		for (StationID station : draft.stops) book.last_run[std::make_pair(station, cargo)] = _scaled_tick_counter;
		book.Set(v->index, cargo, std::move(plan));
	}
}

/** Write the plans of @p v, whose last start failed when @p start_refused. */
static void WriteFreightPlans(const Vehicle *v, bool start_refused)
{
	FreightBook &book = Book();
	if (!PlansFreight(v)) {
		book.Drop(v->index);
		return;
	}
	const std::vector<CargoType> cargoes = FreightCargoesOf(v);
	std::vector<CargoType> refitted;
	for (auto it = book.plans.lower_bound(std::make_pair(v->index, CargoType{})); it != book.plans.end() && it->first.first == v->index; ++it) {
		if (!Has(cargoes, it->first.second)) refitted.push_back(it->first.second);
	}
	for (CargoType cargo : refitted) book.Drop(v->index, cargo);
	if (cargoes.empty()) return;

	const FreightStance stance = FreightStanceOf(v);
	const bool at_stop = v->current_order.IsType(OT_LOADING);
	for (CargoType cargo : cargoes) {
		const FreightPlan *old = book.Find(v->index, cargo);
		FreightPlan plan;
		plan.company = v->owner;
		plan.waiting = stance == FreightStance::Waits;
		plan.refused = plan.waiting && (start_refused || (old != nullptr && old->refused));
		/* A stopped vehicle's age starts over once it runs again. */
		const bool same_stay = old != nullptr && old->waiting == plan.waiting && stance != FreightStance::Off && (plan.waiting || !at_stop);
		plan.since = same_stay ? old->since : _scaled_tick_counter;
		if (old != nullptr && !plan.waiting) {
			const std::vector<StationID> pickups = FreightPickups(v, cargo);
			std::ranges::copy_if(old->fetches, std::back_inserter(plan.fetches), [&](StationID station) { return Has(pickups, station); });
		}
		const FreightLap lap(v, cargo, plan.fetches);
		if (lap.IsEmpty() && plan.fetches.empty()) {
			book.Drop(v->index, cargo);
			continue;
		}
		if (plan.waiting) {
			if (!plan.refused) lap.PlanWaiting(plan);
		} else if (stance == FreightStance::Out && !IsOlderThanDays(plan.since, v->type == VehicleType::Ship ? 2 : 1)) {
			/* One longer than that between stops is lost or stuck, so it keeps no buyer waiting. */
			lap.PlanOut(plan);
		}
		book.Set(v->index, cargo, std::move(plan));
	}
}

void UpdateFreightPlans(const Vehicle *v)
{
	WriteFreightPlans(v, false);
}

void OnFreightStartRefused(const Vehicle *v)
{
	WriteFreightPlans(v, true);
}

void OnFreightVehicleLoaded(const Vehicle *front, CargoType cargo)
{
	if (IsFreightCargo(cargo)) Book().last_run[std::make_pair(front->last_station_visited, cargo)] = _scaled_tick_counter;
}

void OnFreightVehicleLeaves(const Vehicle *v)
{
	FreightBook &book = Book();
	for (auto it = book.plans.lower_bound(std::make_pair(v->index, CargoType{})); it != book.plans.end() && it->first.first == v->index; ++it) {
		std::erase(it->second.fetches, v->last_station_visited);
		it->second.since = _scaled_tick_counter;
	}
}

void OnFreightVehicleReplaced(VehicleID from, VehicleID to)
{
	Book().Move(from, to);
}

void OnFreightVehicleDeleted(VehicleID vehicle)
{
	Book().Drop(vehicle);
}

void OnTick_FreightBook()
{
	FreightBook &book = Book();
	const uint slot = static_cast<uint>(_scaled_tick_counter % BOOK_SWEEP_TICKS);
	if (slot == 0) {
		for (auto it = book.last_run.begin(); it != book.last_run.end();) {
			it = IsOlderThanDays(it->second, 1) ? book.last_run.erase(it) : std::next(it);
		}
	}
	uint64_t digest = book.plans.size();
	for (size_t index = slot; index < Vehicle::GetPoolSize(); index += BOOK_SWEEP_TICKS) {
		const VehicleID id(static_cast<uint32_t>(index));
		const Vehicle *v = Vehicle::GetIfValid(id);
		if (v == nullptr || !v->IsPrimaryVehicle()) {
			book.Drop(id);
			continue;
		}
		UpdateFreightPlans(v);
		for (auto it = book.plans.lower_bound(std::make_pair(id, CargoType{})); it != book.plans.end() && it->first.first == id; ++it) {
			const FreightPlan &plan = it->second;
			digest = MixDigest(MixDigest(digest, index), plan.since);
			for (const auto &[buyer, units] : plan.shares) digest = MixDigest(MixDigest(digest, buyer.place), units);
			for (const auto &[pool, units] : plan.claims) digest = MixDigest(MixDigest(digest, pool.place), units);
			digest = MixDigest(digest, plan.short_units);
		}
	}
	UpdateStateChecksum(digest);
}

std::vector<std::string> FreightBookBreaks()
{
	const FreightBook &book = Book();
	std::vector<std::string> breaks;
	FreightSums sums;
	for (const auto &[key, plan] : book.plans) {
		const auto &[vehicle, cargo] = key;
		sums.Count(plan, true);
		const Vehicle *v = Vehicle::GetIfValid(vehicle);
		if (v == nullptr || !PlansFreight(v)) {
			breaks.push_back(fmt::format("freight plan of vehicle {}, which carries none", vehicle));
			continue;
		}
		if (plan.company != v->owner) breaks.push_back(fmt::format("freight plan of vehicle {} for company {}, not its owner {}", vehicle, plan.company, v->owner));
		if (plan.refused && (!plan.waiting || plan.short_units > 0)) breaks.push_back(fmt::format("vehicle {} that cannot start holds back others", vehicle));
		if (plan.waiting && (!plan.shares.empty() || !plan.claims.empty() || !plan.fetches.empty())) breaks.push_back(fmt::format("waiting vehicle {} keeps room or freight for itself", vehicle));
		if (!Has(FreightCargoesOf(v), cargo)) breaks.push_back(fmt::format("freight plan of vehicle {} for cargo {}, which it has no room for", vehicle, cargo));
	}
	if (!(sums.booked == book.sums.booked)) breaks.push_back("freight booked by buyer differs from the plans");
	if (!(sums.shorts == book.sums.shorts)) breaks.push_back("freight short of room differs from the plans");
	if (!(sums.claimed == book.sums.claimed)) breaks.push_back("freight claimed by stop differs from the plans");
	return breaks;
}

std::vector<std::string> FreightPlanLines(const Vehicle *v)
{
	static constexpr std::array<std::string_view, to_underlying(FreightBuyerKind::End)> BUYER_NAMES{"industry", "depot tank", "airport tank", "credit"};
	static constexpr std::array<std::string_view, to_underlying(FreightPoolKind::End)> POOL_NAMES{"next stop", "any stop", "store"};
	std::vector<std::string> lines;
	const FreightBook &book = Book();
	for (auto it = book.plans.lower_bound(std::make_pair(v->index, CargoType{})); it != book.plans.end() && it->first.first == v->index; ++it) {
		const FreightPlan &plan = it->second;
		std::string line = fmt::format("cargo {},{},since {} min", CargoSpec::Get(it->first.second)->label.AsString(), plan.refused ? "cannot start" : plan.waiting ? "waits" : "out", (_scaled_tick_counter - plan.since) / PEEP_TICKS_PER_MINUTE);
		for (const auto &[buyer, units] : plan.shares) line += fmt::format(",brings {} to {} {}", units, BUYER_NAMES[to_underlying(buyer.kind)], buyer.place);
		for (const auto &[pool, units] : plan.claims) line += fmt::format(",fetches {} at {} {}", units, POOL_NAMES[to_underlying(pool.kind)], pool.place);
		if (plan.short_units > 0) line += fmt::format(",no room for {}", plan.short_units);
		lines.push_back(std::move(line));
	}
	return lines;
}
