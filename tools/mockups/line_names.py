"""Mockup sheets for line names on a map with many lines (docs/ui/many-lines.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_names.py <bus town shot> <train station shot> <tram town shot> <out dir>
The shots are 1920x1200 grabs of the game at zoomto 2 with no window open.
"""
import sys
from collections.abc import Iterator
from dataclasses import dataclass
from enum import Enum
from pathlib import Path

from PIL import Image, ImageChops

from game_window import BLACK, CAPTION_HEIGHT, FONT, ORANGE, SCROLLBAR_WIDTH, WHITE, Align, Box, Canvas, Colour, Theme, text_width
from line_names_codes import rail_letters, town_codes

GREY = Theme((131, 133, 131), (148, 149, 148), (168, 168, 168), (98, 101, 98), (104, 148, 28))
WELL: Colour = (115, 117, 115)
SHEET: Colour = (43, 47, 54)
SHEET_TEXT: Colour = (220, 222, 226)
BOARD: Colour = (16, 16, 16)
BOARD_TEXT: Colour = (252, 176, 48)

BADGE_HEIGHT = 17
WIDTH = 1000
MARGIN = 16
ROW = 21


class Hue(Enum):
	"""The game's 16 company colours in their normal shade, in the order lines take them."""
	DARK_BLUE = (40, 92, 164)
	PALE_GREEN = (96, 136, 108)
	PINK = (204, 104, 124)
	YELLOW = (232, 184, 16)
	RED = (224, 0, 0)
	LIGHT_BLUE = (80, 140, 160)
	GREEN = (104, 148, 28)
	DARK_GREEN = (104, 124, 76)
	BLUE = (56, 144, 232)
	CREAM = (204, 128, 96)
	MAUVE = (100, 100, 136)
	PURPLE = (120, 88, 224)
	ORANGE = (252, 176, 48)
	BROWN = (152, 132, 92)
	GREY = (131, 133, 131)
	WHITE = (200, 200, 200)


HUES = list(Hue)


@dataclass(frozen=True)
class Badge:
	"""A line's mark. A train or tram stop adds its number on a white plate, and another company's mark has round ends."""
	text: str
	hue: Hue
	ours: bool = True
	stop: int | None = None


def reads_white(colour: Colour) -> bool:
	red, green, blue = colour
	return red * red * 299 + green * green * 587 + blue * blue * 114 < 128 * 128 * 1000


def badge_width(text: str) -> int:
	return text_width(text) + 16


PLATE_WIDTH = text_width("88") + 9


class NameCanvas(Canvas):
	def badge(self, x: int, y: int, badge: Badge, width: int | None = None) -> int:
		"""Draw the badge with its top left at x, y and return the x where it ends."""
		box = Box(x, y, width or badge_width(badge.text), BADGE_HEIGHT)
		whole = box if badge.stop is None else Box(x, y, box.width + PLATE_WIDTH, BADGE_HEIGHT)
		radius = 0 if badge.ours else BADGE_HEIGHT // 2
		self.draw.rounded_rectangle((whole.x, whole.y, whole.right - 1, whole.bottom - 1), radius, fill=BLACK)
		self.draw.rounded_rectangle((whole.x + 1, whole.y + 1, whole.right - 2, whole.bottom - 2), max(radius - 1, 0), fill=badge.hue.value)
		self.text(box, badge.text, WHITE if reads_white(badge.hue.value) else BLACK, Align.CENTRE)
		if badge.stop is not None:
			self.draw.rectangle((box.right - 1, whole.y + 1, whole.right - 2, whole.bottom - 2), fill=WHITE)
			self.text(Box(box.right - 1, y, PLATE_WIDTH, BADGE_HEIGHT), f"{badge.stop:02}", BLACK, Align.CENTRE)
		return whole.right

	def badges(self, x: int, y: int, badges: list[Badge], room: int = 4) -> int:
		"""Badges side by side, the ones past the room counted."""
		for badge in badges[:room]:
			x = self.badge(x, y, badge) + 1
		if len(badges) > room:
			more = f"+{len(badges) - room}"
			self.draw.rectangle((x, y, x + text_width(more) + 9, y + BADGE_HEIGHT - 1), fill=BLACK)
			x = self.text(Box(x + 5, y, 60, BADGE_HEIGHT), more, WHITE) + 5
		return x

	def note(self, x: int, y: int, text: str, width: int = WIDTH - 2 * MARGIN) -> int:
		"""A caption on the sheet itself, wrapped, and the y under it."""
		line = ""
		for word in text.split():
			longer = f"{line} {word}".strip()
			if text_width(longer) > width:
				self.sheet_line(x, y, line)
				y += 19
				longer = word
			line = longer
		self.sheet_line(x, y, line)
		return y + 24

	def sheet_line(self, x: int, y: int, text: str) -> None:
		self.draw.text((x, y + 14), text, font=FONT, fill=SHEET_TEXT, anchor="ls")


def signs(shot: Image.Image) -> Iterator[Box]:
	"""Every station sign in a map shot, found by the light line on its top edge, which a capital's accent can break."""
	pixels = shot.load()
	for y in range(30, shot.height - 60):
		x = 0
		while x < shot.width:
			start, light = x, pixels[x, y]
			while x < shot.width - ACCENT_WIDTH and light in {pixels[x + gap, y] for gap in range(ACCENT_WIDTH)}:
				x += 1
			if light in SIGN_LIGHTS and x - start >= 40 and pixels[start + 3, y + 1] != light:
				yield Box(start, y, x - start, BADGE_HEIGHT)
			x = max(x, start + 1)


ACCENT_WIDTH = 5
SIGN_LIGHTS: set[Colour] = {(124, 200, 76), (252, 216, 152), (252, 196, 100), (252, 188, 72)}


def map_panel(shot: Image.Image, crop: Box, tags: dict[tuple[int, int], list[Badge]], room: int = 4) -> Image.Image:
	"""The part of a shot with badges behind the signs nearest to the given points."""
	picture = shot.copy()
	canvas = NameCanvas(picture, GREY)
	found = list(signs(shot))
	for (x, y), badges in tags.items():
		sign = min(found, key=lambda box: abs(box.x + box.width // 2 - x) + abs(box.y - y))
		canvas.badges(sign.right + 2, sign.y, badges, room)
	return picture.crop((crop.x, crop.y, crop.right, crop.bottom))


def sheet(height: int) -> tuple[Image.Image, NameCanvas]:
	image = Image.new("RGB", (WIDTH, height), SHEET)
	return image, NameCanvas(image, GREY)


def trimmed(image: Image.Image) -> Image.Image:
	"""The sheet without the empty ground under its last drawing."""
	ground = Image.new("RGB", image.size, SHEET)
	drawn = ImageChops.difference(image, ground).getbbox()
	return image.crop((0, 0, image.width, drawn[3] + MARGIN)) if drawn else image


@dataclass(frozen=True)
class Row:
	badge: Badge
	route: str
	vehicles: str
	needs: int | None = None
	short: bool = False


@dataclass(frozen=True)
class Town:
	name: str
	lines: str
	vehicles: str
	missing: int = 0
	rows: tuple[Row, ...] = ()


def route_badge(code: str, number: int, hue: Hue | None = None, ours: bool = True) -> Badge:
	return Badge(f"{code} {number}", hue or HUES[(number - 1) % len(HUES)], ours=ours)


TOWNS = (
	Town("Casapelícano", "2 lines", "5 vehicles"),
	Town("San Juan del Goy", "6 lines", "19 vehicles", 3, (
		Row(route_badge("SJ", 1), "Calle Mayor loop", "2 buses", 2),
		Row(route_badge("SJ", 2), "to Túnido-Mota", "2 buses", 2),
		Row(route_badge("SJ", 3), "to Torregrillo", "4 buses", 6, True),
		Row(route_badge("SJ", 4), "Night bus", "1 bus", 1),
		Row(route_badge("SJ", 5), "Food to Mercado", "3 trucks", 4, True),
		Row(Badge("N", HUES[5]), "Calle Nueva Line", "7 trams", 7),
	)),
	Town("Soto del Mochuelo", "1 line", "2 vehicles"),
	Town("Torregrillo", "3 lines", "8 vehicles", 0, (
		Row(route_badge("TG", 1), "La Ribera loop", "3 buses", 3),
		Row(route_badge("TG", 2), "Hospital to Las Huertas", "3 buses", 3),
		Row(route_badge("TG", 3, HUES[3]), "to Vega del Copépodo", "2 buses", 2),
	)),
	Town("Túnido-Mota", "11 lines", "46 vehicles", 2),
	Town("Villahormiga", "4 lines", "9 vehicles"),
)

TRAINS = (
	Row(Badge("C", HUES[8]), "Casapelícano Line", "2 trains", 3, True),
	Row(Badge("E", HUES[12]), "Coast Express", "3 trains", 3),
	Row(Badge("M", HUES[2]), "Túnido-Mota Line", "4 trains", 4),
	Row(Badge("S", HUES[11]), "San Juan del Goy Loop", "6 trains", 6),
	Row(Badge("T", HUES[4]), "Torregrillo Line", "5 trains", 5),
)


def list_frame(canvas: NameCanvas, window: Box, title: str, sort: str) -> Box:
	"""A Lines list's title, its filter row and scrollbar, and the box left for rows."""
	canvas.caption(window, title, resizable=True)
	bar = Box(window.x, window.y + CAPTION_HEIGHT, window.width, 22)
	canvas.panel(bar)
	canvas.text(Box(bar.x + 6, bar.y, 60, bar.height), "Find")
	canvas.panel(Box(bar.x + 46, bar.y + 1, 250, bar.height - 2), pressed=True)
	canvas.dropdown(Box(bar.x + 310, bar.y, 170, bar.height), sort)
	canvas.button(Box(bar.right - 190, bar.y, 190, bar.height), "Short of vehicles")
	body = Box(window.x, bar.bottom, window.width - SCROLLBAR_WIDTH, window.bottom - bar.bottom)
	canvas.panel(body)
	return body


def count_columns(canvas: NameCanvas, line: Box, vehicles: str, needs: str, short: bool) -> None:
	canvas.text(Box(line.right - 216, line.y, 110, line.height), vehicles, align=Align.END)
	canvas.text(Box(line.right - 96, line.y, 90, line.height), needs, ORANGE if short else BLACK, Align.END)


def draw_row(canvas: NameCanvas, line: Box, row: Row, badge_space: int, centred: int | None) -> None:
	canvas.badge(line.x, line.y + (line.height - BADGE_HEIGHT) // 2, row.badge, centred)
	canvas.text(Box(line.x + badge_space, line.y, 330, line.height), row.route)
	count_columns(canvas, line, row.vehicles, f"needs {row.needs}", row.short)


def fold_mark(canvas: NameCanvas, x: int, line: Box, is_open: bool) -> None:
	y = line.y + line.height // 2
	canvas.panel(Box(x, y - 6, 13, 13))
	canvas.draw.line((x + 3, y, x + 9, y), fill=BLACK)
	if not is_open:
		canvas.draw.line((x + 6, y - 3, x + 6, y + 3), fill=BLACK)


def draw_town_list(canvas: NameCanvas, window: Box, title: str) -> None:
	body = list_frame(canvas, window, title, "By town")
	canvas.scrollbar(Box(body.right, body.y, SCROLLBAR_WIDTH, body.height), 0.2, 0.3)
	y = body.y + 2
	for town in TOWNS:
		line = Box(body.x + 2, y, body.width - 4, ROW)
		canvas.draw.rectangle((line.x, line.y, line.right - 1, line.bottom - 2), fill=WELL)
		fold_mark(canvas, line.x + 5, line, bool(town.rows))
		canvas.text(Box(line.x + 26, line.y, 260, line.height), town.name, WHITE)
		canvas.text(Box(line.right - 326, line.y, 100, line.height), town.lines, align=Align.END)
		count_columns(canvas, line, town.vehicles, f"{town.missing} short" if town.missing else "", True)
		y += ROW
		for row in town.rows:
			draw_row(canvas, Box(body.x + 28, y, body.width - 30, ROW), row, 92, 78)
			y += ROW


def draw_train_list(canvas: NameCanvas, window: Box, title: str) -> None:
	body = list_frame(canvas, window, title, "By letter")
	canvas.scrollbar(Box(body.right, body.y, SCROLLBAR_WIDTH, body.height), 0, 1)
	for index, row in enumerate(TRAINS):
		draw_row(canvas, Box(body.x + 8, body.y + 3 + index * ROW, body.width - 10, ROW), row, 46, 34)


@dataclass(frozen=True)
class Departure:
	badge: Badge
	time: str
	place: str
	vehicle: str
	status: str = "On time"


DEPARTURES = (
	Departure(route_badge("SJ", 1), "09:40", "Calle Mayor loop", "SJ 1 #2"),
	Departure(route_badge("SJ", 1, HUES[7], ours=False), "09:42", "Prados loop", "SJ 1 #1"),
	Departure(Badge("T", HUES[4]), "09:45", "Torregrillo", "Torregrillo Line #3"),
	Departure(route_badge("SJ", 2), "09:50", "Túnido-Mota-Hospital", "SJ 2 #1", "4 min late"),
	Departure(Badge("C", HUES[13], ours=False), "09:58", "Torrecarbón", "Torrecarbón Line #1"),
	Departure(route_badge("CPE", 12, HUES[11]), "10:05", "Casapelícano", "CPE 12 #4"),
)


def draw_board(canvas: NameCanvas, window: Box) -> None:
	canvas.caption(window, "San Juan del Goy-Plaza Mayor Live Travel Information", resizable=True)
	body = Box(window.x, window.y + CAPTION_HEIGHT, window.width, window.height - CAPTION_HEIGHT)
	canvas.panel(body, fill=BOARD)
	for index, leaving in enumerate(DEPARTURES):
		line = Box(body.x + 8, body.y + 5 + index * ROW, body.width - 16, ROW)
		canvas.text(Box(line.x, line.y, 60, ROW), leaving.time, BOARD_TEXT)
		canvas.badge(line.x + 62, line.y + 2, leaving.badge, badge_width("CPE 12"))
		canvas.text(Box(line.x + 152, line.y, 220, ROW), leaving.place, BOARD_TEXT)
		canvas.text(Box(line.x + 388, line.y, 210, ROW), leaving.vehicle, WHITE)
		canvas.text(Box(line.right - 110, line.y, 110, ROW), leaving.status, (224, 80, 64) if "late" in leaving.status else (124, 200, 76), Align.END)


TRAIN_STOPS = ("San Juan del Goy", "Campos de San Juan del Goy", "Soto del Mochuelo", "Vega del Copépodo", "Casapelícano", "Torregrillo")
BUS_STOPS = ("Plaza Mayor", "Mercado", "Torregemas del Campo", "Túnido-Mota-Parque", "Túnido-Mota-Hospital")


def draw_line_window(canvas: NameCanvas, window: Box, title: str, badge: Badge, count: str, needs: str, stops: tuple[str, ...], numbered: bool) -> None:
	"""The top of a line's window with its route strip. Rail lines number their stops."""
	canvas.caption(window, title, resizable=True)
	head = Box(window.x, window.y + CAPTION_HEIGHT, window.width, 24)
	canvas.panel(head)
	x = canvas.badge(head.x + 5, head.y + 3, badge) + 8
	canvas.button(Box(x, head.y + 1, 84, 22), count)
	canvas.text(Box(x + 94, head.y, 80, 24), needs)
	canvas.button(Box(head.right - 90, head.y + 1, 88, 22), "Rename")
	body = Box(window.x, head.bottom, window.width, window.bottom - head.bottom)
	canvas.panel(body, fill=WELL)
	rule = body.x + (18 if numbered else 24)
	centres = [body.y + 14 + index * 22 for index in range(len(stops))]
	canvas.draw.rectangle((rule - 3, centres[0], rule + 3, centres[-1]), fill=BLACK)
	canvas.draw.rectangle((rule - 2, centres[0], rule + 2, centres[-1]), fill=badge.hue.value)
	for index, (stop, centre) in enumerate(zip(stops, centres, strict=True)):
		if numbered:
			canvas.badge(body.x + 6, centre - 8, Badge(badge.text, badge.hue, stop=index + 1), 24)
		else:
			canvas.draw.ellipse((rule - 5, centre - 5, rule + 5, centre + 5), fill=BLACK)
			canvas.draw.ellipse((rule - 4, centre - 4, rule + 4, centre + 4), fill=WHITE)
		canvas.text(Box(body.x + (70 if numbered else 44), centre - 10, body.width - 76, 20), stop)


def draw_rename(canvas: NameCanvas, window: Box) -> None:
	canvas.caption(window, "Rename line", resizable=False)
	body = Box(window.x, window.y + CAPTION_HEIGHT, window.width, window.height - CAPTION_HEIGHT)
	canvas.panel(body)
	for index, (label, text, width) in enumerate((("Letters", "T", 60), ("Name", "Torregrillo Line", 230))):
		y = body.y + 6 + index * 26
		canvas.text(Box(body.x + 8, y, 70, 22), label)
		field = Box(body.x + 78, y, width, 22)
		canvas.panel(field, pressed=True)
		canvas.text(field.inset(6), text, ORANGE)
	half = body.width // 2
	canvas.button(Box(body.x, body.bottom - 22, half, 22), "Default")
	canvas.button(Box(body.x + half, body.bottom - 22, body.width - half, 22), "OK")


def title_bar(canvas: NameCanvas, x: int, y: int, width: int, title: str) -> None:
	canvas.caption(Box(x, y, width, CAPTION_HEIGHT), title, resizable=True)


def draw_bus_orders(canvas: NameCanvas, window: Box) -> None:
	canvas.caption(window, "SJ 2 #1 (Orders)", resizable=True)
	bar = Box(window.x, window.y + CAPTION_HEIGHT, window.width, 24)
	canvas.panel(bar)
	x = canvas.badge(bar.x + 5, bar.y + 3, route_badge("SJ", 2)) + 10
	canvas.text(Box(x, bar.y, 200, 24), "Stops set by the line")
	canvas.button(Box(bar.right - 204, bar.y + 1, 100, 22), "Edit stops")
	canvas.button(Box(bar.right - 102, bar.y + 1, 100, 22), "Leave line")


def draw_map_sheet(bus: Image.Image, rail: Image.Image, tram: Image.Image) -> Image.Image:
	image, canvas = sheet(1178)
	y = canvas.note(MARGIN, 12, "Buses, trucks, ships and planes: the town's letters and a number. Your Line 1 becomes SJ 1 and your Line 2 becomes SJ 2.")
	loop, across = route_badge("SJ", 1), route_badge("SJ", 2)
	panel = map_panel(bus, Box(676, 330, 968, 300), {(1023, 456): [loop, across], (1277, 423): [loop], (866, 344): [loop], (1410, 263): [loop], (1470, 488): [loop]})
	image.paste(panel, (MARGIN, y))
	y = canvas.note(MARGIN, y + 310, "Trains: a name, a letter and a colour. Each stop has its number along the line, so T 04 is the Torregrillo Line's fourth stop.")
	trains = [Badge("T", HUES[4], stop=4), Badge("M", HUES[2], stop=11)]
	buses = [route_badge("PG", number) for number in (1, 2, 3, 4, 6, 9, 12)]
	panel = map_panel(rail, Box(676, 590, 968, 300), {(1086, 784): trains, (1120, 740): buses})
	image.paste(panel, (MARGIN, y))
	y = canvas.note(MARGIN, y + 310, "Trams: the same as trains, so the stop numbers show a tram's way through town. Round badges belong to another company.")
	factory, hill = (Badge("N", HUES[3], stop=number) for number in (5, 6))
	tags = {(1472, 918): [factory, route_badge("PM", 1)], (896, 830): [hill, route_badge("PM", 3, HUES[9], ours=False)]}
	panel = map_panel(tram, Box(700, 720, 968, 300), tags)
	image.paste(panel, (MARGIN, y))
	return trimmed(image)


def draw_list_sheet() -> Image.Image:
	image, canvas = sheet(720)
	y = canvas.note(MARGIN, 12, "Road lines fold by the town they start in, so 200 lines stay a short list. The town row says how many vehicles its lines are short of.")
	rows = len(TOWNS) + sum(len(town.rows) for town in TOWNS)
	window = Box(MARGIN, y, 720, 44 + rows * ROW + 6)
	draw_town_list(canvas, window, "Transportes San Juan del Goy: road lines")
	y = canvas.note(MARGIN, window.bottom + 18, "Train lines stay one list by letter. A line you named yourself keeps your name.")
	draw_train_list(canvas, Box(MARGIN, y, 720, 44 + len(TRAINS) * ROW + 6), "Transportes San Juan del Goy: train lines")
	return trimmed(image)


def draw_window_sheet() -> Image.Image:
	image, canvas = sheet(660)
	y = canvas.note(MARGIN, 12, "A stop's departures. Your SJ 1 is square and another company's SJ 1 is round.")
	board = Box(MARGIN, y, 760, CAPTION_HEIGHT + len(DEPARTURES) * ROW + 12)
	draw_board(canvas, board)
	y = canvas.note(MARGIN, board.bottom + 16, "The top of a train line's window and of a bus line's. Only trains and trams number their stops.")
	train = Box(MARGIN, y, 474, CAPTION_HEIGHT + 24 + len(TRAIN_STOPS) * 22 + 8)
	draw_line_window(canvas, train, "Torregrillo Line", Badge("T", HUES[4]), "5 trains", "needs 5", TRAIN_STOPS, True)
	bus = Box(MARGIN + 494, y, 474, CAPTION_HEIGHT + 24 + len(BUS_STOPS) * 22 + 8)
	draw_line_window(canvas, bus, "SJ 2 to Túnido-Mota", route_badge("SJ", 2), "2 buses", "needs 2", BUS_STOPS, False)
	y = canvas.note(MARGIN, train.bottom + 16, "Vehicles take the line's name and their number on it. You can change the letters and the name.")
	title_bar(canvas, MARGIN, y, 474, "Torregrillo Line #3")
	draw_bus_orders(canvas, Box(MARGIN, y + 36, 474, 46))
	draw_rename(canvas, Box(MARGIN + 494, y, 330, CAPTION_HEIGHT + 82))
	return trimmed(image)


def draw_code_sheet() -> Image.Image:
	names = [line.strip() for line in (Path(__file__).parent / "line_names_towns.txt").read_text().splitlines()]
	codes = sorted(town_codes(names).items())
	image, canvas = sheet(1010)
	y = canvas.note(MARGIN, 12, "All 74 towns of your map. A code is the first letters of the name, with a third letter when the two are taken. The first town to get a line gets the short one.")
	per_column = -(-len(codes) // 3)
	for index, (code, name) in enumerate(codes):
		x = MARGIN + (index // per_column) * 326
		row = y + (index % per_column) * 20
		canvas.badge(x, row, Badge(code, HUES[0]), 44)
		canvas.draw.text((x + 54, row + 14), name, font=FONT, fill=SHEET_TEXT, anchor="ls")
	y = canvas.note(MARGIN, y + per_column * 20 + 16, "Train letters come from the name too, the next letter of it when one is taken, then two letters.")
	x = MARGIN
	for index, (letters, name) in enumerate(rail_letters(("Torregrillo", "Túnido-Mota", "Torrecarbón", "Torre de los Búhos", "Mochuelos", "Corvera", "Mota de los Mochuelos", "Torregemas")).items()):
		x = MARGIN + (index % 4) * 244
		row = y + index // 4 * 22
		canvas.badge(x, row, Badge(letters, HUES[(index * 3 + 4) % 16]), 40)
		canvas.draw.text((x + 48, row + 14), name, font=FONT, fill=SHEET_TEXT, anchor="ls")
	y = canvas.note(MARGIN, y + 60, "The game has 16 colours. Each town starts over with them, so a colour repeats only where the lines don't meet. With over 16 in one town they start again.")
	for index, (code, count) in enumerate((("SJ", 12), ("VH", 12))):
		x = MARGIN
		for number in range(1, count + 1):
			x = canvas.badge(x, y + index * 22, route_badge(code, number)) + 6
	x = canvas.badge(MARGIN, y + 44, route_badge("SJ", 13)) + 6
	for number in range(14, 24):
		x = canvas.badge(x, y + 44, route_badge("SJ", number)) + 6
	return trimmed(image)


def main() -> None:
	bus, rail, tram = (Image.open(path).convert("RGB") for path in sys.argv[1:4])
	out = Path(sys.argv[4])
	pictures = {"1-map": draw_map_sheet(bus, rail, tram), "2-lists": draw_list_sheet(), "3-windows": draw_window_sheet(), "4-codes": draw_code_sheet()}
	for name, picture in pictures.items():
		picture.save(out / f"line-names-{name}.png")


if __name__ == "__main__":
	main()
