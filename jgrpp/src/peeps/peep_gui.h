/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_gui.h The Needs window, the power and growth lines of the town window, the land info tool's lines on an empty home, and the staff line of a depot or HQ. */

#ifndef PEEPS_PEEP_GUI_H
#define PEEPS_PEEP_GUI_H

#include "peep.h"
#include "../core/geometry_type.hpp"
#include "../strings_type.h"

#include <span>
#include <string>
#include <vector>

std::string PeepCauseText(TownID town, std::span<const PeepRideKind> kinds);
std::string PeepMissReasonText(PeepMiss miss, uint count, const std::string &place);
std::string PeepGrowthCauseText(const Town *town);
std::string PeepGrowthMoveText(const Town *town);
std::vector<std::string> PeepEmptyHomeLines(const Town *town, TileIndex north);
const Station *PeepStoreStop(TileIndex tile);
std::string PeepStopName(const Station *st, TownID home);
std::string PeepAwayPlace(const Town *town, TileIndex tile);
std::string PeepStorePlace(const Town *town, TileIndex tile);

/** The town window's Power row, and the line under it that gives the coal got of what the town needs a day while it is short. */
struct PeepPowerLines {
	std::string row;
	std::string shortfall; ///< Blank while the town gets all it needs, or needs none.
};
PeepPowerLines PeepTownPowerLines(const Town *town);

/** A row of the Needs window's Groceries list: where the grocery stands, and what its shelves hold. */
struct PeepGroceryRow {
	TileIndex tile; ///< The grocery's work tile, which a click on the row scrolls to.
	std::string place;
	std::string shelves;
};
std::vector<PeepGroceryRow> PeepGroceryRows(const Town *town);
/** A row of the Needs window's Restaurants list. */
struct PeepRestaurantRow {
	TileIndex tile; ///< The restaurant's work tile, which a click on the row scrolls to.
	std::string place;
	std::string menu;
	std::string state;
};
std::vector<PeepRestaurantRow> PeepRestaurantRows(const Town *town);
void ShowTownPeopleWindow(TownID town);
void DrawPeepStaff(const Rect &r, StringID count, StringID split, StringID split_starting, const PeepStaffView &view);
void DrawPeepShifts(const Rect &r, std::span<const PeepShiftFill> shifts);
int PeepShiftsWidth(std::span<const PeepShiftFill> shifts);
EncodedString PeepStaffTooltip(EncodedString tooltip, const PeepStaffView &view);

/** A figure a day in #PEEP_PACE_ONE parts as whole units of the cargo, to the nearest one. */
inline uint64_t PeepPaceUnits(uint64_t pace)
{
	return (pace + PEEP_PACE_ONE / 2) / PEEP_PACE_ONE;
}

/** A need a day in #PEEP_PACE_ONE parts as whole units, at least one, so a small need never reads as none. */
inline uint64_t PeepNeedUnits(uint64_t need)
{
	return std::max<uint64_t>(1, PeepPaceUnits(need));
}

/** All nines with as many digits as @p biggest and at least as many as @p least, so a window sized to it holds the figure as it changes. */
inline uint64_t PeepAllNines(uint64_t biggest, uint64_t least)
{
	uint64_t widest = least;
	while (widest < biggest) widest = widest * 10 + 9;
	return widest;
}

#endif /* PEEPS_PEEP_GUI_H */
