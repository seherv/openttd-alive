/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_gui.h What other windows show of a line: its vehicles' states and the order rows a vehicle sees. */

#ifndef PEEP_LINE_GUI_H
#define PEEP_LINE_GUI_H

#include "../core/geometry_type.hpp"
#include "../gfx_type.h"
#include "../order_type.h"
#include "../palette_func.h"
#include "../station_type.h"
#include "../vehicle_type.h"
#include "../window_type.h"

#include <memory>
#include <optional>
#include <string>

class LineDiagram;
struct Line;
struct LineListView;
struct LinePlan;
struct Vehicle;
struct Window;
class NWidgetBase;
enum class LineDiagramRows : uint8_t;
enum class LineNoun : uint8_t;
enum class TooltipCloseCondition : uint8_t;

/** Colour of secondary text on a line window's ground. */
static constexpr ExtendedTextColour LINE_MUTED_TEXT{GREY_SCALE(4), ExtendedTextColourFlag::NoShade};

/** What line vehicle @p v is doing for its line, for its row in the group vehicle list. Empty when it is not a line member. */
std::string LineVehicleListState(const Vehicle *v);
/** The number an unnamed @p v shows after its line's name, in place of its unit number. 0 off a line or with Traditional vehicle names. */
uint16_t ShownLineNumber(const Vehicle *v);
VehicleType LineVehicleType(const Line &line);
std::string LineNounText(LineNoun noun, bool plural);
/** Minute of the day @p minute as HH:MM. */
std::string LineClockText(uint minute);

/**
 * The rows of a vehicle's order list its orders and timetable windows show: the typed rows, then under a divider the
 * rows its line makes. A vehicle on a loop both ways sees only its own way, without the jumps that close each way.
 */
struct LineShownRows {
	VehicleOrderID typed = 0;      ///< Rows [0, typed) are shown as typed.
	bool divider = false;          ///< A divider row sits over the made rows.
	VehicleOrderID made_first = 0; ///< Rows [made_first, made_end) are shown grey, made by the line.
	VehicleOrderID made_end = 0;
	bool closing_leg = true;       ///< The leg from the last shown row back to the first is a real one, not a hidden jump.

	VehicleOrderID MadeCount() const { return this->made_end - this->made_first; }
	bool IsMade(VehicleOrderID order) const { return order >= this->made_first && order < this->made_end; }
	/** Order window row of @p order, the order count for the 'End of Orders' row, or -1 when hidden. */
	int RowOfOrder(VehicleOrderID order, VehicleOrderID count) const;
	/** Order in order window row @p row: INVALID_VEH_ORDER_ID for the divider, the order count from the 'End of Orders' row on. */
	VehicleOrderID OrderOfRow(int row, VehicleOrderID count) const;
	/** Order window rows: the shown orders, the divider and 'End of Orders'. */
	int RowCount() const { return this->typed + (this->divider ? 1 : 0) + this->MadeCount() + 1; }
	/** The number the windows give order @p order, counted from 1 over the shown orders, 0 when hidden. */
	int NumberOf(VehicleOrderID order) const
	{
		if (order < this->typed) return order + 1;
		if (this->IsMade(order)) return this->typed + (order - this->made_first) + 1;
		return 0;
	}

	bool operator==(const LineShownRows &other) const = default;
};
/** The rows @p v's windows show of its order list, all of them when it runs no line. */
LineShownRows LineShownRowsOf(const Vehicle *v);
/** The rows a line's window shows through member @p v: the typed rows, then every row the line makes, both ways. */
LineShownRows LineStopsRowsOf(const Vehicle *v);
/** The number @p v's windows give order @p order, which on a line vehicle counts only the rows they show. */
int LineOrderNumber(const Vehicle *v, VehicleOrderID order);
/**
 * The names @p line's window calls its stops by. They leave the town's name off when every stop is in one town and what
 * is left still tells them apart.
 */
struct LineStopNames {
	std::string town{}; ///< The town's name left off, empty when the names stay whole.

	LineStopNames() = default;
	explicit LineStopNames(const Line &line);
	std::string Of(StationID station) const;
};

/** The divider text over the made rows of @p v's line: its way back, or the other way it runs. */
std::string LineMadeRowsText(const Vehicle *v, const LineStopNames &names = {});
/** The whole name of way @p way of @p line, as "Clockwise via Molina". */
std::string LineWayText(const Line &line, uint8_t way, const LineStopNames &names = {});

/** Height of a row in a line window's lists and of an hour on its timetable. */
int LineListRowHeight();
/** Height of a button with a text or a picture on a line window's messages. */
int LineButtonHeight();
/** Height of a line window's rows of buttons, which hold a picture each. */
int LineToolHeight();
/** Size of a line window's button that shows @p picture before text at most @p text_width wide. */
Dimension LineToolSize(SpriteID picture, uint text_width);
/** Fill @p r as the sunken ground a line window's lists stand on, a step darker than its buttons. */
void DrawLineWell(const Rect &r);
/** The shade a line colour shows in everywhere: the badge, the board and the map, as on the vehicles. */
PixelColour LinePixelColour(Colours colour);
/**
 * Draw @p front with its articulated parts in the middle of @p box, shrunk by halves until it fits the width and half
 * a box more than the height. A road vehicle or train shrinks to 1x at most, and is cut behind its front from there.
 * @return false when its set draws nothing for it.
 */
bool DrawVehiclePicture(const Vehicle *front, const Rect &box, bool face_right);
/** The picture for @p vt among the four in a row from @p train, in the order of the vehicle types. */
SpriteID VehicleTypePicture(SpriteID train, VehicleType vt);
/** Draw @p sprite in the middle of @p box, at the largest size up to the GUI scale that fits it, 1x at least. */
void DrawLinePicture(SpriteID sprite, PaletteID palette, const Rect &box);

/** The timetable half of a line window: title, plans, pager, day board, fleet and messages, in whichever window holds it. */
struct LinePanel {
	virtual ~LinePanel() = default;

	/** Follow a change of the line. Keeps what the player has open in the window. */
	virtual void Refresh() = 0;
	/** Catch up before a paint. */
	virtual void Prepare() = 0;
	virtual void Timeout() = 0;
	virtual void Draw(const Rect &r, WidgetID widget) const = 0;
	virtual std::optional<std::string> WidgetString(WidgetID widget) const = 0;

	/* These return whether @p widget is the panel's. */
	virtual bool SizeWidget(WidgetID widget, Dimension &size, const Dimension &padding, Dimension &fill, Dimension &resize) = 0;
	virtual bool Click(Point pt, WidgetID widget) = 0;
	virtual bool SelectItem(WidgetID widget, int index) = 0;
	virtual bool Tooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) = 0;
	/** Turn @p wheel notches over @p widget, down when positive. */
	virtual bool Wheel(int wheel, WidgetID widget) = 0;

	/* A press on a field or on the board's hours lasts until the button is let go of. */
	virtual void MoveHold(Point pt) = 0;
	virtual void EndHold() = 0;
	/** Forget the press and what it changed. False when nothing was held. */
	virtual bool CancelHold() = 0;
	/** Keep a press with the mouse, on every turn of the mouse loop. */
	virtual void FollowMouse() = 0;

	/** Give the line what the wheel left in a field, before the window closes. */
	virtual void Leave() = 0;

	/** The line's diagram, kept up to date here and drawn by the host beside its list of stops. */
	virtual const LineDiagram &Diagram() const = 0;

	/** Take the answer of a text box, none when it was cancelled. False when the open text box is not the panel's. */
	virtual bool AnswerQuery(const std::optional<std::string> &str) = 0;
	/** Whether the open text box is the panel's. */
	virtual bool HasQuery() const = 0;
};
/** The title bar of a line window, with its pencil and its sign. */
std::unique_ptr<NWidgetBase> MakeLineTitle();
/** The plans, the pager and the board of a line window, from under its title down to its route. */
std::unique_ptr<NWidgetBase> MakeLinePanel();
/** The line's vehicles and what buys and replaces them, the end of a line window's route row. */
std::unique_ptr<NWidgetBase> MakeLineFleet();
/** The rows of list widget @p list in @p w as drawn, for the diagram beside them. */
LineListView LineListViewOf(const Window &w, WidgetID list);
/**
 * The panel of @p line in @p host, whose nested tree already holds the MakeLinePanel widgets. Its diagram stands beside
 * the list in widget @p list, whose rows are @p rows.
 */
std::unique_ptr<LinePanel> NewLinePanel(Window &host, const Line &line, WidgetID list, LineDiagramRows rows);

/** Delete the typed order of call number @p call at @p station, since the orders are the line's master. */
void RemoveLineStop(const Line &line, StationID station, size_t call);
/** The vehicle whose orders the window of @p line edits, @p current if it still can. None on another company's line or one with no vehicles, whose window is the timetable half alone. */
const Vehicle *LineWindowMember(const Line &line, VehicleID current);
/** Open the window of @p line whose order half edits through @p member, in order_gui.cpp. */
Window *NewLineStopsWindow(const Line &line, const Vehicle &member);
/** Show the timetable half of @p line alone, in place of a window that edited through the line's last vehicle. */
void ShowLineTimetableHalf(const Line &line);
/** The panel of the line window numbered @p number that edits orders. Null with no such window. */
LinePanel *LineStopsPanel(WindowNumber number);
/* Forwards to the line window editing through a vehicle, since it is numbered by its line, not the vehicle. */
void InvalidateLineStopsOrders(const Vehicle *v, int data);
void SetLineStopsDirty(const Vehicle *v);
/** The member the line window numbered @p number edits through, for the map's route overlay. Null with no such window. */
const Vehicle *LineStopsVehicle(WindowNumber number);
void OnLineStopsVehicleDeleted(const Vehicle *gone);
void OnLineStopsVehicleReplaced(VehicleID old_id, const Vehicle *replacement);

#endif /* PEEP_LINE_GUI_H */
