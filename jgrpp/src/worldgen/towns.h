/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file towns.h Towns placed by the land the pass shaped (DESIGN.md Town generation). */

#ifndef WORLDGEN_TOWNS_H
#define WORLDGEN_TOWNS_H

#include "../tile_type.h"

#include <functional>
#include <string_view>
#include <utility>
#include <vector>

/** The place a planned town stands in, which sets its tier. */
enum class SettlementKind : uint8_t {
	Port,   ///< At a bay or a river mouth.
	Plain,  ///< Out on a plain.
	River,  ///< On a main river's bank.
	Coast,  ///< On the coast away from the best bays.
	Valley, ///< Beside a stream or a river in the hills.
	Pass,   ///< At a range's pass.
	Island, ///< On an island group.
	Land,   ///< Any flat land, once the places above run short.
	End,
};

/** The size pyramid's steps. */
enum class SettlementTier : uint8_t {
	City,
	Town,
	Village,
};

/** A town the plan founded, and the residents it grows to before the game starts. */
struct PlannedTown {
	TileIndex tile;
	SettlementKind kind;
	SettlementTier tier;
	uint32_t target;
};

/** What founding a town near a site came to. */
struct Founding {
	TileIndex tile; ///< The town's tile, INVALID_TILE when none fits near the site.
	bool stop;      ///< No town can be founded anywhere, as the pool or the names ran out.
};

/** Founds a town of @p tier at a tile near @p site that suits @p kind. */
using FoundTownNear = std::function<Founding(TileIndex site, SettlementKind kind, SettlementTier tier)>;

bool HasTownPlan();
std::vector<PlannedTown> FoundPlannedTowns(const FoundTownNear &found);
uint8_t CoastDepthNear(TileIndex centre, int reach);
void ClearTownPlan();
std::string_view SettlementKindName(SettlementKind kind);

namespace worldgen {

struct LandField;

void PlanTownSites(const LandField &field, const std::vector<uint8_t> &height, const std::vector<int16_t> &owner, const std::vector<std::pair<int, int>> &passes);

} // namespace worldgen

#endif /* WORLDGEN_TOWNS_H */
