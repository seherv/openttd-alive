/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file depot_look.h Base set depots cut narrower, with the fuel tank beside them (docs/ui/depot-window.md On the map). Drawing only, never saved. */

#ifndef DEPOT_LOOK_H
#define DEPOT_LOOK_H

#include "direction_type.h"
#include "gfx_type.h"

struct DrawTileSprites;
struct TileInfo;

/** A base set depot building the narrowed art replaces. */
enum class DepotLook : uint8_t {
	Road, ///< The road depot.
	Rail, ///< The rail depot of plain and electrified rail.
	Tram, ///< The tram depot without track.
};

void UpdateNarrowDepotLooks();
bool HasNarrowDepotArt(DepotLook look);
const DrawTileSprites &GetNarrowDepotLayout(DepotLook look, DiagDirection dir);
void DrawDepotFuelTank(const TileInfo *ti, DepotLook look, DiagDirection dir);
void DrawDepotFuelTankInGUI(int x, int y, DepotLook look, DiagDirection dir, PaletteID palette);
void DrawShipDepotFuelTank(const TileInfo *ti, Axis axis);

#endif /* DEPOT_LOOK_H */
