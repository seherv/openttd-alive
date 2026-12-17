/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_companyship.h Free company ships the game sails by itself: crew boats, pilot boats and tugs (docs/peeps-vans.md Crew boats). */

#ifndef PEEPS_PEEP_COMPANYSHIP_H
#define PEEPS_PEEP_COMPANYSHIP_H

#include "../company_type.h"
#include "../direction_type.h"
#include "../engine_type.h"
#include "../tile_type.h"

#include <cstddef>
#include <cstdint>
#include <string>

struct Ship;

/** What a free company ship does this tick. */
enum class PeepCompanyShipAction : uint8_t {
	Sail, ///< Sails on as any ship.
	Halt, ///< Skips the ship's own movement this tick.
	Gone, ///< Was deleted.
};

EngineID PeepShipSetEngine(uint16_t local_id, uint min_seats);
EngineID PeepWorkboatEngine();
Ship *CreatePeepFreeShip(EngineID engine, TileIndex tile, Owner owner, DiagDirection heading, bool in_depot);
Ship *SpawnPeepCompanyShip(EngineID engine, CompanyID owner, TileIndex depot, std::string &error);
size_t PeepShipSeats(const Ship *v);

#endif /* PEEPS_PEEP_COMPANYSHIP_H */
