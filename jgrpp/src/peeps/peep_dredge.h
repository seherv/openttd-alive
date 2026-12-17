/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_dredge.h Dredging: a company digs plain water to a target depth at once, for a price per metre and tile (docs/design/water-depth.md Round 3). */

#ifndef PEEPS_PEEP_DREDGE_H
#define PEEPS_PEEP_DREDGE_H

#include "../company_type.h"
#include "../economy_type.h"
#include "../tile_type.h"

#include <array>
#include <cstdint>

/** Targets go in steps of this many decimetres. */
static constexpr uint8_t DREDGE_TARGET_STEP = 5;
/** The deepest target, the big tanker's 14 m loaded draft plus the 0.5 m under its keel. */
static constexpr uint8_t DREDGE_TARGET_MAX = 145;

/** The plain water of an area a company can dig, counted by depth, so every target prices from one walk of the area. */
struct PeepDredgeCounts {
	std::array<uint32_t, DREDGE_TARGET_MAX> tiles{}; ///< Tiles shallower than the deepest target, by their depth in decimetres.
	uint8_t shallowest = UINT8_MAX; ///< The depth of the shallowest tile counted, #UINT8_MAX with none.
	bool water = false;             ///< The area holds plain water, dug or not.
	TileIndex foreign = INVALID_TILE; ///< A canal of another company in the area, which the company cannot dig.
};

bool IsDredgeTarget(uint target);
PeepDredgeCounts CountDredgeArea(CompanyID company, TileIndex start, TileIndex end);
uint PeepDredgeTiles(const PeepDredgeCounts &counts, uint8_t target);
Money PeepDredgeAreaPrice(const PeepDredgeCounts &counts, uint8_t target);
uint8_t PeepCompanyShipsNeed(CompanyID company);

#endif /* PEEPS_PEEP_DREDGE_H */
