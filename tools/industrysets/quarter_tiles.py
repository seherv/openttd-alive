# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Tile art for the city quarter house types in the picked `by_age` look (docs/design/quarter-tiles.md).

Each kind group has its own guide on the tile grid. Gemini redraws it with art/quarters/by_age/try_1.png, which
shows every kind, as the style reference. The cut turns the pick into one sheet per group for houseset/.
The 1x1 variants stand on tiles of equal x + y, so none hides another and each sprite comes out whole.

  uv run quarter_tiles.py guide
  OPENROUTER_KEY_FILE=<file> uv run quarter_tiles.py draw <group> <count> <work dir> [patch]
  uv run quarter_tiles.py cut <group> <work dir>
  uv run quarter_tiles.py preview <work dir>
  uv run quarter_tiles.py facings <work dir>
  uv run quarter_tiles.py camp <group> <work dir>
  uv run quarter_tiles.py hotels <work dir> <out dir>

`draw` writes <work dir>/quarter_tiles/<group>_<n>.png. Copy the pick to art/quarters/tiles/<group>/gemini_picked.png.
`draw ... patch` redraws that pick and changes only the group's patch layers. It writes <group>_patch_<n>.png, and the
pick goes to gemini_patch.png beside it.
Then `cut` writes <group>_sprites.png and its previews beside it, and houseset/src/quarter_sheets.pnml. `preview` lays
every cut sheet out as one quarter, `facings` shows the rows, the hall and the works in all four facings, and `camp`
lays a group's four variants out as a 3x3 block beside a road, as the container homes group is built.
"""
import sys
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

import gemini_api
import gemini_cut
import mockup_kit
from mockup_kit import Colour, Pen, mix

ART = Path(__file__).resolve().parent.parent.parent / "art"
OUT = ART / "quarters" / "tiles"
HOUSESET_SHEETS = ART.parent / "houseset" / "src" / "quarter_sheets.pnml"
STYLE = ART / "quarters" / "by_age" / "try_1.png"
PALETTE_SHEET = ART / "bugfarm" / "bugfarm_sprites.png"
SCALE = 8
# OpenGFX's town houses (original house 6), the plain terrace ITL builds, as the neighbour in previews.
TOWN_HOUSE = (1446, 1447)

PLASTER_OCHRE = (200, 160, 96)
PLASTER_GREY = (170, 166, 154)
PLASTER_PALE = (214, 196, 150)
PLASTER_BEIGE = (190, 176, 150)
BRICK = (164, 76, 54)
TILE_ROOF = (164, 68, 48)
SLATE = (96, 98, 110)
ROOF = (128, 128, 132)
STEEL = (196, 198, 200)
# Mid grey, since a hall in pale steel is the brightest thing on the map.
HALL_STEEL = (146, 148, 148)
HALL_ROOF = (112, 114, 116)
CONCRETE = (176, 174, 166)
WINDOW = (52, 54, 60)
GLASS = (168, 190, 182)
WOOD = (150, 104, 60)
BOARDS = (132, 100, 70)
STONE = (150, 144, 128)
PAVING = (176, 168, 148)
ASPHALT = (92, 92, 96)
SOIL = (110, 76, 48)
CROP = (70, 120, 50)
HEDGE = (52, 100, 48)
GRAVEL = (196, 188, 160)
# Dull grey-brown about as dark as a road's edge, since a pale camp pad read as sand and outshone the roads.
CAMP_GRAVEL = (132, 126, 114)
CAMP_PAVING = (146, 144, 138)
TURF = (60, 150, 64)
LINE = (236, 236, 228)
SHED_GREEN = (96, 120, 84)
BLACK = (40, 40, 44)
WHITE = (228, 228, 222)
HUT_GREEN = (110, 140, 100)
HUT_RED = (150, 80, 64)
HUT_YELLOW = (196, 170, 96)
HUT_BROWN = (150, 120, 90)
GREY_BIN = (90, 96, 92)
GALVANISED = (178, 182, 184)
DOOR = (66, 62, 58)
# Each look has its own guide colours. Only the shapes carry over to the cut. The colours hint the look to Gemini.
CONTAINER_MIXED = [(156, 70, 52), (88, 112, 92), (184, 150, 70), (140, 144, 146)]
CONTAINER_GREY = [(168, 168, 164), (154, 156, 154)]
CONTAINER_TIMBER = [(156, 108, 64), (176, 128, 80)]

Tile = tuple[int, int]
Layer = Callable[[Pen], None]


@dataclass
class Guide:
	"""One kind group's mockup: a drawing per tile on its own canvas, the Gemini prompt, and the cells its sheet holds."""

	size: tuple[int, int]
	origin: tuple[int, int]
	layers: dict[Tile, Layer]
	# Sheet cells in order, each a name and its scene tile.
	cells: list[tuple[str, Tile]]
	pieces: str
	aspect: str = "21:9"
	# The group whose picked picture shows these pieces drawn earlier, sent as a third image so they keep their look.
	match: str = ""
	# Send that picture mirrored, which turns an SE front into an SW one with each piece in place, lit from the wrong side.
	match_mirrored: bool = False
	# Tiles redrawn since the pick: their new drawing, cut from gemini_patch.png, a redraw of gemini_picked.png that changes
	# only them, and the prompt for that redraw. The other tiles keep the drawing the pick was cut against.
	patch_layers: dict[Tile, Layer] = field(default_factory=dict)
	patch_pieces: str = ""


_origin = (0, 0)


def at(wx: float, wy: float, wz: float) -> tuple[float, float]:
	return _origin[0] + (wx - wy) * 2, _origin[1] + (wx + wy) - wz


# The kit's shapes look up at() from their module, so each guide's canvas takes its own origin.
mockup_kit.at = at


def tile_box(pen: Pen, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, wall: Colour, top: Colour) -> None:
	"""A box in tile units from the pen's tile corner, the lit wall facing left and the shaded one right."""
	pen.box(pen.x0 + x0, pen.x0 + x1, pen.y0 + y0, pen.y0 + y1, z0, z1, top, wall, mix(wall, 0.75))


def face_left(pen: Pen, x0: float, x1: float, y: float, z0: float, z1: float, fill: Colour) -> None:
	"""A flat patch such as a door or window on a wall facing left, in tile units."""
	pen.polygon([(pen.x0 + x0, pen.y0 + y, z0), (pen.x0 + x1, pen.y0 + y, z0), (pen.x0 + x1, pen.y0 + y, z1), (pen.x0 + x0, pen.y0 + y, z1)], fill)


def face_right(pen: Pen, x: float, y0: float, y1: float, z0: float, z1: float, fill: Colour) -> None:
	pen.polygon([(pen.x0 + x, pen.y0 + y0, z0), (pen.x0 + x, pen.y0 + y1, z0), (pen.x0 + x, pen.y0 + y1, z1), (pen.x0 + x, pen.y0 + y0, z1)], fill)


def ground(pen: Pen, x0: float, x1: float, y0: float, y1: float, z: float, fill: Colour) -> None:
	pen.floor(pen.x0 + x0, pen.x0 + x1, pen.y0 + y0, pen.y0 + y1, z, fill)


def back_hedge(pen: Pen) -> None:
	"""An ankle-high hedge on the tile's two back edges only, so a block of plots gets one hedge on each shared edge.
	Gemini drew every low fence prompt as head-high boards that read as a wall from the street behind."""
	tile_box(pen, 0, 16, 0, 0.6, 0, 1.2, HEDGE, HEDGE)
	tile_box(pen, 0, 0.6, 0.6, 16, 0, 1.2, HEDGE, HEDGE)


@dataclass(frozen=True)
class Frame:
	"""A building's own axes in the scene: u runs along it, v across it toward the long wall the viewer sees, the wall
	facing right when it runs along the scene's y and the one facing left when it runs along x."""

	along_x: bool
	ox: float
	oy: float

	def xy(self, u: float, v: float) -> tuple[float, float]:
		return (self.ox + u, self.oy + v) if self.along_x else (self.ox + v, self.oy + u)

	def box(self, pen: Pen, u0: float, u1: float, v0: float, v1: float, z0: float, z1: float, top: Colour, wall: Colour) -> None:
		x0, y0 = self.xy(u0, v0)
		x1, y1 = self.xy(u1, v1)
		pen.box(x0, x1, y0, y1, z0, z1, top, wall, mix(wall, 0.75))

	def floor(self, pen: Pen, u0: float, u1: float, v0: float, v1: float, z: float, fill: Colour) -> None:
		x0, y0 = self.xy(u0, v0)
		x1, y1 = self.xy(u1, v1)
		pen.floor(x0, x1, y0, y1, z, fill)

	def patch(self, pen: Pen, v: float, u0: float, u1: float, z0: float, z1: float, fill: Colour) -> None:
		"""A door, window or sign on the wall at depth v."""
		a, b = self.xy(u0, v), self.xy(u1, v)
		pen.polygon([(*a, z0), (*b, z0), (*b, z1), (*a, z1)], fill)

	def roof(self, pen: Pen, u0: float, u1: float, v0: float, v1: float, wall: float, ridge: float, end: Colour) -> None:
		"""A clay tile roof with its ridge along u."""
		if self.along_x:
			pen.gable(self.ox + u0, self.ox + u1, self.oy + v0, self.oy + v1, wall, ridge, TILE_ROOF, mix(TILE_ROOF, 0.75), end)
		else:
			pen.gable_y(self.ox + v0, self.ox + v1, self.oy + u0, self.oy + u1, wall, ridge, TILE_ROOF, mix(TILE_ROOF, 0.75), end)


@dataclass(frozen=True)
class Facing:
	"""The side of the game a row house or hall fronts, where its street is. The SE one is drawn as try_1.png draws it."""

	name: str
	along_x: bool
	front_shown: bool

	def frame(self, ox: float, oy: float) -> Frame:
		return Frame(self.along_x, ox, oy)


SE = Facing("se", False, True)
SW = Facing("sw", True, True)
NW = Facing("nw", False, False)
NE = Facing("ne", True, False)

# Run-down row houses as try_1.png draws them, with the front facing the game's south-east: door, windows and dishes on
# the wall facing right. Both ends are plain party walls, so a row joins along the scene's y, the game's x. A house
# facing SW is its mirror, and one facing NW or NE shows its back on the visible long wall instead.

ROW_DEPTH = (3, 13)


def row_house(pen: Pen, facing: Facing, wall: Colour, height: float, roof: float, floors: list[float], extras: Callable[[Pen, Frame], None]) -> None:
	frame = facing.frame(pen.x0, pen.y0)
	v0, v1 = ROW_DEPTH
	frame.box(pen, 0, 16, v0, v1, 0, height, ROOF, wall)
	frame.roof(pen, 0, 16, v0 - 0.4, v1 + 0.4, height, roof, wall)
	if facing.front_shown:
		for u in (2, 6.5, 11):
			for z in floors:
				frame.patch(pen, v1, u, u + 2, z, z + 2.6, WINDOW)
		frame.patch(pen, v1, 9, 10.6, 0, 4.4, BOARDS)
		frame.floor(pen, 0, 16, v1, v1 + 2.5, 0.1, PAVING)
	else:
		for u in (2.5, 11.5):
			for z in floors:
				frame.patch(pen, v1, u, u + 1.6, z + 0.5, z + 2.4, WINDOW)
		frame.patch(pen, v1, 7, 8, floors[-1] + 1, floors[-1] + 2.2, WINDOW)
		frame.patch(pen, v1, 5, 6.6, 0, 4.2, BOARDS)
		frame.patch(pen, v1, 14.6, 15.1, 0, height, BLACK)
		frame.floor(pen, 4.6, 7, v1, v1 + 1, 0.1, PAVING)
	frame.box(pen, 1, 2.6, 7, 8.6, height + roof - 2, height + roof + 3, wall, wall)
	extras(pen, frame)


def dish(pen: Pen, frame: Frame, u: float, z: float) -> None:
	frame.patch(pen, ROW_DEPTH[1] + 0.3, u, u + 1.4, z, z + 1.4, WHITE)


@dataclass(frozen=True)
class RowHouse:
	"""One row house variant, drawn the same from every side so it reads as one house, with its dishes on the front."""

	wall: Colour
	height: float
	roof: float
	floors: tuple[float, ...]
	both_sides: Callable[[Pen, Frame], None]
	front_only: Callable[[Pen, Frame], None]

	def layer(self, facing: Facing) -> Layer:
		def draw(pen: Pen) -> None:
			def extras(p: Pen, frame: Frame) -> None:
				self.both_sides(p, frame)
				if facing.front_shown:
					self.front_only(p, frame)
			row_house(pen, facing, self.wall, self.height, self.roof, list(self.floors), extras)
		return draw


def dormer(pen: Pen, frame: Frame) -> None:
	frame.box(pen, 6, 9, 9.5, 11, 14, 17.5, ROOF, PLASTER_PALE)
	frame.patch(pen, 11, 6.8, 8.2, 14.5, 16.8, WINDOW)
	frame.patch(pen, ROW_DEPTH[1], 11.5, 14, 4, 6.5, BRICK)


def nothing(pen: Pen, frame: Frame) -> None:
	pass


# The grey row as the first pictures drew it, hardly taller than the two storey ones, before its redraw at three storeys.
GREY_ROW_FIRST = RowHouse(PLASTER_GREY, 16, 5, (2, 7, 12), nothing, lambda p, f: dish(p, f, 12.5, 14.6))

ROW_HOUSES = [
	RowHouse(PLASTER_OCHRE, 13, 6, (2, 7.5), lambda p, f: f.patch(p, ROW_DEPTH[1], 1, 4, 0.5, 3, BRICK), lambda p, f: dish(p, f, 4.5, 10.5)),
	RowHouse(PLASTER_GREY, 20, 5, (2, 8, 14), nothing, lambda p, f: dish(p, f, 12.5, 18)),
	RowHouse(PLASTER_PALE, 14, 6, (2, 7.5), dormer, nothing),
	RowHouse(PLASTER_BEIGE, 15, 5.5, (2, 8), lambda p, f: f.patch(p, ROW_DEPTH[1], 2, 4, 2, 4.6, BOARDS), lambda p, f: dish(p, f, 7, 11.5)),
]


# Backyards: flat plots behind houses, low enough to hide nothing behind them. The lawn is the base set's grass.

def yard_shed(pen: Pen) -> None:
	back_hedge(pen)
	tile_box(pen, 1.5, 5.5, 1.5, 5, 0, 4, SHED_GREEN, mix(SHED_GREEN, 0.85))
	tile_box(pen, 9.8, 10.2, 9.8, 10.2, 0, 5.5, STEEL, STEEL)
	pen.polygon([(pen.x0 + 7.5 + dx, pen.y0 + 10 + dy, 5.5) for dx, dy in ((0, -2.5), (2.5, -5), (5, -2.5), (2.5, 0))], mix(WHITE, 0.9))
	ground(pen, 3, 7, 11, 15, 0.15, PAVING)


def yard_beds(pen: Pen) -> None:
	back_hedge(pen)
	for y in (2, 5.5, 9):
		ground(pen, 2, 12, y, y + 2.4, 0.15, SOIL)
		ground(pen, 2.5, 11.5, y + 0.8, y + 1.6, 0.3, CROP)
	pen.cylinder(pen.x0 + 13.5, pen.y0 + 3, 1, 0, 2.4, mix(SHED_GREEN, 0.7), mix(SHED_GREEN, 0.6))
	tile_box(pen, 12.5, 15, 10, 12.5, 0, 2, WOOD, WOOD)


def yard_trampoline(pen: Pen) -> None:
	back_hedge(pen)
	ground(pen, 1, 7, 9, 15, 0.15, PAVING)
	tile_box(pen, 3, 5, 11, 13, 0, 1.4, WHITE, WHITE)
	for x, y in ((1.8, 11.5), (5.5, 13.5)):
		tile_box(pen, x, x + 1, y, y + 1, 0, 1.6, WHITE, WHITE)
	pen.cylinder(pen.x0 + 10.5, pen.y0 + 5.5, 3, 0, 1.6, BLACK, BLACK)


def yard_patio(pen: Pen) -> None:
	back_hedge(pen)
	ground(pen, 6, 15, 6, 15, 0.15, PAVING)
	tile_box(pen, 9, 12, 9, 11.5, 0, 1.4, WOOD, WOOD)
	tile_box(pen, 10.3, 10.7, 10, 10.4, 1.4, 5, STEEL, STEEL)
	pen.polygon([(pen.x0 + 10.5 + dx, pen.y0 + 10.2 + dy, 5) for dx, dy in ((-2, 0), (0, -2), (2, 0), (0, 2))], (168, 72, 56))
	for x in (1.5, 3.2):
		tile_box(pen, x, x + 1.4, 1.5, 3, 0, 2.4, GREY_BIN, GREY_BIN)
	for y in (6, 9, 12):
		ground(pen, 1, 4, y, y + 2, 0.2, (150, 120, 80))


# Allotment plots: gravel paths, beds of dark soil, a painted hut or a greenhouse, a low hedge on the back edges.

def plot_beds(pen: Pen, spots: list[tuple[float, float]]) -> None:
	ground(pen, 0.5, 15.5, 0.5, 15.5, 0.1, GRAVEL)
	for bx, by in spots:
		ground(pen, bx, bx + 6, by, by + 6, 0.15, SOIL)
		for row in range(3):
			ground(pen, bx + 0.5, bx + 5.5, by + 0.8 + 2 * row, by + 1.6 + 2 * row, 0.3, CROP)


def plot_hut(pen: Pen, x: float, y: float, fill: Colour) -> None:
	tile_box(pen, x, x + 4, y, y + 3.5, 0, 3.5, fill, fill)
	pen.gable(pen.x0 + x - 0.3, pen.x0 + x + 4.3, pen.y0 + y - 0.3, pen.y0 + y + 3.8, 3.5, 1.8, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(fill, 0.75))
	face_left(pen, x + 1.4, x + 2.6, y + 3.5, 0, 2.6, mix(fill, 0.55))


def plot_hedge(pen: Pen) -> None:
	tile_box(pen, 0, 16, 0, 0.8, 0, 2.5, HEDGE, HEDGE)
	tile_box(pen, 0, 0.8, 0.8, 16, 0, 2.5, HEDGE, HEDGE)


def plot_0(pen: Pen) -> None:
	plot_beds(pen, [(8.5, 1.5), (1.5, 8.5), (8.5, 8.5)])
	plot_hut(pen, 1.5, 1.5, HUT_GREEN)
	plot_hedge(pen)


def plot_1(pen: Pen) -> None:
	plot_beds(pen, [(1.5, 1.5), (1.5, 8.5), (8.5, 8.5)])
	tile_box(pen, 9, 14.5, 2, 6.5, 0, 3.5, GLASS, mix(GLASS, 0.9))
	plot_hedge(pen)


def plot_2(pen: Pen) -> None:
	plot_beds(pen, [(1.5, 1.5), (8.5, 8.5), (1.5, 8.5)])
	plot_hut(pen, 9, 2, HUT_RED)
	for x in (10, 12, 14):
		tile_box(pen, x, x + 0.4, 10, 10.4, 0, 4, WOOD, WOOD)
	plot_hedge(pen)


def plot_3(pen: Pen) -> None:
	plot_beds(pen, [(1.5, 1.5), (8.5, 1.5), (8.5, 8.5)])
	plot_hut(pen, 1.5, 9, HUT_YELLOW)
	pen.cylinder(pen.x0 + 6.5, pen.y0 + 13.5, 0.9, 0, 2.2, WOOD, mix(WOOD, 0.6))
	plot_hedge(pen)


# Container homes: emergency housing a town puts up when a company bulldozes homes, one camp across the tiles. Rows of
# stacked containers run the full tile edge to edge, so tiles side by side join along the rows, with a gravel pad
# under all of it. Variants differ in rows, stack height and orientation, never more than two high.

CONTAINER_LENGTH = ((0.3, 7.8), (8.2, 15.7))
CONTAINER_DEPTH = 4.5
CONTAINER_HEIGHT = 4.8
BACK_ROW, FRONT_ROW = 1.0, 11.0


def end_patch(pen: Pen, frame: Frame, u: float, v0: float, v1: float, z0: float, z1: float, fill: Colour) -> None:
	"""A door on the container end that faces the viewer, at u along the row."""
	a, b = frame.xy(u, v0), frame.xy(u, v1)
	pen.polygon([(*a, z0), (*b, z0), (*b, z1), (*a, z1)], fill)


def container_row(pen: Pen, frame: Frame, v0: float, levels: tuple[int, int], colours: list[Colour], seed: int) -> None:
	"""One row of two container slots along u, each stacked 1 or 2 high, with windows and a door on the long wall."""
	v1 = v0 + CONTAINER_DEPTH
	for slot, (u0, u1) in enumerate(CONTAINER_LENGTH):
		for level in range(levels[slot]):
			z0 = level * 5
			colour = colours[(seed + 2 * level + slot) % len(colours)]
			frame.box(pen, u0, u1, v0, v1, z0, z0 + CONTAINER_HEIGHT, mix(colour, 1.08), colour)
			door_first = (seed + slot + level) % 2 == 0
			door_u = u0 + 1.0 if door_first else u1 - 2.4
			window_u = u1 - 3.0 if door_first else u0 + 1.2
			frame.patch(pen, v1, door_u, door_u + 1.4, z0 + 0.2, z0 + 4.0, DOOR)
			frame.patch(pen, v1, window_u, window_u + 1.8, z0 + 1.6, z0 + 3.4, WINDOW)
			if slot == 1:
				end_patch(pen, frame, u1, v0 + 0.8, v1 - 0.8, z0 + 0.3, z0 + 4.2, mix(colour, 0.5))


def walkway(pen: Pen, frame: Frame, v: float, u0: float, u1: float) -> None:
	"""A galvanised walkway along the upper row's long wall, with a railing on its outer edge."""
	width = 1.6
	frame.box(pen, u0, u1, v, v + width, 4.6, 5.0, GALVANISED, GALVANISED)
	rail_v = v + width - 0.5
	post_u = u0
	while post_u < u1 - 0.4:
		frame.box(pen, post_u, post_u + 0.5, rail_v, rail_v + 0.5, 5.0, 6.8, GALVANISED, GALVANISED)
		post_u += 2.7
	frame.box(pen, u0, u1, rail_v, rail_v + 0.5, 6.4, 6.9, GALVANISED, GALVANISED)


def stairs(pen: Pen, frame: Frame, v: float, u: float) -> None:
	"""Three steel steps up to a walkway whose outer edge is at v."""
	for k in range(3):
		step_v = v + 1.2 * (2 - k)
		frame.box(pen, u, u + 2, step_v, step_v + 1.2, 0, 1.6 * (k + 1), GALVANISED, mix(GALVANISED, 0.9))


def washing_line(pen: Pen, frame: Frame, u0: float, u1: float, v: float, cloth: list[Colour]) -> None:
	for u in (u0, u1):
		frame.box(pen, u, u + 0.5, v, v + 0.5, 0, 4, GALVANISED, GALVANISED)
	span = (u1 - u0) / (len(cloth) + 1)
	for k, colour in enumerate(cloth):
		start = u0 + span * (k + 0.6)
		frame.patch(pen, v + 0.2, start, start + 1.4, 1.6, 3.6, colour)


def bench(pen: Pen, frame: Frame, u: float, v: float) -> None:
	frame.box(pen, u, u + 3, v, v + 0.9, 0.9, 1.3, WOOD, WOOD)
	for leg in (u + 0.2, u + 2.5):
		frame.box(pen, leg, leg + 0.4, v, v + 0.9, 0, 0.9, BLACK, BLACK)


def container_camp(pen: Pen, frame: Frame, back: tuple[int, int], front: tuple[int, int], colours: list[Colour], seed: int,
		stair_u: float, extras: Callable[[Pen, Frame], None]) -> None:
	frame.floor(pen, 0, 16, 0, 16, 0.1, CAMP_GRAVEL)
	frame.floor(pen, 0, 16, BACK_ROW + CONTAINER_DEPTH, FRONT_ROW, 0.15, CAMP_PAVING)
	container_row(pen, frame, BACK_ROW, back, colours, seed)
	back_edge = BACK_ROW + CONTAINER_DEPTH
	upper = [slot for slot, count in enumerate(back) if count == 2]
	if upper:
		walkway(pen, frame, back_edge, CONTAINER_LENGTH[upper[0]][0], CONTAINER_LENGTH[upper[-1]][1])
		stairs(pen, frame, back_edge + 1.6, stair_u)
	extras(pen, frame)
	container_row(pen, frame, FRONT_ROW, front, colours, seed + 1)


def nothing_extra(pen: Pen, frame: Frame) -> None:
	pass


def camp_bench(pen: Pen, frame: Frame) -> None:
	bench(pen, frame, 10, 9.2)


def camp_washing(pen: Pen, frame: Frame) -> None:
	washing_line(pen, frame, 9, 15, 8.8, [WHITE, HUT_RED, WHITE])


def camp_both(pen: Pen, frame: Frame) -> None:
	bench(pen, frame, 11, 9.2)
	washing_line(pen, frame, 5, 9.5, 8.8, [WHITE, HUT_YELLOW])


def container_variants(colours: list[Colour]) -> list[Layer]:
	"""Four camp tiles in one look's guide colours: two rows of 2x2 stacks, a stack and a low row, a camp turned to run
	along y, and a half-stacked one."""
	def v0(pen: Pen) -> None:
		container_camp(pen, Frame(True, pen.x0, pen.y0), (2, 2), (2, 2), colours, 0, 3, camp_bench)

	def v1(pen: Pen) -> None:
		container_camp(pen, Frame(True, pen.x0, pen.y0), (2, 2), (1, 1), colours, 1, 3, camp_washing)

	def v2(pen: Pen) -> None:
		container_camp(pen, Frame(False, pen.x0, pen.y0), (2, 2), (2, 1), colours, 2, 10, camp_bench)

	def v3(pen: Pen) -> None:
		container_camp(pen, Frame(True, pen.x0, pen.y0), (2, 1), (1, 2), colours, 3, 3, camp_both)

	return [v0, v1, v2, v3]


# The big kinds, turned as try_1.png draws them. The works (2x2) has its own guide. The warehouse runs two tiles along
# the scene's y, the game's 2x1, with the sports field (2x2) at its right.

WORKS_AT = (0, 0)
WAREHOUSE_AT = (0, 32)
PITCH_AT = (32, 0)


def broad_gable_y(pen: Pen, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
	"""A pitched roof with its ridge along y over several tile columns, each tile drawing only the part above it, so the
	cut gives every tile its own share. Its gable end faces left."""
	xm = (x0 + x1) / 2

	def z(x: float) -> float:
		return wall + ridge * (1 - abs(x - xm) / (xm - x0))

	cy0, cy1 = max(y0, pen.y0), min(y1, pen.y1)
	if cy0 >= cy1:
		return
	for a, b, fill in ((x0, xm, lit), (xm, x1, shade)):
		ca, cb = max(a, pen.x0), min(b, pen.x1)
		if ca < cb:
			mockup_kit.polygon(pen.draw, [(ca, cy0, z(ca)), (cb, cy0, z(cb)), (cb, cy1, z(cb)), (ca, cy1, z(ca))], fill)
	ca, cb = max(x0, pen.x0), min(x1, pen.x1)
	if cy1 == y1 and ca < cb:
		top = [(xm, y1, z(xm))] if ca < xm < cb else []
		mockup_kit.polygon(pen.draw, [(ca, y1, wall), (cb, y1, wall), (cb, y1, z(cb)), *top, (ca, y1, z(ca))], end)


def broad_gable_x(pen: Pen, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
	"""broad_gable_y turned: the ridge along x over several tile rows, its gable end facing right."""
	ym = (y0 + y1) / 2

	def z(y: float) -> float:
		return wall + ridge * (1 - abs(y - ym) / (ym - y0))

	cx0, cx1 = max(x0, pen.x0), min(x1, pen.x1)
	if cx0 >= cx1:
		return
	for a, b, fill in ((y0, ym, shade), (ym, y1, lit)):
		ca, cb = max(a, pen.y0), min(b, pen.y1)
		if ca < cb:
			mockup_kit.polygon(pen.draw, [(cx0, ca, z(ca)), (cx1, ca, z(ca)), (cx1, cb, z(cb)), (cx0, cb, z(cb))], fill)
	ca, cb = max(y0, pen.y0), min(y1, pen.y1)
	if cx1 == x1 and ca < cb:
		top = [(x1, ym, z(ym))] if ca < ym < cb else []
		mockup_kit.polygon(pen.draw, [(x1, ca, wall), (x1, cb, wall), (x1, cb, z(cb)), *top, (x1, ca, z(ca))], end)


@dataclass(frozen=True)
class WorksTurn:
	"""The works drawn in its SW layout, its front with the arched gable and cobbles toward +y, then turned within its
	2x2 square to front another side. SE is its mirror, NE half a turn, NW both."""

	facing: Facing
	ox: float
	oy: float

	def xy(self, x: float, y: float) -> tuple[float, float]:
		name = self.facing.name
		if name == "se":
			x, y = y, x
		elif name == "ne":
			x, y = 32 - x, 32 - y
		elif name == "nw":
			x, y = 32 - y, 32 - x
		return self.ox + x, self.oy + y

	def rect(self, x0: float, x1: float, y0: float, y1: float) -> tuple[float, float, float, float]:
		ax, ay = self.xy(x0, y0)
		bx, by = self.xy(x1, y1)
		return min(ax, bx), max(ax, bx), min(ay, by), max(ay, by)

	@property
	def ridge_along_x(self) -> bool:
		return self.facing.name in ("se", "nw")

	def box(self, pen: Pen, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, top: Colour, wall: Colour) -> None:
		a, b, c, d = self.rect(x0, x1, y0, y1)
		pen.box(a, b, c, d, z0, z1, top, wall, mix(wall, 0.75))

	def patch(self, pen: Pen, points: list[tuple[float, float, float]], fill: Colour) -> None:
		pen.polygon([(*self.xy(x, y), z) for x, y, z in points], fill)


def works(facing: Facing) -> Layer:
	"""The old works fronting facing. One that fronts NE or NW shows its plain rear gable and back wall."""
	turn = WorksTurn(facing, *WORKS_AT)

	def boiler_house(pen: Pen) -> None:
		turn.box(pen, 27, 31, 15, 27, 0, 6, ROOF, BRICK)
		a, b, c, d = turn.rect(26.7, 31.3, 15, 27)
		if turn.ridge_along_x:
			pen.gable(a, b, c, d, 6, 2.5, SLATE, mix(SLATE, 0.75), BRICK)
		else:
			pen.gable_y(a, b, c, d, 6, 2.5, SLATE, mix(SLATE, 0.75), BRICK)

	def draw(pen: Pen) -> None:
		if facing.front_shown:
			a, b, c, d = turn.rect(0, 32, 27, 32)
			pen.floor(a, b, c, d, 0.1, STONE)
		else:
			# Behind the hall on a rear view, so it goes first.
			boiler_house(pen)
		turn.box(pen, 2, 26, 2, 26, 0, 10, ROOF, BRICK)
		# One broad roof, since a saw-tooth of four small gables read as grey noise at game size.
		a, b, c, d = turn.rect(1.4, 26.6, 2, 26)
		gable = broad_gable_x if turn.ridge_along_x else broad_gable_y
		gable(pen, a, b, c, d, 10, 8, SLATE, mix(SLATE, 0.75), BRICK)
		if facing.front_shown:
			for x in (4, 9, 16, 21):
				turn.patch(pen, [(x, 26, 2), (x + 3, 26, 2), (x + 3, 26, 8), (x, 26, 8)], GLASS)
		else:
			# The rear gable, seen where the front's arches would be, and the back wall along the other visible side.
			for x in (8, 18):
				turn.patch(pen, [(x, 2, 5.5), (x + 2, 2, 5.5), (x + 2, 2, 8), (x, 2, 8)], WINDOW)
			turn.patch(pen, [(13, 2, 0), (15, 2, 0), (15, 2, 4), (13, 2, 4)], mix(STEEL, 0.6))
			for y in (6, 12, 18):
				turn.patch(pen, [(2, y, 5.5), (2, y + 2, 5.5), (2, y + 2, 8), (2, y, 8)], WINDOW)
		if facing.front_shown:
			boiler_house(pen)
		pen.cylinder(*turn.xy(29, 6), 1.6, 0, 46, BRICK, mix(BRICK, 0.4))

	return draw


def hall(facing: Facing, ox: float, oy: float) -> Layer:
	"""A logistics hall two tiles long. Its loading dock and yard face its street, so a hall facing NW or NE shows its
	plain back wall."""
	frame = facing.frame(ox, oy)

	def draw(pen: Pen) -> None:
		if not facing.front_shown:
			frame.box(pen, 1, 31, 4, 14, 0, 10, HALL_ROOF, HALL_STEEL)
			frame.patch(pen, 14, 21, 22.6, 0, 4.4, mix(HALL_STEEL, 0.6))
			return
		frame.floor(pen, 1, 31, 13.5, 16, 0.1, ASPHALT)
		frame.box(pen, 1, 31, 2, 12, 0, 10, HALL_ROOF, HALL_STEEL)
		frame.box(pen, 2, 30, 12, 13.5, 0, 1.6, CONCRETE, CONCRETE)
		for u in (4, 10.5, 17.5, 24):
			frame.patch(pen, 12, u, u + 3.5, 1.6, 7, mix(HALL_STEEL, 0.7))

	return draw


def floodlight(pen: Pen, x: float, y: float) -> None:
	pen.cylinder(x, y, 0.4, 0, 22, STEEL, STEEL)
	pen.box(x - 1, x + 1, y - 0.4, y + 0.4, 22, 24, LINE, LINE, mix(LINE, 0.8))


def pitch(pen: Pen) -> None:
	ox, oy = PITCH_AT
	x0, x1, y0, y1 = ox + 1, ox + 31, oy + 6, oy + 30
	pen.floor(x0, x1, y0, y1, 0.15, TURF)
	middle = (x0 + x1) / 2
	# Lines a whole game pixel wide, since thinner ones break into dots when the cut samples them.
	for a, b, c, d in ((x0, x1, y0, y0 + 1), (x0, x1, y1 - 1, y1), (x0, x0 + 1, y0, y1), (x1 - 1, x1, y0, y1), (middle - 0.5, middle + 0.5, y0, y1)):
		pen.floor(a, b, c, d, 0.25, LINE)
	goal_y = (y0 + y1) / 2
	for x in (x0 + 0.2, x1 - 1.2):
		for y in (goal_y - 3.5, goal_y + 2.9):
			pen.box(x, x + 1, y, y + 0.6, 0, 3.6, LINE, LINE, mix(LINE, 0.8))
		pen.box(x, x + 1, goal_y - 3.5, goal_y + 3.5, 3, 3.6, LINE, LINE, mix(LINE, 0.8))
	pen.box(ox + 2, ox + 14, oy + 0.5, oy + 5, 0, 6, ROOF, PLASTER_OCHRE, mix(PLASTER_OCHRE, 0.75))
	front = oy + 5
	pen.polygon([(ox + 9, front, 0), (ox + 11, front, 0), (ox + 11, front, 4.5), (ox + 9, front, 4.5)], SHED_GREEN)
	for x in (3.5, 6):
		pen.polygon([(ox + x, front, 2), (ox + x + 1.8, front, 2), (ox + x + 1.8, front, 4.2), (ox + x, front, 4.2)], WINDOW)
	for x, y in ((x0, y0), (x1 - 0.5, y0), (x0, y1 - 0.5), (x1 - 0.5, y1 - 0.5)):
		floodlight(pen, x + 0.2, y + 0.2)
	pen.box(ox + 0.5, ox + 31.5, oy + 31, oy + 31.4, 0, 4, mix(STEEL, 0.6), mix(STEEL, 0.6), mix(STEEL, 0.5))
	pen.box(ox + 31.1, ox + 31.5, oy + 0.5, oy + 31.4, 0, 4, mix(STEEL, 0.6), mix(STEEL, 0.6), mix(STEEL, 0.5))


def spread(building: Layer, tiles: list[Tile]) -> dict[Tile, Layer]:
	return {tile: building for tile in tiles}


# Back left, back right, front left, front right: a pair on each line of equal x + y, with a free line between the
# pairs, so no variant hides another and the guide fills a 4:3 picture.
STAGGER = [(0, 1), (1, 0), (2, 3), (3, 2)]


# The stagger seen in a mirror, so a guide matches a mirrored picture of its pieces with each piece in its place. It keeps
# STAGGER's spacing, since on a guide with room to spare Gemini drew the houses a third larger to fill the picture.
STAGGER_MIRRORED = [(1, 0), (0, 1), (3, 2), (2, 3)]


def stagger_layers(pieces: list[Layer], tiles: list[Tile] = STAGGER) -> dict[Tile, Layer]:
	return dict(zip(tiles, pieces))


def stagger_cells(name: str, tiles: list[Tile] = STAGGER) -> list[tuple[str, Tile]]:
	return [(f"{name}_{k}", tile) for k, tile in enumerate(tiles)]


PROMPT = """Isometric pixel art of {subject} in a continental European city in 2020, drawn as town tile sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every piece where it is and the same size, and draw nothing outside them. The second attached image shows a whole city quarter in the look picked for it, these kinds among them. Match its pixel art style, colours, materials, shading and level of detail, but draw only the pieces listed below.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur. Textured surfaces with slight dither and noise, never smooth flat areas.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Weathered and lived in: grime, stains, patched roofs and worn paint, never clean and new.
- Flat pure blue background (#0000FF) everywhere outside the pieces below, also under and between them: no grass, no lawn and no shadows on the blue. Draw ground only where named.
- No text, letters or numbers anywhere. No people, no vehicles.

{pieces}

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at a tenth of this size, so favour big clear shapes over fine detail."""

ROWS_TURNED = """Four separate row houses, two at the back and two in front, each standing alone with blue around it, no taller than its block in the first image. Each is the house in the same place in the third image, which shows them drawn earlier from their front: keep its plaster colour, flaking patches of bare red brick, red clay tile roof, brick chimney, storeys and wear, so it reads as the same house seen from another side."""

ROW_FRONTS = """1. Back left: two storeys, ochre plaster with a patch of bare brick by the ground floor, a white satellite dish on the front wall.
2. Back right: three storeys, grey plaster with damp stains, a satellite dish under the eaves.
3. Front left: two storeys, pale yellow plaster, a small dormer window in the roof, bare brick showing between the windows.
4. Front right: two storeys, beige plaster, one ground floor window boarded up, a satellite dish."""

GREY_TALLER = """The third image shows this same scene drawn earlier. Redraw it with every piece the same, changing only the back right house, the grey one: give it three full storeys, as tall as its block in the first image and clearly taller than the other three, with three rows of windows one above the other and its roof and chimney raised to match. Keep its grey plaster, damp stains, wear and red clay tile roof."""

ROW_BACKS = """1. Back left: two storeys, ochre plaster with a patch of bare brick by the ground floor.
2. Back right: three storeys, grey plaster with damp stains.
3. Front left: two storeys, pale yellow plaster, a small dormer window in the back of the roof, bare brick showing between the windows.
4. Front right: two storeys, beige plaster, one ground floor window boarded up."""

def first_rows(facing: Facing) -> dict[Tile, Layer]:
	"""A row group's guide as its pick was drawn and cut, with GREY_ROW_FIRST."""
	# A full redraw of these groups must drop this and their patch, or the cut pairs a new pick with a stale gemini_patch.png.
	return stagger_layers([(GREY_ROW_FIRST if house is ROW_HOUSES[1] else house).layer(facing) for house in ROW_HOUSES])


def grey_row(facing: Facing) -> dict[Tile, Layer]:
	return {STAGGER[1]: ROW_HOUSES[1].layer(facing)}


WORKS_TILES = [(0, 0), (1, 0), (0, 1), (1, 1)]


def works_cells(name: str, tiles: list[Tile] = WORKS_TILES) -> list[tuple[str, Tile]]:
	return [(f"{name}_{corner}", tile) for corner, tile in zip("news", tiles)]


# Each hall's corner in scene units, on the tiles its guide spreads it over.
HALLS_AT = {"nw": (0, 32), "sw": (16, 0), "ne": (32, 48)}

CONTAINER_TILES = """Four separate camps of emergency container homes, two at the back and two in front, each on its own square with blue around it. Each square is covered edge to edge by a flat pad of dull dark grey gravel, the grey-brown of road grit, darker than the grey containers, never pale, cream or sandy, with a narrow strip of worn grey concrete slabs a shade lighter down its middle, and carries 6 to 8 shipping-container homes in two rows that run along the square's whole width, stacked at most two high, never three, so a camp is low: no taller than its block in the first image. Each container is a plain steel box with corrugated sides, one small window cut in its long wall and a door in the long wall or the end, as a home. A galvanised steel stair climbs from the paved strip to a walkway with a railing along the upper containers' long wall. No fences, walls or gates. {look}
1. Back left: two rows of containers, both stacked two high, eight in all, a steel stair to the upper walkway, a wooden bench on the paving.
2. Back right: a back row stacked two high, a front row one high, six in all, the stair, a washing line with a few white and red cloths between two posts.
3. Front left: the two rows run the other way, from back right to front left, seen from their end walls: the row at the back stacked two high, four containers, the row in front with one stacked pair and one single, seven in all, the stair between the rows and a bench.
4. Front right: a back row with the left container stacked two high and the right one single, a front row with the left single and the right stacked two high, six in all, a washing line and a bench."""

CONTAINER_MIXED_LOOK = """Weathered freight containers in mixed colours, each in its own faded paint, all four colours in every camp: rust red, faded sage green, dull mustard yellow that never turns orange, and grey, with rust streaks, dents, dark corner posts and patched doors, each window and door a bold dark patch that reads at a glance, as if bought second hand from a port. Use no blue paint. Flat roofs of dull grey steel, a few with a roof vent."""

CONTAINER_GREY_LOOK = """Uniform modular units, all painted the same warm mid grey, the colour of dry concrete and no lighter, the kind a town buys for emergency housing: neat square windows with dark frames, matching dark charcoal doors, flat roofs of darker grey, a stripe of charcoal along the foot. Weathered: rain streaking, dust and grime, never new, never glossy and never white or pale."""

CONTAINER_TIMBER_LOOK = """Container homes clad in larch timber boards, weathered to honey brown and silver, with white window frames, dark green doors and flat roofs planted with sedum in dull green. The steel stairs and railings stay galvanised grey."""

# Hotels (docs/design/hotels.md): a guesthouse, a town hotel and a resort hotel on one guide, so they share one look.
# Towns build the first two wherever growth puts them, facing any street, so every wall the viewer sees is a front.
GASTHOF_WHITE = (206, 202, 190)
HOTEL_OCHRE = (196, 166, 112)
RESORT_CREAM = (212, 204, 180)
GERANIUM = (170, 60, 50)
CANOPY = (70, 60, 56)
# Each hotel's north corner in scene units.
RESORT_AT = (0, 32)
TOWN_HOTEL_AT = (48, 0)
GUESTHOUSE_AT = (64, 48)
# Floor lines of the town hotel and the resort above their ground floor, about 6.5 px a storey.
HOTEL_FLOORS = (7, 13.5, 20, 26.5)
RESORT_FLOORS = (7, 13.6, 20.2, 26.8, 33.4)


def plain_box(pen: Pen, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, wall: Colour, top: Colour = ROOF) -> None:
	pen.box(x0, x1, y0, y1, z0, z1, top, wall, mix(wall, 0.75))


def window_left(pen: Pen, y: float, u0: float, u1: float, z0: float, z1: float, fill: Colour = WINDOW) -> None:
	"""A window on a wall facing left, at scene depth y."""
	pen.polygon([(u0, y, z0), (u1, y, z0), (u1, y, z1), (u0, y, z1)], fill)


def window_right(pen: Pen, x: float, v0: float, v1: float, z0: float, z1: float, fill: Colour = WINDOW) -> None:
	pen.polygon([(x, v0, z0), (x, v1, z0), (x, v1, z1), (x, v0, z1)], fill)


def guesthouse(pen: Pen) -> None:
	"""A family Gasthof: plastered ground floor, timber upper floor with a balcony on both seen sides, steep tile roof."""
	ox, oy = GUESTHOUSE_AT
	pen.floor(ox + 1.5, ox + 14.5, oy + 13, oy + 15.5, 0.1, GRAVEL)
	plain_box(pen, ox + 2, ox + 14, oy + 3, oy + 13, 0, 7.5, GASTHOF_WHITE)
	plain_box(pen, ox + 2, ox + 14, oy + 3, oy + 13, 7.5, 14.5, WOOD)
	for u in (3.5, 10.5):
		window_left(pen, oy + 13, ox + u, ox + u + 2, 2, 4.8)
	window_left(pen, oy + 13, ox + 7.2, ox + 8.8, 0, 5, DOOR)
	for v in (4.5, 9):
		window_right(pen, ox + 14, oy + v, oy + v + 2, 2, 4.8)
	for u in (3.5, 7, 10.5):
		window_left(pen, oy + 13, ox + u, ox + u + 2, 10.4, 13)
	for v in (4.5, 9):
		window_right(pen, ox + 14, oy + v, oy + v + 2, 10.4, 13)
	plain_box(pen, ox + 2, ox + 14, oy + 13, oy + 14.4, 7.5, 9.5, BOARDS, BOARDS)
	plain_box(pen, ox + 14, ox + 15.4, oy + 3, oy + 14.4, 7.5, 9.5, BOARDS, BOARDS)
	window_left(pen, oy + 14.4, ox + 2.5, ox + 13.5, 8.4, 9.4, GERANIUM)
	window_right(pen, ox + 15.4, oy + 3.5, oy + 14, 8.4, 9.4, GERANIUM)
	pen.gable(ox + 1.2, ox + 15, oy + 2, oy + 14, 14.5, 7, TILE_ROOF, mix(TILE_ROOF, 0.75), WOOD)


def town_hotel(pen: Pen) -> None:
	"""A town hotel from about 1900, two tiles along the scene's x: five storeys under a slate mansard, its entrance on
	the long wall facing left and windows on the end facing right, as a corner building."""
	ox, oy = TOWN_HOTEL_AT
	plain_box(pen, ox + 1, ox + 31, oy + 2, oy + 14, 0, 7, STONE)
	plain_box(pen, ox + 1, ox + 31, oy + 2, oy + 14, 7, 33, HOTEL_OCHRE)
	plain_box(pen, ox + 0.6, ox + 31.4, oy + 1.6, oy + 14.4, 33, 34.2, STONE)
	plain_box(pen, ox + 1.6, ox + 30.4, oy + 2.6, oy + 13.4, 34.2, 39, SLATE, SLATE)
	pen.gable(ox + 1.6, ox + 30.4, oy + 2.6, oy + 13.4, 39, 3, SLATE, mix(SLATE, 0.75), SLATE)
	for u in (3, 6.5, 10, 20, 23.5, 27):
		window_left(pen, oy + 14, ox + u, ox + u + 2, 1, 5.4)
	window_left(pen, oy + 14, ox + 14, ox + 18, 0, 5.4, DOOR)
	plain_box(pen, ox + 13, ox + 19, oy + 14, oy + 16.5, 5.4, 6.2, CANOPY, CANOPY)
	for z in HOTEL_FLOORS:
		for u in (3, 6.5, 10, 13.5, 17, 20.5, 24, 27.5):
			window_left(pen, oy + 14, ox + u, ox + u + 1.8, z + 2, z + 5)
		for v in (4, 7.5, 11):
			window_right(pen, ox + 31, oy + v, oy + v + 1.8, z + 2, z + 5)
	for v in (4, 7.5, 11):
		window_right(pen, ox + 31, oy + v, oy + v + 1.8, 1, 5.4)
	for u in (4, 10, 16, 22, 27):
		window_left(pen, oy + 13.4, ox + u, ox + u + 1.6, 35, 37.6)


def resort_hotel(pen: Pen) -> None:
	"""A seaside grand hotel on a 2x2 plot: six storeys with balconies on both seen walls, a slate mansard, a taller
	middle pavilion over the entrance on the wall facing left and a terrace before it."""
	ox, oy = RESORT_AT
	pen.floor(ox + 2, ox + 30, oy + 27, oy + 31, 0.1, PAVING)
	plain_box(pen, ox + 2, ox + 30, oy + 3, oy + 27, 0, 7, STONE)
	plain_box(pen, ox + 2, ox + 30, oy + 3, oy + 27, 7, 40, RESORT_CREAM)
	plain_box(pen, ox + 1.6, ox + 30.4, oy + 2.6, oy + 27.4, 40, 41, STONE)
	plain_box(pen, ox + 2.6, ox + 29.4, oy + 3.6, oy + 26.4, 41, 47, SLATE, mix(SLATE, 0.8))
	for u in range(4, 28, 3):
		window_left(pen, oy + 27, ox + u, ox + u + 1.6, 1, 5.4)
	for v in range(5, 26, 3):
		window_right(pen, ox + 30, oy + v, oy + v + 1.6, 1, 5.4)
	for z in RESORT_FLOORS:
		for u in range(4, 28, 3):
			window_left(pen, oy + 27, ox + u, ox + u + 1.6, z + 1.6, z + 5)
		for v in range(5, 26, 3):
			window_right(pen, ox + 30, oy + v, oy + v + 1.6, z + 1.6, z + 5)
		plain_box(pen, ox + 2.4, ox + 30, oy + 27, oy + 28.4, z, z + 1, WHITE, WHITE)
		plain_box(pen, ox + 30, ox + 31.4, oy + 3.4, oy + 28.4, z, z + 1, WHITE, WHITE)
	for u in range(4, 28, 4):
		window_left(pen, oy + 26.4, ox + u, ox + u + 1.6, 42.5, 45.5)
	a, b, c, d = ox + 2.6, ox + 29.4, oy + 3.6, oy + 26.4
	broad_gable_x(pen, a, b, c, d, 47, 4, SLATE, mix(SLATE, 0.75), SLATE)
	plain_box(pen, ox + 12, ox + 20, oy + 24, oy + 29, 0, 44, RESORT_CREAM)
	for z in (*RESORT_FLOORS, 40):
		for u in (13, 15.2, 17.4):
			window_left(pen, oy + 29, ox + u, ox + u + 1.6, z + 1.6, z + 5)
	window_left(pen, oy + 29, ox + 14.4, ox + 17.6, 0, 5.4, DOOR)
	plain_box(pen, ox + 12.6, ox + 19.4, oy + 24.6, oy + 28.4, 44, 50, SLATE, mix(SLATE, 0.8))
	plain_box(pen, ox + 13.5, ox + 18.5, oy + 29, oy + 30.6, 5.4, 6.2, CANOPY, CANOPY)


HOTEL_TILES = {"guesthouse": [(4, 3)], "town_hotel": [(3, 0), (4, 0)], "resort": [(0, 2), (1, 2), (0, 3), (1, 3)]}

HOTEL_PIECES = """Three separate hotels with blue between them, each standing alone. Every wall the viewer sees is a hotel front with windows, never a blank back or end wall. No sign, lettering or name anywhere, not on the canopies, walls or roofs, and no flags.
1. Front middle, small: a family guesthouse, an alpine Gasthof. A white plastered ground floor with small windows and a plain wooden front door on the wall facing left, a dark weathered timber upper floor, a wooden balcony running along both seen walls with red geraniums in flower boxes on its rail, wooden shutters, and a steep red clay tile roof with wide overhanging eaves and a wooden gable end facing right. A narrow strip of pale gravel in front of the door.
2. Back right, long: a town hotel from about 1900 running from back left to front right, five storeys of muted ochre plaster over a ground floor of grey stone with tall windows, rows of tall windows with pale stone frames on both seen walls and a few small iron balconies, a stone cornice, and a steep dark grey slate mansard roof with a row of small dormer windows and two chimneys. Its entrance is in the middle of the long wall facing left, under a small dark canopy. The short end wall facing right has windows on every floor, as a hotel on a street corner.
3. Left, large: a seaside grand hotel of the Belle Epoque on a square plot, six storeys of cream plaster, dulled by sea air, never bright white. Long balconies with white railings run along every upper floor on both seen walls, with rows of tall windows behind them. A dark grey slate mansard roof with dormer windows. A taller middle pavilion on the wall facing left holds the entrance under a small dark canopy, with its own steeper slate roof. A paved terrace runs along that wall with a few cream parasols."""

GUIDES: dict[str, tuple[str, Guide]] = {
	"rows": ("four run-down row houses", Guide(
		(160, 120), (80, 5), first_rows(SE), stagger_cells("row"),
		"""Four separate row houses, two at the back and two in front, each standing alone with blue around it. Each is one narrow house of an old terrace, no taller than its block in the first image, in worn plaster flaking off to bare red brick in places, with a red clay tile roof whose ridge runs from front left to back right, a brick chimney at the back end of the ridge, small windows with old frames, a plain wooden door on its front wall facing right, and a strip of worn paving in front of that wall. The end wall facing left is a plain party wall with no windows, as the houses join their neighbours in a street.
1. Back left: two storeys, ochre plaster with a patch of bare brick by the ground floor, a white satellite dish on the front wall.
2. Back right: three storeys, grey plaster with damp stains, a satellite dish under the eaves.
3. Front left: two storeys, pale yellow plaster, a small dormer window in the roof, bare brick showing between the windows.
4. Front right: two storeys, beige plaster, one ground floor window boarded up, a satellite dish.""",
		"4:3", patch_layers=grey_row(SE), patch_pieces=GREY_TALLER,
	)),
	"backyards": ("four small backyards", Guide(
		(160, 120), (80, 5), stagger_layers([yard_shed, yard_beds, yard_trampoline, yard_patio]), stagger_cells("yard"),
		"""Four separate square backyards, two at the back and two in front, each on its own square with blue around it. Each has a very low clipped hedge of dark green box along its two back edges only, ankle high, about a third as high as the shed's walls, so everything in the yard shows over it from the street. No fences, walls or gates. Nothing in a yard is taller than a garden shed. The lawn is not drawn: leave blue where there is lawn, which is most of each yard.
1. Back left: a small green plastic garden shed in the back corner, a rotary washing line with some washing, a few paving slabs.
2. Back right: three long vegetable beds of dark soil with rows of plants, a green rain barrel, a wooden compost box.
3. Front left: a small paved patio in the front corner, a round black trampoline with no safety net standing on the lawn.
4. Front right: a paved patio with a wooden garden table under a red parasol, two grey wheelie bins in the back corner, a border of flower beds.""",
		"4:3",
	)),
	"allotments": ("four allotment garden plots", Guide(
		(160, 120), (80, 5), stagger_layers([plot_0, plot_1, plot_2, plot_3]), stagger_cells("plot"),
		"""Four separate square allotment garden plots, two at the back and two in front, each on its own square with blue around it. Each has pale gravel paths between beds of dark soil with rows of vegetables, and a low clipped hedge along its two back edges only.
1. Back left: a small wooden garden hut painted faded green with a red tile roof, three vegetable beds.
2. Back right: a small glass greenhouse with a white frame, three beds with lettuce and cabbages.
3. Front left: a small wooden hut painted faded red, beds, a row of bean poles, a few sunflowers.
4. Front right: a small wooden hut painted faded yellow, a rain barrel, beds with potatoes and flowers.""",
		"4:3",
	)),
	"works": ("an old works", Guide(
		(168, 112), (84, 28), spread(works(SW), WORKS_TILES), works_cells("works"),
		"""An old works from about 1900, disused but reused by small firms: a large red brick factory hall under one single broad pitched roof of dark charcoal grey slate, its one ridge running from front left to back right along the middle of the hall. Each side of the ridge is one calm, even plane of slate in neat rows with only a few darker patches: no saw-tooth, no row of gables, no skylights and no holes, unlike the works in the second image. The one tall gable end wall facing left has a row of four tall arched windows, some panes broken or boarded. A small brick boiler house with a gable roof stands at the front right, a tall round brick chimney at the back right. Weeds along the walls, soot stains, and a strip of old cobbles in front.""",
		"3:2",
	)),
	"works_se": ("an old works", Guide(
		(168, 112), (84, 28), spread(works(SE), WORKS_TILES), works_cells("works_se"),
		"""The same old works as in the third image, which shows it drawn earlier and mirrored: a large red brick factory hall under one single broad pitched roof of dark charcoal grey slate, its one ridge running from back left to front right along the middle of the hall, each side of the ridge one calm, even plane of slate. The tall gable end wall facing right has the row of four tall arched windows, some panes broken or boarded, with a strip of old cobbles in front of it. The small brick boiler house with a gable roof stands at the front left, the tall round brick chimney at the back left. Copy the hall, the windows, the brick, the chimney and the wear from the third image, but light it as the second image is lit, from the upper left: every wall facing left is the lighter one and every wall facing right, such as the arched gable, is in shade. Weeds along the walls, soot stains.""",
		"3:2", "works", True,
	)),
	"works_ne": ("an old works seen from the back", Guide(
		(168, 112), (84, 28), spread(works(NE), WORKS_TILES), works_cells("works_ne"),
		"""The same old works as in the third image, which shows it drawn earlier from its front, now seen from behind: a large red brick factory hall under one single broad pitched roof of dark charcoal grey slate, its one ridge running from front left to back right along the middle of the hall, each side of the ridge one calm, even plane of slate. Its front gable with the arched windows and the cobbles faces away from the viewer, toward the back right, and is not seen. The gable end wall facing left is its plain rear gable: bare brick with two small high windows and a small grey steel door, no arched windows. The long wall facing right is its plain back wall: brick with a row of small high windows. The tall round brick chimney stands at the front left beside the rear gable, the small brick boiler house behind the hall at the back left, mostly hidden. Keep the brick, slate, chimney and wear of the third image. Soot stains and a few weeds at the foot of the walls. Draw no ground at all: no yard, dirt, gravel, cobbles, paving or shadow under or around the works, only flat blue right up to the foot of its walls and chimney, and no reflections on the blue.""",
		"3:2", "works",
	)),
	"works_nw": ("an old works seen from the back", Guide(
		(168, 112), (84, 28), spread(works(NW), WORKS_TILES), works_cells("works_nw"),
		"""The same old works as in the third image, which shows it drawn earlier from its front and mirrored, now seen from behind: a large red brick factory hall under one single broad pitched roof of dark charcoal grey slate, its one ridge running from back left to front right along the middle of the hall, each side of the ridge one calm, even plane of slate. Its front gable with the arched windows and the cobbles faces away from the viewer, toward the back left, and is not seen. The gable end wall facing right is its plain rear gable: bare brick with two small high windows and a small grey steel door, no arched windows. The long wall facing left is its plain back wall: brick with a row of small high windows. The tall round brick chimney stands at the right beside the rear gable, the small brick boiler house behind the hall at the back right, mostly hidden. Keep the brick, slate, chimney and wear of the third image, but light it from the upper left as the second image is: every wall facing left is the lighter one, every wall facing right is in shade. Soot stains and a few weeds at the foot of the walls. Draw no ground at all: no yard, dirt, gravel, cobbles, paving or shadow under or around the works, only flat blue right up to the foot of its walls and chimney, and no reflections on the blue.""",
		"3:2", "works", True,
	)),
	"hall_pitch": ("a logistics hall and a sports field", Guide(
		(280, 120), (140, 4), spread(hall(SE, *WAREHOUSE_AT), [(0, 2), (0, 3)]) | spread(pitch, [(2, 0), (3, 0), (2, 1), (3, 1)]),
		[("warehouse_n", (0, 2)), ("warehouse_w", (0, 3)), ("pitch_n", (2, 0)), ("pitch_e", (3, 0)), ("pitch_w", (2, 1)), ("pitch_s", (3, 1))],
		"""Two separate pieces with blue between them:
1. Left, a long modern logistics hall running from front left to back right: walls of mid grey corrugated steel, dirty and streaked with rust, never pale or white, a dark grey flat roof, a raised concrete loading dock along its front wall facing right with four darker grey roll-up doors, and a strip of asphalt in front of the dock.
2. Right, a sports field: an artificial turf football pitch in dark muted green with bold white lines as thick as the floodlight masts, never thin, and two goals drawn as solid white frames with no net, four tall floodlight masts at its corners, a small one storey clubhouse at the back of the pitch with ochre plaster walls, a flat roof, a green door and two windows, and a tall wire mesh fence along its two front edges.""",
	)),
	"rows_sw": ("four run-down row houses", Guide(
		(160, 120), (80, 5), stagger_layers([house.layer(SW) for house in ROW_HOUSES], STAGGER_MIRRORED),
		stagger_cells("row_sw", STAGGER_MIRRORED),
		"""Four separate row houses, two at the back and two in front, each standing alone with blue around it, no taller than its block in the first image. The third image already shows these four houses turned the right way, each in its place: the front with the door, the windows and the satellite dishes on the long wall facing left, a strip of worn paving in front of it, the roof's ridge running from back left to front right, the brick chimney at the back left end, and a plain party wall with no windows at the end facing right. Copy each house from the third image, its shape, plaster colour, flaking patches of bare red brick, red clay tile roof, storeys, windows, door, dishes and wear, but light it as the second image is lit, from the upper left: every wall facing left, such as these fronts, is the lighter one, and every wall facing right, such as these party walls, is in shade. Keep the paving and chimney where the third image has them. Each paving strip is narrow and ends at its own house's corners, with blue between it and the roofs of the houses in front.
1. Back left: three full storeys, grey plaster with damp stains, a satellite dish under the eaves. It is taller than the third image draws it: as tall as its block in the first image, clearly taller than the other three, with three rows of windows.
2. Back right: two storeys, ochre plaster with a patch of bare brick by the ground floor, a white satellite dish on the front wall.
3. Front left: two storeys, beige plaster, one ground floor window boarded up, a satellite dish.
4. Front right: two storeys, pale yellow plaster, a small dormer window in the roof, bare brick showing between the windows.""",
		"4:3", "rows", True,
	)),
	"rows_nw": ("four run-down row houses seen from the back", Guide(
		(160, 120), (80, 5), first_rows(NW), stagger_cells("row_nw"),
		ROWS_TURNED + """ Each is seen from behind: its front with the door, the satellite dishes and the paving faces away from the viewer, toward the back left, and is not seen. The long wall facing right is its back wall: fewer and smaller rear windows at uneven heights, a small bathroom window, a narrow back door with a concrete step, a dark drainpipe running down from the gutter, no satellite dish and no paving. The roof's ridge runs from front left to back right, the brick chimney at the back right end of the ridge. The end wall facing left is a plain party wall with no windows, as the houses join their neighbours in a street.
""" + ROW_BACKS,
		"4:3", "rows", patch_layers=grey_row(NW), patch_pieces=GREY_TALLER,
	)),
	"rows_ne": ("four run-down row houses seen from the back", Guide(
		(160, 120), (80, 5), first_rows(NE), stagger_cells("row_ne"),
		ROWS_TURNED + """ Each is seen from behind: its front with the door, the satellite dishes and the paving faces away from the viewer, toward the back right, and is not seen. The long wall facing left is its back wall: fewer and smaller rear windows at uneven heights, a small bathroom window, a narrow back door with a concrete step, a dark drainpipe running down from the gutter, no satellite dish and no paving. The roof's ridge runs from back left to front right, the brick chimney at the back left end of the ridge. The end wall facing right is a plain party wall with no windows, as the houses join their neighbours in a street.
""" + ROW_BACKS,
		"4:3", "rows", patch_layers=grey_row(NE), patch_pieces=GREY_TALLER,
	)),
	"halls": ("three logistics halls", Guide(
		(224, 126), (126, -4),
		spread(hall(NW, *HALLS_AT["nw"]), [(0, 2), (0, 3)]) | spread(hall(SW, *HALLS_AT["sw"]), [(1, 0), (2, 0)])
		| spread(hall(NE, *HALLS_AT["ne"]), [(2, 3), (3, 3)]),
		[("hall_sw_n", (1, 0)), ("hall_sw_e", (2, 0)), ("hall_nw_n", (0, 2)), ("hall_nw_w", (0, 3)), ("hall_ne_n", (2, 3)), ("hall_ne_e", (3, 3))],
		"""Three separate long modern logistics halls with blue between them, each the same hall as the one at the left of the third image, which was drawn earlier: walls of mid grey corrugated steel, dirty and streaked with rust, never pale or white, and a dark grey flat roof. Ignore the sports field in the third image. Each hall has its raised concrete loading dock with roll-up doors and its asphalt yard on one long side only, the side its street is on:
1. Left, running from front left to back right: its dock is on the far long wall facing back left, away from the viewer, and is not seen. The long wall facing right toward the viewer is its plain back wall: corrugated steel with one small grey steel door, no roll-up doors, no dock and no asphalt.
2. Back right, running from back left to front right: a raised concrete loading dock along its long wall facing left, toward the viewer, with four darker grey roll-up doors, and a strip of asphalt in front of the dock.
3. Front, running from back left to front right: its dock is on the far long wall facing back right, away from the viewer, and is not seen. The long wall facing left toward the viewer is its plain back wall: corrugated steel with one small grey steel door, no roll-up doors, no dock and no asphalt.""",
		"16:9", "hall_pitch",
	)),
	"containers": ("container homes", Guide(
		(160, 120), (80, 5), stagger_layers(container_variants(CONTAINER_MIXED)), stagger_cells("container"),
		CONTAINER_TILES.format(look=CONTAINER_MIXED_LOOK),
		"4:3",
	)),
	"containers_grey": ("container homes", Guide(
		(160, 120), (80, 5), stagger_layers(container_variants(CONTAINER_GREY)), stagger_cells("container"),
		CONTAINER_TILES.format(look=CONTAINER_GREY_LOOK),
		"4:3",
	)),
	"containers_timber": ("container homes", Guide(
		(160, 120), (80, 5), stagger_layers(container_variants(CONTAINER_TIMBER)), stagger_cells("container"),
		CONTAINER_TILES.format(look=CONTAINER_TIMBER_LOOK),
		"4:3",
	)),
	"hotels": ("three hotels", Guide(
		(320, 180), (144, 24),
		spread(guesthouse, HOTEL_TILES["guesthouse"]) | spread(town_hotel, HOTEL_TILES["town_hotel"])
		| spread(resort_hotel, HOTEL_TILES["resort"]),
		[("guesthouse", (4, 3)), ("town_hotel_n", (3, 0)), ("town_hotel_e", (4, 0)), *works_cells("resort", HOTEL_TILES["resort"])],
		HOTEL_PIECES,
		"16:9",
	)),
}


def scene_layer(guide: Guide, tile: Tile, patched: bool = False) -> Image.Image:
	"""One tile's part alone on a transparent canvas, in its redrawn patch layer when patched."""
	global _origin
	_origin = guide.origin
	image = Image.new("RGBA", guide.size)
	layers = guide.layers | guide.patch_layers if patched else guide.layers
	layers[tile](Pen(ImageDraw.Draw(image), tile[0] * 16, tile[1] * 16))
	return image


def scene(guide: Guide, patched: bool = False) -> Image.Image:
	image = Image.new("RGBA", guide.size, (*mockup_kit.BLUE, 255))
	for tile in sorted(guide.layers, key=sum):
		image.alpha_composite(scene_layer(guide, tile, patched))
	return image.convert("RGB")


def half(path: Path) -> Image.Image:
	"""A reference picture at half size, enough for the look and cheaper to send."""
	picture = Image.open(path).convert("RGB")
	return picture.resize((picture.width // 2, picture.height // 2), Image.LANCZOS)


def guide_all() -> None:
	for name, (_, guide) in GUIDES.items():
		folder = OUT / name
		folder.mkdir(parents=True, exist_ok=True)
		scene(guide).save(folder / "mockup.png")
		if guide.patch_layers:
			scene(guide, True).save(folder / "mockup_patch.png")


def draw(name: str, count: int, work: Path, patch: bool = False) -> None:
	"""Gemini's redraws of a group's guide, or with patch, of its picked picture with only the patch cells changed."""
	subject, guide = GUIDES[name]
	if patch and not guide.patch_layers:
		raise SystemExit(f"{name} has no patch layers to redraw")
	mockup = scene(guide, patch)
	reference = mockup.resize((mockup.width * SCALE, mockup.height * SCALE), Image.NEAREST)
	prompt = PROMPT.format(subject=subject, pieces=guide.patch_pieces if patch else guide.pieces)
	out = work / "quarter_tiles"
	stem = f"{name}_patch" if patch else name
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{stem}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	references = [reference, half(STYLE)]
	if patch:
		references.append(half(OUT / name / "gemini_picked.png"))
	elif guide.match:
		matched = half(OUT / guide.match / "gemini_picked.png")
		references.append(ImageOps.mirror(matched) if guide.match_mirrored else matched)
	for n in range(first, first + count):
		gemini_api.redraw(prompt, references, out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", guide.aspect, "2K")


def palette() -> np.ndarray:
	return np.array(Image.open(PALETTE_SHEET).getpalette()[:768]).reshape(256, 3)


SLOTS = sorted({*gemini_cut.ART_SLOTS, *gemini_cut.GRASS_GREENS})


Grid = tuple[float, float]
# How far Gemini's drawing of a piece can reach past the guide's shape once registered, in game pixels.
REACH = 12
# How far the registration looks around a piece for its drawing, in game pixels.
SEARCH = 16


def bluish(rgb: np.ndarray) -> np.ndarray:
	"""Background and the blue seen through mesh or at soft edges, which would otherwise fall on the company colours."""
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	return gemini_cut.is_background(rgb) | (b - np.maximum(r, g) > 50)


Transform = tuple[float, float, float]


def overlap(drawn: np.ndarray, grids: tuple[Grid, Grid], mask: np.ndarray, window: np.ndarray) -> Callable[[Transform], float]:
	"""Scores a scale and offset about the mask's centre by how well the picture's drawn pixels cover the mask in the
	window."""
	ys, xs = np.nonzero(window)
	inside = mask[ys, xs]
	mask_ys, mask_xs = np.nonzero(mask)
	cy, cx = mask_ys.mean(), mask_xs.mean()
	(x0, pitch_x), (y0, pitch_y) = grids
	height, width = drawn.shape

	def score(transform: Transform) -> float:
		s, ox, oy = transform
		px = np.rint(x0 + pitch_x * (cx + (xs - cx) * s + ox)).astype(int).clip(0, width - 1)
		py = np.rint(y0 + pitch_y * (cy + (ys - cy) * s + oy)).astype(int).clip(0, height - 1)
		hit = drawn[py, px]
		return (inside & hit).sum() / (inside | hit).sum()

	return score


def search(score: Callable[[Transform], float], start: Transform, scales: np.ndarray, reach: float, step: float) -> Transform:
	"""The best scored transform among the scales and the offsets within reach of start, refined once. Warns when the
	best lies on the search's edge, where a better fit can lie beyond it."""
	_, ox0, oy0 = start
	offsets = np.arange(-reach, reach + step / 2, step)
	coarse = [(s, ox0 + dx, oy0 + dy) for s in scales for dx in offsets for dy in offsets]
	s1, ox1, oy1 = max(coarse, key=score)
	if s1 in (scales[0], scales[-1]) or max(abs(ox1 - ox0), abs(oy1 - oy0)) >= reach:
		print(f"  warning: fit on the search's edge, scale {s1:.3f}, offset ({ox1 - ox0:+.1f}, {oy1 - oy0:+.1f})")
	scale_step = scales[1] - scales[0]
	fine_scales = s1 + np.linspace(-scale_step, scale_step, 9)
	fine_offsets = np.linspace(-step, step, 9)
	fine = [(s, ox1 + dx, oy1 + dy) for s in fine_scales for dx in fine_offsets for dy in fine_offsets]
	return max(fine, key=score)


def register(drawn: np.ndarray, grids: tuple[Grid, Grid], masks: list[np.ndarray]) -> list[tuple[Grid, Grid]]:
	"""The sampling grid that lays each piece of the picture over its guide shape.

	Gemini keeps the layout but draws the whole scene up to a third larger. It scales each piece further on its own,
	from a flat plot a quarter larger to a hall half again larger. The whole scene is fitted first, then each piece near that
	fit. The other pieces are masked out of its window, so a neighbour neither helps nor hurts it.

	Args:
		drawn: The full size picture's pixels that are not background.
		grids: The block grid from fit_grid, first block centre and pitch for columns, then rows.
		masks: Each piece's guide shape at game size.

	Returns:
		grid_x and grid_y for sample, one pair per piece.
	"""
	union = np.any(masks, 0)
	scene_score = overlap(drawn, grids, union, gemini_cut.grow(union, SEARCH))
	s0, ox0, oy0 = search(scene_score, (1.0, 0.0, 0.0), np.arange(0.8, 1.3, 0.025), 12, 1)
	union_ys, union_xs = np.nonzero(union)
	(x0, pitch_x), (y0, pitch_y) = grids
	out = []
	for n, mask in enumerate(masks):
		others = np.any([other for k, other in enumerate(masks) if k != n] or [np.zeros_like(mask)], 0)
		window = gemini_cut.grow(mask, SEARCH) & ~gemini_cut.grow(others, 2)
		mask_ys, mask_xs = np.nonzero(mask)
		cy, cx = mask_ys.mean(), mask_xs.mean()
		# The scene fit restated about this piece's centre.
		start = (s0, ox0 + (union_xs.mean() - cx) * (1 - s0), oy0 + (union_ys.mean() - cy) * (1 - s0))
		s, ox, oy = search(overlap(drawn, grids, mask, window), start, s0 * np.arange(0.7, 1.81, 0.05), 16, 1)
		print(f"  drawn {s:.2f} times the guide, offset ({ox:+.1f}, {oy:+.1f})")
		out.append(((x0 + pitch_x * (cx * (1 - s) + ox), pitch_x * s), (y0 + pitch_y * (cy * (1 - s) + oy), pitch_y * s)))
	return out


def sample(source: np.ndarray, grid_x: Grid, grid_y: Grid, shape: tuple[int, int]) -> np.ndarray:
	"""gemini_cut.downsample over an already loaded picture, all blocks at once: the median of each block's 5x5 centre."""
	rows, cols = shape
	centre_x = np.rint(grid_x[0] + grid_x[1] * np.arange(cols)).astype(int)
	centre_y = np.rint(grid_y[0] + grid_y[1] * np.arange(rows)).astype(int)
	near = np.arange(-2, 3)
	px = (centre_x[:, None] + near).clip(0, source.shape[1] - 1)
	py = (centre_y[:, None] + near).clip(0, source.shape[0] - 1)
	blocks = source[py[:, None, :, None], px[None, :, None, :]]
	return np.median(blocks.reshape(rows, cols, 25, 3), 2)


def touching(drawn: np.ndarray, mask: np.ndarray) -> np.ndarray:
	"""The drawn pixels joined to the guide shape, so a stray fleck of a neighbour within reach drops out."""
	reached = drawn & mask
	while True:
		grown = gemini_cut.grow(reached) & drawn
		if (grown == reached).all():
			return reached
		reached = grown


def piece_pixels(source: np.ndarray, grids: tuple[Grid, Grid], guide: Guide, mask: np.ndarray, colours: np.ndarray) -> np.ndarray:
	"""One piece of the picture, sampled on its registered grid, in palette indices, 0 off the piece, grained like the
	game's own art."""
	raw = sample(source, *grids, (guide.size[1], guide.size[0]))
	background = bluish(raw) | ~gemini_cut.grow(mask, REACH)
	background |= ~touching(~background, mask)
	clean = gemini_cut.smooth(gemini_cut.dehalo(raw, background))
	flat = gemini_cut.quantise(clean, ~background, colours, SLOTS)
	return gemini_cut.grain(flat, colours, SLOTS)


def pieces(guide: Guide) -> list[list[Tile]]:
	"""Tiles grouped by the drawing that spans them, one group per house."""
	groups: dict[Layer, list[Tile]] = {}
	for tile, layer in guide.layers.items():
		groups.setdefault(layer, []).append(tile)
	return list(groups.values())


def tile_cell(indices: np.ndarray, mine: np.ndarray, guide: Guide, tile: Tile) -> np.ndarray:
	"""A tile's pixels in a 64 wide cell whose last row is the tile's bottom tip, nothing below its front edges."""
	left = guide.origin[0] + (tile[0] - tile[1]) * 32 - 32
	bottom = guide.origin[1] + (tile[0] + tile[1]) * 16 + gemini_cut.GROUND_H
	owned = np.where(mine, indices, 0)
	cell = np.zeros((bottom, 64), np.uint8)
	column = owned[:bottom, max(left, 0):left + 64]
	cell[:column.shape[0], max(-left, 0):max(-left, 0) + column.shape[1]] = column
	ground = cell[-gemini_cut.GROUND_H:]
	below_front = ~gemini_cut.diamond()
	below_front[:gemini_cut.GROUND_H // 2] = False
	ground[below_front] = 0
	drop_edge_slivers(cell)
	return cell[-gemini_cut.tight_height(cell):]


SLIVER_WIDTH = 3


def drop_edge_slivers(cell: np.ndarray) -> None:
	"""Clears pieces of a neighbouring tile's drawing that hang into the cell's left or right edge, a few pixels wide
	and joined to nothing wider, since a variant drawn wider than its tile leaves them beside the next one."""
	filled = cell != 0
	seen = np.zeros_like(filled)
	rows, cols = filled.shape
	for row, col in zip(*np.nonzero(filled)):
		if seen[row, col]:
			continue
		stack = [(row, col)]
		seen[row, col] = True
		members = []
		while stack:
			r, c = stack.pop()
			members.append((r, c))
			for dr in (-1, 0, 1):
				for dc in (-1, 0, 1):
					nr, nc = r + dr, c + dc
					if 0 <= nr < rows and 0 <= nc < cols and filled[nr, nc] and not seen[nr, nc]:
						seen[nr, nc] = True
						stack.append((nr, nc))
		columns = [c for _, c in members]
		touches_edge = min(columns) == 0 or max(columns) == cols - 1
		if touches_edge and max(columns) - min(columns) + 1 <= SLIVER_WIDTH:
			for r, c in members:
				cell[r, c] = 0


def pad(cells: list[np.ndarray]) -> list[np.ndarray]:
	"""Every cell of a sheet at the tallest one's height, so the house set takes one height per sheet."""
	tallest = max(cell.shape[0] for cell in cells)
	return [np.vstack([np.zeros((tallest - cell.shape[0], 64), np.uint8), cell]) for cell in cells]


def registered(picture: Path, guide: Guide, group_masks: list[np.ndarray]) -> tuple[np.ndarray, list[tuple[Grid, Grid]]]:
	"""A picture's pixels and each piece's sampling grid on it."""
	print(picture.name)
	source = np.asarray(Image.open(picture).convert("RGB")).astype(float)
	grids = gemini_cut.fit_grid(picture, (guide.size[1], guide.size[0]))
	return source, register(~bluish(source), grids, group_masks)


def cut(name: str, work: Path) -> None:
	_, guide = GUIDES[name]
	folder = OUT / name
	colours = palette()
	groups = pieces(guide)

	def masks_of(patched: bool) -> tuple[dict[Tile, np.ndarray], list[np.ndarray]]:
		tile_masks = {tile: np.asarray(scene_layer(guide, tile, patched))[..., 3] > 0 for tile in guide.layers}
		return tile_masks, [np.any([tile_masks[tile] for tile in group], 0) for group in groups]

	picked_masks = masks_of(False)
	picked = registered(folder / "gemini_picked.png", guide, picked_masks[1])
	patch_masks = masks_of(True) if guide.patch_layers else picked_masks
	patch = registered(folder / "gemini_patch.png", guide, patch_masks[1]) if guide.patch_layers else picked
	by_tile: dict[Tile, np.ndarray] = {}
	dropped: dict[Tile, int] = {}
	for k, group in enumerate(groups):
		patched = bool(guide.patch_layers.keys() & set(group))
		source, piece_grids = patch if patched else picked
		tile_masks, group_masks = patch_masks if patched else picked_masks
		masks = {tile: tile_masks[tile] for tile in group}
		indices = piece_pixels(source, piece_grids[k], guide, group_masks[k], colours)
		owner = gemini_cut.owners(indices != 0, masks)
		for n, tile in enumerate(group):
			mine = owner == n
			by_tile[tile] = tile_cell(indices, mine, guide, tile)
			dropped[tile] = int(((indices != 0) & mine).sum() - (by_tile[tile] != 0).sum())
	cells = []
	for cell_name, tile in guide.cells:
		print(f"{cell_name}: 64x{by_tile[tile].shape[0]}, {dropped[tile]} pixels outside its column or below its front edges")
		cells.append(by_tile[tile])
	cells = pad(cells)
	print(f"sheet height {cells[0].shape[0]}")
	gemini_cut.sheet_image([], cells, colours).save(folder / f"{name}_sprites.png")
	base = gemini_cut.opengfx_tiles(work)
	buildings = dict(zip((tile for _, tile in guide.cells), cells))
	shown = {tile: base["grass"] for tile in buildings}
	near = {(x, y): base["grass"] for x in range(-1, 7) for y in range(-1, 7)}
	scene_cells = compose_with_neighbour(work, near | shown, buildings)
	gemini_cut.save(scene_cells, colours, folder / "preview_1x.png")
	gemini_cut.save(scene_cells, colours, folder / "preview_2x.png", 2)


def write_sheets() -> None:
	"""Each cut sheet's path and cell height for the house set's sprite rows, since a recut can change the height."""
	lines = ["// Written by tools/industrysets/quarter_tiles.py cut, never by hand: each quarter sheet and its cell height."]
	for name in GUIDES:
		path = OUT / name / f"{name}_sprites.png"
		if not path.exists():
			continue
		cells = gemini_cut.building_cells(np.asarray(Image.open(path)))
		lines.append(f'#define {name.upper()} "../{path.relative_to(ART.parent).as_posix()}"')
		lines.append(f"#define {name.upper()}_H {cells[0].shape[0]}")
	HOUSESET_SHEETS.write_text("\n".join(lines) + "\n")


def opengfx_cell(work: Path, number: int) -> np.ndarray:
	"""An OpenGFX sprite placed in a 64 wide cell ending on the tile's bottom tip, as our cells are."""
	nfo = work / "opengfx" / "sprites" / f"{gemini_cut.OPENGFX.stem}.nfo"
	for line in nfo.read_text(encoding="latin-1").splitlines():
		fields = line.split()
		if len(fields) < 9 or fields[0] != str(number):
			continue
		x, y, width, height, xrel, yrel = map(int, fields[3:9])
		sprite = np.asarray(Image.open(nfo.parent.parent / fields[1]).crop((x, y, x + width, y + height)))
		rows = max(30 - yrel + 1, height)
		cell = np.zeros((rows, 64), np.uint8)
		top, left = rows - 31 + yrel, xrel + 31
		cell[top:top + height, max(left, 0):left + width] = sprite[:, max(-left, 0):64 - left]
		return cell
	raise SystemExit(f"OpenGFX sprite {number} not found")


def compose_with_neighbour(work: Path, ground: dict[Tile, np.ndarray], buildings: dict[Tile, np.ndarray]) -> np.ndarray:
	"""The group on grass with OpenGFX town houses on the free tiles in front and at the right."""
	house = opengfx_cell(work, TOWN_HOUSE[0])
	garden = opengfx_cell(work, TOWN_HOUSE[1])
	xs = [x for x, _ in buildings]
	ys = [y for _, y in buildings]
	extra = {(max(xs) + 1, min(ys)): house, (min(xs), max(ys) + 1): house}
	extra = {tile: cell for tile, cell in extra.items() if tile not in buildings}
	return gemini_cut.compose(ground | {tile: garden for tile in extra}, buildings | extra)


def cut_sheets() -> dict[str, dict[str, np.ndarray]]:
	"""Every cut sheet's cells by name, per group."""
	sheets = {}
	for name, (_, guide) in GUIDES.items():
		path = OUT / name / f"{name}_sprites.png"
		if path.exists():
			cells = gemini_cut.building_cells(np.asarray(Image.open(path)))
			sheets[name] = dict(zip((cell_name for cell_name, _ in guide.cells), cells))
	return sheets


# Where each facing's cells are in the cut sheets: the row group and cell prefix, the hall's group and two cells, and the
# works group, whose cells are named after it.
FACING_CELLS = {
	"se": ("rows", "row", "hall_pitch", ("warehouse_n", "warehouse_w"), "works_se"),
	"sw": ("rows_sw", "row_sw", "halls", ("hall_sw_n", "hall_sw_e"), "works"),
	"nw": ("rows_nw", "row_nw", "halls", ("hall_nw_n", "hall_nw_w"), "works_nw"),
	"ne": ("rows_ne", "row_ne", "halls", ("hall_ne_n", "hall_ne_e"), "works_ne"),
}


def facing_panel(sheets: dict[str, dict[str, np.ndarray]], base: dict[str, np.ndarray], facing: Facing) -> np.ndarray:
	"""The four row variants joined in a row, the hall and the works, all fronting one street on grass, as the game lays
	them."""
	rows_group, row_prefix, hall_group, hall_cells, works_group = FACING_CELLS[facing.name]
	street = 3 if facing.front_shown else 1
	works_v = 1 if facing.front_shown else 2

	def tile(u: int, v: int) -> Tile:
		return (u, v) if facing.along_x else (v, u)

	buildings = {tile(u, 2): sheets[rows_group][f"{row_prefix}_{u}"] for u in range(4)}
	buildings |= {tile(5 + k, 2): sheets[hall_group][cell] for k, cell in enumerate(hall_cells)}
	works_x, works_y = tile(8, works_v)
	buildings |= {(works_x + x, works_y + y): sheets[works_group][cell] for cell, (x, y) in works_cells(works_group)}
	road = base["road_y"] if facing.along_x else base["road_x"]
	ground = {tile(u, v): base["grass"] for u in range(-1, 11) for v in range(0, 5)}
	ground |= {tile(u, street): road for u in range(-1, 11)}
	return gemini_cut.compose(ground, buildings)


def facings(work: Path) -> None:
	"""Each row variant, the hall and the works in all four facings at 1x and 2x, one panel a facing labelled with the side its
	front faces, so a back that reads as a front or a row that does not join shows at a glance."""
	colours = palette()
	sheets = cut_sheets()
	base = gemini_cut.opengfx_tiles(work)
	panels = [(facing.name.upper(), facing_panel(sheets, base, facing)) for facing in (SE, SW, NW, NE)]
	width = max(panel.shape[1] for _, panel in panels)
	height = max(panel.shape[0] for _, panel in panels)
	for scale in (1, 2):
		label_h = 14
		sheet = Image.new("RGB", (2 * width * scale, 2 * (height * scale + label_h)), (43, 47, 54))
		draw = ImageDraw.Draw(sheet)
		for n, (label, panel) in enumerate(panels):
			image = Image.fromarray(panel, "P")
			image.putpalette(colours.astype(np.uint8).flatten().tolist())
			image = image.convert("RGB").resize((panel.shape[1] * scale, panel.shape[0] * scale), Image.NEAREST)
			left, top = (n % 2) * width * scale, (n // 2) * (height * scale + label_h)
			sheet.paste(image, (left, top + label_h))
			draw.text((left + 4, top + 2), f"front {label}", fill=(220, 222, 226))
		sheet.save(OUT / f"facings_{scale}x.png")


def quarter(work: Path) -> None:
	"""Every cut sheet as one quarter on grass: a row of houses with backyards behind, allotments, and the big kinds,
	with OpenGFX town houses among them."""
	colours = palette()
	base = gemini_cut.opengfx_tiles(work)
	house = opengfx_cell(work, TOWN_HOUSE[0])
	garden = opengfx_cell(work, TOWN_HOUSE[1])
	sheets = cut_sheets()
	buildings: dict[Tile, np.ndarray] = {}
	gardens: dict[Tile, np.ndarray] = {}
	# Rows face +x with their backyards behind them at x 3, as the game joins row houses along its own x.
	layout = {
		"rows": {(4, y): f"row_{(y - 1) % 4}" for y in range(1, 7)},
		"backyards": {(3, y): f"yard_{(y * 3) % 4}" for y in range(1, 7)},
		"allotments": {(x, y): f"plot_{(x + 2 * y) % 4}" for x in range(0, 2) for y in range(1, 5)},
		"works": {(7 + x, y): f"works_{corner}" for (x, y), corner in {(0, 0): "n", (1, 0): "e", (0, 1): "w", (1, 1): "s"}.items()},
		"hall_pitch": {(7, 4): "warehouse_n", (7, 5): "warehouse_w", (7, 7): "pitch_n", (8, 7): "pitch_e", (7, 8): "pitch_w", (8, 8): "pitch_s"},
	}
	for name, places in layout.items():
		for tile, cell_name in places.items():
			if name in sheets and cell_name in sheets[name]:
				buildings[tile] = sheets[name][cell_name]
	for tile in ((4, 0), (4, 7), (3, 7)):
		buildings[tile] = house
		gardens[tile] = garden
	ground = {(x, y): base["grass"] for x in range(-1, 11) for y in range(-1, 10)}
	canvas = gemini_cut.compose(ground | gardens, buildings)
	gemini_cut.save(canvas, colours, OUT / "quarter_1x.png")
	gemini_cut.save(canvas, colours, OUT / "quarter_2x.png", 2)


def camp(name: str, work: Path) -> None:
	"""A group's four variants as a 3x3 block on OpenGFX grass beside a road and a town house, at 1x and 2x, for a group
	whose tiles are laid side by side as one camp."""
	colours = palette()
	base = gemini_cut.opengfx_tiles(work)
	cells = list(cut_sheets()[name].values())
	house = opengfx_cell(work, TOWN_HOUSE[0])
	garden = opengfx_cell(work, TOWN_HOUSE[1])
	order = [[0, 1, 2], [3, 0, 1], [2, 3, 0]]
	buildings = {(x, y): cells[order[y][x]] for x in range(3) for y in range(3)}
	buildings |= {(x, 4): house for x in (0, 2)}
	ground = {(x, y): base["grass"] for x in range(-2, 6) for y in range(-2, 6)}
	ground |= {(x, 3): base["road_y"] for x in range(-2, 6)}
	ground |= {(x, 4): garden for x in (0, 2)}
	canvas = gemini_cut.compose(ground, buildings)
	gemini_cut.save(canvas, colours, OUT / name / "camp_1x.png")
	gemini_cut.save(canvas, colours, OUT / name / "camp_2x.png", 2)


def hotel_previews(work: Path, out: Path) -> None:
	"""Each hotel fronting a street beside a quarter row house and an OpenGFX town house, at 4x, to judge its scale
	against its neighbours."""
	colours = palette()
	base = gemini_cut.opengfx_tiles(work)
	house = opengfx_cell(work, TOWN_HOUSE[0])
	garden = opengfx_cell(work, TOWN_HOUSE[1])
	sheets = cut_sheets()
	row_house = sheets["rows_sw"]["row_sw_0"]
	hotel_cells = sheets["hotels"]
	_, guide = GUIDES["hotels"]
	out.mkdir(parents=True, exist_ok=True)
	for hotel, tiles in HOTEL_TILES.items():
		x0, y0 = min(x for x, _ in tiles), min(y for _, y in tiles)
		buildings = {(x - x0, y - y0): hotel_cells[name] for name, (x, y) in guide.cells if (x, y) in tiles}
		width = max(x for x, _ in buildings) + 1
		street = max(y for _, y in buildings) + 1
		buildings |= {(width, street - 1): row_house, (-1, street - 1): house}
		ground = {(x, y): base["grass"] for x in range(-2, width + 2) for y in range(-1, street + 2)}
		ground |= {(x, street): base["road_y"] for x in range(-2, width + 2)}
		ground[(-1, street - 1)] = garden
		canvas = gemini_cut.compose(ground, buildings)
		gemini_cut.save(canvas, colours, out / f"{hotel}_4x.png", 4)


def main() -> None:
	command = sys.argv[1]
	if command == "guide":
		guide_all()
	elif command == "draw":
		if sys.argv[5:] not in ([], ["patch"]):
			raise SystemExit(f"unknown draw option {sys.argv[5:]}")
		draw(sys.argv[2], int(sys.argv[3]), Path(sys.argv[4]), sys.argv[5:] == ["patch"])
	elif command == "cut":
		cut(sys.argv[2], Path(sys.argv[3]))
		write_sheets()
	elif command == "preview":
		quarter(Path(sys.argv[2]))
	elif command == "facings":
		facings(Path(sys.argv[2]))
	elif command == "camp":
		camp(sys.argv[2], Path(sys.argv[3]))
	elif command == "hotels":
		hotel_previews(Path(sys.argv[2]), Path(sys.argv[3]))
	else:
		raise SystemExit(f"unknown command {command}: guide, draw <group> <count> <work dir> [patch], cut <group> <work dir>, preview <work dir>, facings <work dir>, camp <group> <work dir>, hotels <work dir> <out dir>")


if __name__ == "__main__":
	main()
