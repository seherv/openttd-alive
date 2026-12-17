/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file airport_widget.h Types related to the airport widgets. */

#ifndef WIDGETS_AIRPORT_WIDGET_H
#define WIDGETS_AIRPORT_WIDGET_H

/** Widgets of the #BuildAirToolbarWindow class. */
enum AirportToolbarWidgets : WidgetID {
	WID_AT_RUNWAY,   ///< Build runway button. The six piece buttons keep the order of AirportPiece.
	WID_AT_TAXIWAY,  ///< Build taxiway button.
	WID_AT_TERMINAL, ///< Build terminal button.
	WID_AT_STAND,    ///< Build stand button.
	WID_AT_HANGAR,   ///< Build hangar button.
	WID_AT_FUEL,     ///< Build fuel farm button.
	WID_AT_DEMOLISH, ///< Demolish button.
	WID_AT_REMOVE,   ///< Build or remove toggle of the piece buttons.
};

#endif /* WIDGETS_AIRPORT_WIDGET_H */
