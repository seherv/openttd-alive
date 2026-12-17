/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_companyship.cpp Free company ships the game sails by itself: crew boats, pilot boats and tugs (docs/peeps-vans.md Crew boats). */

#include "../stdafx.h"
#include "peep_companyship.h"
#include "peep_internal.h"
#include "../cargotype.h"
#include "../company_base.h"
#include "../depot_map.h"
#include "../engine_base.h"
#include "../engine_override.h"
#include "../newgrf.h"
#include "../ship.h"
#include "../vehicle_func.h"
#include "../water_map.h"

#include "../safeguards.h"

/** The ship set's grfid, whose never sold boats the game sails. */
static const GrfID SHIPSET_GRFID{"OAI\x06"};

/** The ship set's item @p local_id, if loaded with a cargo and at least @p min_seats whole seats, else invalid. */
EngineID PeepShipSetEngine(uint16_t local_id, uint min_seats)
{
	const EngineID id = _engine_mngr.GetID(VehicleType::Ship, local_id, SHIPSET_GRFID);
	if (id == EngineID::Invalid()) return EngineID::Invalid();
	const Engine *e = Engine::Get(id);
	if (e->GetGRF() == nullptr || !IsValidCargoType(e->GetDefaultCargoType())) return EngineID::Invalid();
	if (e->GetDisplayDefaultCapacity() < min_seats * CargoSpec::Get(e->GetDefaultCargoType())->UnitsPerBaseUnit()) return EngineID::Invalid();
	return id;
}

/**
 * Build a ship of @p engine owned by @p owner at @p tile heading @p heading, hidden in the depot there when @p in_depot, as #CmdBuildShip does but without
 * the command: no unit number, no cost, no group, no count. The caller gives it a destination and its peeps side state.
 */
Ship *CreatePeepFreeShip(EngineID engine, TileIndex tile, Owner owner, DiagDirection heading, bool in_depot)
{
	const Engine *e = Engine::Get(engine);
	const ShipVehicleInfo &svi = e->VehInfo<ShipVehicleInfo>();
	Ship *v = Ship::Create();
	v->vehicle_flags.Set(VehicleFlag::CompanyVan);
	v->owner = owner;
	v->tile = tile;
	v->x_pos = TileX(tile) * TILE_SIZE + TILE_SIZE / 2;
	v->y_pos = TileY(tile) * TILE_SIZE + TILE_SIZE / 2;
	v->z_pos = GetSlopePixelZ(v->x_pos, v->y_pos);
	v->direction = DiagDirToDir(heading);
	v->rotation = v->direction;
	v->UpdateDeltaXY();
	v->vehstatus = in_depot ? VehStates{VehState::Hidden, VehState::DefaultPalette} : VehStates{VehState::DefaultPalette};
	v->spritenum = svi.image_index;
	v->cargo_type = e->GetDefaultCargoType();
	v->cargo_cap = svi.capacity;
	v->refit_cap = 0;
	v->last_station_visited = StationID::Invalid();
	v->last_loading_station = StationID::Invalid();
	v->engine_type = engine;
	v->reliability = e->reliability;
	v->reliability_spd_dec = e->reliability_spd_dec;
	v->max_age = CalTime::DateDelta{INT32_MAX};
	v->state = in_depot ? TRACK_BIT_DEPOT : DiagDirToDiagTrackBits(heading);
	v->date_of_last_service = EconTime::CurDate();
	v->date_of_last_service_newgrf = CalTime::CurDate();
	v->build_year = CalTime::CurYear();
	v->sprite_seq.Set(SPR_IMG_QUERY);
	v->random_bits = _peep_world.random.Next();
	v->acceleration = svi.acceleration;
	v->UpdateCache();
	v->InvalidateNewGRFCacheOfChain();
	v->cargo_cap = e->DetermineCapacity(v);
	v->InvalidateNewGRFCacheOfChain();
	v->UpdatePosition();
	InvalidateVehicleTickCaches();
	return v;
}

/** Build a ship of @p engine for @p owner in its ship depot at @p depot, or nullptr with the reason in @p error. */
Ship *SpawnPeepCompanyShip(EngineID engine, CompanyID owner, TileIndex depot, std::string &error)
{
	if (engine == EngineID::Invalid()) {
		error = "the ship set's boat is not loaded";
		return nullptr;
	}
	if (!Company::IsValidID(owner) || !IsShipDepotTile(depot) || GetTileOwner(depot) != owner) {
		error = "no ship depot of the company";
		return nullptr;
	}
	if (!Ship::CanAllocateItem()) {
		error = "the vehicle pool is full";
		return nullptr;
	}
	return CreatePeepFreeShip(engine, depot, owner, GetShipDepotDirection(depot), true);
}

/** The crew @p v seats, its capacity in whole passengers. */
size_t PeepShipSeats(const Ship *v)
{
	return v->cargo_cap / CargoSpec::Get(v->cargo_type)->UnitsPerBaseUnit();
}
