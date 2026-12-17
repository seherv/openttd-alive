/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/gpl-2.0>.
 */

/** @file night_lights.h The night lights the viewports draw over the night grade: lit windows, lamps, platforms, depots, headlights and night shifts (DESIGN.md Day and night). */

#ifndef NIGHT_LIGHTS_H
#define NIGHT_LIGHTS_H

#include "gfx_type.h"
#include "tile_type.h"
#include "zoom_type.h"

#include <array>
#include <vector>

struct Vehicle;

/** What gives a pool of light on the ground, which sets its colour and shape. */
enum class NightGlowKind : uint8_t {
	Lamp,      ///< Under a street lamp, a passage's lamp, a junction's light post or a crossing's sign.
	Platform,  ///< Over a platform or a road stop.
	Door,      ///< Before a depot's door.
	Headlight, ///< Ahead of a moving road vehicle or train.
	Shift,     ///< Over an industry tile working a night shift.
	House,     ///< Before a house or store with its lights on, spilt from its windows.
	AirfieldWhite, ///< Under a runway edge or approach light.
	AirfieldGreen, ///< Under a threshold or taxiway centreline light.
	AirfieldRed,   ///< Under a runway end light.
	AirfieldBlue,  ///< Under a taxiway edge light.
	End,
};

/** A pool to light on the graded viewport, centred at a point in viewport coordinates. */
struct NightGlow {
	int32_t x;
	int32_t y;
	NightGlowKind kind;
};

/** The lit window colours: a cool one, then two warm ones. */
static constexpr std::array<Colour, 3> NIGHT_WINDOW_COLOURS = {{ Colour(190, 210, 240), Colour(250, 180, 95), Colour(255, 205, 120) }};
/** Lit airport glass by the art's own shade, from its darkest glass slot to its lightest, so frames and grain stay in the light. */
static constexpr std::array<Colour, 8> NIGHT_AIRPORT_GLASS_COLOURS = {{
	Colour(150, 92, 40), Colour(165, 111, 56), Colour(180, 129, 71), Colour(195, 148, 87),
	Colour(210, 166, 103), Colour(225, 185, 119), Colour(240, 203, 134), Colour(255, 222, 150),
}};
/** A lit lamp head's core, then its arms, which soften the head against the dark. */
static constexpr std::array<Colour, 2> NIGHT_LAMP_HEAD_COLOURS = {{ Colour(255, 240, 196), Colour(236, 196, 120) }};

/** Longest run of lit pixels, so a run's shown pixels fit one mask. */
static constexpr uint NIGHT_RUN_MAX = 32;

/**
 * Lit pixels in one screen row of a window pane, a lamp's bulb or its head: the first one in viewport coordinates, how many follow
 * at the drawn zoom, and their colour at full night.
 */
struct NightLitRun {
	int32_t x;
	int32_t y;
	uint8_t length;
	Colour colour;
	/* A lamp head lies mostly past its post's own pixels, so it shows where nothing drawn after the post covers it. */
	bool over = false;
};

/** Where on a tile a light stands, in tile units from the tile's north corner. */
struct NightSpot {
	int8_t x;
	int8_t y;
	SpriteID sprite = 0; ///< The lamp sprite drawn there, which places the pool under its bulb, or 0.
};
using NightSpots = std::array<NightSpot, 4>;

/**
 * A pool at one zoom, row by row over its box: its strength, and the weight it gives the ungraded colour at the night
 * level it was last lit for, tinted in the channels and whole in alpha. And its centre's place in the box.
 */
struct NightGlowShape {
	int width = 0;
	int height = 0;
	int centre_x = 0;
	int centre_y = 0;
	std::vector<uint8_t> alpha;
	std::vector<Colour> weight;
	uint8_t weight_level = 0;
};

/** Zooms out to this, the lights draw. Further out they are specks. */
static constexpr ZoomLevel NIGHT_LIGHTS_MAX_ZOOM = ZoomLevel::Out4x;
/** Zooms out to this, the windows draw. */
static constexpr ZoomLevel NIGHT_WINDOWS_MAX_ZOOM = ZoomLevel::Out2x;
/** Farthest a tile's pool reaches past its tile on screen, in viewport coordinates, so a redraw collects the lights of tiles just outside it. */
static constexpr int NIGHT_GLOW_REACH = 20 * ZOOM_BASE;
/** Farthest a headlight reaches past its vehicle's sprite, in viewport coordinates. */
static constexpr int NIGHT_HEADLIGHT_REACH = 28 * ZOOM_BASE;

void SetNightLightsHidden(bool hidden);
bool AreNightLightsHidden();

void PrepareNightGlowShapes(ZoomLevel zoom, uint8_t level);
const NightGlowShape &GetNightGlowShape(NightGlowKind kind, ZoomLevel zoom);
uint8_t NightWindowAlpha(uint8_t level);
uint NightWindowPhase(uint minute);

void AddTileNightGlows(TileIndex tile, bool houses_invisible, bool industries_invisible, bool structures_invisible, std::vector<NightGlow> &glows);
void AddHouseNightWindows(TileIndex tile, SpriteID sprite, Point origin, ZoomLevel zoom, uint minute, std::vector<NightLitRun> &runs);
void AddAirportNightWindows(SpriteID sprite, Point origin, ZoomLevel zoom, std::vector<NightLitRun> &runs);
bool IsNightLampSprite(SpriteID sprite);
void AddNightLampHead(SpriteID sprite, Point origin, ZoomLevel zoom, std::vector<NightLitRun> &runs);
void ClearNightSpriteLights();
bool HasNightHeadlight(const Vehicle *v);
int NightHeadlightMargin(const Vehicle *v);
void AddNightHeadlight(const Vehicle *v, std::vector<NightGlow> &glows);

/* Exported by road_cmd.cpp, road_light.cpp and object_cmd.cpp for the lamps they draw. */
uint StreetLampSpots(TileIndex tile, NightSpots &spots);
uint RoadLightPostSpots(TileIndex tile, NightSpots &spots);
uint FootpathLampSpots(TileIndex tile, NightSpots &spots);

/* Exported by viewport.cpp to the vehicle drawing and the map writes that add or take away a light. */
bool AreViewportNightGlowsShown();
void AddViewportNightHeadlight(const Vehicle *v);
void MarkNightGlowDirty(TileIndex tile);

#endif /* NIGHT_LIGHTS_H */
