/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file aircraft_modular.h How planes move at a modular airport: the mover, the holds on pieces and what the classic aircraft code lends it. */

#ifndef AIRCRAFT_MODULAR_H
#define AIRCRAFT_MODULAR_H

#include "aircraft.h"

#include <vector>

struct Station;

static constexpr uint16_t SPEED_LIMIT_TAXI = 50;             ///< Maximum speed of an aircraft while taxiing
static constexpr uint16_t SPEED_LIMIT_APPROACH = 230;        ///< Maximum speed of an aircraft on finals
static constexpr uint16_t SPEED_LIMIT_HOLD = 425;            ///< Maximum speed of an aircraft that flies the holding pattern
static constexpr uint16_t SPEED_LIMIT_NONE = UINT16_MAX;     ///< No environmental speed limit. Speed limit is type dependent

bool ModularAircraftMove(Aircraft *v, bool second_step);
void ReleaseModularAircraftHold(Aircraft *v);
void ModularAircraftCrashed(Aircraft *v);
void AfterLoadModularAircraftHolds();
bool IsAirportPieceInUse(TileIndex tile);
bool IsRunwayAxisHeld(TileIndex tile, Axis axis);
uint8_t ModularAirportLongestRunway(const Station *st, bool hangar);
void OnAirportWindTurned();
int RemoteStandLoadTicks(const Vehicle *front, int ticks);

/** What the airport toolbar marks at a modular airport, both lists in tile order. */
struct ModularAirportReach {
	std::vector<TileIndex> unreached; ///< Stands and hangars planes cannot get between and a runway.
	std::vector<TileIndex> one_way;   ///< Runway ends no taxiway reaches, so the runway works one way only.
};
ModularAirportReach GetModularAirportReach(const Station *st);
struct ModularRunway;
bool IsModularRunwayLandable(const Station *st, const ModularRunway &runway);

/** Holds a modular airport's pieces carry that no plane accounts for, and the other way round. */
struct ModularHoldCheck {
	uint held = 0;    ///< Pieces with the hold bit set.
	uint stale = 0;   ///< Held pieces no plane's path or runway block covers.
	uint missing = 0; ///< Pieces a plane's path or runway block covers that are not held.
	uint shared = 0;  ///< Pieces the paths or runway blocks of two planes or more cover.
};
ModularHoldCheck CheckModularAircraftHolds(const Station *st);

/** How a modular airport's runway is used right now, for tests. */
struct ModularRunwayStatus {
	DiagDirection wind_roll; ///< The way planes roll down it into the wind.
	bool landed_last;        ///< Whether the last plane given the runway landed on it.
	bool held;               ///< Whether a plane holds it.
	uint landers = 0;        ///< Planes in their holding loop that aim for it.
	uint departers = 0;      ///< Planes that wait beside it to take off.
	uint crossers = 0;       ///< Planes that wait to taxi across it.
};
ModularRunwayStatus GetModularRunwayStatus(const Station *st, const ModularRunway &runway);

/* Lent by aircraft_cmd.cpp. */
int UpdateAircraftSpeed(Aircraft *v, uint speed_limit = SPEED_LIMIT_NONE, bool hard_limit = true);
void PlayAircraftSound(const Vehicle *v);
void AircraftEntersTerminal(Aircraft *v);
void AircraftLandAirplane(Aircraft *v);
void MaybeCrashAirplane(Aircraft *v);
void CrashAirplane(Aircraft *v);
int GetAircraftHoldMaxAltitude(const Aircraft *v);

#endif /* AIRCRAFT_MODULAR_H */
