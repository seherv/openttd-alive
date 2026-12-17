/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_problems.h Why peeps missed trips, as the Problems window lists it and the map marks it (REDESIGN.md Problems window). */

#ifndef PEEPS_PEEP_PROBLEMS_H
#define PEEPS_PEEP_PROBLEMS_H

#include "peep.h"
#include "../company_type.h"
#include "../gfx_type.h"
#include "../strings_type.h"
#include "../town_type.h"

#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/** Reasons a player mends alike, which share a map colour and a place in the problem filter. */
enum class ProblemGroup : uint8_t {
	NoStop,  ///< No stop near home or at the far end.
	NoRoute,
	NoReturn,
	Shift,   ///< No service at a shift's start or end.
	TooLong, ///< A class run past the outing limit.
	Lost,    ///< Fell through, stranded or crashed.
	Short,   ///< Out of stock, no doctor or beds full.
	End,
};

/** A group's name in the problem filter, and the colour of its swatches and map marks. */
struct ProblemGroupLook {
	StringID name;
	PixelColour colour;
};

ProblemGroup ProblemGroupOf(PeepMiss miss);
const ProblemGroupLook &ProblemLook(ProblemGroup group);

/** What the missed trips were for, as the needs and wishes filter offers it and a Needs window row opens it. */
enum class ProblemNeed : uint8_t {
	All,
	Needs,
	WorkAndSchool,
	Work,
	School,
	Food,
	Clinic,
	Wishes,
	Outings,
	Family,
	Trips,
	Goods,
	Meals,
	End,
};

/** One entry of the needs and wishes filter. */
struct ProblemNeedChoice {
	StringID name;
	uint8_t indent; ///< Steps under "All needs and wishes" in the filter's tree.
	uint16_t kinds; ///< Bit per #PeepRideKind it holds.
};

const ProblemNeedChoice &ProblemNeedOf(ProblemNeed need);
StringID ProblemKindString(PeepRideKind kind);
StringID ProblemMissString(PeepMiss miss);

/** Which missed trips count. */
struct ProblemFilter {
	TownID town = TownID::Invalid();   ///< Home town, or invalid for all of them.
	ProblemNeed need = ProblemNeed::All;
	std::optional<ProblemGroup> group; ///< Or nothing for all of them.
	std::optional<CompanyID> company;  ///< Keep only trips at this company's stops, stores its stops reach, and trips that want a stop, since any company can serve them.
};

/** One cause: where the peeps live, what the trips were for and why they missed. */
struct ProblemKey {
	TownID town;
	PeepRideKind kind;
	PeepMiss miss;

	auto operator<=>(const ProblemKey &) const = default;
};

/** A row of the list. */
struct Problem {
	ProblemKey key;
	uint32_t missed;     ///< Trips missed, or for a shelf short of one ware the shoppers who found none.
	TownID subject;      ///< The town the reason names at #worst.
	PeepMissWhere worst; ///< The place that missed the most of them.
	uint32_t places;     ///< Places, or pairs of them, that missed a trip.
};

/** Where a row happened, as its list names it and a click finds it. */
struct ProblemWhere {
	std::string from; ///< The one place, or a pair's start.
	std::string to;   ///< A pair's end, else empty.
	TileIndex tile;   ///< What a click shows.
};

/** Whether the lived-in homes of a block have a stop in reach. */
enum class BlockHomes : uint8_t {
	Empty,  ///< Nobody lives there.
	Served,
	NoStop, ///< A lived-in home has none.
};

/** Which blocks' homes have a stop in reach, each worked out once, since a refresh draws several rows over the same homes. */
class HomeStops {
private:
	std::map<std::pair<TownID, TileIndex>, BlockHomes> blocks;

public:
	BlockHomes Of(TownID town, TileIndex north);
};

std::vector<Problem> ListProblems(const ProblemFilter &filter);
std::vector<PeepMissMark> ProblemMarks(const ProblemFilter &filter, std::span<const Problem> problems);
ProblemWhere ProblemWhereOf(const Problem &problem, HomeStops &home_stops);
void MarkPeepProblemsStale();

#endif /* PEEPS_PEEP_PROBLEMS_H */
