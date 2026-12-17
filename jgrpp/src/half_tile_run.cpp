/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file half_tile_run.cpp The walk along a run of half-tile track pieces. */

#include "stdafx.h"
#include "half_tile_run.h"
#include "map_func.h"
#include "track_func.h"

#include "safeguards.h"

/**
 * The tiles of a diagonal drag laid like half-tile rail: from @p start on @p track, each next piece on the other half-tile track of the tile
 * its track leads to, until @p end.
 * @param start The tile the drag began on.
 * @param track The half-tile track of its piece.
 * @param end The tile the drag ended on.
 * @return Each tile with its track in drag order, or nothing when @p end is not on that line.
 */
std::vector<std::pair<TileIndex, Track>> GetHalfTileRun(TileIndex start, Track track, TileIndex end)
{
	if (!IsHalfTileTrack(track)) return {};

	for (Trackdir dir : {TrackToTrackdir(track), ReverseTrackdir(TrackToTrackdir(track))}) {
		std::vector<std::pair<TileIndex, Track>> run;
		int x = TileX(start);
		int y = TileY(start);
		/* Each step brings a run that heads for the end one tile closer, by x or by y. */
		for (uint left = DistanceManhattan(start, end) + 1; ; left--) {
			const TileIndex tile = TileXY(x, y);
			run.emplace_back(tile, TrackdirToTrack(dir));
			if (tile == end) return run;
			if (DistanceManhattan(tile, end) >= left) break;

			const TileIndexDiffC step = TileIndexDiffCByDiagDir(TrackdirToExitdir(dir));
			x += step.x;
			y += step.y;
			if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) break;
			dir = NextTrackdir(dir);
		}
	}
	return {};
}
