/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_route_map.h The pointer, route and goal the map shows for each open person window (docs/ui/people-follow.md). */

#ifndef PEEPS_PEEP_ROUTE_MAP_H
#define PEEPS_PEEP_ROUTE_MAP_H

#include "peep_walker.h"

#include <optional>
#include <vector>

struct DrawPixelInfo;
struct PeepTripPlan;
struct Viewport;

/** What one open person window puts on the map. */
struct PeepRouteView {
	const PeepTripPlan *plan;
	std::optional<WalkerSpot> spot; ///< Where the peep is, none when nothing on the map shows it.
	bool route;                     ///< Show the way and the goal, not the pointer alone.
	const Viewport *picture;        ///< The window's own picture, which shows the pointer alone.
};

/** The open person windows, in peep_view.cpp. */
std::vector<PeepRouteView> OpenPeepRouteViews();

void ViewportPreparePeepRoutes();
/** Forget the drawn marks before the map is replaced, since their places belong to the old map. */
void ClearPeepRoutes();
void ViewportDrawPeepRoutes(const Viewport *vp, const DrawPixelInfo *dpi);

#endif /* PEEPS_PEEP_ROUTE_MAP_H */
