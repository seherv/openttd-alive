/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_list.h The people of a town, a vehicle, a stop or a building, what each does now, and how many do the same (docs/ui/people-follow.md). */

#ifndef PEEPS_PEEP_LIST_H
#define PEEPS_PEEP_LIST_H

#include "peep_list_gui.h"
#include "peep_text.h"

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/** What a peep does now, in the order the groups are listed. */
enum class PeepDoing : uint8_t {
	Stranded,
	Riding,
	Waiting,
	Walking,
	Driving,  ///< In its own car or on foot to it.
	Driven,   ///< By its employer, in a lift home or aboard a company van.
	AtWork,
	AtSchool,
	Out,
	Away,     ///< In its bed on a long trip.
	Home,
	End,
};

/** What a group's people do, and where: a town, a station, a line and the stop, a building or a string, by what they do. */
struct PeepGroupKey {
	PeepDoing doing = PeepDoing::Home;
	uint32_t where = 0;
	uint32_t to = 0; ///< The stop riders get off at.

	auto operator<=>(const PeepGroupKey &) const = default;
};

/** One peep of a list. */
struct PeepListEntry {
	uint32_t peep = 0;
	uint8_t happiness = 0;
	StationID alight = StationID::Invalid(); ///< The stop a rider aboard or waiting gets off at.
	PeepGroupKey group{};
};

/** A text with the badge of the line it is about before it. */
struct PeepBadgeText {
	std::optional<LineBadge> badge;
	std::string text;
};

bool IsPeepPlaceValid(const PeepListPlace &place);
std::string PeepPlaceLabel(const PeepListPlace &place);
/** The town @p place is in, whose stops its list names without the town. Invalid for the map and a vehicle that calls in several. */
TownID PeepPlaceTown(const PeepListPlace &place);
void CollectPeople(const PeepListPlace &place, std::vector<PeepListEntry> &people);

StringID PeepDoingString(PeepDoing doing);
/** Where the people of @p group are or go, blank when what they do says it all. A stop in @p local_town goes without its town. */
PeepBadgeText PeepGroupWhere(const PeepGroupKey &group, TownID local_town);
/** What the people of @p group do and where, in one line of plain text. */
std::string PeepGroupLabel(const PeepGroupKey &group, TownID local_town);
/** What peep @p entry does now in a few words. */
PeepBadgeText PeepDoingText(const PeepListEntry &entry, TownID local_town);
/** What peep @p entry travels for, worded to follow a verb of motion, or that it works aboard. */
StringID PeepTravelsFor(const PeepListEntry &entry);
std::string PeepTravelsForText(const PeepListEntry &entry);
/** Whether peep @p index lives in, works at or visits the building at @p tile. */
StringID PeepHereFor(uint32_t index, TileIndex tile);

#endif /* PEEPS_PEEP_LIST_H */
