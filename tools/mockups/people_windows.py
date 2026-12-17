"""Mockup sheets for following one person and for finding people (docs/ui/people-follow.md).

Usage, with a Pillow that has font support: python tools/mockups/people_windows.py <town shot> <close shot of the tram> <out dir>

Both shots are 1920x1200 and paused at the same minute: the standing save, Thursday 16:51, centred on tile 300,535 at
normal zoom, and on tile 303,547 at 2x in.
"""
import math
import sys
from dataclasses import dataclass
from itertools import pairwise
from pathlib import Path

from PIL import Image, ImageDraw

from game_window import (
	BLACK, CAPTION_HEIGHT, CONTROL_HEIGHT, ORANGE, PAD, PRESSED, ROW_HEIGHT, SCROLLBAR_WIDTH, WHITE,
	Align, Box, Canvas, Colour, text_width,
)

type Point = tuple[int, int]

GREY: Colour = (72, 64, 48)
LINE_C: Colour = (228, 92, 128)
BEHIND: Colour = (112, 84, 92)
LINE_PM: Colour = (232, 160, 40)
WALK: Colour = (252, 252, 252)

RIDE: list[Point] = [(424, 1000), (925, 845), (1380, 797), (1645, 557)]
WALK_HOME: list[Point] = [(1645, 557), (1680, 562), (1784, 613)]
TRAM: Point = (1262, 842)
SIGNS = [(361, 959, 526, 977), (1328, 759, 1480, 777), (1570, 511, 1750, 529), (746, 807, 1030, 825)]
RIDE_LEG_NOW = 1

PERSON_WIDTH = 452
PICTURE_HEIGHT = 168
LABEL_WIDTH = 64


@dataclass(frozen=True)
class Step:
	"""One part of a trip: a walk, or a ride on a line from one of its stops to another."""
	time: str
	text: str
	note: str
	line: str = ""
	colour: Colour = LINE_C
	now: bool = False


TRIP = [
	Step("Now", "La Fábrica to Calle Mayor", "2 stops left", line="C", now=True),
	Step("17:05", "Walk home", "6 min"),
]
FACTS = [
	("Home", ["", "Houses", " in ", "Puerto de la Merced"]),
	("Works", ["", "Vidriera de Puerto de la Merced", ", day shift"]),
	("Mood", ["Happy"]),
	("Family", ["In ", "Montegarza"]),
]


def dotted_walk(draw: ImageDraw.ImageDraw, path: list[Point], colour: Colour) -> None:
	"""Dots a fixed distance apart along the whole path, so corners do not bunch them."""
	gap = 9.0
	left = 0.0
	for (x1, y1), (x2, y2) in pairwise(path):
		length = math.hypot(x2 - x1, y2 - y1)
		along = left
		while along < length:
			x = round(x1 + (x2 - x1) * along / length)
			y = round(y1 + (y2 - y1) * along / length)
			draw.rectangle((x - 3, y - 2, x + 3, y + 2), fill=BLACK)
			draw.rectangle((x - 2, y - 1, x + 2, y + 1), fill=colour)
			along += gap
		left = along - length


def ride_line(draw: ImageDraw.ImageDraw, path: list[Point], colour: Colour) -> None:
	for start, end in pairwise(path):
		draw.line((start, end), fill=BLACK, width=7)
	for start, end in pairwise(path):
		draw.line((start, end), fill=colour, width=4)


def stop_mark(draw: ImageDraw.ImageDraw, at: Point, big: bool) -> None:
	x, y = at
	size = 5 if big else 3
	draw.rectangle((x - size - 1, y - size - 1, x + size + 1, y + size + 1), fill=BLACK)
	draw.rectangle((x - size, y - size, x + size, y + size), fill=WHITE)


def person_mark(draw: ImageDraw.ImageDraw, at: Point) -> None:
	"""A pointer over the person, or over the vehicle they ride."""
	x, y = at
	draw.polygon([(x - 10, y - 34), (x + 10, y - 34), (x, y - 14)], fill=BLACK)
	draw.polygon([(x - 7, y - 32), (x + 7, y - 32), (x, y - 18)], fill=ORANGE)


def goal_mark(draw: ImageDraw.ImageDraw, at: Point) -> None:
	"""The ground diamond of the tile the trip ends on."""
	x, y = at
	for grow, colour in ((2, BLACK), (0, ORANGE)):
		width, height = 32 + grow * 2, 16 + grow
		diamond = [(x, y - height), (x + width, y), (x, y + height), (x - width, y)]
		draw.line([*diamond, diamond[0]], fill=colour, width=3 if colour == ORANGE else 5)


def draw_route(canvas: Canvas) -> None:
	draw = canvas.draw
	behind = [*RIDE[:RIDE_LEG_NOW + 1], TRAM]
	ahead = [TRAM, *RIDE[RIDE_LEG_NOW + 1:]]
	ride_line(draw, behind, BEHIND)
	ride_line(draw, ahead, LINE_C)
	dotted_walk(draw, WALK_HOME, WALK)
	goal_mark(draw, (1797, 626))
	for index, at in enumerate(RIDE):
		stop_mark(draw, at, big=index in (0, len(RIDE) - 1))
	person_mark(draw, TRAM)


def badge(canvas: Canvas, x: int, box: Box, label: str, colour: Colour) -> int:
	"""A line's badge as the game's signs show it. Returns the x after it."""
	width = text_width(label) + 14
	canvas.draw.rounded_rectangle((x, box.y + 1, x + width, box.bottom - 2), radius=6, fill=colour, outline=BLACK)
	canvas.text(Box(x + 1, box.y, width, box.height), label, WHITE, Align.CENTRE)
	return x + width + 8


def draw_facts(canvas: Canvas, box: Box, facts: list[tuple[str, list[str]]]) -> None:
	for index, (label, parts) in enumerate(facts):
		row = Box(box.x, box.y + index * ROW_HEIGHT, box.width, ROW_HEIGHT)
		canvas.text(row, label, GREY)
		canvas.figures(Box(row.x + LABEL_WIDTH, row.y, row.width - LABEL_WIDTH, row.height), parts)


def draw_trip(canvas: Canvas, box: Box, steps: list[Step]) -> None:
	for index, step in enumerate(steps):
		row = Box(box.x, box.y + index * CONTROL_HEIGHT, box.width, CONTROL_HEIGHT)
		if step.now:
			canvas.draw.rectangle((row.x - 4, row.y, row.right + 3, row.bottom - 1), fill=PRESSED)
		colour = WHITE if step.now else BLACK
		canvas.text(row, step.time, colour)
		x = row.x + LABEL_WIDTH
		if step.line:
			x = badge(canvas, x, row, step.line, step.colour)
		canvas.text(Box(x, row.y, row.right - 100 - x, row.height), step.text, colour)
		canvas.text(Box(row.right - 100, row.y, 100, row.height), step.note, colour, Align.END)


def follow_button(canvas: Canvas, window: Box, pressed: bool) -> None:
	"""The follow button beside shade and pin, where the window has it today."""
	box = Box(window.right - 60, window.y, 20, CAPTION_HEIGHT)
	canvas.panel(box, pressed)
	x, y = box.x + 10, box.y + 9
	canvas.draw.ellipse((x - 4, y - 5, x + 4, y + 3), fill=BLACK)
	canvas.draw.polygon([(x - 3, y + 1), (x + 3, y + 1), (x, y + 8)], fill=BLACK)
	canvas.draw.rectangle((x - 1, y - 2, x + 1, y), fill=WHITE if pressed else canvas.theme.face)


def draw_person_picture(canvas: Canvas, x: int, y: int, close_shot: Image.Image) -> Box:
	"""Direction B: the picture that stays on the person, the trip and the facts."""
	trip_height = CONTROL_HEIGHT + len(TRIP) * CONTROL_HEIGHT + 6
	height = CAPTION_HEIGHT + PICTURE_HEIGHT + 4 + trip_height + len(FACTS) * ROW_HEIGHT + 6
	window = Box(x, y, PERSON_WIDTH, height)
	canvas.panel(window)
	canvas.caption(window, "Dolores Nieto Vidal", resizable=True)
	follow_button(canvas, window, pressed=False)
	picture = Box(x, y + CAPTION_HEIGHT, PERSON_WIDTH, PICTURE_HEIGHT + 4)
	canvas.panel(picture, pressed=True)
	left, top = 995 - (PERSON_WIDTH - 4) // 2, 625 - PICTURE_HEIGHT // 2
	canvas.image.paste(close_shot.crop((left, top, left + PERSON_WIDTH - 4, top + PICTURE_HEIGHT)), (x + 2, picture.y + 2))
	person_mark(canvas.draw, (x + PERSON_WIDTH // 2, picture.y + PICTURE_HEIGHT // 2))

	trip = Box(x, picture.bottom, PERSON_WIDTH, trip_height)
	canvas.panel(trip)
	canvas.text(Box(x + 6, trip.y + 2, PERSON_WIDTH - 12, CONTROL_HEIGHT), "Going home, there about 17:11")
	draw_trip(canvas, Box(x + 6, trip.y + 2 + CONTROL_HEIGHT, PERSON_WIDTH - 12, 0), TRIP)
	facts = Box(x, trip.bottom, PERSON_WIDTH, window.bottom - trip.bottom)
	canvas.panel(facts)
	draw_facts(canvas, Box(x + 6, facts.y + 3, PERSON_WIDTH - 12, 0), FACTS)
	return window


def draw_person_text(canvas: Canvas, x: int, y: int) -> Box:
	"""Direction A: today's window, its rows unchanged."""
	rows = [
		*FACTS[:2],
		("Now", ["Riding ", "C 14"]),
		("Next", ["Gets off at ", "Calle Mayor"]),
		("Today", ["Nothing timed while riding"]),
		*FACTS[2:],
	]
	window = Box(x, y, PERSON_WIDTH, CAPTION_HEIGHT + len(rows) * ROW_HEIGHT + 6)
	canvas.panel(window)
	canvas.caption(window, "Dolores Nieto Vidal", resizable=True)
	follow_button(canvas, window, pressed=False)
	draw_facts(canvas, Box(x + 6, y + CAPTION_HEIGHT + 3, PERSON_WIDTH - 12, 0), rows)
	return window


def tag(canvas: Canvas, x: int, y: int, text: str) -> None:
	"""The sheet's own label, not part of the game."""
	width = text_width(text) + 16
	canvas.draw.rectangle((x, y, x + width, y + 21), fill=(24, 32, 52))
	canvas.text(Box(x + 8, y, width, 22), text, WHITE)


@dataclass(frozen=True)
class Column:
	title: str
	width: int
	align: Align = Align.START


@dataclass(frozen=True)
class Row:
	cells: list[str]
	line: str = ""
	colour: Colour = LINE_C
	picked: bool = False


def draw_table(canvas: Canvas, box: Box, columns: list[Column], rows: list[Row], share: float) -> None:
	header = Box(box.x, box.y, box.width, CONTROL_HEIGHT)
	canvas.panel(header)
	body = Box(box.x, header.bottom, box.width - SCROLLBAR_WIDTH, box.height - CONTROL_HEIGHT)
	canvas.panel(body)
	canvas.scrollbar(Box(body.right, body.y, SCROLLBAR_WIDTH, body.height), 0.0, share)
	for index, row in enumerate(rows):
		if row.picked:
			y = body.y + 2 + index * ROW_HEIGHT
			canvas.draw.rectangle((body.x + 1, y, body.right - 2, y + ROW_HEIGHT - 1), fill=PRESSED)
	x = box.x + 6
	for number, column in enumerate(columns):
		canvas.text(Box(x, header.y, column.width - 8, header.height), column.title, align=column.align)
		for index, row in enumerate(rows):
			cell = Box(x, body.y + 2 + index * ROW_HEIGHT, column.width - 8, ROW_HEIGHT)
			colour = WHITE if row.picked else BLACK
			if number == 1 and row.line:
				start = badge(canvas, cell.x, cell, row.line, row.colour)
				cell = Box(start, cell.y, cell.right - start, cell.height)
			canvas.text(cell, row.cells[number], colour, column.align)
		x += column.width


def draw_filters(canvas: Canvas, box: Box, filters: list[tuple[str, int]], find: str) -> None:
	x = box.x
	for label, width in filters:
		canvas.dropdown(Box(x, box.y, width, box.height), label)
		x += width
	field = Box(x, box.y, box.right - x, box.height)
	canvas.panel(field, pressed=True)
	canvas.text(field.inset(PAD + 2), find, GREY)


def list_window(canvas: Canvas, box: Box, title: str) -> Box:
	canvas.panel(box)
	canvas.caption(box, title, resizable=True)
	return Box(box.x, box.y + CAPTION_HEIGHT, box.width, CONTROL_HEIGHT)


NAME_COLUMNS = [Column("Name", 190), Column("Doing", 290), Column("There at", 88, Align.END), Column("Mood", 98, Align.END)]
TOWN_NAMES = [
	Row(["Dolores Nieto Vidal", "to Calle Mayor, going home", "17:11", "Happy"], line="C"),
	Row(["Andrés Molina Rubio", "At work, Vidriera", "", "Content"]),
	Row(["Carmen Gil Serrano", "Walking to Plaza Mayor", "16:58", "Happy"]),
	Row(["Javier Soto Campos", "Waiting at Mercado, 14 min", "", "Content"]),
	Row(["Lucía Ortega Prieto", "At school", "", "Delighted"]),
	Row(["Pablo Reyes Cano", "Stranded at Montegarza, 2 days", "", "Miserable"]),
	Row(["Teresa Blanco Marín", "Walking the dog", "17:20", "Happy"]),
	Row(["Manuel Cruz Herrero", "At home", "", "Content"]),
	Row(["Rosa Lozano Vega", "to El Arrabal, shopping", "17:02", "Happy"], line="PM", colour=LINE_PM),
	Row(["Diego Peña Santos", "At work, Vidriera", "", "Happy"]),
	Row(["Elena Fuentes Mora", "At home", "", "Content"]),
	Row(["Hugo Navarro Gil", "At school", "", "Happy"]),
]
GROUP_COLUMNS = [Column("Doing", 110), Column("Where", 366), Column("People", 92, Align.END), Column("Unhappy", 98, Align.END)]
GROUPS = [
	Row(["Stranded", "Montegarza", "2", "2"]),
	Row(["Riding", "to Calle Mayor", "41", "2"], line="C", picked=True),
	Row(["Riding", "to Plaza Mayor", "38", "0"], line="PM", colour=LINE_PM),
	Row(["Riding", "to La Fábrica", "17", "1"], line="C"),
	Row(["Waiting", "Plaza Mayor", "23", "6"]),
	Row(["Waiting", "Mercado", "9", "0"]),
	Row(["Walking", "home", "312", "20"]),
	Row(["Walking", "to the shops", "64", "3"]),
	Row(["Walking", "for a stroll", "58", "1"]),
	Row(["At work", "Torre acristalada de Puerto de la Merced", "598", "31"]),
	Row(["At work", "Vidriera de Puerto de la Merced", "204", "9"]),
	Row(["At home", "", "14,870", "702"]),
]
ABOARD_COLUMNS = [Column("Name", 186), Column("Gets off at", 150), Column("For", 112)]
ABOARD = [
	Row(["Dolores Nieto Vidal", "Calle Mayor", "Going home"]),
	Row(["Marta Ibáñez Lara", "Calle Mayor", "Going home"]),
	Row(["Óscar Vidal Romero", "Calle Mayor", "Shopping"]),
	Row(["Irene Pastor Díaz", "Mercado", "Family"]),
	Row(["Raúl Crespo Ramos", "Avenida", "Going home"]),
	Row(["Sara Méndez Ortiz", "Avenida", "Evening out"]),
]
LIVING_COLUMNS = [Column("Name", 186), Column("Doing", 262)]
LIVING = [
	Row(["Dolores Nieto Vidal", "Riding home"]),
	Row(["Alberto Nieto Vidal", "At school"]),
	Row(["Carla Romero Sanz", "At work, Vidriera"]),
	Row(["Felipe Duarte Moya", "At home"]),
]

LIST_WIDTH = 693
LIST_HEIGHT = CAPTION_HEIGHT + CONTROL_HEIGHT * 2 + 12 * ROW_HEIGHT + 4
PLACE_WIDTH = 475


def draw_names_list(canvas: Canvas, x: int, y: int) -> Box:
	window = Box(x, y, LIST_WIDTH, LIST_HEIGHT)
	filters = list_window(canvas, window, "People")
	draw_filters(canvas, filters, [("Puerto de la Merced", 220), ("Doing anything", 180)], "Find a name")
	draw_table(canvas, Box(x, filters.bottom, LIST_WIDTH, window.bottom - filters.bottom), NAME_COLUMNS, sorted(TOWN_NAMES, key=lambda row: row.cells[0]), 0.02)
	return window


def draw_groups_list(canvas: Canvas, x: int, y: int) -> Box:
	window = Box(x, y, LIST_WIDTH, LIST_HEIGHT)
	filters = list_window(canvas, window, "People")
	draw_filters(canvas, filters, [("Puerto de la Merced", 220), ("Doing anything", 180)], "Find a name")
	draw_table(canvas, Box(x, filters.bottom, LIST_WIDTH, window.bottom - filters.bottom), GROUP_COLUMNS, GROUPS, 0.2)
	return window


def draw_opened_group(canvas: Canvas, x: int, y: int) -> Box:
	"""The same window after a click on a group, with the group as a filter."""
	window = Box(x, y, LIST_WIDTH, LIST_HEIGHT)
	filters = list_window(canvas, window, "People")
	draw_filters(canvas, filters, [("Puerto de la Merced", 220), ("C to Calle Mayor", 180)], "Find a name")
	names = ["Dolores Nieto Vidal", "Marta Ibáñez Lara", "Óscar Vidal Romero", "Nuria Campos Gil", "Iván Prieto Soto", "Alicia Moreno Cruz",
		"Tomás Herrera Blanco", "Julia Vega Lozano", "Marcos Rubio Peña", "Laura Santos Cano", "Adrián Mora Reyes", "Silvia Serrano Gil"]
	reasons = ["going home", "going home", "shopping", "going home", "going home", "evening out", "going home", "going home", "going home", "family visit", "going home", "shopping"]
	moods = ["Happy", "Content", "Happy", "Unhappy", "Content", "Delighted", "Happy", "Content", "Happy", "Happy", "Unhappy", "Content"]
	times = ["17:11", "17:09", "17:14", "17:12", "17:08", "17:15", "17:10", "17:13", "17:09", "17:12", "17:11", "17:16"]
	rows = [Row([name, f"to Calle Mayor, {reason}", time, mood], line="C") for name, reason, time, mood in zip(names, reasons, times, moods, strict=True)]
	draw_table(canvas, Box(x, filters.bottom, LIST_WIDTH, window.bottom - filters.bottom), NAME_COLUMNS, rows, 0.3)
	return window


def draw_place_list(canvas: Canvas, x: int, y: int, title: str, columns: list[Column], rows: list[Row]) -> Box:
	height = CAPTION_HEIGHT + CONTROL_HEIGHT + 6 * ROW_HEIGHT + 4
	window = Box(x, y, PLACE_WIDTH, height)
	canvas.panel(window)
	canvas.caption(window, title, resizable=True)
	draw_table(canvas, Box(x, y + CAPTION_HEIGHT, PLACE_WIDTH, height - CAPTION_HEIGHT), columns, rows, 0.9 if len(rows) > 5 else 1.0)
	return window


def follow_sheet(town: Image.Image, close_shot: Image.Image) -> Image.Image:
	canvas = Canvas(town.copy())
	draw_route(canvas)
	for sign in SIGNS:
		canvas.image.paste(town.crop(sign), sign[:2])
	tag(canvas, 20, 44, "A  Today's window, plus the route on the map")
	draw_person_text(canvas, 20, 68)
	tag(canvas, 20, 244, "B  A picture that stays on them, and the trip")
	draw_person_picture(canvas, 20, 268, close_shot)
	return canvas.image


def list_sheet(town: Image.Image) -> Image.Image:
	canvas = Canvas(town.copy())
	tag(canvas, 20, 44, "1  Names only")
	draw_names_list(canvas, 20, 68)
	tag(canvas, 20, 354, "2  Groups first")
	draw_groups_list(canvas, 20, 378)
	tag(canvas, 733, 354, "2  After a click on the lit group")
	draw_opened_group(canvas, 733, 378)
	tag(canvas, 20, 664, "3  No list window, you ask a vehicle, a stop or a building")
	draw_place_list(canvas, 20, 688, "People aboard C 14", ABOARD_COLUMNS, ABOARD)
	draw_place_list(canvas, 515, 688, "People living here", LIVING_COLUMNS, LIVING)
	return canvas.image.crop((0, 32, 1446, 840))


def main() -> None:
	town = Image.open(sys.argv[1]).convert("RGB")
	close_shot = Image.open(sys.argv[2]).convert("RGB")
	out = Path(sys.argv[3])
	follow_sheet(town, close_shot).save(out / "people_follow.png")
	list_sheet(town).save(out / "people_list.png")


if __name__ == "__main__":
	main()
