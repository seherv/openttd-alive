/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_ghost.h A drag of the airport toolbar, as a build command and as the ghost it shows while held (docs/ui/road-drag-ghost.md). */

#ifndef AIRPORT_GHOST_H
#define AIRPORT_GHOST_H

#include "direction_type.h"
#include "station_type.h"
#include "tile_type.h"
#include "track_type.h"

/** A drag of the airport toolbar's piece tools, as the build command it posts on mouse up. */
struct AirportDrag {
	TileIndex start = INVALID_TILE;
	TileIndex end = INVALID_TILE;
	AirportPiece kind = AirportPiece::Runway;
	DiagDirection dir = DiagDirection::Invalid; ///< The piece's direction, or INVALID to let the game pick.
	Track track = INVALID_TRACK;                ///< The half-tile track of a diagonal run's first piece, else INVALID_TRACK.
	bool adjacent = false;                      ///< Whether Ctrl is held, so the pieces join nothing they only lie beside.

	bool operator==(const AirportDrag &) const = default;
};

#endif /* AIRPORT_GHOST_H */
