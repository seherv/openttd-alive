"""Mockup sheets of the whole line window: periods on top, vehicles by the route, messages at the bottom (docs/design/timetable-periods.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_layout.py <clean 1920x1200 map shot> <out dir>
"""
import sys
from dataclasses import dataclass, replace
from enum import StrEnum
from pathlib import Path

from game_window import BLACK, CAPTION_HEIGHT, ORANGE, WHITE, Align, Box, text_width
from line_day import DayState, draw_stops
from line_hours import FESTIVE_EVENING, GROUND, LEVELS, NAMES, PACES, Level, Look, day_state, draw_board, draw_pager, draw_pencil, draw_sheets, fill_ground
from line_pages import BOARD_HEIGHT, PAGER_HEIGHT, draw_tools
from line_window import ICON_BUTTON, SCROLLBAR, SILVER, SLATE, SLATE_RULE, TEXT_BUTTON, LineCanvas, Problem

FIELD_WIDTH = 72
GAP = 8
GROUP_GAP = 20
ROW = TEXT_BUTTON + 2
STOPS_HEIGHT = 166
MESSAGE_ROWS = 3
MESSAGE_ROW = 23
FIX_WIDTH = 142
VIEW_WIDTH = 34
LEAVE_WIDTH = 200
TAB_WIDTH = 112
CLOSE_WIDTH = 19
CAPTION_BUTTONS = 60
BREAK_HEIGHT = 10
LABEL_INSET = 3
FIELD_GAP = 12
FLEET_BUTTON = 36
PENCIL_WIDTH = 20
CODE = "PM 3"
WAY = "La Ribera to Calle Nueva"
BUSES = {Level.PEAK: 10, Level.OFF_PEAK: 5, Level.LOW: 3}
TOMORROW = Problem("clock", "", "Timetable changes run from tomorrow", "")
ALL_WELL = Problem("passengers", "", "All departures covered, 1,240 riders yesterday", "")
FESTIVAL_AHEAD = Problem("clock", "", "Festival in Puerto de la Merced from 14 to 16 August, peak hours until 05:00", "")
BY_RIDERS = "as riders need"
BY_HAND = "at times I set"


class Days(StrEnum):
	"""A tab: days that share their hours and frequencies."""
	WEEKDAYS = "Weekdays"
	WEEKEND = "Weekend"
	FESTIVAL = "Festival"


@dataclass(frozen=True)
class Service:
	"""What the top bar says about the days it shows.

	Args:
		leave: The Leave box's choice.
		opens: The first departure.
		closes: The last departure, the same as the first when the line runs round the clock.
		days: The tab on show, which has its own hours and frequencies.
		paces_by_hand: The periods with a pencil.
	"""
	leave: str = BY_RIDERS
	opens: str = "05:00"
	closes: str = "00:00"
	days: Days = Days.WEEKDAYS
	paces_by_hand: frozenset[Level] = frozenset({Level.PEAK})


def troubled() -> DayState:
	state = day_state()
	return replace(state, line=replace(state.line, vehicles=8, needed=10, problems=[TOMORROW, *state.line.problems]))


def quiet() -> DayState:
	state = day_state()
	return replace(state, line=replace(state.line, vehicles=10, needed=10, problems=[ALL_WELL]))


def festival() -> DayState:
	state = day_state(festive=True)
	return replace(state, line=replace(state.line, vehicles=10, needed=10, problems=[FESTIVAL_AHEAD, ALL_WELL]))


def draw_message(canvas: LineCanvas, row: Box, message: Problem) -> None:
	canvas.icon(message.icon, Box(row.x + 6, row.y, 24, row.height))
	canvas.text(Box(row.x + 40, row.y, row.width - FIX_WIDTH - 48, row.height), message.text_short, SILVER)
	if message.fix:
		canvas.button(Box(row.right - FIX_WIDTH, row.y, FIX_WIDTH, row.height), message.fix)


def draw_messages(canvas: LineCanvas, window: Box, y: int, messages: list[Problem]) -> int:
	"""The line's messages on the board's dark ground, the newest change first."""
	box = Box(window.x, y, window.width, MESSAGE_ROWS * MESSAGE_ROW + 2)
	well = Box(box.x, box.y, box.width - SCROLLBAR, box.height)
	canvas.well(well, SLATE)
	inner = well.inset(1, 1)
	for index, message in enumerate(messages[:MESSAGE_ROWS]):
		row = Box(inner.x, inner.y + index * MESSAGE_ROW, inner.width, MESSAGE_ROW)
		if index:
			canvas.draw.line((row.x, row.y, row.right - 1, row.y), fill=SLATE_RULE)
		draw_message(canvas, row, message)
	corner = 18
	canvas.scrollbar(Box(well.right, box.y, SCROLLBAR, box.height - corner), 0, min(MESSAGE_ROWS / len(messages), 1))
	canvas.panel(Box(well.right, box.bottom - corner, SCROLLBAR, corner))
	canvas.resize_corner(Box(window.x, window.y, window.width, box.bottom - window.y))
	return box.bottom


def draw_period(canvas: LineCanvas, box: Box, level: Level, state: DayState, look: Look, service: Service) -> None:
	"""A period's name flat on its own ground, which makes it the board's key, above its frequency and how many vehicles that frequency needs."""
	name = Box(box.x, box.y + LABEL_INSET, box.width, ROW - LABEL_INSET)
	fill_ground(canvas, name, GROUND[level], look.company)
	x = canvas.text(Box(name.x + GAP, name.y, name.width, name.height), NAMES[level], WHITE)
	if level in service.paces_by_hand:
		draw_pencil(canvas, Box(x + 2, name.y, PENCIL_WIDTH, name.height))
	row = Box(box.x, name.bottom, box.width, ROW)
	x = canvas.number_box(row.x, row, f"{PACES[level]} min", FIELD_WIDTH) + FIELD_GAP
	short = BUSES[level] > state.line.vehicles
	canvas.text(Box(x, row.y, box.right - x, row.height), f"{BUSES[level]} {state.line.nouns}", ORANGE if short else BLACK)


def draw_periods(canvas: LineCanvas, box: Box, state: DayState, look: Look, service: Service) -> None:
	width = (box.width + GAP) // len(LEVELS)
	for index, level in enumerate(LEVELS):
		draw_period(canvas, Box(box.x + index * width, box.y, width - GAP, box.height), level, state, look, service)


def draw_time_tools(canvas: LineCanvas, row: Box) -> None:
	x = row.x
	for icon, label in (("plus", "Add time"), ("trash", "Remove time")):
		width = text_width(label) + 46
		canvas.icon_button(Box(x, row.y, width, row.height), icon, label)
		x += width
	canvas.button(Box(x, row.y, text_width("Mirror") + 46, row.height), "Mirror")


def draw_views(canvas: LineCanvas, right: int, row: Box, table: bool) -> None:
	"""The two pictures that turn the board between bars and a timetable."""
	left = right - 2 * VIEW_WIDTH
	for index in range(2):
		pressed = index == int(table)
		button = Box(left + index * VIEW_WIDTH, row.y, VIEW_WIDTH, row.height)
		canvas.panel(button, pressed=pressed)
		ink = WHITE if pressed else BLACK
		x, y = button.x + 10, button.y + (button.height - 13) // 2
		for column in range(4 if index == 0 else 3):
			if index == 0:
				canvas.draw.rectangle((x + column * 4, y + (6, 1, 3, 8)[column], x + column * 4 + 2, y + 12), fill=ink)
				continue
			for line in range(3):
				canvas.draw.rectangle((x + column * 5, y + line * 5, x + column * 5 + 3, y + line * 5 + 2), fill=ink)


def draw_tabs(canvas: LineCanvas, row: Box, shown: Days) -> None:
	"""The days as tabs, the one on show on the board's dark ground."""
	x = row.x
	for days in Days:
		tab = Box(x, row.y, TAB_WIDTH, row.height)
		current = days == shown
		canvas.panel(tab, pressed=current, fill=SLATE if current else None)
		canvas.text(Box(tab.x + (tab.width - text_width(days)) // 2, tab.y, tab.width, tab.height), days, WHITE if current else BLACK)
		x = tab.right


def draw_day_bar(canvas: LineCanvas, row: Box, look: Look, service: Service) -> None:
	"""The tabs at the left end of a bar of their own, the views at its right end."""
	canvas.panel(row)
	draw_tabs(canvas, row, service.days)
	draw_views(canvas, row.right, row, look.table)


def draw_hours(canvas: LineCanvas, box: Box, service: Service) -> int:
	"""How the line leaves over its first and last departure. Returns the right edge."""
	row = Box(box.x, box.y, box.width, ROW)
	below = replace(row, y=row.bottom)
	words = row.x + GAP
	fields = words + text_width("Leave") + FIELD_GAP
	canvas.text(Box(words, row.y, 80, row.height), "Leave")
	canvas.dropdown(Box(fields, row.y, LEAVE_WIDTH, row.height), service.leave)
	canvas.text(Box(words, below.y, 80, below.height), "from")
	canvas.number_box(fields, below, service.opens, FIELD_WIDTH)
	closes = fields + LEAVE_WIDTH - FIELD_WIDTH
	canvas.text(Box(fields + (LEAVE_WIDTH - text_width("to")) // 2, below.y, 80, below.height), "to")
	canvas.number_box(closes, below, service.closes, FIELD_WIDTH)
	return fields + LEAVE_WIDTH + GROUP_GAP


def draw_top(canvas: LineCanvas, box: Box, state: DayState, look: Look, service: Service) -> None:
	"""Two columns: when the line runs, and how often in each period."""
	canvas.panel(box)
	left = draw_hours(canvas, box, service)
	inner = Box(left, box.y, box.right - left - GAP, box.height)
	if look.typed:
		draw_time_tools(canvas, Box(inner.x, inner.y, inner.width, ROW))
		return
	draw_periods(canvas, inner, state, look, service)


def draw_fleet(canvas: LineCanvas, right: int, row: Box, state: DayState) -> None:
	"""The vehicles the line has and needs, and the buttons that change them."""
	line = state.line
	for index, icon in enumerate(("bus_replace", "buy")):
		canvas.icon_button(Box(right - (index + 1) * FLEET_BUTTON, row.y, FLEET_BUTTON, row.height), icon)
	needs = Box(right - 2 * FLEET_BUTTON - GROUP_GAP - text_width("needs 88"), row.y, text_width("needs 88"), row.height)
	if line.vehicles < line.needed:
		canvas.text(needs, f"needs {line.needed}", ORANGE)
	count = Box(needs.x - GROUP_GAP - text_width(f"88 {line.nouns}"), row.y, text_width(f"88 {line.nouns}"), row.height)
	canvas.text(count, f"{line.vehicles} {line.nouns}")
	canvas.icon(f"{line.picture}_right", Box(count.x - 12 - 36, row.y, 36, row.height), Align.END)


def draw_sign(canvas: LineCanvas, x: int, row: Box) -> int:
	"""The line's code on its colour, a button that opens the colour list. Returns its right edge."""
	button = Box(x, row.y, text_width(CODE) + 2 * GAP, row.height)
	canvas.sign(button, CODE)
	return button.right


def draw_title(canvas: LineCanvas, window: Box) -> None:
	"""The title bar, with the pencil where a station's and a vehicle's window have it and the sign in front of the way."""
	row = Box(window.x, window.y, window.width, CAPTION_HEIGHT)
	canvas.caption(row, "", resizable=True)
	pencil = Box(row.x + CLOSE_WIDTH, row.y, VIEW_WIDTH - GAP, row.height)
	canvas.icon_button(pencil, "pencil")
	x = draw_sign(canvas, pencil.right, row)
	canvas.text(Box(x + GAP, row.y, row.right - CAPTION_BUTTONS - x - GAP, row.height), WAY, WHITE)


def draw_route_row(canvas: LineCanvas, row: Box, state: DayState) -> None:
	canvas.panel(row)
	x = canvas.text(Box(row.x + GAP, row.y, 80, row.height), "Route") + GROUP_GAP // 2
	for icon, label, pressed in (("loop", "Loop", False), ("both", "Back and forth", True)):
		width = text_width(label) + 46
		button = Box(x, row.y, width, row.height)
		canvas.panel(button, pressed)
		icon_right = canvas.icon(icon, Box(button.x + GAP, row.y, 20, row.height))
		canvas.text(Box(icon_right + GAP, row.y, width, row.height), label, WHITE if pressed else BLACK)
		x += width
	slot = Box(row.x, row.y + (row.height - TEXT_BUTTON) // 2, row.width, TEXT_BUTTON)
	x = canvas.switch(x + GROUP_GAP, slot, on=False) + GAP
	canvas.text(Box(x, row.y, 120, row.height), "Both ways", canvas.theme.dark)
	draw_fleet(canvas, row.right, row, state)


def draw_window(canvas: LineCanvas, window: Box, state: DayState, look: Look, service: Service) -> int:
	"""When the line runs above, where it goes below, and a break between the two."""
	draw_title(canvas, window)
	days = Box(window.x, window.y + CAPTION_HEIGHT, window.width, ROW)
	draw_day_bar(canvas, days, look, service)
	top = Box(window.x, days.bottom, window.width, 2 * ROW)
	draw_top(canvas, top, state, look, service)
	pager = Box(window.x, top.bottom, window.width, PAGER_HEIGHT)
	draw_pager(canvas, pager, state, look)
	board = Box(window.x, pager.bottom, window.width, BOARD_HEIGHT)
	draw_board(canvas, board, state, look)
	canvas.draw.rectangle((window.x, board.bottom, window.right - 1, board.bottom + BREAK_HEIGHT - 1), fill=canvas.theme.dark)
	route = Box(window.x, board.bottom + BREAK_HEIGHT, window.width, ICON_BUTTON)
	draw_route_row(canvas, route, state)
	stops = Box(window.x, route.bottom, window.width, STOPS_HEIGHT)
	draw_stops(canvas, stops, state)
	return draw_messages(canvas, window, draw_tools(canvas, window, stops.bottom, last=False), state.line.problems)


def draw_day(canvas: LineCanvas, window: Box) -> int:
	return draw_window(canvas, window, troubled(), Look(), Service())


def draw_festival(canvas: LineCanvas, window: Box) -> int:
	look = Look(festive=True, page=FESTIVE_EVENING, painted=frozenset())
	service = Service(closes="05:00", days=Days.FESTIVAL, paces_by_hand=frozenset())
	return draw_window(canvas, window, festival(), look, service)


def draw_typed(canvas: LineCanvas, window: Box) -> int:
	return draw_window(canvas, window, quiet(), Look(table=True, typed=True), Service(leave=BY_HAND))


def main() -> None:
	map_shot, out_dir = (Path(argument) for argument in sys.argv[1:3])
	draw_sheets(map_shot, out_dir, {"line-window-day": draw_day, "line-window-festival": draw_festival, "line-window-times": draw_typed})


if __name__ == "__main__":
	main()
