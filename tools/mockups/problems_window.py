"""Mockup sheets for the Problems window and the two windows that lose their cause text (docs/ui/problems-window.md).

Usage: uv run --with pillow --with numpy python tools/mockups/problems_window.py <clean 1920x1200 map shot> <out dir>
"""
import math
import sys
from dataclasses import dataclass, replace
from itertools import pairwise
from pathlib import Path

from PIL import Image, ImageDraw

from game_window import (
	BLACK, CAPTION_HEIGHT, CONTROL_HEIGHT, INDENT, LIGHT, ORANGE, PAD, PRESSED, ROW_HEIGHT, SCROLLBAR_WIDTH, WHITE,
	Align, Box, Canvas, Colour, shortened, text_width,
)

RED: Colour = (252, 52, 52)
AMBER: Colour = (232, 184, 16)
PINK: Colour = (236, 156, 164)
VIOLET: Colour = (140, 104, 252)
GREEN: Colour = (124, 200, 76)
BLUE: Colour = (88, 168, 240)
CREAM: Colour = (252, 216, 152)

WINDOW_WIDTH = 968
LIST_ROWS = 12
FILTER_WIDTHS = (230, 205, 225, 154, 154)
FOR_WIDTH = 172
PROBLEM_WIDTH = 232
TOWN_WIDTH = 184
MISSED_WIDTH = 64

ALL_TOWNS = "All towns"
ALL_KINDS = "All needs and wishes"
ALL_PROBLEMS = "All problems"
HOME_TOWN = "Puerto de la Merced"


@dataclass(frozen=True)
class Problem:
	kind: str
	name: str
	colour: Colour
	town: str
	where: str
	missed: int


@dataclass(frozen=True)
class ListState:
	"""What the window shows: its filters, its rows and the row picked."""
	problems: list[Problem]
	town: str = ALL_TOWNS
	kind: str = ALL_KINDS
	problem: str = ALL_PROBLEMS
	only_mine: bool = False
	on_map: bool = True
	selected: int | None = None
	total: int | None = None
	missed: int | None = None
	empty_text: str = ""


TOWN_PROBLEMS = [
	Problem("Work", "No stop near home", RED, HOME_TOWN, "worst 18 tiles south-west of centre", 412),
	Problem("School", "No stop near home", RED, HOME_TOWN, "worst 21 tiles south of centre", 188),
	Problem("Work", "No route", AMBER, HOME_TOWN, "Plaza Mayor to Almacenes", 120),
	Problem("Eating out", "No meal", CREAM, HOME_TOWN, "near Plaza Mayor", 96),
	Problem("Work", "No ride by shift start", VIOLET, HOME_TOWN, "Plaza Mayor to El Arrabal", 84),
	Problem("Family visits", "No route", AMBER, HOME_TOWN, "El Arrabal to Benapelícanos", 52),
	Problem("Food shopping", "No milk", CREAM, HOME_TOWN, "near Plaza Mayor", 40),
	Problem("School", "Ride too long", GREEN, HOME_TOWN, "El Arrabal to Plaza Mayor", 36),
	Problem("Clinic or hospital", "No way to a doctor", CREAM, HOME_TOWN, "17 tiles south of centre", 12),
	Problem("Trips to other towns", "Guest beds full", CREAM, HOME_TOWN, "Cangrejal de Arriba", 9),
	Problem("Goods shopping", "No furniture", CREAM, HOME_TOWN, "near Almacenes", 6),
	Problem("Outings", "Stranded", BLUE, HOME_TOWN, "Almacenes", 2),
]

ALL_TOWN_PROBLEMS = [
	Problem("Work", "No stop near home", RED, "Benapelícanos", "worst 12 tiles east of centre", 1_904),
	Problem("Work", "No route", AMBER, "San Juan del Goy", "Panificadora de San Juan del Goy to Plaza Mayor", 640),
	Problem("Work", "No stop near home", RED, HOME_TOWN, "worst 18 tiles south-west of centre", 412),
	Problem("Food shopping", "No bread", CREAM, "Cangrejal de Arriba", "near Mercado", 310),
	Problem("School", "No stop near home", RED, "Benacarbón de Arriba", "worst 9 tiles north of centre", 264),
	Problem("Work", "No ride home after shift", VIOLET, "San Juan del Goy", "Mercado to Plaza Mayor", 212),
	Problem("School", "No stop near home", RED, HOME_TOWN, "worst 21 tiles south of centre", 188),
	Problem("Trips to other towns", "No route", AMBER, "Benacuervos del Campo", "Calle Real to Cangrejal de Arriba", 140),
	Problem("Work", "No route", AMBER, HOME_TOWN, "Plaza Mayor to Almacenes", 120),
	Problem("Eating out", "No meal", CREAM, HOME_TOWN, "near Plaza Mayor", 96),
	Problem("Work", "No ride back", PINK, "Canillas de las Neoaves", "Hullera de San Juan del Goy to Calle Mayor", 90),
	Problem("Work", "No ride by shift start", VIOLET, HOME_TOWN, "Plaza Mayor to El Arrabal", 84),
]


def shortened_pair(text: str, width: int) -> str:
	"""A pair of stops cut at its longer name, so both ends stay readable."""
	if " to " not in text or text_width(text) <= width:
		return shortened(text, width)
	ends = text.split(" to ")
	other = min(ends, key=text_width)
	room = width - text_width(f" to {other}")
	return " to ".join(end if end == other else shortened(end, room) for end in ends)


def window_height(rows: int = LIST_ROWS) -> int:
	return CAPTION_HEIGHT + CONTROL_HEIGHT + CONTROL_HEIGHT + rows * ROW_HEIGHT + 4 + CONTROL_HEIGHT


def draw_filters(canvas: Canvas, box: Box, state: ListState) -> None:
	x = box.x
	colours = dict(PROBLEM_MENU)
	for width, label in zip(FILTER_WIDTHS, (state.town, state.kind, state.problem)):
		canvas.dropdown(Box(x, box.y, width, box.height), label, colours.get(label))
		x += width
	canvas.button(Box(x, box.y, FILTER_WIDTHS[3], box.height), "Only my stops", state.only_mine)
	x += FILTER_WIDTHS[3]
	canvas.button(Box(x, box.y, FILTER_WIDTHS[4], box.height), "Show on map", state.on_map)


def draw_problems(canvas: Canvas, x: int, y: int, state: ListState) -> Box:
	window = Box(x, y, WINDOW_WIDTH, window_height())
	canvas.panel(window)
	canvas.caption(window, "Problems", resizable=True)
	filters = Box(x, y + CAPTION_HEIGHT, WINDOW_WIDTH, CONTROL_HEIGHT)
	draw_filters(canvas, filters, state)

	has_town = state.town == ALL_TOWNS
	kind_x = x + 6
	problem_x = kind_x + FOR_WIDTH
	town_x = problem_x + PROBLEM_WIDTH
	where_x = town_x + (TOWN_WIDTH if has_town else 0)
	missed_right = window.right - SCROLLBAR_WIDTH - 6
	where_width = missed_right - MISSED_WIDTH - 8 - where_x

	header = Box(x, filters.bottom, WINDOW_WIDTH, CONTROL_HEIGHT)
	canvas.panel(header)
	canvas.text(Box(kind_x, header.y, FOR_WIDTH - 8, header.height), "For")
	canvas.text(Box(problem_x, header.y, PROBLEM_WIDTH - 8, header.height), "Problem")
	if has_town:
		canvas.text(Box(town_x, header.y, TOWN_WIDTH - 8, header.height), "Town")
	canvas.text(Box(where_x, header.y, where_width, header.height), "Where")
	canvas.text(Box(missed_right - MISSED_WIDTH, header.y, MISSED_WIDTH, header.height), "Missed", align=Align.END)

	body = Box(x, header.bottom, WINDOW_WIDTH - SCROLLBAR_WIDTH, LIST_ROWS * ROW_HEIGHT + 4)
	canvas.panel(body)
	if state.empty_text:
		canvas.text(Box(kind_x, body.y + 2, body.width - 12, ROW_HEIGHT), state.empty_text)
	for index, problem in enumerate(state.problems[:LIST_ROWS]):
		row = Box(x, body.y + 2 + index * ROW_HEIGHT, body.width, ROW_HEIGHT)
		picked = index == state.selected
		if picked:
			canvas.draw.rectangle((row.x + 1, row.y, row.right - 2, row.bottom - 1), fill=PRESSED)
		colour = WHITE if picked else BLACK
		canvas.text(Box(kind_x, row.y, FOR_WIDTH - 8, row.height), problem.kind, colour)
		name_x = canvas.swatch(problem_x, row, problem.colour)
		canvas.text(Box(name_x, row.y, town_x - 8 - name_x, row.height), problem.name, colour)
		if has_town:
			canvas.text(Box(town_x, row.y, TOWN_WIDTH - 8, row.height), problem.town, colour)
		canvas.text(Box(where_x, row.y, where_width, row.height), shortened_pair(problem.where, where_width), colour)
		missed_box = Box(missed_right - MISSED_WIDTH, row.y, MISSED_WIDTH, row.height)
		canvas.text(missed_box, f"{problem.missed:,}", WHITE if picked else ORANGE, Align.END)
	total = state.total or len(state.problems)
	canvas.scrollbar(Box(body.right, body.y, SCROLLBAR_WIDTH, body.height), 0, min(LIST_ROWS / max(total, 1), 1))

	footer = Box(x, body.bottom, WINDOW_WIDTH, CONTROL_HEIGHT)
	canvas.panel(footer)
	missed = state.missed if state.missed is not None else sum(problem.missed for problem in state.problems)
	parts = ["Problems: ", f"{total:,}", "   Trips missed: ", f"{missed:,}"]
	canvas.figures(footer.inset(6), parts)
	canvas.resize_corner(window)
	return window


NEEDS = [("Work and school", "71%"), ("Food shopping", "88%"), ("Clinic or hospital", "64%")]
WISHES = [("Outings", "52%"), ("Family visits", "38%"), ("Trips to other towns", "20%"), ("Goods shopping", "47%"), ("Eating out", "61%")]
GROCERIES = [
	("13 tiles east of centre", "stocked"), ("near Plaza Mayor", "no milk"), ("18 tiles north-west of centre", "no bread, milk or vegetables"),
	("near El Arrabal", "no food yet"),
]
RESTAURANTS = [
	("near Plaza Mayor", "eggs, meat, bread", "draws visitors"), ("near El Arrabal", "fish, eggs, dairy", "no fish"),
	("56 tiles north-west of centre", "fish, vegetables, dairy", "no food yet"), ("60 tiles north-east of centre", "meat, vegetables, bugos", "no food yet"),
]


def draw_share_group(canvas: Canvas, box: Box, title: str, share: str, rows: list[tuple[str, str]], lit: str | None) -> None:
	"""A group's share over a raised row per kind, each of which opens Problems on that kind."""
	for index, (name, percent) in enumerate([(title, share), *rows]):
		row = Box(box.x, box.y + index * CONTROL_HEIGHT, box.width, CONTROL_HEIGHT)
		is_lit = name == lit
		canvas.panel(row, is_lit)
		indent = PAD + 2 if index == 0 else INDENT + PAD
		canvas.text(Box(row.x + indent, row.y, row.width - indent - 60, row.height), name, WHITE if is_lit else BLACK)
		canvas.text(Box(row.right - 60, row.y, 54, row.height), percent, WHITE if is_lit else ORANGE, Align.END)


def draw_people(canvas: Canvas, x: int, y: int, lit: str | None = None) -> Box:
	width = 720
	group_height = (1 + len(WISHES)) * CONTROL_HEIGHT
	list_height = 4 * ROW_HEIGHT + 4
	height = CAPTION_HEIGHT + 20 + group_height + 2 * ROW_HEIGHT + 8 + 2 * (CONTROL_HEIGHT + list_height)
	window = Box(x, y, width, height)
	canvas.panel(window)
	canvas.caption(window, f"{HOME_TOWN} people", resizable=False)
	top = y + CAPTION_HEIGHT
	canvas.figures(Box(x + 6, top + 1, width - 12, 18), ["Residents: ", "22,710", "   Jobs in town: ", "27,005", "   Visitors: ", "37", " (", "12", " staying)"])
	top += 20
	half = width // 2
	draw_share_group(canvas, Box(x + 1, top, half - 1, group_height), "Needs met", "78%", NEEDS, lit)
	draw_share_group(canvas, Box(x + half, top, half - 1, group_height), "Wishes met", "41%", WISHES, lit)
	top += group_height + 4
	canvas.figures(Box(x + 6, top, width - 12, ROW_HEIGHT), ["Guest beds: ", "10", " of ", "908", " taken"])
	top += ROW_HEIGHT
	moves = ["Moved in: ", "27", " (", "19", " from Benapelícanos)   Moved out: ", "25", " (", "11", " to Aldea del Jabalí)"]
	canvas.figures(Box(x + 6, top, width - 12, ROW_HEIGHT), moves)
	top += ROW_HEIGHT + 4
	for title, rows in (("Groceries", GROCERIES), ("Restaurants", RESTAURANTS)):
		canvas.panel(Box(x, top, width, CONTROL_HEIGHT))
		canvas.text(Box(x + 6, top, 300, CONTROL_HEIGHT), title)
		top += CONTROL_HEIGHT
		canvas.panel(Box(x, top, width - SCROLLBAR_WIDTH, list_height))
		columns = (INDENT + PAD, 300, 530) if title == "Restaurants" else (INDENT + PAD, 300)
		for index, row in enumerate(rows):
			for column, text in zip(columns, row):
				canvas.text(Box(x + column, top + 2 + index * ROW_HEIGHT, width - column - 30, ROW_HEIGHT), text)
		canvas.scrollbar(Box(x + width - SCROLLBAR_WIDTH, top, SCROLLBAR_WIDTH, list_height), 0, 0.5)
		top += list_height
	return window


def draw_town(canvas: Canvas, x: int, y: int, map_shot: Image.Image) -> Box:
	lines = [
		["Population: ", "22,710", "  Visitors: ", "37", "  Houses: ", "2,161"],
		["Needs met: ", "78%"],
		["Wishes met: ", "41%"],
		["Power: ", "62%", " from Central de Cantagrillos, ", "121", " tiles NW"],
		["    ", "56.3", " of ", "90.9", " t of coal a day"],
		["Passengers: ", "926", " of ", "4,111", " a day"],
		["Mail: ", "120", " of ", "499", " a day"],
		["Town grows every ", "6", " days"],
		["     Building 3 homes slowly, no steel or glass"],
	]
	width, view_height = 530, 130
	window = Box(x, y, width, CAPTION_HEIGHT + view_height + len(lines) * ROW_HEIGHT + 8 + CONTROL_HEIGHT)
	canvas.panel(window)
	canvas.caption(window, f"{HOME_TOWN} (City)", resizable=True)
	view = map_shot.crop((710, 490, 710 + width - 6, 490 + view_height - 6))
	canvas.image.paste(view, (x + 3, y + CAPTION_HEIGHT + 3))
	top = y + CAPTION_HEIGHT + view_height + 3
	for line in lines:
		canvas.figures(Box(x + 6, top, width - 12, ROW_HEIGHT), line)
		top += ROW_HEIGHT
	top = window.bottom - CONTROL_HEIGHT
	labels = ["Local Authority", "Coverage", "Cargo Graph", "People", "Problems"]
	spare = width - 16 - sum(text_width(label) for label in labels)
	button_x = x
	for label in labels:
		button_width = text_width(label) + spare // len(labels)
		canvas.button(Box(button_x, top, button_width, CONTROL_HEIGHT), label)
		button_x += button_width
	canvas.panel(Box(button_x, top, window.right - button_x, CONTROL_HEIGHT))
	canvas.resize_corner(window)
	return window


KIND_MENU = [
	(0, ALL_KINDS), (1, "All needs"), (2, "Work and school"), (3, "Work"), (3, "School"), (2, "Food shopping"), (2, "Clinic or hospital"),
	(1, "All wishes"), (2, "Outings"), (2, "Family visits"), (2, "Trips to other towns"), (2, "Goods shopping"), (2, "Eating out"),
]
PROBLEM_MENU: list[tuple[str, Colour | None]] = [
	(ALL_PROBLEMS, None), ("No stop", RED), ("No route", AMBER), ("No ride back", PINK), ("No ride at shift times", VIOLET), ("Ride too long", GREEN),
	("Fell through or stranded", BLUE), ("Out of stock or full", CREAM),
]
TOWN_MENU = [ALL_TOWNS, "Aldea del Carbón", "Aldea del Jabalí", "Benacarbón de Arriba", "Benacuervos del Campo", "Benagarza", "Benamochuelos", "Benapelícanos"]


def draw_menu_row(canvas: Canvas, row: Box, picked: bool) -> Colour:
	if picked:
		canvas.draw.rectangle((row.x, row.y, row.right - 1, row.bottom - 1), fill=BLACK)
	return WHITE if picked else BLACK


def draw_open_menus(canvas: Canvas, x: int, y: int) -> int:
	"""The three lists as they hang under their filters, and return the bottom of the longest."""
	row_height = ROW_HEIGHT + 2
	canvas.dropdown(Box(x, y, FILTER_WIDTHS[0], CONTROL_HEIGHT), ALL_TOWNS)
	menu = Box(x, y + CONTROL_HEIGHT, FILTER_WIDTHS[0], CONTROL_HEIGHT + len(TOWN_MENU) * row_height + 4)
	canvas.panel(menu)
	field = Box(menu.x + 2, menu.y + 2, menu.width - 4, CONTROL_HEIGHT - 2)
	canvas.draw.rectangle((field.x, field.y, field.right - 1, field.bottom - 1), fill=BLACK)
	canvas.text(field.inset(PAD), "Type to filter", LIGHT)
	for index, town in enumerate(TOWN_MENU):
		row = Box(menu.x + 2, field.bottom + 1 + index * row_height, menu.width - SCROLLBAR_WIDTH - 4, row_height)
		canvas.text(row.inset(PAD), town, draw_menu_row(canvas, row, index == 0))
	canvas.scrollbar(Box(menu.right - SCROLLBAR_WIDTH, field.bottom + 1, SCROLLBAR_WIDTH, len(TOWN_MENU) * row_height + 1), 0, 0.15)

	x += FILTER_WIDTHS[0] + 30
	canvas.dropdown(Box(x, y, FILTER_WIDTHS[1], CONTROL_HEIGHT), ALL_KINDS)
	menu = Box(x, y + CONTROL_HEIGHT, FILTER_WIDTHS[1], len(KIND_MENU) * row_height + 4)
	canvas.panel(menu)
	for index, (level, kind) in enumerate(KIND_MENU):
		row = Box(menu.x + 2, menu.y + 2 + index * row_height, menu.width - 4, row_height)
		colour = draw_menu_row(canvas, row, index == 0)
		indent = PAD + level * 12
		canvas.text(Box(row.x + indent, row.y, row.width - indent, row.height), kind, colour)
	bottom = menu.bottom

	x += FILTER_WIDTHS[1] + 30
	canvas.dropdown(Box(x, y, FILTER_WIDTHS[2], CONTROL_HEIGHT), ALL_PROBLEMS)
	menu = Box(x, y + CONTROL_HEIGHT, FILTER_WIDTHS[2], len(PROBLEM_MENU) * row_height + 4)
	canvas.panel(menu)
	for index, (name, colour) in enumerate(PROBLEM_MENU):
		row = Box(menu.x + 2, menu.y + 2 + index * row_height, menu.width - 4, row_height)
		text_colour = draw_menu_row(canvas, row, index == 0)
		start = row.x + PAD if colour is None else canvas.swatch(row.x + PAD, row, colour)
		canvas.text(Box(start, row.y, row.right - start, row.height), name, text_colour)
	return bottom


TOOLBAR_GREY: Colour = (131, 133, 131)


def draw_towns_menu(canvas: Canvas, x: int, y: int, map_shot: Image.Image) -> None:
	"""The main toolbar's towns menu with the entry that opens Problems on all towns."""
	toolbar = map_shot.crop((456, 0, 856, 33))
	canvas.image.paste(toolbar, (x, y))
	items = ["Town directory", "Found town", "Problems"]
	menu = Box(x + 170, y + 33, 150, len(items) * 18 + 2)
	canvas.draw.rectangle((menu.x, menu.y, menu.right - 1, menu.bottom - 1), fill=TOOLBAR_GREY, outline=BLACK)
	for index, item in enumerate(items):
		row = Box(menu.x + 1, menu.y + 1 + index * 18, menu.width - 2, 18)
		canvas.text(row.inset(PAD), item, draw_menu_row(canvas, row, index == 2))


BLOCK = 256


def block_corner(a: int, b: int) -> tuple[float, float]:
	"""A grid corner, counted in steps of x+2y and x-2y, with the offsets measured on the clean map shot."""
	plus, minus = 80 + a * BLOCK, 48 + b * BLOCK
	return (plus + minus) / 2, (plus - minus) / 4


def tint_blocks(image: Image.Image, blocks: list[tuple[int, int]], opacity: float, colour: Colour = RED) -> None:
	"""Tint 4x4 tile blocks of the map's own grid, edged only where a block has no neighbour."""
	overlay = Image.new("RGBA", image.size, (0, 0, 0, 0))
	draw = ImageDraw.Draw(overlay)
	keys = set(blocks)
	for a, b in blocks:
		north, east, south, west = block_corner(a, b + 1), block_corner(a + 1, b + 1), block_corner(a + 1, b), block_corner(a, b)
		draw.polygon([north, east, south, west], fill=(*colour, round(255 * opacity)))
		for neighbour, start, end in (((a, b + 1), north, east), ((a + 1, b), east, south), ((a, b - 1), south, west), ((a - 1, b), west, north)):
			if neighbour not in keys:
				draw.line((*start, *end), fill=(*colour, 255), width=2)
	image.paste(Image.alpha_composite(image.convert("RGBA"), overlay).convert("RGB"))


def draw_arc(image: Image.Image, start: tuple[int, int], end: tuple[int, int], colour: Colour, start_width: float) -> None:
	"""One missed pair: bowed right of travel by 0.16 of its length, tapering to its end, as the game draws it."""
	draw = ImageDraw.Draw(image)
	length = math.dist(start, end)
	along = ((end[0] - start[0]) / length, (end[1] - start[1]) / length)
	right = (-along[1], along[0])
	points: list[tuple[float, float, float]] = []
	steps = 80
	for step in range(steps + 1):
		part = step / steps
		bow = 4 * part * (1 - part) * 0.16 * length
		x = start[0] + (end[0] - start[0]) * part + right[0] * bow
		y = start[1] + (end[1] - start[1]) * part + right[1] * bow
		points.append((x, y, (start_width + (1.6 - start_width) * part) / 2))
	for edge, fill in ((1.5, BLACK), (0, colour)):
		for (x0, y0, half), (x1, y1, _) in pairwise(points):
			draw.line((x0, y0, x1, y1), fill=fill, width=max(round(2 * (half + edge)), 1))
			radius = half + edge
			if radius > 1:
				draw.ellipse((x1 - radius, y1 - radius, x1 + radius, y1 + radius), fill=fill)
	for x, y in (start, end):
		draw.rectangle((x - 5, y - 5, x + 5, y + 5), fill=BLACK)
		draw.rectangle((x - 3, y - 3, x + 3, y + 3), fill=WHITE)


PLAZA = (960, 584)
ALMACENES = (388, 300)
ARRABAL = (1278, 1140)
HOME_BLOCKS = [(a, b) for a in range(5, 9) for b in range(-9, -5) if (a, b) not in {(5, -9), (8, -6)}]


def scene(map_shot: Image.Image, state: ListState) -> Image.Image:
	"""The map with the People window and the Problems window it opened, marks as the list says."""
	image = map_shot.copy()
	if state.selected is None:
		tint_blocks(image, HOME_BLOCKS, 0.24)
		draw_arc(image, PLAZA, ARRABAL, VIOLET, 12)
		draw_arc(image, ARRABAL, PLAZA, GREEN, 9)
	draw_arc(image, PLAZA, ALMACENES, AMBER, 12)
	canvas = Canvas(image)
	people = draw_people(canvas, 1190, 345, lit="Work and school")
	draw_problems(canvas, people.right - WINDOW_WIDTH, 45, state)
	return image


def label(canvas: Canvas, x: int, y: int, text: str) -> None:
	canvas.text(Box(x, y, 900, 18), text, WHITE)


def cases(map_shot: Image.Image) -> Image.Image:
	margin, gap = 20, 24
	height = window_height()
	image = Image.new("RGB", (2 * WINDOW_WIDTH + 2 * margin + gap, 3 * (height + 44) + 400), (58, 62, 58))
	canvas = Canvas(image)
	left, right = margin, margin + WINDOW_WIDTH + gap
	whole_list = ListState(ALL_TOWN_PROBLEMS, total=214, missed=9_318)
	y = margin
	label(canvas, left, y, "All towns, from the toolbar's towns menu")
	draw_problems(canvas, left, y + 20, whole_list)
	label(canvas, right, y, "One town, from its town window (the Town column goes, Where gets its room)")
	draw_problems(canvas, right, y + 20, ListState(TOWN_PROBLEMS, town=HOME_TOWN))
	y += height + 44
	label(canvas, left, y, "A row picked: the map shows that problem alone")
	draw_problems(canvas, left, y + 20, replace(whole_list, selected=1))
	label(canvas, right, y, "Filtered to school and to one problem")
	school = [problem for problem in ALL_TOWN_PROBLEMS if problem.kind == "School"]
	draw_problems(canvas, right, y + 20, ListState(school, kind="School", problem="No stop"))
	y += height + 44
	label(canvas, left, y, "Nothing missed in a town")
	draw_problems(canvas, left, y + 20, ListState([], town="Benagarza", empty_text="Nobody here missed a trip lately"))
	label(canvas, right, y, "Nothing passes the filters")
	nothing = ListState([], town=HOME_TOWN, kind="Clinic or hospital", only_mine=True, empty_text="No problems with these filters")
	draw_problems(canvas, right, y + 20, nothing)
	y += height + 44
	label(canvas, left, y, "The filter lists open")
	draw_open_menus(canvas, left, y + 20)
	label(canvas, right - 130, y, "Town window without the two cause lines, with a Problems button")
	draw_town(canvas, right - 130, y + 20, map_shot)
	label(canvas, right + 450, y, "The toolbar's towns menu")
	draw_towns_menu(canvas, right + 450, y + 20, map_shot)
	return image


def main() -> None:
	map_shot = Image.open(sys.argv[1]).convert("RGB")
	out_dir = Path(sys.argv[2])
	work = [problem for problem in TOWN_PROBLEMS if problem.kind in ("Work", "School")]
	all_marks = ListState(work, town=HOME_TOWN, kind="Work and school")
	scene(map_shot, all_marks).save(out_dir / "problems-1-map.png")
	scene(map_shot, replace(all_marks, selected=2)).save(out_dir / "problems-2-map-row-picked.png")
	cases(map_shot).save(out_dir / "problems-3-cases.png")


if __name__ == "__main__":
	main()
