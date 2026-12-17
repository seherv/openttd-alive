/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_route.h Where each riding peep is, and a peep's trip plan: the walks and rides ahead of it. The person window, its route on the map and the
 * people list all read the one plan, so they never disagree (docs/ui/people-follow.md). It only reads game state, and the game never reads it.
 */

#ifndef PEEPS_PEEP_ROUTE_H
#define PEEPS_PEEP_ROUTE_H

#include "peep_line.h"
#include "peep_type.h"
#include "../date_type.h"
#include "../station_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"

#include <optional>
#include <vector>

struct Peep;
struct Station;
enum class PeepDutyWay : uint8_t;
enum class PeepSeaBoat : uint8_t;

/** Where a riding peep is: aboard a vehicle, its front, or waiting at a station. Neither when the ledger and the cargo disagree. */
struct PeepHolder {
	VehicleID vehicle = VehicleID::Invalid();
	StationID station = StationID::Invalid();

	bool operator==(const PeepHolder &other) const = default;
};

/** One riding peep, its trip and where it is. */
struct PeepRider {
	uint32_t peep;
	PeepTrip trip;
	PeepHolder holder;
};

/** One peep waiting at a stop, and the stop its next vehicle goes to, invalid when any vehicle will do. */
struct PeepWaiting {
	uint32_t peep;
	StationID next;
};

/** One walk or ride of a trip plan. */
struct PeepStep {
	bool ride = false;
	TileIndex from = INVALID_TILE;            ///< Invalid for a walk under way that no walker list holds, since a peep keeps no start of its trip.
	TileIndex to = INVALID_TILE;
	StationID stop = StationID::Invalid();    ///< The stop whose walk zone a walk keeps to, invalid for a walk between two places. A driver's next stop is a ride of its own, with no #stops.
	bool to_stop = false;                     ///< The walk goes to #stop, not from it.
	bool car = false;                         ///< The peep's own car takes this ride, or the walk goes to it.
	PeepSeaBoat sea{};                        ///< The boat that takes this ride between the shore and an offshore site.
	bool calls = false;                       ///< The driver's vehicle stands at #stop, not on its way there.
	uint tiles = 0;                           ///< The limit a walk between two places is traced within.
	std::vector<StationID> stops;             ///< A ride's stops, its board first and its alight last. Empty in a company van or an employer's car.
	size_t passed = 0;                        ///< Aboard, the stop in #stops called at last.
	VehicleID vehicle = VehicleID::Invalid(); ///< The vehicle the peep is aboard, invalid on a ride to come.
	LineID line = LineID::Invalid();          ///< The line it rides, invalid off a line.
	std::optional<ScaledTickCounter> start;   ///< When it sets off, none when no one knows.
	std::optional<ScaledTickCounter> end;     ///< When it is over.

	bool operator==(const PeepStep &other) const = default;
};

/** The walks and rides ahead of a peep: the rest of the trip it is on, else the next trip whose end is known. */
struct PeepTripPlan {
	PeepHolder holder;                        ///< Where the peep is while it rides or works aboard.
	TileIndex goal = INVALID_TILE;            ///< Where the trip ends, invalid when nothing is planned.
	std::vector<PeepStep> steps;              ///< Empty when the way is not known yet.
	bool underway = false;                    ///< The first step is the one the peep is on.
	std::optional<ScaledTickCounter> there;   ///< When the trip ends.
	PeepDutyWay duty{};                       ///< At home, how a roster worker gets to its next duty, or why it will not.

	bool operator==(const PeepTripPlan &other) const = default;
};

/**
 * Plan the trip of living peep @p index as the game would run it now.
 * @param index The peep.
 * @param before Where the peep was at the last look, so it stays on that vehicle while the vehicle still carries its trip's riders.
 */
PeepTripPlan PlanPeepTrip(uint32_t index, const PeepHolder &before);
/** Whether @p peep stands at its pick-up place until its company van comes. */
bool WaitsForPeepVan(const Peep &peep);
/** The vehicle peep @p index works aboard: the one it drives, a company van included, or the boat it sails to its work on. Invalid for anyone else. */
VehicleID PeepWorksAboard(uint32_t index);
/** Where peep @p index is while it rides, or works aboard a vehicle, neither when it does not. */
PeepHolder FindPeepHolder(uint32_t index, const PeepHolder &before);
/** Every riding peep and where it is, trip by trip. */
void CollectPeepRiders(std::vector<PeepRider> &riders);
/** The peeps waiting at @p st, trip by trip and oldest first. */
void PeepsWaitingAt(const Station *st, std::vector<PeepWaiting> &peeps);
/** Forget where riders were, since a new game can start on the same tick. */
void ClearPeepRiders();

#endif /* PEEPS_PEEP_ROUTE_H */
