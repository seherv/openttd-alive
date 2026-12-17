/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_widget.h Types related to the peep window widgets. */

#ifndef WIDGETS_PEEP_WIDGET_H
#define WIDGETS_PEEP_WIDGET_H

/** Widgets of the #PeepWindow class. */
enum PeepViewWidgets : WidgetID {
	WID_PV_CAPTION, ///< Caption of window, the peep's name.
	WID_PV_FOLLOW,  ///< Toggle the main view following the peep.
	WID_PV_VIEW,    ///< Live picture that stays on the peep.
	WID_PV_TRIP,    ///< What the peep does now and when that ends.
	WID_PV_ROUTE,   ///< Toggle the peep's way and goal on the map.
	WID_PV_STEPS,   ///< The trip's walks and rides, a row each.
	WID_PV_INFO,    ///< One row per item: home, work, mood, family.
};

/** Widgets of the #PeepListWindow class. */
enum PeepListWidgets : WidgetID {
	WID_PL_CAPTION,   ///< Caption of window.
	WID_PL_PLACE,     ///< Dropdown of whose people to list.
	WID_PL_BACK,      ///< Back from the names to the groups.
	WID_PL_DOING,     ///< Dropdown of what the listed people do.
	WID_PL_FIND,      ///< Edit box for a name.
	WID_PL_HEADER,    ///< The columns' names, which sort the list.
	WID_PL_LIST,      ///< The groups or the people, one row each.
	WID_PL_SCROLLBAR, ///< Scrollbar of the list.
};

/** Widgets of the company van window. */
enum PeepVanWidgets : WidgetID {
	WID_PVAN_CAPTION,  ///< Caption, "Company van".
	WID_PVAN_PEOPLE,   ///< List the people aboard.
	WID_PVAN_VIEWPORT, ///< View following the van.
	WID_PVAN_STATUS,   ///< What the van does now.
	WID_PVAN_ROUTE,    ///< Opens the route window.
};

/** Widgets of the company van route window. */
enum PeepVanRouteWidgets : WidgetID {
	WID_PVR_CAPTION,   ///< Caption.
	WID_PVR_LIST,      ///< The stops, one row each.
	WID_PVR_SCROLLBAR, ///< Scrollbar of the list.
};

/** Widgets of the window of a vehicle's shifts. */
enum PeepDriversWidgets : WidgetID {
	WID_PDR_CAPTION,   ///< Caption, the vehicle's name.
	WID_PDR_LIST,      ///< The shifts, one row per driver.
	WID_PDR_SCROLLBAR, ///< Scrollbar of the list.
};

#endif /* WIDGETS_PEEP_WIDGET_H */
