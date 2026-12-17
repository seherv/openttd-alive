/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargoaction.h Actions to be applied to cargo packets. */

#ifndef CARGOACTION_H
#define CARGOACTION_H

#include "cargopacket.h"
#include "station_base.h"
#include <vector>

/**
 * Abstract action of removing cargo from a vehicle or a station.
 * @tparam Tsource CargoList subclass to remove cargo from.
 */
template <class Tsource>
class CargoRemoval {
protected:
	Tsource *source; ///< Source of the cargo.
	uint max_move;   ///< Maximum amount of cargo to be removed with this action.
	uint Preprocess(CargoPacket *cp);
	bool Postprocess(CargoPacket *cp, uint remove);
public:
	/**
	 * Create the removal.
	 * @param source The source of the cargo.
	 * @param max_move The maximum amount of cargo to be removed.
	 */
	CargoRemoval(Tsource *source, uint max_move) : source(source), max_move(max_move) {}

	/**
	 * Returns how much more cargo can be removed with this action.
	 * @return Amount of cargo this action can still remove.
	 */
	uint MaxMove() { return this->max_move; }

	bool operator()(CargoPacket *cp);
};

/** Action of final delivery of cargo. */
class CargoDelivery : public CargoRemoval<VehicleCargoList> {
protected:
	TileIndex current_tile; ///< Current tile cargo delivery is happening.
	CargoPayment *payment; ///< Payment object where payments will be registered.
	CargoType cargo; ///< The cargo type of the cargo.
public:
	/**
	 * Create the delivery.
	 * @param source The source of the cargo.
	 * @param max_move The maximum amount of cargo to be moved.
	 * @param cargo The type of cargo.
	 * @param payment The payment for the delivery.
	 * @param current_tile The tile the data is being delivered from.
	 */
	CargoDelivery(VehicleCargoList *source, uint max_move, CargoType cargo, CargoPayment *payment, TileIndex current_tile) :
			CargoRemoval<VehicleCargoList>(source, max_move), current_tile(current_tile), payment(payment), cargo(cargo) {}
	bool operator()(CargoPacket *cp);
};

/**
 * Abstract action for moving cargo from one list to another.
 * @tparam Tsource CargoList subclass to remove cargo from.
 * @tparam Tdest CargoList subclass to add cargo to.
 */
template <class Tsource, class Tdest>
class CargoMovement {
protected:
	Tsource *source;    ///< Source of the cargo.
	Tdest *destination; ///< Destination for the cargo.
	uint max_move;      ///< Maximum amount of cargo to be moved with this action.
	CargoPacket *Preprocess(CargoPacket *cp);
public:
	/**
	 * Create the movement.
	 * @param source The source of the cargo.
	 * @param destination The destination of the cargo.
	 * @param max_move The maximum amount of cargo to be moved.
	 */
	CargoMovement(Tsource *source, Tdest *destination, uint max_move) : source(source), destination(destination), max_move(max_move) {}

	/**
	 * Returns how much more cargo can be moved with this action.
	 * @return Amount of cargo this action can still move.
	 */
	uint MaxMove() { return this->max_move; }
};

/** Action of transferring cargo from a vehicle to a station. */
class CargoTransfer : public CargoMovement<VehicleCargoList, StationCargoList> {
protected:
	TileIndex current_tile; ///< Current tile cargo unloading is happening.
	StationArrivals *arrivals; ///< Where the station counts what reaches it.
	StationID station; ///< Station the cargo is set down at, which a ship's docking tile does not tell.
	const Vehicle *front; ///< Front of the vehicle that sets it down, or nullptr when no payment names it.
public:
	CargoTransfer(VehicleCargoList *source, StationCargoList *destination, uint max_move, TileIndex current_tile, StationArrivals *arrivals, StationID station, const Vehicle *front) :
			CargoMovement<VehicleCargoList, StationCargoList>(source, destination, max_move), current_tile(current_tile), arrivals(arrivals), station(station), front(front) {}
	bool operator()(CargoPacket *cp);
};

/** Action of loading cargo from a station onto a vehicle. */
class CargoLoad : public CargoMovement<StationCargoList, VehicleCargoList> {
protected:
	TileIndex current_tile; ///< Current tile cargo loading is happening.
	CargoType cargo;
	void NotePickup(const CargoPacket *cp) const;
public:
	CargoLoad(StationCargoList *source, VehicleCargoList *destination, uint max_move, CargoType cargo, TileIndex current_tile) :
			CargoMovement<StationCargoList, VehicleCargoList>(source, destination, max_move), current_tile(current_tile), cargo(cargo) {}
	bool operator()(CargoPacket *cp);
};

/** Action of reserving cargo from a station to be loaded onto a vehicle. */
class CargoReservation : public CargoLoad {
public:
	CargoReservation(StationCargoList *source, VehicleCargoList *destination, uint max_move, CargoType cargo, TileIndex current_tile) :
			CargoLoad(source, destination, max_move, cargo, current_tile) {}
	bool operator()(CargoPacket *cp);
};

/** Action of returning previously reserved cargo from the vehicle to the station. */
class CargoReturn : public CargoMovement<VehicleCargoList, StationCargoList> {
protected:
	TileIndex current_tile; ///< Current tile cargo unloading is happening.
	RouteFinder finder; ///< Gives returned cargo its next hop at the station.
	CargoType cargo; ///< Type of the cargo.
	StationID station; ///< Station the cargo returns to.
	const Vehicle *front; ///< The front of the vehicle that gives it back.
public:
	CargoReturn(VehicleCargoList *source, StationCargoList *destination, uint max_move, const GoodsEntry *ge, CargoType cargo, StationID station, TileIndex current_tile, const Vehicle *front) :
			CargoMovement<VehicleCargoList, StationCargoList>(source, destination, max_move), current_tile(current_tile), finder(ge, cargo, station), cargo(cargo), station(station), front(front) {}
	bool operator()(CargoPacket *cp);
};

/** Action of shifting cargo from one vehicle to another. */
class CargoShift : public CargoMovement<VehicleCargoList, VehicleCargoList> {
public:
	CargoShift(VehicleCargoList *source, VehicleCargoList *destination, uint max_move) :
			CargoMovement<VehicleCargoList, VehicleCargoList>(source, destination, max_move) {}
	bool operator()(CargoPacket *cp);
};

/** Action of rerouting cargo between different cargo lists and/or next hops. */
template <class Tlist>
class CargoReroute : public CargoMovement<Tlist, Tlist> {
protected:
	StationID avoid; ///< Station to avoid during rerouting.
	StationID station; ///< Station the cargo is at.
	RouteFinder finder; ///< Finds the new routes.
public:
	/**
	 * Create the movement.
	 * @param source The source of the cargo.
	 * @param dest The destination of the cargo.
	 * @param max_move The maximum amount of cargo to be moved.
	 * @param avoid Station to avoid.
	 * @param ge The goods to reroute.
	 * @param cargo Type of the goods.
	 * @param station Station the cargo is at.
	 */
	CargoReroute(Tlist *source, Tlist *dest, uint max_move, StationID avoid, const GoodsEntry *ge, CargoType cargo, StationID station) :
			CargoMovement<Tlist, Tlist>(source, dest, max_move), avoid(avoid), station(station), finder(ge, cargo, station) {}

	StationID ChooseHop(CargoPacket *cp);
};

/** Action of rerouting cargo in a station. */
class StationCargoReroute : public CargoReroute<StationCargoList> {
public:
	StationCargoReroute(StationCargoList *source, StationCargoList *dest, uint max_move, StationID avoid, const GoodsEntry *ge, CargoType cargo, StationID station) :
				CargoReroute<StationCargoList>(source, dest, max_move, avoid, ge, cargo, station) {}
	bool operator()(CargoPacket *cp);
};

/** Action of rerouting cargo staged for transfer in a vehicle. */
class VehicleCargoReroute : public CargoReroute<VehicleCargoList> {
public:
	VehicleCargoReroute(VehicleCargoList *source, VehicleCargoList *dest, uint max_move, StationID avoid, const GoodsEntry *ge, CargoType cargo, StationID station) :
			CargoReroute<VehicleCargoList>(source, dest, max_move, avoid, ge, cargo, station)
	{
		assert(this->max_move <= source->ActionCount(VehicleCargoList::MoveToAction::Transfer));
	}
	bool operator()(CargoPacket *cp, std::vector<CargoPacket *> &front_insert);
};

#endif /* CARGOACTION_H */
