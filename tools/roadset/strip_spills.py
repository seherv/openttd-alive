"""Pavement strips off flat ground (docs/roads-diagonal-drawing.md, paved roadside): the part of a piece's strip that falls on
another tile, and a piece's strip on a sloped tile.

A diagonal run's tile corners lie 5.66 units from its centreline, inside the strip, which runs from the kerb at 5.5 to
8.0. The tile across such a corner is not on the run, so it draws the strip's spill there itself, from each neighbour
whose strip reaches it (spills, the verge casts of road_casts.py). A piece on a slope lies level on its half, but its strip reaches onto the other,
sloped half, so it takes a strip painted on the slope (sloped_strips).
`uv run --with numpy --with pillow --with scipy strip_spills.py` checks that a run's strip stays straight and whole across its
corners.
"""
from collections.abc import Callable
from dataclasses import replace
from functools import cache

import numpy as np
from PIL import Image

from half_piece_curve import EDGE_MIDPOINTS, PIECE_EDGES
from half_piece_sprites import (CLEAR, END_COMBOS, GRASS_GROUND, KERB_HALF_WIDTH, STRIP_HALF_WIDTH, TRACKS, Centreline, Points, Zoomed, cropped_zoom,
	nearest_indices, piece_line, stock)
from junction_sprites import PAINT_ZOOM, ZOOMS, scaled
from road_scene import PROFILES, Road, paint_points

# Slopes in SlopeToSpriteOffset order, as OpenTTD's corner bits W 1, S 2, E 4, N 8 and steep 16.
SLOPES = (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 29, 23, 27, 30)
SLOPE_N, SLOPE_E, SLOPE_S, SLOPE_W = 8, 4, 2, 1
# The slopes a piece tile keeps unlevelled, its piece's half level (rail_cmd.cpp GetRoadHalfFoundation), by track:
# the corner opposite the half up, then the other three up.
PIECE_SLOPES = {"upper": (SLOPE_S, 13), "lower": (SLOPE_N, 7), "left": (SLOPE_E, 11), "right": (SLOPE_W, 14)}
# Each neighbour a strip can spill onto, in DIRECTIONS order: tile x and y offset from the piece's tile.
DIRECTIONS = ((-1, -1), (0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0))
# Above the flat tile's top, the rows a slope's ground can rise to, in 1x pixels: steep slopes reach 16.
RISE = 16


def capped_line(track: str, cap_end: int, far: str) -> Centreline:
	"""@p track's centreline stopping square across its heading at its end @p cap_end, a junction's joint, its other
	end @p far: run on, square or straight (diagonal_junctions.py capped_piece)."""
	ends = ("diagonal", far) if cap_end == 0 else (far, "diagonal")
	line = piece_line(track, ends)
	edges = PIECE_EDGES[track]
	middle = np.array(EDGE_MIDPOINTS[edges[cap_end]])
	heading = np.array(EDGE_MIDPOINTS[edges[1 - cap_end]]) - middle
	heading /= np.linalg.norm(heading)
	return replace(line, cap=(float(middle[0]), float(middle[1]), float(heading[0]), float(heading[1])))


# The other end of an open run, in SPR_ROAD_HALF_PIECE_OPEN order: run on, spread into a straight or a V, square where
# a single piece meets road it cannot spread into, or capped at a junction's joint, each a run as short as one tile
# (DESIGN.md Diagonal roads).
OPEN_FARS = ("diagonal", "straight", "v", "square", "joint")
# The open ends' strip indices, every one of OPEN_FARS.
OPEN_STRIPS = slice(32, 32 + 8 * len(OPEN_FARS))


def open_line(track: str, open_end: int, far: str = "diagonal") -> Centreline:
	"""@p track's centreline ending open at its end @p open_end, where no road meets the run: capped square
	KERB_HALF_WIDTH back from the edge, so the band's corners stay on its own tile (DESIGN.md Diagonal roads). Its other
	end is one of OPEN_FARS."""
	line = capped_line(track, open_end, "diagonal" if far == "joint" else far)
	assert line.cap is not None
	middle_x, middle_y, heading_x, heading_y = line.cap
	cap = (middle_x + KERB_HALF_WIDTH * heading_x, middle_y + KERB_HALF_WIDTH * heading_y, heading_x, heading_y)
	joint = capped_line(track, 1 - open_end, "diagonal").cap if far == "joint" else None
	return replace(line, cap=cap, open_end=True, joint=joint)


@cache
def strip_ends() -> tuple[tuple[str, tuple[str, str]], ...]:
	"""Each strip's track and the shapes it draws its first and second end with, in SPR_ROAD_PAVED_STRIPS order: the 16
	pieces, 8 V ends, 8 square ends, 8 open ends for each of OPEN_FARS, 16 capped pieces and 8 capped pieces whose far
	end spreads. half_piece_tables.py writes the game's pick of a strip by end kinds from it."""
	def at(end: int, shape: str, far: str) -> tuple[str, str]:
		return (shape, far) if end == 0 else (far, shape)
	items = [(track, ("diagonal", "diagonal")) for track in TRACKS]
	items += [(track, combo) for track in TRACKS for combo in END_COMBOS]
	items += [(track, at(end, "v", "diagonal")) for track in TRACKS for end in (0, 1)]
	items += [(track, at(end, "square", "diagonal")) for track in TRACKS for end in (0, 1)]
	items += [(track, at(end, "open", far)) for far in OPEN_FARS for track in TRACKS for end in (0, 1)]
	items += [(track, at(end, "capped", far)) for far in ("diagonal", "square") for track in TRACKS for end in (0, 1)]
	items += [(track, at(end, "capped", "straight")) for track in TRACKS for end in (0, 1)]
	return tuple(items)


@cache
def strip_lines() -> tuple[tuple[str, Centreline], ...]:
	"""Each strip's track and centreline in SPR_ROAD_PAVED_STRIPS order (strip_ends)."""
	def line(track: str, ends: tuple[str, str]) -> Centreline:
		for shape, draw in (("open", open_line), ("capped", capped_line)):
			if shape in ends:
				end = ends.index(shape)
				return draw(track, end, ends[1 - end])
		return piece_line(track, ends)
	return tuple((track, line(track, ends)) for track, ends in strip_ends())


def slope_height(slope: int, x: Points, y: Points) -> Points:
	"""Ground height in 1x pixels over the tile's lowest corner at tile points (@p x, @p y), GetPartialPixelZ unrounded."""
	s, d = x + y, y - x
	steep = {29: 32 - s, 30: 16 + d, 23: s, 27: 16 - d}
	if slope in steep:
		return steep[slope] / 2
	corners = {SLOPE_N: (16 - s), SLOPE_S: (s - 16), SLOPE_E: d, SLOPE_W: -d}
	up = [corner for corner in (SLOPE_N, SLOPE_E, SLOPE_S, SLOPE_W) if slope & corner]
	if len(up) == 1:
		return np.maximum(0, corners[up[0]]) / 2
	if len(up) == 3:
		down = next(corner for corner in (SLOPE_N, SLOPE_E, SLOPE_S, SLOPE_W) if not slope & corner)
		return 8 - np.maximum(0, corners[down]) / 2
	if len(up) == 2:
		first, second = up
		if {first, second} in ({SLOPE_N, SLOPE_S}, {SLOPE_E, SLOPE_W}):
			return np.abs(corners[first]) / 2
		# Two corners beside each other: the height rises linearly toward their edge.
		return (corners[first] + corners[second] + 16) / 4
	return np.zeros_like(s)


@cache
def surface_points(slope: int, zoom: int) -> tuple[Points, Points, np.ndarray]:
	"""Tile x and y of each pixel centre of a ground sprite on @p slope at @p zoom, RISE rows taller than a flat one and
	offset (-31 * zoom, -RISE * zoom), and which pixels have a tile point."""
	return ground_points(lambda x, y: slope_height(slope, x, y), zoom)


def ground_points(ground: Callable[[Points, Points], Points], zoom: int) -> tuple[Points, Points, np.ndarray]:
	"""surface_points for any @p ground height in 1x pixels at tile points, rising with x + y along each column."""
	width, height = 64 * zoom, (31 + RISE) * zoom
	columns, rows = np.meshgrid((np.arange(width) + 0.5) / zoom - 0.5, (np.arange(height) + 0.5) / zoom - 0.5 - RISE)
	d = (columns[0] - 31.5) / 2
	# Each column's screen row grows with x + y on any slope, so it inverts by interpolation.
	s_samples = np.linspace(-1.0, 33.0, 1361)
	x = np.full(rows.shape, np.nan)
	y = np.full(rows.shape, np.nan)
	for column, diff in enumerate(d):
		s_column = s_samples
		row_column_raw = s_column - 1 - ground((s_column - diff) / 2, (s_column + diff) / 2)
		# A side ground switching ground at the vertex can fold a column back up; interp needs rows that only grow, so
		# a fold keeps its rear branch.
		row_column = np.maximum.accumulate(row_column_raw)
		s = np.interp(rows[:, column], row_column, s_column, left=np.nan, right=np.nan)
		x[:, column] = (s - diff) / 2
		y[:, column] = (s + diff) / 2
	return np.nan_to_num(x), np.nan_to_num(y), ~np.isnan(x)


@cache
def ground_outline(slope: int, zoom: int) -> np.ndarray:
	"""Which pixels of a surface_points canvas OpenGFX's grass ground on @p slope covers, since its sloped outline
	rounds a pixel or two off the computed one."""
	image, xoffs, yoffs = stock()[GRASS_GROUND + SLOPES.index(slope)]
	drawn = scaled((np.array(image) != CLEAR).astype(np.uint8), zoom).astype(bool)
	outline = np.zeros(((31 + RISE) * zoom, 64 * zoom), bool)
	top, left = (yoffs + RISE) * zoom, (xoffs + 31) * zoom
	outline[top:top + drawn.shape[0], left:left + drawn.shape[1]] = drawn
	return outline


def strip_reach(track: str, line: Centreline) -> tuple[int, int]:
	"""The centreline points of @p line nearest its track's two edges, in order: a spill draws only between them."""
	low, high = sorted(nearest_indices(np.array([EDGE_MIDPOINTS[edge] for edge in PIECE_EDGES[track]]), line.points))
	return int(low), int(high)


def strip_paint(track: str, line: Centreline, x: Points, y: Points, keep: np.ndarray, spill: bool) -> tuple[np.ndarray, np.ndarray]:
	"""The paved strip of @p line at its tile's points (@p x, @p y) where @p keep: each pixel's colour and whether the
	strip covers it. A @p spill keeps only the stretch between the line's two edges, since past them the next tile on
	the run draws its own strip."""
	low, high = strip_reach(track, line)
	reach = line.points[low:high + 1]
	near = keep & (x >= reach[:, 0].min() - STRIP_HALF_WIDTH - 1) & (x <= reach[:, 0].max() + STRIP_HALF_WIDTH + 1)
	near &= (y >= reach[:, 1].min() - STRIP_HALF_WIDTH - 1) & (y <= reach[:, 1].max() + STRIP_HALF_WIDTH + 1)
	value = np.full(x.shape, CLEAR, np.uint8)
	covered = np.zeros(x.shape, bool)
	if not near.any():
		return value, covered
	near_x, near_y = x[near], y[near]
	road = Road(line, PROFILES["paved"])
	field = road.field(near_x, near_y)
	near_value, on_strip = paint_points(road, "paved", near_x, near_y, 1, "strip", field=field)
	if spill:
		on_strip &= (field.nearest > low) & (field.nearest < high)
	value[near] = near_value
	covered[near] = on_strip
	return value, covered


def open_edge_offset(track: str, line: Centreline) -> tuple[int, int] | None:
	"""The tile offset across the edge @p line's open end faces, or None for a line with no open end."""
	if not line.open_end:
		return None
	assert line.cap is not None
	cap, heading = np.array(line.cap[:2]), np.array(line.cap[2:])
	edge = next(edge for edge in PIECE_EDGES[track] if (np.array(EDGE_MIDPOINTS[edge]) - cap) @ heading < 0)
	return EDGE_OFFSETS[edge]


def tip_paint(track: str, line: Centreline, x: Points, y: Points, keep: np.ndarray, zoom: int, shift: tuple[int, int]) -> tuple[np.ndarray, np.ndarray]:
	"""The kerb of @p track's @p line that falls on the tile @p shift points off the line's, at that tile's points
	(@p x, @p y) where @p keep, at @p zoom, where it differs from the same line run on at its ends, which the run's
	tiles draw anyway: each pixel's colour and whether the kerb covers it. Across an open end no run tile lies, so the
	whole kerb draws there: its corner by the tile's north or south vertex falls in that tile's tip pixel. Only the kerb
	between the track's edges, as a spill, since past them the next tile draws its own. The grain keys on the receiving
	tile's own points, so it matches that tile's kerbs."""
	value = np.full(x.shape, CLEAR, np.uint8)
	covered = np.zeros(x.shape, bool)
	line_x, line_y = x[keep] + shift[0], y[keep] + shift[1]
	grain = (x[keep], y[keep])
	road = Road(line, PROFILES["paved"])
	field = road.field(line_x, line_y)
	kerb, on = paint_points(road, "paved", line_x, line_y, zoom, "kerb", grain=grain, field=field)
	low, high = strip_reach(track, line)
	on &= (field.nearest > low) & (field.nearest < high)
	if on.any() and (shift[0] // 16, shift[1] // 16) != open_edge_offset(track, line):
		run_on = Road(replace(line, cap=None, open_end=False, joint=None), PROFILES["paved"])
		alone, alone_on = paint_points(run_on, "paved", line_x, line_y, zoom, "kerb", grain=grain)
		on &= ~alone_on | (alone != kerb)
	value[keep] = np.where(on, kerb, CLEAR)
	covered[keep] = on
	return value, covered


def side_height(slope: int, vertex: tuple[int, int], side: tuple[int, int]) -> Callable[[Points, Points], Points]:
	"""Ground height over a corner tile of @p slope, in its frame, as the run tile across its edge through @p vertex and
	@p side lays it: that edge's two corners as the corner tile has them, its other two at the vertex's height."""
	low = float(slope_height(slope, np.array(vertex[0], float), np.array(vertex[1], float)))
	high = float(slope_height(slope, np.array(side[0], float), np.array(side[1], float)))
	# The run tile lies across the edge, so its frame is the corner tile's shifted by a tile away from the edge.
	edge_axis = 0 if side[0] == vertex[0] else 1
	offset = [0, 0]
	offset[edge_axis] = 16 if vertex[edge_axis] == 0 else -16
	corner = (side[0] + offset[0], side[1] + offset[1])
	bit = {(0, 0): SLOPE_N, (16, 0): SLOPE_W, (0, 16): SLOPE_E, (16, 16): SLOPE_S}[corner]
	run_slope = bit if high > low else (SLOPE_N | SLOPE_W | SLOPE_E | SLOPE_S) ^ bit
	scale = abs(high - low) / TILE_HEIGHT
	base = min(low, high)
	return lambda x, y: base + scale * slope_height(run_slope, x + offset[0], y + offset[1])


def side_ground(slope: int, offset: tuple[int, int]) -> Callable[[Points, Points], Points]:
	"""The ground a spill on a corner tile of @p slope, @p offset tiles off its run tile, lies on: the run tiles' beside
	the shared vertex carried on into it, each over the half nearer its edge. Draped on the corner tile's own ground, a
	spill there kinks the strip's outer edge in a V at the vertex wherever those tiles' strips lie higher or lower
	(DESIGN.md Diagonal roads)."""
	vertex = (0 if offset[0] > 0 else 16, 0 if offset[1] > 0 else 16)
	sides = ((vertex[0], 16 - vertex[1]), (16 - vertex[0], vertex[1]))
	grounds = [side_height(slope, vertex, side) for side in sides]

	def ground(x: Points, y: Points) -> Points:
		nearer_first = np.abs(x - vertex[0]) <= np.abs(y - vertex[1])
		return np.where(nearer_first, grounds[0](x, y), grounds[1](x, y))

	return ground


@cache
def side_points(slope: int, offset: tuple[int, int], zoom: int) -> tuple[Points, Points, np.ndarray]:
	"""surface_points on side_ground, for a corner spill on @p slope at @p offset."""
	return ground_points(side_ground(slope, offset), zoom)


def paint_surface(track: str, line: Centreline, slope: int, offset: tuple[int, int], name: str, tip: bool = False) -> Zoomed | None:
	"""@p track's strip along @p line painted on a tile of @p slope lying @p offset tiles from the line's own: its spill
	there, or with no offset its own strip on that slope, or with @p tip only its open end's kerb. None when nothing
	falls there at any zoom."""
	spill = offset != (0, 0)
	paints = {}
	for zoom in ZOOMS:
		paint_zoom = PAINT_ZOOM[zoom]
		x, y, mapped = surface_points(slope, paint_zoom)
		if spill and not tip and 0 not in offset:
			x, y, mapped = side_points(slope, offset, paint_zoom)
		# Clip to the ground outline only, as a piece's own strip does. From 2x up, the computed tile edge steps apart
		# from the scaled 1x outline, and clipping to both left grass specks where two tiles' strips meet.
		keep = mapped & ground_outline(slope, paint_zoom)
		tile_x, tile_y = x + 16 * offset[0], y + 16 * offset[1]
		if tip:
			paints[zoom] = tip_paint(track, line, x, y, keep, zoom, (16 * offset[0], 16 * offset[1]))
			continue
		paints[zoom] = strip_paint(track, line, tile_x, tile_y, keep, spill)
	empty = [zoom for zoom, (_, covered) in paints.items() if not covered.any()]
	if len(empty) == len(ZOOMS):
		return None
	result: Zoomed = {}
	for zoom, (value, covered) in paints.items():
		# A sprite slot holds every zoom, so a spill only a finer pixel grid reaches takes a clear sprite where it misses.
		if zoom in empty:
			result[zoom] = clear_sprite()
			continue
		painted = scaled(np.where(covered, value, CLEAR).astype(np.uint8), zoom // PAINT_ZOOM[zoom])
		image, xoffs, yoffs = cropped_zoom(painted, zoom, name)
		result[zoom] = (image, xoffs, yoffs - RISE * zoom)
	return result


def clear_sprite() -> tuple[Image.Image, int, int]:
	return Image.new("P", (1, 1), CLEAR), 0, 0


def zoomed_key(item: Zoomed) -> tuple:
	return tuple((zoom, image.size, image.tobytes(), xoffs, yoffs) for zoom, (image, xoffs, yoffs) in sorted(item.items()))


def clear_zoomed() -> Zoomed:
	return {zoom: clear_sprite() for zoom in ZOOMS}


def slope_shape(items: list[Zoomed | None]) -> tuple | None:
	"""The one rule for every family on SLOPES (spills, tips, sloped strips): a sprite exists when it draws on any slope,
	and its key is what it draws on all 19, so two only alike on flat ground never share slots."""
	if all(item is None for item in items):
		return None
	return tuple(zoomed_key(item if item is not None else clear_zoomed()) for item in items)


# Every slope maps a sprite's pixels to points of the same tile square, so a strip none of whose dense points falls on a
# neighbour's square spills nothing there on any slope.
DENSE = np.meshgrid(np.linspace(-0.5, 16.5, 171), np.linspace(-0.5, 16.5, 171))


def reaches(index: int, offset: tuple[int, int]) -> bool:
	track, line = strip_lines()[index]
	x, y = DENSE[0].ravel() + 16 * offset[0], DENSE[1].ravel() + 16 * offset[1]
	keep = np.ones(x.shape, bool)
	return bool(strip_paint(track, line, x, y, keep, True)[1].any())


# SPR_ROAD_SLOPED_STRIPS covers the strips a piece tile on a slope can take: the 16 pieces, 8 V ends, 8 square ends and
# the open ends but those capped at a junction's joint, since a junction tile is flat.
SLOPED_STRIP_COUNT = 32 + 8 * OPEN_FARS.index("joint")
# The first capped strip, after the open ones.
CAPPED_STRIPS_START = OPEN_STRIPS.stop


def sloped_strips() -> list[Zoomed]:
	"""SPR_ROAD_SLOPED_STRIPS: per strip index below SLOPED_STRIP_COUNT, its strip on its track's PIECE_SLOPES, drawn at
	the tile's lowest corner in place of the flat strip at its half's height."""
	items = []
	for index, (track, line) in enumerate(strip_lines()[:SLOPED_STRIP_COUNT]):
		for slope in PIECE_SLOPES[track]:
			strip = paint_surface(track, line, slope, (0, 0), f"strip {index} on {slope}")
			if strip is None:
				raise SystemExit(f"strip {index} is empty on slope {slope}")
			items.append(strip)
	return items


Height = Callable[[int, int], int]
# Screen offset of each corner's height from the tile's north corner, OpenTTD's TILE_HEIGHT in 1x pixels.
TILE_HEIGHT = 8
# The ground a run can lie in, as corner height by corner (x, y): flat, or for an upper and lower run along a trench or
# a ridge that puts every piece on its PIECE_SLOPES, or one vertex line raised beside it, which puts one row on them and
# the corner tiles past it on ground falling away, and the same for a left and right run.
GROUNDS: dict[str, tuple[Height, Height]] = {
	"flat": (lambda x, y: 0, lambda x, y: 0),
	"trench": (lambda x, y: int(x + y >= 2 or x + y <= -1), lambda x, y: int(x - y >= 2 or x - y <= -1)),
	"ridge": (lambda x, y: int(x + y in (0, 1)), lambda x, y: int(x - y in (0, 1))),
	"far line": (lambda x, y: int(x + y == 2), lambda x, y: int(x - y == 2)),
	"near line": (lambda x, y: int(x + y == -1), lambda x, y: int(x - y == -1)),
}
EDGE_OFFSETS = ((-1, 0), (0, 1), (1, 0), (0, -1))


def tile_slope(height: Height, tx: int, ty: int) -> tuple[int, int]:
	"""The slope of tile (@p tx, @p ty) under corner @p height, and its lowest corner's height."""
	corners = {SLOPE_N: height(tx, ty), SLOPE_W: height(tx + 1, ty), SLOPE_E: height(tx, ty + 1), SLOPE_S: height(tx + 1, ty + 1)}
	low = min(corners.values())
	return sum(bit for bit, value in corners.items() if value > low), low


@cache
def painted_spill(index: int, slope: int, offset: tuple[int, int]) -> Zoomed | None:
	track, line = strip_lines()[index]
	return paint_surface(track, line, slope, offset, f"strip {index} at {offset} on {slope}")


def surface(index: int, slope: int, offset: tuple[int, int]) -> Zoomed:
	"""Strip @p index painted as paint_surface does, for a tile the game draws it on: clear for a spill that misses the
	tile's slope, never for a piece's own strip."""
	painted = painted_spill(index, slope, offset)
	if painted is not None:
		return painted
	if offset == (0, 0):
		raise SystemExit(f"strip {index} on slope {slope} is empty")
	return clear_zoomed()


def run_masks(run: list[tuple[int, int, int]], height: Height, zoom: int) -> np.ndarray:
	"""Every strip pixel of a run of (tile x, tile y, strip index) on corner @p height and of the spills its neighbours
	draw, each sloped tile with the sprite the game picks for it, as one mask on a canvas framing the run."""
	on_run = {(tx, ty) for tx, ty, _ in run}
	placed: list[tuple[int, int, Zoomed]] = []
	for tx, ty, index in run:
		placed.append((tx, ty, surface(index, tile_slope(height, tx, ty)[0], (0, 0))))
		for dx, dy in DIRECTIONS:
			if (tx + dx, ty + dy) in on_run or not reaches(index, (dx, dy)):
				continue
			slope = tile_slope(height, tx + dx, ty + dy)[0]
			placed.append((tx + dx, ty + dy, surface(index, slope, (dx, dy))))
	origin_x = min(16 * 2 * (ty - tx) for tx, ty, _ in placed) - 64
	origin_y = min(16 * (tx + ty) for tx, ty, _ in placed) - 48
	width = max(16 * 2 * (ty - tx) for tx, ty, _ in placed) - origin_x + 64
	height_px = max(16 * (tx + ty) for tx, ty, _ in placed) - origin_y + 64
	mask = np.zeros((height_px * zoom, width * zoom), bool)
	for tx, ty, item in placed:
		image, xoffs, yoffs = item[zoom]
		left = (32 * (ty - tx) - origin_x + 31) * zoom + xoffs
		top = (16 * (tx + ty) - TILE_HEIGHT * tile_slope(height, tx, ty)[1] - origin_y) * zoom + yoffs
		pixels = np.array(image) != CLEAR
		mask[top:top + pixels.shape[0], left:left + pixels.shape[1]] |= pixels
	return mask


def end_variants(track: str, end: int, sloped: bool) -> dict[str, int]:
	"""The strip indices a piece of @p track can take with its end @p end ending the run: square, V, open, spread and
	capped at a joint. A sloped tile takes only the first SLOPED_STRIP_COUNT strips."""
	track_index = TRACKS.index(track)
	variants = {"V": 16 + 2 * track_index + end, "square": 24 + 2 * track_index + end, "open": 32 + 2 * track_index + end}
	if sloped:
		return variants
	return variants | {"spread": 4 + 3 * track_index + (1 if end == 0 else 0), "capped": CAPPED_STRIPS_START + 2 * track_index + end}


def free_end(run: list[tuple[int, int, int]], position: int) -> int | None:
	"""Which end of the run's tile at @p position no run tile joins, if one."""
	tx, ty, index = run[position]
	on_run = {(x, y) for x, y, _ in run}
	track = strip_lines()[index][0]
	for end, edge in enumerate(PIECE_EDGES[track]):
		dx, dy = EDGE_OFFSETS[edge]
		if (tx + dx, ty + dy) not in on_run:
			return end
	return None


def edge_problems(mask: np.ndarray, horizontal: bool, zoom: int, trim: int) -> list[str]:
	"""Steps along a run's two outer strip edges, each side taken above or below the run's middle: within the middle
	half they stay within a pixel, and short of the @p trim lines at each end where the strip ends, they move at most a
	pixel per zoom from line to line with no line missing and no pixel missing inside the strip."""
	lines = mask.T if horizontal else mask
	centre = int(np.mean(np.nonzero(lines.any(0))[0]))
	problems = []
	for side, half in (("first", lines[:, :centre]), ("last", lines[:, centre:])):
		covered = np.nonzero(half.any(1))[0]
		inner = covered[(covered >= covered[0] + trim) & (covered <= covered[-1] - trim)]
		gaps = inner[-1] - inner[0] + 1 - len(inner)
		if gaps:
			problems.append(f"the {side} strip has {gaps} lines missing")
		edge = np.array([np.nonzero(half[line])[0][0 if side == "first" else -1] for line in inner])
		middle = edge[len(edge) // 4:3 * len(edge) // 4]
		spread = int(middle.max() - middle.min())
		if spread > zoom:
			problems.append(f"the {side} strip edge steps {spread} px along the run")
		jumps = np.abs(np.diff(edge))[np.diff(inner) == 1]
		if jumps.size and jumps.max() > zoom:
			problems.append(f"the {side} strip edge jumps {int(jumps.max())} px between lines")
		holes = sum(int(np.ptp(np.nonzero(half[line])[0])) + 1 - int(np.count_nonzero(half[line])) for line in inner)
		if holes:
			problems.append(f"the {side} strip has {holes} px missing inside it")
	return problems


def check() -> int:
	"""Count the runs whose strip edges step: 6 run-on pieces each way, flat or in a trench or on a ridge, each run end
	plain or square, V, spread or capped, at 1x and 2x."""
	runs = {
		"upper and lower": [(step, -step, 0) for step in range(6)] + [(step, -step - 1, 1) for step in range(6)],
		"left and right": [(step, step, 2) for step in range(6)] + [(step + 1, step, 3) for step in range(6)],
	}
	problems = 0
	cases = 0
	for name, run_full in runs.items():
		horizontal = name == "upper and lower"
		for ground, heights in GROUNDS.items():
			height = heights[0 if horizontal else 1]
			for run in (run_full, run_full[1:], run_full[:-1]):
				for position, (tx, ty, index) in enumerate(run):
					end = free_end(run, position)
					if end is None:
						continue
					track = strip_lines()[index][0]
					variants = {"run on": index} | end_variants(track, end, ground != "flat")
					for variant, variant_index in variants.items():
						varied = list(run)
						varied[position] = (tx, ty, variant_index)
						for zoom in (1, 2):
							cases += 1
							# Past an end tile's middle its strip turns to meet what lies beyond, which the run leaves out.
							for problem in edge_problems(run_masks(varied, height, zoom), horizontal, zoom, 16 * zoom):
								problems += 1
								print(f"{name} {ground}, {track} at ({tx}, {ty}) {variant} at {zoom}x: {problem}")
	print(f"strip spills: {cases} runs, {problems} run edges stepping")
	# The family raises where a sprite it needs draws nothing on the slopes it is drawn on.
	print(f"sloped strips: {len(sloped_strips())}")
	return problems


if __name__ == "__main__":
	raise SystemExit(1 if check() else 0)
