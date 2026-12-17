/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargoaction.cpp Implementation of cargo actions. */

#include "stdafx.h"
#include "economy_base.h"
#include "cargoaction.h"
#include "station_base.h"
#include "station_func.h"
#include "industry.h"
#include "vehicle_base.h"
#include "peeps/peep.h"

#include "safeguards.h"

/**
 * Decides if a packet needs to be split.
 * @param cp Packet to be either split or moved in one piece.
 * @return Either new packet if splitting was necessary or the given one
 *         otherwise.
 */
template <class Tsource, class Tdest>
CargoPacket *CargoMovement<Tsource, Tdest>::Preprocess(CargoPacket *cp)
{
	if (this->max_move < cp->Count()) {
		cp = cp->Split(this->max_move);
		this->max_move = 0;
	} else {
		this->max_move -= cp->Count();
	}
	return cp;
}

/**
 * Determines the amount of cargo to be removed from a packet and removes that
 * from the metadata of the list.
 * @param cp Packet to be removed completely or partially.
 * @return Amount of cargo to be removed.
 */
template <class Tsource>
uint CargoRemoval<Tsource>::Preprocess(CargoPacket *cp)
{
	if (this->max_move >= cp->Count()) {
		this->max_move -= cp->Count();
		return cp->Count();
	} else {
		uint ret = this->max_move;
		this->max_move = 0;
		return ret;
	}
}

/**
 * Finalize cargo removal. Either delete the packet or reduce it.
 * @param cp Packet to be removed or reduced.
 * @param remove Amount of cargo to be removed.
 * @return True if the packet was deleted, False if it was reduced.
 */
template <class Tsource>
bool CargoRemoval<Tsource>::Postprocess(CargoPacket *cp, uint remove)
{
	if (remove == cp->Count()) {
		delete cp;
		return true;
	} else {
		cp->Reduce(remove);
		return false;
	}
}

/**
 * Removes some cargo from a StationCargoList.
 * @param cp Packet to be removed.
 * @return True if the packet was completely delivered, false if only part of
 *         it was.
 */
template <>
bool CargoRemoval<StationCargoList>::operator()(CargoPacket *cp)
{
	uint remove = this->Preprocess(cp);
	this->source->RemoveFromCache(cp, remove);
	if (cp->GetPeepTrip().IsValid()) OnPeepCargoLost(cp->GetPeepTrip(), remove);
	return this->Postprocess(cp, remove);
}

/**
 * Removes some cargo from a VehicleCargoList.
 * @param cp Packet to be removed.
 * @return True if the packet was completely delivered, false if only part of
 *         it was.
 */
template <>
bool CargoRemoval<VehicleCargoList>::operator()(CargoPacket *cp)
{
	uint remove = this->Preprocess(cp);
	this->source->RemoveFromMeta(cp, VehicleCargoList::MoveToAction::Keep, remove);
	if (cp->GetPeepTrip().IsValid()) OnPeepCargoLost(cp->GetPeepTrip(), remove);
	return this->Postprocess(cp, remove);
}

/**
 * Delivers some cargo. Freight its takers have no room for stays staged for delivery, and the delivery stops there.
 * @param cp Packet to be delivered.
 * @return True if the packet was completely delivered, false if only part of
 *         it was.
 */
bool CargoDelivery::operator()(CargoPacket *cp)
{
	uint remove = this->Preprocess(cp);
	const uint taken = this->payment->PayFinalDelivery(this->cargo, cp, remove, this->current_tile);
	if (taken < remove) this->max_move = 0;
	if (taken == 0) return false;
	this->source->RemoveFromMeta(cp, VehicleCargoList::MoveToAction::Deliver, taken);
	if (cp->GetPeepTrip().IsValid()) {
		OnPeepCouncilAlighted(cp, taken, this->payment->current_station, this->payment->front, false);
		OnPeepCargoDelivered(cp->GetPeepTrip(), taken, this->payment->current_station, this->payment->front->owner);
	}
	return this->Postprocess(cp, taken);
}

/** Count @p cp as its industry's transported output on its first pickup. A reservation later given back to the stop stays counted. */
void CargoLoad::NotePickup(const CargoPacket *cp) const
{
	if (cp->IsAwaitingFirstPickup()) {
		OnIndustryCargoPickedUp(cp->GetSource(), this->cargo, cp->Count());
		OnPeepCatchPickedUp(cp->GetSource(), this->cargo);
	}
	if (!cp->GetPeepTrip().IsValid()) return;
	const Source source = cp->GetSource();
	const TownID town = source.type == SourceType::Town ? source.ToTownID() : TownID::Invalid();
	OnPeepCargoPickedUp(this->current_tile, cp->GetPeepTrip(), town, cp->Count());
}

/**
 * Loads some cargo onto a vehicle.
 * @param cp Packet to be loaded.
 * @return True if the packet was completely loaded, false if part of it was.
 */
bool CargoLoad::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) return false;
	this->NotePickup(cp_new);
	cp_new->UpdateLoadingTile(this->current_tile);
	this->source->RemoveFromCache(cp_new, cp_new->Count());
	this->destination->Append(cp_new, VehicleCargoList::MoveToAction::Keep);
	return cp_new == cp;
}

/**
 * Reserves some cargo for loading.
 * @param cp Packet to be reserved.
 * @return True if the packet was completely reserved, false if part of it was.
 */
bool CargoReservation::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) return false;
	this->NotePickup(cp_new);
	cp_new->UpdateLoadingTile(this->current_tile);
	this->source->reserved_count += cp_new->Count();
	this->source->RemoveFromCache(cp_new, cp_new->Count());
	this->destination->Append(cp_new, VehicleCargoList::MoveToAction::Load);
	return cp_new == cp;
}

/**
 * Returns some reserved cargo.
 * @param cp Packet to be returned.
 * @return True if the packet was completely returned, false if part of it was.
 */
bool CargoReturn::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) cp_new = cp;
	assert(cp_new->Count() <= this->destination->reserved_count);
	cp_new->UpdateUnloadingTile(this->current_tile);
	this->source->RemoveFromMeta(cp_new, VehicleCargoList::MoveToAction::Load, cp_new->Count());
	this->destination->reserved_count -= cp_new->Count();
	if (cp_new->GetPeepTrip().IsValid()) OnPeepCargoReturned(this->station, cp_new->GetPeepTrip(), cp_new->Count(), this->front);
	StationID next = StationID::Invalid();
	if (cp_new->HasDestination()) {
		next = RouteNextHop(cp_new, this->cargo, this->station);
		if (next == StationID::Invalid()) next = this->finder.Replan(cp_new, {});
	}
	this->destination->Append(cp_new, next);
	return cp_new == cp;
}

/**
 * Transfers some cargo from a vehicle to a station.
 * @param cp Packet to be transferred.
 * @return True if the packet was completely reserved, false if part of it was.
 */
bool CargoTransfer::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) return false;
	cp_new->UpdateUnloadingTile(this->current_tile);
	this->source->RemoveFromMeta(cp_new, VehicleCargoList::MoveToAction::Transfer, cp_new->Count());
	/* No transfer credits here as they were already granted during Stage(). */
	const StationID next = cp_new->GetNextHop();
	const uint count = cp_new->Count();
	const bool has_destination = cp_new->HasDestination();
	if (cp_new->GetPeepTrip().IsValid()) {
		OnPeepCouncilAlighted(cp_new, count, this->station, this->front, true);
		OnPeepCargoWaiting(this->station, cp_new->GetPeepTrip(), count);
	}
	this->destination->Append(cp_new, next);
	this->arrivals->Add(next, count, has_destination);
	return cp_new == cp;
}

/**
 * Shifts some cargo from a vehicle to another one.
 * @param cp Packet to be shifted.
 * @return True if the packet was completely shifted, false if part of it was.
 */
bool CargoShift::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) cp_new = cp;
	this->source->RemoveFromMeta(cp_new, VehicleCargoList::MoveToAction::Keep, cp_new->Count());
	this->destination->Append(cp_new, VehicleCargoList::MoveToAction::Keep);
	return cp_new == cp;
}

/**
 * Pick a new next hop for a packet whose next hop is gone. Directed cargo
 * replans from the station it is at. Undirected cargo waits for any vehicle.
 * @param cp Packet to route.
 * @return The new next hop, or StationID::Invalid() if none is known.
 */
template <class Tlist>
StationID CargoReroute<Tlist>::ChooseHop(CargoPacket *cp)
{
	if (!cp->HasDestination()) {
		cp->ClearRoute();
		return StationID::Invalid();
	}
	return this->finder.Replan(cp, {&this->avoid, 1});
}

/**
 * Reroutes some cargo from one Station sublist to another.
 * @param cp Packet to be rerouted.
 * @return True if the packet was completely rerouted, false if part of it was.
 */
bool StationCargoReroute::operator()(CargoPacket *cp)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) cp_new = cp;
	StationID next = this->ChooseHop(cp_new);
	assert(next != this->avoid && next != this->station);
	if (this->source != this->destination) {
		this->source->RemoveFromCache(cp_new, cp_new->Count());
		this->destination->AddToCache(cp_new);
	}

	/* Legal, as insert doesn't invalidate iterators in the MultiMap, however
	 * this might insert the packet between range.first and range.second (which might be end())
	 * This is why we check for GetKey above to avoid infinite loops. */
	this->destination->packets.Insert(next, cp_new);
	return cp_new == cp;
}

/**
 * Reroutes some cargo in a VehicleCargoList.
 * @param cp Packet to be rerouted.
 * @param front_insert Front insert list.
 * @return True if the packet was completely rerouted, false if part of it was.
 */
bool VehicleCargoReroute::operator()(CargoPacket *cp, std::vector<CargoPacket *> &front_insert)
{
	CargoPacket *cp_new = this->Preprocess(cp);
	if (cp_new == nullptr) cp_new = cp;
	if (cp_new->GetNextHop() == this->avoid || cp_new->GetNextHop() == this->station) {
		cp_new->SetNextHop(this->ChooseHop(cp_new));
	}
	if (unlikely(this->source != this->destination)) {
		this->source->RemoveFromMeta(cp_new, VehicleCargoList::MoveToAction::Transfer, cp_new->Count());
		this->destination->AddToMeta(cp_new, VehicleCargoList::MoveToAction::Transfer);
	}

	if (likely(this->source == this->destination)) {
		front_insert.push_back(cp_new);
	} else {
		this->destination->packets.push_front(cp_new);
	}
	return cp_new == cp;
}

template uint CargoRemoval<VehicleCargoList>::Preprocess(CargoPacket *cp);
template uint CargoRemoval<StationCargoList>::Preprocess(CargoPacket *cp);
template bool CargoRemoval<VehicleCargoList>::Postprocess(CargoPacket *cp, uint remove);
template bool CargoRemoval<StationCargoList>::Postprocess(CargoPacket *cp, uint remove);
