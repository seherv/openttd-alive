/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file ship_depth.h Ship drafts against water depth (DESIGN.md Water depth, docs/water-depth-code.md Ships).
 */

#ifndef SHIP_DEPTH_H
#define SHIP_DEPTH_H

#include "engine_type.h"
#include "tile_type.h"
#include "pathfinder/water_regions.h"

#include <optional>
#include <string>
#include <vector>

struct Ship;
struct Station;
struct Vehicle;

/** Water a ship's draft passes over, in decimetres. A ship's need rounds up to these steps. */
static constexpr uint8_t SHIP_DEPTH_STEP = 5;
/** The deepest need, below #WATER_DEPTH_MAX, so water at full depth takes every ship. */
static constexpr uint8_t SHIP_DEPTH_NEED_MAX = 250;

/** A ship engine's drafts in decimetres from its set's badges, both 0 for a ship that sails anywhere. */
struct ShipDraft {
	uint8_t loaded = 0;
	uint8_t empty = 0;
};

void BuildShipDrafts();
ShipDraft ShipEngineDraft(EngineID engine);
uint8_t ShipEngineDepthNeed(EngineID engine);
uint8_t ShipDepthNeed(const Ship *v);
uint8_t ShipTileDepth(TileIndex tile);

/** Whether a ship that needs @p need decimetres of water may enter @p tile. */
inline bool DepthPasses(TileIndex tile, uint8_t need)
{
	return need == 0 || ShipTileDepth(tile) >= need;
}

bool ShipMayEnterTile(const Ship *v, TileIndex tile);
std::string ShipDraftText(EngineID engine);
std::vector<WaterRegionPatchDesc> ShipStartPatches(const Ship *v, TileIndex tile);
std::vector<WaterRegionPatchDesc> ShipStartPatches(const Ship *v, TileIndex tile, uint8_t need);
bool ShipStranded(const Ship *v);
void UpdateShipLoadCap(Ship *v);
void MarkShipLoadCapStale(const Vehicle *v);
uint ShipLoadRoom(const Vehicle *hold);
uint64_t ShipLoadOverCap(const Vehicle *front, uint64_t extra);
/** Mass of @p units of @p u's cargo in 1/160 t. A ship's draft and load cap sum its holds in this unit. */
uint64_t ShipHoldMass(const Vehicle *u, uint units);
/** The fewest units of @p u's cargo that weigh at least @p mass, in 1/160 t. */
uint ShipHoldUnitsOver(const Vehicle *u, uint64_t mass);
std::string ShipLoadCapText(const Ship *v);
std::optional<uint8_t> StationBerthDraft(const Station *st);

#endif /* SHIP_DEPTH_H */
