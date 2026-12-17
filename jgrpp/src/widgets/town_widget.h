/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_widget.h Types related to the town widgets. */

#ifndef WIDGETS_TOWN_WIDGET_H
#define WIDGETS_TOWN_WIDGET_H

/** Widgets of the #TownDirectoryWindow class. */
enum TownDirectoryWidgets : WidgetID {
	WID_TD_CAPTION, ///< Caption of the window.
	WID_TD_SORT_ORDER,       ///< Direction of sort dropdown.
	WID_TD_SORT_CRITERIA,    ///< Criteria of sort dropdown.
	WID_TD_FILTER,           ///< Filter of name.
	WID_TD_LIST,             ///< List of towns.
	WID_TD_SCROLLBAR,        ///< Scrollbar for the town list.
	WID_TD_WORLD_POPULATION, ///< The world's population.
};

/** Widgets of the #CouncilWindow class. */
enum TownAuthorityWidgets : WidgetID {
	WID_TA_CAPTION,         ///< Caption of window.
	WID_TA_ZONE_BUTTON,     ///< Turn on/off showing local authority zone.
	WID_TA_SETTINGS_BUTTON, ///< Open the town's settings window.
	WID_TA_INFO,            ///< The council's character, budget and wants, then each company's rating and earnings.
	WID_TA_LOBBY,           ///< Dropdown of the rules the company can pay the council to raise.
	WID_TA_SPONSOR,         ///< Dropdown of the sites the company can pay the town to lay.
};

/** Widgets of the #TownSettingsWindow class. */
enum TownSettingsWidgets : WidgetID {
	WID_TSO_CAPTION, ///< Caption of window.
	WID_TSO_LIST,    ///< The town's setting overrides.
	WID_TSO_INFO,    ///< What the selected setting does.
	WID_TSO_SETTING, ///< Value drop-down of the selected setting.
};

/** Widgets of the #TownViewWindow class. */
enum TownViewWidgets : WidgetID {
	WID_TV_CAPTION,        ///< Caption of window.
	WID_TV_VIEWPORT,       ///< View of the center of the town.
	WID_TV_INFO,           ///< General information about the town.
	WID_TV_CENTER_VIEW,    ///< Center the main view on this town.
	WID_TV_SHOW_AUTHORITY, ///< Show the town authority window.
	WID_TV_CHANGE_NAME,    ///< Change the name of this town.
	WID_TV_CATCHMENT,      ///< Toggle catchment area highlight.
	WID_TV_EXPAND,         ///< Expand this town (scenario editor only).
	WID_TV_EXPAND_BUILDINGS, ///< Expand number of buildings this town (scenario editor only).
	WID_TV_EXPAND_ROADS, ///< Expand roads of this town (scenario editor only).
	WID_TV_DELETE,         ///< Delete this town (scenario editor only).
	WID_TV_GRAPH,
	WID_TV_PEOPLE,         ///< Show the town needs window.
	WID_TV_LIST,           ///< List the town's residents.
	WID_TV_PROBLEMS,       ///< Show why the town's people miss trips.
};

/** Widgets of the #TownPeopleWindow class. */
enum TownPeopleWidgets : WidgetID {
	WID_TP_CAPTION,              ///< Caption of window.
	WID_TP_LIST,                 ///< List the town's residents.
	WID_TP_HEADER,               ///< Residents, jobs and visitors.
	WID_TP_NEEDS,                ///< Share of all needs, the first of the rows that open the Problems window.
	WID_TP_WORK,                 ///< Share of work and school.
	WID_TP_FOOD,                 ///< Share of food shopping.
	WID_TP_CLINIC,               ///< Share of visits to a doctor.
	WID_TP_WISHES,               ///< Share of all wishes.
	WID_TP_OUTINGS,              ///< Share of outings.
	WID_TP_FAMILY,               ///< Share of family visits.
	WID_TP_TRIPS,                ///< Share of trips to other towns.
	WID_TP_GOODS,                ///< Share of goods shopping.
	WID_TP_MEALS,                ///< Share of meals out, the last of those rows.
	WID_TP_STAYS,                ///< Guest beds and who moved in and out.
	WID_TP_GROCERIES,            ///< The town's groceries and what their shelves hold.
	WID_TP_GROCERIES_SCROLLBAR,  ///< Scrollbar of the groceries.
	WID_TP_RESTAURANTS,          ///< The town's restaurants, their menus and what their kitchens lack.
	WID_TP_RESTAURANTS_SCROLLBAR, ///< Scrollbar of the restaurants.
};

/** Widgets of the #FoundTownWindow class. */
enum TownFoundingWidgets : WidgetID {
	WID_TF_NEW_TOWN,          ///< Create a new town.
	WID_TF_TOWN_ACTION_SEL, ///< Container of town action buttons.
	WID_TF_RANDOM_TOWN,       ///< Randomly place a town.
	WID_TF_MANY_RANDOM_TOWNS, ///< Randomly place many towns.
	WID_TF_LOAD_FROM_FILE,    ///< Load town data from file.
	WID_TF_EXPAND_ALL_TOWNS,  ///< Make all towns grow slightly.
	WID_TF_TOWN_NAME_EDITBOX, ///< Editor for the town name.
	WID_TF_TOWN_NAME_RANDOM,  ///< Generate a random town name.
	WID_TF_SIZE_SEL, ///< Container of town size buttons.
	WID_TF_SIZE_SMALL,        ///< Selection for a small town.
	WID_TF_SIZE_MEDIUM,       ///< Selection for a medium town.
	WID_TF_SIZE_LARGE,        ///< Selection for a large town.
	WID_TF_SIZE_RANDOM,       ///< Selection for a randomly sized town.
	WID_TF_CITY,              ///< Selection for the town's city state.
	WID_TF_ROAD_LAYOUT_SEL, ///< Container of town road layout buttons.
	WID_TF_LAYOUT_ORIGINAL,   ///< Selection for the original town layout.
	WID_TF_LAYOUT_BETTER,     ///< Selection for the better town layout.
	WID_TF_LAYOUT_GRID2,      ///< Selection for the 2x2 grid town layout.
	WID_TF_LAYOUT_GRID3,      ///< Selection for the 3x3 grid town layout.
	WID_TF_LAYOUT_RANDOM,     ///< Selection for a randomly chosen town layout.
	WID_TF_TOWN_EXPAND_SEL, ///< Container of town expansion buttons.
	WID_TF_EXPAND_BUILDINGS, ///< Expand buildings toggle.
	WID_TF_EXPAND_ROADS, ///< Expand roads toggle.
};

/** Widgets of the #BuildHouseWindow class. */
enum BuildHouseWidgets : WidgetID {
	WID_BH_INFO, ///< Information panel of selected house.
	WID_BH_PROTECT_TOGGLE, ///< Button to toggle protecting the next house built.
	WID_BH_REPLACE_TOGGLE, ///< Button to toggle replacing existing houses.
};

/** Widgets of the #SelectTownWindow class. */
enum SelectTownWidgets : WidgetID {
	WID_ST_CAPTION,   ///< Caption of the window.
	WID_ST_PANEL,     ///< Main panel.
	WID_ST_SCROLLBAR, ///< Scrollbar of the panel.
};

#endif /* WIDGETS_TOWN_WIDGET_H */
