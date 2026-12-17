/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_widget.h Types related to the line list and line windows. */

#ifndef WIDGETS_PEEP_LINE_WIDGET_H
#define WIDGETS_PEEP_LINE_WIDGET_H

/** Widgets of the line list window. */
enum LineListWidgets : WidgetID {
	WID_LL_CAPTION,   ///< Caption: the company and vehicle type.
	WID_LL_FIND,      ///< Words to find lines by.
	WID_LL_ORDER,     ///< Whether lines stand under their towns or by code.
	WID_LL_SHORT,     ///< Show only lines short of vehicles.
	WID_LL_LIST,      ///< One row per line, under a row per town.
	WID_LL_SCROLLBAR, ///< Scrollbar of the list.
	WID_LL_DELETE,    ///< Delete the selected line.
};

/** Widgets of a line window with no orders to edit, around its LinePanelWidgets. */
enum LineViewWidgets : WidgetID {
	WID_LV_STOPS,     ///< The line's stops beside its diagram.
	WID_LV_SCROLLBAR, ///< Scrollbar of the stops.
};

/** Widgets of the window that renames a line. */
enum LineRenameWidgets : WidgetID {
	WID_LN_CLOSE,         ///< Close box, also pressed by Escape in a text box.
	WID_LN_LETTERS_LABEL, ///< Word before the letters.
	WID_LN_LETTERS,       ///< Letters of the line's code.
	WID_LN_NUMBER_SEL,    ///< The number with its word, hidden on a train or tram line.
	WID_LN_NUMBER,        ///< Number of the line's code.
	WID_LN_NAME_LABEL,    ///< Word before the name.
	WID_LN_NAME,          ///< Name of the line.
	WID_LN_DEFAULT,       ///< Fill in what the line would be named today.
	WID_LN_OK,            ///< Save and close.
};

/** The widgets both line windows share, numbered past the orders and line widgets they sit among. */
enum LinePanelWidgets : WidgetID {
	WID_LP_BEGIN = 1000,    ///< First of the panel's widgets.
	WID_LP_RENAME = WID_LP_BEGIN, ///< Rename the line.
	WID_LP_BADGE,           ///< Line number in its colour, opens the colour list.
	WID_LP_CAPTION,         ///< Where the line goes.

	WID_LP_TAB_SEL,         ///< The kinds of day, none on a freight line.
	WID_LP_TAB_WEEKDAYS,    ///< The plan of Monday to Friday. The tabs follow LineDays.
	WID_LP_TAB_WEEKEND,     ///< The plan of Saturday and Sunday.
	WID_LP_TAB_FESTIVAL,    ///< The plan of festival days.
	WID_LP_VIEW_BARS,       ///< Show the board as bars.
	WID_LP_VIEW_TIMETABLE,  ///< Show the board as a station timetable.

	WID_LP_LEAVE_LABEL,     ///< The word before how departures leave.
	WID_LP_LEAVE,           ///< How departures leave: as riders need or at typed times, on a freight line also at one frequency.
	WID_LP_FROM,            ///< The word before the first departure.
	WID_LP_OPENS,           ///< First departure of the day.
	WID_LP_CLOSES,          ///< Last departure of the day.
	WID_LP_RIGHT_SEL,       ///< The periods, the typed times' buttons, or nothing on a freight line.
	WID_LP_PEAK,            ///< The busiest hours' name on their ground. The periods follow LinePeriod, here and in the next two rows.
	WID_LP_OFF_PEAK,        ///< The middling hours' name.
	WID_LP_LOW,             ///< The quietest hours' name.
	WID_LP_EVERY_PEAK,      ///< Minutes between departures at peak.
	WID_LP_EVERY_OFF_PEAK,  ///< Minutes between departures off-peak.
	WID_LP_EVERY_LOW,       ///< Minutes between departures in low traffic.
	WID_LP_TAKES_PEAK,      ///< Vehicles the peak takes.
	WID_LP_TAKES_OFF_PEAK,  ///< Vehicles the off-peak takes.
	WID_LP_TAKES_LOW,       ///< Vehicles low traffic takes.
	WID_LP_ADD_TIME,        ///< Type a departure time.
	WID_LP_REMOVE_TIME,     ///< Remove the selected time.
	WID_LP_MIRROR,          ///< Typed times: one list for both ends.

	WID_LP_PAGE_BACK,       ///< Turn to the page of hours before.
	WID_LP_PAGES,           ///< A button a page, with its part of the day drawn small.
	WID_LP_PAGE_ON,         ///< Turn to the page of hours after.
	WID_LP_BOARD,           ///< The departures of the page shown.
	WID_LP_STRIP,           ///< The dark strip between the day and the route.

	WID_LP_COUNT,           ///< First vehicle's picture and the vehicle count, opens the vehicle list of the line's group.
	WID_LP_NEEDS,           ///< How many vehicles the timetable needs, when the line has another number.
	WID_LP_BUY,             ///< Buy a vehicle for the line at a depot near its first stop.
	WID_LP_REPLACE,         ///< Replace the fleet through autoreplace.

	WID_LP_MESSAGES,        ///< What is wrong with the line and what is new, each with its fix.
	WID_LP_MESSAGES_SCROLLBAR, ///< Scrollbar of the messages.
};

#endif /* WIDGETS_PEEP_LINE_WIDGET_H */
