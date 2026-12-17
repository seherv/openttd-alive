/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_badge.h A line's badge: its code on its colour, with square ends on ours and round ends on another company's. */

#ifndef PEEPS_PEEP_LINE_BADGE_H
#define PEEPS_PEEP_LINE_BADGE_H

#include "../core/geometry_type.hpp"
#include "../gfx_type.h"
#include "../station_type.h"
#include "../widget_type.h"
#include "peep_line.h"

#include <string>
#include <vector>

struct Window;

/** What one badge shows, so its size and its drawing read the same. */
struct LineBadge {
	std::string text;
	Colours colour;
	bool ours;     ///< Whether the line is the local company's.
	uint stop = 0; ///< The stop's number on a white plate, 0 for none.

	bool operator==(const LineBadge &other) const = default;
};

/** @p line's badge, with the number of @p stop on it when the line is a train or tram line that calls there. */
LineBadge LineBadgeOf(const Line &line, StationID stop = StationID::Invalid());
Dimension LineBadgeSize(const LineBadge &badge);
/** Draw @p badge over all of @p r. */
void DrawLineBadge(const Rect &r, const LineBadge &badge);

/** Size of the button that shows @p line's badge and opens its window. Null gives the height alone. */
Dimension LineButtonSize(const Line *line);
/** Draw the face of @p line's button in widget rect @p r. */
void DrawLineButton(const Rect &r, const Line &line);
/** Lay @p w out again when @p line's badge no longer has the width its button @p widget was given. */
void FitLineButton(Window &w, WidgetID widget, const Line *line);

/** One line's badge beside a station's map sign. */
struct SignBadge {
	LineBadge badge;
	LineID line;
	int left;  ///< Pixels from the sign's right edge to its left edge.
	int right; ///< One past its last pixel, measured alike.

	bool operator==(const SignBadge &other) const = default;
};

/** What stands beside one station's map sign. Drawing, clicks, repaints and the search for signs all read it. */
struct SignBadges {
	std::vector<SignBadge> badges;
	uint more = 0; ///< Lines past the last badge, counted in a box of their own.
	int width = 0; ///< From the sign's right edge to the end of the row.

	bool operator==(const SignBadges &other) const = default;
};

/** The badges may no longer be what the lines say. They are built again before the next frame. */
void MarkSignBadgesOld();
/** Bring every sign's badges up to date and repaint the changed ones. Main thread only, since drawing threads read them. */
void PrepareSignBadges();
/** The badges beside @p station's sign, or null without any. */
const SignBadges *BadgesOfSign(StationID station);
/** Width of the widest row beside any sign. */
int WidestSignBadges();
/** The line whose badge is @p x pixels right of @p station's sign, or invalid. */
LineID SignLineAt(StationID station, int x);
/** Draw @p badges in @p r, as coloured text alone when @p see_through. */
void DrawSignBadges(const Rect &r, const SignBadges &badges, bool see_through);
/** How many stations have badges other than ones built now, not counting a rebuild that is already due. */
uint CountStaleSignBadges();

#endif /* PEEPS_PEEP_LINE_BADGE_H */
