/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_wind_sl.cpp Save and load the wind that modular airports' runways are used into (AWND chunk). */

#include "../stdafx.h"
#include "../airport_modular.h"
#include "../direction_func.h"
#include "saveload.h"

#include "../safeguards.h"

/** Where the wind blows from and the ticks until it turns. */
static constexpr size_t AWND_BYTES = 1 + 4;

static void Save_AWND()
{
	SlSetLength(AWND_BYTES);
	SlWriteByte(to_underlying(_airport_wind.from));
	SlWriteUint32(_airport_wind.ticks_left);
}

/* A save without peeps has no chunk, so its wind stays as a new game's and turns on the first tick. */
static void Load_AWND()
{
	if (SlGetFieldLength() != AWND_BYTES) SlErrorCorrupt("AWND length mismatch");

	const Direction from = static_cast<Direction>(SlReadByte());
	const uint32_t ticks_left = SlReadUint32();
	if (!IsValidDirection(from)) SlErrorCorrupt("AWND direction out of range");

	/* The planes' saved aims already fit this wind, so they are not told that it turned. */
	_airport_wind.from = from;
	_airport_wind.ticks_left = ticks_left;
}

static const ChunkHandler airport_wind_chunk_handlers[] = {
	{ 'AWND', Save_AWND, Load_AWND, nullptr, nullptr, ChunkType::Riff },
};

extern const ChunkHandlerTable _airport_wind_chunk_handlers(airport_wind_chunk_handlers);
