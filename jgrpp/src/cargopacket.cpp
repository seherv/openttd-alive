/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargopacket.cpp Implementation of the cargo packets. */

#include "stdafx.h"
#include "command_type.h"
#include "debug.h"
#include "station_base.h"
#include "station_func.h"
#include "core/pool_func.hpp"
#include "core/random_func.hpp"
#include "economy_base.h"
#include "cargoaction.h"
#include "order_type.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "string_func.h"
#include "strings_func.h"
#include "3rdparty/cpp-btree/btree_map.h"
#include "peeps/peep.h"

#include "table/strings.h"

#include <vector>

#include "safeguards.h"

/* Initialize the cargopacket-pool */
CargoPacketPool _cargopacket_pool("CargoPacket");
CargoDeliveryStats _cargo_delivery_stats;
INSTANTIATE_POOL_METHODS(CargoPacket)

btree::btree_map<uint64_t, Money> _cargo_packet_deferred_payments;

void ClearCargoPacketDeferredPayments() {
	_cargo_packet_deferred_payments.clear();
}

void ChangeOwnershipOfCargoPacketDeferredPayments(Owner old_owner, Owner new_owner)
{
	std::vector<std::pair<uint64_t, Money>> to_merge;
	auto iter = _cargo_packet_deferred_payments.begin();
	while (iter != _cargo_packet_deferred_payments.end()) {
		uint64_t k = iter->first;
		if ((CompanyID) GB(k, 24, 8) == old_owner) {
			if (new_owner != INVALID_OWNER) {
				SB(k, 24, 8, new_owner.base());
				to_merge.push_back({ k, iter->second });
			}
			iter = _cargo_packet_deferred_payments.erase(iter);
		} else {
			++iter;
		}
	}
	for (auto &m : to_merge) {
		_cargo_packet_deferred_payments[m.first] += m.second;
	}
}

inline uint64_t CargoPacketDeferredPaymentKey(CargoPacketID id, CompanyID cid, VehicleType type)
{
	return (((uint64_t) id.base()) << 32) | (cid.base() << 24) | (to_underlying(type) << 22);
}

template <typename F>
inline void IterateCargoPacketDeferredPayments(CargoPacketID index, bool erase_range, F functor)
{
	auto start_iter = _cargo_packet_deferred_payments.lower_bound(CargoPacketDeferredPaymentKey(index, (CompanyID) 0, (VehicleType) 0));
	auto iter = start_iter;
	for (; iter != _cargo_packet_deferred_payments.end() && iter->first >> 32 == index; ++iter) {
		functor(iter->second, (CompanyID) GB(iter->first, 24, 8), (VehicleType) GB(iter->first, 22, 2));
	}
	if (erase_range) {
		_cargo_packet_deferred_payments.erase(start_iter, iter);
	}
}

std::string DumpCargoPacketDeferredPaymentStats()
{
	Money payments[256][4] = {};
	for (auto &it : _cargo_packet_deferred_payments) {
		payments[GB(it.first, 24, 8)][GB(it.first, 22, 2)] += it.second;
	}

	format_buffer buffer;
	for (uint i = 0; i < 256; i++) {
		for (uint j = 0; j < 4; j++) {
			if (payments[i][j] != 0) {
				AppendStringInPlace(buffer, STR_COMPANY_NAME, i);
				buffer.append(" (");
				AppendStringInPlace(buffer, STR_REPLACE_VEHICLE_TRAIN + j);
				buffer.append("): ");
				AppendStringInPlace(buffer, STR_JUST_CURRENCY_LONG, payments[i][j]);
				buffer.push_back('\n');
			}
		}
	}
	buffer.format("Deferred payment count: {}\n", _cargo_packet_deferred_payments.size());
	buffer.format("Total cargo packets: {}\n", CargoPacket::GetNumItems());
	return buffer.to_string();
}

/**
 * Create a new packet for savegame loading.
 * @param index Index into the cargo packet pool.
 */
CargoPacket::CargoPacket(CargoPacketID index) : PoolItemBase(index)
{
}

/**
 * Creates a new cargo packet.
 *
 * @param index Index into the cargo packet pool.
 * @param first_station Source station of the packet.
 * @param count         Number of cargo entities to put in this packet.
 * @param source        Source of the packet (for subsidies).
 * @pre count != 0
 */
CargoPacket::CargoPacket(CargoPacketID index, StationID first_station,uint16_t count, Source source) :
		PoolItemBase(index),
		count(count),
		source(source),
		first_station(first_station)
{
	dbg_assert(count != 0);
}

/**
 * Create a new cargo packet. Used for older savegames to load in their partial data.
 *
 * @param index Index into the cargo packet pool.
 * @param count              Number of cargo entities to put in this packet.
 * @param periods_in_transit Number of cargo aging periods the cargo has been in transit.
 * @param first_station      Station the cargo was initially loaded.
 * @param source_xy          Station location the cargo was initially loaded.
 * @param feeder_share       Feeder share the packet has already accumulated.
 */
CargoPacket::CargoPacket(CargoPacketID index, uint16_t count, uint16_t periods_in_transit, StationID first_station, TileIndex source_xy, Money feeder_share) :
		PoolItemBase(index),
		count(count),
		periods_in_transit(periods_in_transit),
		feeder_share(feeder_share),
		source_xy(source_xy),
		first_station(first_station)
{
	assert(count != 0);
}

/**
 * Creates a new cargo packet. Used when loading or splitting packets.
 *
 * @param index Index into the cargo packet pool.
 * @param count         Number of cargo entities to put in this packet.
 * @param feeder_share  Feeder share the packet has already accumulated.
 * @param original      The original packet we are splitting.
 */
CargoPacket::CargoPacket(CargoPacketID index, uint16_t count, Money feeder_share, const CargoPacket &original) :
		PoolItemBase(index),
		count(count),
		periods_in_transit(original.periods_in_transit),
		feeder_share(feeder_share),
		source_xy(original.source_xy),
		travelled(original.travelled),
		source(original.source),
		first_station(original.first_station),
		next_hop(original.next_hop),
		destination(original.destination),
		route_station(original.route_station),
		route_id(original.route_id),
		peep_trip(original.peep_trip),
		council_counted(original.council_counted)
{
	dbg_assert(count != 0);
#ifdef WITH_FULL_ASSERTS
	this->flags |= (original.flags & CPF_IN_VEHICLE);
#endif /* WITH_FULL_ASSERTS */
}

/** Destroy the packet. */
CargoPacket::~CargoPacket()
{
	if (CleaningPool()) return;

	if (this->flags & CPF_HAS_DEFERRED_PAYMENT) {
		IterateCargoPacketDeferredPayments(this->index, true, [](Money &payment, CompanyID cid, VehicleType type) { });
	}
}

/**
 * Split this packet in two and return the split off part.
 * @param new_size Size of the split part.
 * @return Split off part, or nullptr if no packet could be allocated!
 */
CargoPacket *CargoPacket::Split(uint new_size)
{
	if (!CargoPacket::CanAllocateItem()) return nullptr;

	Money fs = this->GetFeederShare(new_size);
	CargoPacket *cp_new = CargoPacket::Create(new_size, fs, *this);
	this->feeder_share -= fs;

	if (this->flags & CPF_HAS_DEFERRED_PAYMENT) {
		std::vector<std::pair<uint64_t, Money>> to_add;
		IterateCargoPacketDeferredPayments(this->index, false, [&](Money &payment, CompanyID cid, VehicleType type) {
			Money share = payment * new_size / static_cast<uint>(this->count);
			payment -= share;
			to_add.push_back({ CargoPacketDeferredPaymentKey(cp_new->index, cid, type), share });
		});
		for (auto &m : to_add) {
			_cargo_packet_deferred_payments[m.first] = m.second;
		}
		cp_new->flags |= CPF_HAS_DEFERRED_PAYMENT;
	}

	this->count -= new_size;
	return cp_new;
}

/**
 * Merge another packet into this one.
 * @param cp Packet to be merged in.
 */
void CargoPacket::Merge(CargoPacket *cp)
{
	this->count += cp->count;
	this->feeder_share += cp->feeder_share;

	if (cp->flags & CPF_HAS_DEFERRED_PAYMENT) {
		std::vector<std::pair<uint64_t, Money>> to_merge;
		IterateCargoPacketDeferredPayments(cp->index, true, [&](Money &payment, CompanyID cid, VehicleType type) {
			to_merge.push_back({ CargoPacketDeferredPaymentKey(this->index, cid, type), payment });
		});
		cp->flags &= ~CPF_HAS_DEFERRED_PAYMENT;

		for (auto &m : to_merge) {
			_cargo_packet_deferred_payments[m.first] += m.second;
		}
		this->flags |= CPF_HAS_DEFERRED_PAYMENT;
	}

	delete cp;
}

/**
 * Reduce the packet by the given amount and remove the feeder share.
 * @param count Amount to be removed.
 */
void CargoPacket::Reduce(uint count)
{
	dbg_assert(count < this->count);
	this->feeder_share -= this->GetFeederShare(count);
	if (this->flags & CPF_HAS_DEFERRED_PAYMENT) {
		IterateCargoPacketDeferredPayments(this->index, false, [&](Money &payment, CompanyID cid, VehicleType type) {
			payment -= payment * count / static_cast<uint>(this->count);
		});
	}
	this->count -= count;
}

void CargoPacket::RegisterDeferredCargoPayment(CompanyID cid, VehicleType type, Money payment)
{
	this->flags |= CPF_HAS_DEFERRED_PAYMENT;
	_cargo_packet_deferred_payments[CargoPacketDeferredPaymentKey(this->index, cid, type)] += payment;
}

void CargoPacket::PayDeferredPayments()
{
	if (this->flags & CPF_HAS_DEFERRED_PAYMENT) {
		IterateCargoPacketDeferredPayments(this->index, true, [&](Money &payment, CompanyID cid, VehicleType type) {
			ExpensesType exp;
			switch (type) {
				case VehicleType::Train: exp = ExpensesType::TrainRevenue; break;
				case VehicleType::Road: exp = ExpensesType::RoadVehRevenue; break;
				case VehicleType::Ship: exp = ExpensesType::ShipRevenue; break;
				case VehicleType::Aircraft: exp = ExpensesType::AircraftRevenue; break;
				default: NOT_REACHED();
			}
			SubtractMoneyFromCompany(cid, CommandCost(exp, -payment));
		});
		this->flags &= ~CPF_HAS_DEFERRED_PAYMENT;
	}
}

/**
 * Invalidates (sets source_id to INVALID_SOURCE) all cargo packets from given source.
 * @param src Index of source.
 */
/* static */ void CargoPacket::InvalidateAllFrom(Source src)
{
	for (CargoPacket *cp : CargoPacket::Iterate()) {
		if (cp->source == src) cp->source.MakeInvalid();
	}
}

/**
 * Invalidates (sets to StationID::Invalid()) the source, destination and route of all cargo packets referring to the given station.
 * @param sid Station that gets removed.
 */
/* static */ void CargoPacket::InvalidateAllFrom(StationID sid)
{
	for (CargoPacket *cp : CargoPacket::Iterate()) {
		if (cp->first_station == sid) cp->first_station = StationID::Invalid();
		if (cp->destination == sid) cp->ClearRouting();
		if (cp->route_station == sid) cp->ClearRoute();
	}
}

/* static */ bool CargoPacket::ValidateDeferredCargoPayments()
{
	for (auto &it : _cargo_packet_deferred_payments) {
		uint id = it.first >> 32;
		const CargoPacket *cp = CargoPacket::GetIfValid(id);
		if (!cp) return false;
		if (!(cp->flags & CPF_HAS_DEFERRED_PAYMENT)) return false;
	}
	return true;
}

/*
 *
 * Cargo list implementation
 *
 */

/**
 * Destroy the cargolist ("frees" all cargo packets).
 */
template <class Tinst, class Tcont>
CargoList<Tinst, Tcont>::~CargoList()
{
	for (Iterator it(this->packets.begin()); it != this->packets.end(); ++it) {
		delete *it;
	}
}

/**
 * Empty the cargo list, but don't free the cargo packets;
 * the cargo packets are cleaned by CargoPacket's CleanPool.
 */
template <class Tinst, class Tcont>
void CargoList<Tinst, Tcont>::OnCleanPool()
{
	this->packets.clear();
}

/**
 * Update the cached values to reflect the removal of this packet or part of it.
 * Decreases count and periods_in_transit.
 * @param cp Packet to be removed from cache.
 * @param count Amount of cargo from the given packet to be removed.
 */
template <class Tinst, class Tcont>
void CargoList<Tinst, Tcont>::RemoveFromCache(const CargoPacket *cp, uint count)
{
	dbg_assert(count <= cp->count);
	this->count -= count;
	this->cargo_periods_in_transit -= static_cast<uint64_t>(cp->periods_in_transit) * count;
}

/**
 * Update the cache to reflect adding of this packet.
 * Increases count and periods_in_transit.
 * @param cp New packet to be inserted.
 */
template <class Tinst, class Tcont>
void CargoList<Tinst, Tcont>::AddToCache(const CargoPacket *cp)
{
	this->count += cp->count;
	this->cargo_periods_in_transit += static_cast<uint64_t>(cp->periods_in_transit) * cp->count;
}

/** Invalidates the cached data and rebuilds it. */
template <class Tinst, class Tcont>
void CargoList<Tinst, Tcont>::InvalidateCache()
{
	this->count = 0;
	this->cargo_periods_in_transit = 0;

	for (ConstIterator it(this->packets.begin()); it != this->packets.end(); it++) {
		static_cast<Tinst *>(this)->AddToCache(*it);
	}
}

/**
 * Tries to merge the second packet into the first and return if that was
 * successful.
 * @param icp Packet to be merged into.
 * @param cp Packet to be eliminated.
 * @return If the packets could be merged.
 */
template <class Tinst, class Tcont>
/* static */ bool CargoList<Tinst, Tcont>::TryMerge(CargoPacket *icp, CargoPacket *cp)
{
	if (Tinst::AreMergable(icp, cp) &&
			icp->count + cp->count <= CargoPacket::MAX_COUNT) {
		icp->Merge(cp);
		return true;
	} else {
		return false;
	}
}

/*
 *
 * Vehicle cargo list implementation.
 *
 */

/**
 * Appends the given cargo packet. Tries to merge it with another one in the
 * packets list. If no fitting packet is found, appends it. You can only append
 * packets to the ranges of packets designated for keeping or loading.
 * Furthermore if there are already packets reserved for loading you cannot
 * directly add packets to the "keep" list. You first have to load the reserved
 * ones.
 * @warning After appending this packet may not exist anymore!
 * @note Do not use the cargo packet anymore after it has been appended to this CargoList!
 * @param cp Cargo packet to add.
 * @param action Either MoveToAction::Keep if you want to add the packet directly or MoveToAction::Load
 * if you want to reserve it first.
 * @pre cp != nullptr
 * @pre action == MoveToAction::Load || (action == MoveToAction::Keep && this->designation_counts[MoveToAction::Load] == 0)
 */
void VehicleCargoList::Append(CargoPacket *cp, MoveToAction action)
{
	dbg_assert(cp != nullptr);
	dbg_assert(action == MoveToAction::Load ||
			(action == MoveToAction::Keep && this->action_counts[MoveToAction::Load] == 0));
	this->AddToMeta(cp, action);

	if (this->count == cp->count) {
		this->packets.push_back(cp);
		return;
	}

	if (action == MoveToAction::Keep) {
		/* Merging further in puts cargo loaded during a stop among the units kept from before it (Vehicle::kept_on_arrival). */
		if (!VehicleCargoList::TryMerge(this->packets.back(), cp)) this->packets.push_back(cp);
		return;
	}

	uint sum = cp->count;
	for (ReverseIterator it(this->packets.rbegin()); it != this->packets.rend(); it++) {
		CargoPacket *icp = *it;
		if (VehicleCargoList::TryMerge(icp, cp)) return;
		sum += icp->count;
		if (sum >= this->action_counts[action]) {
			this->packets.push_back(cp);
			return;
		}
	}

	NOT_REACHED();
}

/**
 * Shifts cargo from the front of the packet list and applies some action to it.
 * @tparam Taction Action class or function to be used. It should define
 *                 "bool operator()(CargoPacket *)". If true is returned the
 *                 cargo packet will be removed from the list. Otherwise it
 *                 will be kept and the loop will be aborted.
 * @param action Action instance to be applied.
 */
template <class Taction>
void VehicleCargoList::ShiftCargo(Taction action)
{
	Iterator it(this->packets.begin());
	while (it != this->packets.end() && action.MaxMove() > 0) {
		CargoPacket *cp = *it;
		if (action(cp)) {
			it = this->packets.erase(it);
		} else {
			break;
		}
	}
}

/**
 * Shifts cargo from the front of the packet list and applies some action to it.
 * @tparam Taction Action class or function to be used. It should define
 *                 "bool operator()(CargoPacket *, std::vector<CargoPacket*> &)". If true is returned the
 *                 cargo packet will be removed from the list. Otherwise it
 *                 will be kept and the loop will be aborted.
 *                 The second method parameter can be appended to, to prepend items to the packet list
 * @param action Action instance to be applied.
 * @param filter Cargo packet filter.
 */
template <class Taction, class Tfilter>
void VehicleCargoList::ShiftCargoWithFrontInsert(Taction action, Tfilter filter)
{
	std::vector<CargoPacket *> packets_to_front_insert;

	Iterator it(this->packets.begin());
	while (it != this->packets.end() && action.MaxMove() > 0) {
		CargoPacket *cp = *it;
		if (!filter(cp)) {
			++it;
			continue;
		}
		if (action(cp, packets_to_front_insert)) {
			it = this->packets.erase(it);
		} else {
			break;
		}
	}

	for (CargoPacket *cp : packets_to_front_insert) {
		this->packets.push_front(cp);
	}
}

/**
 * Pops cargo from the back of the packet list and applies some action to it.
 * @tparam Taction Action class or function to be used. It should define
 *                 "bool operator()(CargoPacket *)". If true is returned the
 *                 cargo packet will be removed from the list. Otherwise it
 *                 will be kept and the loop will be aborted.
 * @param action Action instance to be applied.
 */
template <class Taction>
void VehicleCargoList::PopCargo(Taction action)
{
	if (this->packets.empty()) return;
	for (auto it = this->packets.end(); it != this->packets.begin();) {
		if (action.MaxMove() <= 0) break;
		--it;
		CargoPacket *cp = *it;
		if (action(cp)) {
			it = this->packets.erase(it);
		} else {
			break;
		}
	}
}

void VehicleCargoList::AssertCountConsistencyError() const
{
	assert_msg(this->action_counts[MoveToAction::Keep] +
			this->action_counts[MoveToAction::Deliver] +
			this->action_counts[MoveToAction::Transfer] +
			this->action_counts[MoveToAction::Load] == this->count,
			"{} + {} + {} + {} != {}, ({} in {} packets)",
			this->action_counts[MoveToAction::Keep],
			this->action_counts[MoveToAction::Deliver],
			this->action_counts[MoveToAction::Transfer],
			this->action_counts[MoveToAction::Load],
			this->count,
			this->RecalculateCargoTotal(),
			this->packets.size());
}

/**
 * Update the cached values to reflect the removal of this packet or part of it.
 * Decreases count, feeder share and periods_in_transit.
 * @param cp Packet to be removed from cache.
 * @param count Amount of cargo from the given packet to be removed.
 */
void VehicleCargoList::RemoveFromCache(const CargoPacket *cp, uint count)
{
	this->feeder_share -= cp->GetFeederShare(count);
	this->Parent::RemoveFromCache(cp, count);
}

/**
 * Update the cache to reflect adding of this packet.
 * Increases count, feeder share and periods_in_transit.
 * @param cp New packet to be inserted.
 */
void VehicleCargoList::AddToCache(const CargoPacket *cp)
{
	this->feeder_share += cp->feeder_share;
	this->Parent::AddToCache(cp);
}

/**
 * Removes a packet or part of it from the metadata.
 * @param cp Packet to be removed.
 * @param action MoveToAction of the packet (for updating the counts).
 * @param count Amount of cargo to be removed.
 */
void VehicleCargoList::RemoveFromMeta(const CargoPacket *cp, MoveToAction action, uint count)
{
	dbg_assert(count <= this->action_counts[action]);
	this->AssertCountConsistency();
	this->RemoveFromCache(cp, count);
	this->action_counts[action] -= count;
	this->AssertCountConsistency();
}

/**
 * Adds a packet to the metadata.
 * @param cp Packet to be added.
 * @param action MoveToAction of the packet.
 */
void VehicleCargoList::AddToMeta(const CargoPacket *cp, MoveToAction action)
{
	this->AssertCountConsistency();
	this->AddToCache(cp);
	this->action_counts[action] += cp->count;
	this->AssertCountConsistency();
}

/**
 * Ages the all cargo in this list.
 */
void VehicleCargoList::AgeCargo()
{
	for (const auto &cp : this->packets) {
		/* If we're at the maximum, then we can't increase no more. */
		if (cp->periods_in_transit == UINT16_MAX) continue;

		cp->periods_in_transit++;
		this->cargo_periods_in_transit += cp->count;
	}
}

/**
 * Take peeps out of a vehicle that is not loading or unloading.
 * @param min_periods Only peeps whose trip has lasted at least this many cargo aging periods.
 * @return Each trip taken out with its number of peeps, nothing while cargo is being moved.
 */
std::vector<std::pair<PeepTrip, uint>> VehicleCargoList::TakePeeps(uint16_t min_periods)
{
	std::vector<std::pair<PeepTrip, uint>> taken;
	if (this->action_counts[MoveToAction::Keep] != this->count) return taken;
	for (auto it = this->packets.begin(); it != this->packets.end();) {
		CargoPacket *cp = *it;
		if (!cp->peep_trip.IsValid() || cp->periods_in_transit < min_periods) {
			++it;
			continue;
		}
		taken.emplace_back(cp->peep_trip, cp->count);
		this->RemoveFromMeta(cp, MoveToAction::Keep, cp->count);
		it = this->packets.erase(it);
		delete cp;
	}
	return taken;
}

/**
 * Choose action to be performed with a cargo packet that has a next hop.
 * @param cargo_next Next hop the cargo wants to pass.
 * @param next_station Next station(s) the vehicle may stop at.
 * @return MoveToAction::Keep if the vehicle will stop at the next hop, MoveToAction::Transfer otherwise.
 */
/* static */ VehicleCargoList::MoveToAction VehicleCargoList::ChooseAction(StationID cargo_next, std::span<const StationID> next_station)
{
	return (std::ranges::find(next_station, cargo_next) != std::end(next_station)) ? MoveToAction::Keep : MoveToAction::Transfer;
}

/**
 * Stages cargo for unloading. The cargo is sorted so that packets to be
 * transferred, delivered or kept are in consecutive chunks in the list. At the
 * same time the designation_counts are updated to reflect the size of those
 * chunks.
 *
 * Cargo with a destination follows its route and is only delivered there.
 * After an order edit its route and its vehicle part ways. It stays aboard
 * while the vehicle still brings it on (RideAhead). Else, when the route no
 * longer leads on from here, it replans, and with no way on it gets off and
 * waits for the next plan. Cargo without a destination is
 * delivered at the first accepting station. A transfer order delivers only
 * freight bound here, and peeps on it still get off where the station takes
 * them. On that order undirected freight takes a route from here if the plan
 * has one, else gets off to wait for any vehicle. Freight its destination refuses
 * on arrival takes a route from here to another taker, or stays aboard. A
 * transfer order puts it off, and so does an unload order unless a closed intake
 * refused it. The takers here take freight only up to their room, and the rest
 * is split off and staged as freight a closed intake refuses. Of that rest, what a
 * taker whose door is shut by the hour has room for stays aboard with its
 * destination for the door to open, unless a transfer order puts it off.
 * @param accepted If the cargo will be accepted at the station.
 * @param intakes_closed If closed intakes are all that keep the station from accepting the cargo.
 * @param room How much more of the cargo the takers here have room for, less what this staging leaves for delivery.
 * @param door What the takers here whose door is shut have room for, less what this staging keeps for them, or nullptr where the station refuses the cargo.
 * @param finder Routes from the station for the cargo, shared by the parts of one consist.
 * @param ahead Where the vehicle still takes the cargo after this station, shared by the parts of one consist.
 * @param current_station ID of the station.
 * @param next_station ID of the station the vehicle will go to next.
 * @param unload_type OrderUnloadType that will apply to the unload operation.
 * @param ge GoodsEntry for the routes.
 * @param cargo The cargo type of the cargo.
 * @param payment Payment object for registering transfers.
 * @param current_tile Current tile the cargo handling is happening on.
 * @return \c true iff any cargo will be unloaded.
 */
bool VehicleCargoList::Stage(bool accepted, bool intakes_closed, uint &room, KeptFreightRoom *door, RouteFinder &finder, RideAhead &ahead, StationID current_station, std::span<const StationID> next_station, OrderUnloadType unload_type, const GoodsEntry *ge, CargoType cargo, CargoPayment *payment, TileIndex current_tile)
{
	this->AssertCountConsistency();
	dbg_assert(this->action_counts[MoveToAction::Load] == 0);
	this->action_counts[MoveToAction::Transfer] = this->action_counts[MoveToAction::Deliver] = this->action_counts[MoveToAction::Keep] = 0;
	Iterator it = this->packets.begin();
	uint sum = 0;
	CargoPacketList transfer_deliver;
	std::vector<CargoPacket *> keep;

	dbg_assert(this->count > 0 || it == this->packets.end());
	while (sum < this->count) {
		CargoPacket *cp = *it;

		it = this->packets.erase(it);
		StationID cargo_next = StationID::Invalid();
		MoveToAction action = MoveToAction::Load;

		/* A transfer order delivers only what is bound here, so it leaves the takers' room to others. */
		const bool delivers = unload_type != OrderUnloadType::Transfer || cp->peep_trip.IsValid() || cp->destination == current_station;
		bool deliverable_here = accepted && delivers && cp->first_station != current_station;
		bool full = false;
		bool at_door = false;
		if (deliverable_here && unload_type != OrderUnloadType::NoUnload && !cp->peep_trip.IsValid() && (!cp->HasDestination() || cp->destination == current_station)) {
			/* What the room leaves over comes next, as a packet of its own. */
			CargoPacket *over = room > 0 && room < cp->count ? cp->Split(cp->count - room) : nullptr;
			if (over != nullptr) it = this->packets.insert(it, over);
			full = room < cp->count;
			if (!full) room -= cp->count;
			if (full && door != nullptr && unload_type != OrderUnloadType::Transfer) {
				const uint grant = door->For(*cp);
				CargoPacket *rest = grant > 0 && grant < cp->count ? cp->Split(cp->count - grant) : nullptr;
				if (rest != nullptr) it = this->packets.insert(it, rest);
				at_door = grant >= cp->count;
				if (at_door) door->Take(*cp, cp->count);
			}
		}
		if (full) deliverable_here = false;
		/* Freight whose taker here refuses it now looks for another from here, as undirected cargo does. Freight sent back to its pickup gets off there as before. */
		const bool refused = !at_door && cp->destination == current_station && cp->first_station != current_station && (!accepted || full) && !cp->peep_trip.IsValid();
		if (refused) cp->ClearRouting();
		const bool directed = cp->HasDestination();
		/* On an unload order, freight a closed intake or a full room turns away waits aboard as on a plain order. Put off here, the station rating takes it. */
		const bool held = !at_door && (intakes_closed || full) && !directed && delivers && cp->first_station != current_station && !cp->peep_trip.IsValid();
		const OrderUnloadType packet_unload = held && unload_type == OrderUnloadType::Unload ? OrderUnloadType::UnloadIfPossible : unload_type;
		const bool force_keep = at_door || (packet_unload == OrderUnloadType::NoUnload);
		const bool force_transfer = (packet_unload == OrderUnloadType::Transfer) || (packet_unload == OrderUnloadType::Unload);
		const auto rides_on = [&](StationID hop) { return !force_transfer && ahead.TakesOn(cp, hop); };

		if (force_keep) {
			action = MoveToAction::Keep;
		} else if (directed && cp->destination == current_station && deliverable_here) {
			action = MoveToAction::Deliver;
		} else if (directed) {
			cargo_next = RouteNextHop(cp, cargo, current_station);
			const bool boards_next = cargo_next != StationID::Invalid() && VehicleCargoList::ChooseAction(cargo_next, next_station) == MoveToAction::Keep;
			/* Back at the first station of its route it went in a circle, so it does not start over while its vehicle still goes there. */
			const bool circled = cp->route_station == current_station;
			const bool stays = !boards_next && rides_on(circled ? StationID::Invalid() : cargo_next);
			if (!stays && cargo_next == StationID::Invalid()) cargo_next = finder.Replan(cp, {});
			if (stays) {
				action = MoveToAction::Keep;
			} else if (cargo_next == StationID::Invalid()) {
				/* No way on from here. Get off and wait for the next plan. */
				action = MoveToAction::Transfer;
			} else {
				action = VehicleCargoList::ChooseAction(cargo_next, next_station);
				if (action == MoveToAction::Transfer && ge->IsLinkRestricted(cargo, cargo_next)) {
					/* Nothing loads here for that link, so the cargo needs a route it can board. */
					cargo_next = finder.Replan(cp, {&cargo_next, 1});
					action = cargo_next == StationID::Invalid() ? MoveToAction::Transfer : VehicleCargoList::ChooseAction(cargo_next, next_station);
				}
				if (force_transfer && action == MoveToAction::Keep) {
					/* This order forces the cargo off here. It takes a route that does not start where this vehicle goes next, or waits for the next plan. */
					cargo_next = finder.Find(cp, cp->destination, next_station);
					if (cargo_next == StationID::Invalid()) cp->ClearRoute();
					action = MoveToAction::Transfer;
				}
			}
		} else if (deliverable_here) {
			action = MoveToAction::Deliver;
		} else if (cp->peep_trip.IsValid()) {
			/* Peeps get off and choose their own way on. */
			action = MoveToAction::Transfer;
		} else {
			/* Undirected freight that cannot get off here takes a route from here if the plan has one. */
			cargo_next = finder.Pick(cp, true);
			action = cargo_next == StationID::Invalid() ? MoveToAction::Keep : VehicleCargoList::ChooseAction(cargo_next, next_station);
			if (action == MoveToAction::Transfer && rides_on(cargo_next)) action = MoveToAction::Keep;
			if (force_transfer && action == MoveToAction::Keep) {
				/* As for directed cargo, a route forced off here must not start where this vehicle goes next, or it boards again. */
				if (cargo_next != StationID::Invalid()) cargo_next = finder.Find(cp, cp->destination, next_station);
				if (cargo_next == StationID::Invalid()) cp->ClearRouting();
				action = MoveToAction::Transfer;
			}
		}
		Money share;
		switch (action) {
			case MoveToAction::Keep:
				keep.push_back(cp);
				break;
			case MoveToAction::Deliver:
				transfer_deliver.push_back(cp);
				break;
			case MoveToAction::Transfer:
				transfer_deliver.push_front(cp);
				/* Add feeder share here to allow reusing field for next station. */
				share = payment->PayTransfer(cargo, cp, cp->count, current_tile);
				cp->AddFeederShare(share);
				this->feeder_share += share;
				cp->next_hop = cargo_next;
				break;
			default:
				NOT_REACHED();
		}
		this->action_counts[action] += cp->count;
		if (refused || held) (cargo_next != StationID::Invalid() ? _cargo_delivery_stats.refused_routed : (action == MoveToAction::Keep ? _cargo_delivery_stats.refused_kept : _cargo_delivery_stats.refused_dropped)) += cp->count;
		if (at_door) {
			_cargo_delivery_stats.door_kept += cp->count;
		} else if (full) {
			_cargo_delivery_stats.over_room += cp->count;
		}
		sum += cp->count;
	}
	dbg_assert(this->packets.empty());
	this->packets = std::move(transfer_deliver);
	this->packets.insert(this->packets.end(), keep.begin(), keep.end());
	this->AssertCountConsistency();
	return this->action_counts[MoveToAction::Deliver] > 0 || this->action_counts[MoveToAction::Transfer] > 0;
}

/**
 * Make the freight staged for delivery at a station undirected once the station stops taking it during unloading,
 * so it looks for another taker at its next stop, like freight refused on arrival.
 * @param station The station.
 */
void VehicleCargoList::UndirectRefused(StationID station)
{
	const uint start = this->action_counts[MoveToAction::Transfer];
	const uint end = start + this->action_counts[MoveToAction::Deliver];
	uint sum = 0;
	for (CargoPacket *cp : this->packets) {
		if (sum >= end) break;
		if (sum >= start && cp->destination == station && !cp->peep_trip.IsValid()) cp->ClearRouting();
		sum += cp->count;
	}
}

/**
 * Clear the routing of the freight bound for @p station that did not come from there, for a vehicle leaving it.
 * @param station The station.
 * @return The units it cleared.
 */
uint VehicleCargoList::UndirectBoundFor(StationID station)
{
	uint cleared = 0;
	for (CargoPacket *cp : this->packets) {
		if (cp->destination != station || cp->first_station == station || cp->peep_trip.IsValid()) continue;
		cp->ClearRouting();
		cleared += cp->count;
	}
	return cleared;
}

/** The industry @p cp came from, or none. */
static IndustryID SourceIndustry(const CargoPacket &cp)
{
	const Source source = cp.GetSource();
	return source.type == SourceType::Industry ? source.ToIndustryID() : IndustryID::Invalid();
}

/** How much of @p cp the takers have room for, leaving out the room of the industry it came from. */
uint KeptFreightRoom::For(const CargoPacket &cp) const
{
	if (this->town) return this->total;
	const IndustryID own = SourceIndustry(cp);
	uint64_t others = this->tanks;
	for (const auto &[taker, room] : this->takers) {
		if (taker != own) others += room;
	}
	return std::min<uint64_t>(this->total, others);
}

/** Use @p amount of the room for @p cp, from takers other than the industry it came from. */
void KeptFreightRoom::Take(const CargoPacket &cp, uint amount)
{
	this->Use(amount, SourceIndustry(cp));
}

/** Use @p amount of the room, from takers other than industry @p own. */
void KeptFreightRoom::Use(uint amount, IndustryID own)
{
	this->total -= std::min(this->total, amount);
	if (this->town) return;
	const uint tanked = std::min(this->tanks, amount);
	this->tanks -= tanked;
	amount -= tanked;
	/* Delivery splits by need, not room, so taking the largest room first keeps the staged amount closest to what is taken. */
	while (amount > 0) {
		auto most = this->takers.end();
		for (auto it = this->takers.begin(); it != this->takers.end(); ++it) {
			if (it->first != own && it->second > 0 && (most == this->takers.end() || it->second > most->second)) most = it;
		}
		if (most == this->takers.end()) return;
		const uint used = std::min(most->second, amount);
		most->second -= used;
		amount -= used;
	}
}

/** Whether kept packet @p cp may be staged for delivery at @p station, where @p room has room for it. */
static bool StagesKept(const CargoPacket &cp, StationID station, const KeptFreightRoom &room)
{
	return cp.GetFirstStation() != station && !cp.GetPeepTrip().IsValid() && (!cp.HasDestination() || cp.GetDestination() == station) && room.For(cp) > 0;
}

/**
 * The first packet kept aboard that StageKept would stage at @p station with @p room, among the first @p eligible units kept, or nullptr.
 * @param station The station the vehicle stands at.
 * @param room Room of some of the takers there.
 * @param eligible Units at the front of the kept cargo that were aboard before this stop's loading began.
 */
const CargoPacket *VehicleCargoList::FirstKeptFor(StationID station, const KeptFreightRoom &room, uint eligible) const
{
	if (room.total == 0) return nullptr;
	const uint start = this->action_counts[MoveToAction::Transfer] + this->action_counts[MoveToAction::Deliver];
	const uint end = start + eligible;
	uint sum = 0;
	for (const CargoPacket *cp : this->packets) {
		if (sum >= end) return nullptr;
		const uint before = sum;
		sum += cp->count;
		if (before >= start && StagesKept(*cp, station, room)) return cp;
	}
	return nullptr;
}

/** Whether a peep rides in the cargo kept aboard. */
bool VehicleCargoList::KeepsPeeps() const
{
	const uint start = this->action_counts[MoveToAction::Transfer] + this->action_counts[MoveToAction::Deliver];
	const uint end = start + this->action_counts[MoveToAction::Keep];
	uint sum = 0;
	for (const CargoPacket *cp : this->packets) {
		if (sum >= end) break;
		const uint before = sum;
		sum += cp->count;
		if (before >= start && cp->peep_trip.IsValid()) return true;
	}
	return false;
}

/** How much of the first @p eligible units kept aboard the takers at @p station could take: freight from elsewhere, bound there or for nowhere. */
uint VehicleCargoList::KeptBoundFor(StationID station, uint eligible) const
{
	const uint start = this->action_counts[MoveToAction::Transfer] + this->action_counts[MoveToAction::Deliver];
	const uint end = start + eligible;
	uint sum = 0;
	uint bound = 0;
	for (const CargoPacket *cp : this->packets) {
		if (sum >= end) break;
		const uint before = sum;
		sum += cp->count;
		if (before < start || cp->first_station == station || cp->peep_trip.IsValid()) continue;
		if (!cp->HasDestination() || cp->destination == station) bound += std::min<uint>(cp->count, end - before);
	}
	return bound;
}

/**
 * Stage for delivery at @p station the kept freight it can take, once the vehicle standing there has nothing else
 * staged. Freight a full room or a closed intake turned away waits aboard until the takers have room again. Freight
 * loaded during this stop or first loaded here, freight bound elsewhere and peeps stay aboard.
 * @param station The station the vehicle stands at.
 * @param room What the takers there have room for, less what this staging leaves for delivery.
 * @param eligible Units at the front of the kept cargo that were aboard before this stop's loading began.
 * @return Amount staged for delivery.
 */
uint VehicleCargoList::StageKept(StationID station, KeptFreightRoom &room, uint eligible)
{
	this->AssertCountConsistency();
	if (eligible == 0 || room.total == 0 || this->action_counts[MoveToAction::Transfer] != 0 || this->action_counts[MoveToAction::Deliver] != 0) return 0;
	const auto stages = [&](const CargoPacket *cp) { return StagesKept(*cp, station, room); };
	/* A look before moving packets, since this runs each loading round of every vehicle standing with freight kept aboard. */
	uint sum = 0;
	bool any = false;
	for (const CargoPacket *cp : this->packets) {
		if (sum >= eligible) break;
		sum += cp->count;
		if (!stages(cp)) continue;
		any = true;
		break;
	}
	if (!any) return 0;
	std::vector<CargoPacket *> deliver;
	std::vector<CargoPacket *> kept;
	uint staged = 0;
	sum = 0;
	while (sum < eligible) {
		CargoPacket *cp = this->packets.front();
		this->packets.pop_front();
		const uint before = sum;
		sum += cp->count;
		if (!stages(cp)) {
			kept.push_back(cp);
			continue;
		}
		/* Merging can join cargo loaded here onto the last packet from before, so only its front part is eligible. */
		const uint grant = std::min(room.For(*cp), eligible - before);
		CargoPacket *over = grant < cp->count ? cp->Split(cp->count - grant) : nullptr;
		if (grant < cp->count && over == nullptr) {
			kept.push_back(cp);
			continue;
		}
		if (over != nullptr) kept.push_back(over);
		deliver.push_back(cp);
		room.Take(*cp, cp->count);
		staged += cp->count;
	}
	/* Kept cargo past the eligible front and the reserved cargo still loading stay behind these, where they were. */
	for (auto it = kept.rbegin(); it != kept.rend(); ++it) this->packets.push_front(*it);
	for (auto it = deliver.rbegin(); it != deliver.rend(); ++it) this->packets.push_front(*it);
	this->action_counts[MoveToAction::Keep] -= staged;
	this->action_counts[MoveToAction::Deliver] += staged;
	this->AssertCountConsistency();
	return staged;
}

/**
 * Stage for transfer at @p current_station the last @p max_move units kept aboard, as a ship
 * leaves what its way ahead cannot carry (docs/water-depth-code.md Ships). Each packet takes its next hop as Stage gives it.
 * Nothing must be reserved, since the units past Keep would go with it.
 * @param max_move Units to stage at most.
 * @param ge The station's goods entry of @p cargo.
 * @param finder Routes of @p cargo at the station.
 * @param current_station The station the vehicle stands at.
 * @param cargo The cargo of this list.
 * @param payment The payment that credits the transfer.
 * @param current_tile Tile the cargo leaves the vehicle on.
 * @return Units staged for transfer.
 */
uint VehicleCargoList::TransferKept(uint max_move, const GoodsEntry *ge, RouteFinder &finder, StationID current_station, CargoType cargo, CargoPayment *payment, TileIndex current_tile)
{
	this->AssertCountConsistency();
	assert(this->action_counts[MoveToAction::Load] == 0);
	max_move = std::min(max_move, this->action_counts[MoveToAction::Keep]);
	if (max_move == 0) return 0;
	const uint keep_end = this->action_counts[MoveToAction::Transfer] + this->action_counts[MoveToAction::Deliver] + this->action_counts[MoveToAction::Keep];
	const uint cut = keep_end - max_move;
	std::vector<CargoPacket *> stay;
	std::vector<CargoPacket *> moved;
	uint staged = 0;
	uint sum = 0;
	while (sum < keep_end) {
		CargoPacket *cp = this->packets.front();
		this->packets.pop_front();
		const uint before = sum;
		sum += cp->count;
		if (sum <= cut) {
			stay.push_back(cp);
			continue;
		}
		if (before < cut) {
			CargoPacket *back = cp->Split(sum - cut);
			stay.push_back(cp);
			if (back == nullptr) continue;
			cp = back;
		}
		if (cp->destination == current_station && !cp->peep_trip.IsValid()) cp->ClearRouting();
		StationID cargo_next = StationID::Invalid();
		if (cp->HasDestination()) {
			cargo_next = RouteNextHop(cp, cargo, current_station);
			if (cargo_next == StationID::Invalid()) cargo_next = finder.Replan(cp, {});
			/* Nothing loads here for that link, so the cargo needs a route it can board. */
			if (cargo_next != StationID::Invalid() && ge->IsLinkRestricted(cargo, cargo_next)) cargo_next = finder.Replan(cp, {&cargo_next, 1});
		} else if (!cp->peep_trip.IsValid()) {
			cargo_next = finder.Pick(cp, true);
		}
		const Money share = payment->PayTransfer(cargo, cp, cp->count, current_tile);
		cp->AddFeederShare(share);
		this->feeder_share += share;
		cp->next_hop = cargo_next;
		moved.push_back(cp);
		staged += cp->count;
	}
	for (auto it = stay.rbegin(); it != stay.rend(); ++it) this->packets.push_front(*it);
	for (auto it = moved.rbegin(); it != moved.rend(); ++it) this->packets.push_front(*it);
	this->action_counts[MoveToAction::Keep] -= staged;
	this->action_counts[MoveToAction::Transfer] += staged;
	this->AssertCountConsistency();
	return staged;
}

/** Invalidates the cached data and rebuild it. */
void VehicleCargoList::InvalidateCache()
{
	this->feeder_share = 0;
	this->Parent::InvalidateCache();
}

/**
 * Moves some cargo from one designation to another. You can only move
 * between adjacent designations. E.g. you can keep cargo that was previously
 * reserved (MoveToAction::Load), but you can't reserve cargo that's marked as to be
 * delivered. Furthermore, as this method doesn't change the actual packets,
 * you cannot move cargo from or to MoveToAction::Transfer. You need a specialized
 * template method for that.
 * @tparam from Previous designation of cargo.
 * @tparam to New designation of cargo.
 * @param max_move Maximum amount of cargo to reassign.
 * @return Amount of cargo actually reassigned.
 */
template <VehicleCargoList::MoveToAction Tfrom, VehicleCargoList::MoveToAction Tto>
uint VehicleCargoList::Reassign(uint max_move)
{
	static_assert(Tfrom != MoveToAction::Transfer && Tto != MoveToAction::Transfer);
	static_assert(to_underlying(Tfrom) - to_underlying(Tto) == 1 || to_underlying(Tto) - to_underlying(Tfrom) == 1);
	max_move = std::min(this->action_counts[Tfrom], max_move);
	this->action_counts[Tfrom] -= max_move;
	this->action_counts[Tto] += max_move;
	return max_move;
}

/**
 * Reassign cargo from MoveToAction::Deliver to MoveToAction::Transfer and take care of the next
 * station the cargo wants to visit.
 * @param max_move Maximum amount of cargo to reassign.
 * @return Amount of cargo actually reassigned.
 */
template <>
uint VehicleCargoList::Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Transfer>(uint max_move)
{
	max_move = std::min(this->action_counts[MoveToAction::Deliver], max_move);

	uint sum = 0;
	for (Iterator it(this->packets.begin()); sum < this->action_counts[MoveToAction::Transfer] + max_move;) {
		CargoPacket *cp = *it++;
		sum += cp->Count();
		if (sum <= this->action_counts[MoveToAction::Transfer]) continue;
		if (sum > this->action_counts[MoveToAction::Transfer] + max_move) {
			CargoPacket *cp_split = cp->Split(sum - this->action_counts[MoveToAction::Transfer] + max_move);
			sum -= cp_split->Count();
			it = this->packets.insert(it, cp_split);
			/* it points to the inserted value, which is just before the previous value of it.
			 * Increment it so that it points to the same element as it did before the insert.
			 */
			++it;
		}
		cp->next_hop = StationID::Invalid();
	}

	this->action_counts[MoveToAction::Deliver] -= max_move;
	this->action_counts[MoveToAction::Transfer] += max_move;
	return max_move;
}

/**
 * Returns to the station the last @p max_move units kept aboard, as cargo it loaded there and now gives back.
 * @param max_move Units to return at most.
 * @param dest The station's cargo list.
 * @param ge The station's goods entry of @p cargo.
 * @param cargo The cargo of this list.
 * @param station The station the vehicle stands at.
 * @param current_tile Tile the cargo leaves the vehicle on.
 * @param front The front of the vehicle that gives it back.
 * @return Units returned.
 */
uint VehicleCargoList::ReturnKept(uint max_move, StationCargoList *dest, const GoodsEntry *ge, CargoType cargo, StationID station, TileIndex current_tile, const Vehicle *front)
{
	max_move = std::min(this->action_counts[MoveToAction::Keep], max_move);
	if (max_move == 0) return 0;
	this->Reassign<MoveToAction::Keep, MoveToAction::Load>(max_move);
	dest->Rereserve(max_move);
	return this->Return(max_move, dest, ge, cargo, station, current_tile, front);
}

/**
 * Returns reserved cargo to the station and removes it from the cache.
 * @param max_move Maximum amount of cargo to move.
 * @param dest Station the cargo is returned to.
 * @param ge Goods entry of the station, for the routes.
 * @param cargo Type of the cargo.
 * @param station Station the cargo is returned to.
 * @param current_tile Current tile the cargo handling is happening on.
 * @param front The front of the vehicle that gives it back.
 * @return Amount of cargo actually returned.
 */
uint VehicleCargoList::Return(uint max_move, StationCargoList *dest, const GoodsEntry *ge, CargoType cargo, StationID station, TileIndex current_tile, const Vehicle *front)
{
	max_move = std::min(this->action_counts[MoveToAction::Load], max_move);
	this->PopCargo(CargoReturn(this, dest, max_move, ge, cargo, station, current_tile, front));
	return max_move;
}

/**
 * Shifts cargo between two vehicles.
 * @param dest Other vehicle's cargo list.
 * @param max_move Maximum amount of cargo to be moved.
 * @return Amount of cargo actually moved.
 */
uint VehicleCargoList::Shift(uint max_move, VehicleCargoList *dest)
{
	max_move = std::min(this->count, max_move);
	this->PopCargo(CargoShift(this, dest, max_move));
	return max_move;
}

/**
 * Unloads cargo at the given station. Deliver or transfer, depending on the
 * ranges defined by designation_counts.
 * @param dest StationCargoList to add transferred cargo to.
 * @param arrivals Where the station counts the transferred cargo that reaches it.
 * @param max_move Maximum amount of cargo to move.
 * @param cargo The cargo type of the cargo.
 * @param payment Payment object to register payments in.
 * @param current_tile Current tile the cargo handling is happening on.
 * @param station Station the cargo is unloaded at.
 * @return Amount of cargo actually unloaded.
 */
uint VehicleCargoList::Unload(uint max_move, StationCargoList *dest, StationArrivals *arrivals, CargoType cargo, CargoPayment *payment, TileIndex current_tile, StationID station)
{
	uint moved = 0;
	if (this->action_counts[MoveToAction::Transfer] > 0) {
		uint move = std::min(this->action_counts[MoveToAction::Transfer], max_move);
		this->ShiftCargo(CargoTransfer(this, dest, move, current_tile, arrivals, station, payment != nullptr ? payment->front : nullptr));
		moved += move;
	}
	if (this->action_counts[MoveToAction::Transfer] == 0 && this->action_counts[MoveToAction::Deliver] > 0 && moved < max_move) {
		uint move = std::min(this->action_counts[MoveToAction::Deliver], max_move - moved);
		const uint staged = this->action_counts[MoveToAction::Deliver];
		this->ShiftCargo(CargoDelivery(this, move, cargo, payment, current_tile));
		/* Delivery stops early where the takers' room runs out. */
		moved += staged - this->action_counts[MoveToAction::Deliver];
	}
	return moved;
}

/**
 * Truncates the cargo in this list to the given amount. It leaves the
 * first cargo entities and removes max_move from the back of the list.
 * @param max_move Maximum amount of entities to be removed from the list.
 * @return Amount of entities actually moved.
 */
uint VehicleCargoList::Truncate(uint max_move)
{
	max_move = std::min(this->count, max_move);
	if (max_move > this->ActionCount(MoveToAction::Keep)) this->KeepAll();
	this->PopCargo(CargoRemoval<VehicleCargoList>(this, max_move));
	return max_move;
}

/**
 * Routes packets with station "avoid" as next hop to a different place.
 * @param max_move Maximum amount of cargo to move.
 * @param dest List to prepend the cargo to.
 * @param avoid Station to exclude from routing and current next hop of packets to reroute.
 * @param ge GoodsEntry to get the routing info from.
 * @param cargo Type of the cargo.
 * @param station Station the cargo is at.
 * @return The number of elements that got rerouted.
 */
uint VehicleCargoList::Reroute(uint max_move, VehicleCargoList *dest, StationID avoid, const GoodsEntry *ge, CargoType cargo, StationID station)
{
	max_move = std::min(this->action_counts[MoveToAction::Transfer], max_move);
	this->ShiftCargoWithFrontInsert(VehicleCargoReroute(this, dest, max_move, avoid, ge, cargo, station), [](CargoPacket *cp) { return true; });
	return max_move;
}

/*
 *
 * Station cargo list implementation.
 *
 */

/**
 * Appends the given cargo packet to the range of packets with the same next station
 * @warning After appending this packet may not exist anymore!
 * @note Do not use the cargo packet anymore after it has been appended to this CargoList!
 * @param next the next hop
 * @param cp the cargo packet to add
 * @pre cp != nullptr
 */
void StationCargoList::Append(CargoPacket *cp, StationID next)
{
	dbg_assert(cp != nullptr);
	this->AddToCache(cp);

	StationCargoPacketMap::List &list = this->packets[next];
	for (StationCargoPacketMap::List::reverse_iterator it(list.rbegin());
			it != list.rend(); it++) {
		if (StationCargoList::TryMerge(*it, cp)) return;
	}

	/* The packet could not be merged with another one */
	list.push_back(cp);
}

/**
 * Shifts cargo from the front of the packet list for a specific station and
 * applies some action to it.
 * @tparam Taction Action class or function to be used. It should define
 *                 "bool operator()(CargoPacket *)". If true is returned the
 *                 cargo packet will be removed from the list. Otherwise it
 *                 will be kept and the loop will be aborted.
 * @param action Action instance to be applied.
 * @param next Next hop the cargo wants to visit.
 * @return True if all packets with the given next hop have been removed,
 *         False otherwise.
 */
template <class Taction>
bool StationCargoList::ShiftCargo(Taction &action, StationID next)
{
	for (Iterator it = this->packets.lower_bound(next); it != this->packets.end() && it.GetKey() == next;) {
		if (action.MaxMove() == 0) return false;
		CargoPacket *cp = *it;
		/* Directed cargo without a next hop is waiting for a route, not for any vehicle. */
		if (next == StationID::Invalid() && cp->HasDestination()) {
			++it;
			continue;
		}
		if (action(cp)) {
			it = this->packets.erase(it);
		} else {
			return false;
		}
	}
	return true;
}

/**
 * Shifts cargo from the front of the packet list for a specific station and
 * and optional also from the list for "any station", then applies some action
 * to it.
 * @tparam Taction Action class or function to be used. It should define
 *                 "bool operator()(CargoPacket *)". If true is returned the
 *                 cargo packet will be removed from the list. Otherwise it
 *                 will be kept and the loop will be aborted.
 * @param action Action instance to be applied.
 * @param next Next hop the cargo wants to visit.
 * @param include_invalid If cargo from the StationID::Invalid() list should be
 *                        used if necessary.
 * @return Amount of cargo actually moved.
 */
template <class Taction>
uint StationCargoList::ShiftCargo(Taction action, std::span<const StationID> next, bool include_invalid)
{
	uint max_move = action.MaxMove();
	for (StationID st : next) {
		this->ShiftCargo(action, st);
		if (action.MaxMove() == 0) break;
	}
	if (include_invalid && action.MaxMove() > 0) {
		this->ShiftCargo(action, StationID::Invalid());
	}
	return max_move - action.MaxMove();
}

uint StationCargoList::AvailableViaCount(StationID next) const
{
	uint count = 0;
	for (ConstIterator it = this->packets.lower_bound(next); it != this->packets.end() && it.GetKey() == next; ++it) {
		count += (*it)->count;
	}
	return count;
}

/**
 * Truncates where each destination loses roughly the same percentage of its
 * cargo. This is done by randomizing the selection of packets to be removed.
 * Optionally count the cargo by origin station.
 * @param max_move Maximum amount of cargo to remove.
 * @param cargo_per_source Container for counting the cargo by origin.
 * @return Amount of cargo actually moved.
 */
uint StationCargoList::Truncate(uint max_move, StationCargoAmountMap *cargo_per_source)
{
	max_move = std::min(max_move, this->count);
	uint prev_count = this->count;
	uint moved = 0;
	uint loop = 0;
	bool do_count = cargo_per_source != nullptr;
	while (max_move > moved) {
		for (Iterator it(this->packets.begin()); it != this->packets.end();) {
			CargoPacket *cp = *it;
			if (prev_count > max_move && RandomRange(prev_count) < prev_count - max_move) {
				if (do_count && loop == 0) {
					(*cargo_per_source)[cp->first_station] += cp->count;
				}
				++it;
				continue;
			}
			uint diff = max_move - moved;
			if (cp->count > diff) {
				if (diff > 0) {
					this->RemoveFromCache(cp, diff);
					if (cp->peep_trip.IsValid()) OnPeepCargoLost(cp->peep_trip, diff);
					cp->Reduce(diff);
					moved += diff;
				}
				if (loop > 0) {
					if (do_count) (*cargo_per_source)[cp->first_station] -= diff;
					return moved;
				} else {
					if (do_count) (*cargo_per_source)[cp->first_station] += cp->count;
					++it;
				}
			} else {
				it = this->packets.erase(it);
				if (do_count && loop > 0) {
					(*cargo_per_source)[cp->first_station] -= cp->count;
				}
				moved += cp->count;
				this->RemoveFromCache(cp, cp->count);
				if (cp->peep_trip.IsValid()) OnPeepCargoLost(cp->peep_trip, cp->count);
				delete cp;
			}
		}
		loop++;
	}
	return moved;
}

/**
 * Reserves cargo for loading onto the vehicle.
 * @param max_move Maximum amount of cargo to reserve.
 * @param dest VehicleCargoList to reserve for.
 * @param next_station Next station(s) the loading vehicle will visit.
 * @param current_tile Current tile the cargo handling is happening on.
 * @return Amount of cargo actually reserved.
 */
uint StationCargoList::Reserve(uint max_move, VehicleCargoList *dest, CargoType cargo, std::span<const StationID> next_station, TileIndex current_tile)
{
	return this->ShiftCargo(CargoReservation(this, dest, max_move, cargo, current_tile), next_station, true);
}

/**
 * Loads cargo onto a vehicle. If the vehicle has reserved cargo load that.
 * Otherwise load cargo from the station.
 * @param max_move Amount of cargo to load.
 * @param dest Vehicle cargo list where the cargo resides.
 * @param next_station Next station(s) the loading vehicle will visit.
 * @param current_tile Current tile the cargo handling is happening on.
 * @return Amount of cargo actually loaded.
 * @note Vehicles may or may not reserve, depending on their orders. The two
 *       modes of loading are exclusive, though. If cargo is reserved we don't
 *       need to load unreserved cargo.
 */
uint StationCargoList::Load(uint max_move, VehicleCargoList *dest, CargoType cargo, std::span<const StationID> next_station, TileIndex current_tile)
{
	uint move = std::min(dest->ActionCount(VehicleCargoList::MoveToAction::Load), max_move);
	if (move > 0) {
		this->reserved_count -= move;
		dest->Reassign<VehicleCargoList::MoveToAction::Load, VehicleCargoList::MoveToAction::Keep>(move);
		return move;
	} else {
		return this->ShiftCargo(CargoLoad{this, dest, max_move, cargo, current_tile}, next_station, true);
	}
}

/**
 * Routes packets with station "avoid" as next hop to a different place.
 * @param max_move Maximum amount of cargo to move.
 * @param dest List to append the cargo to.
 * @param avoid Station to exclude from routing and current next hop of packets to reroute.
 * @param ge GoodsEntry to get the routing info from.
 * @param cargo Type of the cargo.
 * @param station Station the cargo is at.
 * @return The number of elements that got rerouted.
 */
uint StationCargoList::Reroute(uint max_move, StationCargoList *dest, StationID avoid, const GoodsEntry *ge, CargoType cargo, StationID station)
{
	return this->ShiftCargo(StationCargoReroute(this, dest, max_move, avoid, ge, cargo, station), {&avoid, 1}, false);
}

/** Whether @p cp is freight that still wants to get somewhere. */
static bool IsBoundFreight(const CargoPacket *cp)
{
	return cp->HasDestination() && !cp->GetPeepTrip().IsValid();
}

/**
 * Give cargo waiting without a next hop a route from the station's new plan.
 * Cargo that already wants somewhere replans towards it first. The rest, and
 * cargo whose destination the new plan cannot reach, picks a route like new
 * cargo. Cargo the plan cannot route at all stays where it is.
 * @param ge GoodsEntry to get the routes from.
 * @param cargo Type of the cargo.
 * @param station Station this list belongs to.
 */
void StationCargoList::RouteUnrouted(const GoodsEntry *ge, CargoType cargo, StationID station)
{
	/* Freight a vehicle was to take along and left behind follows no route either. */
	std::vector<CargoPacket *> left;
	for (Iterator it = this->packets.begin(); it != this->packets.end();) {
		CargoPacket *cp = *it;
		if (it.GetKey() == StationID::Invalid() || !IsBoundFreight(cp) || cp->GetRouteStation() != StationID::Invalid()) {
			++it;
			continue;
		}
		it = this->packets.erase(it);
		left.push_back(cp);
	}
	for (CargoPacket *cp : left) this->packets.Insert(StationID::Invalid(), cp);

	RouteFinder finder(ge, cargo, station);
	std::vector<std::pair<StationID, CargoPacket *>> routed;
	for (Iterator it = this->packets.lower_bound(StationID::Invalid()); it != this->packets.end() && it.GetKey() == StationID::Invalid();) {
		CargoPacket *cp = *it;
		const bool wants_elsewhere = cp->HasDestination() && cp->destination != station;
		StationID next = wants_elsewhere ? RouteNextHop(cp, cargo, station) : StationID::Invalid();
		if (next == StationID::Invalid() && wants_elsewhere) next = finder.Replan(cp, {});
		/* Peeps choose where they go, so they never take a drawn destination. */
		if (next == StationID::Invalid() && !cp->peep_trip.IsValid()) next = finder.Pick(cp, true);
		if (next == StationID::Invalid()) {
			/* Cargo never gets delivered at the station it waits at, so freight bound here waits for any vehicle instead. */
			if (cp->destination == station && !cp->peep_trip.IsValid()) cp->ClearRouting();
			++it;
			continue;
		}
		it = this->packets.erase(it);
		routed.emplace_back(next, cp);
	}
	for (const auto &[next, cp] : routed) this->packets.Insert(next, cp);
}

/** Whether freight with a destination waits here without a route. */
bool StationCargoList::HasUnroutedFreight() const
{
	const auto unrouted = this->packets.find(StationID::Invalid());
	return unrouted != this->packets.end() && std::ranges::any_of(unrouted->second, IsBoundFreight);
}

/**
 * Let freight waiting without a route board for the next stop of a vehicle that goes to its destination itself.
 * @param calls Stations the vehicle brings the freight to.
 * @param next Where it stops next.
 * @param room How much it has room for. What it cannot take stays free for others.
 */
void StationCargoList::SendUnroutedFreight(std::span<const StationID> calls, StationID next, uint room)
{
	std::vector<CargoPacket *> sent;
	for (Iterator it = this->packets.lower_bound(StationID::Invalid()); room > 0 && it != this->packets.end() && it.GetKey() == StationID::Invalid();) {
		CargoPacket *cp = *it;
		if (!IsBoundFreight(cp) || std::ranges::find(calls, cp->destination) == calls.end()) {
			++it;
			continue;
		}
		it = this->packets.erase(it);
		cp->ClearRoute();
		room -= std::min<uint>(room, cp->Count());
		sent.push_back(cp);
	}
	for (CargoPacket *cp : sent) this->packets.Insert(next, cp);
}

/**
 * Take peeps out of packets waiting without a route. Peeps never wait for the
 * next plan. The peep code finds them another way or strands them.
 * @return Each trip taken out with its number of peeps.
 */
std::vector<std::pair<PeepTrip, uint>> StationCargoList::TakeStrayPeeps()
{
	std::vector<std::pair<PeepTrip, uint>> taken;
	for (Iterator it = this->packets.lower_bound(StationID::Invalid()); it != this->packets.end() && it.GetKey() == StationID::Invalid();) {
		CargoPacket *cp = *it;
		if (!cp->peep_trip.IsValid()) {
			++it;
			continue;
		}
		taken.emplace_back(cp->peep_trip, cp->count);
		it = this->packets.erase(it);
		this->RemoveFromCache(cp, cp->count);
		delete cp;
	}
	return taken;
}

/*
 * We have to instantiate everything we want to be usable.
 */
template class CargoList<VehicleCargoList, CargoPacketList>;
template class CargoList<StationCargoList, StationCargoPacketMap>;

/**
 * Moves some cargo from one designation to another.
 * @return Amount of cargo actually reassigned.
 */
template uint VehicleCargoList::Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Keep>(uint);
