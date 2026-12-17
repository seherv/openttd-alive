# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Mockups of car parks at stations, laid into pictures of a real game (docs/design/car-parks.md).

  uv run car_parks.py guide <work dir>
  OPENROUTER_KEY_FILE=<file> uv run car_parks.py draw <look> <count> <work dir>
  uv run car_parks.py cut <look> <picture>
  uv run car_parks.py scene <shot> <shot without trees> <out> <left>,<top>,<width>,<height> <look>:<piece>:<x>:<y>...

`draw` writes <work dir>/car_parks/<look>_<n>.png. Copy the pick to art/car_parks/<look>/gemini_picked.png. `cut` writes
<look>_<piece>.png beside it, one file a car park at game size. Lots 0 to 2 are the 48, 32 and 8 car sizes. Houses 0 and 1
have the street on the front right and on the front left. `scene` lays pieces and the mod's own cars into a normal zoom
screenshot, each piece's top tile corner at pixel (x, y), and doubles the crop.
"""
import json
import random
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.append(str(Path(__file__).resolve().parents[1] / "carpaints"))

import car_paints
import gemini_api
import gemini_cut
import quarter_tiles
from mockup_kit import Colour, Pen, mix
from quarter_tiles import (
	ART,
	CONCRETE,
	GLASS,
	GREY_BIN,
	HEDGE,
	LINE,
	PAVING,
	WOOD,
	Guide,
	Layer,
	Tile,
)

OUT = ART / "car_parks"
STYLE = ART / "store_supermarket" / "gemini_picked.png"
# The village lot's style picture. Drawn from the shop, its trees came back flat and its rail broken.
SIBLING = OUT / "town_lot" / "gemini_picked.png"
SCALE = 8
TILE = 16

TARMAC = (74, 74, 78)
GRIT = (168, 152, 120)
GRASS_PAVER = (104, 128, 76)
COBBLE = (140, 132, 122)
TREE = (62, 112, 50)
TRUNK = (96, 72, 50)
PLATE = (196, 40, 36)
DARK = (44, 46, 50)
ENTRY = (24, 24, 28)
BRICK = (150, 92, 66)
COPING = (214, 206, 186)
BLOCK_PAVING = (134, 126, 116)
SEDUM = (120, 142, 70)
FRAME = (48, 72, 66)

# Five bays a row run the car sprites into each other.
BAYS_A_ROW = 4
EDGE = 1
BAY_WIDTH = TILE / BAYS_A_ROW
BAY_DEPTH = 4.5
# One pixel on screen.
LINE_WIDTH = 0.5
WALL = 3
RAIL = 1
# The sign's post stands this far from a lot's back corner, and its plate starts this high.
SIGN_SPOT = (5, 0.5)
SIGN_FOOT = 9
# A storey is a car's height and its headroom. At 5.5 the cars stood taller than the decks and looked like toys.
STOREY = 8
HOUSE_STOREYS = 4
HOUSE_ROOF = HOUSE_STOREYS * STOREY
HOUSE_LOW, HOUSE_HIGH = 1.5, 30.5
PARAPET = 3
# Each wall is five rows of openings from its back end to the stair tower, a brick pier before each.
PIER, OPENING = 1.5, 3
BAY_STARTS = [HOUSE_LOW + PIER + k * (PIER + OPENING) for k in range(5)]
# The rows of openings that climbing plants fill on the wall without the way in, and on the street wall.
PLAIN_PLANTS = (0, 2)
STREET_PLANTS = (3,)
# The way in takes the ground floor of the street wall's two back rows.
DRIVE = (BAY_STARTS[0], BAY_STARTS[1] + OPENING)
TOWER_LOW, TOWER_HIGH = 24.5, 31
TOWER_TOP = HOUSE_ROOF + 8
PANE = 2
SKYLIGHTS = [(x, y) for x in (5, 13.5) for y in (4.5, 11.5, 18.5)]
# Where the signs hang, how far along the wall from its back end and how high their top edge is.
PLAIN_SIGN = (BAY_STARTS[3], 30)
STREET_SIGN = (BAY_STARTS[1], 30)

# The European parking sign at game size, a white P on blue. Each column sits half a pixel lower than the one before.
SIGN = (
	"########",
	"##PPP###",
	"##P##P##",
	"##PPP###",
	"##P#####",
	"##P#####",
	"########",
)


@dataclass(frozen=True)
class Lot:
	"""An open car park, its aisles running along y from the street on its back right edge (y = 0)."""

	x: int
	y: int
	wide: int
	deep: int

	@property
	def tiles(self) -> list[Tile]:
		return [(self.x + i, self.y + j) for i in range(self.wide) for j in range(self.deep)]

	def bays(self) -> list[tuple[float, float, float]]:
		"""Each bay's centre, 8 a tile, at the same spots in every tile, so lots of any size join."""
		return [
			(tx * TILE + cx, ty * TILE + BAY_WIDTH * (k + 0.5), 0.0)
			for tx, ty in self.tiles
			for cx in (EDGE + BAY_DEPTH / 2, TILE - EDGE - BAY_DEPTH / 2)
			for k in range(BAYS_A_ROW)
		]


# The same three sizes in both lots: 48, 32 and 8 cars.
LOTS = [Lot(0, 3, 3, 2), Lot(4, 1, 2, 2), Lot(2, 0, 1, 1)]
HOUSE = "parking_house"
# Two houses side by side in one picture, the street on the front right of the first and the front left of the second.
HOUSES = [(0, 0), (3, -2)]


def street_on_left(n: int) -> bool:
	return n == 1


def wall_plants(n: int, on_left: bool) -> tuple[int, ...]:
	return STREET_PLANTS if on_left == street_on_left(n) else PLAIN_PLANTS


def house_tiles(n: int) -> list[Tile]:
	left, top = HOUSES[n]
	return [(left + i, top + j) for i in range(2) for j in range(2)]


def dots(pen: Pen, spots: list[tuple[float, float, float, float]], colour: Colour) -> None:
	"""Pixels at a screen offset from the guide's origin, each drawn by the tile that holds its world spot."""
	left, top = quarter_tiles.at(0, 0, 0)
	pen.draw.point([(left + px, top + py) for px, py, x, y in spots if pen.mine(x, y)], fill=colour)


def flat(pen: Pen, x0: float, x1: float, y0: float, y1: float, z: float, colour: Colour) -> None:
	"""A level rectangle whose edges all step two pixels across for one down, which the kit's polygons do not keep."""
	spots = []
	for px in range(round((x0 - y1) * 2), round((x1 - y0) * 2)):
		across = px // 2 + 0.5
		for py in range(int(x0 + y0 - z) - 1, int(x1 + y1 - z) + 2):
			down = py + 0.5 + z
			x, y = (down + across) / 2, (down - across) / 2
			if x0 <= x < x1 and y0 <= y < y1:
				spots.append((px, py, x, y))
	dots(pen, spots, colour)


@dataclass(frozen=True)
class Wall:
	"""An upright face at `depth`, its patches measured along it from the back and up, in whole pixels."""

	depth: float
	on_left: bool
	corner: Tile = (0, 0)

	def patch(self, pen: Pen, start: float, end: float, low: float, high: float, colour: Colour) -> None:
		spots = []
		for k in range(round((end - start) * 2)):
			along = start + (k + 0.5) / 2
			foot = int(along + self.depth)
			px = round((along - self.depth) * 2 - 0.5) if self.on_left else round((self.depth - along) * 2 - 0.5)
			x, y = (along, self.depth - 0.1) if self.on_left else (self.depth - 0.1, along)
			spots += [self.moved(px, foot - z - 1, x, y) for z in range(round(low), round(high))]
		dots(pen, spots, colour if self.on_left else mix(colour, 0.75))

	def moved(self, px: float, py: float, x: float, y: float) -> tuple[float, float, float, float]:
		dx, dy = self.corner[0] * TILE, self.corner[1] * TILE
		return px + (dx - dy) * 2, py + dx + dy, x + dx, y + dy


def block(pen: Pen, x: tuple[float, float], y: tuple[float, float], z: tuple[int, int], top: Colour, side: Colour) -> None:
	Wall(y[1], True).patch(pen, *x, *z, side)
	Wall(x[1], False).patch(pen, *y, *z, side)
	flat(pen, *x, *y, z[1], top)


def lot_floor(pen: Pen, lot: Lot, bay: Colour, aisle: Colour, line: Colour) -> None:
	x0, x1 = lot.x * TILE, (lot.x + lot.wide) * TILE
	y0, y1 = lot.y * TILE, (lot.y + lot.deep) * TILE
	flat(pen, x0, x1, y0, y1, 0, bay)
	for column in range(lot.wide):
		x = x0 + column * TILE
		flat(pen, x + EDGE + BAY_DEPTH, x + TILE - EDGE - BAY_DEPTH, y0, y1, 0, aisle)
		for k in range(1, lot.deep * BAYS_A_ROW):
			y = y0 + k * BAY_WIDTH
			for bay_x in (x + EDGE, x + TILE - EDGE - BAY_DEPTH):
				flat(pen, bay_x, bay_x + BAY_DEPTH, y - LINE_WIDTH, y, 0, line)


def back_edges(pen: Pen, lot: Lot, height: int, colour: Colour, top: Colour) -> None:
	"""The low edges on the two back sides, open where each aisle meets the street."""
	x0, y0, y1 = lot.x * TILE, lot.y * TILE, (lot.y + lot.deep) * TILE
	for column in range(lot.wide):
		x = x0 + column * TILE
		for start in (x, x + TILE - EDGE - BAY_DEPTH):
			block(pen, (start, start + EDGE + BAY_DEPTH), (y0, y0 + EDGE), (0, height), top, colour)
	block(pen, (x0, x0 + EDGE), (y0, y1), (0, height), top, colour)


def strip_between(pen: Pen, lot: Lot, top: Colour, side: Colour) -> None:
	"""The strip between back to back bays."""
	for column in range(1, lot.wide):
		x = (lot.x + column) * TILE
		block(pen, (x - EDGE, x + EDGE), (lot.y * TILE, (lot.y + lot.deep) * TILE), (0, 1), top, side)


def post(pen: Pen, x: float, y: float, height: int, colour: Colour) -> None:
	block(pen, (x - 0.5, x + 0.5), (y - 0.5, y + 0.5), (0, height), colour, colour)


def parking_sign(pen: Pen, x: float, y: float) -> None:
	"""A plain red plate on a post, where the cut paints the parking sign."""
	post(pen, x, y, SIGN_FOOT, GREY_BIN)
	Wall(y + 0.5, True).patch(pen, x - 2, x + 2, SIGN_FOOT, SIGN_FOOT + len(SIGN), PLATE)


def tree(pen: Pen, x: float, y: float) -> None:
	post(pen, x, y, 5, TRUNK)
	pen.cylinder(x, y, 2.4, 4, 9, TREE, mix(TREE, 1.15))


def kiosk(pen: Pen, x: float, y: float) -> None:
	"""The ticket machine's little shelter, its roof in the company colour."""
	block(pen, (x, x + 2.5), (y, y + 2.5), (0, 5), CONCRETE, CONCRETE)
	block(pen, (x - 0.5, x + 3), (y - 0.5, y + 3), (5, 6), PLATE, PLATE)


@dataclass(frozen=True)
class Upright:
	"""A tree, sign or shelter on a lot. Cars behind its foot are drawn before it."""

	x: float
	y: float
	draw: Layer


# How far into each tile of a town lot a lamp stands on the strips between back to back bays, clear of the trees.
LAMP_SPOT = 15.4


def lamp_spots(lot: Lot) -> list[tuple[float, float]]:
	return [(x, y + LAMP_SPOT) for x in strips(lot)[1:] for y in lot_rows(lot)]


def lot_rows(lot: Lot) -> list[float]:
	return [(lot.y + row) * TILE for row in range(lot.deep)]


def strips(lot: Lot) -> list[float]:
	"""Where the planted strips run, the left edge and between back to back bays. The right edge would hide cars."""
	return [(lot.x + column) * TILE + (EDGE if column == 0 else 0) for column in range(lot.wide)]


def front_edges(lot: Lot, height: int, colour: Colour, top: Colour) -> Upright:
	"""The edges on the two front sides, drawn over the cars behind them."""
	x0, x1 = lot.x * TILE, (lot.x + lot.wide) * TILE
	y0, y1 = lot.y * TILE, (lot.y + lot.deep) * TILE

	def edges(pen: Pen) -> None:
		block(pen, (x1 - EDGE, x1), (y0, y1), (0, height), top, colour)
		block(pen, (x0, x1), (y1 - EDGE, y1), (0, height), top, colour)

	return Upright(x1, y1, edges)


def sign_upright(lot: Lot) -> Upright:
	x, y = lot.x * TILE + SIGN_SPOT[0], lot.y * TILE + SIGN_SPOT[1]
	return Upright(x, y, lambda pen: parking_sign(pen, x, y))


def entrance(lot: Lot) -> list[Upright]:
	x0, y0 = lot.x * TILE, lot.y * TILE
	sign = sign_upright(lot)
	if lot.wide == 1:
		return [sign]
	return [Upright(x0 + TILE, y0 + 2, lambda pen: kiosk(pen, x0 + TILE - 1, y0 + 1)), sign]


def lot_trees(lot: Lot) -> list[Upright]:
	return [Upright(x, y + 8, lambda pen, x=x, y=y: tree(pen, x, y + 8)) for x in strips(lot) for y in lot_rows(lot)]


def town_lot_uprights(lot: Lot) -> list[Upright]:
	return [*lot_trees(lot), *entrance(lot), front_edges(lot, WALL, BRICK, COPING)]


def village_uprights(lot: Lot) -> list[Upright]:
	return [*lot_trees(lot), sign_upright(lot), front_edges(lot, RAIL, WOOD, WOOD)]


def town_lot(lot: Lot) -> Layer:
	def building(pen: Pen) -> None:
		lot_floor(pen, lot, BLOCK_PAVING, TARMAC, LINE)
		back_edges(pen, lot, WALL, BRICK, COPING)
		strip_between(pen, lot, HEDGE, COPING)
		for upright in town_lot_uprights(lot):
			upright.draw(pen)

	return building


def village_lot(lot: Lot) -> Layer:
	def building(pen: Pen) -> None:
		lot_floor(pen, lot, GRASS_PAVER, GRIT, COBBLE)
		back_edges(pen, lot, RAIL, WOOD, WOOD)
		strip_between(pen, lot, WOOD, WOOD)
		for upright in village_uprights(lot):
			upright.draw(pen)

	return building


def house_wall(pen: Pen, wall: Wall, street: bool) -> None:
	"""Brick with a pale sill under each opening, and the way in on the street wall."""
	wall.patch(pen, HOUSE_LOW, HOUSE_HIGH, 0, HOUSE_ROOF + PARAPET, BRICK)
	wall.patch(pen, HOUSE_LOW, HOUSE_HIGH, HOUSE_ROOF + PARAPET - 1, HOUSE_ROOF + PARAPET, COPING)
	for start in BAY_STARTS:
		for storey in range(HOUSE_STOREYS):
			sill = storey * STOREY + PARAPET - 1
			wall.patch(pen, start, start + OPENING, sill, sill + 1, COPING)
			wall.patch(pen, start, start + OPENING, sill + 1, sill + 5, DARK)
	if street:
		wall.patch(pen, *DRIVE, 0, 6, ENTRY)


def roof_plants(pen: Pen, corner: Tile) -> None:
	x0, y0 = corner[0] * TILE, corner[1] * TILE
	low, high = HOUSE_LOW + 1, HOUSE_HIGH - 1
	flat(pen, x0 + low, x0 + high, y0 + low, y0 + high, HOUSE_ROOF + PARAPET, SEDUM)


def house_roof(pen: Pen, corner: Tile) -> None:
	x0, y0 = corner[0] * TILE, corner[1] * TILE
	low, high, top = HOUSE_LOW, HOUSE_HIGH, HOUSE_ROOF + PARAPET
	flat(pen, x0 + low, x0 + high, y0 + low, y0 + high, top, COPING)
	roof_plants(pen, corner)
	for x, y in SKYLIGHTS:
		flat(pen, x0 + x, x0 + x + 6.5, y0 + y, y0 + y + 5, top, FRAME)
		for pane in (x + 0.5, x + 3.5):
			flat(pen, x0 + pane, x0 + pane + 2.5, y0 + y + 0.5, y0 + y + 4.5, top, GLASS)


def glass_tower(pen: Pen, corner: Tile) -> None:
	"""The stairs on the front corner, panes of three pixels between frames of one."""
	for on_left in (True, False):
		wall = Wall(TOWER_HIGH, on_left, corner)
		wall.patch(pen, TOWER_LOW, TOWER_HIGH, 0, TOWER_TOP, FRAME)
		for start in np.arange(TOWER_LOW + 0.5, TOWER_HIGH, PANE):
			for floor in range(0, TOWER_TOP, STOREY):
				wall.patch(pen, start, start + PANE - 0.5, floor + 1, floor + STOREY, GLASS)
	tower_cap(pen, corner)


def tower_cap(pen: Pen, corner: Tile) -> None:
	for on_left in (True, False):
		Wall(TOWER_HIGH, on_left, corner).patch(pen, TOWER_LOW, TOWER_HIGH, TOWER_TOP, TOWER_TOP + 2, PLATE)
	x0, y0 = corner[0] * TILE, corner[1] * TILE
	flat(pen, x0 + TOWER_LOW, x0 + TOWER_HIGH, y0 + TOWER_LOW, y0 + TOWER_HIGH, TOWER_TOP + 2, PLATE)


def climbing_plants(pen: Pen, n: int) -> None:
	for on_left in (True, False):
		wall = Wall(HOUSE_HIGH, on_left, HOUSES[n])
		for k in wall_plants(n, on_left):
			wall.patch(pen, BAY_STARTS[k] - 0.5, BAY_STARTS[k] + OPENING + 0.5, 0, HOUSE_ROOF + 1, TREE)


def drive(pen: Pen, n: int, end: float) -> None:
	x0, y0 = HOUSES[n][0] * TILE, HOUSES[n][1] * TILE
	out = (HOUSE_HIGH, end)
	(dx0, dx1), (dy0, dy1) = (DRIVE, out) if street_on_left(n) else (out, DRIVE)
	flat(pen, x0 + dx0, x0 + dx1, y0 + dy0, y0 + dy1, 0, TARMAC)


def parking_house(n: int) -> Layer:
	"""Brick decks with climbing plants, a glass stair tower and a planted roof with skylights, at one of two turns."""
	corner = HOUSES[n]

	def building(pen: Pen) -> None:
		x0, y0 = corner[0] * TILE, corner[1] * TILE
		flat(pen, x0, x0 + 32, y0, y0 + 32, 0, PAVING)
		drive(pen, n, 32)
		house_roof(pen, corner)
		for on_left in (True, False):
			house_wall(pen, Wall(HOUSE_HIGH, on_left, corner), on_left == street_on_left(n))
		climbing_plants(pen, n)
		glass_tower(pen, corner)

	return building


def lot_layers(look: Callable[[Lot], Layer]) -> dict[Tile, Layer]:
	layers: dict[Tile, Layer] = {}
	for lot in LOTS:
		layers |= quarter_tiles.spread(look(lot), lot.tiles)
	return layers


STYLE_NOTE = "The second attached image is a finished sprite of the same game. Match its pixel art style, crisp pixel blocks, shading and level of detail, but none of its content."
SIBLING_NOTE = "The second attached image shows finished car parks of the same game in the same layout, with other materials. Match its crisp pixel blocks, unbroken lines, leafy round trees, shading and level of detail, but take every material and colour from the first image and the text below."

PROMPT = """Isometric pixel art of {subject} in continental Europe in 2020, drawn as station tile sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every piece where it is and the same size, and draw nothing outside them. {second_image}

One pixel block of the first image is one pixel block of your picture: every line it draws one block thick stays one unbroken block thick, stepping evenly two blocks across for one down, with no gaps.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur. Surfaces carry a slight dither and noise, never smooth flat areas.
- Light from the upper left, so faces looking left are lighter than faces looking right.
- Well kept but used: worn paint and tyre marks, never new and shiny.
- Flat pure blue background (#0000FF) everywhere outside the pieces, with no grass and no shadows on the blue.
- No text, letters or numbers. No people.

{pieces}

Every part the first image draws in pure red stays plain red, since the game recolours it. Use red and blue nowhere else. The finished sprite is shown at a tenth of this size, so favour big clear shapes over fine detail."""

LOOKS: dict[str, tuple[str, Guide]] = {
	"town_lot": ("three station car parks", Guide(
		(320, 180), (160, 4), lot_layers(town_lot), [],
		"""Three separate open car parks of one kind, in three sizes, with blue between them, all empty: draw no cars at all. Each is a flat square. The parking bays are warm grey block paving in a fine pattern, split by clean white lines exactly where the first image draws them, and the driving lane between facing rows is dark asphalt with a few tyre marks. A low wall of muted brown brick with a pale stone top runs round the edge, as high as drawn, open where each lane meets the street at the back right. Between back to back rows runs a narrow raised bed with pale stone edges and low green shrubs. Round leafy trees, mid green with lighter tops to the upper left and thin brown trunks, stand exactly where the first image places them, no larger than drawn. At the entrance stands a square red sign plate on a grey post, plain red with nothing on it, and the two larger car parks have a small ticket shelter with a red roof.""",
		"16:9",
	)),
	"village_lot": ("three village car parks under trees", Guide(
		(320, 180), (160, 4), lot_layers(village_lot), [],
		"""Three separate open village car parks of one kind, in three sizes, with blue between them, all empty: draw no cars at all. Each is a flat square. The parking bays are grass growing through a grid of concrete pavers, a soft worn mid green, split by thin rows of grey cobbles, mid grey and never white, exactly where the first image draws them, and the driving lane between facing rows is pale beige grit, muted and dusty, with faint wheel tracks. A low rail of weathered brown wooden logs, ankle high, lies on the ground along all four edges and between back to back rows as one unbroken line exactly as drawn, with no posts and no grass showing through it. Like the brick wall of the second image, it runs whole along the entire lower left edge and the entire lower right edge, so every lane is a dead end closed by the rail at its lower left end. The only openings are in the upper right edge, one where each lane meets the street. There is no road in the picture. Small round leafy trees, mid green with lighter tops to the upper left and thin brown trunks, stand exactly where the first image places them, no larger than drawn. At the entrance stands a square red sign plate on a post, plain red with nothing on it.""",
		"16:9",
	)),
	"parking_house": ("two brick multi-storey car parks covered in climbing plants", Guide(
		(320, 180), (80, 60), quarter_tiles.spread(parking_house(0), house_tiles(0)) | quarter_tiles.spread(parking_house(1), house_tiles(1)), [],
		"""The same large multi-storey car park twice, with blue between them, turned so its way in faces the lower right on the first and the lower left on the second. Draw both in exactly the same materials and colours. Each house has four parking decks. The walls are warm red brown brick, as broad and as red as in the first image, its pattern a faint mix of two close shades. The dark openings stay plain near black shadow with nothing in them, no cars, each with its thin pale stone sill, and stand exactly where the first image draws them. Panels of dense climbing plants, leafy mid green with lighter tufts, fill the upright rows the first image shows in green, from the ground to the roof. A glass stair tower stands on the front corner: pale green panes between thin dark frames exactly on the first image's lines, and a flat plain red roof. A thin pale stone edge runs round the flat roof, which is planted with low yellow green sedum and has six glass skylights in thin dark frames. The way in is a dark opening at the foot of one wall with a short asphalt drive. A strip of pale paving runs round the foot of the walls. The walls carry no signs.""",
		"16:9",
	)),
}


def guide_all(work: Path) -> None:
	folder = work / "car_parks"
	folder.mkdir(parents=True, exist_ok=True)
	for name, (_, guide) in LOOKS.items():
		quarter_tiles.scene(guide).save(folder / f"{name}_guide.png")


def draw(name: str, count: int, work: Path) -> None:
	subject, guide = LOOKS[name]
	mockup = quarter_tiles.scene(guide)
	reference = mockup.resize((mockup.width * SCALE, mockup.height * SCALE), Image.NEAREST)
	second, note = (SIBLING, SIBLING_NOTE) if name == "village_lot" else (STYLE, STYLE_NOTE)
	prompt = PROMPT.format(subject=subject, pieces=guide.pieces, second_image=note)
	out = work / "car_parks"
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{name}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, [reference, quarter_tiles.half(second)], out / f"{name}_{n}.png", work / "gemini_ledger.jsonl", guide.aspect, "2K")


# The company ramp of the pictured company, light green, which the cut gives every red roof.
COMPANY_RAMP = (82, 83, 84, 85, 206, 207, 208, 209)
# How far a piece's size may stray from the guide's, as a share.
BLOCK_DRIFT = 0.03
# A red shape wider than this many pixels is a roof.
PLATE_WIDEST = 15
SIGN_BLUE = 147
SIGN_WHITE = 15
def red_shapes(raw: np.ndarray) -> tuple[np.ndarray, list[np.ndarray]]:
	"""The red roofs, and each red sign plate by itself. Brick is too brown to count."""
	red, green, blue = raw[..., 0], raw[..., 1], raw[..., 2]
	left = (red > 120) & (red > 2.4 * green) & (red > 2.4 * blue)
	roofs = np.zeros_like(left)
	plates = []
	while left.any():
		seed = np.zeros_like(left)
		seed[np.unravel_index(left.argmax(), left.shape)] = True
		shape = quarter_tiles.touching(left, seed)
		left &= ~shape
		wide = np.ptp(np.nonzero(shape)[1]) + 1
		if shape.sum() < 20:
			continue
		if wide > PLATE_WIDEST:
			roofs |= shape
		else:
			plates.append(shape)
	return roofs, plates


# Palette slots, dark to light, for materials the shared building colours have no good match for.
GLASS_SLOTS = [154, 155, 156, 157, 158, 159, 160, 161]
GLASS_TINT = (0.85, 1.0, 1.0)
# A pixel of the glass tower darker than this is a frame.
PANE_DARKEST = 90
PALE_TINT = (1.06, 1.0, 0.86)
WALL_SLOTS = [35, 36, 57, 58, 37, 59, 38, 39]
SEDUM_SLOTS = [84, 85, 86]
PAVER_SLOTS = [34, 35, 110, 57, 36, 111, 58]
GRIT_SLOTS = [35, 36, 37]
GRASS_PAVER_SLOTS = [83, 84, 85]
SHADE_SLOT = 82
COBBLE_SLOTS = [8, 9]
GRASS_TINT = (0.7, 0.95, 0.3)
# A cobble is greyer than this, and the trunks and logs beside it are browner.
COBBLE_GREYEST = 30
# The stretch of front rail, in units, that closes the lane ends Gemini left open.
RAIL_PIECE = 3


def repainted(canvas: np.ndarray, raw: np.ndarray, colours: np.ndarray, name: str) -> np.ndarray:
	"""Glass, sedum, pale ledges and block paving each matched within their own palette slots."""
	red, green, blue = raw[..., 0], raw[..., 1], raw[..., 2]
	light = raw.mean(-1)
	inner = ~gemini_cut.grow(canvas == 0)
	pale = (red >= green) & (green >= blue) & (red - blue > 5)
	paints: list[tuple[np.ndarray, list[int], tuple[float, float, float]]] = []
	if name == HOUSE:
		paints = [
			(pale & (light > 95) & (red - blue < 70) & (red < 1.25 * green), WALL_SLOTS, PALE_TINT),
			(inner & (light > 130) & ((blue > red + 6) | (green > red + 10) & (blue > 0.75 * green)), GLASS_SLOTS, GLASS_TINT),
			((green > 90) & (blue < 0.5 * green) & (red > 0.75 * green) & (red < 1.2 * green), SEDUM_SLOTS, (0.6, 0.72, 1)),
		]
	elif name == "town_lot":
		paints = [(pale & (light > 85) & (light < 165) & (red < 1.25 * green), PAVER_SLOTS, (1.08, 0.98, 0.84))]
	painted = canvas.copy()
	for where, slots, tint in paints:
		spots = where & (canvas != 0)
		painted[spots] = gemini_cut.nearest(raw[spots] * tint, colours, slots)
	return painted


# The palette's leaf greens, dark to light, and the darkest and lightest green Gemini shades leaves with. The lots'
# trees stand among the game's own, so they stay darker than the house's plants.
LEAF_RAMP = (80, 81, 82, 83, 84, 85, 86, 87)
PLANT_LIGHTS = (70, 175)
TREE_LIGHTS = (70, 225)
# A pixel among the climbing plants as pale as this is a light tuft, and a darker one is brick showing through.
TUFT_DARKEST = 130


def shaded_leaves(canvas: np.ndarray, raw: np.ndarray, where: np.ndarray, lights: tuple[int, int]) -> np.ndarray:
	"""Trees and plants with Gemini's own light and shade, which the cut's few colours flatten."""
	red, green, blue = raw[..., 0], raw[..., 1], raw[..., 2]
	leaves = where & (canvas != 0) & (green > red) & (green > 1.3 * blue)
	dark, light = lights
	level = (green - dark) / (light - dark) * (len(LEAF_RAMP) - 1)
	return np.where(leaves, np.array(LEAF_RAMP)[level.clip(0, len(LEAF_RAMP) - 1).round().astype(int)], canvas).astype(np.uint8)


def put_sign(canvas: np.ndarray, left: int, top: int, fall: int = 1) -> None:
	"""A parking sign with its top left at (left, top), facing down left (fall 1) or down right (fall -1)."""
	for row, line in enumerate(SIGN):
		for column, dot in enumerate(line):
			y = top + row + fall * (column // 2)
			canvas[y, left + column] = SIGN_WHITE if dot == "P" else SIGN_BLUE


def house_signs(guide: Guide, n: int) -> list[tuple[int, int, int]]:
	"""The left, top and fall of both signs, each starting at an opening so it steps with the wall."""
	dx, dy = (side * TILE for side in HOUSES[n])
	x, y = guide.origin[0] + (dx - dy) * 2, guide.origin[1] + dx + dy
	(along_left, high_left), (along_right, high_right) = (STREET_SIGN, PLAIN_SIGN) if street_on_left(n) else (PLAIN_SIGN, STREET_SIGN)
	width = len(SIGN[0]) / 2
	return [
		(round(x + (along_left - HOUSE_HIGH) * 2), round(y + along_left + HOUSE_HIGH - high_left), 1),
		(round(x + (HOUSE_HIGH - along_right - width) * 2), round(y + along_right + width - 1 + HOUSE_HIGH - high_right), -1),
	]


def lot_signs(guide: Guide) -> list[tuple[int, int, int]]:
	spots = [(lot.x * TILE + SIGN_SPOT[0] - 2, lot.y * TILE + SIGN_SPOT[1] + 0.5) for lot in LOTS]
	high = SIGN_FOOT + len(SIGN)
	return [(round(guide.origin[0] + (x - y) * 2), round(guide.origin[1] + x + y) - high, 1) for x, y in spots]


def on_blocks(fitted: quarter_tiles.Grid, blocks: quarter_tiles.Grid, middle: float) -> quarter_tiles.Grid:
	"""A piece's sampling grid moved onto Gemini's own pixel blocks at the piece's middle, so no row is read twice or
	skipped.

	Raises:
		SystemExit: The picture's blocks are not game pixels, which breaks every thin line."""
	(start, pitch), (first, block) = fitted, blocks
	if abs(pitch / block - 1) > BLOCK_DRIFT:
		raise SystemExit(f"a game pixel is {pitch / block:.2f} of Gemini's: draw on a guide of another size")
	shift = (start + pitch * middle - first) / block - middle
	return first + round(shift) * block, block


def cut(name: str, picture: Path) -> None:
	"""The picked picture at game size, each lot or house fitted to its guide shape, in the game's palette."""
	_, guide = LOOKS[name]
	colours = quarter_tiles.palette()
	groups = quarter_tiles.pieces(guide)
	masks = [np.any([np.asarray(quarter_tiles.scene_layer(guide, tile))[..., 3] > 0 for tile in group], 0) for group in groups]
	source, fitted = quarter_tiles.registered(picture, guide, masks)
	blocks = gemini_cut.fit_grid(picture, (guide.size[1], guide.size[0]))
	grids = []
	for mask, (grid_x, grid_y) in zip(masks, fitted):
		rows, columns = np.nonzero(mask)
		grids.append((on_blocks(grid_x, blocks[0], columns.mean()), on_blocks(grid_y, blocks[1], rows.mean())))
	for n, (mask, piece_grids) in enumerate(zip(masks, grids)):
		indices = quarter_tiles.piece_pixels(source, piece_grids, guide, mask, colours)
		raw = quarter_tiles.sample(source, *piece_grids, mask.shape)
		canvas = repainted(indices, raw, colours, name)
		if name == "village_lot":
			canvas = village_ground(canvas, raw, guide, LOTS[n], colours)
		canvas = house_canvas(canvas, raw, guide, n, colours) if name == HOUSE else lot_canvas(canvas, raw, guide, n, name)
		gemini_cut.save(canvas, colours, OUT / name / f"{name}_{n}.png")


def village_ground(canvas: np.ndarray, raw: np.ndarray, guide: Guide, lot: Lot, colours: np.ndarray) -> np.ndarray:
	"""Lanes, grass and cobbles each in their own palette slots, and the front rail carried across the lane ends."""
	y0, y1 = lot.y * TILE, (lot.y + lot.deep) * TILE
	lane_ends = [(lot.x + column + 1) * TILE - EDGE - BAY_DEPTH for column in range(lot.wide)]
	lane_width = round(TILE - 2 * (EDGE + BAY_DEPTH))

	def lanes(pen: Pen) -> None:
		for end in lane_ends:
			flat(pen, end - lane_width, end, y0, y1, 0, GRIT)

	def rail_pieces(pen: Pen) -> None:
		for end in lane_ends:
			block(pen, (end + 1, end + 1 + RAIL_PIECE), (y1 - EDGE, y1), (-2, RAIL + 1), WOOD, WOOD)

	lane, rail = (guide_mask(guide, lot.tiles, draw) for draw in (lanes, rail_pieces))
	plot = guide_mask(guide, lot.tiles, lambda pen: flat(pen, lot.x * TILE, (lot.x + lot.wide) * TILE, y0, y1, 0, GRASS_PAVER))
	crowns = gemini_cut.grow(np.any([guide_mask(guide, lot.tiles, upright.draw) for upright in lot_trees(lot)], 0), 1)
	bays = plot & ~lane & ~crowns
	red, green, blue = raw[..., 0], raw[..., 1], raw[..., 2]
	grass = bays & (green > red)
	painted = canvas.copy()
	painted[lane & (red >= green)] = gemini_cut.nearest(raw[lane & (red >= green)], colours, GRIT_SLOTS)
	painted[grass] = gemini_cut.nearest(raw[grass] * GRASS_TINT, colours, GRASS_PAVER_SLOTS)
	cobbles = bays & ~grass & (red - blue < COBBLE_GREYEST)
	painted[cobbles] = gemini_cut.nearest(raw[cobbles], colours, COBBLE_SLOTS)
	grained = gemini_cut.grain(painted, colours, GLASS_SLOTS)
	painted = np.where(grass | lane, grained, painted).astype(np.uint8)
	leaves = (green > red) & (green > 1.3 * blue)
	painted[plot & ~lane & crowns & ~leaves & (red - blue < COBBLE_GREYEST)] = SHADE_SLOT
	rows, columns = np.nonzero(rail)
	for back in (RAIL_PIECE, 2 * RAIL_PIECE, lane_width + 2):
		painted[rows - back, columns - 2 * back] = painted[rows, columns]
	return painted


def company_shades(raw: np.ndarray) -> np.ndarray:
	return np.array(COMPANY_RAMP)[np.clip((raw[..., 0] - 90) / 140 * 7, 0, 7).round().astype(int)]


def lot_canvas(canvas: np.ndarray, raw: np.ndarray, guide: Guide, n: int, name: str) -> np.ndarray:
	"""A lot with company roofs, shaded trees and the parking sign. Rows the red plate drew past the sign take what is
	beyond them."""
	roofs, plates = red_shapes(raw)
	roof = np.any([roofs, *plates], 0) & (canvas != 0)
	crowns = np.ones(canvas.shape, bool)
	if name == "village_lot":
		crowns = gemini_cut.grow(np.any([guide_mask(guide, LOTS[n].tiles, upright.draw) for upright in lot_trees(LOTS[n])], 0), 1)
	canvas = np.where(roof, company_shades(raw), shaded_leaves(canvas, raw, crowns, TREE_LIGHTS)).astype(np.uint8)
	left, top, fall = lot_signs(guide)[n]
	for column in range(len(SIGN[0])):
		x, first = left + column, top + column // 2
		for y, beyond in ((first - 2, -1), (first - 1, -1), (first + len(SIGN), 1)):
			if raw[y, x, 0] > 1.4 * raw[y, x, 1]:
				canvas[y, x] = canvas[y + beyond, x]
	put_sign(canvas, left, top, fall)
	return canvas


def house_canvas(canvas: np.ndarray, raw: np.ndarray, guide: Guide, n: int, colours: np.ndarray) -> np.ndarray:
	"""A house cut to its guide's outline, its glass, cap and plants each kept to their own colours."""

	def part(draw: Layer) -> np.ndarray:
		return guide_mask(guide, house_tiles(n), draw)

	dx, dy = HOUSES[n]
	street_tile = (dx, dy + 2) if street_on_left(n) else (dx + 2, dy)
	verge = guide_mask(guide, [street_tile], lambda pen: drive(pen, n, 32 + VERGE))
	whole = part(parking_house(n)) | verge
	cap = part(lambda pen: tower_cap(pen, HOUSES[n]))
	tower = part(lambda pen: glass_tower(pen, HOUSES[n])) & ~cap
	plants = part(lambda pen: climbing_plants(pen, n)) & ~tower & ~cap
	light = raw.mean(-1)
	canvas = shaded_leaves(canvas, raw, np.ones(canvas.shape, bool), PLANT_LIGHTS)
	edge = whole & gemini_cut.grow(~whole) & ~tower & ~verge & (raw[..., 2] > raw[..., 1])
	canvas[edge] = gemini_cut.nearest(raw[edge][:, [0, 0, 0]] * PALE_TINT, colours, WALL_SLOTS)
	planted = part(lambda pen: roof_plants(pen, HOUSES[n])) & ~tower & ~cap & (light > PANE_DARKEST)
	canvas[planted & ~np.isin(canvas, [*LEAF_RAMP, *GLASS_SLOTS])] = SEDUM_SLOTS[0]
	beside = plants | np.roll(plants, 1, 1) | np.roll(plants, -1, 1)
	tufts = beside & ~tower & ~cap & (raw[..., 0] >= raw[..., 1]) & (light > TUFT_DARKEST)
	canvas[tufts] = LEAF_RAMP[-1]
	panes = tower & (light > PANE_DARKEST)
	canvas[panes] = gemini_cut.nearest(raw[panes] * GLASS_TINT, colours, GLASS_SLOTS)
	canvas[cap] = company_shades(raw)[cap]
	grained = gemini_cut.grain(canvas, colours, GLASS_SLOTS)
	smooth = cap | np.isin(canvas, GLASS_SLOTS)
	canvas = np.where(smooth, grained, canvas).astype(np.uint8)
	canvas[~whole] = 0
	for left, top, fall in house_signs(guide, n):
		put_sign(canvas, left, top, fall)
	return canvas


CAR_SHEETS = {"city_car": "town", "saloon": "town", "hatchback": "family", "estate": "family", "suv": "family"}
PAINT_SHARES = [*["ice", "silver", "wine", "navy", "petrol", "tangerine", "lemon"] * 2, "lilac", "salmon"]
# Sprite rows of a car facing along the scene's x, down right and up left, and along its y, down left and up right.
ALONG_X = (3, 7)
ALONG_Y = (5, 1)


def car_picture(rng: random.Random, colours: np.ndarray, facing: tuple[int, int] = ALONG_X) -> Image.Image:
	body = rng.choice(list(CAR_SHEETS))
	sheet = CAR_SHEETS[body]
	folder = ART / "private_cars" / sheet
	x, y, width, height, _, _ = json.loads((folder / "sprites.json").read_text())[body][rng.choice(facing)]
	indices = np.asarray(Image.open(folder / f"{sheet}_sprites.png").crop((x, y, x + width, y + height)))
	paint = np.arange(256)
	paint[car_paints.COMPANY_SLOTS] = car_paints.PAINTS[rng.choice(PAINT_SHARES)]
	rgb = colours[paint[indices]].astype(np.uint8)
	alpha = np.where((indices == 0) | (indices == 255), 0, 255).astype(np.uint8)
	return Image.fromarray(np.dstack([rgb, alpha]), "RGBA")


def deck_cars(rng: random.Random, guide: Guide, n: int, picture: Image.Image, colours: np.ndarray) -> Image.Image:
	"""Cars nosed up to both seen walls on every deck, in shade and only where the picture shows an open slot."""
	cars = Image.new("RGBA", picture.size)
	x0, y0 = (side * TILE for side in HOUSES[n])
	for storey in range(HOUSE_STOREYS):
		floor = storey * STOREY + 1
		for k in range(7):
			spot = 3.5 + 4 * k
			for x, y, facing in ((spot, HOUSE_HIGH - 4, ALONG_Y), (HOUSE_HIGH - 4, spot, ALONG_X)):
				if rng.random() < DECK_FULL:
					put_car(cars, car_picture(rng, colours, facing), guide, (x0 + x, y0 + y, floor))
	sketch = np.asarray(quarter_tiles.scene(guide))
	slots = np.any([(sketch == np.array(mix(DARK, light))).all(-1) for light in (1, 0.75)], 0)
	seen = np.asarray(picture)[..., :3].max(-1) < SLOT_DARKEST
	pixels = np.asarray(cars).copy()
	pixels[..., :3] = (pixels[..., :3] * SHADE).astype(np.uint8)
	pixels[~(slots & seen)] = 0
	return Image.fromarray(pixels, "RGBA")


def put_car(picture: Image.Image, car: Image.Image, guide: Guide, spot: tuple[float, float, float]) -> None:
	x, y, z = spot
	centre_x = guide.origin[0] + (x - y) * 2
	centre_y = guide.origin[1] + x + y - z - 2
	picture.alpha_composite(car, (round(centre_x - car.width / 2), round(centre_y - car.height / 2)))


# How full each piece of the picture is shown.
FULL = 0.75
DECK_FULL = 0.7
SHADE = 0.55
# A deck slot's pixels are darker than this, which keeps cars off the piers and plants.
SLOT_DARKEST = 84


UPRIGHTS = {"town_lot": town_lot_uprights, "village_lot": village_uprights}
# The road tile's verge between the asphalt and the lot plus the lot's first unit, in units.
VERGE = 6
# How far into each tile the trees leave the aisle clear.
CLEAR_AISLE = 8


def guide_mask(guide: Guide, tiles: list[Tile], draw: Layer) -> np.ndarray:
	layers = quarter_tiles.spread(draw, tiles)
	part = Guide(guide.size, guide.origin, layers, [], "", guide.aspect)
	return np.any([np.asarray(quarter_tiles.scene_layer(part, tile))[..., 3] > 0 for tile in tiles], 0)


def masked(picture: Image.Image, mask: np.ndarray) -> Image.Image:
	pixels = np.asarray(picture).copy()
	pixels[~mask] = 0
	return Image.fromarray(pixels, "RGBA")


def upright_picture(picture: Image.Image, guide: Guide, lot: Lot, upright: Upright) -> Image.Image:
	return masked(picture, guide_mask(guide, lot.tiles, upright.draw))


def aprons(picture: Image.Image, guide: Guide, lot: Lot) -> Image.Image:
	"""Each aisle carried over the road's verge, copied from a stretch of it that no tree covers."""
	x0, y0 = lot.x * TILE, lot.y * TILE

	def aisles(pen: Pen) -> None:
		for column in range(lot.wide):
			x = x0 + column * TILE
			flat(pen, x + EDGE + BAY_DEPTH, x + TILE - EDGE - BAY_DEPTH, y0 + CLEAR_AISLE, y0 + CLEAR_AISLE + VERGE, 0, TARMAC)

	strip = masked(picture, guide_mask(guide, lot.tiles, aisles))
	moved = Image.new("RGBA", picture.size)
	back = CLEAR_AISLE + VERGE - 1
	moved.paste(strip, (back * 2, -back))
	return moved


# A two armed street lamp at game size, which Gemini draws too thick. P is the pole, L the lit glass.
LAMP = (
	".PPPPP.",
	"PP.P.PP",
	"LL.P.LL",
	*["...P..."] * 12,
	"..PPP..",
)
LAMP_COLOURS = {"P": 16, "L": 69}


def lamp_picture(size: tuple[int, int], guide: Guide, spot: tuple[float, float], colours: np.ndarray) -> Image.Image:
	x, y = spot
	picture = Image.new("RGBA", size)
	left = round(guide.origin[0] + (x - y) * 2) - 3
	top = round(guide.origin[1] + x + y) - len(LAMP) + 1
	for row, line in enumerate(LAMP):
		for column, dot in enumerate(line):
			if dot in LAMP_COLOURS:
				picture.putpixel((left + column, top + row), (*map(int, colours[LAMP_COLOURS[dot]]), 255))
	return picture


def piece_picture(name: str, n: int, rng: random.Random, colours: np.ndarray) -> Image.Image:
	"""One cut car park with cars in most of its bays, on the look's whole canvas."""
	_, guide = LOOKS[name]
	indices = np.asarray(Image.open(OUT / name / f"{name}_{n}.png"))
	rgb = colours[indices].astype(np.uint8)
	picture = Image.fromarray(np.dstack([rgb, np.where(indices == 0, 0, 255).astype(np.uint8)]), "RGBA")
	if name == HOUSE:
		picture.alpha_composite(deck_cars(rng, guide, n, picture, colours))
		bays, uprights = [], []
	else:
		picture.alpha_composite(aprons(picture, guide, LOTS[n]))
		bays, uprights = LOTS[n].bays(), UPRIGHTS[name](LOTS[n])
	drawn = [(upright.x + upright.y, upright_picture(picture, guide, LOTS[n], upright)) for upright in uprights]
	if name == "town_lot":
		drawn += [(x + y, lamp_picture(picture.size, guide, (x, y), colours)) for x, y in lamp_spots(LOTS[n])]
	drawn.sort(key=lambda entry: entry[0])
	for spot in sorted(bays, key=lambda bay: bay[0] + bay[1]):
		while drawn and drawn[0][0] <= spot[0] + spot[1]:
			picture.alpha_composite(drawn.pop(0)[1])
		if rng.random() <= FULL:
			put_car(picture, car_picture(rng, colours), guide, spot)
	for _, overlay in drawn:
		picture.alpha_composite(overlay)
	return picture


def scene(shot: Path, bare_shot: Path, out: Path, box: tuple[int, int, int, int], places: list[str]) -> None:
	"""Car parks and their cars laid into a game picture. Trees, the only difference of the two shots, go back on top."""
	colours = quarter_tiles.palette()
	rng = random.Random(7)
	planted = np.asarray(Image.open(shot).convert("RGB"))
	bare = Image.open(bare_shot).convert("RGBA")
	trees = (planted != np.asarray(bare)[..., :3]).any(-1)
	for place in places:
		name, n, x, y = place.split(":")
		_, guide = LOOKS[name]
		corner = HOUSES[int(n)] if name == HOUSE else (LOTS[int(n)].x, LOTS[int(n)].y)
		left = int(x) - guide.origin[0] - (corner[0] - corner[1]) * 32
		top = int(y) - guide.origin[1] - (corner[0] + corner[1]) * 16
		bare.alpha_composite(piece_picture(name, int(n), rng, colours), (left, top))
	picture = Image.fromarray(np.where(trees[..., None], planted, np.asarray(bare)[..., :3]))
	left, top, width, height = box
	cropped = picture.crop((left, top, left + width, top + height))
	cropped.resize((width * 2, height * 2), Image.NEAREST).save(out)


def main() -> None:
	command, *rest = sys.argv[1:]
	if command == "guide":
		guide_all(Path(rest[0]))
	elif command == "draw":
		draw(rest[0], int(rest[1]), Path(rest[2]))
	elif command == "cut":
		cut(rest[0], Path(rest[1]))
	elif command == "scene":
		left, top, width, height = map(int, rest[3].split(","))
		scene(Path(rest[0]), Path(rest[1]), Path(rest[2]), (left, top, width, height), rest[4:])
	else:
		raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
