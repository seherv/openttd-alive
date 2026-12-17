/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_messages.h The messages at the foot of a line window: what keeps the line from running as timetabled, each with its fix. */

#ifndef PEEP_LINE_MESSAGES_H
#define PEEP_LINE_MESSAGES_H

#include "peep_line.h"
#include "peep_line_plan.h"
#include "../core/geometry_type.hpp"
#include "../gfx_type.h"
#include "../station_type.h"
#include "../strings_type.h"
#include "../tile_type.h"
#include "../vehicle_type.h"

#include <memory>
#include <string>
#include <vector>

struct LineStopNames;
struct Window;
class NWidgetBase;

/** What a message's button does. */
enum class LineFix : uint8_t {
	None,
	Buy,            ///< Open the buy window of the depot nearest a terminus.
	BuildDepot,     ///< No depot in reach of a terminus: show it and pick the depot tool.
	AddDeparture,
	ShorterHeadway,
	RemoveStop,
	Show,           ///< Scroll the main view to a place.
	ShowVehicle,
	Replace,
	FitSupply,      ///< Run as many departures a day as the stop fills, at set times, and stop waiting for a full load.
	Hours,          ///< Run the hours a shift needs, with the departure it needs at set times.
	End,
};

/** One message of a line window: a problem or a piece of news, the riders it costs and its fix. */
struct LineProblem {
	SpriteID picture;                ///< What kind of problem it is.
	std::string text;
	uint32_t lost = 0;               ///< Riders it cost, to sort by.
	bool severe = false;             ///< The line cannot run as set up: in white and listed first.
	bool news = false;               ///< Something to know, listed before the problems.
	LineDays days = LineDays::End;   ///< The plan it is about, End for the whole line.
	LineFix fix = LineFix::None;
	TileIndex tile = INVALID_TILE;   ///< The depot to buy at, the terminus with no depot, or the place to show.
	VehicleID vehicle = VehicleID::Invalid();
	uint8_t terminus = 0;
	uint16_t minute = 0;             ///< The departure to add, or the frequency to run.
	LinePeriod period = LinePeriod::Peak; ///< The period to run at that frequency.
	uint16_t departures = 0;         ///< Departures a day to run from the terminus.
	bool full_load = false;          ///< The line waits for full loads, which running those departures stops.
	StationID station = StationID::Invalid(); ///< The stop to remove.
	LineHours hours{};               ///< The hours to run.
};

/** A line's messages, worst first, or the text that stands for none. */
struct LineStatus {
	std::vector<LineProblem> problems;
	std::string empty;
};

/** The departures of @p line's @p days that nobody runs, none when it has no vehicles. */
std::vector<LineUncovered> LineUncoveredOn(const Line &line, LineDays days);
/** Buy a vehicle for @p line at the depot nearest @p terminus, or build a depot there when none is in reach. */
void BuyForLine(const Line &line, uint8_t terminus);
/** The widgets of a LineMessages, the last row of a line window, with its corner to resize by. */
std::unique_ptr<NWidgetBase> MakeLineMessages();

/** The messages in window @p host: three rows on the board's ground, the rest under the scrollbar. */
struct LineMessages {
	Window &host;
	LineStatus status{};
	int pressed = -1; ///< The message whose button shows pressed.

	/** Collect them anew, with @p tab the plan the window shows. */
	void Build(const Line &line, const LineStopNames &names, LineDays tab);
	void Draw(const Rect &r, const Line &line) const;
	void Click(Point pt, const Line &line);
	void Timeout();
	EncodedString Tooltip(Point pt, const Line &line) const;
	/** Print them with the screen position of each button on show, for the test console. */
	void Print(const Line &line) const;
	static int Height();

private:
	int First() const;
	int AtPoint(Point pt, const Rect &r) const;
	bool ShowsFix(const LineProblem &problem, const Line &line) const;
};

#endif /* PEEP_LINE_MESSAGES_H */
