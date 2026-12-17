/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_council_widget.h Types related to the Councils list and tender window widgets. */

#ifndef WIDGETS_PEEP_COUNCIL_WIDGET_H
#define WIDGETS_PEEP_COUNCIL_WIDGET_H

/** Widgets of the #CouncilListWindow class. */
enum CouncilListWidgets : WidgetID {
	WID_CCL_GROUP_LABEL, ///< The Group by label.
	WID_CCL_GROUP_BY,    ///< Dropdown of the grouping.
	WID_CCL_SORT_ORDER,  ///< Button flipping the sort direction.
	WID_CCL_SORT_BY,     ///< Dropdown of the sort criteria.
	WID_CCL_UNMET,       ///< Toggle hiding met items.
	WID_CCL_MINE,        ///< Toggle keeping only the viewing company's items.
	WID_CCL_TENDERS,     ///< Toggle keeping only items in tender.
	WID_CCL_FILTER,      ///< Filter box matching town names.
	WID_CCL_LIST,        ///< The rows.
	WID_CCL_SCROLLBAR,   ///< Scrollbar of the rows.
};

/** Widgets of the #CouncilTenderWindow class. */
enum CouncilTenderWidgets : WidgetID {
	WID_CT_CAPTION,   ///< Caption naming the item and its town.
	WID_CT_INFO,      ///< What the council pays, how long the winner holds it, and where the tender stands.
	WID_CT_BIDS,      ///< The bids, lowest on top.
	WID_CT_SCROLLBAR, ///< Scrollbar of the bids.
	WID_CT_LESS,      ///< Lowers the sum.
	WID_CT_SUM,       ///< The sum to bid, a click types it.
	WID_CT_MORE,      ///< Raises the sum.
	WID_CT_BID,       ///< Places the bid.
	WID_CT_REASON,    ///< The sums the company may bid, or why it cannot.
};

#endif /* WIDGETS_PEEP_COUNCIL_WIDGET_H */
