/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_diagram.h A line's stops on its route with its vehicles where they are now, drawn at the side of a list's rows (REDESIGN.md Line board). */

#ifndef PEEP_LINE_DIAGRAM_H
#define PEEP_LINE_DIAGRAM_H

#include "../core/geometry_type.hpp"
#include "../station_type.h"
#include "../strings_type.h"
#include "../vehicle_type.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

struct Line;
struct LineStopNames;

/** Which rows the list beside a diagram has. */
enum class LineDiagramRows : uint8_t {
	Orders, ///< Every typed order, so a depot or a waypoint has a row with no stop on it.
	Stops,  ///< The stops alone.
};

/** A list as drawn, for the diagram to stand at the side where its rows start. */
struct LineListView {
	Rect area;          ///< The rows' ground, in window coordinates.
	int row_height = 0;
	int first_row = 0;  ///< The row on top.
};

/** A stop of the line and the list row it stands on. */
struct DiagramCall {
	int row = 0;
	StationID station = StationID::Invalid();
	bool operator==(const DiagramCall &) const = default;
};

/** The vehicle lanes of the diagram, each beside a rule. */
enum class DiagramLane : uint8_t {
	Down,        ///< Left of the stops' rule, going down the list.
	Up,          ///< Right of the stops' rule, coming back up.
	ClosingUp,   ///< On a loop's return rule: the leg from the last stop back to the first.
	ClosingDown, ///< On the return rule too: the other way of a loop both ways, from the first stop to the last.
};

/** A place on the diagram that vehicles share. */
struct DiagramPlace {
	DiagramLane lane = DiagramLane::Down;
	int slot = 0; ///< Half stops down from the first: even at a stop, odd between it and the next. Always 0 on the return rule.
	auto operator<=>(const DiagramPlace &) const = default;
};

/** One vehicle on the diagram. */
struct DiagramVehicle {
	VehicleID vehicle = VehicleID::Invalid();
	bool red = false; ///< Stopped, broken down or lost.
	bool operator==(const DiagramVehicle &) const = default;
};

/** The vehicles at one place, in vehicle order. */
struct DiagramGroup {
	DiagramPlace place;
	std::vector<DiagramVehicle> vehicles;
	bool operator==(const DiagramGroup &) const = default;
	bool Counted() const { return this->vehicles.size() > 1; }
	bool AnyRed() const { return std::ranges::any_of(this->vehicles, &DiagramVehicle::red); }
	/** The vehicle whose picture stands for the place: the first in trouble, else the first. */
	VehicleID Pictured() const
	{
		const auto red = std::ranges::find_if(this->vehicles, &DiagramVehicle::red);
		return red != this->vehicles.end() ? red->vehicle : this->vehicles.front().vehicle;
	}
};

/** What a point on the diagram hits: one vehicle, a counted group or a stop's mark. */
struct DiagramHit {
	const DiagramGroup *group = nullptr;
	VehicleID vehicle = VehicleID::Invalid();
	const DiagramCall *call = nullptr;

	explicit operator bool() const { return this->group != nullptr || this->call != nullptr; }
};

/** The diagram of one line. Its stops are read from the orders, as the rows beside it are, so the two always agree. */
class LineDiagram {
public:
	explicit LineDiagram(LineDiagramRows rows) : rows(rows) {}

	/** Follow the orders and vehicles of @p line as they are now. Returns whether the diagram changed. */
	bool Update(const Line &line);
	/** The line's stops that have a mark, in order. */
	const std::vector<DiagramCall> &Calls() const { return this->calls; }
	/** Width the diagram takes from the start of the rows, the same for every shape of @p line. */
	int Width(const Line &line) const;
	void Draw(const Line &line, const LineListView &view) const;
	DiagramHit HitAt(Point pt, const Line &line, const LineListView &view) const;
	/** Open what window point @p pt hits, or with @p ctrl show it on the map. False when it hits nothing. */
	bool Click(Point pt, bool ctrl, const Line &line, const LineListView &view) const;
	/** The words for what window point @p pt hits, none off the marks and vehicles. */
	std::optional<EncodedString> Tooltip(Point pt, const Line &line, const LineListView &view) const;
	/** Print the diagram as drawn for the test console, in screen coordinates, with the window at @p window. */
	void Print(const Line &line, const LineListView &view, const LineStopNames &names, Point window) const;

private:
	LineDiagramRows rows;
	std::vector<DiagramCall> calls;
	std::optional<int> closing_row; ///< Row of a loop's last call when that is its first stop again, where the ring closes.
	std::vector<DiagramGroup> groups;
};

/** Whether call @p call of @p count is where departures leave, drawn as a ring. */
bool DiagramCallIsEnd(const Line &line, int call, int count);
/** Height of a vehicle's picture in a line window's header, at 1x at least. */
int LineVehiclePictureHeight();

#endif /* PEEP_LINE_DIAGRAM_H */
