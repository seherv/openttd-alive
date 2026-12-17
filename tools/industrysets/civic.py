"""Civic building and office mockups for Gemini, the store kinds a town founds as it grows (DESIGN.md Civic buildings).

Thirteen scenes: the village looks in two pairs, the four small town looks, two more small offices, and each larger look
alone. A kind keeps its cue as it grows, so its looks read as one kind: town halls a clock, a balcony and the flag, post
offices yellow and a post horn, libraries a book sign, police a dark gray shield. Signs show pictures, never text.
"""
from collections.abc import Callable

from mockup_kit import Layer, Mockup, Pen, mix, spread
from stores import (
	BRICK, GLASS, GREEN, PLASTER, PROMPT, RED, ROOF, STEEL, STONE, TILE_ROOF, WHITE, WINDOW, WOOD, YELLOW, band_left, band_right, board,
	on_left, on_right, windows_left, windows_right,
)

OCHRE = (222, 184, 120)
DARK = (78, 80, 84)
SLATE = (86, 90, 98)
BRASS = (196, 156, 60)
CYPRESS = (44, 92, 52)
BLUE_GLASS = (88, 108, 130)
TERRACOTTA = (190, 110, 72)
SAND = (214, 198, 170)

OCTAGON: list[tuple[float, float]] = [(-1, 2.5), (1, 2.5), (2.5, 1), (2.5, -1), (1, -2.5), (-1, -2.5), (-2.5, -1), (-2.5, 1)]
BOOK: list[tuple[float, float]] = [(-2.6, 1.6), (0, 1.0), (2.6, 1.6), (2.6, -1.6), (0, -2.2), (-2.6, -1.6)]
SPINE: list[tuple[float, float]] = [(-0.2, 1.0), (0.2, 1.0), (0.2, -2.2), (-0.2, -2.2)]
SHIELD: list[tuple[float, float]] = [(-2.1, 2.5), (2.1, 2.5), (2.1, 0.2), (0, -2.7), (-2.1, 0.2)]
HORN_FLARE: list[tuple[float, float]] = [(1.2, 0.5), (2.8, 1.8), (2.8, -1.8), (1.2, -0.5)]


def scaled(shape: list[tuple[float, float]], factor: float) -> list[tuple[float, float]]:
	return [(dx * factor, dz * factor) for dx, dz in shape]


def clock_left(pen: Pen, cx: float, y: float, cz: float, size: float = 1.0) -> None:
	"""A white clock face with dark hands on a wall facing left."""
	on_left(pen, cx, y, cz, scaled(OCTAGON, size * 0.5), WHITE)
	on_left(pen, cx, y, cz, [(-0.12, 0), (0.12, 0), (0.12, size), (-0.12, size)], WINDOW)
	on_left(pen, cx, y, cz, [(0, -0.12), (size * 0.8, -0.12), (size * 0.8, 0.12), (0, 0.12)], WINDOW)


def clock_right(pen: Pen, x: float, cy: float, cz: float, size: float = 1.0) -> None:
	on_right(pen, x, cy, cz, scaled(OCTAGON, size * 0.5), WHITE)
	on_right(pen, x, cy, cz, [(-0.12, 0), (0.12, 0), (0.12, size), (-0.12, size)], WINDOW)
	on_right(pen, x, cy, cz, [(0, -0.12), (size * 0.8, -0.12), (size * 0.8, 0.12), (0, 0.12)], WINDOW)


def flag(pen: Pen, x: float, y: float, z0: float, height: float) -> None:
	"""A thin pole with the red and yellow flag flying from its top, facing left."""
	top = z0 + height
	pen.box(x - 0.2, x + 0.2, y - 0.2, y + 0.2, z0, top, STEEL, STEEL, mix(STEEL, 0.75))
	for z_low, z_high, colour in ((top - 3, top - 2.25, RED), (top - 2.25, top - 0.75, YELLOW), (top - 0.75, top, RED)):
		pen.polygon([(x + 0.2, y, z_low), (x + 3, y, z_low), (x + 3, y, z_high), (x + 0.2, y, z_high)], colour)


def post_horn_left(pen: Pen, cx: float, y: float, cz: float, size: float = 1.0) -> None:
	"""The dark post horn picture on a yellow sign facing left."""
	on_left(pen, cx - 0.6 * size, y, cz, scaled(OCTAGON, 0.6 * size), WINDOW)
	on_left(pen, cx - 0.6 * size, y, cz, scaled(OCTAGON, 0.35 * size), YELLOW)
	on_left(pen, cx - 0.6 * size, y, cz, scaled(HORN_FLARE, size), WINDOW)


def post_horn_right(pen: Pen, x: float, cy: float, cz: float, size: float = 1.0) -> None:
	on_right(pen, x, cy - 0.6 * size, cz, scaled(OCTAGON, 0.6 * size), WINDOW)
	on_right(pen, x, cy - 0.6 * size, cz, scaled(OCTAGON, 0.35 * size), YELLOW)
	on_right(pen, x, cy - 0.6 * size, cz, scaled(HORN_FLARE, size), WINDOW)


def book_left(pen: Pen, cx: float, y: float, cz: float, size: float = 1.0) -> None:
	"""An open red book, the library sign, on a white board facing left."""
	on_left(pen, cx, y, cz, scaled(BOOK, size * 0.8), RED)
	on_left(pen, cx, y, cz, scaled(SPINE, size * 0.8), WHITE)


def post_box(pen: Pen, x: float, y: float) -> None:
	pen.box(x, x + 1.2, y, y + 1.0, 0, 3.2, YELLOW, YELLOW, mix(YELLOW, 0.78))


def tree(pen: Pen, x: float, y: float, height: float = 5, colour: tuple[int, int, int] = GREEN) -> None:
	pen.cylinder(x, y, 1.4, 0, height, colour, mix(colour, 1.15))


def pyramid(pen: Pen, x0: float, x1: float, y0: float, y1: float, z: float, rise: float, lit: tuple[int, int, int]) -> None:
	"""A pointed roof over a square tower, its two seen faces drawn whole by the tile under their centre."""
	apex = ((x0 + x1) / 2, (y0 + y1) / 2, z + rise)
	pen.polygon([(x0, y1, z), (x1, y1, z), apex], lit)
	pen.polygon([(x1, y0, z), (x1, y1, z), apex], mix(lit, 0.75))


def arcade_right(pen: Pen, x: float, y0: float, y1: float, height: float) -> None:
	"""Round arches of a ground floor arcade along a wall facing right."""
	y = y0 + 0.8
	while y + 2 <= y1 - 0.8:
		pen.polygon([(x, y, 0), (x, y + 2, 0), (x, y + 2, height), (x, y + 1, height + 0.9), (x, y, height)], WINDOW)
		y += 2.8


# A village scene holds two one tile looks on the side tiles. A look behind or in front of another shares screen
# columns with it, and the cut gives one the other's pixels. Gemini blows a lone look up to fill the picture, so
# flat fillers take the other tiles and the cut drops them. Nothing on a filler stands up to reach a look's pixels.

SIDES = [(1, 2), (2, 1)]
TWO_BY_ONE = [(2, 1), (2, 2)]


def square(pen: Pen, ox: float, oy: float, length: int) -> None:
	"""A flat lawn with a paved path and a low fountain, length tiles long along y."""
	far = 16 * length - 2
	pen.floor(ox + 2, ox + 14, oy + 2, oy + far, 0.1, mix(GREEN, 0.85))
	pen.floor(ox + 6.5, ox + 9.5, oy + 2, oy + far, 0.2, mix(STONE, 0.85))
	pen.cylinder(ox + 8, oy + 8 * length, 2.2, 0, 0.8, STONE, mix(STONE, 0.7))


def on_sides(left: Callable[[Pen, float, float], None], right: Callable[[Pen, float, float], None]) -> dict[tuple[int, int], Layer]:
	"""Two one tile looks on the side tiles, with squares behind and in front."""
	return (spread(lambda pen: square(pen, 16, 16, 1), [(1, 1)]) | spread(lambda pen: square(pen, 32, 32, 1), [(2, 2)])
		| spread(lambda pen: left(pen, 16, 32), [(1, 2)]) | spread(lambda pen: right(pen, 32, 16), [(2, 1)]))


def beside_square(building: Callable[[Pen], None]) -> dict[tuple[int, int], Layer]:
	"""A 2x1 look in the right column, whose long front a neighbour there would hide, with a square behind it."""
	return spread(lambda pen: square(pen, 16, 16, 2), [(1, 1), (1, 2)]) | spread(building, TWO_BY_ONE)


SQUARES = "Behind it and in front of it, two small flat squares: a lawn with a light paved path and a low round stone fountain, with no trees and nothing tall."
SQUARE = "On the left, behind it, a small flat square: a lawn with a light paved path and a low round stone fountain, with no trees and nothing tall."


# The four village looks, one tile each.

def church(pen: Pen, ox: float, oy: float) -> None:
	pen.floor(ox + 3, ox + 13, oy + 13, oy + 15.5, 0.2, mix(STONE, 0.85))
	pen.box(ox + 4, ox + 12, oy + 2, oy + 13, 0, 9, ROOF, STONE, mix(STONE, 0.78))
	windows_right(pen, ox + 12, oy + 2, oy + 12, [3.5], WINDOW, 3.5)
	pen.gable_y(ox + 4, ox + 12, oy + 2, oy + 13, 9, 4, TILE_ROOF, mix(TILE_ROOF, 0.78), STONE)
	pen.polygon([(ox + 7, oy + 13, 0), (ox + 9, oy + 13, 0), (ox + 9, oy + 13, 5), (ox + 8, oy + 13, 6), (ox + 7, oy + 13, 5)], WOOD)
	on_left(pen, ox + 8, oy + 13, 9.5, scaled(OCTAGON, 0.4), WINDOW)
	pen.box(ox + 6.2, ox + 9.8, oy + 12.4, oy + 13.2, 11, 19, STONE, STONE, mix(STONE, 0.78))
	pen.polygon([(ox + 6.2, oy + 13.2, 19), (ox + 9.8, oy + 13.2, 19), (ox + 8, oy + 13.2, 21)], STONE)
	pen.polygon([(ox + 7.2, oy + 13.2, 14), (ox + 8.8, oy + 13.2, 14), (ox + 8.8, oy + 13.2, 17), (ox + 8, oy + 13.2, 17.8), (ox + 7.2, oy + 13.2, 17)], WINDOW)
	on_left(pen, ox + 8, oy + 13.2, 15.3, scaled(OCTAGON, 0.3), BRASS)
	pen.cylinder(ox + 14, oy + 4, 0.9, 0, 9, CYPRESS, mix(CYPRESS, 1.15))


def village_hall(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 3, oy + 12, 0, 12, ROOF, OCHRE, mix(OCHRE, 0.78))
	for x in (3.5, 11):
		for z in (1.5, 7.5):
			pen.polygon([(ox + x, oy + 12, z), (ox + x + 1.5, oy + 12, z), (ox + x + 1.5, oy + 12, z + 3.2), (ox + x, oy + 12, z + 3.2)], WINDOW)
	pen.polygon([(ox + 7, oy + 12, 0), (ox + 9, oy + 12, 0), (ox + 9, oy + 12, 4.5), (ox + 7, oy + 12, 4.5)], WOOD)
	pen.polygon([(ox + 7.2, oy + 12, 7), (ox + 8.8, oy + 12, 7), (ox + 8.8, oy + 12, 10.5), (ox + 7.2, oy + 12, 10.5)], WINDOW)
	windows_right(pen, ox + 14, oy + 3, oy + 12, [1.5, 7.5], WINDOW, 3.2)
	pen.box(ox + 5.5, ox + 10.5, oy + 12, oy + 13.5, 6.3, 6.9, STONE, STONE, mix(STONE, 0.78))
	pen.polygon([(ox + 5.5, oy + 13.5, 6.9), (ox + 10.5, oy + 13.5, 6.9), (ox + 10.5, oy + 13.5, 8.4), (ox + 5.5, oy + 13.5, 8.4)], WINDOW)
	pen.gable(ox + 2, ox + 14, oy + 3, oy + 12, 12, 4, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(OCHRE, 0.85))
	pen.box(ox + 6, ox + 10, oy + 11.4, oy + 12.2, 12, 17, OCHRE, OCHRE, mix(OCHRE, 0.78))
	pen.polygon([(ox + 6, oy + 12.2, 17), (ox + 10, oy + 12.2, 17), (ox + 8, oy + 12.2, 18.5)], OCHRE)
	clock_left(pen, ox + 8, oy + 12.2, 14.6, 1.1)
	flag(pen, ox + 10.6, oy + 13.3, 6.9, 9)


def village_post(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 3, ox + 13, oy + 3, oy + 11, 0, 8, ROOF, WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 3, ox + 13, oy + 11, 6.3, 7.5, YELLOW)
	band_right(pen, ox + 13, oy + 3, oy + 11, 6.3, 7.5, mix(YELLOW, 0.8))
	pen.polygon([(ox + 4.5, oy + 11, 0), (ox + 6.5, oy + 11, 0), (ox + 6.5, oy + 11, 5), (ox + 4.5, oy + 11, 5)], YELLOW)
	pen.polygon([(ox + 8, oy + 11, 1.5), (ox + 11.5, oy + 11, 1.5), (ox + 11.5, oy + 11, 4.8), (ox + 8, oy + 11, 4.8)], GLASS)
	windows_right(pen, ox + 13, oy + 3, oy + 11, [1.5], WINDOW, 3.3)
	pen.gable(ox + 3, ox + 13, oy + 3, oy + 11, 8, 3.5, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(WHITE, 0.85))
	board(pen, ox + 5.5, ox + 10.5, oy + 7.5, 10.5, 15, YELLOW)
	post_horn_left(pen, ox + 8, oy + 7.5, 12.7, 1.1)
	post_box(pen, ox + 11.5, oy + 12.5)


def village_library(pen: Pen, ox: float, oy: float) -> None:
	pen.floor(ox + 2, ox + 14, oy + 11, oy + 14.5, 0.2, mix(STONE, 0.85))
	pen.box(ox + 2, ox + 14, oy + 3, oy + 11, 0, 7, ROOF, PLASTER, mix(PLASTER, 0.78))
	for x0, x1 in ((3, 6.5), (9.5, 13)):
		pen.polygon([(ox + x0, oy + 11, 1.5), (ox + x1, oy + 11, 1.5), (ox + x1, oy + 11, 5.2), (ox + x0, oy + 11, 5.2)], GLASS)
	pen.polygon([(ox + 7.3, oy + 11, 0), (ox + 8.8, oy + 11, 0), (ox + 8.8, oy + 11, 5), (ox + 7.3, oy + 11, 5)], WOOD)
	windows_right(pen, ox + 14, oy + 3, oy + 11, [1.5], GLASS, 3.5)
	pen.gable(ox + 2, ox + 14, oy + 3, oy + 11, 7, 3, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(PLASTER, 0.85))
	board(pen, ox + 5, ox + 11, oy + 7, 9, 14, WHITE)
	book_left(pen, ox + 8, oy + 7, 11.5, 1.1)
	for x0 in (3.5, 9):
		pen.box(ox + x0, ox + x0 + 2.5, oy + 12.6, oy + 13.3, 0, 1, WOOD, WOOD, mix(WOOD, 0.75))
	tree(pen, ox + 13.8, oy + 13.5, 4.5)


VILLAGE = Mockup(
	"store_civic_village",
	prompt=PROMPT.format(subject="a Spanish village church and town hall", content="""Two small buildings of a Spanish village, each on its own tile, standing apart with the squares between them:
- On the left, a small village church of pale stone with a red tiled pitched roof, a round arched wooden door and a small round window in the front gable, and above the front a stone bell gable (a flat stone wall with one arched opening holding a brass bell). A dark green cypress tree beside it.
- On the right, a small two storey village town hall of warm ochre plaster with a red tiled roof, a stone balcony with a dark iron railing over the wooden door, a white clock face in a small raised gable at the top of the front, and a red and yellow flag on a pole at the balcony.
""" + SQUARES),
	layers=on_sides(church, village_hall),
	ours=SIDES,
	style="clothingfactory/gemini_picked.png",
)

VILLAGE_SERVICES = Mockup(
	"store_civic_village_services",
	prompt=PROMPT.format(subject="a Spanish village post office and library", content="""Two small buildings of a Spanish village, each on its own tile, standing apart with the squares between them:
- On the left, a small one storey white village post office with a red tiled roof, a yellow band along its walls, a yellow door, and a yellow sign with a dark post horn picture on the roof. A small yellow post box on a short gray post stands beside the door.
- On the right, a one storey cream library and social centre with a low red tiled roof, wide dark windows, a white roof sign with a red open book picture, two wooden benches on a light paved strip in front, and one small round tree.
""" + SQUARES),
	layers=on_sides(village_post, village_library),
	ours=SIDES,
	style="clothingfactory/gemini_picked.png",
)


# The 2x1 town looks.

def town_hall(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.floor(ox + 12.5, ox + 15.5, oy + 2, oy + 30, 0.2, mix(STONE, 0.85))
	pen.box(ox + 3, ox + 12.5, oy + 3, oy + 29, 0, 17, ROOF, OCHRE, mix(OCHRE, 0.78))
	arcade_right(pen, ox + 12.5, oy + 3, oy + 29, 4.2)
	windows_right(pen, ox + 12.5, oy + 3, oy + 29, [7.5, 12.5], WINDOW, 3.4)
	windows_left(pen, ox + 3, ox + 12.5, oy + 29, [1.5, 7.5, 12.5], WINDOW, 3.4)
	pen.box(ox + 12.5, ox + 14, oy + 8.5, oy + 23.5, 6.5, 7.1, STONE, STONE, mix(STONE, 0.78))
	band_right(pen, ox + 14, oy + 8.5, oy + 23.5, 7.1, 8.6, WINDOW)
	pen.gable_y(ox + 3, ox + 12.5, oy + 3, oy + 29, 17, 4, TILE_ROOF, mix(TILE_ROOF, 0.78), mix(OCHRE, 0.92))
	pen.box(ox + 5, ox + 10.5, oy + 13.2, oy + 18.7, 17, 29, ROOF, STONE, mix(STONE, 0.78))
	clock_right(pen, ox + 10.5, oy + 16, 24.5, 1.4)
	clock_left(pen, ox + 7.75, oy + 18.7, 24.5, 1.4)
	pen.polygon([(ox + 10.5, oy + 14.5, 27), (ox + 10.5, oy + 17.4, 27), (ox + 10.5, oy + 17.4, 28.3), (ox + 10.5, oy + 14.5, 28.3)], WINDOW)
	pyramid(pen, ox + 5, ox + 10.5, oy + 13.2, oy + 18.7, 29, 4, TILE_ROOF)
	flag(pen, ox + 7.75, oy + 15.95, 33, 5)


def fire_station(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.floor(ox + 11, ox + 15.5, oy + 2, oy + 24, 0.2, mix(STONE, 0.9))
	pen.box(ox + 2, ox + 11, oy + 2, oy + 24, 0, 14, ROOF, PLASTER, mix(PLASTER, 0.78))
	for y0 in (3.3, 10.3, 17.3):
		pen.polygon([(ox + 11, oy + y0, 0), (ox + 11, oy + y0 + 5.4, 0), (ox + 11, oy + y0 + 5.4, 8), (ox + 11, oy + y0, 8)], RED)
	windows_right(pen, ox + 11, oy + 2, oy + 24, [9.4], WINDOW, 2.4)
	band_right(pen, ox + 11, oy + 2, oy + 24, 12.5, 14, RED)
	windows_left(pen, ox + 2, ox + 11, oy + 24, [3, 9.4], WINDOW, 2.4)
	band_left(pen, ox + 2, ox + 11, oy + 24, 12.5, 14, RED)
	pen.box(ox + 3, ox + 8.5, oy + 25, oy + 30, 0, 30, ROOF, WHITE, mix(WHITE, 0.78))
	for z in range(4, 28, 6):
		pen.polygon([(ox + 4.6, oy + 30, z), (ox + 6.9, oy + 30, z), (ox + 6.9, oy + 30, z + 3), (ox + 4.6, oy + 30, z + 3)], WINDOW)
		pen.polygon([(ox + 8.5, oy + 26.5, z), (ox + 8.5, oy + 28.5, z), (ox + 8.5, oy + 28.5, z + 3), (ox + 8.5, oy + 26.5, z + 3)], WINDOW)
	pen.box(ox + 2.6, ox + 8.9, oy + 24.6, oy + 30.4, 30, 32, RED, RED, mix(RED, 0.75))


TOWN_HALL = Mockup(
	"store_civic_town_hall", beside_square(town_hall),
	PROMPT.format(subject="a Spanish town hall", content="On the right, a long three storey Spanish town hall of warm ochre plaster with a red tiled pitched roof. Its long front on the right has an arcade of round stone arches along the ground floor, a long stone balcony with a dark iron railing on the first floor, and rows of tall windows. A square stone clock tower rises from the middle of the roof, with a white clock face on each side, a small bell opening, a red tiled pointed roof and a red and yellow flag on top. A light paved strip runs in front of the arcade." + SQUARE),
	TWO_BY_ONE, "clothingfactory/gemini_picked.png",
)
FIRE_STATION = Mockup(
	"store_civic_fire_station", beside_square(fire_station),
	PROMPT.format(subject="a Spanish town fire station", content="On the right, a town fire station: a long two storey cream building with a flat gray roof and a red band along the top of its walls. Its long front on the right has three big red garage doors in a row on a light concrete apron, with small windows above them. At its front end stands a tall slim white drill tower with a dark window on every floor and a red top." + SQUARE),
	TWO_BY_ONE, "clothingfactory/gemini_picked.png",
)


# The four small town looks, one tile each, in one scene against the rule above. The cut of this pick was checked
# cell by cell and no look took a neighbour's pixels.

def offices(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 2, oy + 14, 0, 30, ROOF, STONE, mix(STONE, 0.78))
	band_left(pen, ox + 3, ox + 13, oy + 14, 0.5, 4.5, GLASS)
	band_right(pen, ox + 14, oy + 3, oy + 13, 0.5, 4.5, mix(GLASS, 0.85))
	for z in (7, 12.5, 18, 23.5):
		band_left(pen, ox + 2.8, ox + 13.2, oy + 14, z, z + 3, GLASS)
		band_right(pen, ox + 14, oy + 2.8, oy + 13.2, z, z + 3, mix(GLASS, 0.85))
	pen.box(ox + 4, ox + 9, oy + 4, oy + 8, 30, 33, STEEL, STEEL, mix(STEEL, 0.75))


def police_station(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 3, oy + 12, 0, 14, ROOF, WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 2, ox + 14, oy + 12, 12, 14, DARK)
	band_right(pen, ox + 14, oy + 3, oy + 12, 12, 14, mix(DARK, 0.85))
	for x0 in (3, 10.5):
		pen.polygon([(ox + x0, oy + 12, 1.5), (ox + x0 + 2.5, oy + 12, 1.5), (ox + x0 + 2.5, oy + 12, 4.5), (ox + x0, oy + 12, 4.5)], WINDOW)
	pen.polygon([(ox + 7, oy + 12, 0), (ox + 9, oy + 12, 0), (ox + 9, oy + 12, 5), (ox + 7, oy + 12, 5)], GLASS)
	windows_left(pen, ox + 2, ox + 14, oy + 12, [7.5], WINDOW, 3)
	windows_right(pen, ox + 14, oy + 3, oy + 12, [1.5, 7.5], WINDOW, 3)
	pen.box(ox + 5.5, ox + 10.5, oy + 12, oy + 14.5, 5.5, 6.3, DARK, DARK, mix(DARK, 0.78))
	board(pen, ox + 5.5, ox + 10.5, oy + 8, 14, 19.5, WHITE)
	on_left(pen, ox + 8, oy + 8, 16.8, scaled(SHIELD, 0.85), DARK)
	pen.box(ox + 12, ox + 12.4, oy + 4.5, oy + 4.9, 14, 23, STEEL, STEEL, mix(STEEL, 0.75))


def town_library(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 13, oy + 3, oy + 12, 0, 12, ROOF, PLASTER, mix(PLASTER, 0.78))
	band_left(pen, ox + 2, ox + 13, oy + 12, 0, 1.2, STONE)
	for x in (3.2, 10.3):
		pen.polygon([(ox + x, oy + 12, 1.8), (ox + x + 1.6, oy + 12, 1.8), (ox + x + 1.6, oy + 12, 5.4), (ox + x, oy + 12, 5.4)], GLASS)
	pen.polygon([(ox + 6.5, oy + 12, 0), (ox + 8.5, oy + 12, 0), (ox + 8.5, oy + 12, 5.2), (ox + 6.5, oy + 12, 5.2)], WOOD)
	windows_left(pen, ox + 2, ox + 13, oy + 12, [7.2], GLASS, 3.6)
	windows_right(pen, ox + 13, oy + 3, oy + 12, [1.8, 7.2], GLASS, 3.6)
	pen.gable(ox + 2, ox + 13, oy + 3, oy + 12, 12, 4, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(PLASTER, 0.85))
	board(pen, ox + 4.5, ox + 10.5, oy + 7.5, 14, 19.5, WHITE)
	book_left(pen, ox + 7.5, oy + 7.5, 16.6, 1.2)
	tree(pen, ox + 14.3, oy + 13.5, 5)


def town_post(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 13, oy + 3, oy + 11, 0, 11, ROOF, WHITE, mix(WHITE, 0.78))
	pen.polygon([(ox + 3, oy + 11, 0.5), (ox + 12, oy + 11, 0.5), (ox + 12, oy + 11, 4.5), (ox + 3, oy + 11, 4.5)], GLASS)
	pen.polygon([(ox + 6.8, oy + 11, 0), (ox + 8.6, oy + 11, 0), (ox + 8.6, oy + 11, 4.5), (ox + 6.8, oy + 11, 4.5)], YELLOW)
	band_left(pen, ox + 2, ox + 13, oy + 11, 5, 6.5, YELLOW)
	band_right(pen, ox + 13, oy + 3, oy + 11, 5, 6.5, mix(YELLOW, 0.8))
	windows_left(pen, ox + 2, ox + 13, oy + 11, [7.5], WINDOW, 2.8)
	windows_right(pen, ox + 13, oy + 3, oy + 11, [1.5, 7.5], WINDOW, 2.8)
	board(pen, ox + 5, ox + 10, oy + 7, 11, 16, YELLOW)
	post_horn_left(pen, ox + 7.5, oy + 7, 13.5, 1.1)
	post_box(pen, ox + 11.5, oy + 12.5)


TOWN = Mockup(
	"store_civic_town",
	prompt=PROMPT.format(subject="four Spanish town buildings", content="""Four buildings of a Spanish town, one on each tile, each standing apart with blue between them:
- At the back, a five storey office building of pale stone with a flat gray roof, long bands of greenish gray windows on every floor, a glass ground floor and a small gray plant room on the roof.
- On the right, a two storey white police station with a flat roof, a dark gray band along the top of the walls, a dark gray canopy over the glass entrance, a radio mast on the roof, and a white roof sign with a dark gray shield picture.
- On the left, a two storey cream town library with a red tiled pitched roof, a stone base, tall windows, a wooden door, a white roof sign with a red open book picture, and one round tree at its corner.
- At the front, a two storey white post office with a flat roof, a wide glass shop front with a yellow door, a yellow band between the floors, a yellow roof sign with a dark post horn picture, and a yellow post box in front."""),
	layers=spread(lambda pen: offices(pen, 16, 16), [(1, 1)]) | spread(lambda pen: police_station(pen, 32, 16), [(2, 1)])
	| spread(lambda pen: town_library(pen, 16, 32), [(1, 2)]) | spread(lambda pen: town_post(pen, 32, 32), [(2, 2)]),
	ours=[(1, 1), (2, 1), (1, 2), (2, 2)],
	style="clothingfactory/gemini_picked.png",
)


# The city looks.

def city_hall(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 25, oy + 30, 0.15, mix(STONE, 0.85))
	pen.box(ox + 2, ox + 30, oy + 3, oy + 25, 0, 21, ROOF, STONE, mix(STONE, 0.78))
	windows_left(pen, ox + 2, ox + 30, oy + 25, [2, 8.5, 15], WINDOW, 4)
	windows_right(pen, ox + 30, oy + 3, oy + 25, [2, 8.5, 15], WINDOW, 4)
	for x0 in (2, 25):
		pen.box(ox + x0, ox + x0 + 5, oy + 19.5, oy + 25.5, 0, 25, ROOF, STONE, mix(STONE, 0.78))
		windows_left(pen, ox + x0, ox + x0 + 5, oy + 25.5, [2, 8.5, 15], WINDOW, 4)
		pyramid(pen, ox + x0, ox + x0 + 5, oy + 19.5, oy + 25.5, 25, 4, SLATE)
	band_left(pen, ox + 11, ox + 21, oy + 25, 0, 15, WINDOW)
	for x0 in (11, 13.4, 15.8, 18.2, 20.2):
		pen.box(ox + x0, ox + x0 + 0.8, oy + 26, oy + 26.8, 0, 15, WHITE, WHITE, mix(WHITE, 0.78))
	pen.box(ox + 10.5, ox + 21.5, oy + 25, oy + 27.2, 15, 17, STONE, STONE, mix(STONE, 0.78))
	pen.polygon([(ox + 10.5, oy + 27.2, 17), (ox + 16, oy + 27.2, 17), (ox + 16, oy + 27.2, 21)], STONE)
	pen.polygon([(ox + 16, oy + 27.2, 17), (ox + 21.5, oy + 27.2, 17), (ox + 16, oy + 27.2, 21)], STONE)
	clock_left(pen, ox + 16, oy + 27.2, 18.6, 0.9)
	pen.box(ox + 12.5, ox + 19.5, oy + 9.5, oy + 16.5, 21, 31, ROOF, STONE, mix(STONE, 0.78))
	clock_left(pen, ox + 16, oy + 16.5, 27, 1.6)
	clock_right(pen, ox + 19.5, oy + 13, 27, 1.6)
	pen.cylinder(ox + 16, oy + 13, 3.5, 31, 34, SLATE, mix(SLATE, 1.2))
	pen.cylinder(ox + 16, oy + 13, 0.8, 34, 37, SLATE, mix(SLATE, 1.2))
	flag(pen, ox + 16, oy + 13, 37, 5)
	for x in (12, 19.5):
		flag(pen, ox + x, oy + 26.6, 17, 5)


CITY_HALL = Mockup(
	"store_civic_city_hall", spread(city_hall, [(1, 1), (2, 1), (1, 2), (2, 2)]),
	PROMPT.format(subject="a Spanish city hall", content="A grand Spanish city hall: a big three storey building of pale cream stone with a flat roof edge and rows of tall dark windows, slightly taller corner pavilions at the front with dark gray slate pointed roofs, and a classical portico at the middle of its front with white columns, a stone pediment holding a small clock, and red and yellow flags on poles above it. A square stone clock tower rises from the middle of the roof with a big white clock face on each side, crowned by a dark gray slate dome and a flag. A light stone paved square in front."),
	[(1, 1), (2, 1), (1, 2), (2, 2)], "clothingfactory/gemini_picked.png",
)


def office_block(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 25, oy + 30, 0.15, mix(STONE, 0.85))
	pen.box(ox + 3, ox + 29, oy + 3, oy + 25, 0, 8, ROOF, STONE, mix(STONE, 0.78))
	band_left(pen, ox + 4, ox + 28, oy + 25, 1, 6.5, GLASS)
	band_right(pen, ox + 29, oy + 4, oy + 24, 1, 6.5, mix(GLASS, 0.85))
	pen.box(ox + 8, ox + 25, oy + 6, oy + 21, 8, 47, ROOF, STONE, mix(STONE, 0.78))
	for z in range(9, 46, 4):
		band_left(pen, ox + 9, ox + 24, oy + 21, z, z + 2.8, GLASS)
		band_right(pen, ox + 25, oy + 7, oy + 20, z, z + 2.8, mix(GLASS, 0.85))
	pen.box(ox + 12, ox + 19, oy + 9, oy + 15, 47, 50, STEEL, STEEL, mix(STEEL, 0.75))
	for x in (5, 13, 21, 28):
		tree(pen, ox + x, oy + 28, 4.5)


OFFICE_BLOCK = Mockup(
	"store_civic_office_block", spread(office_block, [(1, 1), (2, 1), (1, 2), (2, 2)]),
	PROMPT.format(subject="a city office tower", content="A tall city office tower: a ten storey tower of pale stone and glass, with continuous bands of greenish gray glass on every floor between thin stone floor bands, a flat gray roof with a gray plant room, standing on a wide two storey stone podium with a glass ground floor. In front, a light stone paved plaza with a row of four round trees."),
	[(1, 1), (2, 1), (1, 2), (2, 2)], "clothingfactory/gemini_picked.png",
)


# More office looks, so a city's offices do not repeat one building. Each keeps the office cue of glass on every
# floor but takes its own colour and height.

def office_tower(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 2, oy + 30, 0.15, mix(STONE, 0.85))
	pen.box(ox + 9, ox + 24, oy + 8, oy + 23, 0, 50, ROOF, BLUE_GLASS, mix(BLUE_GLASS, 0.8))
	band_left(pen, ox + 10, ox + 23, oy + 23, 0.5, 5, GLASS)
	band_right(pen, ox + 24, oy + 9, oy + 22, 0.5, 5, mix(GLASS, 0.85))
	for x in range(11, 23, 3):
		pen.box(ox + x, ox + x + 0.6, oy + 23, oy + 23.6, 6, 49, STEEL, STEEL, mix(STEEL, 0.75))
	for y in range(10, 22, 3):
		pen.box(ox + 24, ox + 24.6, oy + y, oy + y + 0.6, 6, 49, STEEL, STEEL, mix(STEEL, 0.75))
	pen.box(ox + 11, ox + 22, oy + 10, oy + 21, 50, 52.5, STEEL, STEEL, mix(STEEL, 0.75))
	for x, y in ((4, 27), (27, 27), (27, 4)):
		pen.box(ox + x - 1.5, ox + x + 1.5, oy + y - 1.5, oy + y + 1.5, 0, 1.2, mix(GREEN, 0.9), STONE, mix(STONE, 0.78))


OFFICE_TOWER = Mockup(
	"store_civic_office_tower", spread(office_tower, [(1, 1), (2, 1), (1, 2), (2, 2)]),
	PROMPT.format(subject="a city glass office tower", content="A slim twelve storey city office tower clad in dark blue-gray glass from top to bottom, with thin silver vertical fins running up every face, a two storey light glass lobby at its foot and a silver crown around its flat roof. It stands in the middle of a light stone paved plaza with three low square stone planters holding small shrubs."),
	[(1, 1), (2, 1), (1, 2), (2, 2)], "clothingfactory/gemini_picked.png",
)


def office_complex(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 26, oy + 30, 0.15, mix(STONE, 0.85))
	pen.box(ox + 3, ox + 29, oy + 3, oy + 26, 0, 30, ROOF, TERRACOTTA, mix(TERRACOTTA, 0.78))
	windows_left(pen, ox + 3, ox + 29, oy + 26, [6, 11, 16, 21, 25.5], WINDOW, 2.8)
	windows_right(pen, ox + 29, oy + 3, oy + 26, [6, 11, 16, 21, 25.5], WINDOW, 2.8)
	band_left(pen, ox + 4, ox + 28, oy + 26, 0.5, 4.5, GLASS)
	band_right(pen, ox + 29, oy + 4, oy + 25, 0.5, 4.5, mix(GLASS, 0.85))
	pen.box(ox + 7, ox + 25, oy + 6, oy + 22, 30, 35, ROOF, WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 8, ox + 24, oy + 22, 31, 34, GLASS)
	band_right(pen, ox + 25, oy + 7, oy + 21, 31, 34, mix(GLASS, 0.85))
	for x in (5, 27):
		pen.box(ox + x - 1, ox + x + 1, oy + 23, oy + 25, 30, 31.5, mix(GREEN, 0.9), mix(GREEN, 0.8), mix(GREEN, 0.7))


OFFICE_COMPLEX = Mockup(
	"store_civic_office_complex", spread(office_complex, [(1, 1), (2, 1), (1, 2), (2, 2)]),
	PROMPT.format(subject="a wide city office building", content="A wide, squat six storey city office building, wider than it is tall, of warm terracotta brick with a flat roof: a glass ground floor all along its two fronts and five rows of deep square dark windows above it. Its top floor is white with a glass band and stands set back from the edge, behind a pale gray paved roof terrace with low green planters at its corners. A light stone paved strip runs in front. Keep the building exactly the height of the reference."),
	[(1, 1), (2, 1), (1, 2), (2, 2)], "clothingfactory/gemini_picked.png",
)


def office_building(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 3, oy + 13, 0, 35, ROOF, SAND, mix(SAND, 0.78))
	band_left(pen, ox + 2.6, ox + 13.4, oy + 13, 0.5, 5, BLUE_GLASS)
	band_right(pen, ox + 14, oy + 3.6, oy + 12.4, 0.5, 5, mix(BLUE_GLASS, 0.85))
	pen.box(ox + 2, ox + 14, oy + 13, oy + 14.2, 5, 5.8, STONE, STONE, mix(STONE, 0.78))
	for x in (3, 5.7, 8.4, 11.1):
		band_left(pen, ox + x, ox + x + 1.6, oy + 13, 7.5, 33, BLUE_GLASS)
	for y in (4, 6.7, 9.4):
		band_right(pen, ox + 14, oy + y, oy + y + 1.6, 7.5, 33, mix(BLUE_GLASS, 0.85))
	pen.box(ox + 4, ox + 8, oy + 5, oy + 9, 35, 38, STEEL, STEEL, mix(STEEL, 0.75))


def business_centre(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 2, oy + 14, 0, 28, ROOF, BRICK, mix(BRICK, 0.78))
	band_left(pen, ox + 3, ox + 13, oy + 14, 0.5, 6, BLUE_GLASS)
	band_right(pen, ox + 14, oy + 3, oy + 13, 0.5, 6, mix(BLUE_GLASS, 0.85))
	windows_left(pen, ox + 2, ox + 14, oy + 14, [8.5, 15, 21.5], BLUE_GLASS, 4.5)
	windows_right(pen, ox + 14, oy + 2, oy + 14, [8.5, 15, 21.5], mix(BLUE_GLASS, 0.85), 4.5)
	pen.box(ox + 1.6, ox + 14.4, oy + 1.6, oy + 14.4, 28, 29.5, STONE, STONE, mix(STONE, 0.78))
	pen.floor(ox + 2.6, ox + 13.4, oy + 2.6, oy + 13.4, 29.5, ROOF)


TOWN_OFFICES = Mockup(
	"store_civic_town_offices",
	prompt=PROMPT.format(subject="two Spanish town office buildings", content="""Two office buildings of a Spanish town, each on its own tile, standing apart with the squares between them:
- On the left, a five storey office building of warm sand coloured stone with a flat gray roof: tall narrow blue-gray glass window strips run up between plain stone piers from the first floor to the top, the ground floor is blue-gray glass under a thin pale stone canopy, and a small gray plant room sits on the roof. Soft, muted colours, no black and no bright white.
- On the right, a four storey office building of red brick with a pale stone cornice along its flat roof, a blue-gray glass ground floor, and rows of large square blue-gray glass windows on the floors above.
Keep each building exactly on the footprint and at the height of the reference, so its walls line up with the reference walls.
""" + SQUARES),
	layers=on_sides(office_building, business_centre),
	ours=SIDES,
	style="clothingfactory/gemini_picked.png",
)


def main_post(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.floor(ox + 13, ox + 15.5, oy + 2, oy + 30, 0.2, mix(STONE, 0.85))
	pen.box(ox + 2, ox + 13, oy + 7, oy + 25, 0, 20, ROOF, WHITE, mix(WHITE, 0.78))
	windows_right(pen, ox + 13, oy + 7, oy + 13.5, [2, 8, 14], WINDOW, 4.2)
	windows_right(pen, ox + 13, oy + 18.5, oy + 25, [2, 8, 14], WINDOW, 4.2)
	pen.polygon([(ox + 13, oy + 14, 0), (ox + 13, oy + 18, 0), (ox + 13, oy + 18, 6.5), (ox + 13, oy + 16, 8), (ox + 13, oy + 14, 6.5)], WINDOW)
	band_right(pen, ox + 13.05, oy + 14, oy + 18, 9, 12.5, YELLOW)
	post_horn_right(pen, ox + 13.1, oy + 16.6, 10.75, 1.1)
	for y0 in (2.5, 24.5):
		pen.box(ox + 3, ox + 14, oy + y0, oy + y0 + 5, 0, 26, ROOF, WHITE, mix(WHITE, 0.78))
		windows_right(pen, ox + 14, oy + y0, oy + y0 + 5, [2, 8, 14, 20], WINDOW, 4)
		pyramid(pen, ox + 3, ox + 14, oy + y0, oy + y0 + 5, 26, 5, SLATE)
	windows_left(pen, ox + 3, ox + 14, oy + 29.5, [2, 8, 14, 20], WINDOW, 4)
	for y in (10, 21):
		post_box(pen, ox + 14, oy + y)


def central_library(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.box(ox + 2, ox + 10, oy + 3, oy + 29, 0, 18, ROOF, STONE, mix(STONE, 0.78))
	windows_right(pen, ox + 10, oy + 3, oy + 8, [4, 11], WINDOW, 4)
	windows_right(pen, ox + 10, oy + 24, oy + 29, [4, 11], WINDOW, 4)
	windows_left(pen, ox + 2, ox + 10, oy + 29, [4, 11], WINDOW, 4)
	for step in range(3):
		pen.box(ox + 10, ox + 15.5 - step, oy + 8 - step * 0.5, oy + 24 + step * 0.5, step, step + 1, STONE, STONE, mix(STONE, 0.8))
	band_right(pen, ox + 10, oy + 8, oy + 24, 3, 15, WINDOW)
	for y0 in (8.5, 11.2, 13.9, 16.6, 19.3, 22.4):
		pen.box(ox + 11.5, ox + 12.4, oy + y0, oy + y0 + 0.9, 3, 15, WHITE, WHITE, mix(WHITE, 0.78))
	pen.box(ox + 10, ox + 13, oy + 7.5, oy + 24.5, 15, 17, STONE, STONE, mix(STONE, 0.78))
	pen.polygon([(ox + 13, oy + 7.5, 17), (ox + 13, oy + 16, 17), (ox + 13, oy + 16, 21)], mix(STONE, 0.85))
	pen.polygon([(ox + 13, oy + 16, 17), (ox + 13, oy + 24.5, 17), (ox + 13, oy + 16, 21)], mix(STONE, 0.85))
	board(pen, ox + 2.5, ox + 9.5, oy + 28.5, 18, 25, WHITE)
	book_left(pen, ox + 6, oy + 28.5, 21.5, 1.5)


MAIN_POST = Mockup(
	"store_civic_main_post", beside_square(main_post),
	PROMPT.format(subject="a Spanish main post office", content="On the right, a large ornate main post office of white stone: three storeys with rows of tall arched windows, a big arched entrance in the middle of its long front on the right with a yellow sign showing a dark post horn above it, and a taller corner tower at each end with a dark gray slate pointed roof. Two yellow post boxes stand on the light paved strip in front." + SQUARE),
	TWO_BY_ONE, "clothingfactory/gemini_picked.png",
)
CENTRAL_LIBRARY = Mockup(
	"store_civic_central_library", beside_square(central_library),
	PROMPT.format(subject="a Spanish central library", content="On the right, a central library of pale cream stone: a long two storey hall with a flat gray roof, and in the middle of its long front on the right a classical portico of six white columns under a triangular stone pediment, reached by wide stone steps. A big white sign standing upright on the roof edge above the short front end, facing the viewer, shows a large red open book picture." + SQUARE),
	TWO_BY_ONE, "clothingfactory/gemini_picked.png",
)


def police_headquarters(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.floor(ox + 12, ox + 15.5, oy + 2, oy + 30, 0.15, mix(STONE, 0.85))
	pen.box(ox + 2, ox + 12, oy + 3, oy + 29, 0, 34, ROOF, WHITE, mix(WHITE, 0.78))
	for z in range(5, 33, 5):
		band_right(pen, ox + 12, oy + 4, oy + 28, z, z + 2.6, WINDOW)
		band_left(pen, ox + 3, ox + 11, oy + 29, z, z + 2.6, WINDOW)
	band_right(pen, ox + 12, oy + 4, oy + 28, 0.5, 3.5, mix(GLASS, 0.85))
	pen.box(ox + 12, ox + 14.5, oy + 12.5, oy + 19.5, 4, 4.8, DARK, DARK, mix(DARK, 0.78))
	pen.box(ox + 4, ox + 9, oy + 13, oy + 19, 34, 38, DARK, DARK, mix(DARK, 0.78))
	board(pen, ox + 3.5, ox + 10.5, oy + 28.5, 34, 42, WHITE)
	on_left(pen, ox + 7, oy + 28.5, 38, scaled(SHIELD, 1.3), DARK)
	pen.box(ox + 5, ox + 5.4, oy + 6, oy + 6.4, 34, 45, STEEL, STEEL, mix(STEEL, 0.75))


POLICE_HQ = Mockup(
	"store_civic_police_hq", beside_square(police_headquarters),
	PROMPT.format(subject="a modern city police building", content="On the right, a long eight storey white police building with continuous dark gray window bands on every floor, a glass ground floor, a dark gray canopy over the entrance in the middle of its long front on the right, a dark gray block on the roof, a tall radio mast, and a big flat white sign standing upright on the roof edge above the short front end, facing the viewer, with a large dark gray shield picture. A light paved strip runs in front." + SQUARE),
	TWO_BY_ONE, "clothingfactory/gemini_picked.png",
)

MOCKUPS = [
	VILLAGE, VILLAGE_SERVICES, TOWN, TOWN_OFFICES, TOWN_HALL, FIRE_STATION, CITY_HALL, OFFICE_BLOCK, OFFICE_TOWER, OFFICE_COMPLEX,
	MAIN_POST, CENTRAL_LIBRARY, POLICE_HQ,
]
