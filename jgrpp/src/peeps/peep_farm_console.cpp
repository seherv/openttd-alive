/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_farm_console.cpp The hidden peeps_farm test command: counts farm fields and asks what a company may do on a tile (DESIGN.md Farm fields). */

#include "../stdafx.h"
#include "peep_console.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../economy_func.h"
#include "../fields_map.h"
#include "../industry.h"
#include "../landscape_cmd.h"
#include "../map_func.h"
#include "../tree_cmd.h"
#include "../table/strings.h"

#include <map>

#include "../safeguards.h"

void RunFarmCheck();
void RunFarmCases(std::string_view only);

static std::string FarmCommandResult(CommandCost &ret)
{
	if (ret.Succeeded()) return fmt::format("ok {}", static_cast<int64_t>(ret.GetCost()));
	return fmt::format("error {}", ErrorText(ret));
}

/** One line for the map's field tiles, then one per farm that has any, by industry index. */
static void PrintFarmFields()
{
	std::map<IndustryID, uint> fields_by_farm;
	std::map<IndustryID, TileIndex> first_by_farm;
	uint orphans = 0;
	for (TileIndex tile(0); tile < Map::Size(); ++tile) {
		if (!IsTileType(tile, TileType::Fields)) continue;
		const IndustryID farm = GetIndustryIndexOfField(tile);
		if (farm == IndustryID::Invalid()) {
			orphans++;
			continue;
		}
		fields_by_farm[farm]++;
		first_by_farm.try_emplace(farm, tile);
	}
	uint total = orphans;
	for (const auto &[farm, count] : fields_by_farm) total += count;
	IConsolePrint(CC_INFO, "farm,fields {},farms {},orphans {},price {}", total, fields_by_farm.size(), orphans, static_cast<int64_t>(_price[Price::ClearFields]));
	for (const auto &[farm, count] : fields_by_farm) {
		const Industry *industry = Industry::GetIfValid(farm);
		const std::string where = industry == nullptr ? "gone" : fmt::format("{}_{}", TileX(industry->location.tile), TileY(industry->location.tile));
		const TileIndex first = first_by_farm[farm];
		IConsolePrint(CC_INFO, "farm,{},{},fields {},first {}_{}", farm.base(), where, count, TileX(first), TileY(first));
	}
}

/** What company @p company may do on @p tile: clear it and plant a tree there, each asked as a cost query. */
static void PrintFarmTile(TileIndex tile, CompanyID company)
{
	const AutoRestoreBackup<CompanyID> current(_current_company, company);
	const bool field = IsTileType(tile, TileType::Fields);
	const std::string farm = !field ? "-" : (GetIndustryIndexOfField(tile) == IndustryID::Invalid() ? "orphan" : fmt::format("{}", GetIndustryIndexOfField(tile).base()));
	CommandCost clear = Command<Commands::LandscapeClear>::Do(DoCommandFlag::QueryCost, tile);
	CommandCost tree = Command<Commands::PlantTree>::Do(DoCommandFlag::QueryCost, tile, tile, TREE_INVALID, 1, false);
	IConsolePrint(CC_INFO, "farm,tile,{}_{},{},farm {},clear {},tree {}", TileX(tile), TileY(tile), field ? "field" : "other", farm,
			FarmCommandResult(clear), FarmCommandResult(tree));
}

static bool ConPeepsFarm(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Count farm fields, or ask what a company may do on a tile. "
				"Usage: 'peeps_farm' (field tiles, farms with fields, orphan fields, the clear price, then each farm's index, site, fields and first field tile) | "
				"'peeps_farm tile <x> <y> <company>' (the tile's kind and farm, then the company's clear and tree planting as cost queries) | "
				"'peeps_farm check' (the field invariants over the whole map, a line per problem, then ok or BROKEN) | "
				"'peeps_farm cases [row]' (founds farms on free lots and runs each blueprint row, or the one named, through the real commands: "
				"a farm,case line per row with ok, FAIL or skip and the map check after it, then farm,cases ok or BROKEN; it builds, so run it on a scratch save)");
		return true;
	}
	if (argv.size() == 1) {
		PrintFarmFields();
		return true;
	}
	if (argv.size() == 2 && argv[1] == "check") {
		RunFarmCheck();
		return true;
	}
	if (argv[1] == "cases" && argv.size() <= 3) {
		RunFarmCases(argv.size() == 3 ? argv[2] : std::string_view{});
		return true;
	}
	if (argv.size() != 5 || argv[1] != "tile") return false;
	const std::optional<uint> x = ParseArg<uint>(argv[2]);
	const std::optional<uint> y = ParseArg<uint>(argv[3]);
	const std::optional<uint> number = ParseArg<uint>(argv[4]);
	if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) return false;
	if (!number.has_value() || *number == 0 || !Company::IsValidID(*number - 1)) return false;
	PrintFarmTile(TileXY(*x, *y), CompanyID(*number - 1));
	return true;
}

void RegisterPeepFarmCommands()
{
	IConsole::CmdRegister("peeps_farm", ConPeepsFarm, ConHookPeepsTest);
}
