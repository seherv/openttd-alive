/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_green_sl.cpp Saving and loading the town zones, green strips among them (GRNS chunk). */

#include "../stdafx.h"
#include "../peeps/peep_town.h"
#include "../map_func.h"
#include "../town.h"
#include "saveload.h"

#include "../safeguards.h"

/** A zone's town, kind, front, box corner and size. */
static constexpr size_t GRNS_ZONE_BYTES = 2 + 1 + 1 + 4 + 2 + 2;

static void Save_GRNS()
{
	SlSetLength(4 + _town_zones.size() * GRNS_ZONE_BYTES);
	SlWriteUint32(static_cast<uint32_t>(_town_zones.size()));
	for (const TownZone &zone : _town_zones) {
		SlWriteUint16(zone.town.base());
		SlWriteByte(to_underlying(zone.kind));
		SlWriteByte(to_underlying(zone.front));
		SlWriteUint32(zone.area.tile.base());
		SlWriteUint16(zone.area.w);
		SlWriteUint16(zone.area.h);
	}
}

static void Load_GRNS()
{
	ClearTownZones();
	const size_t length = SlGetFieldLength();
	if (length < 4) SlErrorCorrupt("GRNS chunk too short");
	const uint32_t count = SlReadUint32();
	if (length != 4 + static_cast<size_t>(count) * GRNS_ZONE_BYTES) SlErrorCorrupt("GRNS length mismatch");
	if (count >= UINT16_MAX) SlErrorCorrupt("GRNS too many zones");
	for (uint32_t n = 0; n < count; n++) {
		const TownID town{SlReadUint16()};
		const TownZoneKind kind = static_cast<TownZoneKind>(SlReadByte());
		const DiagDirection front = static_cast<DiagDirection>(SlReadByte());
		const TileIndex tile{SlReadUint32()};
		const uint16_t w = SlReadUint16();
		const uint16_t h = SlReadUint16();
		if (!Town::IsValidID(town) || kind == TownZoneKind::None || kind >= TownZoneKind::End || (front != DiagDirection::Invalid && !IsValidDiagDirection(front)) ||
				tile >= Map::Size() || w == 0 || h == 0 ||
				TileX(tile) + w > Map::SizeX() || TileY(tile) + h > Map::SizeY()) {
			SlErrorCorrupt("GRNS zone out of range");
		}
		const uint16_t across = front == DiagDirection::NE || front == DiagDirection::SW ? w : h;
		if (kind == TownZoneKind::Promenade && (!IsValidDiagDirection(front) || across != PROMENADE_DEPTH)) SlErrorCorrupt("GRNS promenade out of shape");
		AddTownZone({town, kind, TileArea(tile, w, h), front});
	}
}

static const ChunkHandler green_strip_chunk_handlers[] = {
	{ 'GRNS', Save_GRNS, Load_GRNS, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _green_strip_chunk_handlers(green_strip_chunk_handlers);
