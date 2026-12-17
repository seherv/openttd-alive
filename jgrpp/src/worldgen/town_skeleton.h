/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_skeleton.h The main roads generation lays for its planned towns before they grow (DESIGN.md Town generation). */

#ifndef WORLDGEN_TOWN_SKELETON_H
#define WORLDGEN_TOWN_SKELETON_H

#include "towns.h"
#include "../direction_type.h"
#include "../road_type.h"
#include "../tile_type.h"
#include "../track_type.h"

#include <vector>

struct Town;

void LayTownSkeletons(const std::vector<Town *> &towns, const std::vector<PlannedTown> &plans);
bool IsOpenTownLand(TileIndex tile);
/** The edges road leaves @p tile by for a vehicle that came in heading @p in: on a pair only its carriageway's, as RoadExits elsewhere. */
RoadBits RoadExitsFrom(TileIndex tile, DiagDirection in);
/** The piece square to the run on the one piece of @p tile that turns a street leaving by free edge @p street into the run, the 90 degree stub, or INVALID_TRACK on the run's last piece. */
Track RunStubPiece(TileIndex tile, DiagDirection street);

#endif /* WORLDGEN_TOWN_SKELETON_H */
