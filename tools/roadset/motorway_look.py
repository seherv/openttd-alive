"""The look check: paints motorway groups on the painter's own layers (ground and rails apart) at 1x and 2x and
measures them against the section in motorway_section.py, with the straight's cut as the control. An element is known
by its slot and layer, never by colour. Prints one line per flag and exits 1 on any.

Run from tools/roadset with PYTHONPATH=.: `motorway_look.py [--rows K1,K4] [--workers N] [--plant]`. `--plant` paints
the control group with one planted fault at a time and fails unless each fault's own measure flags it.
"""
import argparse
import ast
import hashlib
import math
import multiprocessing
import os
import pickle
import sys
import time
from collections import Counter, defaultdict
from collections.abc import Callable
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field, replace
from functools import cache
from pathlib import Path
from types import CodeType

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

import motorway_cut_check as check
import motorway_pieces as mp
import motorway_section as ms
import motorway_tiles as mt
from motorway_tiles import CANVAS, TOP
from half_piece_sprites import Centreline
from road_scene import cap_along, centreline_arc
from strip_spills import strip_ends, strip_lines

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "industrysets"))
from gemini_cut import GRASS_GREENS  # noqa: E402

PAINT = np.array(mp.PAINT_SLOTS)
ASPHALT_OR_PAINT = np.arange(1, 16)
LANE_ASPHALT = np.arange(1, 12)
GREENS = np.array(GRASS_GREENS)
# Palette slots the base set uses for greens, any of them outside GRASS_GREENS is off the grass's palette.
ALL_GREENS = np.arange(80, 104)
RUNS = range(0, 4)
# Pieces with one straight end, a bend into a straight (6, 9, 12 and 15 are square ends).
BENDS = (4, 5, 7, 8, 10, 11, 13, 14)
CAPS = range(32, 40)
STUBS = range(40, 48)
# Jog limits by zoom (L1), and the half pixel L2 allows, an exact half pixel included past float noise.
STEP_LIMIT = {1: 0.8, 2: 0.9}
SECTION_LIMIT = 0.5 + 1e-9
# A 1 px upright beam sits on whole columns, so its centre lies up to half a pixel off its line, and place_heights
# snaps points to 1/1024 px. L2 takes a rail's half pixel inclusive.
RAIL_LIMIT = SECTION_LIMIT + 1 / 1024
DASH_LIMIT = 1.0
BAND = (4.0, 9.5)
LINE_BAND = (4.4, 6.0)
RAIL_BAND = (4.5, 9.5)
WINDOW = 2.0
# Kept clear of a cap's turned line and of a run-on tile edge, where the side walk meets the next element.
CAP_MARGIN = 3.0
EDGE_MARGIN = 0.5
SHARE_LIMIT = 0.15
PENDING = {
	"K12": "lone piece, no row yet",
	"K13": "lone pair, no row yet",
	"K14": "straight's dead end, no row yet",
	"K15": "straight's dead end beside a piece, no row yet",
	"K16": "sloped neighbours, not yet listed",
}
NOT_YET = ("L3 grain", "L4 gap across a joint line (X15)")


@dataclass(frozen=True)
class Member:
	strip: int
	median: float
	shape: int | None
	bands: int
	place: tuple[int, int] = (0, 0)


@dataclass(frozen=True)
class Group:
	row: str
	name: str
	members: tuple[Member, ...] = ()
	# A straight control: its axis and whether its low and high across edges are medians.
	straight: tuple[int, tuple[bool, bool]] | None = None


@dataclass(frozen=True)
class Flag:
	row: str
	group: str
	zoom: int
	measure: str
	where: str
	size: float
	# Arc along the flagged line where the flag lies, None for a whole-line flag.
	arc: float | None = None

	def text(self) -> str:
		return f"{self.row:4s} {self.group:22s} {self.zoom}x {self.measure:14s} {self.where:44s} {self.size:7.2f}"


@dataclass
class Line:
	"""A carriageway to measure: its centre line in the group's frame, which side is which, the arc it owns and its own
	ground layer."""

	name: str
	points: np.ndarray
	normals: np.ndarray
	arc: np.ndarray
	span: tuple[float, float]
	kinds: dict[int, ms.SideKind]
	drawn: ms.Drawn
	own: np.ndarray
	# Where a median side is measured: the piece's own tile, since a joint tile ramps it (X16).
	median_tile: tuple[int, int] | None = None
	alone: bool = True
	# The arc L1 traces: short of a run-on end, where the painting stops for the next piece to go on, whole elsewhere.
	traced: tuple[float, float] = (-np.inf, np.inf)
	# The piece's own tile, and the diagonal its posts stand along (mp.post_heading).
	tile: tuple[int, int] = (0, 0)
	heading: np.ndarray | None = None
	# A piece's dash count and period on screen at 1x (ms.dash_plan), None on the straight, whose dashes keep ms.DASHES.
	dash_plan: tuple[int, float] | None = None
	# A piece's planned offsets (mp.edge_offsets), None on the straight, whose section rows hold everywhere.
	offsets: ms.Offsets | None = None
	# A piece's caps (mp.caps_of) in the painting's frame.
	caps: tuple[mp.Cap, ...] = ()


@dataclass
class Painting:
	zoom: int
	ground: np.ndarray
	rails: np.ndarray
	ground_xy: tuple[np.ndarray, np.ndarray, np.ndarray]
	rail_xy: tuple[np.ndarray, np.ndarray, np.ndarray]
	lines: list[Line] = field(default_factory=list)
	# The sketch's shrub ellipses on a straight's medians (X13), where its ground past the rail may show.
	shrubs: np.ndarray | None = None
	# Ground pixels a rail covers in one sprite, the straight's, so its ground layer has nothing there to measure.
	hidden: np.ndarray | None = None


@dataclass
class Hits:
	"""The pixels of one layer near a line: flat pixel index, offset across, arc along and the nearest line point."""

	pixel: np.ndarray
	across: np.ndarray
	arc: np.ndarray
	point: np.ndarray


def screen(direction: np.ndarray) -> np.ndarray:
	"""Screen pixels at 1x of world directions (..., 2): u right, v down."""
	return np.stack([2 * (direction[..., 1] - direction[..., 0]), direction[..., 0] + direction[..., 1]], -1)


def tangents(normals: np.ndarray) -> np.ndarray:
	return np.stack([normals[:, 1], -normals[:, 0]], -1)


def scan_per_unit(normals: np.ndarray) -> np.ndarray:
	"""Screen pixels at 1x one unit across moves a line along its scan: rows for a shallow line, columns for a steep one.
	The projection's determinant is 4 for any unit tangent and normal."""
	along = np.abs(screen(tangents(normals)))
	return 4 / along.max(-1)


def along_per_unit(normals: np.ndarray) -> np.ndarray:
	return np.linalg.norm(screen(tangents(normals)), axis=-1)


def shallow(normals: np.ndarray) -> np.ndarray:
	"""1 where a line runs nearer level than 2 in 3 on screen, -1 nearer upright, 0 between (no clean scan)."""
	along = np.abs(screen(tangents(normals)))
	return np.where(along[..., 0] >= 1.5 * along[..., 1], 1, np.where(along[..., 1] >= 1.5 * along[..., 0], -1, 0))


def over(below: np.ndarray, above: np.ndarray) -> np.ndarray:
	return np.where(above != 0, above, below)


def facing(normal: np.ndarray, sign: int) -> ms.Facing:
	return ms.Facing.FRONT if bool(ms.rail_front(normal, sign)) else ms.Facing.BACK


def expected_side(line: Line, sign: int, index: int) -> ms.Side:
	"""The section side @p sign of @p line holds at point @p index: a piece's planned rail and asphalt, which move on a
	joint (X16), else the section's row."""
	kind = line.kinds[sign]
	side = ms.side(kind, float(ms.frontness(line.normals[index], sign)), line.drawn)
	if line.offsets is None:
		return side
	if kind is ms.SideKind.MEDIAN:
		rail, asphalt = line.offsets.median_rail[index], line.offsets.median_asphalt[index]
	else:
		rail, asphalt = line.offsets.shoulder_rail[index], line.offsets.shoulder_asphalt[index]
	return replace(side, rail=float(rail), asphalt=float(asphalt))


def straight_world(zoom: int, shape: tuple[int, int], height: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""World points of a canvas holding three straight tiles in a row, tile (0, 0) at 32, 16 pixels in at 1x."""
	rows, columns = shape
	u, v = np.meshgrid((np.arange(columns) + 0.5) / zoom - 32 - 32, (np.arange(rows) + 0.5) / zoom - 16 - TOP + 0.5 + height)
	return (v - u / 2) / 2, (v + u / 2) / 2, np.ones(u.shape, bool)


def straight_painting(axis: int, medians: tuple[bool, bool], zoom: int) -> Painting:
	"""Three straight tiles along @p axis, ground and rails apart, with the middle tile's centre line."""
	canvas = np.zeros(((CANVAS[1] + 32) * zoom, (CANVAS[0] + 64) * zoom), np.uint8)
	art = mp.straight_art(axis, medians, zoom)
	grass = np.repeat(np.repeat(mp.road_source("grass", "x") != 0, zoom, 0), zoom, 1)
	for step in (-1, 0, 1):
		tile = (step, 0) if axis == 0 else (0, step)
		row, column = (16 + 16 * (tile[0] + tile[1])) * zoom, (32 + 32 * (tile[1] - tile[0])) * zoom
		# DrawMotorwayTile lays the stock grass first and tiles draw back to front, so a tile's grass covers what the
		# art before it spilled onto it.
		canvas[row + TOP * zoom:row + TOP * zoom + grass.shape[0], column:column + grass.shape[1]][grass] = 0
		view = canvas[row:row + art.shape[0], column:column + art.shape[1]]
		view[art != 0] = art[art != 0]
	shrubs = np.zeros(canvas.shape, bool)
	name, edges = ("x", ("nw", "se")) if axis == 0 else ("y", ("ne", "sw"))
	shrub_art = np.zeros(art.shape, bool)
	for edge, median in zip(edges, medians):
		if median:
			shrub_art |= mt.paint(mt.Edge(name, None, edge, mt.Band("M")), zoom).shrub_mask
	for step in (-1, 0, 1):
		tile = (step, 0) if axis == 0 else (0, step)
		row, column = (16 + 16 * (tile[0] + tile[1])) * zoom, (32 + 32 * (tile[1] - tile[0])) * zoom
		shrubs[row:row + art.shape[0], column:column + art.shape[1]] |= shrub_art
	rail = np.isin(canvas, mp.RAIL_SLOTS)
	ground, rails = np.where(rail, 0, canvas), np.where(rail, canvas, 0)
	along = np.arange(-16, 32, 1 / 32)
	points = np.stack([along, np.full_like(along, 8.0)], -1) if axis == 0 else np.stack([np.full_like(along, 8.0), along], -1)
	normals = np.tile([0.0, 1.0] if axis == 0 else [1.0, 0.0], (len(along), 1))
	kinds = {-1: ms.SideKind.MEDIAN if medians[0] else ms.SideKind.SHOULDER, 1: ms.SideKind.MEDIAN if medians[1] else ms.SideKind.SHOULDER}
	line = Line("straight", points, normals, along + 16, (2.0, 46.0), kinds, ms.Drawn.STRAIGHT, ground)
	ground_world, rail_world = straight_world(zoom, canvas.shape, 0.0), straight_world(zoom, canvas.shape, mp.RAIL_MIDDLE)
	return Painting(zoom, ground, rails, ground_world, rail_world, [line], shrubs, rail)


def piece_line(member: Member, own: np.ndarray, zoom: int, alone: bool) -> Line:
	track, ends = strip_ends()[member.strip]
	centreline = strip_lines()[member.strip][1]
	shift = 16 * np.array(member.place, float)
	arc = centreline_arc(centreline)
	low, high = mp.own_span(centreline, ends)
	low, high = max(low, arc[0]), min(high, arc[-1])
	sign = 1 if member.median > 0 else -1
	kinds = {sign: ms.SideKind.MEDIAN, -sign: ms.SideKind.SHOULDER}
	median_tile = member.place if "straight" in ends else None
	traced = (low + 1.0 if ends[0] == "diagonal" else -np.inf, high - 1.0 if ends[1] == "diagonal" else np.inf)
	screen = ms.screen_arc(centreline.points)
	stretch_low, stretch_high = (np.interp(end, arc, screen) for end in mp.dash_stretch(centreline, ends))
	dash_plan = ms.dash_plan(float(stretch_high - stretch_low))
	offsets = mp.edge_offsets(member.strip, member.median, member.bands, zoom)
	caps = tuple((cap_x + shift[0], cap_y + shift[1], heading_x, heading_y) for cap_x, cap_y, heading_x, heading_y in mp.caps_of(centreline))
	line = Line(f"{member.strip}{'+' if sign > 0 else '-'}", centreline.points + shift, centreline.normals, arc, (low, high),
		kinds, ms.Drawn.PIECE, own, median_tile, alone, traced, member.place, mp.post_heading(centreline), dash_plan,
		offsets, caps)
	return replace(line, span=capped_span(line, ends, zoom))


def capped_span(line: Line, ends: tuple[str, str], zoom: int) -> tuple[float, float]:
	"""The line's span kept clear of its ends: a cap's turned line, found where its own lanes stop."""
	low, high = line.span
	if "open" in ends:
		x, y, mapped = mp.block_points(zoom, check.FLAT, 0.0)
		hits = nearest(line, x, y, mapped & np.isin(line.own, LANE_ASPHALT))
		lane = hits.arc[np.abs(hits.across) < 4.0]
		if lane.size:
			low = lane.min() + CAP_MARGIN if ends[0] == "open" else low
			high = lane.max() - CAP_MARGIN if ends[1] == "open" else high
	margin = {"diagonal": EDGE_MARGIN, "straight": EDGE_MARGIN, "open": 0.0}
	return low + margin[ends[0]], high - margin[ends[1]]


def piece_painting(group: Group, zoom: int) -> Painting:
	grounds, rails_list = [], []
	for member in group.members:
		ground, rails = mp.paint_piece(member.strip, member.median, member.shape, zoom, (0, 0), check.FLAT, member.bands, owned=False)
		grounds.append(check.shifted(ground, member.place, zoom))
		rails_list.append(check.shifted(rails, member.place, zoom))
	ground_all, rails_all = np.zeros_like(grounds[0]), np.zeros_like(rails_list[0])
	for ground in grounds:
		ground_all = over(ground_all, ground)
	for rails in rails_list:
		rails_all = over(rails_all, rails)
	alone = len(group.members) == 1
	painting = Painting(zoom, ground_all, rails_all, mp.block_points(zoom, check.FLAT, 0.0), mp.block_points(zoom, check.FLAT, mp.RAIL_MIDDLE))
	painting.lines = [piece_line(member, own, zoom, alone) for member, own in zip(group.members, grounds)]
	return painting


def paint(group: Group, zoom: int) -> Painting:
	if group.straight is not None:
		return straight_painting(*group.straight, zoom)
	return piece_painting(group, zoom)


def nearest(line: Line, x: np.ndarray, y: np.ndarray, chosen: np.ndarray) -> Hits:
	"""Each chosen pixel's offset across @p line and arc along it, off its end points dropped."""
	pixel = np.flatnonzero(chosen.ravel())
	world = np.stack([x.ravel()[pixel], y.ravel()[pixel]], -1)
	distance, index = cKDTree(line.points).query(world, distance_upper_bound=10.0)
	keep = np.isfinite(distance) & (index > 0) & (index < len(line.points) - 1)
	pixel, index, world = pixel[keep], index[keep], world[keep]
	across = ((world - line.points[index]) * line.normals[index]).sum(1)
	return Hits(pixel, across, line.arc[index], index)


def windows(line: Line) -> np.ndarray:
	low, high = line.span
	if high - low < WINDOW:
		return np.zeros(0)
	return np.arange(low + WINDOW / 2, high - WINDOW / 2 + 1e-9, 1.0)


def point_at(line: Line, arc: float) -> int:
	return int(np.clip(np.searchsorted(line.arc, arc), 0, len(line.arc) - 1))


def in_tile(point: np.ndarray, tile: tuple[int, int]) -> bool:
	return bool(16 * tile[0] <= point[0] <= 16 * tile[0] + 16 and 16 * tile[1] <= point[1] <= 16 * tile[1] + 16)


def inside_block(point: np.ndarray, straight: bool) -> bool:
	"""Whether a side walk from @p point stays on the painted canvas: the 3x3 block, or the straight's middle tile run."""
	reach = BAND[1]
	low, high = (-16 + reach, 32 - reach)
	return straight or bool(low <= point[0] <= high and low <= point[1] <= high)


def measured_sides(line: Line, centre: float) -> list[int]:
	"""The sides a window at @p centre walks: a median only on the piece's own tile next to a joint."""
	index = point_at(line, centre)
	if not inside_block(line.points[index], line.drawn is ms.Drawn.STRAIGHT):
		return []
	sides = []
	for sign in (-1, 1):
		if line.kinds[sign] is ms.SideKind.MEDIAN and line.median_tile is not None and not in_tile(line.points[index], line.median_tile):
			continue
		sides.append(sign)
	return sides


@dataclass
class Spans:
	"""Runs of flagged windows or scan lines, one flag per run."""

	row: str
	group: str
	zoom: int
	flags: list[Flag] = field(default_factory=list)
	open: dict[tuple[str, str], tuple[float, float, float]] = field(default_factory=dict)

	def hit(self, measure: str, place: str, at: float, size: float, step: float) -> None:
		key = (measure, place)
		start, end, worst = self.open.get(key, (at, at, 0.0))
		if at - end > step * 1.5:
			self.close(key)
			start, worst = at, 0.0
		self.open[key] = (start, at, size if abs(size) > abs(worst) else worst)

	def close(self, key: tuple[str, str]) -> None:
		if key not in self.open:
			return
		start, end, worst = self.open.pop(key)
		self.flags.append(Flag(self.row, self.group, self.zoom, key[0], f"{key[1]} {start:.1f}-{end:.1f}", worst, (start + end) / 2))

	def done(self) -> list[Flag]:
		for key in list(self.open):
			self.close(key)
		return self.flags


def band_share(hits: Hits, layer: np.ndarray, sign: int, chosen: np.ndarray, slots: np.ndarray,
		band: tuple[float, float]) -> tuple[float, float]:
	"""The width across @p band on side @p sign the chosen pixels in @p slots cover, as their share of the band's
	pixels, and their mean offset. Rows of pixels lie up to 0.7 units apart across, so a share of the whole band is
	the even estimate."""
	offset = sign * hits.across[chosen]
	inside = (offset > band[0]) & (offset < band[1])
	if not inside.any():
		return 0.0, 0.0
	wanted = np.isin(layer.ravel()[hits.pixel[chosen]][inside], slots)
	width = float(wanted.mean()) * (band[1] - band[0])
	return width, float(offset[inside][wanted].mean()) if wanted.any() else 0.0


def scan_ids(pixel: np.ndarray, columns: int, normal: np.ndarray) -> np.ndarray:
	"""The scan line through each pixel that crosses a line with @p normal nearest square: a column for a level line,
	a row for an upright one."""
	rows, cols = np.divmod(pixel, columns)
	along = np.abs(screen(tangents(normal[None])))[0]
	return cols if along[0] >= along[1] else rows


def asphalt_edge(hits: Hits, layer: np.ndarray, hidden: np.ndarray | None, sign: int, chosen: np.ndarray, columns: int,
		normal: np.ndarray, spacing: float) -> float | None:
	"""Where side @p sign's asphalt ends: per scan line the midpoint between the last asphalt pixel and the first clear
	one past it, in units across, averaged over the chosen pixels' scan lines. None where no scan line holds both, or
	where a rail hides the first pixel past the asphalt.

	Args:
		hits: one layer's pixels near the line.
		layer: the line's own ground layer.
		hidden: the layer's pixels a rail covers, or None.
		sign: the side, +1 along the normal, -1 against it.
		chosen: the hits to read, one window along.
		columns: the layer's width.
		normal: the line's normal at the window.
		spacing: units across between neighbour pixels on a scan line.

	Returns:
		The mean edge offset, or None.
	"""
	offset = sign * hits.across[chosen]
	inside = (offset > BAND[0]) & (offset < BAND[1])
	if not inside.any():
		return None
	pixel, offset = hits.pixel[chosen][inside], offset[inside]
	asphalt = np.isin(layer.ravel()[pixel], ASPHALT_OR_PAINT)
	order, index = np.unique(scan_ids(pixel, columns, normal), return_inverse=True)
	last = np.full(order.size, -np.inf)
	np.maximum.at(last, index[asphalt], offset[asphalt])
	beyond = ~asphalt & (offset > last[index])
	first = np.full(order.size, np.inf)
	np.minimum.at(first, index[beyond], offset[beyond])
	whole = np.isfinite(last) & np.isfinite(first) & (first - last < 1.5 * spacing)
	if hidden is not None:
		covered = beyond & hidden.ravel()[pixel]
		first_covered = np.full(order.size, np.inf)
		np.minimum.at(first_covered, index[covered], offset[covered])
		whole &= first_covered > first
	return float(((last + first) / 2)[whole].mean()) if whole.any() else None


def section_measures(painting: Painting, spans: Spans) -> None:
	"""L2: per unit along each line, the edge line's middle and thickness, the asphalt edge and the rail foot on both
	sides, against the section's row for the side's kind and facing."""
	zoom = painting.zoom
	for line in painting.lines:
		ground_hits = nearest(line, *painting.ground_xy[:2], painting.ground_xy[2])
		rail_hits = nearest(line, *painting.rail_xy[:2], painting.rail_xy[2] & (painting.rails != 0))
		for centre in windows(line):
			index = point_at(line, centre)
			normal = line.normals[index]
			per_px = float(scan_per_unit(normal[None])[0]) * zoom
			in_window = np.abs(ground_hits.arc - centre) <= WINDOW / 2
			rail_window = np.abs(rail_hits.arc - centre) <= WINDOW / 2
			for sign in measured_sides(line, centre):
				kind, side_facing = line.kinds[sign], facing(normal, sign)
				expected = expected_side(line, sign, index)
				place = f"{line.name} {kind} {side_facing}"
				thickness, middle = band_share(ground_hits, line.own, sign, in_window, PAINT, LINE_BAND)
				if thickness * per_px < 0.5:
					spans.hit("L2 line gone", place, centre, ms.LINE_THICKNESS[zoom], 1.0)
				else:
					off = (middle - expected.line_middle) * per_px
					if abs(off) > SECTION_LIMIT:
						spans.hit("L2 line place", place, centre, off, 1.0)
				asphalt = asphalt_edge(ground_hits, line.own, painting.hidden, sign, in_window, painting.ground.shape[1], normal, 1 / per_px)
				if asphalt is not None and abs(off := (asphalt - expected.asphalt) * per_px) > SECTION_LIMIT:
					spans.hit("L2 asphalt", place, centre, off, 1.0)
				# The beam alone gives the foot. Posts hang below it, and stand closer on a piece (X9). End-on, ticks lie
				# on the beam's own cells (X11).
				rail_slots = painting.rails.ravel()[rail_hits.pixel]
				upright = bool(ms.upright(normal))
				if upright:
					beam = rail_window & np.isin(rail_slots, UPRIGHT_SLOTS)
				else:
					beam = rail_window & (rail_slots != ms.RAIL_BUILD.post_slot[side_facing])
				rail_offsets = sign * rail_hits.across[beam]
				rail_offsets = rail_offsets[(rail_offsets > RAIL_BAND[0]) & (rail_offsets < RAIL_BAND[1])]
				# End-on a row holds zoom cells, and an inner rail of a tight bend can cross a window in one row.
				if rail_offsets.size < (zoom if upright else 2):
					spans.hit("L2 rail gone", place, centre, 1.0, 1.0)
					continue
				off = (float(np.median(rail_offsets)) - expected.rail) * per_px
				if abs(off) > RAIL_LIMIT:
					spans.hit("L2 rail", place, centre, off, 1.0)
		line_scans(painting, line, ground_hits, spans)
	cap_measures(painting, spans)


# Where across a cap L2 cap reads it: each lane's middle, and how far either side of that a pixel counts.
CAP_LANES = (-ms.LANE / 2, ms.LANE / 2)
CAP_BAND = 0.5


def cap_measures(painting: Painting, spans: Spans) -> None:
	"""L2 cap (X17): at each lane's middle across each cap, the asphalt's end, the turned line's middle and the end
	rail's place in from the cap's line, against mp.cap_end."""
	zoom = painting.zoom
	ground_x, ground_y, ground_mapped = painting.ground_xy
	rail_x, rail_y, rail_mapped = painting.rail_xy
	for line in painting.lines:
		for cap in line.caps:
			form = mp.cap_form(cap)
			if form is mp.Form.UPRIGHT:
				beam = rail_mapped & np.isin(painting.rails, UPRIGHT_SLOTS)
			else:
				post = ms.RAIL_BUILD.post_slot[ms.Facing.FRONT if form is mp.Form.FRONT else ms.Facing.BACK]
				beam = rail_mapped & (painting.rails != 0) & (painting.rails != post)
			heading, across = np.array(cap[2:]), np.array([-cap[3], cap[2]])
			expected = mp.cap_end(cap)
			per_px = float(scan_per_unit(heading[None])[0]) * zoom
			arc = float(line.arc[np.argmin(np.linalg.norm(line.points - np.array(cap[:2]), axis=1))])
			ground_in = (ground_x - cap[0]) * heading[0] + (ground_y - cap[1]) * heading[1]
			ground_across = (ground_x - cap[0]) * across[0] + (ground_y - cap[1]) * across[1]
			rail_in = (rail_x - cap[0]) * heading[0] + (rail_y - cap[1]) * heading[1]
			rail_across = (rail_x - cap[0]) * across[0] + (rail_y - cap[1]) * across[1]
			for lane in CAP_LANES:
				place = f"{line.name} cap {lane:+.1f}"
				band = ground_mapped & (line.own != 0) & (np.abs(ground_across - lane) < CAP_BAND) & (ground_in > -1) & (ground_in < 4)
				asphalt = band & np.isin(line.own, ASPHALT_OR_PAINT)
				if asphalt.any():
					edge = float(ground_in[asphalt].min()) - 0.5 / per_px
					if abs(off := (edge - expected.asphalt) * per_px) > SECTION_LIMIT:
						spans.hit("L2 cap asphalt", place, arc, off, 1.0)
				turned = band & np.isin(line.own, PAINT) & (ground_in > 1) & (ground_in < 3.5)
				if not turned.any():
					spans.hit("L2 cap line gone", place, arc, 1.0, 1.0)
				elif abs(off := (float(ground_in[turned].mean()) - expected.line_middle) * per_px) > SECTION_LIMIT:
					spans.hit("L2 cap line", place, arc, off, 1.0)
				rail = beam & (np.abs(rail_across - lane) < CAP_BAND) & (np.abs(rail_in) < 2)
				if not rail.any():
					spans.hit("L2 cap rail gone", place, arc, 1.0, 1.0)
				elif abs(off := (float(np.median(rail_in[rail])) - expected.rail) * per_px) > RAIL_LIMIT:
					spans.hit("L2 cap rail", place, arc, off, 1.0)


def line_scans(painting: Painting, line: Line, hits: Hits, spans: Spans) -> None:
	"""L2 per scan line: an edge line is LINE_THICKNESS pixels thick in every column (row on a steep line) its band
	crosses whole, all of it slot LINE_SLOT."""
	zoom = painting.zoom
	columns = painting.ground.shape[1]
	slots = line.own.ravel()[hits.pixel]
	scan_kind = shallow(line.normals[hits.point])
	per_px = scan_per_unit(line.normals[hits.point]) * zoom
	for sign in (-1, 1):
		offset = sign * hits.across
		in_band = (offset > LINE_BAND[0]) & (offset < LINE_BAND[1]) & (hits.arc >= line.span[0]) & (hits.arc <= line.span[1]) & (scan_kind != 0)
		measured = np.zeros(in_band.shape, bool)
		for centre in windows(line):
			if sign in measured_sides(line, centre):
				measured |= np.abs(hits.arc - centre) <= 0.5
		in_band &= measured
		if not in_band.any():
			continue
		kind = line.kinds[sign]
		rows, cols = np.divmod(hits.pixel[in_band], columns)
		scans = np.where(scan_kind[in_band] > 0, cols, rows + 100000 * zoom)
		is_paint = np.isin(slots[in_band], PAINT)
		covered = np.zeros(is_paint.shape) if painting.hidden is None else painting.hidden.ravel()[hits.pixel[in_band]]
		stray = is_paint & (slots[in_band] != ms.LINE_SLOT)
		if stray.any():
			spans.flags.append(Flag(spans.row, spans.group, zoom, "L2 line slot", f"{line.name} {kind} {int(stray.sum())} px of slots"
				f" {sorted(set(slots[in_band][stray].tolist()))}", float(stray.sum())))
		order = np.unique(scans)
		band_px = np.bincount(np.searchsorted(order, scans), minlength=order.size)
		paint_px = np.bincount(np.searchsorted(order, scans), weights=is_paint, minlength=order.size)
		whole = np.zeros(order.size)
		np.maximum.at(whole, np.searchsorted(order, scans), (LINE_BAND[1] - LINE_BAND[0]) * per_px[in_band] - 1)
		arc_at = np.zeros(order.size)
		np.maximum.at(arc_at, np.searchsorted(order, scans), hits.arc[in_band])
		off = paint_px - ms.LINE_THICKNESS[zoom]
		covered_px = np.bincount(np.searchsorted(order, scans), weights=covered, minlength=order.size)
		# A front rail's beam hides the line's lower rows on screen (U2 B), so a scan short by no more than that is whole.
		bad = (band_px >= whole) & (off != 0) & ~((off < 0) & (covered_px >= -off))
		for arc, size in sorted(zip(arc_at[bad].tolist(), off[bad].tolist())):
			spans.hit("L2 line px", f"{line.name} {kind} scan", arc, size, 1.5)


def lane_reference(zoom: int) -> Counter:
	"""The straight's lane asphalt slot shares at @p zoom, the L3 reference."""
	painting = straight_painting(0, (True, False), zoom)
	line = painting.lines[0]
	hits = nearest(line, *painting.ground_xy[:2], painting.ground_xy[2] & np.isin(painting.ground, LANE_ASPHALT))
	slots = painting.ground.ravel()[hits.pixel[np.abs(hits.across) < 4.5]]
	return Counter(slots.tolist())


def blob_measures(painting: Painting, spans: Spans) -> None:
	"""L3: lane slots against the straight's, greens outside GRASS_GREENS, and any ground past a rail but clear or
	shrub."""
	zoom = painting.zoom
	reference = lane_reference(zoom)
	reference_total = sum(reference.values())
	for line in painting.lines:
		hits = nearest(line, *painting.ground_xy[:2], painting.ground_xy[2] & (line.own != 0))
		slots = line.own.ravel()[hits.pixel]
		in_span = (hits.arc >= line.span[0]) & (hits.arc <= line.span[1])
		lanes = Counter(slots[in_span & (np.abs(hits.across) < 4.5) & np.isin(slots, LANE_ASPHALT)].tolist())
		total = sum(lanes.values())
		for slot, count in sorted(lanes.items()):
			share = count / max(total, 1)
			if slot not in reference and share > 0.005:
				spans.flags.append(Flag(spans.row, spans.group, zoom, "L3 lane slot", f"{line.name} slot {slot} not in the straight's lanes", share * 100))
		for slot in sorted(set(lanes) | set(reference)):
			off = lanes[slot] / max(total, 1) - reference[slot] / reference_total
			if abs(off) > SHARE_LIMIT:
				spans.flags.append(Flag(spans.row, spans.group, zoom, "L3 lane share", f"{line.name} slot {slot}", off * 100))
		off_green = np.isin(slots, ALL_GREENS) & ~np.isin(slots, GREENS) & in_span
		if off_green.any():
			spans.flags.append(Flag(spans.row, spans.group, zoom, "L3 green", f"{line.name} slots"
				f" {sorted(set(slots[off_green].tolist()))} outside GRASS_GREENS", float(off_green.sum())))
		for sign in (-1, 1):
			for centre in windows(line):
				if sign not in measured_sides(line, centre):
					continue
				index = point_at(line, centre)
				rail = expected_side(line, sign, index).rail
				kind, side_facing = line.kinds[sign], facing(line.normals[index], sign)
				past = (np.abs(hits.arc - centre) <= 0.5) & (sign * hits.across > rail + 0.4) & (sign * hits.across < BAND[1])
				if painting.shrubs is not None and kind is ms.SideKind.MEDIAN:
					past &= ~painting.shrubs.ravel()[hits.pixel]
				if past.any():
					spans.hit("L3 past rail", f"{line.name} {kind} {side_facing}", centre, float(past.sum()), 1.0)


def dash_measures(painting: Painting, spans: Spans) -> None:
	"""L4: each lane dash's length, width, slots and spacing against the section's dashes, and on a straight its
	place from the tile edge."""
	zoom = painting.zoom
	dashes = ms.DASHES
	for line in painting.lines:
		hits = nearest(line, *painting.ground_xy[:2], painting.ground_xy[2] & np.isin(line.own, PAINT))
		lane = (np.abs(hits.across) < 0.75) & (hits.arc >= line.span[0]) & (hits.arc <= line.span[1])
		arcs, slots = hits.arc[lane], line.own.ravel()[hits.pixel[lane]]
		expects_dashes = line.dash_plan is None or line.dash_plan[0] > 0
		if arcs.size == 0:
			if expects_dashes:
				spans.flags.append(Flag(spans.row, spans.group, zoom, "L4 dash gone", line.name, 1.0))
			continue
		if not expects_dashes:
			spans.flags.append(Flag(spans.row, spans.group, zoom, "L4 dash stray", line.name, float(arcs.size)))
			continue
		order = np.argsort(arcs)
		arcs, slots = arcs[order], slots[order]
		breaks = np.flatnonzero(np.diff(arcs) > 1.2) + 1
		starts = []
		for run_arcs, run_slots in zip(np.split(arcs, breaks), np.split(slots, breaks)):
			low, high = run_arcs[0], run_arcs[-1]
			# The span's ends cut dashes, and pixel rows at 1x lie up to 0.7 units apart along.
			if low - line.span[0] < 1.0 or line.span[1] - high < 1.0:
				continue
			index = point_at(line, (low + high) / 2)
			normal = line.normals[index][None]
			px_along = float(along_per_unit(normal)[0]) * zoom
			step = 1 / (float(np.abs(screen(tangents(normal))).max()) * zoom)
			length = high - low + step
			width = run_arcs.size / (4 * zoom * zoom) / length
			middle = (low + high) / 2
			starts.append(low)
			length_px = dashes.length * px_along if line.dash_plan is None else line.dash_plan[1] / 2 * zoom
			if abs(length * px_along - length_px) > DASH_LIMIT:
				spans.hit("L4 dash length", line.name, middle, length * px_along - length_px, dashes.period)
			width_px = float(scan_per_unit(normal)[0]) * zoom
			if abs(width - dashes.width) * width_px > DASH_LIMIT:
				spans.hit("L4 dash width", line.name, middle, (width - dashes.width) * width_px, dashes.period)
			stray = run_slots != dashes.slot
			if stray.any():
				spans.hit("L4 dash slot", line.name, middle, float(stray.sum()), dashes.period)
			if line.drawn is ms.Drawn.STRAIGHT:
				# A pixel's centre lies half a pixel inside the dash's start.
				phase = (low - 0.5 / px_along - 16.0 - dashes.phase + dashes.period / 2) % dashes.period - dashes.period / 2
				if abs(phase) * px_along > DASH_LIMIT:
					spans.hit("L4 dash phase", line.name, middle, phase * px_along, dashes.period)
		for first, second in zip(starts, starts[1:]):
			index = point_at(line, second)
			px_along = float(along_per_unit(line.normals[index][None])[0]) * zoom
			period_px = dashes.period * px_along if line.dash_plan is None else line.dash_plan[1] * zoom
			if abs((second - first) * px_along - period_px) > DASH_LIMIT:
				spans.hit("L4 dash period", line.name, second, (second - first) * px_along - period_px, dashes.period)


def rail_measures(painting: Painting, spans: Spans) -> None:
	"""L5: a rail's slots by its facing, the rows each column holds on a wall, the columns each row holds where it
	stands upright (end-on), and its posts and ticks on its piece's own tile."""
	zoom = painting.zoom
	build = ms.RAIL_BUILD
	columns = painting.rails.shape[1]
	for line in painting.lines:
		hits = nearest(line, *painting.rail_xy[:2], painting.rail_xy[2] & (painting.rails != 0))
		slots = painting.rails.ravel()[hits.pixel]
		in_span = (hits.arc >= line.span[0]) & (hits.arc <= line.span[1])
		upright = ms.upright(line.normals[hits.point])
		rows, cols = np.divmod(hits.pixel, columns)
		for sign in (-1, 1):
			kind = line.kinds[sign]
			offset = sign * hits.across
			band = in_span & (offset > RAIL_BAND[0]) & (offset < RAIL_BAND[1])
			measured = np.zeros(band.shape, bool)
			measured_points = np.zeros(len(line.points), bool)
			for centre in windows(line):
				if sign in measured_sides(line, centre):
					measured |= np.abs(hits.arc - centre) <= 0.5
					measured_points |= np.abs(line.arc - centre) <= 0.5
			side = band & measured
			if not side.any():
				continue
			forms = rail_forms(line.normals, sign)
			reach = seam_reach(zoom)
			# A shared midline takes its drawer's look, so a pair's median side is not held to one facing.
			if kind is ms.SideKind.SHOULDER or line.alone:
				own = forms[hits.point]
				allowed = FORM_SLOTS[own, slots]
				for shift in (-reach, reach):
					allowed |= FORM_SLOTS[forms[np.clip(np.searchsorted(line.arc, hits.arc + shift), 0, len(forms) - 1)], slots]
				wrong = side & ~allowed
				for form in np.unique(own[wrong]).tolist():
					chosen = wrong & (own == form)
					spans.flags.append(Flag(spans.row, spans.group, zoom, "L5 rail slot", f"{line.name} {kind} {FORM_NAMES[form]}"
						f" slots {sorted(set(slots[chosen].tolist()))}", float(chosen.sum())))
			level = side & ~upright
			if level.any():
				low_rows, high_rows = build.beam_rows[zoom]
				count = np.bincount(cols[level], minlength=columns)
				# A column the measured stretch or a form switch cuts holds only part of its rail, so only whole columns
				# count.
				count_all = np.bincount(cols[band], minlength=columns)
				count[count != count_all] = 0
				arc_at = np.zeros(columns)
				np.maximum.at(arc_at, cols[level], hits.arc[level])
				used = np.flatnonzero(count)
				bad = used[(count[used] < low_rows) | (count[used] > high_rows + build.post_rows[zoom])]
				for arc, size in sorted(zip(arc_at[bad].tolist(), count[bad].tolist())):
					spans.hit("L5 rail rows", f"{line.name} {kind}", arc, float(size), 1.5)
			end_on_measures(painting, line, sign, measured_points & (line.arc >= line.span[0]) & (line.arc <= line.span[1]), spans)
			if kind is ms.SideKind.SHOULDER or line.alone:
				mark_measures(painting, line, sign, hits, side, spans)


# End-on a rail is its beam's cells and the ticks on them (X11), the back's slots since an upright rail is never front.
UPRIGHT_SLOTS = (ms.RAIL_BUILD.post_slot[ms.Facing.BACK], ms.RAIL_BUILD.beam_slot[ms.Facing.BACK])
TOP_SLOTS = tuple(ms.RAIL_BUILD.top_slot.values())
# A rail's forms as rail_forms numbers them, and per form the slots it may hold (X10, X11).
FORM_NAMES = ("back", "front", "upright")
FORM_SLOTS = np.zeros((3, 256), bool)
for _form, _slots in enumerate((
		[ms.RAIL_BUILD.beam_slot[ms.Facing.BACK], ms.RAIL_BUILD.top_slot[ms.Facing.BACK], ms.RAIL_BUILD.post_slot[ms.Facing.BACK]],
		[ms.RAIL_BUILD.beam_slot[ms.Facing.FRONT], ms.RAIL_BUILD.top_slot[ms.Facing.FRONT], ms.RAIL_BUILD.post_slot[ms.Facing.FRONT]],
		list(UPRIGHT_SLOTS))):
	FORM_SLOTS[_form, _slots] = True


def rail_forms(normals: np.ndarray, sign: int) -> np.ndarray:
	"""Per normal, the form the painter draws a rail on side @p sign in: 0 back, 1 front, 2 upright."""
	return np.where(ms.upright(normals), 2, ms.rail_front(normals, sign).astype(int))


def switch_arcs(line: Line, sign: int) -> np.ndarray:
	"""The arcs where the rail on side @p sign of @p line switches form, each at the first point of its new form."""
	return line.arc[np.flatnonzero(np.diff(rail_forms(line.normals, sign))) + 1]


def seam_reach(zoom: int) -> float:
	"""How far along a line from a form switch a rail pixel can read on the other side of it. Pixels are
	projected at the beam's middle height, so a beam's top and a pixel's rounding move one up to this far along."""
	return (ms.RAIL_BUILD.beam[1] - mp.RAIL_MIDDLE + 1 / zoom) / math.sqrt(2)


def near_switch(arcs: np.ndarray, switches: np.ndarray, reach: float) -> np.ndarray:
	if not len(switches):
		return np.zeros(len(arcs), bool)
	return (np.abs(np.asarray(arcs)[:, None] - switches[None]) < reach).any(1)


def end_on_measures(painting: Painting, line: Line, sign: int, measured: np.ndarray, spans: Spans) -> None:
	"""L5 end-on (X11): each pixel row the expected rail's middle line crosses where @p line runs upright holds
	exactly zoom pixels of the upright slots round its F11 column, one rail and never a pair's two, and no top slot."""
	zoom = painting.zoom
	kind = line.kinds[sign]
	height = painting.rails.shape[0]
	points = np.flatnonzero(measured & ms.upright(line.normals))
	for stretch in np.split(points, np.flatnonzero(np.diff(points) > 1) + 1):
		if len(stretch) < 2:
			continue
		normals = line.normals[stretch]
		rail = np.array([expected_side(line, sign, index).rail for index in stretch])
		feet = line.points[stretch] + sign * rail[:, None] * normals
		middle, = mp.place_heights(zoom, check.FLAT, feet[:, 0], feet[:, 1], (mp.RAIL_MIDDLE,), True)
		order = np.argsort(middle[:, 1], kind="stable")
		x, y, arc = middle[order, 0], middle[order, 1], line.arc[stretch][order]
		rows = np.arange(np.ceil(y[0] - 0.5), np.ceil(y[-1] - 0.5)).astype(int)
		rows = rows[(rows >= 0) & (rows < height)]
		row_arcs = np.interp(rows + 0.5, y, arc)
		row_x = np.interp(rows + 0.5, y, x)
		row_columns = ms.upright_column(row_x, zoom)
		seam = near_switch(row_arcs, switch_arcs(line, sign), seam_reach(zoom))
		beside = beside_other(painting, line, rows, row_x)
		for at, row, column, parting in sorted(zip(row_arcs[~seam].tolist(), rows[~seam].tolist(),
				row_columns[~seam].tolist(), beside[~seam].tolist())):
			window = painting.rails[row, max(column - 1, 0):column + zoom + 1]
			count = int(np.isin(window, UPRIGHT_SLOTS).sum())
			# Where another rail parts from this one, its first cells or wall share the window.
			if count < zoom or count > (2 * zoom if parting else zoom):
				spans.hit("L5 end-on width", f"{line.name} {kind}", at, float(count), 1.5)
			tops = int(np.isin(window, TOP_SLOTS).sum())
			if tops and not parting:
				spans.hit("L5 end-on slot", f"{line.name} {kind}", at, float(tops), 1.5)


def beside_other(painting: Painting, line: Line, rows: np.ndarray, row_x: np.ndarray) -> np.ndarray:
	"""Per pixel row, whether another member's expected rail crosses it near enough to show in an end-on window on
	@p line, @p row_x the window's middle, yet apart from it: where a fork's or a T's rails part, both rails' first rows
	apart sit in neighbouring columns. A rail within ON_RAIL of this one is the same rail, as left_interval takes it."""
	zoom = painting.zoom
	same = 2 * math.sqrt(2) * zoom * mp.ON_RAIL
	beside = np.zeros(len(rows), bool)
	centres = rows[:, None] + 0.5
	for other in painting.lines:
		if other is line:
			continue
		for sign in other.kinds:
			rail = np.array([expected_side(other, sign, index).rail for index in range(len(other.normals))])
			feet = other.points + sign * rail[:, None] * other.normals
			middle, = mp.place_heights(zoom, check.FLAT, feet[:, 0], feet[:, 1], (mp.RAIL_MIDDLE,), True)
			x0, x1, y0, y1 = middle[:-1, 0], middle[1:, 0], middle[:-1, 1], middle[1:, 1]
			crosses = ((y0 - centres) * (y1 - centres) <= 0) & (y0 != y1)
			at = x0 + (centres - y0) / np.where(y0 != y1, y1 - y0, 1.0) * (x1 - x0)
			apart = np.abs(at - row_x[:, None])
			beside |= (crosses & (apart > same) & (apart < zoom + 1)).any(1)
	return beside


# How far along a post's or tick's patch can lie from its F7 place, under half the spacing, so a patch matches one place.
MARK_REACH = 0.9


def mark_measures(painting: Painting, line: Line, sign: int, hits: Hits, side: np.ndarray, spans: Spans) -> None:
	"""L5 marks (X9): on the piece's own tile, a patch of its form's post slot at each F7 place of the rail, a
	post on a wall and a tick upright, and none elsewhere."""
	if line.heading is None:
		return
	kind = line.kinds[sign]
	tile_low = 16 * np.array(line.tile, float)
	points = line.points[hits.point]
	own = ((points >= tile_low) & (points <= tile_low + 16)).all(1)
	normals = line.normals[hits.point]
	post_slot = np.where(ms.upright(normals) | ~ms.rail_front(normals, sign), ms.RAIL_BUILD.post_slot[ms.Facing.BACK],
		ms.RAIL_BUILD.post_slot[ms.Facing.FRONT])
	marked = side & own & (painting.rails.ravel()[hits.pixel] == post_slot)
	mask = np.zeros(painting.rails.size, bool)
	mask[hits.pixel[marked]] = True
	labels, count = ndimage.label(mask.reshape(painting.rails.shape), np.ones((3, 3), bool))
	pixel_labels = labels.ravel()[hits.pixel[marked]]
	patch_arcs = ndimage.mean(hits.arc[marked], pixel_labels, np.arange(1, count + 1)) if count else np.zeros(0)
	measured = np.unique(hits.point[side & own])
	if len(measured) < 2:
		return
	low, high = float(line.arc[measured].min()), float(line.arc[measured].max())
	every = np.flatnonzero((line.points >= tile_low).all(1) & (line.points <= tile_low + 16).all(1))
	rail = np.array([expected_side(line, sign, index).rail for index in every])
	along = (line.points[every] + sign * rail[:, None] * line.normals[every] - tile_low) @ line.heading
	order = np.argsort(along, kind="stable")
	places = ms.post_places(float(along.min()), float(along.max()))
	place_arcs = np.interp(places, along[order], line.arc[every][order])
	# Beside a form switch a mark's pixels can read in the other form's slot (seam_reach).
	switches, reach = switch_arcs(line, sign), seam_reach(painting.zoom) + MARK_REACH
	inside = (place_arcs >= low + MARK_REACH) & (place_arcs <= high - MARK_REACH) & ~near_switch(place_arcs, switches, reach)
	for at in place_arcs[inside].tolist():
		if not (np.abs(patch_arcs - at) <= MARK_REACH).any():
			spans.hit("L5 marks", f"{line.name} {kind} missing", at, 1.0, ms.POST_SPACING)
	patch_inside = (patch_arcs >= low + MARK_REACH) & (patch_arcs <= high - MARK_REACH) & ~near_switch(patch_arcs, switches, reach)
	for at in sorted(patch_arcs[patch_inside].tolist()):
		if not (np.abs(place_arcs - at) <= MARK_REACH).any():
			spans.hit("L5 marks", f"{line.name} {kind} extra", at, 1.0, ms.POST_SPACING)


def runs(row: np.ndarray) -> list[tuple[int, int]]:
	padded = np.concatenate([[False], row, [False]])
	change = np.flatnonzero(padded[1:] != padded[:-1])
	return list(zip(change[::2].tolist(), change[1::2].tolist()))


def tracks(mask: np.ndarray, thin: int) -> list[tuple[list[int], list[int]]]:
	"""Tracks of runs at most @p thin wide down the rows of @p mask, linked where they touch, as scanlines and first
	edges."""
	open_tracks: list[tuple[tuple[list[int], list[int]], tuple[int, int]]] = []
	done: list[tuple[list[int], list[int]]] = []
	for index in range(mask.shape[0]):
		here = [run for run in runs(mask[index]) if run[1] - run[0] <= thin]
		carried = []
		used: set[int] = set()
		for track, (start, end) in open_tracks:
			match = next((n for n, run in enumerate(here) if n not in used and run[0] <= end and run[1] >= start), None)
			if match is None:
				done.append(track)
				continue
			used.add(match)
			track[0].append(index)
			track[1].append(here[match][0])
			carried.append((track, here[match]))
		for n, run in enumerate(here):
			if n not in used:
				carried.append((([index], [run[0]]), run))
		open_tracks = carried
	return done + [track for track, _ in open_tracks]


def fit(lines: np.ndarray, edges: np.ndarray, at: float) -> float:
	if len(lines) < 2 or np.ptp(lines) == 0:
		return float(edges.mean())
	slope, base = np.polyfit(lines, edges, 1)
	return float(slope * at + base)


@dataclass
class Across:
	"""Per pixel of a layer, flat: its offset across each line, that line's normal there and its arc, NaN off a line."""

	across: np.ndarray
	normal: np.ndarray
	arc: np.ndarray
	columns: int


def across_maps(painting: Painting, height: str, chosen: np.ndarray) -> list[Across]:
	x, y, mapped = painting.ground_xy if height == "ground" else painting.rail_xy
	maps = []
	for line in painting.lines:
		hits = nearest(line, x, y, mapped & chosen)
		across, arc = np.full(chosen.size, np.nan), np.full(chosen.size, np.nan)
		normal = np.full((chosen.size, 2), np.nan)
		across[hits.pixel], arc[hits.pixel], normal[hits.pixel] = hits.across, hits.arc, line.normals[hits.point]
		maps.append(Across(across, normal, arc, chosen.shape[1]))
	return maps


# Units across a pixel along the scan must move at 1x for L1 to read a track as an edge along its line.
ACROSS_STEP_LEAST = 0.15


@dataclass(frozen=True)
class Track:
	"""A track's first-edge pixels read in one line: offsets across it, or along it for an element that runs across
	the line (a cap), the units one pixel along the scan moves them, signed, and their arcs."""

	offset: np.ndarray
	step: np.ndarray
	arc: np.ndarray
	line: int
	along: bool


def track_offsets(maps: list[Across], pixel: np.ndarray, down: bool, zoom: int, line: int | None = None) -> Track | None:
	"""A track read in @p line, else in the line it lies nearest across. None where that line does not hold it."""
	held = [index for index, found in enumerate(maps) if np.isfinite(found.across[pixel]).all()]
	if line is not None:
		held = [index for index in held if index == line]
	if not held:
		return None
	chosen = min(held, key=lambda index: float(np.median(np.abs(maps[index].across[pixel]))))
	best = maps[chosen]
	normal = best.normal[pixel]
	# A row step is 1/4 unit in -x and +y, a column step 1/2 in both (screen's inverse).
	step = ((normal[:, 1] - normal[:, 0]) / 4 if down else (normal[:, 0] + normal[:, 1]) / 2) / zoom
	if np.median(np.abs(step)) >= ACROSS_STEP_LEAST / zoom:
		step = np.where(np.abs(step) < ACROSS_STEP_LEAST / zoom, np.copysign(ACROSS_STEP_LEAST / zoom, step), step)
		return Track(best.across[pixel], step, best.arc[pixel], chosen, False)
	# Along the line the pixel step moves what it does not move across. Its sign comes from the arc map itself.
	reach = (1 / 8 if down else 1 / 2) / zoom ** 2
	length = np.sqrt(np.maximum(reach - step ** 2, 0.0))
	neighbour = pixel + (1 if down else maps[chosen].columns)
	inside = neighbour < best.arc.size
	moved = best.arc[neighbour[inside]] - best.arc[pixel[inside]]
	moved = moved[np.isfinite(moved)]
	if not moved.size:
		return None
	return Track(best.arc[pixel], np.copysign(length, np.median(moved)), best.arc[pixel], chosen, True)


# Boundary slopes an L1 window tries, in pixels across per scan line, level first, so a ramp or a bend's drift is no
# step.
SLOPES = sorted(np.linspace(-0.5, 0.5, 41), key=abs)
# A slope beats the level path only by covering this many times its size more pixels, so one pixel the painter rounds
# the other way cannot tilt the path.
SLOPE_COST = 8.0


def edge_boundary(across: np.ndarray, step: np.ndarray, lines: np.ndarray, at: float) -> float:
	"""The element boundary at scan line @p at that most of a run of edge pixels agree with, as a straight path. A
	correct edge pixel's boundary lies within one pixel before it, so the path is the one most of those one-pixel
	intervals hold, through the middle of where they overlap. A correct staircase gives one path, a jog moves it.

	Args:
		across: the edge pixels' offsets across the line.
		step: the units across one pixel along the scan moves, signed.
		lines: the pixels' scan lines.
		at: the scan line to read the path at.

	Returns:
		The boundary's offset across at @p at.
	"""
	tilt = np.array(SLOPES)[:, None] * np.abs(step).mean() * (lines - at)[None, :]
	low = np.minimum(across, across - step)[None, :] - tilt
	high = np.maximum(across, across - step)[None, :] - tilt
	covering = (low[:, None, :] <= low[:, :, None] + 1e-9) & (high[:, None, :] > low[:, :, None] + 1e-9)
	score = covering.sum(-1) - SLOPE_COST * np.abs(np.array(SLOPES))[:, None]
	slope, candidate = np.unravel_index(int(np.argmax(score)), score.shape)
	held = covering[slope, candidate]
	return float((low[slope][held].max() + high[slope][held].min()) / 2)


def jog_flags(painting: Painting, mask: np.ndarray, height: str, name: str, spans: Spans) -> None:
	"""L1 on one element's mask, in both scan directions: a step (the boundaries the edge pixels before and after a
	point give disagree) or a hop (a track ends and another starts near, on another boundary)."""
	zoom = painting.zoom
	window, gap, reach, limit = 4 * zoom + 2, 5 * zoom, 8 * zoom, STEP_LIMIT[zoom]
	maps = across_maps(painting, height, mask)
	columns = mask.shape[1]
	for label, grid in (("down", mask), ("across", mask.T)):
		down = label == "down"
		# A post or a dash is a short track, and a line steeper than 3 in 4 is traced by the other scan.
		shortest = (3 if name == "rail" else 6) * zoom + 1
		found = []
		for lines, edges in tracks(grid, 3 * zoom + 2):
			if len(lines) < shortest or abs(edges[-1] - edges[0]) > 0.75 * len(lines):
				continue
			lines, edges = np.array(lines), np.array(edges)
			pixel = lines * columns + edges if down else edges * columns + lines
			track = track_offsets(maps, pixel, down, zoom)
			if track is None:
				continue
			line = painting.lines[track.line]
			kind = "end" if track.along else line.kinds[1 if np.median(track.offset) > 0 else -1]
			found.append((lines, edges, pixel, track, f"{line.name} {kind}"))
		for lines, edges, _, track, place in found:
			sizes = np.zeros(len(lines))
			for k in range(window, len(lines) - window):
				at = lines[k] - 0.5
				before = edge_boundary(track.offset[k - window:k], track.step[k - window:k], lines[k - window:k], at)
				after = edge_boundary(track.offset[k:k + window], track.step[k:k + window], lines[k:k + window], at)
				sizes[k] = abs(before - after) / abs(track.step[k])
			# One flag per run of scan lines over the limit, so a jog behind a bigger one on the same track shows.
			over = np.flatnonzero(sizes > limit)
			for run in np.split(over, np.flatnonzero(np.diff(over) > 1) + 1) if over.size else ():
				where = run[np.argmax(sizes[run])]
				spans.flags.append(Flag(spans.row, spans.group, zoom, f"L1 {name} step",
					f"{place} {label} scan {int(lines[where])} at {int(edges[0])}", float(sizes[where]), float(track.arc[where])))
		for first_lines, first_edges, _, first, _ in found:
			for second_lines, second_edges, second_pixel, second_own, place in found:
				if second_own is first or not first_lines[-1] - zoom <= second_lines[0] <= first_lines[-1] + gap:
					continue
				# Both tracks in the first one's line, or two lines' offsets would read as a hop.
				second = track_offsets(maps, second_pixel[:window], down, zoom, first.line)
				if second is None or second.along != first.along:
					continue
				at = second_lines[0] - 0.5
				before = edge_boundary(first.offset[-window:], first.step[-window:], first_lines[-window:], at)
				after = edge_boundary(second.offset, second.step, second_lines[:window], at)
				hop = abs(before - after) / abs(second.step[0])
				if limit < hop <= reach:
					spans.flags.append(Flag(spans.row, spans.group, zoom, f"L1 {name} hop",
						f"{place} {label} scan {first_lines[-1]}-{second_lines[0]} at {first_edges[-1]}-{second_edges[0]}", hop,
						float(second_own.arc[0])))


def edge_mask(ground: np.ndarray) -> np.ndarray:
	"""Asphalt pixels with a clear or grass neighbour: the asphalt's outline."""
	asphalt = np.isin(ground, ASPHALT_OR_PAINT)
	padded = np.pad(asphalt, 1)
	inner = padded[:-2, 1:-1] & padded[2:, 1:-1] & padded[1:-1, :-2] & padded[1:-1, 2:]
	return asphalt & ~inner


def traced(painting: Painting, height: str) -> np.ndarray:
	"""The pixels L1 traces: off the canvas border, where a painting is cut, and off the straight run's ends."""
	x, y, mapped = painting.ground_xy if height == "ground" else painting.rail_xy
	if painting.lines[0].drawn is ms.Drawn.STRAIGHT:
		along = x if np.ptp(painting.lines[0].points[:, 0]) > 0 else y
		return mapped & (along > -12) & (along < 28)
	inside = mapped & (x > -14) & (x < 30) & (y > -14) & (y < 30)
	kept = np.zeros(inside.size, bool)
	for line in painting.lines:
		hits = nearest(line, x, y, inside)
		kept[hits.pixel[(hits.arc > line.traced[0]) & (hits.arc < line.traced[1])]] = True
	return kept.reshape(inside.shape)


def jog_measures(painting: Painting, spans: Spans) -> None:
	jog_flags(painting, (painting.rails != 0) & traced(painting, "rails"), "rails", "rail", spans)
	jog_flags(painting, np.isin(painting.ground, PAINT) & traced(painting, "ground"), "ground", "line", spans)
	jog_flags(painting, edge_mask(painting.ground) & traced(painting, "ground"), "ground", "asphalt", spans)


MEASURES: dict[str, Callable[[Painting, Spans], None]] = {
	"L1": jog_measures, "L2": section_measures, "L4": dash_measures, "L3": blob_measures, "L5": rail_measures}


ELEMENTS = ("shoulder_rail", "shoulder_asphalt", "shoulder_line", "median_rail", "median_asphalt", "median_line")
# Each carriageway keeps its own edge line, 0.81 from its partner's across a pair's midline (X2, X8), so only rails,
# asphalt edges and end rails meet another line's.
MEETING = ("shoulder_rail", "shoulder_asphalt", "median_rail", "median_asphalt")
NUMBER_STEP = 0.25
MEET_REACH = 1.0
MEET_LIMIT = 0.01


@dataclass
class Record:
	"""One member's offsets as the painter records them (ms.Offsets), on its line in the group's frame, for N1: the arc
	it draws between, each point's source word for a rate flag, and where its cap crosses the line, if it has one."""

	name: str
	points: np.ndarray
	normals: np.ndarray
	arc: np.ndarray
	span: tuple[float, float]
	median: float
	offsets: ms.Offsets
	sources: dict[str, np.ndarray]
	# The cap's arc on the line, its point and its normal signed toward the median side, as end_rail builds it.
	cap: tuple[float, np.ndarray, np.ndarray] | None = None


@dataclass(frozen=True)
class ElementEnd:
	line: str
	kind: str
	arc: float
	world: np.ndarray
	capped: bool


def cap_crossing(cap: mp.Cap, line: Centreline, ends: tuple[str, str]) -> float:
	"""The arc at which @p line crosses @p cap's line, nearest its open end."""
	along = cap_along(cap, line.points[:, 0], line.points[:, 1])
	arc = centreline_arc(line)
	crossings = np.flatnonzero(np.sign(along[:-1]) != np.sign(along[1:]))
	index = crossings[0] if ends[0] == "open" else crossings[-1]
	share = along[index] / (along[index] - along[index + 1])
	return float(arc[index] + share * (arc[index + 1] - arc[index]))


def edge_crossing(line: Centreline, arc: np.ndarray, inside: int, outside: int) -> float:
	"""The arc at which @p line leaves its own tile between point @p inside and its neighbour @p outside."""
	a, b = line.points[inside], line.points[outside]
	share = 1.0
	for axis in (0, 1):
		for bound, past in ((0.0, b[axis] < 0), (16.0, b[axis] > 16)):
			if past:
				share = min(share, (bound - a[axis]) / (b[axis] - a[axis]))
	return float(arc[inside] + share * (arc[outside] - arc[inside]))


def own_arcs(line: Centreline, ends: tuple[str, str], arc: np.ndarray) -> tuple[float, float]:
	"""mp.own_span at the tile edge itself, where a run-on end stops, not at the first point inside it."""
	inside = np.flatnonzero((line.points >= 0).all(1) & (line.points <= 16).all(1))
	low, high = float(arc[0]), float(arc[-1])
	if ends[0] == "diagonal" and inside[0] > 0:
		low = edge_crossing(line, arc, inside[0], inside[0] - 1)
	if ends[1] == "diagonal" and inside[-1] < len(arc) - 1:
		high = edge_crossing(line, arc, inside[-1], inside[-1] + 1)
	return low, high


def record_of(member: Member, zoom: int) -> Record:
	line, ends = strip_lines()[member.strip][1], strip_ends()[member.strip][1]
	arc = centreline_arc(line)
	low, high = own_arcs(line, ends, arc)
	shift = 16 * np.array(member.place, float)
	cap = None
	for found_cap in mp.caps_of(line):
		cap_arc = cap_crossing(found_cap, line, ends)
		low, high = (cap_arc, high) if ends[0] == "open" else (low, cap_arc)
		cap_x, cap_y, heading_x, heading_y = found_cap
		normal = np.array([-heading_y, heading_x])
		normal = normal * np.sign(normal @ line.normals[len(line.normals) // 2]) * member.median
		cap = (cap_arc, np.array([cap_x, cap_y]) + shift, normal)
	offsets = mp.edge_offsets(member.strip, member.median, member.bands, zoom)
	shoulder, median = (ms.side(kind, 0.0).rail for kind in (ms.SideKind.SHOULDER, ms.SideKind.MEDIAN))
	on_ramp = (np.abs(offsets.shoulder_rail - shoulder) > 1e-6) | (np.abs(offsets.median_rail - median) > 1e-6)
	sources = {element: np.where(on_ramp, "art", "own") for element in ELEMENTS}
	name = f"{member.strip}{'+' if member.median > 0 else '-'}"
	return Record(name, line.points + shift, line.normals, arc, (low, high), member.median, offsets, sources, cap)


def stretches(record: Record, values: np.ndarray) -> list[tuple[np.ndarray, np.ndarray]]:
	"""Each finite stretch of @p values inside the record's span, sampled every NUMBER_STEP units of arc with its two
	ends kept, as (arcs, values)."""
	found = []
	finite = np.isfinite(values).astype(int)
	starts = np.flatnonzero(np.diff(np.concatenate([[0], finite])) == 1)
	stops = np.flatnonzero(np.diff(np.concatenate([finite, [0]])) == -1)
	for start, stop in zip(starts, stops):
		low, high = max(record.arc[start], record.span[0]), min(record.arc[stop], record.span[1])
		if high <= low:
			continue
		arcs = np.append(np.arange(low, high - NUMBER_STEP / 2, NUMBER_STEP), high)
		found.append((arcs, np.interp(arcs, record.arc[start:stop + 1], values[start:stop + 1])))
	return found


def side_of(element: str, record: Record) -> float:
	return record.median if element.startswith("median") else -record.median


def world_at(record: Record, element: str, arc: float, value: float) -> np.ndarray:
	point = np.array([np.interp(arc, record.arc, record.points[:, axis]) for axis in (0, 1)])
	normal = np.array([np.interp(arc, record.arc, record.normals[:, axis]) for axis in (0, 1)])
	return point + normal / np.linalg.norm(normal) * side_of(element, record) * value


def rate_flags(record: Record, row: str, group: str, zoom: int) -> list[Flag]:
	"""N1 rate: each run of an element changing faster than the X16 ramp allows, sized by its change across. On
	a joint's ramp a rail can change by its own amount over RAMP_MIN, as from a straight's shoulder to a median, and its
	asphalt and line by RAMP_RATE more than the rail moves there."""
	flags = []
	for element in ELEMENTS:
		sources = record.sources[element]
		rail = getattr(record.offsets, f"{element.split('_')[0]}_rail")
		for arcs, values in stretches(record, getattr(record.offsets, element)):
			index = np.clip(np.searchsorted(record.arc, arcs), 0, len(record.arc) - 1)
			ends = sources[index]
			step_sources = np.where((ends[:-1] == "art") | (ends[1:] == "art"), "art", ends[:-1])
			on_ramp = ends == "art"
			ramp_rate = float(np.ptp(values[on_ramp])) / ms.RAMP_MIN if on_ramp.any() else 0.0
			if element.endswith("rail"):
				art_limit = np.full(len(arcs) - 1, max(ms.RAMP_RATE, ramp_rate))
			else:
				art_limit = ms.RAMP_RATE + np.abs(np.diff(np.interp(arcs, record.arc, rail)) / np.diff(arcs))
			limit = np.where(step_sources == "art", art_limit, ms.RAMP_RATE)
			fast = np.abs(np.diff(values) / np.diff(arcs)) > limit + 1e-6
			step = 0
			while step < len(fast):
				if not fast[step]:
					step += 1
					continue
				last = step
				while last + 1 < len(fast) and fast[last + 1] and step_sources[last + 1] == step_sources[step]:
					last += 1
				low, high = arcs[step], arcs[last + 1]
				where = f"{record.name} {element} {step_sources[step]} {low:.1f}-{high:.1f}"
				flags.append(Flag(row, group, zoom, "N1 rate", where, float(values[last + 1] - values[step]), (low + high) / 2))
				step = last + 1
	return flags


def record_ends(record: Record) -> list[ElementEnd]:
	"""The ends of each meeting element's finite stretches, and at a cap the end rail's two ends: the shoulder and median
	rail feet on the cap's line."""
	found = []
	for element in MEETING:
		for arcs, values in stretches(record, getattr(record.offsets, element)):
			for at in (0, -1):
				capped = record.cap is not None and abs(arcs[at] - record.cap[0]) < 1e-9
				found.append(ElementEnd(record.name, element, float(arcs[at]), world_at(record, element, arcs[at], values[at]), capped))
	if record.cap is not None:
		cap_arc, point, normal = record.cap
		for value in (-np.interp(cap_arc, record.arc, record.offsets.shoulder_rail), np.interp(cap_arc, record.arc, record.offsets.median_rail)):
			found.append(ElementEnd(record.name, "end_rail", cap_arc, point + normal * value, True))
	return found


def meet_flags(records: list[Record], row: str, group: str, zoom: int) -> list[Flag]:
	"""N1 meeting: two ends of one kind on two lines within MEET_REACH must lie within MEET_LIMIT."""
	flags = []
	ends = [record_ends(record) for record in records]
	for first in range(len(records)):
		for second in range(first + 1, len(records)):
			for one in ends[first]:
				for other in ends[second]:
					gap = float(np.linalg.norm(one.world - other.world))
					if one.kind != other.kind or not MEET_LIMIT < gap <= MEET_REACH:
						continue
					capped = " cap" if one.capped and other.capped else ""
					where = f"{one.line}/{other.line} {one.kind}{capped} {one.arc:.1f}/{other.arc:.1f}"
					flags.append(Flag(row, group, zoom, "N1 meet", where, gap, one.arc))
	return flags


def number_flags(records: list[Record], row: str, group: str, zoom: int) -> list[Flag]:
	"""N1: the painter's recorded offsets, read where pixel L1 cannot tell a bend's staircase from a jog."""
	flags = [flag for record in records for flag in rate_flags(record, row, group, zoom)]
	return flags + meet_flags(records, row, group, zoom)


# How near a pixel flag's element lies to a blended rail or to a cap's end rail to take that source's word.
ART_NEAR = 2.0
CAP_NEAR = 2.0


def element_point(line: Line, arc: float, kind: str) -> np.ndarray:
	"""Where a pixel flag on @p line at @p arc sits: on its side's rail, or on the centre line for an end rail."""
	index = point_at(line, arc)
	if kind == "end":
		return line.points[index]
	sign = next(sign for sign, side_kind in line.kinds.items() if side_kind == kind)
	rail = ms.PIECE_MEDIAN_RAIL if kind == ms.SideKind.MEDIAN else ms.SHOULDER_RAIL
	return line.points[index] + sign * rail * line.normals[index]


def near_art(point: np.ndarray, record: Record) -> bool:
	art = record.sources["median_rail"] == "art"
	if not art.any():
		return False
	rails = (record.points[art] + side * offsets[art, None] * record.normals[art]
		for side, offsets in ((record.median, record.offsets.median_rail), (-record.median, record.offsets.shoulder_rail)))
	return min(float(np.linalg.norm(found - point, axis=1).min()) for found in rails) < ART_NEAR


def near_cap(point: np.ndarray, record: Record) -> bool:
	if record.cap is None:
		return False
	_, centre, normal = record.cap
	across = np.clip((point - centre) @ normal, -ms.SHOULDER_RAIL, ms.PIECE_MEDIAN_RAIL)
	return float(np.linalg.norm(centre + across * normal - point)) < CAP_NEAR


def sourced(flag: Flag, painting: Painting, records: list[Record]) -> Flag:
	"""@p flag with the source words N1 uses, cap at a cap's end rail and art beside a joint's blend from the art, so a
	pixel flag counts against the gap that draws it."""
	words = flag.where.split()
	if flag.arc is None or len(words) < 2 or words[1] not in ("median", "shoulder", "end"):
		return flag
	points = [element_point(line, flag.arc, words[1]) for line in painting.lines if line.name == words[0]]
	found = [word for word, near in (("cap", near_cap), ("art", near_art))
		if any(near(point, record) for point in points for record in records)]
	return replace(flag, where=" ".join([flag.where, *found])) if found else flag


def measure(group: Group, painting: Painting) -> list[Flag]:
	spans = Spans(group.row, group.name, painting.zoom)
	for run in MEASURES.values():
		run(painting, spans)
	flags = spans.done()
	if group.members:
		records = [record_of(member, painting.zoom) for member in group.members]
		flags = [sourced(flag, painting, records) for flag in flags]
		flags += number_flags(records, group.row, group.name, painting.zoom)
	return flags


def planted(painting: Painting, fault: str) -> Painting:
	"""@p painting with one planted fault on its first line's shoulder, in the middle of its span."""
	line = painting.lines[0]
	sign = next(sign for sign, kind in line.kinds.items() if kind is ms.SideKind.SHOULDER)
	ground, rails, own = painting.ground.copy(), painting.rails.copy(), line.own.copy()
	middle = (line.span[0] + line.span[1]) / 2
	columns = ground.shape[1]
	if fault == "rail":
		hits = nearest(line, *painting.rail_xy[:2], painting.rail_xy[2] & (rails != 0))
		shoulder = (sign * hits.across > RAIL_BAND[0]) & (hits.arc > middle)
		rows, cols = np.divmod(hits.pixel[shoulder], columns)
		moved = rails[rows, cols]
		rails[rows, cols] = 0
		rails[rows + 1, cols] = moved
	else:
		hits = nearest(line, *painting.ground_xy[:2], painting.ground_xy[2])
		slots = own.ravel()[hits.pixel]
		rows, cols = np.divmod(hits.pixel, columns)
		if fault == "line":
			on_line = (sign * hits.across > LINE_BAND[0]) & (sign * hits.across < LINE_BAND[1]) & np.isin(slots, PAINT)
			first = np.argmin(np.abs(hits.arc - middle) + 1000 * ~on_line)
			near = on_line & (np.abs(cols - cols[first]) <= 1)
			own[rows[near], cols[near]] = 3
		elif fault == "dash":
			on_dash = (np.abs(hits.across) < 0.75) & np.isin(slots, PAINT)
			dash_arcs = np.sort(hits.arc[on_dash])
			breaks = np.flatnonzero(np.diff(dash_arcs) > 1.2)
			end = dash_arcs[breaks[np.argmin(np.abs(dash_arcs[breaks] - middle))]]
			tip = on_dash & (np.abs(hits.arc - end) < 1e-9)
			index = point_at(line, end)
			ahead = line.points[min(index + 8, len(line.points) - 1)] - line.points[index]
			direction = np.sign(np.round(screen(ahead[None])[0] / np.abs(screen(ahead[None])[0]).max())).astype(int)
			for step in (1, 2):
				own[rows[tip] + step * direction[1], cols[tip] + step * direction[0]] = ms.DASHES.slot
		elif fault == "ground":
			past = (sign * hits.across > ms.SHOULDER_RAIL + 0.6) & (sign * hits.across < 8.5) & (np.abs(hits.arc - middle) < 0.5)
			chosen = np.flatnonzero(past)[:1]
			own[rows[chosen], cols[chosen]] = 85
		ground = over(ground, own)
	lines = [replace(line, own=own)] + painting.lines[1:]
	return replace(painting, ground=ground, rails=rails, lines=lines)


# Each planted fault and the measure prefix that must flag it.
FAULTS = {"rail": "L1 rail", "line": "L2 line px", "dash": "L4 dash length", "ground": "L3 past rail"}


@cache
def run_groups(strip: int) -> tuple[tuple[Member, ...], ...]:
	"""The pair groups the game draws with @p strip first, one per partner strip, place and partner shape, the first
	joint bands each takes."""
	seen: set[tuple[int, tuple[int, int], int | None]] = set()
	found = []
	for first, second, place in check.run_partner_jobs({strip}):
		members = check.pair_members(first, second, place)
		strip_a, median, shape, _ = check.job_piece(first)
		key = (second[0], place, shape)
		if key in seen:
			continue
		seen.add(key)
		found.append(tuple(Member(*check.job_piece(job), offset) for job, offset in members))
	return tuple(found)


def bend_pair(strip: int) -> tuple[Member, ...]:
	first, second, place = check.partner_jobs({strip})[0]
	return tuple(Member(*check.job_piece(job), offset) for job, offset in check.pair_members(first, second, place))


def kind_of(strip: int) -> str:
	return "run" if strip in RUNS else "bend" if strip in BENDS else "cap" if strip in CAPS else "stub" if strip in STUBS else "other"


def pair_row(members: tuple[Member, ...]) -> str:
	first, partner = kind_of(members[0].strip), kind_of(members[1].strip)
	if first == "run" and partner == "run":
		return "K2"
	if first == "run" and partner in ("bend", "stub"):
		return "K7"
	if first == "run" and partner == "cap" or first == "cap" and partner == "run":
		return "K10"
	if first == "cap" and partner == "cap":
		return "K11"
	return "K3"


def pair_name(members: tuple[Member, ...]) -> str:
	shape, place = members[0].shape, members[-1].place
	return "/".join(str(member.strip) for member in members) + f" s{shape} at {place[0]},{place[1]}"


def lone(strip: int, median: float, bands: int = 0) -> Group:
	return Group("", f"{strip}{'+' if median > 0 else '-'} b{bands}", (Member(strip, median, None, bands),))


def pair_lists(strip: int) -> list[tuple[Member, ...]]:
	return list(run_groups(strip))


PAIR_ROWS = {"K2", "K3", "K6", "K7", "K10", "K11"}


# The strips a short list takes its pairs from: 0 and 2 for runs beside every partner kind, 34 for caps at a corner.
SHORT_PAIRS = (0, 2, 34)


def group_list(workers: int, rows: set[str], short: bool = False) -> list[Group]:
	"""The fixed list by K row: straights as control, lone pieces per track and median, pairs from the
	game's pair tables. @p rows picks K rows, all when empty, @p short one group per K row."""
	groups = [Group("ctl", f"straight {'xy'[axis]} {'M' if medians[0] else 'S'}{'M' if medians[1] else 'S'}", straight=(axis, medians))
		for axis in (0, 1) for medians in ((True, False), (False, True))]
	for row, strips in (("K1", RUNS), ("K4", BENDS), ("K8", CAPS), ("K9", STUBS)):
		groups += [replace(lone(strip, median), row=row) for strip in strips for median in (1.0, -1.0)]
	# A lone bend's joint never holds its median's band, which only a bend partner beside it sets (median_band).
	groups += [replace(lone(strip, median, bands), row="K5") for strip in BENDS for median in (1.0, -1.0)
		for bands in range(mp.JOINT_BANDS) if not bands & mp.median_band(strip, median)]
	if rows and not rows & PAIR_ROWS:
		return [group for group in groups if group.row in rows]
	pair_strips = SHORT_PAIRS if short else (*RUNS, *CAPS)
	bend_strips = (4,) if short else (4, 7, 10, 13)
	with ProcessPoolExecutor(min(workers, len(pair_strips) + len(bend_strips)), mp_context=multiprocessing.get_context("fork")) as pool:
		pair_jobs = [listing_result(found) for found in pool.map(listing_job, [(pair_lists, strip) for strip in pair_strips])]
		bend_found = [listing_result(found) for found in pool.map(listing_job, [(bend_pair, strip) for strip in bend_strips])]
		pair_found = dict(zip(pair_strips, pair_jobs))
	groups += [Group("K6", pair_name(members), members) for members in bend_found]
	taken: set[tuple[str, str]] = set()
	for strip in pair_strips:
		for members in pair_found[strip]:
			row = pair_row(members)
			if row == "K3" or strip in (0, 2):
				groups.append(Group("K3", pair_name(members), members))
				if row == "K3":
					continue
			# Caps meet in more ways than tracks, so K10 and K11 take one group per strip and partner strip.
			key = (row, f"{strip} {members[1].strip}") if row in ("K10", "K11") else (row, f"{strip_ends()[strip][0]} {members[0].median}")
			if key in taken:
				continue
			taken.add(key)
			groups.append(Group(row, pair_name(members), members))
	if short:
		firsts: dict[str, Group] = {}
		for group in groups:
			firsts.setdefault(group.row, group)
		groups = list(firsts.values())
	return [group for group in groups if not rows or group.row in rows]


# The folder's functions and methods the listing ran, by file name and qualified name (note_start).
RAN: set[tuple[str, str]] = set()
FOLDER = Path(__file__).resolve().parent
# The modules the listing can run: this folder's and those the painter imports from the project's other folders.
SOURCES = sorted({*FOLDER.glob("*.py"), *mp.code_files()})
SOURCE_NAMES = {str(path) for path in SOURCES}


def note_start(code: CodeType, _offset: int) -> object:
	"""Notes a function or method of this folder as run, once per code object."""
	if code.co_filename in SOURCE_NAMES and "<" not in code.co_qualname:
		RAN.add((Path(code.co_filename).name, code.co_qualname))
	return sys.monitoring.DISABLE


def listing_job[T](job: tuple[Callable[[int], T], int]) -> tuple[T, frozenset[tuple[str, str]]]:
	"""A pool job of group_list: @p job's function on its strip, and RAN in the worker after it."""
	function, strip = job
	return function(strip), frozenset(RAN)


def listing_result[T](found: tuple[T, frozenset[tuple[str, str]]]) -> T:
	RAN.update(found[1])
	return found[0]


def function_sources(path: Path) -> dict[str, str]:
	"""Each function and method of @p path outside a function, by qualified name, unparsed so a comment changes none."""
	found: dict[str, str] = {}
	pending: list[tuple[str, ast.AST]] = [("", ast.parse(path.read_text()))]
	while pending:
		prefix, parent = pending.pop()
		for node in ast.iter_child_nodes(parent):
			if isinstance(node, ast.FunctionDef):
				found[f"{prefix}{node.name}"] = ast.unparse(node)
			if isinstance(node, ast.ClassDef):
				pending.append((f"{prefix}{node.name}.", node))
	return found


def skeleton(path: Path) -> str:
	"""@p path unparsed with the bodies function_sources gives cut to `...`, so a new def that shadows an import still
	shows. Dunder methods stay whole, since a class built at import runs them before any trace."""
	tree = ast.parse(path.read_text())
	for node in ast.walk(tree):
		if isinstance(node, ast.FunctionDef) and not node.name.startswith("__"):
			node.body = [ast.Expr(ast.Constant(...))]
	return ast.unparse(tree)


def folder_sources() -> dict[str, dict[str, str]]:
	return {path.name: function_sources(path) for path in SOURCES}


def ran_hashes(ran: set[tuple[str, str]], sources: dict[str, dict[str, str]]) -> dict[tuple[str, str], str]:
	"""A hash of each function of @p ran as @p sources (folder_sources) hold it, "missing" for one not there."""
	return {(name, qualname): hashlib.sha256(sources.get(name, {}).get(qualname, "missing").encode()).hexdigest()
		for name, qualname in ran}


def process_start_ns() -> int:
	"""When this process started, from /proc, rounded down to the whole second boot time is kept in."""
	fields = Path("/proc/self/stat").read_text().rsplit(")", 1)[1].split()
	boot = next(int(line.split()[1]) for line in Path("/proc/stat").read_text().splitlines() if line.startswith("btime "))
	return boot * 10**9 + int(fields[19]) * 10**9 // os.sysconf("SC_CLK_TCK") - 10**9


def listed_groups(workers: int, rows: set[str], short: bool) -> list[Group]:
	"""group_list, the full one kept in CELLS_CACHE under the art and this folder's modules without function bodies,
	with a hash of each function the listing ran, so a change to code it never runs, such as rail_layer, keeps it."""
	if short or rows and not rows & PAIR_ROWS:
		return group_list(workers, rows, short)
	digest = hashlib.sha256(mp.data_inputs().encode())
	for path in SOURCES:
		digest.update(skeleton(path).encode())
	path = mp.CELLS_CACHE / f"look_groups_{digest.hexdigest()[:16]}.pkl"
	# Read before the listing runs, so an edit made while it runs does not pass for the code it ran.
	sources = folder_sources()
	if path.exists():
		ran, groups = pickle.loads(path.read_bytes())
		if ran_hashes(set(ran), sources) == ran:
			return [group for group in groups if not rows or group.row in rows]
	tool = next(tool for tool in range(6) if sys.monitoring.get_tool(tool) is None)
	sys.monitoring.use_tool_id(tool, "look listing")
	sys.monitoring.register_callback(tool, sys.monitoring.events.PY_START, note_start)
	sys.monitoring.set_events(tool, sys.monitoring.events.PY_START)
	try:
		groups = group_list(workers, set())
	finally:
		sys.monitoring.set_events(tool, 0)
		sys.monitoring.free_tool_id(tool)
	# A module edited after this process imported it ran as its old code, which the sources read here do not hold.
	if max(path.stat().st_mtime_ns for path in SOURCES) < process_start_ns():
		path.parent.mkdir(exist_ok=True)
		written = path.with_suffix(f".{os.getpid()}.tmp")
		written.write_bytes(pickle.dumps((ran_hashes(RAN, sources), groups)))
		written.replace(path)
	return [group for group in groups if not rows or group.row in rows]


def group_flags(group: Group, fault: str | None = None) -> tuple[list[Flag], float]:
	start = time.perf_counter()
	flags = []
	for zoom in ms.ZOOMS:
		painting = paint(group, zoom)
		if fault is not None:
			painting = planted(painting, fault)
		flags += measure(group, painting)
	return flags, time.perf_counter() - start


def group_job(job: tuple[Group, str | None]) -> tuple[list[Flag], float]:
	return group_flags(*job)


def print_summary(flags: list[Flag]) -> None:
	counts: Counter = Counter((flag.row, flag.measure) for flag in flags)
	print("summary: flags per K row and measure")
	for (row, name), count in sorted(counts.items()):
		print(f"  {row:4s} {name:16s} {count}")


# N1's planted faults: a step in one record and a gap where two lines meet.
STEP_PLANT = 0.1
GAP_PLANT = 0.05


def number_plants() -> int:
	"""N1's plants: a step in a lone run's shoulder rail and a gap at a run pair's median rail meeting must each flag at
	its place and size. Returns the misses."""
	missed = 0
	run = record_of(Member(0, 1.0, None, 0), 1)
	middle = (run.span[0] + run.span[1]) / 2
	stepped = replace(run.offsets, shoulder_rail=run.offsets.shoulder_rail + STEP_PLANT * (run.arc > middle))
	flags = rate_flags(replace(run, offsets=stepped), "K1", "plant", 1)
	hit = [flag for flag in flags if "shoulder_rail" in flag.where and abs(flag.size - STEP_PLANT) < 1e-6
		and flag.arc is not None and abs(flag.arc - middle) <= NUMBER_STEP]
	print(f"planted N1 step: {len(flags)} N1 rate flags" + (f", first: {flags[0].text()}" if flags else ", MISSED"))
	missed += not hit or len(hit) != len(flags)
	pair = next(members for members in run_groups(0) if pair_row(members) == "K2")
	records = [record_of(member, 1) for member in pair]
	clean = meet_flags(records, "K2", "plant", 1)
	shifted = replace(records[0].offsets, median_rail=records[0].offsets.median_rail + GAP_PLANT)
	flags = meet_flags([replace(records[0], offsets=shifted), *records[1:]], "K2", "plant", 1)
	hit = [flag for flag in flags if "median_rail" in flag.where and abs(flag.size - GAP_PLANT) < 1e-6]
	print(f"planted N1 gap on {pair_name(pair)}: {len(flags)} N1 meet flags, {len(clean)} clean"
		+ (f", first: {flags[0].text()}" if flags else ", MISSED"))
	missed += bool(clean) or not hit or len(hit) != len(flags)
	return missed


def plant_check(workers: int) -> int:
	"""Each planted fault on the first K1 group must add a flag of its own measure to the clean run's."""
	control = replace(lone(0, 1.0), row="K1")
	jobs = [(control, None)] + [(control, fault) for fault in FAULTS]
	with ProcessPoolExecutor(min(workers, len(jobs)), mp_context=multiprocessing.get_context("fork")) as pool:
		results = list(pool.map(group_job, jobs))
	clean = {flag.text() for flag in results[0][0]}
	missed = 0
	for (fault, measure_name), (flags, _) in zip(FAULTS.items(), results[1:]):
		new = [flag for flag in flags if flag.text() not in clean and flag.measure.startswith(measure_name)]
		print(f"planted {fault}: {len(new)} new {measure_name} flags" + (f", first: {new[0].text()}" if new else ", MISSED"))
		missed += not new
	missed += number_plants()
	return 1 if missed else 0


def main() -> int:
	parser = argparse.ArgumentParser()
	parser.add_argument("--rows", default="", help="K rows to run, comma separated, as K1,K4 (ctl for the straights)")
	parser.add_argument("--workers", type=int, default=min(16, os.cpu_count() or 1))
	parser.add_argument("--plant", action="store_true", help="prove each measure flags its planted fault")
	parser.add_argument("--short", action="store_true", help="one group per K row, for a step's loop")
	args = parser.parse_args()
	start = time.perf_counter()
	if args.plant:
		return plant_check(args.workers)
	groups = listed_groups(args.workers, set(args.rows.split(",")) - {""}, args.short)
	listed = time.perf_counter() - start
	with ProcessPoolExecutor(args.workers, mp_context=multiprocessing.get_context("fork")) as pool:
		results = list(pool.map(group_job, [(group, None) for group in groups]))
	flags = [flag for found, _ in results for flag in found]
	for flag in flags:
		print(flag.text())
	print_summary(flags)
	for row, reason in PENDING.items():
		print(f"pending {row}: {reason}")
	print(f"not measured yet: {', '.join(NOT_YET)}")
	times = [seconds for _, seconds in results]
	per_row: defaultdict[str, list[float]] = defaultdict(list)
	for group, seconds in zip(groups, times):
		per_row[group.row].append(seconds)
	print("groups per K row, mean seconds: " + " ".join(f"{row} {len(found)} {np.mean(found):.1f}s" for row, found in sorted(per_row.items())))
	print(f"{len(groups)} groups, {len(flags)} flags, list {listed:.1f}s, wall {time.perf_counter() - start:.1f}s,"
		f" {sum(times):.0f}s in groups at {args.workers} workers")
	return 1 if flags else 0


if __name__ == "__main__":
	sys.exit(main())
