"""Code-drawn guides for five of the port toolbar icons and the dredge button's candidates. The quay, pier and silos are shapes in game units at K pixels
a unit on pure blue, shrunk to icon size. The tank farm and terminal are placed pixel by pixel on the 20 pixel icon
grid, since a shrink blurs away their details. They replace the first sheets' picks, which blind readers took for a
building, a slab, a lighthouse and a bollard (docs/sets-ports.md Toolbar icons)."""
from collections.abc import Callable

import numpy as np
from PIL import Image, ImageDraw

import airport_icon_layouts as layouts

Colour = tuple[int, int, int]
Point3 = tuple[float, float, float]

K = 6
BLUE: Colour = (0, 0, 255)
MAGENTA: Colour = (255, 0, 255)
WATER: Colour = (46, 116, 118)
CONCRETE: Colour = (196, 192, 180)
WALL: Colour = (110, 108, 104)
DARK: Colour = (34, 34, 36)
BOLLARD_TOP: Colour = (70, 70, 74)
YELLOW: Colour = (236, 196, 40)
CREAM: Colour = (222, 210, 170)
CAP: Colour = (150, 152, 156)
STEEL: Colour = (176, 178, 182)
PILE: Colour = (60, 60, 64)
SILO: Colour = (190, 194, 196)
RING: Colour = (96, 100, 104)


def mix(colour: Colour, light: float) -> Colour:
	red, green, blue = colour
	return min(255, round(red * light)), min(255, round(green * light)), min(255, round(blue * light))


class Pen:
	"""Draws in game units on a canvas whose origin is the scene's (0, 0, 0), K pixels a unit."""

	def __init__(self) -> None:
		self.image = Image.new("RGB", (900, 700), BLUE)
		self.draw = ImageDraw.Draw(self.image)
		self.origin = (450, 400)

	def at(self, x: float, y: float, z: float) -> tuple[float, float]:
		return self.origin[0] + K * 2 * (y - x), self.origin[1] + K * (x + y - z)

	def polygon(self, points: list[Point3], fill: Colour) -> None:
		self.draw.polygon([self.at(*point) for point in points], fill=fill)

	def floor(self, x0: float, x1: float, y0: float, y1: float, z: float, fill: Colour) -> None:
		self.polygon([(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], fill)

	def box(self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, wall: Colour, top: Colour, shade: float = 0.72) -> None:
		"""A box's lit SW face, its shaded SE face and its top."""
		self.polygon([(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)], wall)
		self.polygon([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], mix(wall, shade))
		self.floor(x0, x1, y0, y1, z1, top)

	def cylinder(self, cx: float, cy: float, radius: float, z0: float, z1: float, side: Colour, top: Colour, dark: float = 0.7) -> None:
		"""An upright cylinder, its right side and foot shaded, under an elliptic top."""
		mid, low = self.at(cx, cy, z0)
		_, high = self.at(cx, cy, z1)
		half_w = K * radius * 2 * 1.414
		half_h = half_w / 2
		self.draw.rectangle([mid - half_w, high, mid + half_w, low], fill=side)
		self.draw.ellipse([mid - half_w, low - half_h, mid + half_w, low + half_h], fill=side)
		self.draw.rectangle([mid + half_w * 0.25, high, mid + half_w, low], fill=mix(side, dark))
		self.draw.chord([mid - half_w, low - half_h, mid + half_w, low + half_h], 0, 180, fill=mix(side, 0.85))
		self.draw.pieslice([mid - half_w, low - half_h, mid + half_w, low + half_h], 0, 90, fill=mix(side, dark * 0.9))
		self.draw.ellipse([mid - half_w, high - half_h, mid + half_w, high + half_h], fill=top)

	def ring(self, cx: float, cy: float, radius: float, z: float, fill: Colour) -> None:
		"""A dark band round an upright cylinder's front at height @p z."""
		mid, level = self.at(cx, cy, z)
		half_w = K * radius * 2 * 1.414
		self.draw.chord([mid - half_w, level - half_w / 2, mid + half_w, level + half_w / 2], 0, 180, outline=fill, width=K)

	def cone(self, cx: float, cy: float, radius: float, z0: float, z1: float, fill: Colour) -> None:
		mid, low = self.at(cx, cy, z0)
		_, high = self.at(cx, cy, z1)
		half_w = K * radius * 2 * 1.414
		self.draw.polygon([(mid - half_w, low), (mid, high), (mid + half_w, low)], fill=fill)
		self.draw.polygon([(mid, high), (mid + half_w, low), (mid, low + half_w / 4)], fill=mix(fill, 0.7))

	def rgb(self) -> np.ndarray:
		return np.asarray(self.image).copy()


def quay() -> np.ndarray:
	"""A deep concrete block with its yellow edge line and bollards, its dark wall and fenders over a strip of water."""
	pen = Pen()
	pen.floor(-1, 17, 10, 17, -4, WATER)
	pen.box(-1, 17, -6, 10, -4, 2, WALL, CONCRETE, shade=0.5)
	pen.floor(-1, 17, 6.6, 8, 2, YELLOW)
	for x in (1.5, 7.5, 13.5):
		pen.box(x, x + 2, 8.4, 9.8, 2, 5, DARK, BOLLARD_TOP)
	for x in (2, 8, 14):
		pen.polygon([(x, 10, -3.5), (x + 1.6, 10, -3.5), (x + 1.6, 10, 1.5), (x, 10, 1.5)], DARK)
	return pen.rgb()


def pier() -> np.ndarray:
	"""A narrow deck on tall piles over water, yellow edge lines and bollards on both sides."""
	pen = Pen()
	pen.floor(-1, 17, -2, 18, 0, WATER)
	for y in (1, 7, 13):
		for x in (6.2, 9.8):
			pen.box(x - 0.7, x + 0.7, y - 0.7, y + 0.7, 0, 7, PILE, PILE)
	pen.box(5, 11, -2, 16, 7, 9, WALL, CONCRETE)
	pen.floor(9.6, 10.6, -2, 16, 9, YELLOW)
	pen.floor(5.4, 6.4, -2, 16, 9, YELLOW)
	for y in (2, 9):
		pen.box(5.6, 6.6, y, y + 1, 9, 10.5, DARK, DARK)
		pen.box(9.4, 10.4, y, y + 1, 9, 10.5, DARK, DARK)
	return pen.rgb()


def silos() -> np.ndarray:
	"""Three tall ringed steel silos under cone caps, a broad company coloured conveyor that slopes from their tops to a
	loader. Cream silos read as rolled paper at game size."""
	pen = Pen()
	for x, y in ((11, 4), (4, 11), (12, 12)):
		pen.cylinder(x, y, 3.2, 0, 30, SILO, CAP, dark=0.62)
		for z in (8, 16, 24):
			pen.ring(x, y, 3.2, z, RING)
		pen.cone(x, y, 3.2, 30, 34, CAP)
	pen.polygon([(14, 11, 31), (14, 15, 31), (22, 15, 8), (22, 11, 8)], MAGENTA)
	pen.polygon([(14, 15, 31), (14, 15, 28), (22, 15, 5), (22, 15, 8)], mix(MAGENTA, 0.6))
	pen.box(20, 24, 10, 16, 0, 8, STEEL, CAP)
	return pen.rgb()


SHAPES: dict[str, Callable[[], np.ndarray]] = {"quay": quay, "pier": pier, "silos": silos}


# Palette slots for the icon grid layouts.
NAVY = (129, 130, 128)
RED = (163, 180)
WINDOW = 3
TANK_LEGEND = {"K": 5, "R": 9, "r": 8, "W": 14, "w": 12, "g": 9}
# A big squat tank, its flat grey roof in a dark rim over white walls. Round topped tanks read as buoys, and a
# cluster of small ones as barrels or sacks.
TANK = [
	"...KKKKK...",
	".KKRRRRRKK.",
	"KRRRRRRRRrK",
	"WRRRRRRRRrg",
	"WKRRRRRRrKg",
	"WWKKKKKKKgg",
	"WWWWwwwwggg",
	"WWWWwwwwggg",
	"WWWWwwwwggg",
	".WWWwwwwgg.",
]


def tanks() -> np.ndarray:
	"""Two big tanks, back left and front right, on a sand bund with a company coloured pipe on posts."""
	cell = layouts.blank()
	layouts.box(cell, (0, 14), 2.0, (2.2, 2.6), 2, (layouts.SAND, layouts.EARTH[1], layouts.EARTH[0]))
	tank = layouts.sprite(TANK, TANK_LEGEND)
	layouts.paste(cell, tank, (1, 1))
	layouts.paste(cell, tank, (8, 8))
	cell[14, 1:8] = layouts.COMPANY_FACES[0]
	cell[15, 1:8] = layouts.COMPANY_FACES[2]
	cell[16:18, 2] = 4
	cell[16:18, 6] = 4
	return layouts.outlined(cell)


def windows(cell: np.ndarray, face: np.ndarray) -> None:
	"""A dark window row one pixel under the top edge of each column of @p face."""
	for x in range(layouts.SIZE):
		rows = np.nonzero(face[:, x])[0]
		if rows.size > 1:
			cell[rows.min() + 1, x] = WINDOW


def ferry(cell: np.ndarray, x: int, y: int, scale: float, length: float) -> None:
	"""A ferry along the icon's down right axis, its left ground corner at (@p x, @p y): a navy hull, two white decks
	with dark window rows and a red funnel."""
	layouts.box(cell, (x, y), scale, (1.8, length), 2, (NAVY[1], NAVY[0], NAVY[2]))
	_, left, right = layouts.box(cell, (x, y - 2), scale, (1.8, length), 3, (14, 13, 10))
	windows(cell, left | right)
	_, left, right = layouts.box(cell, (x + 2, y - 5), scale, (1.0, length * 0.6), 2, (14, 13, 10))
	windows(cell, left | right)
	layouts.box(cell, (x + 4, y - 7), scale, (0.5, 0.6), 3, (RED[0], RED[0], RED[1]))


def terminal() -> np.ndarray:
	"""A big white ferry in front of a low glass hall under a company coloured roof band, a gangway from the hall to
	her upper deck. A hall alone reads as a shed or a slab, a small ferry beside one as a harbour office."""
	cell = layouts.blank()
	scale = 1.2
	layouts.box(cell, (7, 8), scale, (1.8, 4.6), 6, (12, layouts.GLASS, 9))
	layouts.box(cell, (7, 2), scale, (0.5, 4.6), 1, layouts.COMPANY_FACES)
	ferry(cell, 0, 17, scale, 6.2)
	layouts.box(cell, (12, 9), scale, (1.0, 0.6), 1, (layouts.GLASS, layouts.GLASS_DARK, layouts.GLASS_DARK))
	return layouts.outlined(cell)


LAYOUTS: dict[str, Callable[[], np.ndarray]] = {"tanks": tanks, "terminal": terminal}


WATER_FACES = (158, 156, 154)
RIPPLE = 160
SAND_FACES = (37, 35, 34)
BRIDGE_FACES = (14, 12, 9)
# A red hull, since a company coloured one sinks into the water when the company colour is blue or green.
HULL_FACES = (164, 163, 181)
DARK_SLOT = 3
ARM_LIT = 6
ARM = 4
ARROW = (194, 193, 192)
# The stock lower land icon's arrow, which the cut water block echoes.
ARROW_DOWN = [
	"..AABb..",
	"..AABb..",
	"..AABb..",
	"..AABb..",
	"AAAABbbb",
	".AAABbb.",
	"..AABb..",
	"...Ab...",
]
ARROW_LEGEND = {"A": ARROW[0], "B": ARROW[1], "b": ARROW[2]}


def points(start: tuple[float, float], end: tuple[float, float]) -> list[tuple[int, int]]:
	"""The pixels on the line from @p start to @p end, given as (x, y)."""
	steps = int(max(abs(end[0] - start[0]), abs(end[1] - start[1]))) + 1
	xs = np.linspace(start[0], end[0], steps + 1)
	ys = np.linspace(start[1], end[1], steps + 1)
	return [(int(x), int(y)) for x, y in zip(xs, ys)]


def sea_bed(cell: np.ndarray, block: tuple[tuple[float, float], tuple[float, float]], left: np.ndarray, right: np.ndarray,
	depth: float) -> None:
	"""Paints the sides @p left and @p right of a water block, the box standing on @p block's ground corner with its
	size, sand coloured up to @p depth pixels above their foot."""
	origin, size = block
	y, x = np.mgrid[0:layouts.SIZE, 0:layouts.SIZE] + 0.5
	foot_left = origin[1] + (x - origin[0]) / 2
	foot_right = origin[1] + size[1] - (x - origin[0] - 2 * size[1]) / 2
	cell[left & (foot_left - y < depth)] = SAND_FACES[1]
	cell[right & (foot_right - y < depth)] = SAND_FACES[2]


def hull(cell: np.ndarray, origin: tuple[float, float], length: float, height: int) -> None:
	"""A red hopper dredger along the up right axis from @p origin, its open hopper full of sand and its white bridge
	under a company coloured roof at the bow."""
	top = layouts.box(cell, origin, 1.0, (length, 1.8), height, HULL_FACES)[0]
	deck = (origin[0], origin[1] - height)
	a, b = layouts.iso(deck, 1.0)
	cell[top & (a > 1.0) & (a < length - 2.0) & (b > 0.3) & (b < 1.5)] = SAND_FACES[0]
	cell[top & (a > 1.0) & (a < length - 2.0) & (b > 0.3) & (b < 0.75)] = SAND_FACES[1]
	bow = length - 1.7
	bridge = (deck[0] + 2 * bow, deck[1] - bow)
	roof, left, right = layouts.box(cell, bridge, 1.0, (1.2, 1.8), 3, BRIDGE_FACES)
	cell[roof] = layouts.COMPANY_FACES[0]
	cell[(left | right) & np.roll(left | right, -1, 0) & ~np.roll(left | right, -2, 0)] = DARK_SLOT


def dredger() -> np.ndarray:
	"""A hopper dredger on a patch of water, its suction arm sloping from the hull's side into the water. Guide (a)
	for the dredge button."""
	cell = layouts.blank()
	water = layouts.box(cell, (0, 12), 1.0, (5.6, 4.4), 1, WATER_FACES)[0]
	a, b = layouts.iso((0, 11), 1.0)
	cell[water & ((np.floor(a * 1.5) + 2 * np.floor(b * 1.5)) % 5 == 0)] = RIPPLE
	hull(cell, (1.5, 11), 5.6, 3)
	for x, y in points((10.0, 9.0), (12.0, 15.0)):
		cell[y, x] = ARM
		cell[y, x + 1] = ARM_LIT
	cell[15:17, 12:15] = DARK_SLOT
	return layouts.outlined(cell)


def water_cut() -> np.ndarray:
	"""A block of water cut open to its sandy bottom, a bold down arrow beside it like the stock lower land icon's. Guide
	(b) for the dredge button."""
	cell = layouts.blank()
	block = ((0.0, 14.0), (3.0, 3.0))
	top, left, right = layouts.box(cell, block[0], 1.0, block[1], 7, WATER_FACES)
	a, b = layouts.iso((0, 7), 1.0)
	cell[top & ((np.floor(a * 1.5) + 2 * np.floor(b * 1.5)) % 5 == 0)] = RIPPLE
	sea_bed(cell, block, left, right, 2.5)
	arrow = layouts.sprite(ARROW_DOWN, ARROW_LEGEND)
	layouts.paste(cell, arrow, (11, 1))
	return layouts.outlined(cell)


def dredger_cut() -> np.ndarray:
	"""A small hopper dredger on a block of water cut open to its sandy bottom, its suction arm reaching down through
	the water to the sand. Guide (c) for the dredge button."""
	cell = layouts.blank()
	block = ((0.0, 12.0), (6.0, 3.0))
	_, left, right = layouts.box(cell, block[0], 1.0, block[1], 6, WATER_FACES)
	sea_bed(cell, block, left, right, 2.0)
	hull(cell, (1, 7.4), 6.5, 2)
	for px, py in points((9.0, 6.0), (8.0, 15.0)):
		cell[py, px] = ARM
	cell[15:17, 7:10] = DARK_SLOT
	return layouts.outlined(cell)


DREDGE_LAYOUTS: dict[str, Callable[[], np.ndarray]] = {"dredge_a": dredger, "dredge_b": water_cut, "dredge_c": dredger_cut}
