/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/gpl-2.0>.
 */

/** @file night_lights.cpp Where the night lights stand, how they look and when windows go dark (DESIGN.md Day and night). */

#include "stdafx.h"
#include "night_lights.h"
#include "airport_look.h"
#include "night_grade.h"
#include "blitter/factory.hpp"
#include "gfx_func.h"
#include "house.h"
#include "industry_map.h"
#include "object_map.h"
#include "landscape.h"
#include "rail_map.h"
#include "road_map.h"
#include "roadveh.h"
#include "settings_type.h"
#include "spritecache.h"
#include "spriteloader/spriteloader.hpp"
#include "station_map.h"
#include "town.h"
#include "town_map.h"
#include "train.h"
#include "zoom_func.h"
#include "peeps/peep.h"

#include "table/sprites.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>

#include "safeguards.h"

/**
 * A pool's half width and half height in viewport coordinates, its peak strength and the tint of the light it gives
 * (DESIGN.md Day and night, Look): a flat oval on the ground that lights the pixels back toward their day colour.
 */
struct NightGlowLook {
	int half_width;
	int half_height;
	float peak;
	std::array<float, 3> tint;
};

/** Warm lamp light and the cool light of platforms and works. */
static constexpr std::array<float, 3> NIGHT_WARM = {1.0f, 0.82f, 0.55f};
static constexpr std::array<float, 3> NIGHT_COOL = {0.82f, 0.9f, 1.0f};

static constexpr std::array<NightGlowLook, to_underlying(NightGlowKind::End)> NIGHT_GLOW_LOOKS = {{
	{18 * ZOOM_BASE, 9 * ZOOM_BASE, 0.75f, NIGHT_WARM},
	{16 * ZOOM_BASE, 8 * ZOOM_BASE, 0.7f, NIGHT_COOL},
	{10 * ZOOM_BASE, 5 * ZOOM_BASE, 0.7f, NIGHT_COOL},
	{8 * ZOOM_BASE, 4 * ZOOM_BASE, 0.8f, {1.0f, 0.93f, 0.78f}},
	{14 * ZOOM_BASE, 7 * ZOOM_BASE, 0.65f, NIGHT_COOL},
	{20 * ZOOM_BASE, 10 * ZOOM_BASE, 0.7f, {1.0f, 0.86f, 0.62f}},
	{8 * ZOOM_BASE, 4 * ZOOM_BASE, 0.55f, {1.0f, 0.97f, 0.9f}},
	{6 * ZOOM_BASE, 3 * ZOOM_BASE, 0.5f, {0.6f, 1.0f, 0.7f}},
	{6 * ZOOM_BASE, 3 * ZOOM_BASE, 0.5f, {1.0f, 0.55f, 0.5f}},
	{6 * ZOOM_BASE, 3 * ZOOM_BASE, 0.5f, {0.6f, 0.75f, 1.0f}},
}};
/** Steepness of a pool's falloff from its centre. */
static constexpr float NIGHT_POOL_FALLOFF = 0.9f;
/** Steps between dark and a pool's peak, dithered by grain like the base set's ground (user, 2026-11-12). */
static constexpr int NIGHT_POOL_LEVELS = 4;
/** Share of the day colour a pool gives back at full strength, so a lit patch stays a shade under daylight. */
static constexpr float NIGHT_POOL_DAYLIGHT = 0.95f;

/** Set by the peeps_night test command, so a frame time with and without the lights compares one build. */
static bool _night_lights_hidden = false;

void SetNightLightsHidden(bool hidden)
{
	_night_lights_hidden = hidden;
}

bool AreNightLightsHidden()
{
	return _night_lights_hidden;
}

static std::array<std::array<std::unique_ptr<NightGlowShape>, to_underlying(ZoomLevel::End)>, to_underlying(NightGlowKind::End)> _night_glow_shapes;

static uint32_t NightHash(uint32_t value);

/** Floor division, so the game pixel cells left and above a pool's centre are as wide as those right and below. */
static int NightFloorDiv(int value, int divisor)
{
	return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

/**
 * Strength in 255ths of the pool pixel at (@p x, @p y) screen pixels from the centre of a pool @p half_width by
 * @p half_height screen pixels at @p zoom, with peak @p peak.
 */
static uint8_t NightPoolAlpha(int x, int y, int half_width, int half_height, float peak, ZoomLevel zoom)
{
	/* Zoomed in, a game pixel is a block of screen pixels, and the grain steps by those blocks. */
	const int cell = 1 << std::max(0, static_cast<int>(ZOOM_BASE_SHIFT) - to_underlying(zoom));
	const int gx = NightFloorDiv(x, cell);
	const int gy = NightFloorDiv(y, cell);
	const float dx = (gx + 0.5f) * cell / (half_width + 0.5f);
	const float dy = (gy + 0.5f) * cell / (half_height + 0.5f);
	const float inside = 1 - (dx * dx + dy * dy);
	if (inside <= 0) return 0;
	const float steps = std::pow(inside, NIGHT_POOL_FALLOFF) * NIGHT_POOL_LEVELS;
	const int base = static_cast<int>(steps);
	const float grain = NightHash(static_cast<uint32_t>(gx) * 73856093u ^ static_cast<uint32_t>(gy) * 19349663u) / 4294967296.0f;
	const int level = std::min(NIGHT_POOL_LEVELS, base + (steps - base > grain ? 1 : 0));
	return static_cast<uint8_t>(std::lround(255 * peak * level / NIGHT_POOL_LEVELS));
}

/** Share of full strength the lights show at night @p level. They come on through the first part of the dusk blend. */
static float NightLightFade(uint8_t level)
{
	return std::min(1.0f, level / (0.6f * NIGHT_GRADE_LEVELS));
}

/** Builds the pool shapes for @p zoom and weighs them for night @p level, on the main thread before render workers read them. The grade's level holds through a frame, so a frame's workers all read the weights it last set. */
void PrepareNightGlowShapes(ZoomLevel zoom, uint8_t level)
{
	const float fade = NightLightFade(level);
	for (uint kind = 0; kind < NIGHT_GLOW_LOOKS.size(); kind++) {
		std::unique_ptr<NightGlowShape> &slot = _night_glow_shapes[kind][to_underlying(zoom)];
		const NightGlowLook &look = NIGHT_GLOW_LOOKS[kind];
		if (slot == nullptr) {
			auto shape = std::make_unique<NightGlowShape>();
			const int half_width = std::max(1, UnScaleByZoom(look.half_width, zoom));
			const int half_height = std::max(1, UnScaleByZoom(look.half_height, zoom));
			/* A pool centres on the top left corner of its centre pixel, so a last column and row would stay dark. */
			shape->width = 2 * half_width;
			shape->height = 2 * half_height;
			shape->centre_x = half_width;
			shape->centre_y = half_height;
			shape->alpha.resize(shape->width * shape->height);
			for (int y = 0; y < shape->height; y++) {
				for (int x = 0; x < shape->width; x++) {
					shape->alpha[y * shape->width + x] = NightPoolAlpha(x - half_width, y - half_height, half_width, half_height, look.peak, zoom);
				}
			}
			shape->weight.resize(shape->alpha.size());
			slot = std::move(shape);
		}
		NightGlowShape &shape = *slot;
		if (shape.weight_level == level) continue;
		shape.weight_level = level;
		for (size_t i = 0; i < shape.alpha.size(); i++) {
			const float strength = shape.alpha[i] * fade;
			const auto channel = [&](uint c) { return static_cast<uint8_t>(std::lround(strength * look.tint[c] * NIGHT_POOL_DAYLIGHT)); };
			shape.weight[i] = Colour(channel(0), channel(1), channel(2), static_cast<uint8_t>(std::lround(strength)));
		}
	}
}

const NightGlowShape &GetNightGlowShape(NightGlowKind kind, ZoomLevel zoom)
{
	return *_night_glow_shapes[to_underlying(kind)][to_underlying(zoom)];
}

/** How far in 255ths a lit window covers the wall at night @p level. */
uint8_t NightWindowAlpha(uint8_t level)
{
	return static_cast<uint8_t>(std::lround(255 * NightLightFade(level)));
}

/** Half hours the windows switch on. Windows go dark and light up only at a phase's start, so a phase change redraws the views. */
uint NightWindowPhase(uint minute)
{
	return minute / 30;
}

static uint32_t NightHash(uint32_t value)
{
	value ^= value >> 16;
	value *= 0x7FEB352Du;
	value ^= value >> 15;
	value *= 0x846CA68Bu;
	value ^= value >> 16;
	return value;
}

/** A run of lit pixels in a row of a sprite's data at one zoom, and the room it lights. */
struct NightSpriteRun {
	int16_t x;
	int16_t y;
	uint8_t length;
	uint8_t room;
};

/** What of a sprite lights at night, found once from its own pixels: a house's window panes or a lamp's bulb. */
struct NightSpriteLights {
	int x_offs = 0; ///< The sprite's offsets at the root zoom, in viewport coordinates, as the blitter places it.
	int y_offs = 0;
	int height = 0; ///< In pixels at 1x.
	uint rooms = 0; ///< Panes or groups of panes that light together, at most 255.
	std::array<std::vector<NightSpriteRun>, to_underlying(NIGHT_WINDOWS_MAX_ZOOM) + 1> runs;
	Point pool = {0, 2 * ZOOM_BASE}; ///< Where a lamp's pool falls from its origin: under the bulb, at the post's foot.
	Point bulb = {0, 0}; ///< Where a lamp's head centres on its bulb, from the sprite's top left corner.
	int root_width = 0; ///< The sprite's size at the root zoom, in viewport coordinates.
	int root_height = 0;
};

/** Glass is the base palette's violet ramp in 8bpp, short of its near white, or a cool blue grey in 32bpp. */
static bool IsGlassPixel(const SpriteLoader::CommonPixel &pixel)
{
	if (pixel.a == 0) return false;
	if (pixel.m != 0) return pixel.m >= 0x84 && pixel.m <= 0x8A;
	const int high = std::max(pixel.r, pixel.g);
	return pixel.b - high >= 18 && std::abs(pixel.r - pixel.g) <= 8;
}

/** First slot of the sea green ramp, 96 to 103, that airport building glass is cut to. Nothing else on those buildings uses it (docs/sets-airport.md). */
static constexpr uint8_t AIRPORT_GLASS_FIRST = 0x60;

/** First slot of the teal ramp, 154 to 161, that the port's passenger terminal glass is cut to (docs/sets-ports.md). */
static constexpr uint8_t PORT_GLASS_FIRST = 0x9A;

static bool IsAirportGlassPixel(const SpriteLoader::CommonPixel &pixel)
{
	return pixel.a != 0 && pixel.m >= AIRPORT_GLASS_FIRST && static_cast<size_t>(pixel.m - AIRPORT_GLASS_FIRST) < NIGHT_AIRPORT_GLASS_COLOURS.size();
}

static bool IsPortGlassPixel(const SpriteLoader::CommonPixel &pixel)
{
	return pixel.a != 0 && pixel.m >= PORT_GLASS_FIRST && static_cast<size_t>(pixel.m - PORT_GLASS_FIRST) < NIGHT_AIRPORT_GLASS_COLOURS.size();
}

/** The colour of @p pixel, or none for an animated colour, whose palette entry changes as it cycles. */
static std::optional<Colour> NightFixedColour(const SpriteLoader::CommonPixel &pixel)
{
	if (pixel.a == 0 || pixel.m >= PALETTE_ANIM_START) return std::nullopt;
	return pixel.m != 0 ? _cur_palette.palette[pixel.m] : Colour(pixel.r, pixel.g, pixel.b);
}

/** A street lamp's bulb is its bright yellow. */
static bool IsBulbPixel(const SpriteLoader::CommonPixel &pixel)
{
	const std::optional<Colour> colour = NightFixedColour(pixel);
	return colour.has_value() && colour->r >= 200 && colour->g >= 140 && colour->r - colour->b >= 80;
}

/** A passage lamp's lantern glass is a pale cream, against its black frame and post. */
static bool IsLanternPixel(const SpriteLoader::CommonPixel &pixel)
{
	const std::optional<Colour> colour = NightFixedColour(pixel);
	return colour.has_value() && colour->r >= 190 && colour->g >= 160 && colour->r - colour->b >= 40;
}

/** A test for the pixels of a sprite that light at night: glass, or a lamp's bulb. */
using NightPixelTest = bool (*)(const SpriteLoader::CommonPixel &pixel);

/** Which pixels of a sprite light at night. */
enum class NightSpriteKind : uint8_t {
	HouseGlass,
	AirportGlass,
	PortGlass,
	Lamp,
};

/**
 * Splits a building sprite's glass, the pixels passing @p glass, at 1x into rooms: each pane on its own, and a pane
 * over 12 pixels, a shop front or a glass wall, in cells of 4 by 4 pixels. Returns each pixel's room, or 0xFF where
 * there is no glass.
 */
static std::vector<uint8_t> NightGlassRooms(const SpriteLoader::Sprite &normal, NightPixelTest glass, uint &rooms)
{
	const int width = normal.width;
	const int height = normal.height;
	std::vector<int> component(width * height, -1);
	std::vector<int> sizes;
	std::vector<int> stack;
	for (int start = 0; start < width * height; start++) {
		if (component[start] >= 0 || !glass(normal.data[start])) continue;
		const int id = static_cast<int>(sizes.size());
		sizes.push_back(0);
		component[start] = id;
		stack.push_back(start);
		while (!stack.empty()) {
			const int at = stack.back();
			stack.pop_back();
			sizes[id]++;
			const int x = at % width;
			const int y = at / width;
			for (const auto [nx, ny] : {std::pair{x - 1, y}, std::pair{x + 1, y}, std::pair{x, y - 1}, std::pair{x, y + 1}}) {
				if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
				const int next = ny * width + nx;
				if (component[next] >= 0 || !glass(normal.data[next])) continue;
				component[next] = id;
				stack.push_back(next);
			}
		}
	}

	std::vector<uint8_t> room(width * height, 0xFF);
	std::map<uint64_t, uint8_t> room_of;
	for (int at = 0; at < width * height; at++) {
		const int id = component[at];
		if (id < 0) continue;
		const uint64_t cell = sizes[id] <= 12 ? 0xFFFFFFFFu : static_cast<uint64_t>(at / width / 4) << 16 | static_cast<uint64_t>(at % width / 4);
		const uint64_t key = static_cast<uint64_t>(id) << 32 | cell;
		auto it = room_of.find(key);
		if (it == room_of.end()) it = room_of.emplace(key, static_cast<uint8_t>(room_of.size() % 255)).first;
		room[at] = it->second;
	}
	rooms = static_cast<uint>(std::min<size_t>(room_of.size(), 255));
	return room;
}

/** The room at 1x pixel @p x, @p y or a neighbour, since a zoom's pixel can fall a pixel off its glass at 1x. */
static uint8_t NightRoomNear(const std::vector<uint8_t> &room, int width, int height, int x, int y)
{
	for (const auto [dx, dy] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}, std::pair{1, 1}, std::pair{-1, -1}, std::pair{1, -1}, std::pair{-1, 1}}) {
		const int nx = x + dx;
		const int ny = y + dy;
		if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
		if (room[ny * width + nx] != 0xFF) return room[ny * width + nx];
	}
	return 0xFF;
}

/** Reads a sprite's pixels at every zoom the windows draw, as the blitter gets them, and keeps only what lights. */
class NightSpriteReader : public SpriteEncoder {
public:
	NightSpriteLights lights;

	/** Reads the pixels of a sprite of @p kind that light at night, which are those passing @p lit. */
	NightSpriteReader(NightPixelTest lit, NightSpriteKind kind) : lit(lit), kind(kind)
	{
		this->SetIs32BppSupported(BlitterFactory::GetCurrentBlitter()->GetScreenDepth() != 8);
	}

	uint GetSpriteAlignment() override
	{
		return BlitterFactory::GetCurrentBlitter()->GetSpriteAlignment();
	}

	Sprite *Encode(SpriteType, const SpriteLoader::SpriteCollection &sprite, SpriteAllocator &allocator) override
	{
		const SpriteLoader::Sprite &root = sprite.Root();
		const SpriteLoader::Sprite &normal = sprite[ZoomLevel::Normal];
		this->lights.x_offs = root.x_offs;
		this->lights.y_offs = root.y_offs;
		this->lights.height = normal.height;
		this->lights.root_width = root.width;
		this->lights.root_height = root.height;
		switch (this->kind) {
			case NightSpriteKind::HouseGlass: this->ReadGlass(sprite, normal); break;
			case NightSpriteKind::AirportGlass: this->ReadShades(sprite, AIRPORT_GLASS_FIRST); break;
			case NightSpriteKind::PortGlass: this->ReadShades(sprite, PORT_GLASS_FIRST); break;
			case NightSpriteKind::Lamp: this->ReadLamp(sprite, normal); break;
		}
		/* The lights are all a read wants, so the sprite handed back is an empty one. */
		Sprite *encoded = allocator.Allocate<Sprite>(sizeof(Sprite));
		encoded->size = sizeof(Sprite);
		encoded->width = 0;
		encoded->height = 0;
		encoded->x_offs = 0;
		encoded->y_offs = 0;
		encoded->lru = 0;
		encoded->missing_zoom_levels = {};
		encoded->next = nullptr;
		return encoded;
	}

private:
	NightPixelTest lit;
	NightSpriteKind kind;

	/** Adds the runs of zoom @p zoom's pixels that pass @p lit, cut where @p room_at changes room. */
	template <typename Lit, typename RoomAt>
	void AddRuns(const SpriteLoader::Sprite &level, ZoomLevel zoom, Lit lit, RoomAt room_at)
	{
		if (level.data == nullptr) return;
		std::vector<NightSpriteRun> &runs = this->lights.runs[to_underlying(zoom)];
		for (int y = 0; y < level.height; y++) {
			NightSpriteRun *open = nullptr;
			for (int x = 0; x < level.width; x++) {
				const uint8_t room = lit(level.data[y * level.width + x]) ? room_at(x, y) : 0xFF;
				if (room == 0xFF) {
					open = nullptr;
					continue;
				}
				if (open != nullptr && open->room == room && open->length < NIGHT_RUN_MAX) {
					open->length++;
					continue;
				}
				runs.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y), 1, room});
				open = &runs.back();
			}
		}
	}

	void ReadGlass(const SpriteLoader::SpriteCollection &sprite, const SpriteLoader::Sprite &normal)
	{
		if (normal.data == nullptr) return;
		const std::vector<uint8_t> room = NightGlassRooms(normal, this->lit, this->lights.rooms);
		if (this->lights.rooms == 0) return;
		for (ZoomLevel zoom = ZoomLevel::Min; zoom <= NIGHT_WINDOWS_MAX_ZOOM; zoom++) {
			/* A pixel at this zoom covers 2^zoom viewport units and a 1x pixel 4, so the shift maps it onto the 1x rooms. */
			const int shift = to_underlying(zoom) - static_cast<int>(ZOOM_BASE_SHIFT);
			const auto room_at = [&](int x, int y) {
				const int nx = shift >= 0 ? x << shift : x >> -shift;
				const int ny = shift >= 0 ? y << shift : y >> -shift;
				return NightRoomNear(room, normal.width, normal.height, nx, ny);
			};
			this->AddRuns(sprite[zoom], zoom, this->lit, room_at);
		}
	}

	/** Airport and port glass lights whole. Its rooms are the shades of the glass ramp from @p first, each pixel's room its own slot along the ramp. */
	void ReadShades(const SpriteLoader::SpriteCollection &sprite, uint8_t first)
	{
		this->lights.rooms = static_cast<uint>(NIGHT_AIRPORT_GLASS_COLOURS.size());
		for (ZoomLevel zoom = ZoomLevel::Min; zoom <= NIGHT_WINDOWS_MAX_ZOOM; zoom++) {
			const SpriteLoader::Sprite &level = sprite[zoom];
			const auto shade_at = [&](int x, int y) -> uint8_t { return level.data[y * level.width + x].m - first; };
			this->AddRuns(level, zoom, this->lit, shade_at);
		}
	}

	void ReadLamp(const SpriteLoader::SpriteCollection &sprite, const SpriteLoader::Sprite &normal)
	{
		if (normal.data == nullptr) return;
		int bulb_x = 0;
		int bulb_y = 0;
		int bulbs = 0;
		int foot = -1;
		for (int y = 0; y < normal.height; y++) {
			for (int x = 0; x < normal.width; x++) {
				const SpriteLoader::CommonPixel &pixel = normal.data[y * normal.width + x];
				if (pixel.a != 0) foot = y;
				if (!this->lit(pixel)) continue;
				bulb_x += x;
				bulb_y += y;
				bulbs++;
			}
		}
		if (bulbs == 0) return;
		this->lights.rooms = 1;
		this->lights.bulb = {(bulb_x * ZOOM_BASE + bulbs * ZOOM_BASE / 2) / bulbs, (bulb_y * ZOOM_BASE + bulbs * ZOOM_BASE / 2) / bulbs};
		this->lights.pool = {this->lights.x_offs + this->lights.bulb.x, this->lights.y_offs + foot * ZOOM_BASE + ZOOM_BASE / 2};
		for (ZoomLevel zoom = ZoomLevel::Min; zoom <= NIGHT_WINDOWS_MAX_ZOOM; zoom++) {
			this->AddRuns(sprite[zoom], zoom, this->lit, [](int, int) -> uint8_t { return 0; });
		}
	}
};

/** Each sprite read for its lights, on the main thread only, cleared whenever the sprites load again. */
static std::unordered_map<uint64_t, std::unique_ptr<NightSpriteLights>> _night_sprite_lights;

void ClearNightSpriteLights()
{
	_night_sprite_lights.clear();
}

/** The test for the pixels of sprite @p sprite that light as @p kind. */
static NightPixelTest NightLitTest(SpriteID sprite, NightSpriteKind kind)
{
	switch (kind) {
		case NightSpriteKind::HouseGlass: return IsGlassPixel;
		case NightSpriteKind::AirportGlass: return IsAirportGlassPixel;
		case NightSpriteKind::PortGlass: return IsPortGlassPixel;
		case NightSpriteKind::Lamp: break;
	}
	return sprite == SPR_FOOTPATH_LAMP ? IsLanternPixel : IsBulbPixel;
}

/** The lit panes or bulb of sprite @p sprite, read from its pixels on first use as @p kind. */
static const NightSpriteLights &GetNightSpriteLights(SpriteID sprite, NightSpriteKind kind)
{
	const uint64_t key = sprite | (static_cast<uint64_t>(to_underlying(kind)) << 32);
	std::unique_ptr<NightSpriteLights> &slot = _night_sprite_lights[key];
	if (slot != nullptr) return *slot;
	NightSpriteReader reader(NightLitTest(sprite, kind), kind);
	if (SpriteExists(sprite) && GetSpriteType(sprite) == SpriteType::Normal) {
		UniquePtrSpriteAllocator allocator;
		GetRawSprite(sprite, SpriteType::Normal, LOW_ZOOM_ALL_BITS, &allocator, &reader);
	}
	slot = std::make_unique<NightSpriteLights>(std::move(reader.lights));
	return *slot;
}

/** Whether @p sprite is one of the street lamps the roads draw or a passage's lamp. */
bool IsNightLampSprite(SpriteID sprite)
{
	return sprite == 0x57E || sprite == 0x57F || sprite == SPR_FOOTPATH_LAMP;
}

/** Adds the lit runs of a sprite's @p lights drawn at @p origin at @p zoom, in the colour @p colour_of gives each room, or none for a dark room. */
template <typename ColourOf>
static void AddNightSpriteRuns(const NightSpriteLights &lights, Point origin, ZoomLevel zoom, ColourOf colour_of, std::vector<NightLitRun> &runs)
{
	const int shift = to_underlying(zoom);
	for (const NightSpriteRun &run : lights.runs[shift]) {
		const std::optional<Colour> colour = colour_of(run.room);
		if (!colour.has_value()) continue;
		runs.push_back({origin.x + lights.x_offs + (run.x << shift), origin.y + lights.y_offs + (run.y << shift), run.length, *colour});
	}
}

/** A lamp head's radius in game pixels, which makes it a plus 3 game pixels across. */
static constexpr float NIGHT_LAMP_HEAD_RADIUS = 1.2f;

/**
 * Lights street lamp sprite @p sprite drawn at @p origin in viewport coordinates at @p zoom: its bulb, then a head over it
 * in game pixels, a pale core with warm arms.
 */
void AddNightLampHead(SpriteID sprite, Point origin, ZoomLevel zoom, std::vector<NightLitRun> &runs)
{
	const NightSpriteLights &lights = GetNightSpriteLights(sprite, NightSpriteKind::Lamp);
	const size_t bulb_start = runs.size();
	AddNightSpriteRuns(lights, origin, zoom, [](uint8_t) -> std::optional<Colour> { return NIGHT_LAMP_HEAD_COLOURS[0]; }, runs);
	if (runs.size() == bulb_start) return;

	const int shift = to_underlying(zoom);
	/* The head is drawn in game pixels, which zoomed in are blocks of screen pixels. */
	const int cell = 1 << std::max(0, static_cast<int>(ZOOM_BASE_SHIFT) - shift);
	/* The head stays inside the sprite's box, so a redraw that touches the head also draws the lamp. It moves off the bulb to stay whole. */
	const int width = UnScaleByZoom(lights.root_width, zoom) / cell;
	const int height = UnScaleByZoom(lights.root_height, zoom) / cell;
	const float wanted = NIGHT_LAMP_HEAD_RADIUS * ZOOM_BASE / (1 << shift) / cell;
	/* A narrow lamp, like the passage lantern, shrinks the head instead of cutting its rim. */
	const float radius = std::min(wanted, (std::min(width, height) - 1) / 2.0f);
	const int rows = static_cast<int>(radius);
	const int centre_x = std::clamp((lights.bulb.x >> shift) / cell, std::min(rows, width / 2), std::max(width - 1 - rows, width / 2));
	const int centre_y = std::clamp((lights.bulb.y >> shift) / cell, std::min(rows, height / 2), std::max(height - 1 - rows, height / 2));
	const auto add = [&](int x, int y, int length, const Colour &colour) {
		const int first = std::max(x, 0);
		const int end = std::min(x + length, width);
		if (y < 0 || y >= height || first >= end) return;
		for (int row = 0; row < cell; row++) {
			NightLitRun run = {origin.x + lights.x_offs + ((first * cell) << shift), origin.y + lights.y_offs + ((y * cell + row) << shift), static_cast<uint8_t>((end - first) * cell), colour};
			run.over = true;
			runs.push_back(run);
		}
	};
	for (int dy = -rows; dy <= rows; dy++) {
		const int half = static_cast<int>(std::sqrt(radius * radius - dy * dy));
		const int y = centre_y + dy;
		if (std::abs(dy) == rows) {
			add(centre_x - half, y, 2 * half + 1, NIGHT_LAMP_HEAD_COLOURS[rows == 0 ? 0 : 1]);
			continue;
		}
		add(centre_x - half, y, 1, NIGHT_LAMP_HEAD_COLOURS[1]);
		add(centre_x - half + 1, y, 2 * half - 1, NIGHT_LAMP_HEAD_COLOURS[0]);
		add(centre_x + half, y, 1, NIGHT_LAMP_HEAD_COLOURS[1]);
	}
}

/** A house's light schedule: its hash and whether it works nights, and whether its building hides the tile's ground. */
struct NightHouse {
	uint32_t hash;
	bool works_nights;
	bool ground_hidden;
};

/**
 * The light schedule of the house on @p tile, or none for one that shows no light: still building, left empty, or open
 * ground with nobody in it, such as a park, backyard or pitch.
 */
static std::optional<NightHouse> GetNightHouse(TileIndex tile)
{
	if (!IsHouseCompleted(tile)) return std::nullopt;
	HouseID north_type = GetHouseType(tile);
	const TileIndex north = tile + GetHouseNorthPart(north_type);
	const HouseSpec *hs = HouseSpec::Get(north_type);
	if (hs->population == 0 || IsPeepParkHouse(hs) || IsPeepHouseGrey(north)) return std::nullopt;
	/* A 2x2 building stands over its north tile's ground, so a pool there would light its walls halfway up. */
	const bool ground_hidden = tile == north && hs->building_flags.Any(BUILDING_HAS_4_TILES);
	return NightHouse{NightHash(north.base() ^ 0x5bd1e995u), HouseNightJobs(hs) > 0, ground_hidden};
}

/** Whether a house whose hash is @p hash has its lights on at @p minute. Most go to bed between 22:30 and 2:00, and some of them get up again from 5:00. */
static bool IsHouseLit(uint32_t hash, uint minute)
{
	static constexpr uint DAY = 24 * 60;
	const uint evening = minute < 12 * 60 ? minute + DAY : minute;
	if (evening < 20 * 60 || evening >= DAY + 7 * 60) return false;
	if (hash % 100 >= 80) return true;
	const uint bedtime = 22 * 60 + 30 + ((hash >> 8) % 8) * 30;
	if (evening < bedtime) return true;
	const uint wake = DAY + 5 * 60 + ((hash >> 12) % 4) * 30;
	return (hash >> 16) % 100 < 35 && evening >= wake;
}

/** Adds a pool of @p kind at @p spot on @p tile, under the bulb of the lamp sprite drawn there if it names one. */
static void AddSpotGlow(TileIndex tile, NightSpot spot, NightGlowKind kind, std::vector<NightGlow> &glows)
{
	const int x = TileX(tile) * TILE_SIZE + spot.x;
	const int y = TileY(tile) * TILE_SIZE + spot.y;
	const Point pt = RemapCoords(x, y, GetSlopePixelZ(x, y));
	const Point pool = spot.sprite != 0 ? GetNightSpriteLights(spot.sprite, NightSpriteKind::Lamp).pool : Point{0, 0};
	glows.push_back({pt.x + pool.x, pt.y + pool.y, kind});
}

/** Spot in front of a depot's door, which faces @p door. */
static NightSpot DoorSpot(DiagDirection door)
{
	switch (door) {
		case DiagDirection::NE: return {1, 8};
		case DiagDirection::SE: return {8, 14};
		case DiagDirection::SW: return {14, 8};
		default: return {8, 1};
	}
}

/** Adds a lamp's pool at each spot @p spots_of finds on @p tile. */
static void AddLampGlows(TileIndex tile, uint (*spots_of)(TileIndex, NightSpots &), std::vector<NightGlow> &glows)
{
	NightSpots spots;
	const uint count = spots_of(tile, spots);
	for (uint i = 0; i < count; i++) AddSpotGlow(tile, spots[i], NightGlowKind::Lamp, glows);
}

static void AddRoadTileGlows(TileIndex tile, bool houses_invisible, std::vector<NightGlow> &glows)
{
	if (IsRoadDepot(tile)) {
		AddSpotGlow(tile, DoorSpot(GetRoadDepotDirection(tile)), NightGlowKind::Door, glows);
		return;
	}
	if (IsLevelCrossing(tile)) {
		for (const NightSpot spot : {NightSpot{1, 1}, NightSpot{14, 14}}) AddSpotGlow(tile, spot, NightGlowKind::Lamp, glows);
		return;
	}
	AddLampGlows(tile, RoadLightPostSpots, glows);
	if (!houses_invisible) AddLampGlows(tile, StreetLampSpots, glows);
}

/** Where a lit building's pool falls: the ground before its front walls, which takes the bottom of the walls too. */
static constexpr NightSpot NIGHT_HOUSE_SPOT = {10, 10};

/** Adds the pools of industry tile @p tile: a night shift's yard lights, or a built store's evening light. */
static void AddIndustryTileGlows(TileIndex tile, std::vector<NightGlow> &glows)
{
	/* Every other tile in a checkerboard gives light, so the yard is patchy rather than one lit slab, and a 2x2 store still gets two. */
	const bool shift_tile = ((TileX(tile) + TileY(tile)) & 1) == 0;
	const bool store = IsPeepStoreType(GetIndustryType(tile));
	if (!shift_tile && !store) return;
	const IndustryID industry = GetIndustryIndex(tile);
	if (PeepIndustryWorksNights(industry)) {
		if (shift_tile) AddSpotGlow(tile, {8, 8}, NightGlowKind::Shift, glows);
		return;
	}
	/* A store keeps a house's evening, so a high street lights up with the homes around it. */
	if (store && IsIndustryCompleted(tile) && IsHouseLit(NightHash(industry.base() ^ 0x2f6b9c31u), NightGradeMinute())) {
		AddSpotGlow(tile, NIGHT_HOUSE_SPOT, NightGlowKind::House, glows);
	}
}

/**
 * Adds the glows tile @p tile gives at night: street lamps, a junction's posts, crossings, a passage's lamp, platforms,
 * road stops, depot doors, the tiles of an industry working nights, the ground before a lit house or store, and airfield lights.
 */
void AddTileNightGlows(TileIndex tile, bool houses_invisible, bool industries_invisible, bool structures_invisible, std::vector<NightGlow> &glows)
{
	AddAirportNightGlows(tile, glows);
	switch (GetTileType(tile)) {
		case TileType::House: {
			if (houses_invisible) break;
			const std::optional<NightHouse> house = GetNightHouse(tile);
			if (!house.has_value() || house->ground_hidden) break;
			if (house->works_nights || IsHouseLit(house->hash, NightGradeMinute())) AddSpotGlow(tile, NIGHT_HOUSE_SPOT, NightGlowKind::House, glows);
			break;
		}

		case TileType::Road:
			AddRoadTileGlows(tile, houses_invisible, glows);
			break;

		case TileType::Railway:
			if (IsRailDepot(tile)) AddSpotGlow(tile, DoorSpot(GetRailDepotDirection(tile)), NightGlowKind::Door, glows);
			break;

		case TileType::Station:
			if (IsRailStation(tile) || IsAnyRoadStop(tile)) AddSpotGlow(tile, {8, 8}, NightGlowKind::Platform, glows);
			break;

		case TileType::Industry:
			if (!industries_invisible) AddIndustryTileGlows(tile, glows);
			break;

		case TileType::Object:
			if (!structures_invisible && GetObjectType(tile) == OBJECT_FOOTPATH) AddLampGlows(tile, FootpathLampSpots, glows);
			break;

		default:
			break;
	}
}

/** Lit rooms a house sprite shows by its town zone, from the edge in. Taller buildings light more. */
static constexpr std::array<uint, to_underlying(HouseZone::TownEnd)> ZONE_WINDOWS = {1, 2, 2, 3, 4};
static constexpr uint MAX_HOUSE_WINDOWS = 12;

/**
 * Lights the window panes of house sprite @p sprite on tile @p tile, drawn at @p origin in viewport coordinates at
 * @p zoom, at peep clock @p minute. The panes are the sprite's own glass, and each room lights or stays dark by its hash.
 */
void AddHouseNightWindows(TileIndex tile, SpriteID sprite, Point origin, ZoomLevel zoom, uint minute, std::vector<NightLitRun> &runs)
{
	const std::optional<NightHouse> house = GetNightHouse(tile);
	if (!house.has_value()) return;
	const bool works_nights = house->works_nights;
	if (!works_nights && !IsHouseLit(house->hash, minute)) return;

	const NightSpriteLights &lights = GetNightSpriteLights(sprite, NightSpriteKind::HouseGlass);
	if (lights.rooms == 0) return;
	const HouseZone zone = GetTownRadiusGroup(Town::GetByTile(tile), tile);
	const uint count = std::min<uint>({lights.rooms, MAX_HOUSE_WINDOWS, ZONE_WINDOWS[to_underlying(zone)] + lights.height / 28});
	const uint evening = minute < 12 * 60 ? minute + 24 * 60 : minute;
	const uint32_t sprite_hash = NightHash(tile.base() * 2654435761u ^ sprite);

	const auto colour_of = [&](uint8_t room) -> std::optional<Colour> {
		const uint32_t hash = NightHash(sprite_hash + room);
		if (hash % lights.rooms >= count) return std::nullopt;
		/* A quarter of the rooms go dark earlier, one at a time, from 21:30 to 23:00. */
		const uint off = 21 * 60 + 30 + ((hash >> 20) % 4) * 30;
		if (!works_nights && (hash >> 24) % 4 == 0 && evening >= off) return std::nullopt;
		const uint shade = (hash >> 26) % 6;
		return NIGHT_WINDOW_COLOURS[shade == 0 ? 0 : (shade < 3 ? 1 : 2)];
	};
	AddNightSpriteRuns(lights, origin, zoom, colour_of, runs);
}

/**
 * Lights the glass of airport building sprite @p sprite, or of a port's passenger terminal, drawn at @p origin in
 * viewport coordinates at @p zoom. Both work all night, so all their glass lights. Each pixel takes the lit colour for
 * its own shade.
 */
void AddAirportNightWindows(SpriteID sprite, Point origin, ZoomLevel zoom, std::vector<NightLitRun> &runs)
{
	const auto colour_of = [](uint8_t shade) -> std::optional<Colour> { return NIGHT_AIRPORT_GLASS_COLOURS[shade]; };
	/* Only the hall lights, since the cranes' teal containers share its glass ramp. */
	const SpriteID port_hall = SPR_PORT_ART_TERMINAL + 4 * (to_underlying(DockPiece::Passengers) - to_underlying(DockPiece::Cranes));
	if (sprite >= port_hall && sprite < port_hall + to_underlying(DiagDirection::End)) {
		AddNightSpriteRuns(GetNightSpriteLights(sprite, NightSpriteKind::PortGlass), origin, zoom, colour_of, runs);
		return;
	}
	if (sprite < SPR_AIRPORT_ART_TERMINAL || sprite > SPR_AIRPORT_ART_FUEL_FARM) return;
	const uint part = (sprite - SPR_AIRPORT_ART_TERMINAL) % AIRPORT_ART_SIDE_STRIDE;
	/* A jet bridge stays dark, since its glass rims its whole outline in the views from behind and would light as a ring. */
	if (sprite < SPR_AIRPORT_ART_HANGAR && part == SPR_AIRPORT_ART_JET_BRIDGE - SPR_AIRPORT_ART_TERMINAL) return;

	AddNightSpriteRuns(GetNightSpriteLights(sprite, NightSpriteKind::AirportGlass), origin, zoom, colour_of, runs);
}

/** Whether vehicle @p v leads a road vehicle or train the way it moves, which carries headlights. A train that backs up lights its last car. */
static bool IsHeadlightVehicle(const Vehicle *v)
{
	switch (v->type) {
		case VehicleType::Train: return Train::From(v)->IsMovingFront();
		case VehicleType::Road: return RoadVehicle::From(v)->IsFrontEngine();
		default: return false;
	}
}

/** Whether @p v shows its headlights: it leads, its consist runs, and it is on the map. */
bool HasNightHeadlight(const Vehicle *v)
{
	return IsHeadlightVehicle(v) && !v->First()->vehstatus.Any({VehState::Stopped, VehState::Crashed}) && !v->vehstatus.Test(VehState::Hidden);
}

/**
 * Margin past @p v's sprite a redraw of it covers at night, so a move also redraws its headlight. Both ends of a train
 * get it, since either can lead after a reverse and the other's glow must go with the next redraw.
 */
int NightHeadlightMargin(const Vehicle *v)
{
	if (CurrentNightGrade().level == 0) return 0;
	switch (v->type) {
		case VehicleType::Train:
			if (!v->First()->IsPrimaryVehicle() || (v->Previous() != nullptr && v->Next() != nullptr)) return 0;
			return NIGHT_HEADLIGHT_REACH;
		case VehicleType::Road:
			return RoadVehicle::From(v)->IsFrontEngine() ? NIGHT_HEADLIGHT_REACH : 0;
		default:
			return 0;
	}
}

/** Adds @p v's headlight glow ahead of the way it moves. */
void AddNightHeadlight(const Vehicle *v, std::vector<NightGlow> &glows)
{
	/* Ahead of each direction in world units, N to NW, the diagonals shortened to the same distance. */
	static constexpr std::array<std::pair<int8_t, int8_t>, 8> AHEAD = {{
		{-7, -7}, {-10, 0}, {-7, 7}, {0, 10}, {7, 7}, {10, 0}, {7, -7}, {0, -10},
	}};
	const Direction direction = v->GetMovingDirection();
	if (!IsValidDirection(direction)) return;
	const auto [dx, dy] = AHEAD[to_underlying(direction)];
	const Point pt = RemapCoords(v->x_pos + dx, v->y_pos + dy, v->z_pos);
	glows.push_back({pt.x, pt.y, NightGlowKind::Headlight});
}
