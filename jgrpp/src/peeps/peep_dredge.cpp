/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_dredge.cpp Dredging: a company digs plain water to a target depth at once, for a price per metre and tile (docs/design/water-depth.md Round 3). */

#include "../stdafx.h"
#include "peep_dredge.h"
#include "peep_dredge_cmd.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../ship.h"
#include "../ship_depth.h"
#include "../tilearea_type.h"
#include "../water_depth.h"
#include "../water_map.h"
#include "../table/strings.h"

#include <optional>

#include "../safeguards.h"

/** A canal is dug this many decimetres deep, so a decimetre dredged costs this share of a canal tile. */
static constexpr uint CANAL_DEPTH_DM = 40;

bool IsDredgeTarget(uint target)
{
	return target != 0 && target % DREDGE_TARGET_STEP == 0 && target <= DREDGE_TARGET_MAX;
}

/** The price of digging @p decimetres, summed over the tiles dug, a quarter of a canal tile for each metre. */
static Money PeepDredgePrice(uint64_t decimetres)
{
	const Money per_canal = _price[Price::BuildCanal] * static_cast<int64_t>(decimetres);
	return per_canal / CANAL_DEPTH_DM;
}

/** Whether @p tile is a canal of a company other than @p company, which only its owner digs. A canal of nobody's is free to dig. */
static bool IsForeignCanal(CompanyID company, TileIndex tile)
{
	if (!IsCanal(tile)) return false;
	const Owner owner = GetTileOwner(tile);
	return owner != OWNER_NONE && owner != company;
}

/** The depth of @p tile when @p company can dig it deeper: plain sea, canal or river shallower than the deepest target. */
static std::optional<uint8_t> DiggableDepth(CompanyID company, TileIndex tile)
{
	if (!IsWaterTile(tile) || IsForeignCanal(company, tile)) return std::nullopt;
	const uint8_t depth = GetWaterDepth(tile);
	if (depth >= DREDGE_TARGET_MAX) return std::nullopt;
	return depth;
}

PeepDredgeCounts CountDredgeArea(CompanyID company, TileIndex start, TileIndex end)
{
	PeepDredgeCounts counts;
	for (const TileIndex tile : OrthogonalTileArea(start, end)) {
		if (!IsWaterTile(tile)) continue;
		counts.water = true;
		if (IsForeignCanal(company, tile)) {
			counts.foreign = tile;
			continue;
		}
		const std::optional<uint8_t> depth = DiggableDepth(company, tile);
		if (!depth.has_value()) continue;
		counts.tiles[*depth]++;
		counts.shallowest = std::min(counts.shallowest, *depth);
	}
	return counts;
}

/** The tiles of @p counts that @p target digs, those shallower than it. */
uint PeepDredgeTiles(const PeepDredgeCounts &counts, uint8_t target)
{
	uint tiles = 0;
	for (uint depth = counts.shallowest; depth < target && depth < counts.tiles.size(); depth++) tiles += counts.tiles[depth];
	return tiles;
}

/**
 * What digging the tiles of @p counts to @p target costs, the price #CmdDredgeWater charges and the depth list shows.
 * It prices all the decimetres at once, so the list's round figures stay round.
 */
Money PeepDredgeAreaPrice(const PeepDredgeCounts &counts, uint8_t target)
{
	uint64_t decimetres = 0;
	for (uint depth = counts.shallowest; depth < target && depth < counts.tiles.size(); depth++) {
		decimetres += static_cast<uint64_t>(target - depth) * counts.tiles[depth];
	}
	return PeepDredgePrice(decimetres);
}

/** The water the deepest loaded ship of @p company needs in decimetres, its loaded draft plus the 0.5 m under its keel, 0 with no ship. */
uint8_t PeepCompanyShipsNeed(CompanyID company)
{
	uint8_t need = 0;
	for (const Ship *v : Ship::Iterate()) {
		if (v->owner != company || v->IsCompanyVan()) continue;
		need = std::max(need, ShipEngineDepthNeed(v->engine_type));
	}
	return need;
}

/**
 * Dig the plain water in an area that is shallower than a target to that target at once, for each metre on each tile a
 * quarter of a canal tile's price. Test and execution charge the same, so the estimate is the charge.
 * @param flags Type of operation.
 * @param tile End tile of the area.
 * @param start_tile Start tile of the area.
 * @param target Depth to dig to in decimetres, a multiple of #DREDGE_TARGET_STEP up to #DREDGE_TARGET_MAX.
 * @return The price, or why no tile in the area is dug.
 */
CommandCost CmdDredgeWater(DoCommandFlags flags, TileIndex tile, TileIndex start_tile, uint8_t target)
{
	if (start_tile >= Map::Size() || !IsDredgeTarget(target)) return CMD_ERROR;
	Company *c = Company::GetIfValid(_current_company);
	if (c == nullptr) return CMD_ERROR;

	const PeepDredgeCounts counts = CountDredgeArea(_current_company, start_tile, tile);
	if (!counts.water) return CommandCost(STR_ERROR_DREDGE_PLAIN_WATER_ONLY);
	const uint tiles = PeepDredgeTiles(counts, target);
	if (tiles == 0) {
		if (counts.foreign != INVALID_TILE) return CheckTileOwnership(counts.foreign);
		return CommandCost(STR_ERROR_DREDGE_ALREADY_DEEP);
	}
	/* Each tile dug counts once against the terraform limit, as one corner raised or lowered does. */
	if (GB(c->terraform_limit, 16, 16) < tiles) return CommandCost(STR_ERROR_TERRAFORM_LIMIT_REACHED);

	const CommandCost cost(ExpensesType::Construction, PeepDredgeAreaPrice(counts, target));
	if (!flags.Test(DoCommandFlag::Execute)) return cost;
	for (const TileIndex t : OrthogonalTileArea(start_tile, tile)) {
		const std::optional<uint8_t> depth = DiggableDepth(_current_company, t);
		if (depth.has_value() && *depth < target) ChangeWaterDepth(t, target);
	}
	c->terraform_limit -= tiles << 16;
	/* Deeper water can only lift a cap, so each capped ship loading works its cap out again at its next loading step. */
	for (Ship *v : Ship::IterateFrontOnly()) {
		if (v->load_cap_need != 0 && v->current_order.IsType(OT_LOADING)) v->load_cap_stale = true;
	}
	return cost;
}
