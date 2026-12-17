/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_walk_sl.cpp Saving and loading the walk zones and their pending marks (WALK chunk). */

#include "../stdafx.h"
#include "../peeps/peep_walk.h"
#include "../map_func.h"
#include "../station_base.h"
#include "saveload.h"

#include "../safeguards.h"

/** The ready flag and the counts of zones, marked tiles and marked stations. */
static constexpr size_t WALK_HEADER_BYTES = 1 + 4 + 4 + 4;
/** A zone's station, box corner and size, before its byte per box tile. */
static constexpr size_t WALK_ZONE_BYTES = 2 + 4 + 2 + 2;

static void Save_WALK()
{
	size_t bytes = WALK_HEADER_BYTES + _walk_zones.marked_tiles.size() * 4 + _walk_zones.marked_stations.size() * 2;
	for (const auto &[station, zone] : _walk_zones.zones) bytes += WALK_ZONE_BYTES + zone.halves.size();
	SlSetLength(bytes);
	SlWriteByte(_walk_zones.ready ? 1 : 0);
	SlWriteUint32(static_cast<uint32_t>(_walk_zones.zones.size()));
	SlWriteUint32(static_cast<uint32_t>(_walk_zones.marked_tiles.size()));
	SlWriteUint32(static_cast<uint32_t>(_walk_zones.marked_stations.size()));
	for (const auto &[station, zone] : _walk_zones.zones) {
		SlWriteUint16(station.base());
		SlWriteUint32(zone.area.tile.base());
		SlWriteUint16(zone.area.w);
		SlWriteUint16(zone.area.h);
		SlCopyBytesWrite(zone.halves.data(), zone.halves.size());
	}
	for (TileIndex tile : _walk_zones.marked_tiles) SlWriteUint32(tile.base());
	for (StationID station : _walk_zones.marked_stations) SlWriteUint16(station.base());
}

static void Load_WALK()
{
	ClearWalkZones();
	size_t left = SlGetFieldLength();
	if (left < WALK_HEADER_BYTES) SlErrorCorrupt("WALK chunk too short");
	left -= WALK_HEADER_BYTES;
	_walk_zones.ready = SlReadByte() != 0;
	const uint32_t zones = SlReadUint32();
	const uint32_t marked_tiles = SlReadUint32();
	const uint32_t marked_stations = SlReadUint32();
	for (uint32_t n = 0; n < zones; n++) {
		if (left < WALK_ZONE_BYTES) SlErrorCorrupt("WALK zone cut short");
		left -= WALK_ZONE_BYTES;
		const StationID station{SlReadUint16()};
		const TileIndex tile{SlReadUint32()};
		const uint16_t w = SlReadUint16();
		const uint16_t h = SlReadUint16();
		const size_t size = static_cast<size_t>(w) * h;
		if (!Station::IsValidID(station) || tile >= Map::Size() || w == 0 || h == 0 || TileX(tile) + w > Map::SizeX() || TileY(tile) + h > Map::SizeY() || size > left) {
			SlErrorCorrupt("WALK zone out of range");
		}
		left -= size;
		WalkZone &zone = _walk_zones.zones[station];
		zone.area = TileArea(tile, w, h);
		zone.halves.resize(size);
		SlCopyBytesRead(zone.halves.data(), size);
	}
	if (left != static_cast<size_t>(marked_tiles) * 4 + static_cast<size_t>(marked_stations) * 2) SlErrorCorrupt("WALK length mismatch");
	_walk_zones.marked_tiles.reserve(marked_tiles);
	for (uint32_t n = 0; n < marked_tiles; n++) _walk_zones.marked_tiles.emplace_back(SlReadUint32());
	_walk_zones.marked_stations.reserve(marked_stations);
	for (uint32_t n = 0; n < marked_stations; n++) _walk_zones.marked_stations.emplace_back(SlReadUint16());
	RebuildWalkIndex();
}

static const ChunkHandler walk_zone_chunk_handlers[] = {
	{ 'WALK', Save_WALK, Load_WALK, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _walk_zone_chunk_handlers(walk_zone_chunk_handlers);
