/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_quay_console.cpp The hidden peeps_quay test command: builds and removes quays and piers, and lists ships at their berths. */

#include "../stdafx.h"
#include "peep_console.h"
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../console_func.h"
#include "../core/backup_type.hpp"
#include "../map_func.h"
#include "../ship.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_map.h"

#include <array>

#include "../safeguards.h"

static constexpr std::array<std::string_view, to_underlying(DiagDirection::End)> SIDE_NAMES = {"ne", "se", "sw", "nw"};
/** Piece names by #DockPiece. */
static constexpr std::array<std::string_view, to_underlying(DockPiece::End)> PIECE_NAMES = {"quay", "pier", "cranes", "silos", "tanks", "terminal"};

static void PrintQuayResult(std::string_view action, CommandCost ret)
{
	if (ret.Succeeded()) {
		IConsolePrint(CC_INFO, "quay,{},ok,cost {}", action, ret.GetCost());
		return;
	}
	IConsolePrint(CC_ERROR, "quay,{},error,{}", action, ErrorText(ret));
}

/** One line per ship: where it is, its heading, the stretch it holds, whether it lies at anchor or loads, whether on a
 * docking tile, and the ticks in its current order. */
static void PrintQuayShips()
{
	for (const Ship *v : Ship::IterateFrontOnly()) {
		const std::string berth = v->berth_tile == INVALID_TILE ? "-" : fmt::format("{}_{}", TileX(v->berth_tile), TileY(v->berth_tile));
		const std::string_view side = v->berth_side == DiagDirection::Invalid ? "-" : SIDE_NAMES[to_underlying(v->berth_side)];
		IConsolePrint(CC_INFO, "quayship,{},len {},at {}_{},dir {},berth {},{},{},side {},station {},anchored {},loading {},docking {},stay {}",
				v->index, ShipLengthTiles(v), v->x_pos, v->y_pos, to_underlying(v->rotation), berth, v->berth_len, v->berth_station.base(), side,
				v->current_order.GetDestination().base(), v->flags.Test(VehicleShipFlag::Anchored) ? 1 : 0, v->current_order.IsType(OT_LOADING) ? 1 : 0, IsDockingTile(v->tile) ? 1 : 0,
				v->current_order_time);
	}
}

static bool ConPeepsQuay(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Build and remove quays, piers and terminal pieces through their commands, and list ships at their berths. Usage: 'peeps_quay <company> quay | pier | cranes | silos | tanks | terminal <x1> <y1> <x2> <y2> [ne | se | sw | nw | auto] [new | adjacent | <station>]' "
				"(the side is a quay's water side or a terminal piece's way to its quay, auto picks the side most tiles fit, adjacent builds a new station beside another; a terminal piece joins its quay's station) | '<company> remove <piece> <x1> <y1> <x2> <y2>' | 'peeps_quay ships' (each ship's position, heading, stretch held, anchor, loading, docking tile and ticks in its order)");
		return true;
	}
	if (argv.size() == 2 && argv[1] == "ships") {
		PrintQuayShips();
		return true;
	}
	if (argv.size() < 7) return false;
	const std::optional<CompanyID> company = CompanyArgument(argv[1]);
	if (!company.has_value()) return false;
	const ActAs act_as(*company);

	const bool remove = argv[2] == "remove";
	const size_t kind_arg = remove ? 3 : 2;
	const auto named = std::ranges::find(PIECE_NAMES, argv[kind_arg]);
	if (named == PIECE_NAMES.end()) return false;
	const DockPiece kind = static_cast<DockPiece>(named - PIECE_NAMES.begin());
	if (argv.size() < kind_arg + 5) return false;
	const std::optional<TileIndex> start = ConsoleTileArgument(argv[kind_arg + 1], argv[kind_arg + 2]);
	const std::optional<TileIndex> end = ConsoleTileArgument(argv[kind_arg + 3], argv[kind_arg + 4]);
	if (!start.has_value() || !end.has_value()) return false;

	if (remove) {
		const CommandCost test = Command<Commands::RemoveDockPieces>::Do({}, *end, *start, kind);
		PrintQuayResult("remove", test.Failed() ? test : Command<Commands::RemoveDockPieces>::Do({DoCommandFlag::Execute}, *end, *start, kind));
		return true;
	}

	DiagDirection side = DiagDirection::Invalid;
	if (argv.size() > 7 && argv[7] != "auto") {
		size_t i = 0;
		while (i < SIDE_NAMES.size() && SIDE_NAMES[i] != argv[7]) i++;
		if (i == SIDE_NAMES.size()) return false;
		side = static_cast<DiagDirection>(i);
	}
	StationID join = StationID::Invalid();
	const bool adjacent = argv.size() > 8 && argv[8] == "adjacent";
	if (argv.size() > 8) {
		const std::optional<uint> station = ParseArg<uint>(argv[8]);
		if (argv[8] != "new" && !adjacent && !station.has_value()) return false;
		join = station.has_value() ? StationID(*station) : NEW_STATION;
	}
	const CommandCost test = Command<Commands::BuildDockPieces>::Do({}, *end, *start, kind, side, join, adjacent, INVALID_TILE);
	PrintQuayResult(argv[2], test.Failed() ? test : Command<Commands::BuildDockPieces>::Do({DoCommandFlag::Execute}, *end, *start, kind, side, join, adjacent, INVALID_TILE));
	return true;
}

void RegisterPeepQuayCommands()
{
	IConsole::CmdRegister("peeps_quay", ConPeepsQuay, ConHookPeepsTest);
}
