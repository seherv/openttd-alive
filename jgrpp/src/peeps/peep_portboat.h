/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_portboat.h Pilot boats and tugs: free company ships that bring a big ship from anchor to its berth (docs/design/ports.md Build plan step 4). */

#ifndef PEEPS_PEEP_PORTBOAT_H
#define PEEPS_PEEP_PORTBOAT_H

#include "peep_companyship.h"
#include "../company_type.h"
#include "../station_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"

#include <array>
#include <cstdint>

struct Ship;

/** The places of an escort's boats round the big ship, which are also their kinds: the pilot boat astern, a tug at the bow and one at the stern. */
enum class PeepPortBoatPlace : uint8_t {
	PilotAstern,
	TugBow,
	TugStern,
	End,
};

/** The legs of a pilot boat's or tug's run. */
enum class PeepPortBoatLeg : uint8_t {
	Out,       ///< From its depot to the big ship at anchor.
	Alongside, ///< At its place by the big ship, moved with it, not by its own pathfinding.
	Home,      ///< Back into its depot, where it ends.
	Clear,     ///< Sliding out across its ship's centre line, still facing the ship's way, before it turns for home. After Home, so saved legs keep their numbers.
	End,
};

/** A pilot boat or tug out on its run, by its vehicle index. It exists only while it sails. */
struct PeepPortBoat {
	VehicleID ship = VehicleID::Invalid(); ///< The big ship it serves or slides clear of, invalid once it heads home.
	TileIndex depot = INVALID_TILE;        ///< North tile of the ship depot it came out of and goes back into.
	PeepPortBoatPlace place = PeepPortBoatPlace::PilotAstern;
	PeepPortBoatLeg leg = PeepPortBoatLeg::Out;
	bool gone = false;                     ///< Its run ended, so its next tick deletes it.
};

/** A big ship's call with pilot and tugs, by the ship's vehicle index, from its berth claim until it moors or loses the berth. */
struct PeepEscort {
	StationID station = StationID::Invalid();
	uint32_t pilot = UINT32_MAX;           ///< The station's worker who pilots it in, UINT32_MAX (PEEP_NONE) with nobody named.
	std::array<VehicleID, 3> boats{VehicleID::Invalid(), VehicleID::Invalid(), VehicleID::Invalid()}; ///< By #PeepPortBoatPlace.
	uint16_t wait = 0;                     ///< Ticks it held the ship at anchor for its boats.
	bool alone = false;                    ///< It comes in alone this call: no depot or staff, or boats that never came.
	bool ready = false;                    ///< The pilot is aboard and the tugs alongside, so it sails at tug pace.
};

/** What a big ship's status line shows of its escort. */
enum class PeepEscortState : uint8_t {
	None,         ///< No escort: a small ship, or one coming in alone.
	WaitingPilot, ///< Held at anchor for the pilot and the tugs.
	UnderTow,     ///< Sailing in with the tugs alongside.
};

bool IsPeepPortBoat(VehicleID id);
bool PeepShipHeldForEscort(Ship *v);
bool PeepShipBrakesForEscort(const Ship *v, const struct Station *st);
void PeepCheckShipHull(const Ship *v);
uint PeepEscortPace(const Ship *v);
uint PeepShipTurnMask(const Ship *v);
PeepEscortState PeepEscortStateOf(const Ship *v);
void OnPeepEscortedShipMoored(Ship *v);
PeepCompanyShipAction StepPeepPortBoat(Ship *v);
void OnPeepPortBoatEnteredDepot(Ship *v);
void OnPeepPortBoatNoPath(Ship *v);
void OnPeepPortBoatDeleted(VehicleID id);
void ForgetPeepEscort(VehicleID ship);
void ForgetPortBoatPilot(uint32_t index);
void DeleteCompanyPortBoats(CompanyID company);
uint64_t PeepPortBoatsDigest();
void AfterLoadPeepPortBoats();
uint PeepStationPortBoatPosts(const struct Station *st);

#endif /* PEEPS_PEEP_PORTBOAT_H */
