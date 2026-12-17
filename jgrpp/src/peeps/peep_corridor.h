/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_corridor.h Corridor orders: a company pays a town to rehouse the people of houses and clear them into its land (DESIGN.md Corridor deal). */

#ifndef PEEP_CORRIDOR_H
#define PEEP_CORRIDOR_H

#include "../command_type.h"
#include "../company_type.h"
#include "../industry_fields.h"
#include "../money_type.h"
#include "../tile_type.h"
#include "../town_type.h"

#include <span>
#include <utility>
#include <vector>

CommandCost BuyPeepCorridorHouse(DoCommandFlags flags, TileIndex tile, Money land);
bool IsPeepCorridorHouse(TileIndex tile);
/**
 * Whether the house on @p tile is a finished workplace nobody lives in, outside any order. Buy land on it is a plain bulldoze, since nobody gets
 * rehoused and its jobs go.
 */
bool IsPeepCorridorWorkplace(TileIndex tile);

DEF_CMD_TUPLE_NT(Commands::CancelCorridor, CmdCancelCorridor, {}, CommandType::LandscapeConstruction, CmdDataT<TownID>)

/** One running order of a town, as its window row shows it. */
struct PeepCorridorRow {
	CompanyID company;
	uint cleared;   ///< Homes the town cleared so far.
	uint homes;     ///< Homes in the order, cleared or not.
	uint residents; ///< People still to rehouse.
	Money refund;   ///< What cancelling gives back: the price of the homes not cleared yet.
	bool waits;     ///< The town is not growing, so nobody gets rehoused.
};
std::vector<PeepCorridorRow> PeepCorridorRows(TownID town);

/** What a Buy land drag would order of one town, for the drag tooltip. */
struct PeepCorridorEstimate {
	TownID town;
	uint homes;   ///< Houses in the drag that join the order.
	uint at_once; ///< Houses in the drag with nobody in them, cleared at once.
	uint people;  ///< Residents of the homes that join the order.
	Money price;  ///< What the company pays for both kinds of house.
	uint months;  ///< About how long until the town cleared them all.
	bool waits;   ///< The town is not growing.
};

/** What a Buy land drag would buy: each town's houses, the open land around them, and what each farm loses, priced apart from its land. */
struct PeepCorridorDrag {
	std::vector<PeepCorridorEstimate> towns;
	uint open_tiles = 0;
	Money open_price = 0;
	std::vector<FarmDragLoss> farms;
};
PeepCorridorDrag EstimatePeepCorridor(TileIndex start, TileIndex end, bool diagonal, CompanyID company);

std::span<const std::pair<TileIndex, CompanyID>> PeepCorridorTiles();

#endif /* PEEP_CORRIDOR_H */
