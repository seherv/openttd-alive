# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Look previews for the city quarter tiles: one sampler scene holding all six kinds, drawn once per look.

`uv run quarters.py guide` writes each look's mockup, `OPENROUTER_KEY_FILE=<file> uv run quarters.py draw <look> <count>
<work dir>` has Gemini redraw it at 2K, and `uv run quarters.py preview <work dir>` lays every picture on OpenGFX grass at 1x and 2x.
Everything goes to art/quarters/<look>/. Kinds by tile: warehouse (0,0)-(1,0), old works (3,0)-(4,1), run-down row
(0,2)-(2,2), backyards (0,3)-(2,3), allotments (5,2)-(6,3), sports field (4,4)-(5,5).
"""
import sys
from collections.abc import Callable
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import gemini_api
import gemini_cut
import mockup_kit
from mockup_kit import Colour, box, cylinder, gable, gable_y, mix, polygon

ART = Path(__file__).resolve().parent.parent.parent / "art"
OUT = ART / "quarters"
SIZE = (424, 240)
ORIGIN = (198, 24)
COLUMNS, ROWS = 7, 6
SCALE = 8
STYLE = "store_school_city/gemini_picked.png"

BRICK = (164, 76, 54)
SOOT_BRICK = (120, 62, 50)
PLASTER = (206, 184, 140)
CONCRETE = (176, 174, 166)
SLATE = (96, 98, 110)
TILE_ROOF = (164, 68, 48)
ROOF = (128, 128, 132)
STEEL = (196, 198, 200)
WINDOW = (52, 54, 60)
GLASS = (168, 190, 182)
WOOD = (150, 104, 60)
STONE = (150, 144, 128)
ASPHALT = (92, 92, 96)
SOIL = (110, 76, 48)
CROP = (70, 120, 50)
HEDGE = (52, 100, 48)
GRAVEL = (196, 188, 160)
FIELD = (70, 150, 60)
TURF = (60, 176, 70)
TRACK = (176, 84, 60)
LINE = (236, 236, 228)
TRAMPOLINE = (40, 40, 44)


def at(wx: float, wy: float, wz: float) -> tuple[float, float]:
	return ORIGIN[0] + (wx - wy) * 2, ORIGIN[1] + (wx + wy) - wz


# The kit's shapes look up at() from their module, so the sampler's wider canvas takes its own origin.
mockup_kit.at = at

Draw = ImageDraw.ImageDraw


def floor(draw: Draw, x0: float, x1: float, y0: float, y1: float, z: float, fill: Colour) -> None:
	polygon(draw, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], fill)


def wall_left(draw: Draw, x0: float, x1: float, y: float, z0: float, z1: float, fill: Colour) -> None:
	"""A flat patch on a wall facing left, such as a door or window."""
	polygon(draw, [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)], fill)


def wall_right(draw: Draw, x: float, y0: float, y1: float, z0: float, z1: float, fill: Colour) -> None:
	polygon(draw, [(x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1)], fill)


def walls(draw: Draw, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, wall: Colour, top: Colour) -> None:
	box(draw, x0, x1, y0, y1, z0, z1, top, wall, mix(wall, 0.75))


def fence_x(draw: Draw, x0: float, x1: float, y: float, height: float, fill: Colour) -> None:
	box(draw, x0, x1, y - 0.3, y, 0, height, fill, fill, mix(fill, 0.75))


def fence_y(draw: Draw, x: float, y0: float, y1: float, height: float, fill: Colour) -> None:
	box(draw, x - 0.3, x, y0, y1, 0, height, fill, fill, mix(fill, 0.75))


def hut(draw: Draw, x: float, y: float, fill: Colour, roof: Colour) -> None:
	walls(draw, x, x + 3.5, y, y + 3.5, 0, 3.5, fill, roof)
	gable(draw, x - 0.3, x + 3.8, y - 0.3, y + 3.8, 3.5, 1.8, roof, mix(roof, 0.75), mix(fill, 0.75))
	wall_left(draw, x + 1.2, x + 2.3, y + 3.5, 0, 2.6, mix(fill, 0.55))


def windows(draw: Draw, x0: float, x1: float, y: float, floors: list[float], fill: Colour = WINDOW, height: float = 2.6) -> None:
	x = x0 + 1.5
	while x + 1.4 <= x1 - 1:
		for z in floors:
			wall_left(draw, x, x + 1.4, y, z, z + height, fill)
		x += 3.5


# The warehouse, two tiles along x at the back left.

def brick_shed(draw: Draw) -> None:
	floor(draw, 1, 31, 13, 16, 0.1, STONE)
	walls(draw, 2, 30, 3, 13, 0, 9, BRICK, SLATE)
	gable(draw, 1.6, 30.4, 2.6, 13.4, 9, 4, SLATE, mix(SLATE, 0.75), mix(BRICK, 0.75))
	for x in (4, 10.5, 17, 23.5):
		wall_left(draw, x, x + 3, 13, 0, 6, WOOD)
	box(draw, 30, 31.5, 7.5, 8.5, 11, 11.8, WOOD, WOOD, mix(WOOD, 0.75))


def steel_hall(draw: Draw) -> None:
	floor(draw, 1, 31, 13.5, 16, 0.1, ASPHALT)
	walls(draw, 1, 31, 2, 12, 0, 10, STEEL, mix(STEEL, 0.85))
	box(draw, 2, 30, 12, 13.5, 0, 1.6, CONCRETE, CONCRETE, mix(CONCRETE, 0.75))
	for x in (4, 10.5, 17, 23.5):
		wall_left(draw, x, x + 3.5, 12, 1.6, 7, mix(STEEL, 0.7))


def concrete_store(draw: Draw) -> None:
	floor(draw, 1, 31, 13, 16, 0.1, ASPHALT)
	walls(draw, 2, 30, 3, 13, 0, 11, CONCRETE, mix(CONCRETE, 0.8))
	box(draw, 2, 30, 3, 13, 11, 11.8, CONCRETE, mix(CONCRETE, 0.95), mix(CONCRETE, 0.72))
	for x in (4, 10.5, 17, 23.5):
		wall_left(draw, x, x + 3.5, 13, 0, 5.5, mix(ROOF, 0.6))


# The old works, a 2x2 at the back right.

def brick_works(draw: Draw) -> None:
	ox = 48
	floor(draw, ox, ox + 32, 28, 32, 0.1, STONE)
	walls(draw, ox + 2, ox + 24, 4, 28, 0, 10, BRICK, ROOF)
	for k in range(4):
		y0 = 4 + 6 * k
		polygon(draw, [(ox + 2, y0, 14), (ox + 24, y0, 14), (ox + 24, y0 + 6, 10), (ox + 2, y0 + 6, 10)], SLATE)
		polygon(draw, [(ox + 24, y0, 10), (ox + 24, y0, 14), (ox + 24, y0 + 6, 10)], mix(BRICK, 0.75))
	for x in range(4, 22, 4):
		wall_left(draw, ox + x, ox + x + 2, 28, 2, 8, GLASS)
	walls(draw, ox + 25, ox + 31, 14, 26, 0, 7, BRICK, ROOF)
	gable_y(draw, ox + 24.7, ox + 31.3, 14, 26, 7, 3, SLATE, mix(SLATE, 0.75), BRICK)
	walls(draw, ox + 26, ox + 30, 4, 8, 0, 3, BRICK, ROOF)
	cylinder(draw, ox + 28, 6, 1.6, 3, 46, BRICK, mix(BRICK, 0.4))


def concrete_plant(draw: Draw) -> None:
	ox = 48
	floor(draw, ox, ox + 32, 28, 32, 0.1, ASPHALT)
	for cx in (6, 13):
		cylinder(draw, ox + cx, 9, 3.4, 0, 30, CONCRETE, mix(CONCRETE, 0.8))
	walls(draw, ox + 8, ox + 30, 16, 28, 0, 10, mix(STEEL, 0.85), ROOF)
	polygon(draw, [(ox + 15, 10, 26), (ox + 15, 12, 26), (ox + 20, 18, 10), (ox + 20, 16, 10)], mix(STEEL, 0.6))
	cylinder(draw, ox + 27, 6, 0.9, 0, 40, STEEL, mix(STEEL, 0.5))


# The run-down row, three tiles along x seen from the back, with the yards in front of it.

ROW_HEIGHTS = (14, 16, 13)


def brick_row(draw: Draw, wall: Colour, roof: Colour) -> None:
	for i, height in enumerate(ROW_HEIGHTS):
		x0, x1 = 16 * i + (1 if i == 0 else 0), 16 * i + (15 if i == 2 else 16)
		walls(draw, x0, x1, 35, 46, 0, height, wall, roof)
		gable(draw, x0, x1, 34.6, 46.4, height, 6, roof, mix(roof, 0.75), mix(wall, 0.75))
		windows(draw, x0, x1, 46, [2.5, 8])
		wall_left(draw, x0 + 9, x0 + 11, 46, 0, 4.5, WOOD)
		box(draw, x0 + 3, x0 + 4.5, 39.8, 41.2, height + 3, height + 8, wall, wall, mix(wall, 0.75))


def slab_block(draw: Draw) -> None:
	walls(draw, 1, 47, 34, 46, 0, 28, CONCRETE, mix(CONCRETE, 0.8))
	windows(draw, 1, 47, 46, [2, 7.5, 13, 18.5, 24], WINDOW, 2.4)
	for x in range(4, 46, 8):
		wall_left(draw, x, x + 0.3, 46, 0, 28, mix(CONCRETE, 0.6))


def yard_fences(draw: Draw, fill: Colour, height: float) -> None:
	for i in range(3):
		fence_y(draw, 16 * i + 0.4, 48, 64, height, fill)
	fence_y(draw, 47.6, 48, 64, height, fill)
	fence_x(draw, 0.4, 47.6, 63.6, height, fill)


def brick_yards(draw: Draw) -> None:
	yard_fences(draw, WOOD, 2.2)
	hut(draw, 2, 58, WOOD, SLATE)
	for x in (5, 13):
		box(draw, x, x + 0.4, 51, 51.4, 0, 6, WOOD, WOOD, WOOD)
	for y in (51, 54.5, 58):
		floor(draw, 18, 30, y, y + 2.2, 0.15, SOIL)
		floor(draw, 18.5, 29.5, y + 0.7, y + 1.5, 0.3, CROP)
	cylinder(draw, 30, 61, 0.9, 0, 2.2, WOOD, mix(WOOD, 0.6))
	floor(draw, 33, 46, 48.5, 54, 0.15, STONE)
	box(draw, 37, 40, 51, 52, 0, 1.4, WOOD, WOOD, mix(WOOD, 0.75))
	cylinder(draw, 42, 59, 0.6, 0, 4, WOOD, WOOD)
	cylinder(draw, 42, 59, 2.6, 4, 7, CROP, mix(CROP, 1.2))


def modern_yards(draw: Draw) -> None:
	yard_fences(draw, mix(WOOD, 1.1), 2.2)
	walls(draw, 2, 6, 58, 62, 0, 4, (120, 132, 110), ROOF)
	for y in (51, 54.5, 58):
		floor(draw, 18, 30, y, y + 2.2, 0.15, SOIL)
		floor(draw, 18.5, 29.5, y + 0.7, y + 1.5, 0.3, CROP)
	floor(draw, 33, 46, 48.5, 52, 0.15, STONE)
	cylinder(draw, 40, 58, 2.4, 0, 1.6, TRAMPOLINE, TRAMPOLINE)


def garage_yards(draw: Draw) -> None:
	for i in range(3):
		fence_y(draw, 16 * i + 0.4, 48, 64, 1.5, CONCRETE)
	fence_x(draw, 0.4, 32, 63.6, 1.5, CONCRETE)
	floor(draw, 16.5, 32, 48.5, 63, 0.15, mix(CONCRETE, 0.85))
	walls(draw, 33, 47.5, 55, 63, 0, 6, CONCRETE, mix(CONCRETE, 0.8))
	for x in (34, 38.8, 43.6):
		wall_left(draw, x, x + 3.6, 63, 0, 4.5, mix(STEEL, 0.7))
	box(draw, 6, 12, 55, 55.4, 0, 3.5, mix(STEEL, 0.5), mix(STEEL, 0.5), mix(STEEL, 0.4))
	for x in (20, 23, 26):
		cylinder(draw, x, 52, 1, 0, 2.6, (60, 90, 60), mix((60, 90, 60), 0.8))


# The allotments, four tiles at the right.

def allotments(draw: Draw, hut_fill: Colour, hut_roof: Colour, border: Callable[[Draw], None], extra: Callable[[Draw], None]) -> None:
	for tx in (80, 96):
		for ty in (32, 48):
			floor(draw, tx + 0.5, tx + 15.5, ty + 0.5, ty + 15.5, 0.1, GRAVEL)
			for bx, by in ((1, 1), (8.5, 1), (1, 8.5), (8.5, 8.5)):
				floor(draw, tx + bx, tx + bx + 6.5, ty + by, ty + by + 6.5, 0.15, SOIL)
				for row in range(3):
					floor(draw, tx + bx + 0.5, tx + bx + 6, ty + by + 1 + 2 * row, ty + by + 1.8 + 2 * row, 0.3, CROP)
			hut(draw, tx + 1.5, ty + 1.5, hut_fill, hut_roof)
	extra(draw)
	border(draw)


def hedges(draw: Draw) -> None:
	box(draw, 80, 112, 63.2, 64, 0, 2.5, HEDGE, HEDGE, mix(HEDGE, 0.75))
	box(draw, 111.2, 112, 32, 64, 0, 2.5, HEDGE, HEDGE, mix(HEDGE, 0.75))


def wire(draw: Draw) -> None:
	fence_x(draw, 80, 112, 64, 2.5, mix(STEEL, 0.6))
	fence_y(draw, 112, 32, 64, 2.5, mix(STEEL, 0.6))


def greenhouse(draw: Draw) -> None:
	box(draw, 106, 110.5, 57, 62, 0, 3.5, GLASS, GLASS, mix(GLASS, 0.8))


def polytunnel(draw: Draw) -> None:
	gable(draw, 100, 110.5, 57, 62, 1, 2.5, (220, 220, 210), (190, 190, 180), (205, 205, 196))


# The sports field, a 2x2 at the front.

def pitch(draw: Draw, turf: Colour, x0: float = 65, x1: float = 95, y0: float = 70, y1: float = 93) -> None:
	floor(draw, x0, x1, y0, y1, 0.15, turf)
	for a, b, c, d in ((x0, x1, y0, y0 + 0.4), (x0, x1, y1 - 0.4, y1), (x0, x0 + 0.4, y0, y1), (x1 - 0.4, x1, y0, y1), (79.8, 80.2, y0, y1)):
		floor(draw, a, b, c, d, 0.25, LINE)
	middle = (y0 + y1) / 2
	for x in (x0 + 0.2, x1 - 0.8):
		box(draw, x, x + 0.6, middle - 2, middle + 2, 0, 2.4, LINE, LINE, mix(LINE, 0.8))


def floodlight(draw: Draw, x: float, y: float) -> None:
	cylinder(draw, x, y, 0.4, 0, 22, STEEL, STEEL)
	box(draw, x - 1, x + 1, y - 0.4, y + 0.4, 22, 24, LINE, LINE, mix(LINE, 0.8))


def grass_ground(draw: Draw) -> None:
	pitch(draw, FIELD)
	walls(draw, 70, 90, 65, 68.5, 0, 4, WOOD, WOOD)
	gable(draw, 69.6, 90.4, 64.6, 68.9, 4, 2, SLATE, mix(SLATE, 0.75), mix(WOOD, 0.75))
	fence_x(draw, 64.5, 95.5, 95.5, 1.5, WOOD)
	fence_y(draw, 95.5, 64.5, 95.5, 1.5, WOOD)


def turf_ground(draw: Draw) -> None:
	pitch(draw, TURF)
	walls(draw, 66, 75, 64.5, 69, 0, 5, PLASTER, ROOF)
	for x, y in ((64.8, 69), (95.2, 69), (64.8, 94.8), (95.2, 94.8)):
		floodlight(draw, x, y)
	fence_x(draw, 64.5, 95.5, 95.5, 4, mix(STEEL, 0.6))
	fence_y(draw, 95.5, 64.5, 95.5, 4, mix(STEEL, 0.6))


def track_ground(draw: Draw) -> None:
	floor(draw, 64.5, 95.5, 68.5, 95.5, 0.1, TRACK)
	pitch(draw, FIELD, 67, 93, 71, 93)
	for step in range(3):
		walls(draw, 70, 90, 64.5 + step * 1.2, 68.5, 0, 3 - step, CONCRETE, mix(CONCRETE, 0.95))
	for x in (64.8, 95.2):
		floodlight(draw, x, 69)


LOOKS: dict[str, list[Callable[[Draw], None]]] = {
	"brick": [
		brick_shed, lambda d: brick_row(d, SOOT_BRICK, SLATE), brick_yards, brick_works,
		lambda d: allotments(d, WOOD, SLATE, hedges, lambda _: None), grass_ground,
	],
	"by_age": [
		steel_hall, lambda d: brick_row(d, PLASTER, TILE_ROOF), modern_yards, brick_works,
		lambda d: allotments(d, (150, 120, 90), TILE_ROOF, hedges, greenhouse), turf_ground,
	],
	"concrete": [
		concrete_store, slab_block, garage_yards, concrete_plant,
		lambda d: allotments(d, mix(STEEL, 0.8), mix(STEEL, 0.6), wire, polytunnel), track_ground,
	],
}

PROMPT = """Isometric pixel art of six kinds of town quarter tiles in a continental European city in 2020, drawn as town tile sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every building, yard, bed and field where it is and the same size. The second attached image is a building from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Weathered and lived in: grime, stains, patched roofs and worn paint, never clean and new.
- Flat pure blue background (#0000FF) everywhere outside the pieces below, also under and between them: no grass and no shadows on the blue. Draw ground only where named: yards, paving, beds, paths, tracks and the pitch.
- No text, letters or numbers anywhere. No people, no vehicles.

Six separate pieces, from the back:
{pieces}

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at a sixth of this size, so favour big clear shapes over fine detail."""

PIECES = {
	"brick": """1. Back left, a long warehouse: an old red brick goods shed from about 1900 with a slate roof, four big wooden loading doors on its front, a hoist beam at the right gable, and a cobbled loading strip in front.
2. Back right, an old works: a red brick factory hall with a saw-tooth roof of grey slate slopes, tall windows with some panes broken, a small brick boiler house with a gable roof, a tall round brick chimney, and a cobbled yard strip in front. Disused: weeds along the walls, soot stains.
3. Middle left, the backs of three run-down worker row houses in soot-darkened red brick, two storeys and an attic, each a little different in height, with small back windows, back doors, patched slate roofs, a sagging gutter and brick chimneys.
4. In front of them, three narrow backyards behind the row houses, each fenced with old wooden fences: the first with a small wooden shed and a washing line on two posts, the second with vegetable beds and a rain barrel, the third with a paved patio, a bench and a small fruit tree.
5. Right, an allotment colony of four plots: a hedge round the outside, pale gravel paths between beds of dark soil with rows of cabbages, beans on poles and sunflowers, and a small wooden garden hut with a slate roof on each plot.
6. Front right, a sports field: a grass football pitch with white lines and two white goals, a small wooden stand with a roof along the back, and a low wooden fence round it.""",
	"by_age": """1. Back left, a long warehouse: a modern logistics hall with walls of pale grey corrugated steel and a flat roof, a raised concrete loading dock along its front with four grey roll-up doors, and an asphalt apron in front.
2. Back right, an old works from about 1900: a red brick factory hall with a saw-tooth roof of grey slate slopes, tall windows with some panes broken or boarded, a small brick boiler house with a gable roof, a tall round brick chimney, and a cobbled yard strip in front. Disused: weeds along the walls, soot stains.
3. Middle left, the backs of three run-down row houses with worn ochre and grey plaster flaking off to bare brick in places, two storeys and an attic, each a little different in height, with small back windows, back doors, a satellite dish, patched red tile roofs and chimneys.
4. In front of them, three narrow backyards behind the row houses, fenced with mixed wooden boards: the first with a green plastic garden shed and a rotary washing line, the second with vegetable beds and a rain barrel, the third with a small paved patio with plastic chairs and a round black trampoline on the lawn.
5. Right, an allotment colony of four plots: a hedge round the outside, pale gravel paths between beds of dark soil with rows of vegetables, beans on poles and flowers, a small wooden garden hut painted in a faded colour on each plot, and one small glass greenhouse.
6. Front right, a sports field: a bright green artificial turf football pitch with white lines and two white goals, four tall floodlight masts at its corners, a small one storey clubhouse with a flat roof at the back, and a tall wire fence round it.""",
	"concrete": """1. Back left, a long warehouse: a 1970s concrete storehouse with a flat roof, a row of four recessed loading bays with dark grey metal shutters, stained concrete walls, and an asphalt apron in front.
2. Back right, an old works: a disused 1970s concrete plant with two tall concrete silos streaked with rust, a slanted conveyor bridge from the silos down to a low hall of corrugated steel with a flat roof, a thin steel chimney, and an asphalt yard strip in front.
3. Middle left, a run-down 1970s prefab housing block of five storeys: grey concrete panels with dark joints and water stains, rows of small windows, a few satellite dishes, a flat roof.
4. In front of it, the yards behind the block: a cracked concrete yard with low concrete walls, a metal carpet beating rack and three green bins, and a row of three lock-up garages with metal doors.
5. Right, allotment plots: a chain-link fence round the outside, pale gravel paths between beds of dark soil with rows of vegetables, a small corrugated metal hut on each plot, and one white plastic polytunnel.
6. Front right, a sports field: a worn grass football pitch with white lines and two white goals inside a red cinder running track, three steps of concrete terraces along the back, and two tall floodlight masts.""",
}


def scene(look: str) -> Image.Image:
	image = Image.new("RGB", SIZE, mockup_kit.BLUE)
	draw = ImageDraw.Draw(image)
	for piece in LOOKS[look]:
		piece(draw)
	return image


def guide() -> None:
	for look in LOOKS:
		folder = OUT / look
		folder.mkdir(parents=True, exist_ok=True)
		scene(look).save(folder / "mockup.png")


def draw(look: str, count: int, work: Path) -> None:
	folder = OUT / look
	folder.mkdir(parents=True, exist_ok=True)
	mockup = scene(look)
	reference = mockup.resize((mockup.width * SCALE, mockup.height * SCALE), Image.NEAREST)
	style = Image.open(ART / STYLE).convert("RGB")
	prompt = PROMPT.format(pieces=PIECES[look])
	taken = [int(path.stem.split("_")[1]) for path in folder.glob("try_*.png") if path.stem.count("_") == 1]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, [reference, style], folder / f"try_{n}.png", work / "gemini_ledger.jsonl", "16:9", "2K")


def grass_canvas(work: Path) -> np.ndarray:
	"""Every sampler tile's flat OpenGFX grass, as the game draws it under a house."""
	grass = gemini_cut.opengfx_tiles(work)["grass"]
	canvas = np.zeros((SIZE[1], SIZE[0]), np.uint8)
	for x in range(COLUMNS):
		for y in range(ROWS):
			left = ORIGIN[0] + 32 * (x - y) - 32
			top = ORIGIN[1] + 16 * (x + y)
			target = canvas[top:top + grass.shape[0], left:left + grass.shape[1]]
			opaque = grass[:target.shape[0], :target.shape[1]] != 0
			target[opaque] = grass[:target.shape[0], :target.shape[1]][opaque]
	return canvas


def preview(work: Path) -> None:
	"""Each picture at game size in the game palette, on grass, at 1x and 2x, beside its mockup on the same grass."""
	palette_image = Image.open(ART / "bugfarm/bugfarm_sprites.png")
	palette = np.array(palette_image.getpalette()[:768]).reshape(-1, 3)
	slots = sorted({*gemini_cut.ART_SLOTS, *gemini_cut.GRASS_GREENS})
	ground = grass_canvas(work)
	for folder in sorted(OUT.iterdir()):
		pictures = sorted(folder.glob("try_*.png"))
		pictures = [path for path in pictures if path.stem.count("_") == 1]
		for picture in [folder / "mockup.png", *pictures]:
			source = Image.open(picture).convert("RGB")
			pitch_x, pitch_y = source.width / SIZE[0], source.height / SIZE[1]
			game = np.asarray(source).astype(float)
			if source.size != SIZE:
				game = gemini_cut.downsample(picture, (pitch_x / 2, pitch_x), (pitch_y / 2, pitch_y), (SIZE[1], SIZE[0]))
			background = gemini_cut.is_background(game)
			game_clean = gemini_cut.smooth(gemini_cut.dehalo(game, background))
			indices_flat = gemini_cut.quantise(game_clean, ~background, palette, slots)
			indices = gemini_cut.grain(indices_flat, palette, slots)
			canvas = ground.copy()
			canvas[~background] = indices[~background]
			gemini_cut.save(canvas, palette, folder / f"{picture.stem}_1x.png")
			gemini_cut.save(canvas, palette, folder / f"{picture.stem}_2x.png", 2)


def main() -> None:
	command = sys.argv[1]
	if command == "guide":
		guide()
	elif command == "draw":
		draw(sys.argv[2], int(sys.argv[3]), Path(sys.argv[4]))
	elif command == "preview":
		preview(Path(sys.argv[2]))
	else:
		raise SystemExit(f"unknown command {command}: guide, draw <look> <count> <work dir>, preview <work dir>")


if __name__ == "__main__":
	main()
