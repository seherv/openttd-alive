/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file land_pass.h The land pass over TGP's height (DESIGN.md World generation). */

#ifndef WORLDGEN_LAND_PASS_H
#define WORLDGEN_LAND_PASS_H

/** Settings value of game_creation.mountain_ranges. */
enum MountainRanges : uint8_t {
	MR_NONE,
	MR_FEW,
	MR_NORMAL,
	MR_MANY,
	MR_END,
};

/** Settings value of game_creation.plains_share. */
enum PlainsShare : uint8_t {
	PS_SMALL,
	PS_NORMAL,
	PS_LARGE,
	PS_END,
};

/** Settings value of game_creation.island_groups. */
enum IslandGroups : uint8_t {
	IG_NONE,
	IG_FEW,
	IG_NORMAL,
	IG_MANY,
	IG_END,
};

/** Settings value of game_creation.river_width, a main river's width in tiles less 2. */
enum RiverWidth : uint8_t {
	RW_NARROW,
	RW_NORMAL,
	RW_WIDE,
	RW_END,
};

/** Settings value of game_creation.lake_amount. */
enum LakeAmount : uint8_t {
	LA_NONE,
	LA_FEW,
	LA_NORMAL,
	LA_END,
};

void ResetLandPass();
bool LandPassFits(uint64_t tiles);
bool LandPassRuns(uint8_t mode);
void RunLandPass();
bool PlaceLandPassRivers();

#endif /* WORLDGEN_LAND_PASS_H */
