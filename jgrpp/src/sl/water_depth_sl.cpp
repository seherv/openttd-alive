/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file water_depth_sl.cpp Save and load each tile's water depth (WDEP chunk, DESIGN.md Water depth). */

#include "../stdafx.h"
#include "../map_func.h"
#include "../water_depth.h"
#include "saveload.h"
#include "saveload_buffer.h"

#include "../safeguards.h"

static void Save_WDEP()
{
	const uint32_t size = Map::Size();
	SlSetLength(size);
	const uint8_t *depth = _water_depth.get();
	MemoryDumper::GetCurrent()->WriteBytesFromHandler(size, [&]() -> uint8_t {
		return *depth++;
	});
}

/* A save without the chunk keeps every tile at full depth from the map's allocation, so its ships sail as before. */
static void Load_WDEP()
{
	if (SlGetFieldLength() != Map::Size()) SlErrorCorrupt("WDEP length mismatch");
	uint8_t *depth = _water_depth.get();
	ReadBuffer::GetCurrent()->ReadBytesToHandler(Map::Size(), [&](uint8_t val) {
		*depth++ = val;
	});
}

static const ChunkHandler water_depth_chunk_handlers[] = {
	{ 'WDEP', Save_WDEP, Load_WDEP, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _water_depth_chunk_handlers(water_depth_chunk_handlers);
