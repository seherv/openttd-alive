/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_power_pass.h The daily power pass's two steps on plain numbers, so the demand tests run them on made-up stations (DESIGN.md Where a need
 * goes, Power pass). Every amount is kilograms of coal a peep day.
 */

#ifndef PEEP_POWER_PASS_H
#define PEEP_POWER_PASS_H

#include "peep.h"
#include "../industry_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/**
 * The coal the hourly pass's suppliers send the power stations, kept for the power pass of the same tick (DESIGN.md Where a need goes, Coal pools).
 * A supplier shared by several power stations is one pool they all draw from.
 */
struct PeepCoalPools {
	std::vector<uint64_t> parts;                                  ///< Each supplier's key less what its other takers but plants take first, in 65536ths of a unit a peep day.
	btree::btree_map<IndustryID, std::vector<uint32_t>> stations; ///< Each power station's pools, in supplier order.
};

/** A power station at the pass. */
struct PowerPassStation {
	std::vector<uint32_t> pools{}; ///< The coal pools its suppliers fill, indices into the pass's pools.
	uint64_t left = 0;      ///< Coal its stock and credit hold, which the handout spends.
	uint16_t output = PEEP_OUTPUT_ONE; ///< Its crew's output share, in #PEEP_OUTPUT_ONE parts.
	uint64_t keep_days = 0; ///< Days of its growth want the founding round leaves it.
	uint64_t unit = 0;      ///< Kilograms in a unit of its coal, which the founding round also leaves.
};

/** A town's need at the pass, the residents' past its founding size and the founding residents'. */
struct PowerPassTown {
	uint32_t growth = 0;
	uint32_t founding = 0;
};

/** A town and a station it draws from. The pass lists them nearest first, so a town's first pair is its nearest station. */
struct PowerPassPair {
	size_t town;
	size_t station;
};

/** What a town wants and got at a station, by round. */
struct PowerPassShare {
	uint32_t growth_want = 0;
	uint32_t founding_want = 0;
	uint32_t growth_got = 0;
	uint32_t founding_got = 0;
};

std::vector<PowerPassShare> SplitPowerWant(std::span<const PowerPassStation> stations, std::vector<uint64_t> pools, std::span<const PowerPassTown> towns, std::span<const PowerPassPair> pairs);
void HandOutPower(std::span<PowerPassStation> stations, std::span<const PowerPassTown> towns, std::span<const PowerPassPair> pairs, std::span<PowerPassShare> shares);

#endif /* PEEP_POWER_PASS_H */
