/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_freight_wait.h The wait in a depot of freight vehicles without a line, until their freight calls them out (DESIGN.md Freight waits off a line). */

#ifndef PEEPS_PEEP_FREIGHT_WAIT_H
#define PEEPS_PEEP_FREIGHT_WAIT_H

#include "../date_type.h"
#include "../vehicle_type.h"
#include "../3rdparty/cpp-btree/btree_map.h"

#include <optional>
#include <string>
#include <vector>

/** Where a vehicle without a line is on its wait. Saved by value. */
enum class FreightWaitState : uint8_t {
	Leaving, ///< At a stop, sent to a depot on the next tick.
	ToDepot, ///< On its way to one.
	InDepot, ///< Stopped in one until its call runs.
	NoDepot, ///< No depot was in reach of its last round's end, so it drives on with what it has.
	End,
};

struct FreightWait {
	FreightWaitState state = FreightWaitState::Leaving;
	ScaledTickCounter since = 0; ///< When it came to that state.
};

using FreightWaits = btree::btree_map<VehicleID, FreightWait>;

/** Whether the freight of @p v calls it out: a freight vehicle without a line or scheduled dispatch, whose orders call at two stations or more. */
bool IsFreightOnCall(const Vehicle *v);
std::optional<FreightWaitState> FreightWaitOf(const Vehicle *v);
/** End the wait of @p vehicle and return where it was, for the line it joined to go on from there. */
std::optional<FreightWaitState> EndFreightWait(VehicleID vehicle);
/** Whether @p v waits stopped in a depot for its line's departure or its freight, which its owner did not stop it for. */
bool VehicleWaitsInDepot(const Vehicle *v);
/** Keep the stops of @p v linked while it waits in a depot, or freight that changes vehicles is never sent its way. */
void KeepWaitingLinks(Vehicle *v);

/* Engine hooks. */
/** Whether @p v, done at its stop, ends a round there with nothing to run for, so it stays until the tick sends it to a depot. */
bool FreightHoldForDepot(Vehicle *v);
/** @p v entered a depot. @return Whether it waits there. */
bool OnFreightWaitEnterDepot(Vehicle *v);
/** @p v started, by its owner or its call. */
void OnFreightWaitStarted(const Vehicle *v);
/** Its owner stopped every vehicle of a depot or list, so @p v, waiting in its depot, stays there until started. */
void OnWaitingVehicleStopped(const Vehicle *v);
/** @p to leads the vehicle @p from led, and takes over its wait. */
void OnFreightWaitReplaced(VehicleID from, VehicleID to);
void OnFreightWaitDeleted(VehicleID vehicle);
void OnTick_FreightWaits();

/** What in the waits disagrees with the vehicles, for peeps_check. */
std::vector<std::string> FreightWaitBreaks();

#endif /* PEEPS_PEEP_FREIGHT_WAIT_H */
