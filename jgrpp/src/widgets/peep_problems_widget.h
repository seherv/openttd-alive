/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_problems_widget.h Types related to the Problems window widgets. */

#ifndef WIDGETS_PEEP_PROBLEMS_WIDGET_H
#define WIDGETS_PEEP_PROBLEMS_WIDGET_H

/** Widgets of the #ProblemsWindow class. */
enum ProblemsWidgets : WidgetID {
	WID_PRB_TOWN,      ///< Dropdown of the town filter.
	WID_PRB_NEED,      ///< Dropdown of the needs and wishes filter.
	WID_PRB_GROUP,     ///< Dropdown of the problem filter, with the map colour of each.
	WID_PRB_MINE,      ///< Toggle keeping only problems the viewing company's stops have a part in.
	WID_PRB_ON_MAP,    ///< Toggle marking the problems on the map.
	WID_PRB_HEADER,    ///< The column names.
	WID_PRB_LIST,      ///< The rows.
	WID_PRB_SCROLLBAR, ///< Scrollbar of the rows.
	WID_PRB_FOOTER,    ///< Problems listed and trips missed.
};

#endif /* WIDGETS_PEEP_PROBLEMS_WIDGET_H */
