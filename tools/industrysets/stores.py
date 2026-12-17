"""Store house mockups for Gemini: ten scenes holding the town and city look of every store kind and the village shop, and
the restaurant terrace folded and open, which terrace_sprites.py cuts.

Buildings are drawn in scene world units and split per tile by mockup_kit.Pen. A game 2x1 house spans two tiles along
the game's x, which is y here, so it fills a scene column. Signs show pictures, never text.
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from gemini_cut import GROUND_H, building_cells
from mockup_kit import Mockup, Pen, corner, mix, spread

PROMPT = """Isometric pixel art of {subject}, drawn as town building sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every building where it is and the same size. The second attached image is a building from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the buildings, also under and between them: draw no ground, no grass, no pavement, no shadows, except the paved areas named below.
- No text, letters or numbers anywhere: signs show only the pictures named below. No people, no vehicles.

Content:
{content}

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at an eighth of this size, so favour big clear shapes over fine detail."""

PLASTER = (222, 208, 168)
WHITE = (228, 228, 222)
BRICK = (164, 76, 54)
STONE = (204, 192, 160)
ROOF = (128, 128, 132)
TILE_ROOF = (164, 68, 48)
WINDOW = (52, 54, 60)
WARM = (232, 196, 120)
GLASS = (168, 190, 182)
GREEN = (60, 140, 70)
RED = (200, 40, 36)
YELLOW = (236, 200, 60)
ORANGE = (224, 128, 40)
WOOD = (150, 104, 60)
STEEL = (150, 152, 156)
ASPHALT = (92, 92, 96)
LINE = (236, 236, 228)
FIELD = (70, 140, 60)
TRACK = (176, 84, 60)
SAND = (220, 196, 130)
COPPER = (112, 164, 136)

OCTAGON = [(-1, 2.5), (1, 2.5), (2.5, 1), (2.5, -1), (1, -2.5), (-1, -2.5), (-2.5, -1), (-2.5, 1)]
LEAF = [(0, 2.5), (1.8, 4.2), (0.6, 2.4)]
BAG = [(-2, -2.5), (2, -2.5), (2.4, 1.5), (-2.4, 1.5)]
HANDLE = [(-1.2, 1.5), (-1.2, 3), (1.2, 3), (1.2, 1.5), (0.6, 1.5), (0.6, 2.4), (-0.6, 2.4), (-0.6, 1.5)]
CROSS = [(-0.9, 2.7), (0.9, 2.7), (0.9, 0.9), (2.7, 0.9), (2.7, -0.9), (0.9, -0.9), (0.9, -2.7), (-0.9, -2.7), (-0.9, -0.9), (-2.7, -0.9), (-2.7, 0.9), (-0.9, 0.9)]
CUP = [(-1.8, 1.8), (1.4, 1.8), (1.1, -1.6), (-1.5, -1.6)]
CUP_HANDLE = [(1.3, 1.2), (2.6, 1.2), (2.6, -0.6), (1.2, -0.6), (1.3, 0.1), (1.9, 0.1), (1.9, 0.6), (1.3, 0.6)]
FORK = [(-1.6, 2.6), (-1.0, 2.6), (-1.0, -2.6), (-1.6, -2.6)]
KNIFE = [(1.0, 2.6), (1.8, 2.0), (1.6, -2.6), (1.0, -2.6)]


def on_left(pen: Pen, cx: float, y: float, cz: float, shape: list[tuple[float, float]], fill: tuple[int, int, int]) -> None:
	"""A shape on a wall or board facing left, at y, centred on (cx, cz)."""
	pen.polygon([(cx + dx, y, cz + dz) for dx, dz in shape], fill)


def on_right(pen: Pen, x: float, cy: float, cz: float, shape: list[tuple[float, float]], fill: tuple[int, int, int]) -> None:
	"""A shape on a wall facing right, at x, centred on (cy, cz)."""
	pen.polygon([(x, cy + dy, cz + dz) for dy, dz in shape], fill)


def board(pen: Pen, x0: float, x1: float, y: float, z0: float, z1: float, fill: tuple[int, int, int]) -> None:
	"""A thin sign board facing left."""
	pen.box(x0, x1, y - 0.6, y, z0, z1, mix(fill, 0.9), fill, mix(fill, 0.75))


def windows_left(pen: Pen, x0: float, x1: float, y: float, floors: list[float], fill: tuple[int, int, int] = WINDOW, height: float = 3) -> None:
	x = x0 + 1
	while x + 1.5 <= x1 - 1:
		for z in floors:
			pen.polygon([(x, y, z), (x + 1.5, y, z), (x + 1.5, y, z + height), (x, y, z + height)], fill)
		x += 3


def windows_right(pen: Pen, x: float, y0: float, y1: float, floors: list[float], fill: tuple[int, int, int] = WINDOW, height: float = 3) -> None:
	y = y0 + 1
	while y + 1.5 <= y1 - 1:
		for z in floors:
			pen.polygon([(x, y, z), (x, y + 1.5, z), (x, y + 1.5, z + height), (x, y, z + height)], fill)
		y += 3


def band_left(pen: Pen, x0: float, x1: float, y: float, z0: float, z1: float, fill: tuple[int, int, int]) -> None:
	"""A strip across a left facing wall, split into tile sized pieces so each tile keeps its share."""
	edges = sorted({x0, x1, *(16 * n for n in range(1, 4) if x0 < 16 * n < x1)})
	for a, b in zip(edges, edges[1:]):
		pen.polygon([(a, y, z0), (b, y, z0), (b, y, z1), (a, y, z1)], fill)


def band_right(pen: Pen, x: float, y0: float, y1: float, z0: float, z1: float, fill: tuple[int, int, int]) -> None:
	edges = sorted({y0, y1, *(16 * n for n in range(1, 4) if y0 < 16 * n < y1)})
	for a, b in zip(edges, edges[1:]):
		pen.polygon([(x, a, z0), (x, b, z0), (x, b, z1), (x, a, z1)], fill)


def awning_left(pen: Pen, x0: float, x1: float, y: float, z: float, fill: tuple[int, int, int]) -> None:
	"""A shop awning sloping out from a left facing wall."""
	edges = sorted({x0, x1, *(16 * n for n in range(1, 4) if x0 < 16 * n < x1)})
	for a, b in zip(edges, edges[1:]):
		pen.polygon([(a, y, z + 1.5), (b, y, z + 1.5), (b, y + 2, z), (a, y + 2, z)], fill)
		pen.polygon([(a, y + 2, z), (b, y + 2, z), (b, y + 2, z - 1), (a, y + 2, z - 1)], mix(fill, 0.8))


def awning_right(pen: Pen, x: float, y0: float, y1: float, z: float, fill: tuple[int, int, int]) -> None:
	edges = sorted({y0, y1, *(16 * n for n in range(1, 4) if y0 < 16 * n < y1)})
	for a, b in zip(edges, edges[1:]):
		pen.polygon([(x, a, z + 1.5), (x, b, z + 1.5), (x + 2, b, z), (x + 2, a, z)], mix(fill, 0.85))
		pen.polygon([(x + 2, a, z), (x + 2, b, z), (x + 2, b, z - 1), (x + 2, a, z - 1)], mix(fill, 0.7))


def umbrella(pen: Pen, cx: float, cy: float, radius: float = 2.2) -> None:
	"""A cafe table under a red and white parasol."""
	pen.box(cx - 0.8, cx + 0.8, cy - 0.8, cy + 0.8, 0, 2, WHITE, mix(WHITE, 0.9), mix(WHITE, 0.75))
	pen.box(cx - 0.15, cx + 0.15, cy - 0.15, cy + 0.15, 2, 5, STEEL, STEEL, STEEL)
	pen.polygon([(cx + radius * dx / 2.5, cy + radius * dz / 2.5, 5.5) for dx, dz in OCTAGON], RED)
	pen.polygon([(cx + 0.9 * radius / 2.2 * dx / 2.5, cy + 0.9 * radius / 2.2 * dz / 2.5, 5.6) for dx, dz in OCTAGON], WHITE)


def floor_lines(pen: Pen, x0: float, x1: float, y0: float, y1: float, step: float) -> None:
	"""Parking bay lines across x, every step units."""
	x = x0
	while x <= x1:
		pen.floor(x, x + 0.4, y0, y1, 0.2, LINE)
		x += step


# Scene 1: the town look of the four small kinds, one tile each.

def grocery(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 2, oy + 11, 0, 11, ROOF, PLASTER, mix(PLASTER, 0.78))
	pen.polygon([(ox + 3, oy + 11, 1), (ox + 13, oy + 11, 1), (ox + 13, oy + 11, 6), (ox + 3, oy + 11, 6)], GLASS)
	awning_left(pen, ox + 2.5, ox + 13.5, oy + 11, 7, GREEN)
	windows_right(pen, ox + 14, oy + 2, oy + 11, [2], GLASS, 4)
	for n, fruit in enumerate((RED, ORANGE, GREEN, YELLOW)):
		x0 = ox + 3.5 + n * 2.5
		pen.box(x0, x0 + 2, oy + 12.5, oy + 14.5, 0, 2, fruit, WOOD, mix(WOOD, 0.75))
	board(pen, ox + 5, ox + 11, oy + 7, 11, 18, WHITE)
	on_left(pen, ox + 8, oy + 7, 14.3, OCTAGON, RED)
	on_left(pen, ox + 8, oy + 7, 14.3, LEAF, GREEN)


def diner(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 13, oy + 3, oy + 11, 0, 9, ROOF, WHITE, mix(WHITE, 0.78))
	pen.polygon([(ox + 3, oy + 11, 2), (ox + 12, oy + 11, 2), (ox + 12, oy + 11, 5.5), (ox + 3, oy + 11, 5.5)], WARM)
	band_left(pen, ox + 2, ox + 13, oy + 11, 6.5, 8, RED)
	band_right(pen, ox + 13, oy + 3, oy + 11, 6.5, 8, mix(RED, 0.8))
	windows_right(pen, ox + 13, oy + 3, oy + 11, [2], WARM, 3.5)
	pen.box(ox + 13.6, ox + 14.4, oy + 12.6, oy + 13.4, 0, 13, STEEL, STEEL, mix(STEEL, 0.75))
	board(pen, ox + 11, ox + 16, oy + 13.4, 13, 19, RED)
	on_left(pen, ox + 13.5, oy + 13.4, 16, CUP, WHITE)
	on_left(pen, ox + 13.5, oy + 13.4, 16, CUP_HANDLE, WHITE)


def general_store(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 2, ox + 14, oy + 2, oy + 12, 0, 17, ROOF, BRICK, mix(BRICK, 0.75))
	pen.polygon([(ox + 3, oy + 12, 1), (ox + 8, oy + 12, 1), (ox + 8, oy + 12, 6.5), (ox + 3, oy + 12, 6.5)], GLASS)
	pen.polygon([(ox + 9, oy + 12, 1), (ox + 13, oy + 12, 1), (ox + 13, oy + 12, 6.5), (ox + 9, oy + 12, 6.5)], GLASS)
	pen.polygon([(ox + 14, oy + 3, 1), (ox + 14, oy + 11, 1), (ox + 14, oy + 11, 6.5), (ox + 14, oy + 3, 6.5)], GLASS)
	awning_left(pen, ox + 2.5, ox + 13.5, oy + 12, 8, ORANGE)
	windows_left(pen, ox + 2, ox + 14, oy + 12, [11.5])
	windows_right(pen, ox + 14, oy + 2, oy + 12, [11.5])
	board(pen, ox + 4, ox + 12, oy + 7, 17, 24, WHITE)
	on_left(pen, ox + 8, oy + 7, 20, BAG, ORANGE)
	on_left(pen, ox + 8, oy + 7, 20, HANDLE, ORANGE)


def pumps(pen: Pen, ox: float, oy: float) -> None:
	pen.box(ox + 11.5, ox + 14.5, oy + 2.5, oy + 8, 0, 7, ROOF, WHITE, mix(WHITE, 0.78))
	pen.polygon([(ox + 11.8, oy + 8, 1), (ox + 14.2, oy + 8, 1), (ox + 14.2, oy + 8, 5), (ox + 11.8, oy + 8, 5)], GLASS)
	for x0 in (4, 8):
		pen.box(ox + x0, ox + x0 + 1.5, oy + 5, oy + 9, 0, 1, mix(STEEL, 1.1), STEEL, mix(STEEL, 0.75))
		pen.box(ox + x0 + 0.2, ox + x0 + 1.3, oy + 6, oy + 7.5, 1, 5, WHITE, RED, mix(RED, 0.75))
	for x0, y0 in ((3, 4), (3, 11), (10, 4), (10, 11)):
		pen.box(ox + x0, ox + x0 + 0.6, oy + y0, oy + y0 + 0.6, 0, 9, STEEL, STEEL, mix(STEEL, 0.75))
	pen.box(ox + 2, ox + 11.5, oy + 3, oy + 12.5, 9, 10.5, WHITE, RED, mix(RED, 0.75))
	pen.box(ox + 13.6, ox + 14.4, oy + 12.6, oy + 13.4, 0, 12, STEEL, STEEL, mix(STEEL, 0.75))
	board(pen, ox + 12.5, ox + 15.5, oy + 13.4, 12, 18, YELLOW)
	band_left(pen, ox + 12.5, ox + 15.5, oy + 13.4, 14, 15.5, RED)


SHOPS = Mockup(
	"store_shops",
	prompt=PROMPT.format(subject="four small town shops", content="""Four small shops, one on each tile, each standing apart with blue between them:
- At the back, a one storey grocery with cream walls, a flat gray roof, a big shop window under a green awning, and wooden crates of red, orange, green and yellow fruit and vegetables in front. On the roof, a white sign with a big red apple.
- On the right, a low diner with white walls, a red stripe along the top and warm lit windows, and beside it a tall pole sign with a white coffee cup on red.
- On the left, a two storey red brick shop selling clothes, furniture and household goods, with big display windows under an orange awning and a roof sign showing an orange shopping bag.
- At the front, a small fuel station: a flat white canopy with a red edge on thin posts over two red fuel pumps, a tiny white kiosk, and a yellow and red price sign on a pole."""),
	layers=spread(lambda pen: grocery(pen, 16, 16), [(1, 1)]) | spread(lambda pen: diner(pen, 32, 16), [(2, 1)])
	| spread(lambda pen: general_store(pen, 16, 32), [(1, 2)]) | spread(lambda pen: pumps(pen, 32, 32), [(2, 2)]),
	ours=[(1, 1), (2, 1), (1, 2), (2, 2)],
	style="clothingfactory/gemini_picked.png",
)


# Scene 2: the town school (game 2x1) in the left column and the city filling station (game 2x1) in the right one.

def school_town(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.box(ox + 2, ox + 10, oy + 2, oy + 29, 0, 13, ROOF, BRICK, mix(BRICK, 0.75))
	windows_right(pen, ox + 10, oy + 2, oy + 29, [2, 8], GLASS, 3.5)
	pen.polygon([(ox + 4.5, oy + 29, 0), (ox + 7.5, oy + 29, 0), (ox + 7.5, oy + 29, 6), (ox + 4.5, oy + 29, 6)], WOOD)
	pen.polygon([(ox + 4, oy + 29, 8), (ox + 8, oy + 29, 8), (ox + 8, oy + 29, 11), (ox + 4, oy + 29, 11)], GLASS)
	pen.gable_y(ox + 2, ox + 10, oy + 2, oy + 29, 13, 5, TILE_ROOF, mix(TILE_ROOF, 0.78), mix(BRICK, 0.92))
	pen.box(ox + 5, ox + 7, oy + 6, oy + 8, 16, 22, WHITE, WHITE, mix(WHITE, 0.78))
	pen.gable(ox + 5, ox + 7, oy + 6, oy + 8, 22, 2.5, TILE_ROOF, mix(TILE_ROOF, 0.78), mix(WHITE, 0.8))
	pen.floor(ox + 11, ox + 15, oy + 4, oy + 13, 0.2, SAND)
	pen.floor(ox + 11, ox + 15, oy + 17, oy + 28, 0.2, mix(ASPHALT, 1.3))
	for y in (19, 23, 27):
		pen.floor(ox + 11.5, ox + 14.5, oy + y, oy + y + 0.5, 0.3, YELLOW)
	pen.box(ox + 12, ox + 12.5, oy + 6, oy + 6.5, 0, 6, RED, RED, mix(RED, 0.75))
	pen.box(ox + 14, ox + 14.5, oy + 6, oy + 6.5, 0, 6, RED, RED, mix(RED, 0.75))
	pen.box(ox + 11.8, ox + 14.7, oy + 6, oy + 6.5, 6, 6.6, RED, RED, mix(RED, 0.75))


def forecourt(pen: Pen) -> None:
	ox, oy = 32, 16
	for y0 in (6, 16):
		pen.box(ox + 7, ox + 9, oy + y0, oy + y0 + 4, 0, 1, mix(STEEL, 1.1), STEEL, mix(STEEL, 0.75))
		pen.box(ox + 7.3, ox + 8.7, oy + y0 + 0.7, oy + y0 + 1.7, 1, 5, WHITE, RED, mix(RED, 0.75))
		pen.box(ox + 7.3, ox + 8.7, oy + y0 + 2.3, oy + y0 + 3.3, 1, 5, WHITE, RED, mix(RED, 0.75))
	for x0, y0 in ((4, 5), (4, 20), (12, 5), (12, 20)):
		pen.box(ox + x0, ox + x0 + 0.7, oy + y0, oy + y0 + 0.7, 0, 10, STEEL, STEEL, mix(STEEL, 0.75))
	pen.box(ox + 3, ox + 13.5, oy + 3, oy + 23, 10, 12, WHITE, RED, mix(RED, 0.75))
	pen.box(ox + 3, ox + 13, oy + 24.5, oy + 30.5, 0, 9, ROOF, WHITE, mix(WHITE, 0.78))
	pen.polygon([(ox + 4, oy + 30.5, 1), (ox + 12, oy + 30.5, 1), (ox + 12, oy + 30.5, 6), (ox + 4, oy + 30.5, 6)], GLASS)
	band_left(pen, ox + 3, ox + 13, oy + 30.5, 7, 9, RED)
	band_right(pen, ox + 13, oy + 24.5, oy + 30.5, 7, 9, mix(RED, 0.8))
	pen.box(ox + 14.2, ox + 15, oy + 2, oy + 2.8, 0, 14, STEEL, STEEL, mix(STEEL, 0.75))
	board(pen, ox + 13, ox + 15.8, oy + 2.8, 13, 21, RED)
	band_left(pen, ox + 13, ox + 15.8, oy + 2.8, 16, 17.5, YELLOW)


SCHOOL_FORECOURT = Mockup(
	"store_school_forecourt",
	prompt=PROMPT.format(subject="a village school and a filling station", content="""Two buildings side by side:
- On the left, a long two storey red brick village school with tall white-framed windows, a red tiled pitched roof and a small white bell tower on the ridge. Beside it on the right, a schoolyard: a sand pit, a gray play area with yellow markings and a red climbing frame.
- On the right, a filling station: a wide flat white canopy with a red edge on thin posts over two islands of red fuel pumps, a small white shop with a glass front and a red stripe at the front, and a tall red and yellow price sign on a pole."""),
	layers=spread(school_town, [(1, 1), (1, 2)]) | spread(forecourt, [(2, 1), (2, 2)]),
	ours=[(1, 1), (1, 2), (2, 1), (2, 2)],
	style="clothingfactory/gemini_picked.png",
)


# Scene 3: the city restaurant (game 1x2) in the back row and the village shop at the front.

def restaurant(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.box(ox + 2, ox + 20, oy + 4, oy + 11, 0, 11, ROOF, PLASTER, mix(PLASTER, 0.78))
	for x in (4, 8, 15, 18):
		pen.polygon([(ox + x, oy + 11, 2), (ox + x + 1.8, oy + 11, 2), (ox + x + 1.8, oy + 11, 7), (ox + x, oy + 11, 7)], WARM)
	pen.polygon([(ox + 11.2, oy + 11, 0), (ox + 13.6, oy + 11, 0), (ox + 13.6, oy + 11, 7), (ox + 11.2, oy + 11, 7)], WOOD)
	windows_right(pen, ox + 20, oy + 4, oy + 11, [2], WARM, 5)
	pen.gable(ox + 2, ox + 20, oy + 4, oy + 11, 11, 4, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(PLASTER, 0.85))
	board(pen, ox + 10, ox + 15, oy + 11.6, 8, 11, WHITE)
	on_left(pen, ox + 12.4, oy + 11.6, 9.5, [(dx * 0.5, dz * 0.5) for dx, dz in FORK], WINDOW)
	on_left(pen, ox + 12.4, oy + 11.6, 9.5, [(dx * 0.5, dz * 0.5) for dx, dz in KNIFE], WINDOW)
	pen.floor(ox + 21, ox + 30, oy + 3, oy + 13, 0.2, mix(SAND, 0.9))
	for x0 in (21, 29.4):
		pen.box(ox + x0, ox + x0 + 0.6, oy + 3, oy + 13, 0, 2, WOOD, WOOD, mix(WOOD, 0.75))
	for cx, cy in ((23.5, 6), (27, 6), (25, 10.5)):
		umbrella(pen, ox + cx, oy + cy)


def village_shop(pen: Pen) -> None:
	ox, oy = 32, 32
	pen.box(ox + 2, ox + 11, oy + 2, oy + 11, 0, 12, ROOF, PLASTER, mix(PLASTER, 0.78))
	pen.polygon([(ox + 3, oy + 11, 1), (ox + 9, oy + 11, 1), (ox + 9, oy + 11, 5.5), (ox + 3, oy + 11, 5.5)], GLASS)
	awning_left(pen, ox + 2.5, ox + 10.5, oy + 11, 6.5, GREEN)
	windows_left(pen, ox + 2, ox + 11, oy + 11, [8.5], WINDOW, 2.5)
	windows_right(pen, ox + 11, oy + 2, oy + 11, [2, 8.5], WINDOW, 2.5)
	pen.gable(ox + 2, ox + 11, oy + 2, oy + 11, 12, 5, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(PLASTER, 0.85))
	umbrella(pen, ox + 5, oy + 13.5)
	pen.box(ox + 13, ox + 14.5, oy + 5, oy + 7, 0, 5, WHITE, RED, mix(RED, 0.75))
	pen.box(ox + 12.6, ox + 14.9, oy + 4.6, oy + 7.4, 0, 0.6, STEEL, STEEL, mix(STEEL, 0.75))


RESTAURANT_VILLAGE = Mockup(
	"store_restaurant_village",
	prompt=PROMPT.format(subject="a restaurant and a village shop", content="""- At the back, a restaurant: a long and narrow cream plastered building, no wider than the mockup's with a red tiled pitched roof, warm lit windows, a wooden door, and a small white sign with a plain fork and knife picture, no letters. To its right, a terrace on wooden decking with a low wooden railing and three tables under red and white parasols.
- At the front, a village shop: a small two storey cream house with a red tiled roof, a shop window under a green awning on the ground floor, one table under a red and white parasol in front, and a single red fuel pump at its side."""),
	layers=spread(restaurant, [(1, 1), (2, 1)]) | spread(village_shop, [(2, 2)]),
	ours=[(1, 1), (2, 1), (2, 2)],
	style="clothingfactory/gemini_picked.png",
)


# Scene 4: the town café with a terrace, the only store in its scene. It replaced the SHOPS diner so its guests have seats.

def cafe(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.box(ox + 2, ox + 14, oy + 2, oy + 8, 0, 10, ROOF, WHITE, mix(WHITE, 0.78))
	for x in (3.5, 6.5, 11, 12.5):
		pen.polygon([(ox + x, oy + 8, 2), (ox + x + 1.5, oy + 8, 2), (ox + x + 1.5, oy + 8, 6), (ox + x, oy + 8, 6)], WARM)
	pen.polygon([(ox + 8.5, oy + 8, 0), (ox + 10.2, oy + 8, 0), (ox + 10.2, oy + 8, 6), (ox + 8.5, oy + 8, 6)], WOOD)
	band_left(pen, ox + 2, ox + 14, oy + 8, 7.5, 9, RED)
	band_right(pen, ox + 14, oy + 2, oy + 8, 7.5, 9, mix(RED, 0.8))
	windows_right(pen, ox + 14, oy + 2, oy + 8, [2], WARM, 4)
	board(pen, ox + 5, ox + 10, oy + 5, 10, 15, RED)
	on_left(pen, ox + 7.3, oy + 5, 12.5, CUP, WHITE)
	on_left(pen, ox + 7.3, oy + 5, 12.5, CUP_HANDLE, WHITE)
	pen.floor(ox + 1.5, ox + 15, oy + 9.5, oy + 15, 0.2, mix(STONE, 0.85))
	for cx in (3.5, 8.25, 13):
		for dx, dy in ((-1.3, 1.3), (1.3, -1.3), (1.3, 1.3)):
			pen.box(ox + cx + dx - 0.4, ox + cx + dx + 0.4, oy + 12 + dy - 0.4, oy + 12 + dy + 0.4, 0, 1.2, WOOD, WOOD, mix(WOOD, 0.75))
		umbrella(pen, ox + cx, oy + 12, 1.6)


CAFE = Mockup(
	"store_cafe",
	prompt=PROMPT.format(subject="a small town café", content="""A small café on one tile:
- At the back, a one storey café with white walls, a flat gray roof, a red stripe along the top of the walls, warm lit windows, a wooden door, and a red roof sign with a white coffee cup.
- In front of it, a terrace of light paving with three small round white tables in a row, each under a small red and white parasol, with three small wooden chairs round each table."""),
	layers=spread(cafe, [(1, 1)]),
	ours=[(1, 1)],
	style="store_restaurant_village/gemini_picked.png",
)


# Scenes 5 to 9: the 2x2 city looks and the clinic.

def supermarket(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 21, oy + 30, 0.1, ASPHALT)
	floor_lines(pen, ox + 3, ox + 29, oy + 21.5, oy + 24.5, 3)
	floor_lines(pen, ox + 3, ox + 29, oy + 26.5, oy + 29.5, 3)
	pen.box(ox + 2, ox + 25, oy + 2, oy + 19, 0, 13, ROOF, WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 2, ox + 25, oy + 19, 10, 13, GREEN)
	band_right(pen, ox + 25, oy + 2, oy + 19, 10, 13, mix(GREEN, 0.8))
	pen.polygon([(ox + 8, oy + 19, 0), (ox + 17, oy + 19, 0), (ox + 17, oy + 19, 7), (ox + 8, oy + 19, 7)], GLASS)
	pen.box(ox + 25, ox + 30, oy + 10, oy + 18, 0, 8, ROOF, mix(WHITE, 0.9), mix(WHITE, 0.72))
	pen.box(ox + 26, ox + 30, oy + 3, oy + 8, 0, 4, STEEL, STEEL, mix(STEEL, 0.75))
	board(pen, ox + 9, ox + 17, oy + 11, 13, 20, WHITE)
	on_left(pen, ox + 13, oy + 11, 16.3, OCTAGON, RED)
	on_left(pen, ox + 13, oy + 11, 16.3, LEAF, GREEN)


def department_store(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.box(ox + 2, ox + 30, oy + 2, oy + 30, 0, 30, ROOF, STONE, mix(STONE, 0.78))
	windows_left(pen, ox + 2, ox + 30, oy + 30, [10, 17, 24])
	windows_right(pen, ox + 30, oy + 2, oy + 30, [10, 17, 24])
	band_left(pen, ox + 3, ox + 29, oy + 30, 1, 6.5, GLASS)
	band_right(pen, ox + 30, oy + 3, oy + 29, 1, 6.5, mix(GLASS, 0.85))
	awning_left(pen, ox + 2.5, ox + 29.5, oy + 30, 8, RED)
	awning_right(pen, ox + 30, oy + 2.5, oy + 29.5, 8, RED)
	for x0, y0 in ((6, 6), (22, 8), (8, 22)):
		pen.box(ox + x0, ox + x0 + 3, oy + y0, oy + y0 + 3, 30, 32.5, STEEL, STEEL, mix(STEEL, 0.75))
	board(pen, ox + 10, ox + 22, oy + 18, 30, 38, WHITE)
	on_left(pen, ox + 16, oy + 18, 33.6, [(dx * 1.3, dz * 1.3) for dx, dz in BAG], ORANGE)
	on_left(pen, ox + 16, oy + 18, 33.6, [(dx * 1.3, dz * 1.3) for dx, dz in HANDLE], ORANGE)


def school_city(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 14, ox + 30, oy + 14, oy + 30, 0.1, TRACK)
	pen.floor(ox + 15.5, ox + 28.5, oy + 15.5, oy + 28.5, 0.2, FIELD)
	pen.floor(ox + 15.5, ox + 28.5, oy + 21.8, oy + 22.2, 0.3, LINE)
	pen.box(ox + 2, ox + 12, oy + 2, oy + 30, 0, 22, ROOF, BRICK, mix(BRICK, 0.75))
	pen.box(ox + 12, ox + 30, oy + 2, oy + 12, 0, 22, ROOF, BRICK, mix(BRICK, 0.75))
	windows_left(pen, ox + 2, ox + 12, oy + 30, [3, 10, 17], GLASS, 3.5)
	windows_right(pen, ox + 12, oy + 12, oy + 30, [3, 10, 17], GLASS, 3.5)
	windows_left(pen, ox + 12, ox + 30, oy + 12, [3, 10, 17], GLASS, 3.5)
	windows_right(pen, ox + 30, oy + 2, oy + 12, [3, 10, 17], GLASS, 3.5)
	pen.box(ox + 5, ox + 9, oy + 5, oy + 9, 22, 28, STONE, STONE, mix(STONE, 0.78))
	on_left(pen, ox + 7, oy + 9, 25, OCTAGON, WHITE)
	pen.polygon([(ox + 7, oy + 9, 25), (ox + 7.3, oy + 9, 25), (ox + 7.3, oy + 9, 27), (ox + 7, oy + 9, 27)], WINDOW)
	pen.polygon([(ox + 7, oy + 9, 25), (ox + 8.6, oy + 9, 25), (ox + 8.6, oy + 9, 25.3), (ox + 7, oy + 9, 25.3)], WINDOW)


def clinic(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 30, oy + 23, oy + 30, 0.1, ASPHALT)
	floor_lines(pen, ox + 16, ox + 29, oy + 24, oy + 29, 3)
	pen.box(ox + 2, ox + 24, oy + 2, oy + 18, 0, 16, mix(WHITE, 0.92), WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 3, ox + 23, oy + 18, 3, 6, GLASS)
	band_left(pen, ox + 3, ox + 23, oy + 18, 10, 13, GLASS)
	band_right(pen, ox + 24, oy + 3, oy + 17, 3, 6, mix(GLASS, 0.85))
	band_right(pen, ox + 24, oy + 3, oy + 17, 10, 13, mix(GLASS, 0.85))
	pen.box(ox + 24, ox + 30, oy + 3, oy + 12, 0, 10, mix(WHITE, 0.92), WHITE, mix(WHITE, 0.78))
	band_right(pen, ox + 30, oy + 4, oy + 11, 4, 7, mix(GLASS, 0.85))
	for x0 in (6, 13):
		pen.box(ox + x0, ox + x0 + 0.6, oy + 21, oy + 21.6, 0, 7, STEEL, STEEL, mix(STEEL, 0.75))
	pen.box(ox + 5, ox + 14.5, oy + 18, oy + 22, 7, 8.5, WHITE, RED, mix(RED, 0.75))
	board(pen, ox + 9, ox + 17, oy + 10, 16, 24, WHITE)
	on_left(pen, ox + 13, oy + 10, 20, CROSS, RED)


def hospital(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 17, ox + 30, oy + 17, oy + 30, 0.1, mix(STONE, 0.85))
	pen.box(ox + 2, ox + 16, oy + 16, oy + 30, 0, 12, mix(WHITE, 0.92), WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 3, ox + 15, oy + 30, 3, 6, GLASS)
	band_right(pen, ox + 16, oy + 17, oy + 29, 3, 6, mix(GLASS, 0.85))
	pen.box(ox + 16, ox + 30, oy + 2, oy + 16, 0, 16, mix(WHITE, 0.92), WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 17, ox + 29, oy + 16, 3, 6, GLASS)
	band_left(pen, ox + 17, ox + 29, oy + 16, 10, 13, GLASS)
	band_right(pen, ox + 30, oy + 3, oy + 15, 3, 6, mix(GLASS, 0.85))
	band_right(pen, ox + 30, oy + 3, oy + 15, 10, 13, mix(GLASS, 0.85))
	pen.floor(ox + 19, ox + 28, oy + 4, oy + 13, 16.1, mix(ASPHALT, 1.1))
	pen.polygon([(ox + 23.5 + 3.5 * dx / 2.5, oy + 8.5 + 3.5 * dz / 2.5, 16.2) for dx, dz in OCTAGON], YELLOW)
	pen.polygon([(ox + 23.5 + 2.6 * dx / 2.5, oy + 8.5 + 2.6 * dz / 2.5, 16.3) for dx, dz in OCTAGON], mix(ASPHALT, 1.1))
	pen.box(ox + 2, ox + 16, oy + 2, oy + 16, 0, 36, mix(WHITE, 0.92), WHITE, mix(WHITE, 0.78))
	for z in range(3, 34, 6):
		band_left(pen, ox + 3, ox + 15, oy + 16, z, z + 3, GLASS)
		band_right(pen, ox + 16, oy + 3, oy + 15, z, z + 3, mix(GLASS, 0.85))
	board(pen, ox + 5, ox + 13, oy + 10, 36, 44, WHITE)
	on_left(pen, ox + 9, oy + 10, 40, CROSS, RED)
	pen.box(ox + 5, ox + 13, oy + 30, oy + 31.5, 6, 7.5, WHITE, RED, mix(RED, 0.75))


def university(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 2, ox + 21, oy + 17, oy + 30, 0.1, FIELD)
	pen.floor(ox + 12, ox + 16, oy + 17, oy + 30, 0.2, STONE)
	pen.floor(ox + 2, ox + 21, oy + 23, oy + 25, 0.2, STONE)
	pen.box(ox + 2, ox + 30, oy + 2, oy + 14, 0, 22, ROOF, PLASTER, mix(PLASTER, 0.78))
	windows_left(pen, ox + 2, ox + 10, oy + 14, [3, 10, 17], WINDOW, 4)
	windows_left(pen, ox + 18, ox + 30, oy + 14, [3, 10, 17], WINDOW, 4)
	windows_right(pen, ox + 30, oy + 2, oy + 14, [3, 10, 17], WINDOW, 4)
	pen.box(ox + 10, ox + 18, oy + 14, oy + 17, 15, 16.5, WHITE, WHITE, mix(WHITE, 0.78))
	for x0 in (10.5, 12.5, 14.5, 16.5):
		pen.box(ox + x0, ox + x0 + 1, oy + 15.5, oy + 16.5, 0, 15, WHITE, WHITE, mix(WHITE, 0.75))
	pen.polygon([(ox + 10, oy + 17, 16.5), (ox + 18, oy + 17, 16.5), (ox + 14, oy + 17, 21)], WHITE)
	pen.cylinder(ox + 14, oy + 8, 3, 22, 30, COPPER, mix(COPPER, 1.1))
	pen.box(ox + 22, ox + 30, oy + 16, oy + 30, 0, 14, ROOF, WHITE, mix(WHITE, 0.78))
	band_left(pen, ox + 23, ox + 29, oy + 30, 2, 6, GLASS)
	band_left(pen, ox + 23, ox + 29, oy + 30, 8, 12, GLASS)
	band_right(pen, ox + 30, oy + 17, oy + 29, 2, 6, mix(GLASS, 0.85))
	band_right(pen, ox + 30, oy + 17, oy + 29, 8, 12, mix(GLASS, 0.85))
	for cx, cy in ((6, 20), (7, 28)):
		pen.cylinder(ox + cx, oy + cy, 1.5, 0, 5, GREEN, mix(GREEN, 1.15))


TWO_BY_TWO = [(1, 1), (2, 1), (1, 2), (2, 2)]
SUPERMARKET = Mockup(
	"store_supermarket", spread(supermarket, TWO_BY_TWO),
	PROMPT.format(subject="a supermarket", content="A supermarket: a large low white hall with a flat gray roof, a green band along the top of the walls, a wide glass entrance at the front left, a loading bay on the right, a shelter for shopping trolleys, and a roof sign with a big red apple. In front, an empty car park of dark asphalt with white bay lines."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)
DEPARTMENT_STORE = Mockup(
	"store_department", spread(department_store, TWO_BY_TWO),
	PROMPT.format(subject="a department store", content="A department store: a big four storey building with cream stone walls, rows of dark windows, large display windows along the ground floor under red awnings, a flat gray roof with a few air conditioning units, and a white roof sign showing an orange shopping bag."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)
SCHOOL_CITY = Mockup(
	"store_school_city", spread(school_city, TWO_BY_TWO),
	PROMPT.format(subject="a city school", content="A large city school: an L-shaped three storey red brick building with rows of big white-framed windows and a flat gray roof, a small stone clock tower with a white clock face on the roof, and a sports field in the corner of the L, green grass inside a red running track with a white line across the middle."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)
CLINIC = Mockup(
	"store_clinic", spread(clinic, TWO_BY_TWO),
	PROMPT.format(subject="a town clinic", content="A town clinic: a two storey white building with long bands of windows and a flat roof, a lower one storey wing on the right, a red and white canopy over the entrance at the front, a white roof sign with a red cross, and a small car park of dark asphalt with white bay lines in front."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)
HOSPITAL = Mockup(
	"store_hospital", spread(hospital, TWO_BY_TWO),
	PROMPT.format(subject="a city hospital", content="A city hospital: a tall six storey white tower with long bands of windows and a white sign with a red cross on its roof, a three storey white wing on the right with a helicopter landing pad on its roof (a dark square with a yellow circle), a lower white wing in front on the left with a red canopy over the main entrance, and a light paved forecourt."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)

UNIVERSITY = Mockup(
	"store_university", spread(university, TWO_BY_TWO),
	PROMPT.format(subject="a city university", content="A city university: a long three storey main building of cream stone across the back with rows of tall windows and a flat gray roof, a white portico of four columns under a triangular pediment at the middle of its front, and a pale green copper dome on the roof above it. On the right, a modern two storey wing of white walls and long glass bands runs to the front. In front on the left, a green lawn crossed by light paved paths, with two round trees."),
	TWO_BY_TWO, "clothingfactory/gemini_picked.png",
)

# Scenes 11 and 12: the restaurant's deck redressed over its own cut sprites 0 and 1, parasols folded for a plain
# restaurant and open for one that draws visitors (docs/design/restaurant-attractions.md Map). terrace_sprites.py keeps
# sprite 1's building pixels and takes only the deck from the picture.

RESTAURANT_SHEET = Path(__file__).resolve().parent.parent.parent / "art/store_restaurant_village/store_restaurant_village_sprites.png"
# Sprite 1's open parasols and the pole pixels under them, which the guide drops for the new dressing.
PARASOL_SLOTS = (10, 14, 163)
# Where the restaurant scene put the tables, in scene world units on tile (2, 1). Jgrpp's restaurant seats sit there.
TERRACE_TABLES = ((39.5, 22.0), (43.0, 22.0), (41.0, 26.5))
FLOWERS = ((236, 72, 120), YELLOW, RED, (240, 140, 190))


def restaurant_cell(index: int) -> Image.Image:
	"""A cut restaurant sprite as RGBA, sprite 1 without its parasols."""
	sheet = Image.open(RESTAURANT_SHEET)
	palette = np.array(sheet.getpalette()[:768], np.uint8).reshape(256, 3)
	cell = building_cells(np.asarray(sheet))[index]
	opaque = (cell != 0) & ~np.isin(cell, PARASOL_SLOTS)
	return Image.fromarray(np.dstack([palette[cell], np.where(opaque, 255, 0).astype(np.uint8)]), "RGBA")


def paste_cell(image: Image.Image, index: int, tile: tuple[int, int]) -> None:
	"""Pastes a sprite where the art_sprites cut takes its tile's cell from."""
	cell = restaurant_cell(index)
	left, top = corner(*tile)
	image.alpha_composite(cell, (left, top + GROUND_H - cell.height))


def restaurant_end(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	paste_cell(image, 0, (1, 1))


def terrace_base(pen: Pen, image: Image.Image) -> None:
	"""The deck and wall behind sprite 1's parasols, then sprite 1 without them, then each table and its two chairs."""
	pen.floor(36, 46, 19, 29, 0.2, (140, 108, 64))
	pen.box(18, 36, 20, 27, 0, 11, ROOF, PLASTER, (184, 160, 120))
	windows_right(pen, 36, 20, 27, [2], WARM, 5)
	paste_cell(image, 1, (2, 1))
	for cx, cy in TERRACE_TABLES:
		for dx, dy in ((-1.4, 1.4), (1.4, -1.4)):
			pen.box(cx + dx - 0.45, cx + dx + 0.45, cy + dy - 0.45, cy + dy + 0.45, 0, 1.4, WOOD, WOOD, mix(WOOD, 0.75))
		pen.box(cx - 0.8, cx + 0.8, cy - 0.8, cy + 0.8, 0, 2, WHITE, mix(WHITE, 0.9), mix(WHITE, 0.75))


def terrace_plain(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	pen = Pen(draw, ox, oy)
	terrace_base(pen, image)
	for cx, cy in TERRACE_TABLES:
		pen.box(cx - 0.15, cx + 0.15, cy - 0.15, cy + 0.15, 2, 8, STEEL, STEEL, STEEL)
		pen.box(cx - 0.55, cx + 0.55, cy - 0.55, cy + 0.55, 3.5, 7.5, RED, RED, mix(RED, 0.75))
		pen.box(cx - 0.55, cx + 0.55, cy - 0.55, cy + 0.55, 5, 6, WHITE, WHITE, mix(WHITE, 0.75))


def terrace_planters(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	"""The flower boxes along the back and right railings alone, which the terrace cut also reads as a mask."""
	pen = Pen(draw, ox, oy)
	for n, wx in enumerate(range(38, 45, 2)):
		pen.box(wx, wx + 1.6, 19.2, 20.2, 0, 1.6, WOOD, WOOD, mix(WOOD, 0.75))
		pen.box(wx, wx + 1.6, 19.2, 20.2, 1.6, 2.6, FLOWERS[n % 4], FLOWERS[n % 4], mix(FLOWERS[n % 4], 0.75))
	for n, wy in enumerate(range(21, 28, 2)):
		pen.box(44.6, 45.6, wy, wy + 1.6, 0, 1.6, WOOD, WOOD, mix(WOOD, 0.75))
		pen.box(44.6, 45.6, wy, wy + 1.6, 1.6, 2.6, FLOWERS[(n + 2) % 4], FLOWERS[(n + 2) % 4], mix(FLOWERS[(n + 2) % 4], 0.75))


def terrace_open(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	pen = Pen(draw, ox, oy)
	terrace_base(pen, image)
	terrace_planters(draw, image, ox, oy)
	posts = ((36.6, 19.4), (45.6, 19.4), (45.6, 28.6))
	for x, y in posts:
		pen.box(x - 0.25, x + 0.25, y - 0.25, y + 0.25, 0, 8, WOOD, WOOD, mix(WOOD, 0.75))
	for (x0, y0), (x1, y1) in zip(posts, posts[1:]):
		for step in range(1, 6):
			t = step / 6
			x, y = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t
			z = 8 - 1.2 * 4 * t * (1 - t)
			pen.box(x - 0.25, x + 0.25, y - 0.25, y + 0.25, z - 0.5, z, WARM, (252, 220, 120), WARM)
	for (cx, cy), canopy in zip(TERRACE_TABLES, (YELLOW, RED, ORANGE)):
		pen.box(cx - 0.15, cx + 0.15, cy - 0.15, cy + 0.15, 2, 5, STEEL, STEEL, STEEL)
		pen.polygon([(cx + 2.2 * dx / 2.5, cy + 2.2 * dz / 2.5, 5.5) for dx, dz in OCTAGON], canopy)
		pen.polygon([(cx + 0.8 * dx / 2.5, cy + 0.8 * dz / 2.5, 5.6) for dx, dz in OCTAGON], WHITE)


TERRACE_CONTENT = """- At the back left, the end of a long cream plastered restaurant with a red tiled pitched roof and warm lit windows, drawn exactly as in the first image.
- To its right, a terrace on brown wooden decking with a low wooden railing along its back and right edges, and three small round white tables, each with two small wooden chairs, one on each side."""
RESTAURANT_TERRACE_PLAIN = Mockup(
	"store_restaurant_terrace_plain",
	prompt=PROMPT.format(subject="a restaurant terrace before opening", content=TERRACE_CONTENT + """
- Over each table stands a closed parasol, folded down tight around its pole: a slim upright bundle of red and white striped cloth, like a furled umbrella. No open canopy anywhere."""),
	layers={(1, 1): restaurant_end, (2, 1): terrace_plain},
	ours=[(2, 1)],
	style="store_restaurant_village/gemini_picked.png",
)
RESTAURANT_TERRACE_OPEN = Mockup(
	"store_restaurant_terrace_open",
	prompt=PROMPT.format(subject="a busy restaurant terrace", content=TERRACE_CONTENT + """
- Over the tables, three open round parasols in bright colours: a yellow one at the back, a red one on the right and an orange one at the front, each with a white centre.
- Wooden flower boxes full of pink, red and yellow flowers along the railing.
- A string of small warm yellow lights in a slight sag along the back and right railings, hung from three thin wooden posts at the deck's corners."""),
	layers={(1, 1): restaurant_end, (2, 1): terrace_open},
	ours=[(2, 1)],
	style="store_restaurant_village/gemini_picked.png",
)

MOCKUPS = [SHOPS, SCHOOL_FORECOURT, RESTAURANT_VILLAGE, CAFE, SUPERMARKET, DEPARTMENT_STORE, SCHOOL_CITY, CLINIC, HOSPITAL, UNIVERSITY,
	RESTAURANT_TERRACE_PLAIN, RESTAURANT_TERRACE_OPEN]
