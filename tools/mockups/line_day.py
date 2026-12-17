"""Mockup sheets joining the station board and the day chart of the line window (docs/ui/line-window-look.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_day.py <clean 1920x1200 map shot> <out dir>
"""
import sys
from dataclasses import dataclass, replace
from itertools import groupby, pairwise
from pathlib import Path

from game_window import BLACK, ORANGE, WHITE, Align, Box, text_width
from line_window import (
	ENOUGH_TRAMS,
	EVENING,
	FAINT,
	GREY,
	LINE,
	LINE_LIGHT,
	MARGIN,
	MORNING,
	SCROLLBAR,
	SHEET_WIDTH,
	SHORT_OF_TRAMS,
	SILVER,
	SLATE,
	SLATE_BAND,
	SLATE_RULE,
	SMALL_FONT,
	TEXT_BUTTON,
	WINDOW_WIDTH,
	End,
	LineCanvas,
	LineState,
	Problem,
	Stop,
	clock,
	draw_caption,
	draw_identity,
	draw_problems,
	draw_tool_block,
	every,
	hours_of,
	load_icons,
)
from PIL import Image

AXIS_HEIGHT = 20
SIGN_HEIGHT = 18
MINUTES_HEIGHT = 18
LANE_HEIGHT = 86
LANE_GAP = 5
SMALL_MINUTE = 15
STOP_ROW = 20
MANY_A_HOUR = 5
COUNT_BAR = 10
COUNT_GAP = 4
SPARSE_COUNT_GAP = 90


@dataclass(frozen=True)
class DayState:
	"""A line and what its window's parts say about how it runs."""
	line: LineState
	leave: str
	both_ways: bool = False
	selected_minute: int | None = None
	empty_text: str = ""
	closes: str = "23:00"
	now: int = clock(14, 20)
	on_return: tuple[bool, ...] = ()


@dataclass(frozen=True)
class HourRun:
	"""Hours in a row whose departures leave at the same minutes."""
	first: int
	last: int
	minutes: tuple[int, ...]


def hour_runs(end: End, first: int, last: int) -> list[HourRun]:
	by_hour = [(hour, tuple(minute % 60 for minute in sorted(end.departures) if minute // 60 == hour)) for hour in range(first, last + 1)]
	runs: list[HourRun] = []
	for minutes, same in groupby(by_hour, key=lambda entry: entry[1]):
		hours = [hour for hour, _ in same]
		runs.append(HourRun(hours[0], hours[-1], minutes))
	return runs


def even_step(minutes: tuple[int, ...]) -> int | None:
	"""The minutes between departures when the hour repeats evenly."""
	gaps = {later - earlier for earlier, later in zip(minutes, (*minutes[1:], minutes[0] + 60))}
	return gaps.pop() if len(gaps) == 1 else None


def draw_minutes(canvas: LineCanvas, box: Box, run: HourRun) -> None:
	"""What a run of hours leaves at: its minutes once for all its hours, or every how many when they are many."""
	if not run.minutes:
		return
	canvas.draw.line((box.x + 2, box.y, box.right - 4, box.y), fill=FAINT)
	canvas.draw.line((box.x + 2, box.y, box.x + 2, box.y + 3), fill=FAINT)
	canvas.draw.line((box.right - 4, box.y, box.right - 4, box.y + 3), fill=FAINT)
	text_box = Box(box.x + 5, box.y + 1, box.width - 8, box.height - 1)
	several_hours = run.last > run.first + 1
	step = even_step(run.minutes)
	written = " ".join(f"{minute:02}" for minute in run.minutes)
	if len(run.minutes) >= MANY_A_HOUR:
		written = f"every {step} min" if step is not None else f"{len(run.minutes)} an hour"
	elif several_hours:
		written += "  past every hour"
	if text_width(written) <= text_box.width:
		canvas.text(text_box, written, SILVER)
		return
	packed = [f"{minute:02}" for minute in run.minutes]
	room = (text_box.width + 4) // SMALL_MINUTE
	if len(packed) > room:
		canvas.small(text_box.x, text_box.bottom - 4, f"{len(packed)} trips" if room > 2 else str(len(packed)), SILVER)
		return
	for index, minute in enumerate(packed):
		canvas.small(text_box.x + index * SMALL_MINUTE, text_box.bottom - 4, minute, SILVER)


def draw_bars(canvas: LineCanvas, box: Box, end: End, first: int, pitch: int, tallest: int, selected: int | None) -> None:
	"""A bar a departure, as tall as its riders, capped with those left behind and hollow where no vehicle ran."""
	minutes = sorted(end.departures)
	step = min((later - earlier for earlier, later in pairwise(minutes)), default=60)
	width = min(max(round(pitch * step / 60) - 2, 2), 12)
	floor = box.bottom
	room = box.height - 10
	labels: list[tuple[int, int, int]] = []
	for minute, riders in end.departures.items():
		x = box.x + round((minute / 60 - first) * pitch) + 2
		chosen = minute == selected
		if riders is None:
			canvas.draw.rectangle((x, floor - 8, x + width - 1, floor - 1), outline=WHITE if chosen else ORANGE)
			continue
		top = floor - max(3, round(riders / tallest * room))
		fill, edge = (WHITE, WHITE) if chosen else (LINE, LINE_LIGHT)
		canvas.draw.rectangle((x, top, x + width - 1, floor - 1), fill=fill, outline=edge if width > 2 else None)
		behind = end.left_behind.get(minute, 0)
		if behind:
			cap = max(3, round(behind / tallest * room))
			canvas.draw.rectangle((x, top - cap, x + width - 1, top - 1), fill=ORANGE)
			top -= cap
		labels.append((riders, round(x + width / 2 - SMALL_FONT.getlength(str(riders)) / 2), top - 2))
	draw_counts(canvas, labels, COUNT_GAP if width >= COUNT_BAR else SPARSE_COUNT_GAP)


def draw_counts(canvas: LineCanvas, labels: list[tuple[int, int, int]], gap: int) -> None:
	"""Riders over their bars, the busiest first. Bars too thin for a count each get one only on the peaks."""
	taken: list[tuple[int, int]] = []
	for riders, x, baseline in sorted(labels, reverse=True):
		end = x + round(SMALL_FONT.getlength(str(riders)))
		if any(x < other_end + gap and end + gap > other_x for other_x, other_end in taken):
			continue
		canvas.small(x, baseline, str(riders), SILVER)
		taken.append((x, end))


def draw_readout(canvas: LineCanvas, box: Box, end: End, minute: int) -> None:
	"""The chosen departure in words, where every departure's details show."""
	riders = end.departures[minute]
	words = f"{minute // 60 % 24:02}:{minute % 60:02}  " + ("no vehicle" if riders is None else f"{riders} people")
	behind = end.left_behind.get(minute, 0)
	behind_words = f"  {behind} left behind" if behind else ""
	start = box.right - text_width(words + behind_words) - 4
	x = canvas.text(Box(start, box.y, box.right - start, box.height), words, WHITE)
	canvas.text(Box(x, box.y, box.right - x, box.height), behind_words, ORANGE)


def draw_day(canvas: LineCanvas, box: Box, state: DayState) -> None:
	"""The day with a column an hour: each end's departures as bars, and under them the minutes, written once for hours alike."""
	canvas.well(box, SLATE)
	if state.empty_text:
		canvas.text(box.inset(10), state.empty_text, SILVER, Align.CENTRE)
		return
	line = state.line
	now = state.now
	first, last = hours_of(line)
	hours = last - first + 1
	pitch = (box.width - 8) // hours
	left = box.x + (box.width - pitch * hours) // 2
	for index in range(hours):
		hour = first + index
		column = Box(left + index * pitch, box.y + 2, pitch, box.height - 4)
		if index % 2 == 0:
			canvas.draw.rectangle((column.x, column.y, column.right - 1, column.bottom - 1), fill=SLATE_BAND)
		if hour == now // 60:
			canvas.draw.rectangle((column.x, column.y, column.right - 1, column.y + AXIS_HEIGHT - 4), fill=SILVER)
		canvas.text(Box(column.x + 5, column.y, pitch, AXIS_HEIGHT - 3), f"{hour % 24:02}", BLACK if hour == now // 60 else FAINT)
	tallest = max(riders or 0 for end in line.ends for riders in end.departures.values())
	lane = (box.height - AXIS_HEIGHT - 4) // len(line.ends)
	y = box.y + AXIS_HEIGHT
	for end in line.ends:
		sign_width = text_width(end.name) + 22
		canvas.draw.rectangle((left, y + SIGN_HEIGHT - 2, left + pitch * hours - 1, y + SIGN_HEIGHT - 1), fill=LINE)
		canvas.sign(Box(left, y, sign_width, SIGN_HEIGHT), end.name)
		if state.selected_minute in end.departures and end is line.ends[0]:
			draw_readout(canvas, Box(left, y, pitch * hours, SIGN_HEIGHT - 2), end, state.selected_minute)
		bars = Box(left, y + SIGN_HEIGHT, pitch * hours, lane - SIGN_HEIGHT - MINUTES_HEIGHT - LANE_GAP)
		canvas.draw.line((left, bars.bottom, left + pitch * hours - 1, bars.bottom), fill=SLATE_RULE)
		draw_bars(canvas, bars, end, first, pitch, tallest, state.selected_minute if end is line.ends[0] else None)
		for run in hour_runs(end, first, last):
			draw_minutes(canvas, Box(left + (run.first - first) * pitch, bars.bottom + 1, (run.last - run.first + 1) * pitch, MINUTES_HEIGHT - 1), run)
		y += lane
	x = left + round((now / 60 - first) * pitch)
	canvas.draw.line((x, box.y + AXIS_HEIGHT, x, box.bottom - 4), fill=SILVER)


def draw_leave_bar(canvas: LineCanvas, box: Box, state: DayState) -> None:
	canvas.panel(box)
	x = canvas.icon("clock", Box(box.x + 6, box.y, 20, box.height)) + 6
	x = canvas.text(Box(x, box.y, 80, box.height), "Leave") + 8
	canvas.dropdown(Box(x, box.y, 190, box.height), state.leave)
	if state.empty_text:
		return
	first = min(minute for end in state.line.ends for minute in end.departures)
	x = canvas.text(Box(x + 200, box.y, 80, box.height), "from") + 6
	x = canvas.number_box(x, box, f"{first // 60 % 24:02}:{first % 60:02}")
	x = canvas.text(Box(x + 8, box.y, 80, box.height), "to") + 6
	x = canvas.number_box(x, box, state.closes) + 10
	canvas.icon_button(Box(x, box.y, 84, box.height), "moon", "Night")
	if state.leave == "at times I set":
		canvas.button(Box(x + 100, box.y, 100, box.height), "Add time")
		canvas.button(Box(x + 200, box.y, 124, box.height), "Remove time")


def draw_route_row(canvas: LineCanvas, box: Box, state: DayState) -> None:
	canvas.panel(box)
	loop = state.line.loop
	x = canvas.text(Box(box.x + 8, box.y, 80, box.height), "Route") + 10
	canvas.icon_button(Box(x, box.y, 92, box.height), "loop", "Loop", pressed=loop)
	canvas.icon_button(Box(x + 92, box.y, 160, box.height), "both", "Back and forth", pressed=not loop)
	x = canvas.switch(x + 268, box, on=state.both_ways) + 6
	canvas.text(Box(x, box.y, 120, box.height), "Both ways", BLACK if loop else GREY.dark)


def place_vehicle(canvas: LineCanvas, line: LineState, rule_x: int, centre_y: int, up: bool) -> None:
	"""A vehicle between two stops, on the side of the rule it drives on."""
	picture = canvas.icons[f"{line.picture}_{'left' if up else 'right'}"]
	x = rule_x + 9 if up else rule_x - 9 - picture.width
	canvas.image.paste(picture, (x, centre_y - picture.height // 2), picture)


def draw_stops(canvas: LineCanvas, box: Box, state: DayState) -> None:
	"""The stop list as the line's diagram. A loop has a second rule, the way from its last stop back to the first."""
	line = state.line
	canvas.well(Box(box.x, box.y, box.width - SCROLLBAR, box.height))
	canvas.scrollbar(Box(box.right - SCROLLBAR, box.y, SCROLLBAR, box.height), 0, 1)
	top = box.y + 3
	return_x = box.x + 54
	rule_x = return_x + 100 if line.loop else return_x
	centre = [top + index * STOP_ROW + STOP_ROW // 2 for index in range(len(line.stops))]
	if line.selected is not None:
		y = top + line.selected * STOP_ROW
		canvas.draw.rectangle((box.x + 1, y, box.right - SCROLLBAR - 2, y + STOP_ROW - 1), fill=GREY.dark)
	rules = [(rule_x - 3, centre[0], rule_x + 3, centre[-1])]
	if line.loop:
		rules += [(return_x - 3, centre[0], return_x + 3, centre[-1])]
		rules += [(return_x - 3, y - 3, rule_x + 3, y + 3) for y in (centre[0], centre[-1])]
	for rule in rules:
		canvas.draw.rectangle(rule, fill=BLACK)
	for left, upper, right, lower in rules:
		canvas.draw.rectangle((left + 1, upper + 1, right - 1, lower - 1), fill=LINE)
	for leg, up in line.on_legs:
		place_vehicle(canvas, line, rule_x, (centre[leg] + centre[leg + 1]) // 2, up)
	for index, up in enumerate(state.on_return):
		place_vehicle(canvas, line, return_x, centre[2 + 2 * index] + STOP_ROW // 2, up)
	for index, stop in enumerate(line.stops):
		row = Box(box.x, top + index * STOP_ROW, box.width - SCROLLBAR, STOP_ROW)
		chosen = index == line.selected
		colour = WHITE if chosen else BLACK
		canvas.disc(rule_x, centre[index], stop.end)
		name_x = rule_x + 86
		canvas.text(Box(name_x - 34, row.y, 24, STOP_ROW), str(index + 1), WHITE if chosen else (72, 74, 72), Align.END)
		canvas.text(Box(name_x, row.y, 240, STOP_ROW), stop.name, colour)
		x = name_x + 214
		if stop.full_load:
			x = canvas.icon("load", Box(x, row.y, 20, STOP_ROW)) + 4
			x = canvas.text(Box(x, row.y, 90, STOP_ROW), "full load", colour) + 14
		if stop.wait is not None:
			x = canvas.icon("clock", Box(x, row.y, 20, STOP_ROW)) + 4
			canvas.text(Box(x, row.y, 120, STOP_ROW), f"waits {stop.wait} min", colour)
		if stop.end:
			canvas.text(Box(row.right - 60, row.y, 48, STOP_ROW), "end", colour, Align.END)


def draw_window(canvas: LineCanvas, window: Box, state: DayState) -> int:
	y = draw_caption(canvas, window, state.line)
	identity = Box(window.x, y, 322, 69)
	draw_identity(canvas, identity, state.line)
	draw_problems(canvas, Box(identity.right, y, window.width - identity.width, 69), state.line, short=True)
	leave = Box(window.x, identity.bottom, window.width, TEXT_BUTTON)
	draw_leave_bar(canvas, leave, state)
	day = Box(window.x, leave.bottom, window.width, AXIS_HEIGHT + 2 * LANE_HEIGHT + 4)
	draw_day(canvas, day, state)
	route = Box(window.x, day.bottom, window.width, TEXT_BUTTON)
	draw_route_row(canvas, route, state)
	stops = Box(window.x, route.bottom, window.width - 260, 8 * STOP_ROW + 6)
	draw_stops(canvas, stops, state)
	block = Box(stops.right, stops.y, 260, stops.height)
	draw_tool_block(canvas, Box(window.x, window.y, window.width, block.bottom - window.y), block)
	return block.bottom


SHORT = DayState(SHORT_OF_TRAMS, "every 20 min")
ENOUGH = DayState(ENOUGH_TRAMS, "every 20 min", selected_minute=clock(8, 10))
BUSY_ENDS = [
	End("Puerto de la Merced-Exchange", every(0, clock(23, 59), 5, {}, MORNING), {clock(8, 10): 24, clock(8, 15): 11}),
	End("Calle Nueva", every(0, clock(23, 59), 5, {}, EVENING)),
]
BUSY = DayState(replace(ENOUGH_TRAMS, vehicles=26, needed=26, ends=BUSY_ENDS), "every 5 min", selected_minute=clock(8, 10), closes="24:00")
LOOP_STOPS = [
	Stop("Plaza Mayor", end=True), Stop("Mercado"), Stop("Hospital"), Stop("Universidad", wait=3), Stop("La Fábrica"), Stop("El Alto"), Stop("Calle Real"),
]
LOOP_LINE = LineState(
	"Puerto de la Merced ring bus", 12, "buses", 8, 8, "bus", LOOP_STOPS,
	[
		End("Plaza Mayor, clockwise via Mercado", every(clock(6), clock(22, 50), 15, {}, MORNING)),
		End("Plaza Mayor, anticlockwise via Calle Real", every(clock(6), clock(22, 50), 15, {}, EVENING), {clock(18): 14}),
	],
	[Problem("left_behind", "", "14 left behind, 18:00 anticlockwise", "Run more often")],
	loop=True, selected=3, on_legs=[(0, False), (1, True), (2, False), (4, True), (5, False)],
)
RING = DayState(LOOP_LINE, "every 15 min", both_ways=True, on_return=(True, False))
TYPED_TIMES = [clock(6, 10), clock(6, 40), clock(7, 0), clock(7, 12), clock(7, 25), clock(7, 40), clock(7, 55), clock(8, 10), clock(8, 25), clock(8, 45), clock(9, 30),
	clock(10, 30), clock(11, 30), clock(12, 30), clock(13, 5), clock(13, 35), clock(14, 5), clock(14, 35), clock(15, 30), clock(16, 30), clock(17, 5), clock(17, 20),
	clock(17, 35), clock(17, 50), clock(18, 10), clock(18, 40), clock(19, 30), clock(20, 30), clock(21, 45)]
TYPED_LINE = replace(
	LOOP_LINE, title="Puerto de la Merced town bus", number=7, vehicles=3, needed=3, selected=None,
	ends=[End("Plaza Mayor", {minute: 20 + (minute * 7) % 61 for minute in TYPED_TIMES})], problems=[], on_legs=[(1, False), (4, False)],
)
TYPED = DayState(TYPED_LINE, "at times I set", selected_minute=clock(17, 20), on_return=(True,))
NIGHT_LINE = replace(
	ENOUGH_TRAMS, title="Puerto de la Merced night tram", number=41, vehicles=4, needed=4, problems=[], on_legs=[(0, False), (3, True), (5, False), (6, True)],
	ends=[
		End("La Ribera", {minute: 6 + (minute * 11) % 23 for minute in range(clock(22), clock(30), 30)}),
		End("Calle Nueva", {minute: 5 + (minute * 13) % 29 for minute in range(clock(22), clock(30), 30)}),
	],
)
NIGHT = DayState(NIGHT_LINE, "every 30 min", closes="06:00", now=clock(25, 40))
FREIGHT_LINE = replace(
	SHORT_OF_TRAMS, title="Cala Honda oil truck", number=31, nouns="trucks", vehicles=6, needed=6, picture="bus", problems=[], ends=[], selected=0,
	stops=[Stop("Cala Honda Oil Wells", end=True, full_load=True), Stop("Puerto de la Merced Refinery", end=True)], on_legs=[(0, False)],
)
FREIGHT = DayState(FREIGHT_LINE, "when loaded", empty_text="The trucks leave as soon as they are full")


def main() -> None:
	map_shot, out_dir = (Path(argument) for argument in sys.argv[1:3])
	icons = load_icons(Path(__file__).parent / "icons")
	sheets = {"day-1": (SHORT, ENOUGH), "day-2": (BUSY, RING), "day-3": (TYPED, NIGHT), "day-4": (FREIGHT,)}
	for name, states in sheets.items():
		image = Image.new("RGB", (SHEET_WIDTH, 1200))
		image.paste(Image.open(map_shot).convert("RGB").crop((0, 0, SHEET_WIDTH, 1200)))
		canvas = LineCanvas(image, icons)
		bottom = 0
		for state in states:
			bottom = draw_window(canvas, Box(MARGIN, bottom + MARGIN, WINDOW_WIDTH, 0), state)
		image.crop((0, 0, SHEET_WIDTH, bottom + MARGIN)).save(out_dir / f"line-look-{name}.png")


if __name__ == "__main__":
	main()
