/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_look.h The code-drawn look of modular airports: paint, windsocks, night lights and the build view's marks. Client only, never saved. */

#ifndef AIRPORT_LOOK_H
#define AIRPORT_LOOK_H

#include "direction_type.h"
#include "tile_type.h"
#include "track_type.h"
#include "zoom_type.h"

#include <optional>
#include <vector>

struct DrawPixelInfo;
struct NightGlow;
struct NightLitRun;
struct Station;
struct TileInfo;
struct Vehicle;
struct ViewportDrawerDynamic;

void DrawModularAirportMarks(const TileInfo *ti);
bool IsTaxiwayTurn(TileIndex tile, DiagDirection a, DiagDirection b);
void DrawAirportBuildMarks(const TileInfo *ti);
void AddAirportBuildLabels(ViewportDrawerDynamic *vdd, const DrawPixelInfo *dpi);

bool AddAirportLightHeads(TileIndex tile, ZoomLevel zoom, std::vector<NightLitRun> &runs);
void AddAirportNightGlows(TileIndex tile, std::vector<NightGlow> &glows);

/** Viewport units a modular plane's tug or apron bus reaches past its sprite. */
static constexpr int AIRPORT_PROP_REACH = 24 * ZOOM_BASE;

int AirportPropMargin(const Vehicle *v);
void AddAirportProps(const Vehicle *v);

void UpdateAirportLook(const Station *st);
void ClearAirportLook();
void MarkWindsocksDirty();

/** What the airport toolbar's drag shows on the map. */
enum class AirportPreviewKind : uint8_t {
	None,
	Runway,   ///< Length ticks and approach strips.
	Terminal, ///< Gate numbers on the stand row.
};

void SetAirportBuildPreview(AirportPreviewKind kind, TileIndex start, TileIndex end, DiagDirection stand_side, Track track);
void SetAirportReachShown(bool shown);
bool IsAirportApproachStripTile(TileIndex tile);
std::optional<uint> GetAirportDragTiles(Track track, TileIndex start, TileIndex end);

#endif /* AIRPORT_LOOK_H */
