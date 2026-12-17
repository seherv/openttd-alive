/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_car.h Private cars: road vehicles of no company that peeps drive on trips no good line serves (docs/design/private-cars.md). */

#ifndef PEEPS_PEEP_CAR_H
#define PEEPS_PEEP_CAR_H

#include "peep_van.h"
#include "../date_type.h"
#include "../tile_type.h"
#include "../town_type.h"
#include "../vehicle_type.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

struct RoadVehicle;

/** How far from home in a straight line an owner looks for a place to drive to. */
static constexpr uint PEEP_CAR_REACH_TILES = 100;

/** What a car that is out is doing. */
enum class PeepCarPhase : uint8_t {
	Waiting, ///< Its owner sits in it at the kerb until there is room to pull out.
	Driving, ///< A road vehicle on its way to its end kerb.
	Parked,  ///< Stands unseen at its kerb while its owner is at the place.
	Lost,    ///< Its vehicle went on the way, and the next car tick sends its owner home.
	Lift,    ///< Left behind while somebody drives its owner home, which no road or line does.
	End,
};

/** A car that is out, by its owner's peep index, from the choice to drive until its owner is home. */
struct PeepCar {
	PeepCarPhase phase = PeepCarPhase::Waiting;
	TileIndex kerb = INVALID_TILE;             ///< Where it pulls out, pulled out, stands or was lost.
	TileIndex to = INVALID_TILE;               ///< The kerb it drives to, invalid once parked or lost.
	TileIndex place = INVALID_TILE;            ///< The place its drive was planned for. Its owner's target differs once that moved.
	std::array<TownID, 2> towns = {TownID::Invalid(), TownID::Invalid()}; ///< The towns of both kerbs, whose streets it fills.
	VehicleID vehicle = VehicleID::Invalid();  ///< Its road vehicle while it drives.
	uint16_t drive = 0;                        ///< Ticks of its drive, as planned.
	ScaledTickCounter ready = 0;               ///< When a waiting car next tries to pull out, or a lost one's owner is sent home.
	ScaledTickCounter since = 0;               ///< When its owner got in, then when it pulled out.
};

/** The nine paints no company can pick, in the order of the recolour sprites at SPR_CAR_PAINTS_BASE (tools/carpaints/car_paints.py). */
enum class CarPaint : uint8_t {
	Ice,
	Silver,
	Wine,
	Navy,
	Petrol,
	Tangerine,
	Lemon,
	Lilac,
	Salmon,
	End,
};

/** A way to drive: the kerbs at both ends and the ticks a drive between them is planned at. */
struct PeepCarWay {
	TileIndex kerb = INVALID_TILE;
	TileIndex to = INVALID_TILE;
	uint drive = 0;
};

CarPaint PeepCarPaint(const RoadVehicle *v);
bool OwnsPeepCar(uint32_t peep);
std::optional<PeepCarWay> FindCarWay(uint32_t peep, TileIndex from, TileIndex to, std::optional<uint64_t> ride_ticks);
std::optional<PeepCarWay> PeekCarWay(uint32_t peep, TileIndex from, TileIndex to, std::optional<uint64_t> ride_ticks);
const PeepCar *FindPeepCar(uint32_t peep);
std::optional<uint32_t> PeepCarOwner(VehicleID vehicle);
void SetOffByCar(uint32_t peep, TileIndex from, const PeepCarWay &way);
void StartPeepCarLift(uint32_t peep);
void ForgetPeepCar(uint32_t peep);
void StepPeepCars();

/* The hooks of peep_van.cpp hand a private car to these. */

PeepVanAction StepPeepCar(RoadVehicle *v);
std::optional<TileIndex> PeepCarHaltTile(const RoadVehicle *v);
void LosePeepCar(VehicleID id, TileIndex tile, std::string_view why);

void AfterLoadPeepCars();
uint64_t PeepCarsDigest();
void PrintPeepCars();
void PrintPeepCarOwners();
void PrintPeepCarWay(uint32_t peep);
uint PeepCarsOff();
void SetPeepCarTrace(bool on);
void SetPeepCarHold(bool on);
void RunPeepCarCase(std::string_view row);

#endif /* PEEPS_PEEP_CAR_H */
