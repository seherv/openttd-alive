/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file peep_line_day.h A line's day of departures in pages of hours, drawn as bars or as a station timetable (REDESIGN.md Line board). */

#ifndef PEEP_LINE_DAY_H
#define PEEP_LINE_DAY_H

#include "peep_line.h"
#include "../core/geometry_type.hpp"
#include "../gfx_type.h"
#include "../palette_func.h"
#include "../strings_type.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

struct LineStopNames;

/* The board's dark grounds and what is written on them. */
static constexpr PixelColour BOARD_GROUND = GREY_SCALE(3);
static constexpr PixelColour BOARD_BAND = GREY_SCALE(4);  ///< Every second hour.
static constexpr PixelColour BOARD_RULE = GREY_SCALE(6);
static constexpr PixelColour BOARD_PICKED = GREY_SCALE(7); ///< Behind the picked departure of the timetable.
static constexpr ExtendedTextColour BOARD_TEXT{GREY_SCALE(13), ExtendedTextColourFlag::NoShade};
static constexpr ExtendedTextColour BOARD_MUTED{GREY_SCALE(12), ExtendedTextColourFlag::NoShade};
static constexpr ExtendedTextColour BOARD_WHITE{PC_WHITE, ExtendedTextColourFlag::NoShade};
static constexpr ExtendedTextColour BOARD_BLACK{PC_BLACK, ExtendedTextColourFlag::NoShade};
static constexpr ExtendedTextColour BOARD_ORANGE{PC_ORANGE, ExtendedTextColourFlag::NoShade};

/** People a departure leaves waiting before a line window says so, since a few always miss it. */
static constexpr uint32_t LINE_SHOWN_LEFT_BEHIND = 10;

/** How busy each hour of the clock is, as the plan has it or as the player is painting it. */
struct LineHourLook {
	std::array<LinePeriod, 24> hours{};
	uint32_t by_hand = 0; ///< A bit for each hour the player set.
};

/** The ground @p period's hours stand on in company colour @p company, @p lift steps of 255 brighter. */
Colour LinePeriodColour(Colours company, LinePeriod period, int lift = 0);
/** Fill @p r with exactly @p colour, or the palette's nearest on an 8bpp screen. */
void FillExact(const Rect &r, Colour colour);
/** The white pencil beside what the player set by hand, at the start of @p r. */
void DrawByHand(const Rect &r);
int ByHandWidth();

/** One departure of a plan, with what it did on the last finished day of its kind. */
struct LineTimeCell {
	uint16_t minute = 0;
	bool runs = true;                ///< Inside the service hours.
	bool uncovered = false;          ///< Nobody runs it.
	bool no_drivers = false;         ///< For want of drivers at its hour, not of a vehicle.
	std::optional<uint64_t> carried; ///< People who boarded that day, or kilograms loaded on a freight line, when a vehicle took it.
	uint32_t left_behind = 0;        ///< People it left waiting that day, 0 below LINE_SHOWN_LEFT_BEHIND.
	bool stayed_in = false;          ///< That day it had nothing to carry and stayed in.

	uint64_t Wanted() const { return this->carried.value_or(0) + this->left_behind; }
};

/** Whole hours of a day that the board shows at once, counted from the day's first. */
struct LinePage {
	int first = 0;
	int hours = 0;
};

/** A line's day of departures, split into pages. */
struct LineDay {
	std::array<std::vector<LineTimeCell>, 2> lanes; ///< Per terminus, in the order they leave from the day's start.
	std::array<int, 2> usual_gap{};                 ///< Per terminus, the middle one of the gaps between its departures, in minutes.
	uint8_t termini = 1;
	int start_hour = 0;                             ///< Clock hour the day starts in: where the line opens.
	std::vector<LinePage> pages;
	uint64_t tallest = 1;                           ///< The most any departure had to carry that day, which every bar is drawn against.
	bool loads = false;                             ///< What departures carried is freight in kilograms, not people.
	bool running = false; ///< Its kind of day is the one now, so the clock shows on it.
	StringID last_day = STR_NULL;                   ///< The day the record is of, as "yesterday".

	/** Minutes from the day's start to clock minute @p minute. */
	int Offset(uint16_t minute) const;
	/** The page that shows clock minute @p minute, none outside the day. */
	std::optional<int> PageOf(uint16_t minute) const;
	bool HasEmptyEnd() const { return this->lanes[0].empty() || (this->termini == 2 && this->lanes[1].empty()); }
	const LineTimeCell *Find(uint8_t terminus, int minute) const;
};

/** The departures of @p line's plan for @p days, each with its record. @p uncovered are the ones nobody runs. */
LineDay BuildLineDay(const Line &line, LineDays days, const std::vector<LineUncovered> &uncovered);
/** The last finished day of kind @p days on @p line, as "yesterday" or "on the last weekday". */
StringID LineLastDayText(const Line &line, LineDays days);

/** What the player picked on the board: an end, and a departure of it when @p minute is not -1. */
struct LinePick {
	uint8_t terminus = 0;
	int minute = -1;
	bool operator==(const LinePick &) const = default;
};

/** One thing to point at on the board: a departure, or the departures of an hour that found no room in it. */
struct LineDayMark {
	uint8_t terminus = 0;
	size_t first = 0;          ///< Index in the lane of the departure, or of the first hidden one.
	size_t count = 1;          ///< More than one, or @p hidden, when it stands for departures with no room.
	bool hidden = false;       ///< Written as "+N".
	Rect hit{};                ///< Where a click picks it, in window coordinates as every rect here.
	std::optional<Rect> label; ///< Its minute, or "+N".
	std::optional<Rect> note;  ///< What it carried, in small type.
	std::optional<Rect> bar;
	std::optional<Rect> cap;   ///< The people it left behind, on top of the bar.
	std::optional<Rect> dash;  ///< It stayed in.
	std::optional<Rect> tick;  ///< Nobody runs it, and its minute found no room to say so.
};

/** One page of a line's day in rectangle @p area. Drawing, clicks and tooltips all go by the marks it places. */
struct LineBoard {
	const Line &line;
	const LineDay &day;
	const LineStopNames &names;
	Rect area;
	int page = 0;
	bool timetable = false;  ///< The station timetable, else the bars.
	bool adds_times = false; ///< A typed time goes to the picked end, so its sign is lit.
	std::optional<LineHourLook> look{}; ///< What its hours stand on, none when they have no periods.

	std::vector<LineDayMark> Marks() const;
	/** Draw the page, with @p empty in the part of an end that has no departures. */
	void Draw(const LinePick &pick, const std::string &empty) const;
	/** What end @p terminus is called on its sign, nothing on a line with no stops. */
	std::string EndText(uint8_t terminus) const;
	const LineTimeCell &CellOf(const LineDayMark &mark) const { return this->day.lanes[mark.terminus][mark.first]; }
	/** What a click at window point @p pt picks, with @p pick the one before: an end's ground picks the end alone. */
	std::optional<LinePick> PickAt(Point pt, const LinePick &pick) const;
	/** The page's hour whose free ground is under window point @p pt. None on a departure or a sign, and when hours have no periods. */
	std::optional<int> HourAt(Point pt) const;
	/** The page's hour nearest window point @p pt, for a drag that began on one. */
	int HourNear(Point pt) const;
	/** The clock hour of the page's hour @p hour. */
	int ClockHour(int hour) const { return (this->day.start_hour + this->day.pages[this->page].first + hour) % 24; }
	std::optional<EncodedString> Tooltip(Point pt) const;

	/** Height a board needs for either view at its longest page, frame included. */
	static int Height();

private:
	Rect Plot() const;
	Rect Lane(uint8_t terminus) const;
	Rect Sign(uint8_t terminus) const;
	std::vector<LineDayMark> BarMarks(uint8_t terminus) const;
	std::vector<LineDayMark> TimetableMarks(uint8_t terminus) const;
	void PlaceRow(std::vector<LineDayMark> &marks, uint8_t terminus, size_t first, size_t count, const Rect &row) const;
	Rect HourRow(uint8_t terminus, int hour) const;
	int MinuteX(int offset) const;
	void DrawBarGround() const;
	void DrawTimetableGround() const;
	void DrawSign(uint8_t terminus, const LinePick &pick) const;
	void DrawReadout(const Rect &r, const LineTimeCell &cell) const;
	void DrawMark(const LineDayMark &mark, const LinePick &pick) const;
	std::string NoteText(const LineTimeCell &cell) const;
};

/** The pager's button of page @p page in @p area. */
Rect LinePageButton(const Rect &area, const LineDay &day, int page);
/** Draw a button a page in @p area, each with its hours and its part of the day small. */
void DrawLinePager(const Rect &area, const Line &line, const LineDay &day, int page);
/** The hours of @p page, as "05 to 11". */
std::string LinePageText(const LineDay &day, int page);

/** Print the departures on every page of @p board for the test console, in screen coordinates, with the window at @p window. */
void PrintLineDay(LineBoard board, Point window);
/** The load beside a departure, @p kilograms rounded to tenths of a tonne. */
std::string LineLoadText(uint64_t kilograms);

#endif /* PEEP_LINE_DAY_H */
