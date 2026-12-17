"""Mockup sheets of a calmer day board for the line window, turned in pages (docs/ui/line-window-look.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_pages.py <clean 1920x1200 map shot> <out dir>
"""
import sys
from collections.abc import Callable
from dataclasses import dataclass, replace
from itertools import pairwise
from pathlib import Path

import game_window
from game_window import BLACK, ORANGE, REPO_ROOT, WHITE, Box, text_width
from line_day import BUSY, NIGHT, RING, SHORT, TYPED, DayState, draw_counts, draw_leave_bar, draw_readout, draw_route_row, draw_stops
from line_window import (
	FAINT,
	GREY,
	ICON_BUTTON,
	LINE,
	LINE_LIGHT,
	MARGIN,
	SILVER,
	SLATE,
	SLATE_BAND,
	SLATE_RULE,
	SMALL_FONT,
	TEXT_BUTTON,
	End,
	LineCanvas,
	draw_caption,
	draw_problems,
	hours_of,
	load_icons,
)
from PIL import Image, ImageFont

GUI_175_TEXT = 17
WINDOW_WIDTH = 1069
SHEET_WIDTH = WINDOW_WIDTH + 2 * MARGIN
HEADER_HEIGHT = 69
IDENTITY_WIDTH = 300
PAGE_HOURS = 6
PAGER_HEIGHT = 34
PAGER_ARROW = 24
BOARD_HEIGHT = 190
AXIS_HEIGHT = 20
SIGN_HEIGHT = 20
MINUTE_HEIGHT = 18
POSTER_ROW = 22
HOUR_COLUMN = 36
WIDE_SLOT = 28
WIDE_BAR = 18
WIDE_POSTER = 50
SPARSE_GAP = 170
LANE_GAP = 5
QUARTER = 15
TOOLS = (("arrow", "Go to", True), ("trash", "Delete", False), ("nonstop", "Non-stop", True), ("load", "Full load", True), ("unload", "Unload", True),
	("clock", "Wait", False), ("refit", "Refit", True), ("pages", "Manage", True))


@dataclass(frozen=True)
class Page:
	"""The hours of the day the board shows."""
	first: int
	last: int

	def holds(self, minute: int) -> bool:
		return self.first <= minute // 60 <= self.last


type BoardDrawer = Callable[[LineCanvas, Box, DayState, Page], None]
type HoursDrawer = Callable[[LineCanvas, Box, DayState, Page, int], None]
type RowGroundDrawer = Callable[[LineCanvas, Box, int, bool], None]


def pages_of(state: DayState) -> list[Page]:
	first, last = hours_of(state.line)
	return [Page(hour, hour + PAGE_HOURS - 1) for hour in range(first, last + 1, PAGE_HOURS)]


def closest_gap(end: End) -> int:
	return min((later - earlier for earlier, later in pairwise(sorted(end.departures))), default=60)


def tallest_of(state: DayState) -> int:
	return max(riders or 0 for end in state.line.ends for riders in end.departures.values())


def draw_identity(canvas: LineCanvas, box: Box, state: DayState) -> None:
	line = state.line
	canvas.panel(box)
	canvas.badge(Box(box.x + 6, box.y + 6, 44, ICON_BUTTON), line.number)
	x = canvas.icon(f"{line.picture}_right", Box(box.x + 58, box.y + 6, 36, ICON_BUTTON)) + 8
	canvas.text(Box(x, box.y + 6, 120, ICON_BUTTON), f"{line.vehicles} {line.nouns}")
	if line.vehicles < line.needed:
		canvas.text(Box(x, box.y + 36, 120, ICON_BUTTON), f"needs {line.needed}", ORANGE)
	for index, icon in enumerate(("buy", "undo", "pencil")):
		canvas.icon_button(Box(box.right - 6 - ICON_BUTTON * (3 - index), box.y + 6, ICON_BUTTON, ICON_BUTTON), icon)


def draw_pager(canvas: LineCanvas, box: Box, state: DayState, page: Page) -> None:
	"""The whole day small, a button a page: turns the board, and shows in orange what waits on the other pages."""
	for side, label in ((Box(box.x, box.y, PAGER_ARROW, box.height), "left"), (Box(box.right - PAGER_ARROW, box.y, PAGER_ARROW, box.height), "right")):
		canvas.panel(side)
		middle_x, middle_y = side.x + side.width // 2, side.y + side.height // 2
		for step in range(5):
			x = middle_x - 2 + step if label == "left" else middle_x + 2 - step
			canvas.draw.line((x, middle_y - step, x, middle_y + step), fill=BLACK)
	pages = pages_of(state)
	days = Box(box.x + PAGER_ARROW, box.y, box.width - 2 * PAGER_ARROW, box.height)
	width = days.width // len(pages)
	tallest = tallest_of(state)
	for index, shown in enumerate(pages):
		right = days.right if index == len(pages) - 1 else days.x + (index + 1) * width
		button = Box(days.x + index * width, box.y, right - days.x - index * width, box.height)
		current = shown == page
		canvas.panel(button, pressed=current, fill=SLATE if current else None)
		canvas.text(Box(button.x + 8, button.y, 90, button.height), f"{shown.first % 24:02} to {(shown.last + 1) % 24:02}", WHITE if current else BLACK)
		chart = Box(button.x + 88, button.y + 4, button.width - 96, button.height - 8)
		floor = chart.bottom
		for end_index, end in enumerate(state.line.ends):
			for minute, riders in end.departures.items():
				if not shown.holds(minute):
					continue
				x = chart.x + round((minute / 60 - shown.first) * chart.width / PAGE_HOURS) + end_index * 2
				if riders is None:
					canvas.draw.rectangle((x, floor - 3, x + 1, floor - 1), fill=ORANGE)
					continue
				top = floor - max(2, round(riders / tallest * (chart.height - 4)))
				canvas.draw.rectangle((x, top, x + 1, floor - 1), fill=LINE)
				if minute in end.left_behind:
					canvas.draw.rectangle((x, top - 4, x + 1, top - 1), fill=ORANGE)
		if shown.holds(state.now):
			x = chart.x + round((state.now / 60 - shown.first) * chart.width / PAGE_HOURS)
			canvas.draw.line((x, button.y + 2, x, button.bottom - 3), fill=WHITE)


def draw_hours(canvas: LineCanvas, box: Box, state: DayState, page: Page, pitch: int) -> None:
	for index in range(page.last - page.first + 1):
		hour = page.first + index
		column = Box(box.x + index * pitch, box.y, pitch, box.height)
		if index % 2 == 0:
			canvas.draw.rectangle((column.x, column.y, column.right - 1, column.bottom - 1), fill=SLATE_BAND)
		now = hour == state.now // 60
		canvas.text(Box(column.x + 6, column.y, pitch, AXIS_HEIGHT - 2), f"{hour % 24:02}", WHITE if now else FAINT)


def draw_bar_page(canvas: LineCanvas, box: Box, state: DayState, page: Page, hours: HoursDrawer = draw_hours, wide_slot: int = WIDE_SLOT) -> None:
	"""A bar a departure with its own minute under it, orange with no bar where no vehicle runs."""
	canvas.well(box, SLATE)
	pitch = (box.width - 8) // PAGE_HOURS
	plot = Box(box.x + 4, box.y + 2, pitch * PAGE_HOURS, box.height - 4)
	hours(canvas, plot, state, page, pitch)
	tallest = tallest_of(state)
	lane = (plot.height - AXIS_HEIGHT) // len(state.line.ends)
	for index, end in enumerate(state.line.ends):
		y = plot.y + AXIS_HEIGHT + index * lane + LANE_GAP
		canvas.sign(Box(plot.x, y, text_width(end.name) + 22, SIGN_HEIGHT - 2), end.name)
		selected = state.selected_minute if index == 0 else None
		if selected is not None and page.holds(selected):
			draw_readout(canvas, Box(plot.x, y, plot.width, SIGN_HEIGHT - 2), end, selected)
		floor = y + lane - LANE_GAP - MINUTE_HEIGHT
		canvas.draw.line((plot.x, floor, plot.right - 1, floor), fill=SLATE_RULE)
		slot = pitch * closest_gap(end) / 60
		bar_width = min(round(slot) - 3, WIDE_BAR)
		room = floor - y - SIGN_HEIGHT - 8
		labels: list[tuple[int, int, int]] = []
		for minute, riders in end.departures.items():
			if not page.holds(minute):
				continue
			x = plot.x + round((minute / 60 - page.first) * pitch) + 2
			chosen = minute == selected
			colour = WHITE if chosen else ORANGE if riders is None else SILVER
			written = f"{minute % 60:02}"
			if slot >= wide_slot or minute % QUARTER == 0:
				middle = max(x + (bar_width - text_width(written)) // 2, plot.x)
				canvas.text(Box(middle, floor + 1, 40, MINUTE_HEIGHT), written, colour)
			if riders is None:
				continue
			top = floor - max(3, round(riders / tallest * room))
			canvas.draw.rectangle((x, top, x + bar_width - 1, floor - 1), fill=WHITE if chosen else LINE, outline=WHITE if chosen else LINE_LIGHT)
			behind = end.left_behind.get(minute, 0)
			if behind:
				cap = max(3, round(behind / tallest * room))
				canvas.draw.rectangle((x, top - cap, x + bar_width - 1, top - 1), fill=ORANGE)
				top -= cap
			labels.append((riders, x + round((bar_width - SMALL_FONT.getlength(str(riders))) / 2), top - 2))
		draw_counts(canvas, labels, 4 if slot >= wide_slot else SPARSE_GAP)
	if page.holds(state.now):
		x = plot.x + round((state.now / 60 - page.first) * pitch)
		canvas.draw.line((x, plot.y + AXIS_HEIGHT, x, plot.bottom - 1), fill=SILVER)


def draw_row_ground(canvas: LineCanvas, row: Box, hour: int, banded: bool) -> None:
	if banded:
		canvas.draw.rectangle((row.x, row.y, row.right - 1, row.bottom - 1), fill=SLATE_BAND)


def draw_poster_page(canvas: LineCanvas, box: Box, state: DayState, page: Page, row_ground: RowGroundDrawer = draw_row_ground) -> None:
	"""The timetable as a stop's poster: a row an hour, a column an end, each minute with its riders small beside it."""
	canvas.well(box, SLATE)
	ends = state.line.ends
	width = (box.width - 4) // len(ends)
	top = box.y + 2
	row = (box.height - 4 - POSTER_ROW) // PAGE_HOURS
	for index, end in enumerate(ends):
		column = Box(box.x + 2 + index * width, top, width - (2 if index < len(ends) - 1 else 0), box.height - 4)
		canvas.sign(Box(column.x, column.y, column.width, POSTER_ROW), end.name)
		minute_width = (column.width - HOUR_COLUMN - 4) / 60
		close = minute_width * closest_gap(end)
		for offset in range(PAGE_HOURS):
			hour = page.first + offset
			line = Box(column.x, column.y + POSTER_ROW + offset * row, column.width, row)
			row_ground(canvas, line, hour, offset % 2 == 0)
			now = hour == state.now // 60
			if now:
				canvas.draw.rectangle((line.x, line.y, line.x + HOUR_COLUMN - 6, line.bottom - 1), fill=SILVER)
			canvas.text(Box(line.x + 6, line.y, HOUR_COLUMN, row), f"{hour % 24:02}", BLACK if now else FAINT)
			for minute in sorted(end.departures):
				if minute // 60 != hour:
					continue
				riders = end.departures[minute]
				chosen = minute == state.selected_minute and index == 0
				x = line.x + HOUR_COLUMN + round(minute % 60 * minute_width)
				if chosen:
					canvas.draw.rectangle((x - 4, line.y, x + round(min(close, 64)) - 3, line.bottom - 1), fill=GREY.dark)
				x = canvas.text(Box(x, line.y, 40, row), f"{minute % 60:02}", WHITE if chosen else ORANGE if riders is None else SILVER)
				if riders is not None and (close >= WIDE_POSTER or minute in end.left_behind):
					canvas.small(x, line.y + row - 4, str(riders), ORANGE if minute in end.left_behind else WHITE if chosen else FAINT)


def draw_tools(canvas: LineCanvas, window: Box, y: int, last: bool = True) -> int:
	"""The order tools, with the window's size corner after them when nothing stands below."""
	row = Box(window.x, y, window.width, TEXT_BUTTON + 4)
	canvas.panel(row)
	wanted = [text_width(label) + 38 + (18 if menu else 0) for _, label, menu in TOOLS]
	spare = (row.width - (16 if last else 0) - sum(wanted)) // len(TOOLS)
	x = row.x
	for (icon, label, menu), width in zip(TOOLS, wanted):
		canvas.icon_button(Box(x, row.y, width + spare, row.height), icon, label, menu=menu)
		x += width + spare
	if last:
		canvas.resize_corner(Box(window.x, window.y, window.width, row.bottom - window.y))
	return row.bottom


def draw_window(canvas: LineCanvas, window: Box, state: DayState, page: Page, board: BoardDrawer) -> int:
	y = draw_caption(canvas, window, state.line)
	draw_identity(canvas, Box(window.x, y, IDENTITY_WIDTH, HEADER_HEIGHT), state)
	draw_problems(canvas, Box(window.x + IDENTITY_WIDTH, y, window.width - IDENTITY_WIDTH, HEADER_HEIGHT), state.line, short=True)
	y += HEADER_HEIGHT
	draw_leave_bar(canvas, Box(window.x, y, window.width, TEXT_BUTTON), state)
	y += TEXT_BUTTON
	draw_pager(canvas, Box(window.x, y, window.width, PAGER_HEIGHT), state, page)
	y += PAGER_HEIGHT
	board(canvas, Box(window.x, y, window.width, BOARD_HEIGHT), state, page)
	y += BOARD_HEIGHT
	draw_route_row(canvas, Box(window.x, y, window.width, TEXT_BUTTON), state)
	y += TEXT_BUTTON
	stops = Box(window.x, y, window.width, 8 * 20 + 6)
	draw_stops(canvas, stops, state)
	return draw_tools(canvas, window, stops.bottom)


def main() -> None:
	map_shot, out_dir = (Path(argument) for argument in sys.argv[1:3])
	game_window.FONT = ImageFont.truetype(REPO_ROOT / "jgrpp/media/baseset/OpenTTD-Sans.ttf", GUI_175_TEXT)
	icons = load_icons(Path(__file__).parent / "icons")
	busy_ends = [replace(BUSY.line.ends[0], name="La Ribera"), BUSY.line.ends[1]]
	busy = replace(BUSY, line=replace(BUSY.line, selected=3, ends=busy_ends))
	usual = ((SHORT, 1), (busy, 1))
	sheets: dict[str, tuple[BoardDrawer, tuple[tuple[DayState, int], ...]]] = {
		"1-bars": (draw_bar_page, usual), "2-poster": (draw_poster_page, usual),
		"4-bars-others": (draw_bar_page, ((RING, 2), (TYPED, 0))), "5-bars-night": (draw_bar_page, ((NIGHT, 0),)),
	}
	for name, (board, states) in sheets.items():
		image = Image.new("RGB", (SHEET_WIDTH, 1200))
		image.paste(Image.open(map_shot).convert("RGB").crop((0, 0, SHEET_WIDTH, 1200)))
		canvas = LineCanvas(image, icons)
		bottom = 0
		for state, page_index in states:
			bottom = draw_window(canvas, Box(MARGIN, bottom + MARGIN, WINDOW_WIDTH, 0), state, pages_of(state)[page_index], board)
		image.crop((0, 0, SHEET_WIDTH, bottom + MARGIN)).save(out_dir / f"line-pages-{name}.png")


if __name__ == "__main__":
	main()
