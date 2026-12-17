/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_console.h Registration of the peep console commands, and what the report and test commands share. */

#ifndef PEEPS_PEEP_CONSOLE_H
#define PEEPS_PEEP_CONSOLE_H

#include "../cargo_type.h"
#include "../company_type.h"
#include "../command_type.h"
#include "../console_internal.h"
#include "../core/backup_type.hpp"
#include "../date_type.h"
#include "../core/string_consumer.hpp"
#include "../direction_type.h"
#include "../engine_type.h"
#include "../industry_type.h"
#include "../rail_type.h"
#include "../station_type.h"
#include "../tilearea_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/** An argument as a number of type T, or nothing when it is not one. */
template <typename T>
std::optional<T> ParseArg(std::string_view arg)
{
	const std::optional<uint64_t> value = ParseInteger(arg);
	if (value.has_value()) return static_cast<T>(*value);
	return std::nullopt;
}

ConsoleHookResult ConHookPeepsNoNetwork(bool echo);
/** Shows a command only in a game started with PEEPS_TEST=1. */
ConsoleHookResult ConHookPeepsTest(bool echo);
/** Shows a command only in a game started with PEEPS_TEST=1, and refuses it in a network game. */
ConsoleHookResult ConHookPeepsTestNoNetwork(bool echo);
/** The tile at the coordinates @p x_arg and @p y_arg, or nothing when either is no number or lies off the map. */
std::optional<TileIndex> ConsoleTileArgument(std::string_view x_arg, std::string_view y_arg);
/** A company numbered from 1 in @p arg, as the logs number them, or nothing when there is no such company. */
std::optional<CompanyID> CompanyArgument(std::string_view arg);
/** A vehicle type named rail, road, ship or air. */
std::optional<VehicleType> VehicleTypeArgument(std::string_view arg);
/** Lines `peeps_later` queued on this side, each with the tick it runs at; empty unless a test queued one. */
extern std::vector<std::pair<ScaledTickCounter, std::string>> _peeps_later_lines;
/** Runs the `peeps_later` lines whose tick has come. Test only, on the side that typed them. */
void RunPeepsLaterLines();
TileIndex FindFlatClearArea(TileIndex centre, uint w, uint h, uint radius);
RailType TestRailType(CompanyID company);
/** The longest leg of a line calling at @p stops in turn, squared, between airport tiles as the aircraft range check measures it. */
uint TestLineLegSquared(std::span<const StationID> stops);
/** The first buildable plane for @p owner whose range covers a leg of @p leg_squared and whose runway need is at most @p runway, carrying passengers unless @p passengers is false. */
EngineID TestPlane(CompanyID owner, bool passengers, uint leg_squared, uint runway = UINT_MAX);

/** Rows of a test airport from its terminal side: terminal, stands and hangar, taxiway, runway. */
static constexpr uint TEST_AIRPORT_DEPTH = 4;

/** Where a test line's small modular airport goes, its terminal row on one side and its runway on the far one. */
struct TestAirportSite {
	TileIndex origin; ///< The north corner of its rectangle.
	DiagDirection side; ///< The side its terminal row lies on.
	uint8_t runway; ///< The runway's length in tiles, also the rectangle's long side, at least MODULAR_RUNWAY_MIN_LENGTH.
};
/** The rectangle a test airport covers. */
TileArea TestAirportArea(const TestAirportSite &site);
/** A test airport's station, or StationID::Invalid() and why not. */
struct TestAirportBuild {
	StationID station;
	std::string error;
};
/** Builds a test airport by the piece commands as the current company, and takes down what it laid if a piece fails. */
TestAirportBuild BuildTestAirport(const TestAirportSite &site);
/** Takes down every airport piece of a test line's airport @p id, for a line that fails after building it. */
void RemoveTestAirport(StationID id);
/**
 * Acts as a company the way its own player does. A command encodes its refusal's parameters only for the local company,
 * so a valid company stands in as the local one too, which only messages and windows read.
 */
struct ActAs {
	AutoRestoreBackup<CompanyID> current;
	AutoRestoreBackup<CompanyID> local;

	explicit ActAs(CompanyID company);
	~ActAs();
};

/** The local company, or a new one when there is none, for a test that builds as a player. */
CompanyID TestCompany();
/** Founds an industry of @p type on its site @p site, finished, or prints why none fits and returns null. */
Industry *FoundSite(IndustryType type, size_t site);
void SetSiteShare(Industry *i, uint share);
void RunSitesCheck();
void RunSitesRoom(bool grow);
void RunSitesCases(std::string_view only);
void RunSitesGhost(uint spots, std::optional<IndustryType> only);
/** A digest of every byte of the map. */
uint64_t WholeMapDigest();
/** A refusal's text, with the parameters the command encoded while acting through ActAs. */
std::string ErrorText(CommandCost ret);
/**
 * Builds a test airport on the nearest site to @p centre where it fits, its terminal towards the nearest town. Test lines use it in place of a classic small airport.
 * @param centre Where the search starts.
 * @param radius How far out the middle of the airport may go.
 * @param runway The runway's length in tiles.
 * @param over_town Whether it can take down houses and plain roads, else it goes on clear land or trees only.
 * @param fits Whether a site's terminal row, whose catchment alone counts, suits the caller. It runs before the site is levelled, so it predicts
 *             what the station will serve and accept from the map as it is.
 * @return The station, or StationID::Invalid().
 */
StationID BuildTestAirportNear(TileIndex centre, uint radius, uint8_t runway, bool over_town, const std::function<bool(const TileArea &)> &fits = {});
/** How far a modular airport's catchment reaches past its pieces under the catchment settings. */
uint TestAirportCatchment();
/** Runs console commands split by ';', as a peeps_at line does when its time comes. */
void RunPeepConsoleLine(std::string_view line);
/** The cargo labelled @p label, as `MILK`, or INVALID_CARGO. */
CargoType CargoOfLabel(std::string_view label);
/** Stations listed near an industry that reach none of its tiles, printing the first few (DESIGN.md Freight reach of a stop, I1). */
uint CountStationsOutOfReach();
/** A digest of every switched-off supplier and taker but those of @p left_out, which no merger, bankruptcy or cache check may change. */
uint64_t PeepSwitchDigest(StationID left_out = StationID::Invalid());

void RegisterPeepConsoleCommands();
void RegisterPeepTestCommands();
void RegisterPeepPoseCommands();
void RegisterPeepLineCommands();
void RegisterPeepPlanCommands();
void RegisterPeepAirportCommands();
void RegisterPeepQuayCommands();
void RegisterPeepReachCommands();
void RegisterPeepDredgeCommands();
void RegisterPeepFarmCommands();
void RegisterPeepSitesCommands();
void RegisterPeepDemandCommands();

#endif /* PEEPS_PEEP_CONSOLE_H */
