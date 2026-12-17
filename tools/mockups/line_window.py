"""Mockup sheets for a nicer line window (docs/ui/line-window-look.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_window.py <clean 1920x1200 map shot> <out dir>
icons/ beside it holds the game's own interface sprites and our vehicles' side views at 1x.
"""
import sys
from collections.abc import Callable
from dataclasses import dataclass, field
from itertools import pairwise
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from game_window import BLACK, CAPTION_HEIGHT, ORANGE, REPO_ROOT, WHITE, Align, Box, Canvas, Colour, Theme, text_width

SMALL_FONT = ImageFont.truetype(REPO_ROOT / "jgrpp/media/baseset/OpenTTD-Small.ttf", 9)

GREY = Theme((131, 133, 131), (148, 149, 148), (168, 168, 168), (98, 101, 98), (252, 156, 0))
WELL: Colour = (115, 117, 115)
SLATE: Colour = (48, 49, 52)
SLATE_BAND: Colour = (60, 62, 65)
SLATE_RULE: Colour = (82, 84, 86)
SILVER: Colour = (212, 212, 208)
MUTED: Colour = (72, 74, 72)
FAINT: Colour = (148, 149, 148)
LINE: Colour = (188, 84, 108)
LINE_LIGHT: Colour = (216, 128, 148)
LINE_DARK: Colour = (136, 48, 72)

WINDOW_WIDTH = 984
SHEET_WIDTH = 1024
MARGIN = 20
TEXT_BUTTON = 22
ICON_BUTTON = 28
SCROLLBAR = 21


@dataclass(frozen=True)
class Stop:
	name: str
	end: bool = False
	wait: int | None = None
	full_load: bool = False


@dataclass(frozen=True)
class Problem:
	icon: str
	text: str
	text_short: str
	fix: str


@dataclass(frozen=True)
class End:
	"""An end stop's departures: riders yesterday by minute, with None for one no vehicle ran, and those left behind."""
	name: str
	departures: dict[int, int | None]
	left_behind: dict[int, int] = field(default_factory=dict)


@dataclass(frozen=True)
class LineState:
	title: str
	number: int
	nouns: str
	vehicles: int
	needed: int
	picture: str
	stops: list[Stop]
	ends: list[End]
	problems: list[Problem]
	loop: bool = False
	selected: int | None = None
	on_legs: list[tuple[int, bool]] = field(default_factory=list)


MORNING = {6: 48, 7: 92, 8: 104, 9: 58, 13: 52, 14: 66, 17: 51, 18: 47}
EVENING = {7: 41, 8: 46, 13: 57, 14: 72, 15: 61, 17: 88, 18: 97, 19: 74, 20: 50}


def every(first: int, last: int, step: int, riders: dict[int, int], usual_by_hour: dict[int, int] | None = None) -> dict[int, int | None]:
	"""Departures from first to last, all run when the usual riders by hour are given, else only those with riders."""
	departures: dict[int, int | None] = {}
	for index, minute in enumerate(range(first, last + 1, step)):
		hour = minute // 60
		usual = None if usual_by_hour is None else usual_by_hour.get(hour, 30) + (index * 17) % 23 - 11
		departures[minute] = riders.get(minute, usual)
	return departures


def clock(hour: int, minute: int = 0) -> int:
	return hour * 60 + minute


RIBERA_RIDERS = {
	clock(5, 30): 51, clock(7, 10): 44, clock(8, 10): 28, clock(10, 10): 65, clock(11, 10): 33, clock(13, 10): 80, clock(14, 10): 100,
	clock(14, 50): 35, clock(16, 50): 43, clock(17, 10): 47, clock(19, 50): 40, clock(21, 30): 18,
}
NUEVA_RIDERS = {
	clock(6, 10): 97, clock(6, 50): 12, clock(8, 50): 63, clock(9, 30): 33, clock(11, 30): 75, clock(12, 30): 25, clock(14, 30): 58,
	clock(15, 30): 41, clock(17, 50): 88, clock(18, 30): 52, clock(20, 50): 21,
}
STOPS = [
	Stop("La Ribera", end=True), Stop("Calle Mayor"), Stop("Mercado"), Stop("Hospital", wait=2), Stop("La Fábrica"), Stop("El Alto"),
	Stop("Calle Real"), Stop("Calle Nueva", end=True),
]
SHORT_OF_TRAMS = LineState(
	"Puerto de la Merced tram", 3, "trams", 2, 10, "tram", STOPS,
	[
		End("La Ribera", every(clock(5, 30), clock(22, 50), 20, RIBERA_RIDERS)),
		End("Calle Nueva", every(clock(5, 30), clock(22, 50), 20, NUEVA_RIDERS)),
	],
	[
		Problem("no_vehicle", "La Ribera 05:50 and 41 more have no tram", "42 departures from La Ribera have no tram", "Buy tram"),
		Problem("no_vehicle", "Calle Nueva 05:50 and 41 more have no tram", "42 departures from Calle Nueva have no tram", "Build depot"),
		Problem("late", "La Ribera 18:50 left 29 min late, late arrival", "La Ribera 18:50 left 29 min late", "Show"),
	],
	selected=3, on_legs=[(5, False), (6, True)],
)
ENOUGH_ENDS = [
	End("La Ribera", every(clock(5, 30), clock(22, 50), 20, {}, MORNING), {clock(8, 10): 24, clock(8, 30): 11}),
	End("Calle Nueva", every(clock(5, 30), clock(22, 50), 20, {}, EVENING)),
]
ENOUGH_TRAMS = LineState(
	"Puerto de la Merced tram", 3, "trams", 10, 10, "tram", STOPS, ENOUGH_ENDS,
	[Problem("left_behind", "24 left behind at La Ribera 08:10", "24 left behind at La Ribera 08:10", "Run more often")],
	on_legs=[(0, False), (1, True), (2, False), (3, False), (3, True), (4, True), (5, False), (6, True), (6, False), (0, True)],
)


class LineCanvas(Canvas):
	"""The game's shapes in a company window's grey, with its icons."""

	def __init__(self, image: Image.Image, icons: dict[str, Image.Image]) -> None:
		super().__init__(image, GREY)
		self.icons = icons

	def icon(self, name: str, box: Box, align: Align = Align.CENTRE) -> int:
		"""Draw an icon centred on the box's height and return the x where it ends."""
		picture = self.icons[name]
		offset = {Align.START: 0, Align.CENTRE: (box.width - picture.width) // 2, Align.END: box.width - picture.width}[align]
		x = box.x + offset
		self.image.paste(picture, (x, box.y + (box.height - picture.height) // 2), picture)
		return x + picture.width

	def small(self, x: int, baseline: int, text: str, colour: Colour) -> int:
		self.draw.text((x, baseline), text, font=SMALL_FONT, fill=colour, anchor="ls")
		return x + round(SMALL_FONT.getlength(text))

	def well(self, box: Box, fill: Colour = WELL) -> None:
		self.panel(box, pressed=True, fill=fill)

	def icon_button(self, box: Box, icon: str, label: str = "", pressed: bool = False, menu: bool = False) -> None:
		self.panel(box, pressed)
		if not label and not menu:
			self.icon(icon, box)
			return
		end = self.icon(icon, Box(box.x + 5, box.y, 20, box.height))
		text_end = self.text(Box(max(end, box.x + 25) + 4, box.y, box.width - 32, box.height), label, WHITE if pressed else BLACK)
		if menu:
			self.arrow(max(text_end + 8, box.right - 10), box.y + box.height // 2, down=True)

	def sign(self, box: Box, label: str) -> None:
		"""A stop's name on the line's colour, as on a station sign."""
		self.panel(box, fill=LINE)
		self.text(box.inset(8), label, WHITE)

	def badge(self, box: Box, number: int) -> None:
		self.panel(box, fill=LINE)
		self.text(box, str(number), WHITE, Align.CENTRE)

	def disc(self, centre_x: int, centre_y: int, end: bool) -> None:
		"""A stop's mark on the route: white in a black outline, so it stands apart from the rule, an end bigger with the line's colour inside."""
		radius = 8 if end else 6
		for inset, fill in ((0, BLACK), (1, WHITE), (5, LINE if end else WHITE)):
			box = (centre_x - radius + inset, centre_y - radius + inset, centre_x + radius - inset, centre_y + radius - inset)
			self.draw.ellipse(box, fill=fill)

	def switch(self, x: int, box: Box, on: bool) -> int:
		slot = Box(x, box.y + 3, 32, box.height - 6)
		self.well(slot, GREY.dark)
		self.panel(Box(slot.right - 14 if on else slot.x, slot.y, 14, slot.height), fill=(240, 200, 32) if on else GREY.light)
		return slot.right

	def number_box(self, x: int, box: Box, text: str, width: int = 54) -> int:
		self.well(Box(x, box.y + 1, width, box.height - 2), GREY.pressed)
		self.text(Box(x, box.y, width, box.height), text, BLACK, Align.CENTRE)
		return x + width

	def fleet_meter(self, box: Box, have: int, need: int) -> None:
		"""One cell a vehicle the timetable needs, filled for those the line has."""
		cell = box.width // need
		for index in range(need):
			spot = Box(box.x + index * cell, box.y, cell - 2, box.height)
			if index < have:
				self.panel(spot, fill=LINE)
				continue
			self.draw.rectangle((spot.x, spot.y, spot.right - 1, spot.bottom - 1), fill=SLATE, outline=ORANGE)


def tinted(picture: Image.Image, colour: Colour) -> Image.Image:
	"""A stock one-colour glyph in the colour the game draws it."""
	result = Image.new("RGBA", picture.size, (*colour, 0))
	result.putalpha(picture.getchannel("A"))
	return result


def layered(size: tuple[int, int], parts: list[tuple[Image.Image, tuple[int, int]]]) -> Image.Image:
	result = Image.new("RGBA", size)
	for picture, spot in parts:
		result.alpha_composite(picture, spot)
	return result


def clock_icon(late: bool) -> Image.Image:
	icon = Image.new("RGBA", (17, 17))
	draw = ImageDraw.Draw(icon)
	draw.ellipse((0, 0, 16, 16), fill=(16, 16, 16))
	draw.ellipse((1, 1, 15, 15), fill=(188, 36, 28) if late else (80, 100, 132))
	draw.ellipse((3, 3, 13, 13), fill=(232, 232, 224))
	draw.line((8, 8, 8, 4), fill=(16, 16, 16))
	draw.line((8, 8, 11, 8), fill=(16, 16, 16))
	return icon


def moon_icon() -> Image.Image:
	icon = Image.new("RGBA", (12, 13))
	draw = ImageDraw.Draw(icon)
	draw.ellipse((0, 1, 11, 12), fill=(252, 224, 120))
	draw.ellipse((4, 0, 14, 10), fill=(0, 0, 0, 0))
	return icon


def load_icons(folder: Path) -> dict[str, Image.Image]:
	icons = {path.stem: Image.open(path).convert("RGBA") for path in folder.glob("*.png")}
	for name in ("pages", "pencil"):
		icons[name] = tinted(icons[name], BLACK)
	arrow = icons["arrow"]
	arrow_down = arrow.resize((14, 10), Image.Resampling.NEAREST).rotate(-90, expand=True)
	arrow_up = arrow_down.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
	icons["clock"] = clock_icon(late=False)
	icons["late"] = clock_icon(late=True)
	icons["moon"] = moon_icon()
	icons["buy"] = layered((20, 20), [(icons["bus"], (0, 2)), (icons["plus"], (12, 12))])
	icons["load"] = layered((20, 20), [(icons["crates"], (4, 4)), (arrow_up, (0, 0))])
	icons["unload"] = layered((20, 20), [(icons["crates"], (4, 4)), (arrow_down, (0, 0))])
	icons["refit"] = layered((20, 20), [(icons["crates"], (2, 4)), (icons["undo"], (6, 0))])
	arrow_back = arrow.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
	icons["both"] = layered((18, 20), [(arrow, (2, 0)), (arrow_back, (0, 9))])
	icons["left_behind"] = icons["passengers"]
	icons["no_vehicle"] = icons["bus_sell"]
	icons["flag_small"] = icons["flag"].resize((14, 15), Image.Resampling.NEAREST)
	icons["nonstop_small"] = icons["nonstop"].resize((13, 12), Image.Resampling.NEAREST)
	icons["clock_small"] = icons["clock"].resize((13, 13), Image.Resampling.NEAREST)
	return icons


def draw_caption(canvas: LineCanvas, window: Box, state: LineState) -> int:
	canvas.caption(window, state.title, resizable=True)
	return window.y + CAPTION_HEIGHT


def draw_problems(canvas: LineCanvas, box: Box, state: LineState, short: bool, fix_width: int = 140) -> None:
	"""Up to three problems, each with its picture and its fix."""
	canvas.well(box)
	row = box.height // 3
	for index, problem in enumerate(state.problems):
		line = Box(box.x + 1, box.y + index * row, box.width - 2, row)
		canvas.icon(problem.icon, Box(line.x + 5, line.y, 24, row))
		canvas.text(Box(line.x + 35, line.y, line.width - fix_width - 44, row), problem.text_short if short else problem.text)
		canvas.button(Box(line.right - fix_width, line.y + 1, fix_width, row - 1), problem.fix)


def draw_leave(canvas: LineCanvas, box: Box) -> None:
	canvas.panel(box)
	x = canvas.icon("clock", Box(box.x + 6, box.y, 20, box.height)) + 6
	x = canvas.text(Box(x, box.y, 80, box.height), "Leave") + 8
	canvas.dropdown(Box(x, box.y, 190, box.height), "every 20 min")
	x = canvas.text(Box(x + 200, box.y, 80, box.height), "from") + 6
	x = canvas.number_box(x, box, "05:30")
	x = canvas.text(Box(x + 8, box.y, 80, box.height), "to") + 6
	x = canvas.number_box(x, box, "23:00") + 10
	canvas.icon_button(Box(x, box.y, 84, box.height), "moon", "Night")


def draw_route_bar(canvas: LineCanvas, box: Box, state: LineState) -> None:
	canvas.panel(box)
	x = canvas.text(Box(box.x + 8, box.y, 80, box.height), "Route") + 10
	canvas.icon_button(Box(x, box.y, 92, box.height), "loop", "Loop", pressed=state.loop)
	canvas.icon_button(Box(x + 92, box.y, 160, box.height), "both", "Back and forth", pressed=not state.loop)
	x = canvas.switch(x + 268, box, on=False) + 6
	canvas.text(Box(x, box.y, 120, box.height), "Both ways", BLACK if state.loop else GREY.dark)


def draw_vehicle(canvas: LineCanvas, state: LineState, rule_x: int, centre_y: int, up: bool) -> None:
	picture = canvas.icons[f"{state.picture}_{'left' if up else 'right'}"]
	x = rule_x + 9 if up else rule_x - 9 - picture.width
	canvas.image.paste(picture, (x, centre_y - picture.height // 2), picture)


def draw_route(canvas: LineCanvas, box: Box, state: LineState, row: int, flags: bool) -> None:
	"""The stops as the line's own diagram: the rule, a mark a stop, each vehicle's picture where it drives, then the names."""
	canvas.well(Box(box.x, box.y, box.width - SCROLLBAR, box.height))
	canvas.scrollbar(Box(box.right - SCROLLBAR, box.y, SCROLLBAR, box.height), 0, 1)
	top = box.y + 3
	rule_x = box.x + 54
	centre = [top + index * row + row // 2 for index in range(len(state.stops))]
	if state.selected is not None:
		y = top + state.selected * row
		canvas.draw.rectangle((box.x + 1, y, box.right - SCROLLBAR - 2, y + row - 1), fill=GREY.dark)
	canvas.draw.rectangle((rule_x - 3, centre[0], rule_x + 3, centre[-1]), fill=BLACK)
	canvas.draw.rectangle((rule_x - 2, centre[0], rule_x + 2, centre[-1]), fill=LINE)
	for leg, up in state.on_legs:
		draw_vehicle(canvas, state, rule_x, (centre[leg] + centre[leg + 1]) // 2, up)
	for index, stop in enumerate(state.stops):
		line = Box(box.x, top + index * row, box.width - SCROLLBAR, row)
		colour = WHITE if index == state.selected else BLACK
		canvas.disc(rule_x, centre[index], stop.end)
		canvas.text(Box(rule_x + 52, line.y, 24, row), str(index + 1), colour if index == state.selected else MUTED, Align.END)
		canvas.text(Box(rule_x + 86, line.y, 240, row), stop.name, colour)
		if stop.end:
			canvas.icon("flag_small", Box(rule_x + 300, line.y, 20, row))
			canvas.text(Box(rule_x + 324, line.y, 90, row), "end stop", colour)
		if flags and stop.wait is not None:
			x = canvas.icon("clock", Box(rule_x + 300, line.y, 20, row)) + 6
			canvas.text(Box(x, line.y, 120, row), f"waits {stop.wait} min", colour)


@dataclass(frozen=True)
class Tool:
	icon: str
	label: str
	menu: bool = False


STOP_TOOLS = [Tool("arrow", "Go to", True), Tool("trash", "Delete")]
ORDER_TOOLS = [
	Tool("nonstop", "Non-stop", True), Tool("load", "Full load", True), Tool("unload", "Unload", True), Tool("clock", "Wait"), Tool("refit", "Refit", True),
]
LIST_TOOLS = [Tool("pages", "Manage", True)]


def draw_tool_row(canvas: LineCanvas, window: Box, box: Box) -> None:
	"""One row of tools in three groups: which stops, what a stop does, the whole list."""
	canvas.panel(box)
	tools = [STOP_TOOLS, ORDER_TOOLS, LIST_TOOLS]
	gaps = 10 * (len(tools) - 1)
	room = box.width - 22 - gaps
	count = sum(len(group) for group in tools)
	x = box.x
	for group in tools:
		for tool in group:
			width = room // count
			canvas.icon_button(Box(x, box.y, width, box.height), tool.icon, tool.label, menu=tool.menu)
			x += width
		x += 10
	canvas.resize_corner(window)


def draw_tool_block(canvas: LineCanvas, window: Box, box: Box) -> None:
	"""The same tools as two columns beside the list."""
	canvas.panel(box)
	width = box.width // 2
	rows = [(STOP_TOOLS[0], STOP_TOOLS[1]), (ORDER_TOOLS[0], ORDER_TOOLS[3]), (ORDER_TOOLS[1], ORDER_TOOLS[2]), (ORDER_TOOLS[4], LIST_TOOLS[0])]
	y = box.y
	for index, pair in enumerate(rows):
		for column, tool in enumerate(pair):
			canvas.icon_button(Box(box.x + column * width, y, width, ICON_BUTTON), tool.icon, tool.label, menu=tool.menu)
		y += ICON_BUTTON + (8 if index in (0, 2) else 0)
	canvas.resize_corner(window)


def draw_identity(canvas: LineCanvas, box: Box, state: LineState) -> None:
	"""Who the line is and how its fleet stands: badge, vehicle, how many it has of those it needs, and the fleet's tools."""
	canvas.panel(box)
	canvas.badge(Box(box.x + 6, box.y + 6, 44, 26), state.number)
	x = canvas.icon(f"{state.picture}_right", Box(box.x + 60, box.y + 4, 40, 26), Align.START) + 8
	canvas.text(Box(x, box.y + 6, 120, 26), f"{state.vehicles} {state.nouns}")
	for index, icon in enumerate(("buy", "bus_replace", "pencil")):
		canvas.icon_button(Box(box.right - 6 - (3 - index) * ICON_BUTTON, box.y + 5, ICON_BUTTON, ICON_BUTTON), icon)
	meter_width = 208
	canvas.fleet_meter(Box(box.x + 6, box.y + 43, meter_width, 16), state.vehicles, state.needed)
	short = state.vehicles < state.needed
	canvas.text(Box(box.x + meter_width + 10, box.y + 41, 100, 20), f"needs {state.needed}" if short else "enough", ORANGE if short else BLACK)


def hours_of(state: LineState) -> tuple[int, int]:
	minutes = [minute for end in state.ends for minute in end.departures]
	return min(minutes) // 60, max(minutes) // 60


def draw_board(canvas: LineCanvas, box: Box, state: LineState, now: int) -> None:
	"""The whole day as a station board: a column an hour, the minutes under it, riders small beside each."""
	canvas.well(box, SLATE)
	first, last = hours_of(state)
	hours = last - first + 1
	pitch = (box.width - 8) // hours
	left = box.x + (box.width - pitch * hours) // 2
	axis = 20
	for index in range(hours):
		hour = first + index
		column = Box(left + index * pitch, box.y + 2, pitch, box.height - 4)
		if index % 2 == 0:
			canvas.draw.rectangle((column.x, column.y, column.right - 1, column.bottom - 1), fill=SLATE_BAND)
		if hour == now // 60:
			canvas.draw.rectangle((column.x, column.y, column.right - 1, column.y + axis - 3), fill=SILVER)
		canvas.text(Box(column.x + 5, column.y, pitch, axis - 2), f"{hour:02}", BLACK if hour == now // 60 else FAINT)
	y = box.y + axis
	for end in state.ends:
		sign_width = text_width(end.name) + 22
		canvas.draw.rectangle((left, y + 19, left + pitch * hours - 1, y + 20), fill=LINE)
		canvas.sign(Box(left, y + 2, sign_width, 19), end.name)
		y += 24
		depth = 0
		for index in range(hours):
			here = [(minute, riders) for minute, riders in end.departures.items() if minute // 60 == first + index]
			depth = max(depth, len(here))
			for row, (minute, riders) in enumerate(here):
				cell = Box(left + index * pitch + 5, y + row * 16, pitch - 5, 16)
				text_end = canvas.text(cell, f"{minute % 60:02}", ORANGE if riders is None else SILVER)
				if riders is not None:
					canvas.small(text_end + 3, cell.bottom - 2, str(riders), LINE_LIGHT)
		y += depth * 16 + 3


def draw_chart(canvas: LineCanvas, box: Box, state: LineState, now: int) -> None:
	"""The whole day as a picture: a bar a departure, as tall as its riders, hollow where no vehicle ran."""
	canvas.well(box, SLATE)
	names = 130
	first, last = hours_of(state)
	hours = last - first + 1
	pitch = (box.width - names - 10) // hours
	left = box.x + names
	axis = 18
	lane = (box.height - axis - 4) // len(state.ends)
	tallest = max(riders or 0 for end in state.ends for riders in end.departures.values())
	for index in range(hours):
		x = left + index * pitch
		canvas.draw.line((x, box.y + 4, x, box.bottom - axis), fill=SLATE_BAND)
		canvas.text(Box(x, box.bottom - axis - 1, pitch, axis), f"{first + index:02}", SILVER if first + index == now // 60 else FAINT)
	x = left + round((now / 60 - first) * pitch)
	canvas.draw.line((x, box.y + 4, x, box.bottom - axis), fill=SILVER)
	for number, end in enumerate(state.ends):
		floor = box.y + 2 + (number + 1) * lane - 12
		canvas.sign(Box(box.x + 6, floor - 40, names - 14, 20), end.name)
		canvas.draw.line((left, floor, left + pitch * hours, floor), fill=SLATE_RULE)
		minutes = sorted(end.departures)
		step = min(later - earlier for earlier, later in pairwise(minutes))
		width = max(round(pitch * step / 60) - 2, 2)
		roomy = width >= round(SMALL_FONT.getlength("00"))
		labels: list[tuple[int, int, int]] = []
		for minute, riders in end.departures.items():
			x = left + round((minute / 60 - first) * pitch) + 1
			middle = x + width / 2
			if roomy:
				canvas.small(round(middle - SMALL_FONT.getlength("00") / 2), floor + 10, f"{minute % 60:02}", FAINT if riders is not None else ORANGE)
			if riders is None:
				canvas.draw.rectangle((x, floor - 8, x + width - 1, floor - 1), outline=ORANGE)
				continue
			top = floor - max(3, round(riders / tallest * (lane - 34)))
			canvas.draw.rectangle((x, top, x + width - 1, floor - 1), fill=LINE, outline=LINE_LIGHT)
			behind = end.left_behind.get(minute, 0)
			if behind:
				cap = max(3, round(behind / tallest * (lane - 34)))
				canvas.draw.rectangle((x, top - cap, x + width - 1, top - 1), fill=ORANGE)
				top -= cap
			if roomy:
				labels.append((riders, round(middle - SMALL_FONT.getlength(str(riders)) / 2), top - 2))
		draw_rider_counts(canvas, labels)


def draw_rider_counts(canvas: LineCanvas, labels: list[tuple[int, int, int]]) -> None:
	"""The counts over the bars, the busiest first, leaving out one that runs into a count already there."""
	taken: list[tuple[int, int]] = []
	for riders, x, baseline in sorted(labels, reverse=True):
		end = x + round(SMALL_FONT.getlength(str(riders)))
		if any(x < other_end and end > other_x for other_x, other_end in taken):
			continue
		canvas.small(x, baseline, str(riders), SILVER)
		taken.append((x, end))


def draw_zones(canvas: LineCanvas, window: Box, state: LineState) -> int:
	"""Direction 1: everything where it is now, with icons, sunk lists and raised bars."""
	y = draw_caption(canvas, window, state)
	header = Box(window.x, y, window.width, ICON_BUTTON + 4)
	canvas.panel(header)
	canvas.badge(Box(header.x + 4, y + 3, 44, 26), state.number)
	x = canvas.icon(f"{state.picture}_right", Box(header.x + 58, y, 40, header.height - 2), Align.START) + 8
	x = canvas.text(Box(x, y, 120, header.height), f"{state.vehicles} {state.nouns}") + 16
	if state.vehicles < state.needed:
		canvas.text(Box(x, y, 120, header.height), f"needs {state.needed}", ORANGE)
	for index, icon in enumerate(("buy", "bus_replace", "pencil")):
		canvas.icon_button(Box(header.right - 4 - (3 - index) * 34, y + 2, 34, ICON_BUTTON), icon)
	y = header.bottom
	left_width = 650
	problems = Box(window.x, y, left_width, 69)
	draw_problems(canvas, problems, state, short=False)
	draw_leave(canvas, Box(window.x, problems.bottom, left_width, TEXT_BUTTON))
	times = Box(window.x, problems.bottom + TEXT_BUTTON, left_width, 144)
	canvas.panel(times)
	list_box = Box(times.x, times.y + 22, left_width - SCROLLBAR, times.height - 22)
	canvas.well(list_box)
	canvas.scrollbar(Box(list_box.right, times.y, SCROLLBAR, times.height), 0, 0.45)
	half = list_box.width // 2
	for number, end in enumerate(state.ends):
		canvas.sign(Box(times.x + number * half, times.y, half, 22), end.name)
		for index, (minute, riders) in enumerate(end.departures.items()):
			if index >= 21:
				break
			cell = Box(list_box.x + 8 + number * half + index % 3 * 100, list_box.y + 4 + index // 3 * 16, 96, 16)
			text_end = canvas.text(cell, f"{minute // 60:02}:{minute % 60:02}", ORANGE if riders is None else BLACK)
			if riders is not None:
				canvas.small(text_end + 3, cell.bottom - 2, str(riders), BLACK)
	strip = Box(window.x + left_width, y, window.width - left_width, times.bottom - y)
	canvas.well(Box(strip.x, strip.y, strip.width - SCROLLBAR, strip.height))
	canvas.scrollbar(Box(strip.right - SCROLLBAR, strip.y, SCROLLBAR, strip.height), 0, 1)
	rule_x, row = strip.x + 64, 28
	centre = [strip.y + 18 + index * row for index in range(len(state.stops))]
	canvas.draw.rectangle((rule_x - 3, centre[0], rule_x + 3, centre[-1]), fill=BLACK)
	canvas.draw.rectangle((rule_x - 2, centre[0], rule_x + 2, centre[-1]), fill=LINE)
	for leg, up in state.on_legs:
		draw_vehicle(canvas, state, rule_x, (centre[leg] + centre[leg + 1]) // 2, up)
	for index, stop in enumerate(state.stops):
		canvas.disc(rule_x, centre[index], stop.end)
		canvas.text(Box(rule_x + 54, centre[index] - 10, 170, 20), stop.name)
	route = Box(window.x, times.bottom, window.width, TEXT_BUTTON)
	draw_route_bar(canvas, route, state)
	orders = Box(window.x, route.bottom, window.width, 8 * 17 + 6)
	canvas.well(Box(orders.x, orders.y, orders.width - SCROLLBAR, orders.height))
	canvas.scrollbar(Box(orders.right - SCROLLBAR, orders.y, SCROLLBAR, orders.height), 0, 0.6)
	for index, stop in enumerate(state.stops):
		line = Box(orders.x, orders.y + 3 + index * 17, orders.width - SCROLLBAR, 17)
		chosen = index == state.selected
		if chosen:
			canvas.draw.rectangle((line.x + 1, line.y, line.right - 2, line.bottom - 1), fill=GREY.dark)
		colour = WHITE if chosen else BLACK
		canvas.text(Box(line.x + 8, line.y, 28, 17), f"{index + 1}", WHITE if chosen else MUTED, Align.END)
		canvas.icon("nonstop_small", Box(line.x + 44, line.y, 18, 17))
		canvas.text(Box(line.x + 70, line.y, 300, 17), stop.name, colour)
		if stop.wait is not None:
			x = canvas.icon("clock_small", Box(line.x + 380, line.y, 18, 17)) + 6
			canvas.text(Box(x, line.y, 120, 17), f"waits {stop.wait} min", colour)
		if stop.end:
			canvas.text(Box(line.right - 60, line.y, 48, 17), "end", colour, Align.END)
	tools = Box(window.x, orders.bottom, window.width, ICON_BUTTON)
	draw_tool_row(canvas, Box(window.x, window.y, window.width, tools.bottom - window.y), tools)
	return tools.bottom


def draw_top(canvas: LineCanvas, window: Box, state: LineState) -> int:
	y = draw_caption(canvas, window, state)
	identity = Box(window.x, y, 322, 69)
	draw_identity(canvas, identity, state)
	draw_problems(canvas, Box(identity.right, y, window.width - identity.width, 69), state, short=True)
	leave = Box(window.x, identity.bottom, window.width, TEXT_BUTTON)
	draw_leave(canvas, leave)
	return leave.bottom


def draw_bottom(canvas: LineCanvas, window: Box, y: int, state: LineState) -> int:
	stops = Box(window.x, y, window.width - 260, 8 * 20 + 6)
	draw_route(canvas, stops, state, row=20, flags=True)
	block = Box(stops.right, stops.y, 260, stops.height)
	draw_tool_block(canvas, Box(window.x, window.y, window.width, block.bottom - window.y), block)
	return block.bottom


def draw_day_board(canvas: LineCanvas, window: Box, state: LineState) -> int:
	"""Direction 2: a station board over the line's own diagram."""
	y = draw_top(canvas, window, state)
	board = Box(window.x, y, window.width, 176)
	draw_board(canvas, board, state, now=clock(14, 20))
	route = Box(window.x, board.bottom, window.width, TEXT_BUTTON)
	draw_route_bar(canvas, route, state)
	return draw_bottom(canvas, window, route.bottom, state)


def draw_day_chart(canvas: LineCanvas, window: Box, state: LineState) -> int:
	"""Direction 3: the day as bars over the line's diagram, with the tools beside it."""
	y = draw_top(canvas, window, state)
	chart = Box(window.x, y, window.width, 176)
	draw_chart(canvas, chart, state, now=clock(14, 20))
	route = Box(window.x, chart.bottom, window.width, TEXT_BUTTON)
	draw_route_bar(canvas, route, state)
	return draw_bottom(canvas, window, route.bottom, state)


type Drawer = Callable[[LineCanvas, Box, LineState], int]


def sheet(map_shot: Path, icons: dict[str, Image.Image], draw: Drawer, out: Path) -> None:
	"""One direction over the map, short of trams on top and with enough below."""
	image = Image.open(map_shot).convert("RGB").crop((0, 100, SHEET_WIDTH, 1200))
	canvas = LineCanvas(image, icons)
	bottom = 0
	for state in (SHORT_OF_TRAMS, ENOUGH_TRAMS):
		bottom = draw(canvas, Box(MARGIN, bottom + MARGIN, WINDOW_WIDTH, 0), state)
	image.crop((0, 0, SHEET_WIDTH, bottom + MARGIN)).save(out)


def main() -> None:
	map_shot, out_dir = (Path(argument) for argument in sys.argv[1:3])
	icons = load_icons(Path(__file__).parent / "icons")
	for name, draw in (("1-icons", draw_zones), ("2-board", draw_day_board), ("3-chart", draw_day_chart)):
		sheet(map_shot, icons, draw, out_dir / f"line-look-{name}.png")


if __name__ == "__main__":
	main()
