/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file tile_trial.h Tiles written for a ghost and put back (docs/ui/road-drag-ghost.md). */

#ifndef TILE_TRIAL_H
#define TILE_TRIAL_H

#include "map_func.h"
#include "tile_type.h"

#include <vector>

/** Writes to the map that last as long as this object, so a drawer can show what a tool would build. Its destructor puts every kept tile back. */
class TileTrial {
public:
	TileTrial();
	~TileTrial();
	TileTrial(const TileTrial &) = delete;
	TileTrial &operator=(const TileTrial &) = delete;

	/** Saves @p tile. Call it before the first write to the tile. */
	void Keep(TileIndex tile) { this->saved.push_back({tile, _m[tile], _me[tile]}); }

private:
	struct SavedTile {
		TileIndex tile;
		Tile m;
		TileExtended me;
	};
	std::vector<SavedTile> saved;
	bool walk_marking; ///< _walk_zone_marking as the trial found it.
};

#endif /* TILE_TRIAL_H */
