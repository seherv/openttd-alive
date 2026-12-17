/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file tile_trial.cpp Tiles written for a ghost and put back (docs/ui/road-drag-ghost.md). */

#include "stdafx.h"
#include "tile_trial.h"

#include "tile_map.h"

#include <ranges>

#include "safeguards.h"

TileTrial::TileTrial() : walk_marking(_walk_zone_marking)
{
	/* Every write is put back, so no walk zone is due a mark. */
	_walk_zone_marking = false;
}

TileTrial::~TileTrial()
{
	/* The last save first, so a tile saved twice ends as it began. */
	for (const SavedTile &kept : this->saved | std::views::reverse) {
		_m[kept.tile] = kept.m;
		_me[kept.tile] = kept.me;
	}
	_walk_zone_marking = this->walk_marking;
}
