"""Build airport_marks.grf, the code-drawn look of modular airports jgrpp loads at SPR_AIRPORT_MARKS_BASE.

`uv run --with pillow --with numpy airport_marks.py` writes <jgrpp>/media/baseset/airport_marks/ (sheets and nfo) and,
through grfcodec, <jgrpp>/media/baseset/airport_marks.grf (docs/airports-look.md). The sprites are runway paint in
white, taxiway paint in yellow, the windsock in 8 directions, the build view's length ticks and reach marks, then the
same paint for diagonal pieces, each kept to its half of the tile, in the order build_sprites() lists them, which SPR_AIRPORT_* in table/sprites.h follows. Ground marks sit on a flat tile's ground point.
Each is drawn from shapes in tile units, sampled 4 by 4 per pixel, with a dithered edge and a slight grain of the
neighbouring palette shades, so the paint keeps OpenGFX's texture. Each sprite comes in native 4x, 2x and half size,
since halving thin paint loses lines. `--jgrpp <dir>` picks the checkout, jgrpp/ by default. `--preview <png>` also writes
every normal zoom sprite at 4 times size on apron grey.
"""
import argparse
import math
import shutil
import subprocess
import tempfile
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]

# Zoom names by the normal pixels one sprite pixel covers.
ZOOMS = [("normal", 1.0), ("zi2", 0.5), ("zi4", 0.25), ("zo2", 2.0)]
SAMPLES = 4

# Palette ramps as (main, lighter, darker) indices of the DOS palette.
WHITE = (13, 14, 12)
YELLOW = (66, 67, 65)
TICK_LIT = (51, 67, 66)
TICK_FAINT = (9, 10, 8)
RED = (163, 164, 162)
AMBER = (193, 194, 192)
SOCK_ORANGE = (193, 194, 64)
SOCK_WHITE = (14, 15, 13)
POLE = (10, 11, 8)
APRON = 7

# DiagDirection vectors in tile units: NE is -x, SE +y, SW +x, NW -y.
DIAG = [(-1, 0), (0, 1), (1, 0), (0, -1)]
# Direction vectors, N first and clockwise.
COMPASS = [(-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1)]

# Runway paint across the runway, in tile units from its middle.
EDGE_LINE = 6.9
# Runway numbers by the landing direction, and the letters of parallel runways.
NUMBERS = ["05", "14", "23", "32"]
# A diagonal runway's numbers by its landing Direction: east 09, south 18, west 27, north 36.
DIAGONAL_NUMBERS = {2: "09", 4: "18", 6: "27", 0: "36"}
LETTERS = ["L", "C", "R"]

NFO_HEADER = """// Written by tools/airport_marks/airport_marks.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""

# Strokes of each glyph in a box 2 wide and 4 tall, y up.
GLYPHS: dict[str, list[list[tuple[float, float]]]] = {
	"0": [[(0, 0), (2, 0), (2, 4), (0, 4), (0, 0)]],
	"1": [[(1.1, 0), (1.1, 4), (0.3, 3.3)]],
	"2": [[(0, 4), (2, 4), (2, 2), (0, 2), (0, 0), (2, 0)]],
	"3": [[(0, 4), (2, 4), (2, 0), (0, 0)], [(0.5, 2), (2, 2)]],
	"4": [[(0, 4), (0, 1.6), (2, 1.6)], [(1.6, 3.2), (1.6, 0)]],
	"5": [[(2, 4), (0, 4), (0, 2), (2, 2), (2, 0), (0, 0)]],
	"6": [[(2, 4), (0, 4), (0, 0), (2, 0), (2, 2), (0, 2)]],
	"7": [[(0, 4), (2, 4), (0.7, 0)]],
	"8": [[(0, 0), (2, 0), (2, 4), (0, 4), (0, 0)], [(0, 2), (2, 2)]],
	"9": [[(0, 0), (2, 0), (2, 4), (0, 4), (0, 2), (2, 2)]],
	"L": [[(0, 4), (0, 0), (2, 0)]],
	"C": [[(2, 4), (0, 4), (0, 0), (2, 0)]],
	"R": [[(0, 0), (0, 4), (2, 4), (2, 2), (0, 2)], [(0.9, 2), (2, 0)]],
}
GLYPH_WIDTH = 3.0
GLYPH_STROKE = 0.4  # a glyph stroke's half width, in tile units

# A 5 by 7 pixel font for diagonal runways, top row first. A half-tile track leaves too little room for sampled
# strokes. Across a screen-level runway, two digits get 12 pixel rows between the edge lines.
PIXEL_GLYPHS: dict[str, list[str]] = {
	"0": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
	"1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
	"2": [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
	"3": [".###.", "#...#", "....#", "..##.", "....#", "#...#", ".###."],
	"6": ["..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."],
	"7": ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
	"8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
	"9": [".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."],
	"L": ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
	"C": [".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."],
	"R": ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
}
# The same at zoom out 2, drawn in its own pixels, since the 5 by 7 font halved loses every digit.
SMALL_GLYPHS: dict[str, list[str]] = {
	"0": ["###", "#.#", "#.#", "#.#", "###"],
	"1": [".#.", "##.", ".#.", ".#.", "###"],
	"2": ["##.", "..#", ".#.", "#..", "###"],
	"3": ["##.", "..#", ".#.", "..#", "##."],
	"6": [".##", "#..", "###", "#.#", "###"],
	"7": ["###", "..#", ".#.", ".#.", ".#."],
	"8": ["###", "#.#", "###", "#.#", "###"],
	"9": ["###", "#.#", "###", "..#", "##."],
	"L": ["#..", "#..", "#..", "#..", "###"],
	"C": [".##", "#..", "#..", "#..", ".##"],
	"R": ["##.", "#.#", "##.", "#.#", "#.#"],
}


Inside = Callable[[np.ndarray, np.ndarray], np.ndarray]


@dataclass
class Shape:
	"""A test for points in the sprite's own frame: u along its direction from the back edge, v to the right of it."""
	inside: Inside


@dataclass
class GroundMark:
	"""Paint on a flat tile in one colour ramp, laid out along @p direction, a DiagDirection, kept to the half of the
	tile a diagonal piece on @p mask covers when set."""
	direction: int
	ramp: tuple[int, int, int]
	shapes: list[Shape]
	faint: bool = False
	mask: int | None = None


@dataclass
class DiagonalMark:
	"""Paint on a diagonal piece on @p track, an index into HALF_TRACKS, laid out along @p heading, a Direction along the
	track. Its frame runs from the piece's middle like a straight mark's from the tile's: u along the heading with the
	piece spanning 0 to 16, v to the right. Both count a step of half a tile unit in x and in y as one, so the straight
	marks' figures fit the piece. Paint stays in the piece's half of the tile unless @p masked is off."""
	track: int
	heading: int
	ramp: tuple[int, int, int]
	shapes: list[Shape]
	faint: bool = False
	masked: bool = True


@dataclass
class PixelText:
	"""@p chars in the pixel font on a diagonal piece on @p track, upright to a pilot landing towards the Direction
	@p heading, the glyphs side by side across the runway about the piece's middle."""
	track: int
	heading: int
	chars: str
	ramp: tuple[int, int, int] = WHITE


@dataclass
class Windsock:
	"""The windsock's pole and cone, the cone pointing to @p direction, a Direction."""
	direction: int


@dataclass
class Sprite:
	"""One zoom level's pixels by (x, y) relative to the ground point, in that zoom's pixels."""
	pixels: dict[tuple[int, int], int] = field(default_factory=dict)

	def bounds(self) -> tuple[int, int, int, int]:
		if not self.pixels:
			return 0, 0, 0, 0
		xs = [x for x, _ in self.pixels]
		ys = [y for _, y in self.pixels]
		return min(xs), min(ys), max(xs), max(ys)


def rect(u0: float, u1: float, v0: float, v1: float) -> Shape:
	return Shape(lambda u, v: (u >= u0) & (u <= u1) & (v >= v0) & (v <= v1))


def capsule(a: tuple[float, float], b: tuple[float, float], radius: float) -> Shape:
	"""Points within @p radius of the segment a-b, both in (u, v)."""
	ax, ay = a
	dx, dy = b[0] - ax, b[1] - ay
	length2 = dx * dx + dy * dy or 1e-9

	def inside(u: np.ndarray, v: np.ndarray) -> np.ndarray:
		t = np.clip(((u - ax) * dx + (v - ay) * dy) / length2, 0, 1)
		return (u - ax - t * dx) ** 2 + (v - ay - t * dy) ** 2 <= radius * radius
	return Shape(inside)


Point = tuple[float, float]


@dataclass
class Line:
	start: Point
	end: Point


@dataclass
class Arc:
	"""The shorter arc about @p centre from @p start to @p end, both at the same distance from it."""
	centre: Point
	start: Point
	end: Point


def beyond(point: Point, direction: tuple[float, float], reach: float = 0.2) -> Point:
	"""@p point moved @p reach along @p direction, so a line runs on just past a tile edge and meets its neighbour's."""
	length = math.hypot(*direction)
	return point[0] + reach * direction[0] / length, point[1] + reach * direction[1] / length


def bend_arc(edge: Point, along: tuple[float, float], onward: tuple[float, float]) -> tuple[Point, Arc]:
	"""The arc rounding a line that comes along @p along to @p edge and leaves along @p onward at 45 degrees, from 4
	units before the point to 4 after it, as the paving's bend (tools/airport/airport_paving.py). Also its start."""
	reach = 4.0
	radius = reach / math.tan(math.radians(22.5))
	ax, ay = along
	length = math.hypot(*onward)
	bx, by = onward[0] / length, onward[1] / length
	nx, ny = bx - (bx * ax + by * ay) * ax, by - (bx * ax + by * ay) * ay
	norm = math.hypot(nx, ny)
	start = (edge[0] - reach * ax, edge[1] - reach * ay)
	end = (edge[0] + reach * bx, edge[1] + reach * by)
	centre = (start[0] + radius * nx / norm, start[1] + radius * ny / norm)
	return start, Arc(centre, start, end)


def stroke_half(tx: np.ndarray, ty: np.ndarray) -> np.ndarray:
	"""Half width in tile units, across a line with tangent (tx, ty), that keeps it 0.6 pixels each side on screen,
	growing to a pixel as the line turns up the screen, where a stroke sits on a column edge and needs two columns."""
	screen_x = 2 * (ty - tx)
	screen_y = tx + ty
	length = np.hypot(screen_x, screen_y)
	upright = np.abs(screen_y) / np.maximum(length, 1e-9)
	pixels = 0.6 + 0.4 * np.clip((upright - 1 / math.sqrt(5)) / (1 - 1 / math.sqrt(5)), 0, 1)
	# A screen step across the line spans 4 / |screen tangent| tile units, the projection's area over the tangent's length.
	return pixels * length / 4


def stroke_hits(part: Line | Arc, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	if isinstance(part, Line):
		(ax, ay), (bx, by) = part.start, part.end
		dx, dy = bx - ax, by - ay
		length2 = dx * dx + dy * dy
		t = np.clip(((x - ax) * dx + (y - ay) * dy) / length2, 0, 1)
		distance = np.hypot(x - ax - t * dx, y - ay - t * dy)
		root = math.sqrt(length2)
		return distance <= stroke_half(np.full(x.shape, dx / root), np.full(x.shape, dy / root))
	cx, cy = part.centre
	sx, sy = part.start[0] - cx, part.start[1] - cy
	ex, ey = part.end[0] - cx, part.end[1] - cy
	radius = math.hypot(sx, sy)
	turn = np.sign(sx * ey - sy * ex)
	qx, qy = x - cx, y - cy
	sector = (np.sign(sx * qy - sy * qx) == turn) & (np.sign(qx * ey - qy * ex) == turn)
	r = np.maximum(np.hypot(qx, qy), 1e-9)
	return sector & (np.abs(r - radius) <= stroke_half(-qy / r, qx / r))


def world_strokes(parts: list[Line | Arc], on_tile: bool = False) -> list[Shape]:
	"""Lines and arcs given in tile units from the north corner, for a GroundMark laid out along direction 0, whose frame
	maps a tile point (x, y) to u = 16 - x, v = y - 8. With @p on_tile, kept to the tile."""
	def inside(u: np.ndarray, v: np.ndarray) -> np.ndarray:
		x, y = 16 - u, v + 8
		hit = np.zeros(u.shape, dtype=bool)
		for part in parts:
			hit |= stroke_hits(part, x, y)
		if on_tile:
			hit &= (x >= -0.2) & (x <= 16.2) & (y >= -0.2) & (y <= 16.2)
		return hit
	return [Shape(inside)]


def text(chars: str, bottom: float, height: float) -> list[Shape]:
	"""Glyphs side by side across the frame centred on v = 0, their bottom at u = @p bottom, reading up along u."""
	gap = 1.4
	total = len(chars) * GLYPH_WIDTH + (len(chars) - 1) * gap
	scale_v = GLYPH_WIDTH / 2
	scale_u = height / 4
	shapes = []
	for index, char in enumerate(chars):
		left = -total / 2 + index * (GLYPH_WIDTH + gap)
		for stroke in GLYPHS[char]:
			points = [(bottom + gy * scale_u, left + gx * scale_v) for gx, gy in stroke]
			shapes += [capsule(a, b, GLYPH_STROKE) for a, b in zip(points, points[1:])]
	return shapes


def runway_edges() -> list[Shape]:
	return [rect(0, 16, -EDGE_LINE - 0.25, -EDGE_LINE + 0.25), rect(0, 16, EDGE_LINE - 0.25, EDGE_LINE + 0.25)]


def runway_centre() -> list[Shape]:
	return [rect(3, 13, -0.3, 0.3)]


def runway_touchdown() -> list[Shape]:
	return [rect(3.5, 12.5, 2.2, 4.4), rect(3.5, 12.5, -4.4, -2.2)]


def runway_threshold() -> list[Shape]:
	stripes = []
	for k in range(4):
		middle = 1.2 + k * 1.45
		stripes += [rect(0.8, 4.8, middle - 0.42, middle + 0.42), rect(0.8, 4.8, -middle - 0.42, -middle + 0.42)]
	return stripes


def runway_number(number: str, lettered: bool) -> list[Shape]:
	return text(number, 10.0 if lettered else 6.2, 5.6)


def runway_letter(letter: str) -> list[Shape]:
	return text(letter, 5.4, 3.6)


def taxi_arm() -> list[Shape]:
	return [capsule((8, 0), (16.2, 0), 0.32)]


def taxi_curve(direction: int) -> list[Shape]:
	"""A quarter circle from the back edge's middle to the right edge's middle about their shared corner, the line the
	taxiway paving's turn follows (tools/airport/airport_paving.py)."""
	sx, sy = DIAG[direction]
	back = (8 - 8 * sx, 8 - 8 * sy)
	right = (8 + 8 * sy, 8 - 8 * sx)
	corner = (back[0] + 8 * sy, back[1] - 8 * sx)
	return world_strokes([Line(beyond(back, (-sx, -sy)), back), Arc(corner, back, right), Line(right, beyond(right, (sy, -sx)))])


def taxi_bend(direction: int, turn: int) -> list[Shape]:
	"""A straight taxiway's centreline from the tile's middle out through edge @p direction, bending onto the diagonal
	taxiway beyond, which leaves through its edge to the left (@p turn 0) or right (1). Kept to the tile."""
	sx, sy = DIAG[direction]
	ex, ey = DIAG[(direction + (3 if turn == 0 else 1)) % 4]
	edge = (8 + 8 * sx, 8 + 8 * sy)
	start, arc = bend_arc(edge, (sx, sy), (sx + ex, sy + ey))
	return world_strokes([Line((8, 8), start), arc], on_tile=True)


def diagonal_taxi(track: int, end: int, bent: bool) -> list[Shape]:
	"""A diagonal taxiway's centreline from its piece's middle to its @p end th edge, straight on, or bending onto the
	straight taxiway beyond that edge. Kept to the piece's half by the mark's mask."""
	edge_dir = TRACK_EDGES[track][end]
	other = TRACK_EDGES[track][1 - end]
	sx, sy = DIAG[edge_dir]
	ox, oy = DIAG[other]
	edge = (8 + 8 * sx, 8 + 8 * sy)
	middle = TRACK_MIDDLES[track]
	if not bent:
		return world_strokes([Line(middle, beyond(edge, (sx - ox, sy - oy)))])
	_, arc = bend_arc(edge, (-sx, -sy), (ox - sx, oy - sy))
	return world_strokes([arc, Line(arc.end, middle)])


def taxi_hold() -> list[Shape]:
	shapes = [rect(11.9, 12.5, -6, 6), rect(12.9, 13.5, -6, 6)]
	dash = -6.0
	while dash < 6:
		end = min(dash + 1.4, 6)
		shapes += [rect(14.0, 14.6, dash, end), rect(15.0, 15.6, dash, end)]
		dash += 2.4
	return shapes


def stand() -> list[Shape]:
	return [capsule((-0.2, 0), (11.4, 0), 0.32), rect(11.9, 12.7, -2.4, 2.4)]


def tick() -> list[Shape]:
	return [rect(15.3, 16.7, -9.5, 9.5)]


def reach_corners() -> list[Shape]:
	shapes = []
	for cu, su in ((1.4, 1), (14.6, -1)):
		for cv, sv in ((-6.6, 1), (6.6, -1)):
			shapes += [rect(*sorted((cu, cu + su * 3.6)), *sorted((cv - sv * 0.4, cv + sv * 0.4))),
				rect(*sorted((cu - su * 0.4, cu + su * 0.4)), *sorted((cv, cv + sv * 3.6)))]
	return shapes


AXES = [2, 1]  # the frame of a mark along X then Y: SW, then SE

# The half-tile tracks in Track order from TRACK_UPPER, each piece's middle in tile units, and the Directions a runway
# on it is landed towards, in the order of a roll's DiagDirection: SE and NW turn to E and W, NE and SW to N and S.
HALF_TRACKS = ["upper", "lower", "left", "right"]
TRACK_MIDDLES = [(4, 4), (12, 12), (12, 4), (4, 12)]
TRACK_HEADINGS = [(2, 6), (2, 6), (0, 4), (0, 4)]
# Each track's two tile edges as DiagDirections, in their own order.
TRACK_EDGES = [(0, 3), (1, 2), (2, 3), (0, 1)]


def in_half(track: int, wx: np.ndarray, wy: np.ndarray) -> np.ndarray:
	"""Whether points in tile units from the north corner lie in the tile's half a piece on @p track covers."""
	on_tile = (wx >= 0) & (wx <= 16) & (wy >= 0) & (wy <= 16)
	half = [wx + wy <= 16, wx + wy >= 16, wx >= wy, wy >= wx][track]
	return on_tile & half


def line_half(heading: int) -> float:
	"""A line's half width in screen pixels along @p heading. Lines up the screen sit on a pixel edge, so they take two whole columns."""
	return 0.6 if heading in (2, 6) else 1.0


def pixel_scale(heading: int) -> tuple[float, float]:
	"""Normal zoom pixels a unit of u and of v spans along @p heading: east and west lie across the screen, north and south up it."""
	return (2.0, 1.0) if heading in (2, 6) else (1.0, 2.0)


def back_side(track: int, heading: int) -> int:
	"""+1 when the piece's half widens towards -v, so its back edge runs along u = v, else -1 with it along u = -v."""
	dx, dy = COMPASS[heading]
	cx, cy = TRACK_MIDDLES[track]
	# Off the axis, since every half holds its own axis whichever way it widens.
	u, v = 1.0, -7.0
	wx = cx + ((u - 8) * dx + v * dy) / 2
	wy = cy + ((u - 8) * dy - v * dx) / 2
	return 1 if bool(in_half(track, np.array(wx), np.array(wy))) else -1


def diagonal_edges(heading: int) -> list[Shape]:
	_, sv = pixel_scale(heading)
	half = 0.55 / sv
	return [rect(-8, 24, -EDGE_LINE - half, -EDGE_LINE + half), rect(-8, 24, EDGE_LINE - half, EDGE_LINE + half)]


def diagonal_centre(heading: int) -> list[Shape]:
	_, sv = pixel_scale(heading)
	half = line_half(heading) / sv
	return [rect(3, 13, -half, half)]


def diagonal_threshold(track: int, heading: int) -> list[Shape]:
	"""Stripes from the slanted runway end, each starting a little past where the end crosses its line."""
	side = back_side(track, heading)
	stripes = []
	for middle in (1.6, 3.8, 6.0):
		for m in (middle, -middle):
			start = side * m + 0.8
			stripes.append(rect(start, start + 4, m - 0.6, m + 0.6))
	return stripes


def diagonal_tick(heading: int) -> list[Shape]:
	su, sv = pixel_scale(heading)
	return [rect(8 - 0.7 / su, 8 + 0.7 / su, -9.5, 9.5)]


def diagonal_sprites() -> list[GroundMark | DiagonalMark | PixelText]:
	"""The diagonal pieces' paint, after the straight sprites, in SPR_AIRPORT_DIAG_* order."""
	tracks = range(len(HALF_TRACKS))
	along = [TRACK_HEADINGS[t][1] for t in tracks]
	sprites: list[GroundMark | DiagonalMark | PixelText] = []
	sprites += [DiagonalMark(t, along[t], WHITE, diagonal_edges(along[t])) for t in tracks]
	sprites += [DiagonalMark(t, along[t], WHITE, diagonal_centre(along[t])) for t in tracks]
	sprites += [DiagonalMark(t, h, WHITE, diagonal_threshold(t, h)) for t in tracks for h in TRACK_HEADINGS[t]]
	sprites += [PixelText(t, h, DIAGONAL_NUMBERS[h]) for t in tracks for h in TRACK_HEADINGS[t]]
	sprites += [PixelText(t, h, letter) for t in tracks for h in TRACK_HEADINGS[t] for letter in LETTERS]
	sprites += [GroundMark(edge, YELLOW, taxi_hold(), mask=t) for t in tracks for edge in TRACK_EDGES[t]]
	sprites += [DiagonalMark(t, along[t], TICK_FAINT if faint else TICK_LIT, diagonal_tick(along[t]), faint, False) for t in tracks for faint in (False, True)]
	sprites += [GroundMark(0, YELLOW, taxi_bend(d, turn)) for d in range(4) for turn in (0, 1)]
	sprites += [GroundMark(0, YELLOW, diagonal_taxi(t, end, bent), mask=t) for t in tracks for end in (0, 1) for bent in (False, True)]
	return sprites


def build_sprites() -> list[GroundMark | DiagonalMark | PixelText | Windsock]:
	"""Every sprite in SPR_AIRPORT_* order."""
	sprites: list[GroundMark | DiagonalMark | PixelText | Windsock] = []
	sprites += [GroundMark(d, WHITE, runway_edges()) for d in AXES]
	sprites += [GroundMark(d, WHITE, runway_centre()) for d in AXES]
	sprites += [GroundMark(d, WHITE, runway_touchdown()) for d in AXES]
	sprites += [GroundMark(d, WHITE, runway_threshold()) for d in range(4)]
	sprites += [GroundMark(d, WHITE, runway_number(NUMBERS[d], lettered)) for d in range(4) for lettered in (False, True)]
	sprites += [GroundMark(d, WHITE, runway_letter(letter)) for d in range(4) for letter in LETTERS]
	sprites += [GroundMark(d, YELLOW, taxi_arm()) for d in range(4)]
	sprites += [GroundMark(0, YELLOW, taxi_curve(d)) for d in range(4)]
	sprites += [GroundMark(d, YELLOW, taxi_hold()) for d in range(4)]
	sprites += [GroundMark(d, YELLOW, stand()) for d in range(4)]
	sprites += [Windsock(d) for d in range(8)]
	sprites += [GroundMark(d, TICK_FAINT if faint else TICK_LIT, tick(), faint) for d in range(4) for faint in (False, True)]
	sprites += [GroundMark(0, RED, reach_corners()), GroundMark(0, AMBER, reach_corners())]
	return sprites + diagonal_sprites()


def grain(x: np.ndarray, y: np.ndarray, salt: int) -> np.ndarray:
	"""A hash of pixel positions in [0, 1), steady across runs."""
	h = (x.astype(np.uint32) * np.uint32(73856093)) ^ (y.astype(np.uint32) * np.uint32(19349663)) ^ np.uint32(salt * 83492791 & 0xFFFFFFFF)
	h ^= h >> np.uint32(13)
	h *= np.uint32(0x5BD1E995)
	h ^= h >> np.uint32(15)
	return (h & np.uint32(0xFFFF)).astype(np.float64) / 65536.0


def shade(ramp: tuple[int, int, int], x: np.ndarray, y: np.ndarray, salt: int) -> np.ndarray:
	"""The ramp's main shade with one pixel in eight lighter and one in ten darker."""
	pick = grain(x, y, salt + 7)
	return np.where(pick < 0.1, ramp[2], np.where(pick > 0.875, ramp[1], ramp[0]))


def render_ground(mark: GroundMark | DiagonalMark, scale: float, salt: int) -> Sprite:
	if isinstance(mark, DiagonalMark):
		dx, dy = COMPASS[mark.heading]
		cx, cy = TRACK_MIDDLES[mark.track]
		mask = mark.track if mark.masked else None
	else:
		dx, dy = DIAG[mark.direction]
		cx, cy = 8, 8
		mask = mark.mask
	rx, ry = dy, -dx  # the right hand side of a pilot facing the direction
	# The frame's points cover at most the tile and a 2 unit margin, so the sampled screen box is the tile's, widened.
	low_x, high_x = int(-37 / scale) - 1, int(38 / scale) + 1
	low_y, high_y = int(-5 / scale) - 1, int(36 / scale) + 1
	xs = np.arange(low_x, high_x + 1)
	ys = np.arange(low_y, high_y + 1)
	px, py = np.meshgrid(xs, ys)
	covered = np.zeros(px.shape)
	offsets = [(k + 0.5) / SAMPLES - 0.5 for k in range(SAMPLES)]
	for ou in offsets:
		for ov in offsets:
			sx = (px + ou) * scale + (scale - 1) / 2
			sy = (py + ov) * scale + (scale - 1) / 2
			# A flat tile's ground: screen x = 2 (wy - wx) + 0.5, screen y = wx + wy - 1 from its north corner.
			diff = (sx - 0.5) / 2
			total = sy + 1
			wx = (total - diff) / 2
			wy = (total + diff) / 2
			ox, oy = wx - cx, wy - cy
			u = 8 + ox * dx + oy * dy
			v = ox * rx + oy * ry
			hit = np.zeros(px.shape, dtype=bool)
			for shape in mark.shapes:
				hit |= shape.inside(u, v)
			if mask is not None:
				hit &= in_half(mask, wx, wy)
			covered += hit
	covered /= SAMPLES * SAMPLES
	threshold = 0.5 + (grain(px, py, salt) - 0.5) * 0.4
	drawn = covered >= threshold
	if mark.faint:
		drawn &= (px + py) % 2 == 0
	colours = shade(mark.ramp, px, py, salt)
	sprite = Sprite()
	for x, y, c in zip(px[drawn], py[drawn], colours[drawn]):
		sprite.pixels[(int(x), int(y))] = int(c)
	return sprite


def render_windsock(sock: Windsock, scale: float, salt: int) -> Sprite:
	"""A pole 12 pixels tall at normal zoom and a striped cone from its top, drooping slightly, in screen space."""
	wx, wy = COMPASS[sock.direction]
	norm = math.hypot(wx, wy)
	wx, wy = wx / norm, wy / norm
	reach = 4.2  # the cone's length in tile units
	top = (0.0, -12.0)
	tail = (top[0] + 2 * (wy - wx) * reach, top[1] + (wx + wy) * reach + 1.2)
	behind = tail[1] < top[1]
	xs = np.arange(int(-12 / scale) - 1, int(12 / scale) + 2)
	ys = np.arange(int(-20 / scale) - 1, int(2 / scale) + 2)
	px, py = np.meshgrid(xs, ys)
	pole_hits = np.zeros(px.shape)
	cone_hits = np.zeros(px.shape)
	band_sum = np.zeros(px.shape)
	offsets = [(k + 0.5) / SAMPLES - 0.5 for k in range(SAMPLES)]
	ax, ay = top
	ddx, ddy = tail[0] - ax, tail[1] - ay
	length2 = ddx * ddx + ddy * ddy
	for ou in offsets:
		for ov in offsets:
			sx = (px + ou) * scale + (scale - 1) / 2
			sy = (py + ov) * scale + (scale - 1) / 2
			pole_hits += (np.abs(sx) <= 0.55) & (sy <= 0.5) & (sy >= top[1] - 0.5)
			t = ((sx - ax) * ddx + (sy - ay) * ddy) / length2
			dist = np.hypot(sx - ax - t * ddx, sy - ay - t * ddy)
			radius = 1.7 - 0.9 * np.clip(t, 0, 1)
			inside = (t >= 0) & (t <= 1) & (dist <= radius)
			cone_hits += inside
			band_sum += np.where(inside, np.floor(np.clip(t, 0, 0.999) * 4) % 2, 0)
	samples = SAMPLES * SAMPLES
	threshold = 0.5 + (grain(px, py, salt) - 0.5) * 0.3
	pole = pole_hits / samples >= threshold
	cone = cone_hits / samples >= threshold
	white_band = band_sum >= np.maximum(cone_hits, 1) / 2
	cone_colour = np.where(white_band, shade(SOCK_WHITE, px, py, salt), shade(SOCK_ORANGE, px, py, salt))
	pole_colour = np.where(px * scale > 0, POLE[2], POLE[0])
	sprite = Sprite()
	first, second = (cone, pole) if behind else (pole, cone)
	first_colour, second_colour = (cone_colour, pole_colour) if behind else (pole_colour, cone_colour)
	for layer, colours in ((first, first_colour), (second, second_colour)):
		for x, y, c in zip(px[layer], py[layer], colours[layer]):
			sprite.pixels[(int(x), int(y))] = int(c)
	return sprite


# Screen steps of a glyph's up and right, by the Direction the pilot heads when landing on a diagonal runway.
GLYPH_UP = {0: (0, -1), 2: (1, 0), 4: (0, 1), 6: (-1, 0)}
GLYPH_RIGHT = {0: (1, 0), 2: (0, 1), 4: (-1, 0), 6: (0, -1)}


def pixel_text_cells(mark: PixelText, factor: int = 1) -> set[tuple[int, int]]:
	"""The pixels of @p mark at a zoom where one pixel spans @p factor normal ones: the 5 by 7 font at normal zoom, the 3 by 5
	one at zoom out 2. Glyphs sit one normal pixel apart across a runway level on screen, where rows are scarce, and two apart
	otherwise."""
	font = PIXEL_GLYPHS if factor == 1 else SMALL_GLYPHS
	glyph_w = len(font["0"][0])
	glyph_h = len(font["0"])
	gap = (1 if mark.heading in (2, 6) else 2) // factor
	width = len(mark.chars) * glyph_w + (len(mark.chars) - 1) * gap
	cx, cy = TRACK_MIDDLES[mark.track]
	# The piece's middle on screen, half a pixel right of a column, so a text of odd or even width centres on whole pixels.
	middle_x = (2 * (cy - cx) + 0.5) / factor
	middle_y = (cx + cy - 1) / factor
	ux, uy = GLYPH_UP[mark.heading]
	rx, ry = GLYPH_RIGHT[mark.heading]
	cells = set()
	for index, char in enumerate(mark.chars):
		for row, line in enumerate(font[char]):
			for column, cell in enumerate(line):
				if cell != "#":
					continue
				across = index * (glyph_w + gap) + column - (width - 1) / 2
				up = (glyph_h - 1) / 2 - row
				x = math.floor(middle_x + across * rx + up * ux)
				y = math.floor(middle_y + across * ry + up * uy)
				cells.add((x, y))
	# A pixel's middle in normal pixels, where pixel x's own middle is x.
	shift = (factor - 1) / 2
	outside = [c for c in cells if not in_half(mark.track, *screen_to_tile(c[0] * factor + shift, c[1] * factor + shift))]
	if outside:
		raise SystemExit(f"{mark.chars} on track {HALF_TRACKS[mark.track]} leaves its half at {outside}")
	return cells


def screen_to_tile(x: int, y: int) -> tuple[np.ndarray, np.ndarray]:
	"""Tile units from the north corner of the middle of normal zoom pixel (x, y), the inverse of render_ground's mapping."""
	diff = (x - 0.5) / 2
	total = y + 1
	return np.array((total - diff) / 2), np.array((total + diff) / 2)


def render_pixel_text(mark: PixelText, scale: float, salt: int) -> Sprite:
	"""The pixel font as drawn at normal zoom, each pixel a block zoomed in, and the small font at zoom out 2."""
	if scale >= 1.0:
		drawn = pixel_text_cells(mark, int(scale))
	else:
		factor = int(round(1 / scale))
		drawn = {(x * factor + i, y * factor + j) for x, y in pixel_text_cells(mark) for i in range(factor) for j in range(factor)}
	xs = np.array([x for x, _ in drawn])
	ys = np.array([y for _, y in drawn])
	colours = shade(mark.ramp, xs, ys, salt)
	sprite = Sprite()
	for x, y, c in zip(xs, ys, colours):
		sprite.pixels[(int(x), int(y))] = int(c)
	return sprite


def render(item: GroundMark | DiagonalMark | PixelText | Windsock, scale: float, salt: int) -> Sprite:
	if isinstance(item, Windsock):
		return render_windsock(item, scale, salt)
	if isinstance(item, PixelText):
		return render_pixel_text(item, scale, salt)
	return render_ground(item, scale, salt)


def write_grf(palette: list[int], jgrpp: Path, preview: Path | None) -> None:
	gap = 2
	per_row = 8
	items = build_sprites()
	source_dir = jgrpp / "media/baseset/airport_marks"
	source_dir.mkdir(parents=True, exist_ok=True)
	lines: dict[int, list[str]] = {}
	normal_sprites: list[Sprite] = []
	for zoom, scale in ZOOMS:
		sprites = [render(item, scale, number) for number, item in enumerate(items)]
		if scale == 1.0:
			normal_sprites = sprites
		cell_w = max(s.bounds()[2] - s.bounds()[0] + 1 for s in sprites) + gap
		cell_h = max(s.bounds()[3] - s.bounds()[1] + 1 for s in sprites) + gap
		rows = (len(sprites) + per_row - 1) // per_row
		sheet = Image.new("P", (gap + per_row * cell_w, gap + rows * cell_h), 0)
		sheet.putpalette(palette)
		name = "airport_marks.png" if scale == 1.0 else f"airport_marks_{zoom}.png"
		for number, sprite in enumerate(sprites):
			left, top, right, bottom = sprite.bounds()
			x = gap + (number % per_row) * cell_w
			y = gap + (number // per_row) * cell_h
			for (u, v), index in sprite.pixels.items():
				sheet.putpixel((x + u - left, y + v - top), index)
			lead = f"{number:5}" if scale == 1.0 else "    |"
			size = f"{right - left + 1:4} {bottom - top + 1:4} {left:4} {top:4}"
			lines.setdefault(number, []).append(f"{lead} sprites/{name} 8bpp {x:4} {y:4} {size} {zoom}")
		sheet.save(source_dir / name)
	body = "\n".join(line for number in sorted(lines) for line in lines[number])
	(source_dir / "airport_marks.nfo").write_text(NFO_HEADER + body + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		grfcodec = ["grfcodec", "-e", "-g", "2", "airport_marks.grf"]
		subprocess.run(grfcodec, cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "airport_marks.grf", jgrpp / "media/baseset/airport_marks.grf")
	if preview is not None:
		write_preview(normal_sprites, palette, preview)
	print(f"{len(items)} sprites")


def write_preview(sprites: list[Sprite], palette: list[int], path: Path) -> None:
	"""Each sprite on an apron grey diamond, 8 a row, at 4 times size."""
	cell_w, cell_h = 80, 56
	per_row = 8
	rows = (len(sprites) + per_row - 1) // per_row
	sheet = Image.new("P", (per_row * cell_w, rows * cell_h), 1)
	sheet.putpalette(palette)
	for number, sprite in enumerate(sprites):
		ox = (number % per_row) * cell_w + 40
		oy = (number // per_row) * cell_h + 14
		for v in range(32):
			half = v if v < 16 else 31 - v
			for u in range(-2 * half - 1, 2 * half + 2):
				sheet.putpixel((ox + u, oy + v), APRON)
		for (u, v), index in sprite.pixels.items():
			if 0 <= ox + u < sheet.width and 0 <= oy + v < sheet.height:
				sheet.putpixel((ox + u, oy + v), index)
	sheet.resize((sheet.width * 4, sheet.height * 4), Image.NEAREST).save(path)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="jgrpp checkout to write the sheets and grf into")
	parser.add_argument("--preview", type=Path, help="write a 4x preview of the normal zoom sprites here")
	args = parser.parse_args()
	palette_source = args.jgrpp / "media/baseset/openttd/roadstops.png"
	palette = Image.open(palette_source).getpalette()
	if palette is None:
		raise SystemExit(f"{palette_source} has no palette")
	write_grf(palette, args.jgrpp, args.preview)


if __name__ == "__main__":
	main()
