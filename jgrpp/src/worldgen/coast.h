/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file coast.h The land pass's sea stage: sea sides, coast, sea arms and lakes (DESIGN.md World generation). */

#ifndef WORLDGEN_COAST_H
#define WORLDGEN_COAST_H

#include "islands.h"

namespace worldgen {

/** What the sea stage drew. */
struct SeaReport {
	int arms = 0;
	int mountain_lakes = 0;  ///< Lakes kept in mountain basins.
	int plains_lakes = 0;    ///< Big lakes kept on the plains.
	int filled = 0;          ///< TGP's lakes and ponds filled to the land round them.
	float sea_share = 0;     ///< Share of the map under sea, islands' water included.
};

std::vector<Side> PickSeaSides(const LandField &field);
SeaReport ShapeSea(LandField &field, const std::vector<Side> &sides, const std::vector<IslandGroup> &groups, const Grid &meander);

} // namespace worldgen

#endif /* WORLDGEN_COAST_H */
