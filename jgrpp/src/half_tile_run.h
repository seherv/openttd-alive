/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file half_tile_run.h The walk along a run of half-tile track pieces, which diagonal airport pieces and diagonal roads lay. */

#ifndef HALF_TILE_RUN_H
#define HALF_TILE_RUN_H

#include "tile_type.h"
#include "track_type.h"

#include <utility>
#include <vector>

/** Whether @p track is one of the four half-tile tracks, which a diagonal airport or road piece lies on. */
inline bool IsHalfTileTrack(Track track)
{
	return track >= TRACK_UPPER && track <= TRACK_RIGHT;
}

std::vector<std::pair<TileIndex, Track>> GetHalfTileRun(TileIndex start, Track track, TileIndex end);

#endif /* HALF_TILE_RUN_H */
