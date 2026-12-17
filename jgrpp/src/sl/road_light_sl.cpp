/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_light_sl.cpp Saving and loading the traffic lights (RLIT chunk). */

#include "../stdafx.h"
#include "../road_light.h"
#include "../map_func.h"
#include "saveload.h"

#include "../safeguards.h"

static constexpr size_t RLIT_HEADER_BYTES = 4;
/** Tile, owner, phase, hold, the arms waiting for traffic and for room, the press flag, 4 ticks, 2 entry ticks, 2 press words, per arm its wait start, last ask and exit, the box side. */
static constexpr size_t RLIT_RECORD_BYTES = 4 + 6 + 4 * 8 + 2 * 8 + 2 * 8 + 4 * (8 + 8 + 1) + 1;

static void Save_RLIT()
{
	SlSetLength(RLIT_HEADER_BYTES + _road_lights.size() * RLIT_RECORD_BYTES);
	SlWriteUint32(static_cast<uint32_t>(_road_lights.size()));
	for (const auto &[tile, light] : _road_lights) {
		SlWriteUint32(tile.base());
		SlWriteByte(light.owner.base());
		SlWriteByte(to_underlying(light.phase));
		SlWriteByte(to_underlying(light.hold));
		SlWriteByte(light.wait_conflict | (light.wait_trip << 4));
		SlWriteByte(light.wait_room | (light.wait_edge << 4));
		SlWriteByte(light.press_pending ? 1 : 0);
		SlWriteUint64(light.phase_end);
		SlWriteUint64(light.hold_start);
		SlWriteUint64(light.first_press);
		SlWriteUint64(light.last_walk_end);
		for (ScaledTickCounter entry : light.last_entry) SlWriteUint64(entry);
		for (uint64_t word : light.presses) SlWriteUint64(word);
		for (uint i = 0; i < 4; i++) {
			SlWriteUint64(light.wait_since[i]);
			SlWriteUint64(light.last_ask[i]);
			SlWriteByte(to_underlying(light.wait_exit[i]));
		}
		SlWriteByte(to_underlying(light.box_side));
	}
}

static uint8_t ReadBounded(uint8_t end, const char *what)
{
	const uint8_t value = SlReadByte();
	if (value >= end) SlErrorCorrupt(what);
	return value;
}

/** A saved box side: an edge, or Invalid for a light on one tile. */
static uint8_t ReadBoundedSide()
{
	const uint8_t value = SlReadByte();
	if (value >= 4 && value != to_underlying(DiagDirection::Invalid)) SlErrorCorrupt("RLIT box side out of range");
	return value;
}

static void LoadArmWaits(RoadLight &light)
{
	for (uint i = 0; i < 4; i++) {
		light.wait_since[i] = SlReadUint64();
		light.last_ask[i] = SlReadUint64();
		light.wait_exit[i] = static_cast<DiagDirection>(ReadBounded(4, "RLIT exit out of range"));
	}
}

static void Load_RLIT()
{
	_road_lights.clear();
	const size_t length = SlGetFieldLength();
	if (length < RLIT_HEADER_BYTES) SlErrorCorrupt("RLIT chunk too short");
	const uint32_t count = SlReadUint32();
	if (length != RLIT_HEADER_BYTES + count * RLIT_RECORD_BYTES) SlErrorCorrupt("RLIT length mismatch");
	for (uint32_t n = 0; n < count; n++) {
		const TileIndex tile{SlReadUint32()};
		if (tile >= Map::Size()) SlErrorCorrupt("RLIT tile out of range");
		RoadLight &light = _road_lights[tile];
		light.owner = Owner(SlReadByte());
		light.phase = static_cast<RoadLightPhase>(ReadBounded(to_underlying(RoadLightPhase::End), "RLIT phase out of range"));
		light.hold = static_cast<RoadLightAxis>(ReadBounded(to_underlying(RoadLightAxis::None) + 1, "RLIT hold out of range"));
		light.wait_conflict = SlReadByte();
		light.wait_room = SlReadByte();
		light.press_pending = ReadBounded(2, "RLIT press flag out of range") != 0;
		light.phase_end = SlReadUint64();
		light.hold_start = SlReadUint64();
		light.first_press = SlReadUint64();
		light.last_walk_end = SlReadUint64();
		for (ScaledTickCounter &entry : light.last_entry) entry = SlReadUint64();
		for (uint64_t &word : light.presses) word = SlReadUint64();
		LoadArmWaits(light);
		light.box_side = static_cast<DiagDirection>(ReadBoundedSide());
		/* The round trip and edge turn bits ride in the high bits of the conflict and room bits. */
		light.wait_trip = light.wait_conflict >> 4;
		light.wait_conflict &= 0xF;
		light.wait_edge = light.wait_room >> 4;
		light.wait_room &= 0xF;
	}
	RebuildRoadLightIndex();
}

static const ChunkHandler road_light_chunk_handlers[] = {
	{ 'RLIT', Save_RLIT, Load_RLIT, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _road_light_chunk_handlers(road_light_chunk_handlers);
