/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_text.h What a peep does, where it goes and the steps of its trip in words, for the person window and the people list (docs/ui/people-follow.md). */

#ifndef PEEPS_PEEP_TEXT_H
#define PEEPS_PEEP_TEXT_H

#include "peep_line_badge.h"
#include "peep_route.h"
#include "../strings_type.h"
#include "../town_type.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

struct PeepDutyTime;
struct PeepSeaCrew;

/** What a click on a name scrolls the main view to. */
using PeepLinkTarget = std::variant<StationID, TownID, TileIndex>;

/** A name in a text that scrolls the main view to its place when clicked. */
struct PeepLink {
	std::string text;
	PeepLinkTarget target;
};

/** A text and the names in it that are links, in the order the text names them. */
struct PeepText {
	std::string value;
	std::vector<PeepLink> links;
};

/** One row of a trip plan: when it starts, the ride's line or the walk, and how long it is. */
struct PeepStepText {
	std::string when;
	std::optional<LineBadge> badge;
	std::string text;
	std::string note;
};

PeepLink PeepTownLink(TownID town);
/** The building at @p tile and its town. */
PeepText PeepPlaceText(TileIndex tile);
/** The building at @p tile by its own name alone, for a text with little room. A stop in @p local_town goes without its town. */
PeepText PeepPlaceName(TileIndex tile, TownID local_town = TownID::Invalid());
std::string PeepClockText(ScaledTickCounter tick);
/** The duty roster worker @p index is on or has next, without one it missed, which its seat keeps until that is over. */
std::optional<PeepDutyTime> PeepDutyNowOrNext(uint32_t index);
/** Where the trip peep @p index is on goes, worded to follow a verb of motion: "home", "to work", "for tapas". */
StringID PeepGoingWhere(uint32_t index);
/** What peep @p index is out for, worded to follow a verb of motion. */
StringID PeepOutFor(uint32_t index);
/** What peep @p index is out for while it visits a place, a string that takes the place's name. */
StringID PeepVisitString(uint32_t index);
/** Where the boat that @p crew is aboard or waits for takes them, worded to follow a verb of motion. */
StringID PeepSeaBoatGoesWhere(const PeepSeaCrew &crew);
/** What one of an offshore site's @p crew does while its boat takes them or they wait for it: "On the crew boat, going home". */
std::string PeepSeaBoatText(const PeepSeaCrew &crew);
/** What peep @p index does now and when it ends: "Going home, there about 17:11". */
PeepText PeepTripHeading(uint32_t index, const PeepTripPlan &plan);
PeepStepText DescribePeepStep(uint32_t index, const PeepTripPlan &plan, size_t step);
/** Why @p plan of peep @p index has no steps. */
StringID PeepNoStepsString(uint32_t index, const PeepTripPlan &plan);
/** Happiness below which a peep counts as unhappy. */
static constexpr uint8_t PEEP_UNHAPPY_BELOW = 112;
StringID PeepMoodWord(uint8_t happiness);

#endif /* PEEPS_PEEP_TEXT_H */
