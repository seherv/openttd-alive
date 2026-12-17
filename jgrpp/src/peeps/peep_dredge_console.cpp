/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_dredge_console.cpp The hidden peeps_dredge test command: digs water through the dredging command and prints each company's money and limit. */

#include "../stdafx.h"
#include "peep_console.h"
#include "peep_dredge.h"
#include "peep_dredge_cmd.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../map_func.h"
#include "../tilearea_type.h"
#include "../water_depth.h"
#include "../water_map.h"

#include "../safeguards.h"

static std::string TileName(TileIndex tile)
{
	return tile == INVALID_TILE ? "-" : fmt::format("{}_{}", TileX(tile), TileY(tile));
}

static void PrintDredgeResult(std::string_view action, const CommandCost &estimate, CommandCost ret)
{
	if (ret.Succeeded()) {
		IConsolePrint(CC_INFO, "dredge,{},ok,estimate {},cost {}", action, estimate.GetCost(), ret.GetCost());
		return;
	}
	IConsolePrint(CC_ERROR, "dredge,{},error,{}", action, ErrorText(ret));
}

/** One line per company: its money, construction spending this year and terraform limit left in tiles. */
static void PrintDredging()
{
	for (const Company *c : Company::Iterate()) {
		const Money construction = c->yearly_expenses[0][ExpensesType::Construction];
		IConsolePrint(CC_INFO, "dredge,company,{},money {},construction {},limit {},ships need {}", c->index.base() + 1, static_cast<int64_t>(c->money),
				static_cast<int64_t>(construction), GB(c->terraform_limit, 16, 16), PeepCompanyShipsNeed(c->index));
	}
}

static bool ConPeepsDredge(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Dig water deeper through the dredging command as a company, and print each company's money and terraform limit. "
				"Usage: 'peeps_dredge <company> dig <x1> <y1> <x2> <y2> <dm>' | 'peeps_dredge <company> price <x1> <y1> <x2> <y2>' (each target's tiles and price, as the tool's list) | "
				"'peeps_dredge info' | 'peeps_dredge depth <x1> <y1> <x2> <y2>' (each tile's water depth in decimetres, - off plain water)");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "info") {
		PrintDredging();
		return true;
	}
	if (argv.size() == 6 && argv[1] == "depth") {
		const std::optional<TileIndex> start = ConsoleTileArgument(argv[2], argv[3]);
		const std::optional<TileIndex> end = ConsoleTileArgument(argv[4], argv[5]);
		if (!start.has_value() || !end.has_value()) return false;
		std::string depths;
		for (const TileIndex tile : OrthogonalTileArea(*start, *end)) {
			if (!depths.empty()) depths += ' ';
			depths += IsWaterTile(tile) ? fmt::format("{}", GetWaterDepth(tile)) : "-";
		}
		IConsolePrint(CC_INFO, "dredge,depth,{},{},{}", TileName(*start), TileName(*end), depths);
		return true;
	}
	if (argv.size() < 7) return false;
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	if (!company.has_value()) return false;
	const AutoRestoreBackup<CompanyID> current(_current_company, *company);
	const std::optional<TileIndex> start = ConsoleTileArgument(argv[3], argv[4]);
	const std::optional<TileIndex> end = ConsoleTileArgument(argv[5], argv[6]);
	if (!start.has_value() || !end.has_value()) return false;
	if (argv.size() == 7 && argv[2] == "price") {
		const PeepDredgeCounts counts = CountDredgeArea(_current_company, *start, *end);
		for (uint target = DREDGE_TARGET_STEP; target <= DREDGE_TARGET_MAX; target += DREDGE_TARGET_STEP) {
			const uint tiles = PeepDredgeTiles(counts, static_cast<uint8_t>(target));
			if (tiles == 0) continue;
			IConsolePrint(CC_INFO, "dredge,price,{},tiles {},price {}", target, tiles, static_cast<int64_t>(PeepDredgeAreaPrice(counts, static_cast<uint8_t>(target))));
		}
		return true;
	}
	if (argv[2] != "dig" || argv.size() != 8) return false;
	const std::optional<uint> dm = ParseArg<uint>(argv[7]);
	if (!dm.has_value() || *dm > UINT8_MAX) return false;
	const uint8_t target = static_cast<uint8_t>(*dm);
	/* A top level execution checks the money and pays, as a command the tool posts. */
	const CommandCost estimate = Command<Commands::DredgeWater>::Do({DoCommandFlag::QueryCost}, *end, *start, target);
	const CommandCost ret = estimate.Failed() ? estimate : Command<Commands::DredgeWater>::Do({DoCommandFlag::Execute}, *end, *start, target);
	PrintDredgeResult("dig", estimate, ret);
	return true;
}

void RegisterPeepDredgeCommands()
{
	IConsole::CmdRegister("peeps_dredge", ConPeepsDredge, ConHookPeepsTest);
}
