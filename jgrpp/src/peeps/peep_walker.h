/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_walker.h Walkers on the map: figures drawn on this client along the walks running now and at the bus stops (DESIGN.md Walkers on the map).
 * Nothing here is game state: the walk lists, the sample and the figures are never saved, digested or read by the game.
 */

#ifndef PEEPS_PEEP_WALKER_H
#define PEEPS_PEEP_WALKER_H

#include "../station_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"

#include <optional>
#include <vector>

struct DrawPixelInfo;
struct TileInfo;
struct Viewport;

/** Where a figure stands, in world coordinates. */
struct WalkerSpot {
	int32_t x;
	int32_t y;
	int32_t z;
};

/** The ends of a walk and what traces the way between them. */
struct WalkerWay {
	TileIndex from;  ///< The walk's start, its end away from the stop for a zone walk.
	TileIndex to;    ///< The walk's end, the stop's sign for a zone walk.
	StationID stop;  ///< The stop whose zone it walks, invalid for a walk with no stop.
	uint8_t tiles;   ///< The longest walk with no stop it can be.
	bool to_stop;    ///< A zone walk to the stop, else away from it.

	bool operator==(const WalkerWay &) const = default;
};

/** Lists @p peep's walk along @p stop's walk zone, between the stop and @p distant, which WakeAfter has just timed. */
void NoteWalkerZoneWalk(uint32_t peep, StationID stop, TileIndex distant, bool to_stop);
/** Lists @p peep's walk with no stop from @p from to @p to within @p tiles, which WakeAfter has just timed. */
void NoteWalkerPlaceWalk(uint32_t peep, TileIndex from, TileIndex to, uint tiles);
/** Lists @p peep's step, drawn over the van's halt after the game put it in, between the van @p van halted at @p stop and @p door: its house, or @p stop itself for the kerb it waited at. @p into is set for a step into the van. */
void NoteWalkerVanStep(uint32_t peep, VehicleID van, TileIndex stop, TileIndex door, bool into);
/** Starts the walk @p peep set off on this tick at the side of the van @p van, which set it down. */
void NoteWalkerFromVan(uint32_t peep, VehicleID van);
/** @p peep waits at the van stop @p stop for its van, standing where its walk there ended. */
void NoteWalkerVanWait(uint32_t peep, TileIndex stop);
/** Lists @p peep's sit at the eatery @p place, a breakfast, tapas or lunch which WakeAfter has just timed. */
void NoteWalkerSit(uint32_t peep, TileIndex place);
/** @p v stopped at a station. The kerb a bus stops by is where the peeps for its next stop wait. */
void NoteWalkerBus(const Vehicle *v);
/** Lists @p count walks spread along the way from the place on @p from to the place on @p to, for a shot of walkers. Returns the way's half tiles, 0 for no way, nothing while no walkers are drawn. */
std::optional<uint> StageWalkers(TileIndex from, TileIndex to, uint count);
void UpdateWalkers();
void ViewportAddWalkers(const DrawPixelInfo *dpi);
/** Draws the figures seated on @p ti's terrace as children of the eatery's building sprite, so they sort with the building it stands in. */
void DrawWalkerSeats(const TileInfo *ti);
void ClearWalkers();
/** Where @p peep's figure walks, stands or sits now, when one is sampled: always for a walking peep with an open person window. */
std::optional<WalkerSpot> WalkerSpotOf(uint32_t peep);
/** The walk @p peep is on now, or nothing when it is on none or the drawing keeps no list of walks. */
std::optional<WalkerWay> PeepWalkUnderWay(uint32_t peep);
/** The points a figure on @p way passes, its start first, none for a walk that cannot be traced. */
std::vector<WalkerSpot> TraceWalkerWay(const WalkerWay &way);
std::optional<uint32_t> WalkerPeepAt(const Viewport &vp, int x, int y);

/* Test console, in peep_test_console.cpp's 'peeps_walkers'. */
void PrintWalkerStats();
void ResetWalkerStats();
void BenchWalkers(uint redraws);
void PrintVisibleWalkers(uint limit);
void PrintCrowdKerbs();

#endif /* PEEPS_PEEP_WALKER_H */
