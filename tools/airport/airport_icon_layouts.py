"""Code-drawn layouts of five toolbar icons in 2:1 isometric on the 20 pixel grid, as palette slots. They fix what
each icon shows and where, so the six tell apart, and Seedream and Gemini redraw them (docs/sets-airport-icons.md
Toolbar icons)."""
from collections.abc import Callable

import numpy as np

import gemini_cut

SIZE = 20
OUTLINE = 1
ASPHALT = (5, 6, 7)
CONCRETE = (9, 10, 11)
WHITE, WHITE_SHADE, GREY = 14, 12, 9
YELLOW = 66
SAND = 37
EARTH = (61, 62)
GLASS, GLASS_DARK = 158, 155
TANK = (12, 10, 8)
COMPANY_FACES = (205, 203, 200)
TAIL, TAIL_SHADE = 205, 202

PLANE_LEGEND = {"W": WHITE, "w": WHITE_SHADE, "g": GREY, "M": TAIL, "m": TAIL_SHADE}

# The planes stay small, so the slab and the pad under them carry each icon and tell the runway from the stand.
CLIMBING = [
	"..........W",
	"........WWw",
	"M.....WWWw.",
	"MM..WWWWw..",
	"MMWWWWww...",
	".wwwgWW....",
	".....gww...",
]

PARKED = [
	"M..........",
	"MM......ww.",
	"mMWW..ww...",
	".wWWWWWw...",
	".gwwWWWWWW.",
	"ww..wwWWWWg",
	"........gg.",
]


def blank() -> np.ndarray:
	return np.zeros((SIZE, SIZE), np.uint8)


def iso(origin: tuple[float, float], scale: float) -> tuple[np.ndarray, np.ndarray]:
	"""Iso coordinates of each pixel centre from @p origin: a runs up right by (2, -1), b down right by (2, 1)."""
	y, x = np.mgrid[0:SIZE, 0:SIZE].astype(float)
	dx = (x + 0.5 - origin[0]) / scale
	dy = (y + 0.5 - origin[1]) / scale
	return (dx / 2 - dy) / 2, (dx / 2 + dy) / 2


def box(cell: np.ndarray, origin: tuple[float, float], scale: float, size: tuple[float, float], height: int,
	colours: tuple[int, int, int]) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""Paints an iso box standing on its left ground corner.

	Args:
		cell: The icon, painted in place.
		origin: The box's left ground corner in pixels.
		scale: Pixels per iso unit.
		size: Its length along a and width along b, in iso units.
		height: Its height in pixels.
		colours: The top, the lit left face and the dark right face.

	Returns:
		The masks of the top, the left face and the right face.
	"""
	a, b = iso((origin[0], origin[1] - height), scale)
	top = (a >= 0) & (a <= size[0]) & (b >= 0) & (b <= size[1])
	side = np.zeros_like(top)
	for d in range(1, height + 1):
		side[d:] |= top[:-d]
	side &= ~top
	x = np.mgrid[0:SIZE, 0:SIZE][1] + 0.5
	split = origin[0] + 2 * size[1] * scale
	left, right = side & (x < split), side & (x >= split)
	cell[top], cell[left], cell[right] = colours
	return top, left, right


def sprite(rows: list[str], legend: dict[str, int]) -> np.ndarray:
	return np.array([[legend.get(c, 0) for c in row] for row in rows], np.uint8)


def paste(cell: np.ndarray, part: np.ndarray, at: tuple[int, int]) -> None:
	"""Lays @p part on @p cell at (x, y) with a dark line round it, so it stands apart from what lies behind."""
	layer = blank()
	height, width = part.shape
	layer[at[1]:at[1] + height, at[0]:at[0] + width] = part
	drawn = layer > 0
	cell[gemini_cut.grow(drawn, 1) & ~drawn] = OUTLINE
	cell[drawn] = layer[drawn]


def outlined(cell: np.ndarray) -> np.ndarray:
	"""@p cell with a one pixel dark line round its drawn parts. An outline already painted never grows a second ring,
	which would fill the gap under the runway's plane."""
	drawn = (cell > 0) & (cell != OUTLINE)
	out = cell.copy()
	out[gemini_cut.grow(drawn, 1) & ~drawn] = OUTLINE
	return out


def worn(cell: np.ndarray, surface: np.ndarray, a: np.ndarray, b: np.ndarray, step: float, colour: int) -> None:
	"""A regular scatter of @p colour over @p surface, every third iso square of side @p step."""
	cell[surface & ((np.floor(a / step) + np.floor(b / step)) % 3 == 0)] = colour


def runway() -> np.ndarray:
	"""A long low runway slab across the button, plain asphalt so its white centre dashes and threshold bars read, and a
	small plane just lifted off above its far end."""
	cell = blank()
	scale, length, width, height = 1.7, 4.4, 1.35, 2
	origin = (0.3, 18.6)
	top = box(cell, origin, scale, (length, width), height, (ASPHALT[2], 4, 2))[0]
	a, b = iso((origin[0], origin[1] - height), scale)
	middle = width / 2
	cell[top & (np.abs(b - middle) < 0.2) & (a > 1.0) & ((a - 1.0) % 1.0 < 0.6)] = WHITE
	keys = top & (a > 0.15) & (a < 0.6) & (b > 0.15) & (b < width - 0.15) & (np.floor((b - 0.15) / 0.28) % 2 == 0)
	cell[keys] = WHITE
	paste(cell, sprite(CLIMBING, PLANE_LEGEND), (8, 0))
	return outlined(cell)


def taxiway() -> np.ndarray:
	"""A wide asphalt slab bending in an L round the left corner, a yellow centre line through the bend. The bend and
	the yellow line tell it from the straight white-dashed runway."""
	cell = blank()
	scale, length, width = 1.85, 4.2, 1.6
	origin = (0.5, 11)
	legs = [box(cell, origin, scale, (length, width), 2, (ASPHALT[2], 4, 2))[0],
		box(cell, origin, scale, (width, length), 2, (ASPHALT[2], 4, 2))[0]]
	road = legs[0] | legs[1]
	a, b = iso((origin[0], origin[1] - 2), scale)
	worn(cell, road, a, b, 0.25, ASPHALT[1])
	middle = width / 2
	bend = np.hypot(a - width, b - width)
	straight = ((np.abs(b - middle) < 0.22) & (a >= width)) | ((np.abs(a - middle) < 0.22) & (b >= width))
	curve = (np.abs(bend - middle) < 0.22) & (a < width) & (b < width)
	cell[road & (straight | curve)] = YELLOW
	return outlined(cell)


def terminal() -> np.ndarray:
	"""A long low hall across the back, its long front all glass under a company band, a small plane parked before it.
	The hall outweighs the plane, and the plane faces the other way from the stand's, so the two tell apart."""
	cell = blank()
	origin, size, height = (0.5, 12.5), (4.8, 2.2), 5
	left, right = box(cell, origin, 1.0, size, height, (11, 8, 5))[1:]
	y, x = np.mgrid[0:SIZE, 0:SIZE] + 0.5
	front = (origin[0] + 2 * size[1], origin[1] + size[1])
	rise_left = origin[1] + (x - origin[0]) / 2 - y
	rise_right = front[1] - (x - front[0]) / 2 - y
	glazed_right = right & (rise_right > 0.5) & (rise_right < height - 1)
	cell[glazed_right] = GLASS_DARK
	cell[glazed_right & ((x - front[0]) % 3 < 0.9)] = 5
	cell[right & (rise_right >= height - 1)] = COMPANY_FACES[2]
	cell[left & (rise_left > 0.5) & (rise_left < height - 1)] = GLASS
	cell[left & (rise_left >= height - 1)] = COMPANY_FACES[1]
	parked_mirrored = [row[::-1] for row in PARKED]
	paste(cell, sprite(parked_mirrored, PLANE_LEGEND), (8, 12))
	return outlined(cell)


def stand() -> np.ndarray:
	"""A low concrete pad marked by a yellow box and lead-in line, a small plane parked inside the box. The marks show
	round the plane, so it reads parked and not as the runway's plane."""
	cell = blank()
	scale, size, edge, line = 1.75, 2.8, 0.3, 0.16
	top = box(cell, (0.5, 15.5), scale, (size, size), 2, (CONCRETE[1], 7, 5))[0]
	a, b = iso((0.5, 13.5), scale)
	cell[top & ((np.floor(a * 2) + np.floor(b * 2)) % 2 == 0)] = CONCRETE[0]
	near, far = edge, size - edge
	ring = (np.abs(a - near) < line) | (np.abs(a - far) < line) | (np.abs(b - near) < line) | (np.abs(b - far) < line)
	inside = (a > near - line) & (a < far + line) & (b > near - line) & (b < far + line)
	cell[top & ring & inside] = YELLOW
	cell[top & (np.abs(a - size / 2) < line) & (b > far)] = YELLOW
	paste(cell, sprite(PARKED, PLANE_LEGEND), (5, 7))
	return outlined(cell)


def tank(cell: np.ndarray, centre: float, base: float, radius: float, height: float) -> None:
	"""Paints an upright round tank, its front foot at (@p centre, @p base), with a company band and a domed lid."""
	y, x = np.mgrid[0:SIZE, 0:SIZE] + 0.5
	dx = x - centre
	inside = np.abs(dx) <= radius
	curve = np.where(inside, radius / 2 * np.sqrt(np.clip(1 - (dx / radius) ** 2, 0, 1)), 0)
	lid_centre = base - height
	body = inside & (y <= base + curve) & (y >= lid_centre + curve)
	lid = inside & (np.abs(y - lid_centre) <= curve + 0.01)
	third = radius / 3
	face = np.where(dx < -third, 0, np.where(dx <= third, 1, 2))
	band = np.abs(y - (base + curve - 2)) < 0.9
	for n in range(3):
		cell[body & (face == n)] = TANK[n]
		cell[body & (face == n) & band] = COMPANY_FACES[n]
	cell[lid] = WHITE
	cell[body & ~lid & np.roll(lid, 1, axis=0)] = 6
	cell[gemini_cut.grow(body | lid, 1) & ~(body | lid) & (cell != 0)] = OUTLINE


def fuel_farm() -> np.ndarray:
	"""Two big storage tanks on a low pad, which they cover but for its earth bund."""
	cell = blank()
	box(cell, (0, 13), 2.0, (2.5, 2.5), 2, (SAND, EARTH[1], EARTH[0]))
	tank(cell, 13.0, 11.0, 4.5, 5)
	tank(cell, 7.0, 15.0, 4.5, 5)
	return outlined(cell)


LAYOUTS: dict[str, Callable[[], np.ndarray]] = {"runway": runway, "taxiway": taxiway, "terminal": terminal,
	"stand": stand, "fuel_farm": fuel_farm}
