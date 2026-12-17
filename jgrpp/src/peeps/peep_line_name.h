/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_line_name.h What a line is called: a town code on a route ("SJ 2"), a name and letters on a rail line
 * ("Torregrillo Line", "T"). The rules read saved state only. The texts are each player's own (DESIGN.md Line names).
 */

#ifndef PEEPS_PEEP_LINE_NAME_H
#define PEEPS_PEEP_LINE_NAME_H

#include "../company_type.h"
#include "../gfx_type.h"
#include "../station_type.h"
#include "../town_type.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class CommandCost;
struct Line;

/** What a rename does to the name. A default is never sent as a player's own text. */
enum class LineNameChoice : uint8_t {
	Keep,
	Default, ///< The name the rules give today.
	Own,     ///< The text sent with it.
	End,
};

/** Most letters a line's code has. */
static constexpr size_t LINE_MAX_LETTERS = 4;
/** Highest number a player can type for a route line. */
static constexpr uint16_t LINE_MAX_NUMBER = 999;

/* Rules, the same on every side. */

/** The stations of typed calls @p stops without a last one that only closes the ring at the first. */
std::vector<StationID> LineOpenStops(std::vector<StationID> stops);
/** Whether @p line runs round three stations or more, none called at twice, so its name says loop. */
bool LineIsLoop(const Line &line, const std::vector<StationID> &stops);
/** The last of @p stops whose station the list had not called at before, where the line ends. Invalid with no stop. */
StationID LineFarEnd(const std::vector<StationID> &stops);
/** The letters a line can take from @p name, in the order they are tried. */
std::vector<std::string> LineRouteLetterChoices(std::string_view name);
std::vector<std::string> LineRailLetterChoices(std::string_view name);
/** Give a line that has none its home, letters, number and, on rail, the place it is named for. */
void NameLine(Line &line);
/** Name a rail line again for the place it now ends at. Letters the player typed stay. */
void RenameRailLine(Line &line);
/** The place the rules name @p line for today, as if it were new. Empty on a route line. */
std::string LineDefaultPlace(const Line &line);
/** The letters the rules give @p line today, as if it were new and, on rail, named for @p place. */
std::string LineDefaultLetters(const Line &line, std::string_view place);
/** The number the rules give @p line today with @p letters. 0 on rail. */
uint16_t LineDefaultNumber(const Line &line, std::string_view letters);
/** The colour for @p line: the first no line sharing a town with it has, else the one fewest of them have. */
Colours LineFreeColour(const Line &line);
/** Whether @p letters are 1 to 4 of A to Z and 0 to 9. */
bool ValidLineLetters(std::string_view letters);
/** The line of @p line's company that keeps it from taking this code: the same code, or the letters on the other kind. */
const Line *LineCodeHolder(const Line &line, std::string_view letters, uint16_t number);
/** Leave the lines of a deleted town with no home, since a town founded later can take its id. */
void ForgetLineHome(TownID town);
/** Name the lines of a save from before lines had codes, in order. */
void AfterLoadLineNames();
/** What the names of the lines break, for peeps_check. */
std::vector<std::string> LineNameFaults();

/* Texts, each player's own language. */

/** The stations @p line's typed orders call at, as they stand, or the kept ones of a line with no vehicle. */
std::vector<StationID> LineTypedStops(const Line &line);
/** The number of @p station on @p line, from 1, each station counted once. 0 when the line does not call there. */
uint LineStopNumber(const Line &line, StationID station);
/** A stop's own name without its town: the one typed, else the word on its map sign, else the whole name. */
std::string StationOwnName(StationID station);
/** "SJ 2", or a rail line's letters. */
std::string LineCodeText(const Line &line);
/** Where a route line runs, "to Torregrillo", or the name its player gave it. Empty with no stop left. */
std::string LineRouteWords(const Line &line);
/** "SJ 2", or a rail line's whole name. */
std::string LineShortName(const Line &line);
/** What the name box of @p line holds when the player gives it no name: its name today, or where a route line runs. */
std::string LineDefaultName(const Line &line);
/** "SJ 2 to Torregrillo", or a rail line's whole name. */
std::string PeepLineName(const Line &line);

#endif /* PEEPS_PEEP_LINE_NAME_H */
