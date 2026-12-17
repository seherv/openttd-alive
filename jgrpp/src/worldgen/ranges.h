/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ranges.h The land pass's ranges stage: ridges, plains and valleys (DESIGN.md World generation). */

#ifndef WORLDGEN_RANGES_H
#define WORLDGEN_RANGES_H

#include "field.h"

namespace worldgen {

/** The valley paths the rivers stage lays its rivers along. */
struct Valleys {
	std::vector<int32_t> parent;  ///< Each cell's next cell on its cheapest path to the sea, -1 on the sea or unreached.
	std::vector<int32_t> sources; ///< Cells where a valley starts, each reaching the sea.
	std::vector<int32_t> wide_heads; ///< Plains sources whose valley holds a main river from its head down.
	std::vector<int32_t> stream_heads; ///< Plains sources whose valley holds only a stream.
};

/** What the ranges stage built. */
struct RangeReport {
	int wanted = 0;    ///< Ranges the knob asked for.
	int ranges = 0;    ///< Ranges that fit.
	int passes = 0;
	std::vector<std::pair<int, int>> pass_cells; ///< Each pass's saddle, where a mountain village goes.
	Valleys valleys;
};

RangeReport ShapeRanges(LandField &field, const Grid &meander);

} // namespace worldgen

#endif /* WORLDGEN_RANGES_H */
