/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file islands.h The land pass's island groups, out of bridge reach (DESIGN.md World generation). */

#ifndef WORLDGEN_ISLANDS_H
#define WORLDGEN_ISLANDS_H

#include "field.h"

#include <functional>
#include <vector>

namespace worldgen {

/** One rounded part of an island's outline: stretched along an axis, with a wavy shore, bays and headlands. */
struct IslandLobe {
	float x;                     ///< Centre, from the island's centre.
	float y;
	float radius;                ///< Mean shore distance before stretching.
	float axis;                  ///< Heading of the long axis, in radians.
	float stretch;               ///< Long axis over the mean radius, 1 for a round lobe.
	std::array<float, 5> amp;    ///< Shore wave sizes, 2 to 6 waves round the lobe.
	std::array<float, 5> phase;
	std::array<float, 3> cape;   ///< Bump sizes at each cape angle: below 0 a bay, above 0 a headland.
	std::array<float, 3> cape_at;
	std::array<float, 3> cape_width;

	float Inland(float dx, float dy) const;
	float Reach(float slack) const;
};

/** One island: a few lobes blended into one outline, and an irregular hill if it is the group's main island. */
struct Island {
	float x;
	float y;
	float radius;                ///< The first lobe's mean shore distance.
	std::vector<IslandLobe> lobes;
	std::array<float, 4> wave_x; ///< Shore noise: a few plane waves across the island, in cycles per cell.
	std::array<float, 4> wave_y;
	std::array<float, 4> wave_phase;
	float hill_x;
	float hill_y;
	float hill_radius;
	float hill_axis;
	float hill_stretch;
	float hill_second;           ///< Cells along the hill's axis to its lower second summit.
	float hill_height;           ///< Levels the hill climbs above the lowland, 0 on an islet.

	float Noise(float x, float y) const;
	float Inland(float x, float y) const;
	float ShoreAlong(float dx, float dy) const;
	float MaxRadius() const;
};

/** A main island with its islets, which every bridge falls short of from the mainland and the other groups. */
struct IslandGroup {
	float x;
	float y;
	float reach;                 ///< Farthest shore from the centre.
	Side side;                   ///< Map side whose sea holds the group.
	std::vector<Island> islands; ///< The main island first.
};

/** The groups the sea stage clears water round, and those the knob asked for. */
struct IslandPlan {
	int wanted = 0;
	int relaid = 0;              ///< Groups laid again for falling below the land floor.
	std::vector<IslandGroup> groups;
};

/** Cells of water a group keeps to the mainland and the other groups: one longer than any bridge, and margin for the shore tiles on each side. */
int IslandGap();
void VisitIslandCells(const std::vector<IslandGroup> &groups, int w, int h, const std::function<void(int x, int y, size_t group, const Island &island, float inland)> &visit);
IslandPlan PlanIslands(const LandField &field, const std::vector<Side> &sides);
std::vector<int16_t> RaiseIslands(LandField &field, const std::vector<IslandGroup> &groups, const Grid &meander);
int CountIslandBridges(const LandField &field, const std::vector<int16_t> &owner, const std::vector<uint8_t> &height);

} // namespace worldgen

#endif /* WORLDGEN_ISLANDS_H */
