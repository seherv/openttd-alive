"""Diagonal motorway pieces: each road strip's centreline painted with the straight motorway's cross-section, which
motorway_grf.py ships at SPR_MOTORWAY_PIECE_CASTS (docs/roads-diagonal-motorway.md Look).

A piece's field is road_scene.py's, so it bends and ends where an ordinary piece of the same strip does. Distance
across the centreline maps onto the straight's cross-section (motorway_tiles.py LANES, EDGE_LINE, RAIL, ASPHALT): lanes
to 5 units, an edge line to 5.5, shoulder asphalt to 7.25 and a rail at 7.5 on the outer side, asphalt to 6 and a rail
at 6.25 on the median side. A pair has no grass, its asphalt meets on the midline under one rail. Asphalt comes from
cut_0's plain X lanes, lines are one screen pixel wide in the art's paint, and rails are beams on posts in the straight's
rail colours. On the straight a strip bends out of, its cut is the joint: the straight's own art up to the bend, the
cross-section past it.
"""
import ast
import hashlib
import importlib.util
import multiprocessing
import pickle
import zlib
from collections import OrderedDict
from collections.abc import Callable, Iterable
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, replace
from enum import StrEnum
from functools import cache, lru_cache
from pathlib import Path

import numpy as np
import PIL
import scipy.ndimage
from PIL import Image, ImageDraw

from half_piece_sprites import TRACKS, Centreline, Points, array_key, nearest_indices, palette_rgb, road_source
from junction_sprites import OGFX, PALETTE_SOURCE, ZOOMS, scaled
import motorway_section as ms
from motorway_sprites import CUT, CUT_ZOOMS, LONG_RAIL_SLOTS, load_cut
from gemini_cut import GRASS_GREENS
from motorway_tiles import ART
from motorway_tiles import CANVAS, DASH_ON, DASH_PERIOD, POST_WIDTH, RAIL_BEAM, SUPER, TOP, shape_mask
from road_scene import Field, Profile, Road, cap_along, centreline_arc
from strip_spills import RISE, SLOPES, capped_line, ground_outline, slope_height
from strip_spills import strip_ends as road_strip_ends, strip_lines as road_strip_lines

# How far across a piece reaches for TakesRoadCast: past the outer rail to the straight art's at 8.04, which a joint's
# rail bends from.
REACH = 8.25
# How near, in line units, a rail point must lie to another piece's rail to lie on it, a quarter pixel at the largest
# zoom. Two pieces measure one midline from their own lines, and a bend's rail eases off it, so they part by more only
# where the rails fork.
ON_RAIL = 1 / 16
# Half the distance between a straight pair's centrelines, a tile apart.
STRAIGHT_HALF = 8.0
# A shrub of the straight's art with a pixel this near a joint line goes whole, so the line never cuts one.
SHRUB_CLEAR = 0.5
# moved_rail reads a line's headings this many points in from its ends, solves its rays this many points at a time,
# and takes a hit this near the piece's rail.
MOVE_PROBE = 5
MOVE_BLOCK = 256
MOVE_REACH = 4.0
# A stretch of dashes stops this far in from a cap's line, at its turned line's inner edge (F8a).
DASH_CAP_INSIDE = 2.5
# A dash gap's middle on a straight's axis, where a joint's art gives way to the painted bend.
GAP_MIDDLE = float(np.mod((DASH_ON[1] + DASH_ON[0] + DASH_PERIOD) / 2, DASH_PERIOD))
# The art's slots for paint and for rails, and the height a rail pixel is taken to stand at.
PAINT_SLOTS = (12, 13, 14, 15)
RAIL_SLOTS = (19, 20, 21, 22, 23)
RAIL_MIDDLE = (RAIL_BEAM[0] + RAIL_BEAM[1]) / 2
# A joint's painted rails start this far back into its art, so the two never leave a gap between them.
JOINT_OVERLAP = 0.75
# Each piece runs its rails this far into the next piece's arc, so the two meet with no gap between their samples.
RAIL_OVERLAP = 1.0
# How far past its own arc a piece reads its rail to colour its own, so its beam's top row and posts match the next
# piece's where both draw.
RAIL_REACH = 2.0
PROFILE = Profile(ms.side(ms.SideKind.SHOULDER, 0.0).asphalt, "bare", 0.0, 0.0)
VARIANTS = ("apart, median across > 0", "apart, median across < 0", "pair, median across > 0", "pair, median across < 0")
# The straight a joint bends out of, by which of its art's long edges are medians: bit 0 its low across edge (NW on X, NE
# on Y), bit 1 its high one. Each of VARIANTS comes in all four, since a lone carriageway's straight has two shoulders.
JOINT_BANDS = 4
# The end shapes a motorway run lays: running on, bending into a straight, and open where a pair's side ends.
MOTORWAY_SHAPES = {"diagonal", "straight", "open"}
# A pair piece's partner track, on its own tile or on the facing tile, as road_cmd.cpp's HasFacingMotorwayPartner has it.
PAIR_TRACKS = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
FACING_PARTNER = {"upper": (-1, -1), "lower": (1, 1), "left": (1, -1), "right": (-1, 1)}
# The game's track order, which SetTrackBitIterator walks a tile's pieces in.
TRACK_ORDER = ("x", "y", "upper", "lower", "left", "right")
# The tiles a piece's cuts lie on, off its own, in road_cmd.cpp's ROAD_CAST_DIRECTIONS order: the 8 round it, then its own.
DIRECTIONS = ((-1, -1), (0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (0, 0))
# Every road strip of strip_ends, so the engine's RoadPieceStrip indexes the rows table.
ROAD_STRIPS = 96
# A lone piece's ends, a cap on each (K12). Only a motorway lays such a strip. A lone road piece draws a stock corner.
LONE_ENDS = ("open", "open")


def lone_line(track: str) -> Centreline:
	"""@p track's centreline as a lone piece: open at its first end, its other end stopped square on its tile edge."""
	stopped = capped_line(track, 0, "diagonal")
	return replace(stopped, open_end=True, joint=capped_line(track, 1, "diagonal").cap)


@cache
def strip_ends() -> tuple[tuple[str, tuple[str, str]], ...]:
	"""Each strip's track and end shapes: the road's strips in SPR_ROAD_PAVED_STRIPS order, then a lone piece of each
	of TRACKS."""
	return road_strip_ends() + tuple((track, LONE_ENDS) for track in TRACKS)


@cache
def strip_lines() -> tuple[tuple[str, Centreline], ...]:
	"""Each strip's track and centreline in strip_ends order."""
	return road_strip_lines() + tuple((track, lone_line(track)) for track in TRACKS)
# A cut lies on the ground it is drawn over, which rises up to RISE pixels on a slope, so cuts paint on a canvas that
# much taller, the tile's top corner as far lower.
PIECE_TOP = TOP + RISE
# Columns a cut's canvas reaches past the tile's side corners, so a post standing at a corner is drawn whole.
SIDE = 4
PIECE_LEFT = 32 + SIDE
PIECE_CANVAS = (CANVAS[0] + 2 * SIDE, CANVAS[1] + RISE)


@dataclass(frozen=True)
class Block:
	"""The 3x3 tiles round a piece as one canvas, for the cut check to paint a whole strip on. It holds the ground's
	level at each of the block's 4x4 tile corners, corner (x, y) at index 4 * x + y, the piece's own tile from (1, 1)
	to (2, 2)."""

	levels: tuple[int, ...]

	def slope(self, tile: tuple[int, int]) -> tuple[int, int]:
		"""Tile @p tile's (off the piece's own) slope in SLOPES and its lowest corner's level."""
		x, y = tile[0] + 1, tile[1] + 1
		n, w, e, s = (self.levels[4 * cx + cy] for cx, cy in ((x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1)))
		low = min(n, w, e, s)
		n, w, e, s = n - low, w - low, e - low, s - low
		steep = {(2, 1, 1, 0): 29, (0, 1, 1, 2): 23, (1, 2, 0, 1): 27, (1, 0, 2, 1): 30}
		return steep.get((n, w, e, s), 8 * n + w + 4 * e + 2 * s), low


# Where a canvas is painted: a slope in SLOPES on one tile's canvas, or a Block on the 3x3 block's.
Ground = int | Block
# Room for the block's 3 tiles across and its ground up to 2 levels.
BLOCK_CANVAS = (3 * CANVAS[0] + 2 * SIDE, PIECE_CANVAS[1] + 80)
# The block's tiles in the game's draw order (ViewportAddLandscape): by row back to front, each row left to right.
BLOCK_ORDER = tuple(sorted(((x, y) for x in (-1, 0, 1) for y in (-1, 0, 1)), key=lambda tile: (tile[0] + tile[1], tile[1] - tile[0])))


def canvas_size(ground: Ground) -> tuple[int, int]:
	return BLOCK_CANVAS if isinstance(ground, Block) else PIECE_CANVAS


def frame_origin(ground: Ground) -> tuple[int, int]:
	"""The 1x column and row of the own tile's top corner at ground level 0 on @p ground's canvas."""
	return (96 + SIDE, PIECE_TOP + 48) if isinstance(ground, Block) else (PIECE_LEFT, PIECE_TOP)


# A check walks blocks one at a time, so caching more than one block's zooms only grows a worker.
@lru_cache(maxsize=8)
def block_owner(zoom: int, block: Block) -> np.ndarray:
	"""Per pixel of @p block's canvas at @p zoom, 1 + the BLOCK_ORDER index of the tile whose ground the game draws
	there last, 0 for none."""
	masks = [tile_mask(zoom, block.slope(tile)[0]) for tile in BLOCK_ORDER]
	return block_place([mask * np.uint8(index + 1) for index, mask in enumerate(masks)], block, zoom)


def block_place(cells: list[np.ndarray | None], block: Block, zoom: int, grounds: list[np.ndarray] | None = None,
		order: list[int] | None = None) -> np.ndarray:
	"""PIECE_CANVAS @p cells, one per BLOCK_ORDER tile or None for nothing, laid on @p block's canvas at @p zoom where the
	game draws them, each over the earlier ones where it is not clear, in BLOCK_ORDER or by the indices of @p order. Where
	@p grounds gives each tile's ground pixels, each tile's ground clears the cells before it as the game's ground sprite
	does."""
	result = np.zeros((BLOCK_CANVAS[1] * zoom, BLOCK_CANVAS[0] * zoom), np.uint8)
	for index in order if order is not None else range(len(BLOCK_ORDER)):
		tile, cell = BLOCK_ORDER[index], cells[index]
		low = block.slope(tile)[1]
		column = (64 + 32 * (tile[1] - tile[0])) * zoom
		row = (48 + 16 * (tile[0] + tile[1]) - 8 * low) * zoom
		view = result[row:row + PIECE_CANVAS[1] * zoom, column:column + PIECE_CANVAS[0] * zoom]
		if grounds is not None:
			view[grounds[index]] = 0
		if cell is not None:
			view[cell != 0] = cell[cell != 0]
	return result


def rail_hold(zoom: int) -> float:
	"""How far past a tile edge, in units at @p zoom, a rail still stands at the edge's height. A rail point that far
	past the edge can still cover a pixel tile_share gives the tile before it, or the pixel above it, which takes the
	rail's top colour. A cut reads its neighbours' rails that far, at heights it knows from its own corners."""
	return 1.25 + 1 / zoom


def held(u: Points, zoom: int, tiles: tuple[int, int]) -> Points:
	"""Coordinates @p u each moved onto its tile's nearest edge within rail_hold of it, then eased back to itself over as
	much again. Its tile is the one ground_height reads it on, from @p tiles' first to last."""
	tile = 16 * np.clip(np.floor(u / 16), tiles[0], tiles[1])
	local = np.minimum(np.maximum(u - tile, 0.0), 16.0)
	hold = rail_hold(zoom)
	near = np.minimum(local, 16 - local)
	eased = np.where(near >= 2 * hold, near, np.maximum(2 * (near - hold), 0.0))
	return tile + np.where(local <= 8, eased, 16 - eased)


def ground_height(ground: Ground, x: Points, y: Points) -> Points:
	"""The ground's height in 1x pixels at tile points (@p x, @p y) of the own tile's frame: over the tile's lowest
	corner on one tile, over level 0 on a Block."""
	if not isinstance(ground, Block):
		return slope_height(ground, x, y)
	tx, ty = np.clip(np.floor(x / 16), -1, 1).astype(int), np.clip(np.floor(y / 16), -1, 1).astype(int)
	height = np.zeros(np.broadcast(x, y).shape)
	for dx, dy in np.ndindex(3, 3):
		here = (tx == dx - 1) & (ty == dy - 1)
		if not here.any():
			continue
		slope, low = ground.slope((dx - 1, dy - 1))
		local = slope_height(slope, np.broadcast_to(x, here.shape)[here] - 16 * (dx - 1),
			np.broadcast_to(y, here.shape)[here] - 16 * (dy - 1))
		height[here] = local + 8 * low
	return height


def ground_flat(ground: Ground) -> bool:
	return not any(ground.levels) if isinstance(ground, Block) else ground == 0


@cache
def palette() -> np.ndarray:
	return np.array(palette_rgb(), np.uint8)


@cache
def lanes_source(zoom: int) -> np.ndarray:
	"""cut_0's plain X lanes, laid on a tile and one either way along so a sample near a tile end finds art, with its
	paint replaced by the asphalt 4 units along."""
	image, xoffs, yoffs = load_cut(CUT)["lanes_x"][zoom]
	art = np.asarray(image)
	canvas = np.zeros((CANVAS[1] * zoom + 32 * zoom, CANVAS[0] * zoom + 64 * zoom), np.uint8)
	for step in (-1, 1, 0):
		row = (TOP + 16 * step) * zoom + yoffs + 16 * zoom
		column = (31 - 32 * step) * zoom + xoffs + 32 * zoom
		view = canvas[row:row + art.shape[0], column:column + art.shape[1]]
		view[art != 0] = art[art != 0]
	bright = np.isin(canvas, PAINT_SLOTS)
	shift = 4 * zoom
	for rows, cols in ((shift, -2 * shift), (-shift, 2 * shift)):
		moved = np.roll(np.roll(canvas, rows, 0), cols, 1)
		take = bright & ~np.isin(moved, PAINT_SLOTS) & (moved != 0)
		canvas[take] = moved[take]
		bright &= ~take
	return canvas


@cache
def paint_slot(zoom: int) -> int:
	"""The slot the straight art paints its lines in most at @p zoom."""
	cut = load_cut(CUT)
	pixels = np.concatenate([np.asarray(cut[name][zoom][0]).ravel() for name in ("lanes_x", "edge_x_nw_S", "edge_x_se_S")])
	return int(np.bincount(pixels[np.isin(pixels, PAINT_SLOTS)]).argmax())


def sample_lanes(source: np.ndarray, zoom: int, x: Points, y: Points) -> np.ndarray:
	"""@p source's pixel at X straight tile point (@p x, @p y), x kept inside the middle tile."""
	along = np.clip(np.mod(x, 16), 0.2, 15.8)
	column = np.floor((32 + 2 * (y - along)) * zoom).astype(int) + 32 * zoom
	row = np.floor((along + y - 0.5 + TOP) * zoom).astype(int) + 16 * zoom
	return source[np.clip(row, 0, source.shape[0] - 1), np.clip(column, 0, source.shape[1] - 1)]


def canvas_points(zoom: int, height: float = 0.0) -> tuple[np.ndarray, np.ndarray]:
	"""The ground tile point under each pixel centre of a CANVAS at @p zoom, for a pixel standing @p height above it,
	the tile's top corner where screen() puts it."""
	width, rows = CANVAS[0] * zoom, CANVAS[1] * zoom
	u, v = np.meshgrid((np.arange(width) + 0.5) / zoom - 32, (np.arange(rows) + 0.5) / zoom - TOP + 0.5 + height)
	return (v - u / 2) / 2, (v + u / 2) / 2


def piece_points(zoom: int, slope: Ground, height: float = 0.0) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The ground tile point under each pixel centre of @p slope's canvas at @p zoom, in the own tile's frame, for a
	pixel standing @p height above the ground, and which pixels have one."""
	if isinstance(slope, Block):
		return block_points(zoom, slope, height)
	return tile_points(zoom, slope, height)


@cache
def tile_points(zoom: int, slope: int, height: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""piece_points on one tile's canvas."""
	width, rows = (side * zoom for side in canvas_size(slope))
	left, top = frame_origin(slope)
	u, v = np.meshgrid((np.arange(width) + 0.5) / zoom - left, (np.arange(rows) + 0.5) / zoom - top + 0.5 + height)
	d = u / 2
	if ground_flat(slope):
		return (v - d) / 2, (v + d) / 2, np.ones(v.shape, bool)
	# Each column's screen row grows with x + y on any slope, so it inverts by interpolation.
	s_samples = np.linspace(-1.0, 33.0, 1361)
	s = np.full(v.shape, np.nan)
	for column in range(width):
		diff = d[0, column]
		ground = ground_height(slope, (s_samples - diff) / 2, (s_samples + diff) / 2)
		rows_up = np.maximum.accumulate(s_samples - ground)
		s[:, column] = np.interp(v[:, column], rows_up, s_samples, left=np.nan, right=np.nan)
	mapped = ~np.isnan(s)
	s = np.nan_to_num(s)
	return (s - d) / 2, (s + d) / 2, mapped


@lru_cache(maxsize=24)
def block_points(zoom: int, block: Block, height: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""piece_points on @p block: each pixel the ground point its tile's own canvas gives it, from the tile the game
	draws there last, since a tile's ground sprite reaches a little past its square on a slope."""
	owner = block_owner(zoom, block)
	size = canvas_size(block)
	x, y = (np.zeros((size[1] * zoom, size[0] * zoom)) for _ in range(2))
	for index, tile in enumerate(BLOCK_ORDER):
		slope, low = block.slope(tile)
		tx, ty, _ = piece_points(zoom, slope, height)
		column = (64 + 32 * (tile[1] - tile[0])) * zoom
		row = (48 + 16 * (tile[0] + tile[1]) - 8 * low) * zoom
		here = owner[row:row + tx.shape[0], column:column + tx.shape[1]] == index + 1
		x[row:row + tx.shape[0], column:column + tx.shape[1]][here] = tx[here] + 16 * tile[0]
		y[row:row + tx.shape[0], column:column + tx.shape[1]][here] = ty[here] + 16 * tile[1]
	return x, y, owner != 0


def place(zoom: int, slope: Ground, x: Points, y: Points, z: float, rail: bool = False) -> list[tuple[float, float]]:
	"""Tile points (@p x, @p y) standing @p z above the ground of @p slope on its canvas at @p zoom, as canvas columns
	and rows. A @p rail stands at the ground's height where held moves it, so off one tile it reads that tile's nearest
	edge."""
	placed, = place_heights(zoom, slope, x, y, (z,), rail)
	return list(zip(placed[:, 0].tolist(), placed[:, 1].tolist()))


def place_heights(zoom: int, slope: Ground, x: Points, y: Points, heights: tuple[float, ...],
		rail: bool = False) -> list[np.ndarray]:
	"""place at each of @p heights, reading the ground once: per height an (N, 2) array of canvas columns and rows."""
	x, y = np.asarray(x, float), np.asarray(y, float)
	gx, gy = x, y
	if rail:
		tiles = (-1, 1) if isinstance(slope, Block) else (0, 0)
		gx, gy = held(x, zoom, tiles), held(y, zoom, tiles)
	ground = ground_height(slope, gx, gy)
	left, top = frame_origin(slope)
	# Snapped to a binary grid, so a canvas moved by whole pixels rasterizes the same shapes the same way.
	columns = left * zoom + np.round((2 * (y - x)) * zoom * 1024) / 1024
	rows = [top * zoom + np.round((x + y - 0.5 - z - ground) * zoom * 1024) / 1024 for z in heights]
	return [np.stack([columns, row], 1) for row in rows]


def tile_mask(zoom: int, slope: Ground) -> np.ndarray:
	"""The stock tile's ground pixels on a PIECE_CANVAS at @p zoom on @p slope, so a cut meets its neighbours' pixel for
	pixel, or on a Block the 9 tiles' ground as the game draws them in turn."""
	if isinstance(slope, Block):
		return block_owner(zoom, slope) != 0
	return stock_mask(zoom, slope)


@cache
def stock_mask(zoom: int, slope: int) -> np.ndarray:
	"""tile_mask on one tile."""
	mask = np.zeros((PIECE_CANVAS[1] * zoom, PIECE_CANVAS[0] * zoom), bool)
	if slope == 0:
		stock = np.repeat(np.repeat(road_source("grass", "x") != 0, zoom, 0), zoom, 1)
		mask[PIECE_TOP * zoom:PIECE_TOP * zoom + stock.shape[0], SIDE * zoom:SIDE * zoom + stock.shape[1]] = stock
		return mask
	# ground_outline puts the tile's top corner RISE rows down.
	outline = ground_outline(slope, zoom)
	mask[TOP * zoom:TOP * zoom + outline.shape[0], SIDE * zoom:SIDE * zoom + outline.shape[1]] = outline
	return mask & piece_points(zoom, slope)[2]


def line_half_width(normals: Points) -> Points:
	"""Half the width across, in units, of a band one screen pixel wide at any zoom along a line with @p normals."""
	nx, ny = normals[:, 0], normals[:, 1]
	tangent = np.stack([2 * (nx + ny), nx - ny], 1)
	normal = np.stack([2 * (ny - nx), nx + ny], 1)
	cross = np.abs(tangent[:, 0] * normal[:, 1] - tangent[:, 1] * normal[:, 0])
	return 0.5 * np.linalg.norm(tangent, axis=1) / np.maximum(cross, 1e-9)


@dataclass(frozen=True)
class Joint:
	"""Where a strip bends out of a straight: the straight's tile off the piece's, its axis as a point index, the sign
	that makes the axis grow toward the piece, the signed axis value where the art gives way to the painted bend (the
	middle of the last dash gap before the bend), and which of the art's low and high across edges are medians."""
	tile: tuple[int, int]
	axis: int
	sigma: float
	start: float
	bands: tuple[bool, bool]

	def along(self, x: Points, y: Points) -> Points:
		return self.sigma * (x if self.axis == 0 else y)


def straight_end_index(line: Centreline, ends: tuple[str, str]) -> int:
	return 0 if ends.index("straight") == 0 else len(line.points) - 1


def joint_of(line: Centreline, ends: tuple[str, str], bands: int) -> Joint | None:
	"""@p line's joint with the straight its end bends out of, if it has one, that straight's long edges by JOINT_BANDS
	index @p bands."""
	if "straight" not in ends:
		return None
	order = np.arange(len(line.points))
	if straight_end_index(line, ends) != 0:
		order = order[::-1]
	normals = line.normals[order]
	bent = np.flatnonzero(np.abs(normals[:, 0] * normals[:, 1]) > 1e-6)[0]
	tangent = line.points[order[bent]]
	across_normal = normals[0]
	axis = 0 if abs(across_normal[1]) > 0.5 else 1
	sigma = float(np.sign(tangent[axis] - line.points[order[0]][axis]))
	signed = sigma * tangent[axis]
	start = float(np.floor((signed - sigma * GAP_MIDDLE) / DASH_PERIOD) * DASH_PERIOD + sigma * GAP_MIDDLE)
	tile = (int(np.floor(tangent[0] / 16)), int(np.floor(tangent[1] / 16)))
	return Joint(tile, axis, sigma, start, (bool(bands & 1), bool(bands & 2)))


@cache
def straight_art(axis: int, medians: tuple[bool, bool], zoom: int) -> np.ndarray:
	"""A flat plain straight's lanes and edges on a CANVAS at @p zoom, as DrawMotorwayTile lays them, a median on its
	low across edge (NW on X, NE on Y) and its high one where @p medians says."""
	name, edges = ("x", ("nw", "se")) if axis == 0 else ("y", ("ne", "sw"))
	bands = tuple("M" if median else "S" for median in medians)
	canvas = np.zeros((CANVAS[1] * zoom, CANVAS[0] * zoom), np.uint8)
	for sprite in (f"lanes_{name}", f"edge_{name}_{edges[0]}_{bands[0]}", f"edge_{name}_{edges[1]}_{bands[1]}"):
		image, xoffs, yoffs = load_cut(CUT)[sprite][zoom]
		art = np.asarray(image)
		row, column = TOP * zoom + yoffs, 31 * zoom + xoffs
		view = canvas[row:row + art.shape[0], column:column + art.shape[1]]
		view[art != 0] = art[art != 0]
	return canvas


def joint_art(joint: Joint, tile: tuple[int, int], zoom: int) -> np.ndarray:
	"""The flat straight's art on a joint's tile before its bend on a PIECE_CANVAS: each pixel takes the art's pixel
	over the same ground point, a rail's at the rail's middle height. A joint straight lies flat, so the art never bends.
	A shrub the joint line would cut goes whole, so the tile's ground shows where it stood."""
	art = straight_art(joint.axis, joint.bands, zoom).copy()
	art_x, art_y = canvas_points(zoom)
	near_line = np.abs(joint.along(art_x + 16 * joint.tile[0], art_y + 16 * joint.tile[1]) - joint.start) < SHRUB_CLEAR
	shrubs, _ = scipy.ndimage.label(np.isin(art, GRASS_GREENS), np.ones((3, 3)))
	cut = np.unique(shrubs[near_line & (shrubs > 0)])
	art[np.isin(shrubs, cut)] = 0
	kept = np.zeros((PIECE_CANVAS[1] * zoom, PIECE_CANVAS[0] * zoom), np.uint8)
	for height in (0.0, RAIL_MIDDLE):
		x, y, mapped = piece_points(zoom, 0, height)
		column = np.floor((32 + 2 * (y - x)) * zoom).astype(int)
		row = np.floor((x + y - 0.5 - height + TOP) * zoom).astype(int)
		inside = mapped & (row >= 0) & (row < art.shape[0]) & (column >= 0) & (column < art.shape[1])
		source = art[np.clip(row, 0, art.shape[0] - 1), np.clip(column, 0, art.shape[1] - 1)]
		rail = np.isin(source, RAIL_SLOTS)
		take = inside & (source != 0) & (rail == (height > 0)) & (joint.along(x + 16 * tile[0], y + 16 * tile[1]) < joint.start)
		kept[take] = source[take]
	return kept


@cache
def joint_edges(strip: int, median: float, bands: int, zoom: int) -> tuple[tuple[ms.SideKind, float], ...]:
	"""Per side of joint strip @p strip, outer then median, the kind of edge the straight art it bends out of draws
	there, its edges by JOINT_BANDS index @p bands, and where a piece's rail beam at @p zoom falls on that art's rail
	pixels. The art's rails stand a few hundredths off the section's, enough to move a beam's pixels."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	joint = joint_of(line, ends, bands)
	assert joint is not None
	end = straight_end_index(line, ends)
	across = 1 - joint.axis
	normal = float(median * line.normals[end][across])
	centre = float(line.points[end][across] - 16 * joint.tile[across])
	found = []
	for sign in (-1, 1):
		on_median_edge = joint.bands[0] if sign * normal < 0 else joint.bands[1]
		kind = ms.SideKind.MEDIAN if on_median_edge else ms.SideKind.SHOULDER
		guess = ms.side(kind, 0.0, ms.Drawn.STRAIGHT).rail
		found.append((kind, fitted_rail(joint.axis, joint.bands, zoom, centre, normal, sign, guess)))
	return tuple(found)


@cache
def fitted_rail(axis: int, medians: tuple[bool, bool], zoom: int, centre: float, normal: float, sign: int,
		guess: float) -> float:
	"""The offset near @p guess, @p sign's side of a straight along @p axis whose centreline crosses at @p centre with
	unit normal @p normal there, at which a piece's rail beam at @p zoom lands on the straight art's rail pixels."""
	art = np.zeros((PIECE_CANVAS[1] * zoom, PIECE_CANVAS[0] * zoom), np.uint8)
	art[RISE * zoom:, SIDE * zoom:(SIDE + CANVAS[0]) * zoom] = straight_art(axis, medians, zoom)
	x, y, _ = piece_points(zoom, 0, RAIL_MIDDLE)
	along, across = (x, y) if axis == 0 else (y, x)
	target = np.isin(art, RAIL_SLOTS) & (along > 1) & (along < 15) & (sign * (across - centre) * normal > ms.LANE - 1)
	t = np.linspace(1.0, 15.0, 57)

	def miss(offset: float) -> int:
		level = centre + sign * offset * normal
		points = np.stack([t, np.full_like(t, level)] if axis == 0 else [np.full_like(t, level), t], 1)
		beam, post = rail_masks([points], zoom, 0, np.array([1.0, 0.0] if axis == 0 else [0.0, 1.0]), np.zeros(2))
		return int(((beam | post) ^ target).sum())

	coarse = min(guess + np.arange(-0.5, 0.51, 0.05), key=miss)
	return float(min(coarse + np.arange(-0.05, 0.051, 0.01), key=miss))


def moved_rail(line: Centreline, ends: tuple[str, str], side: np.ndarray, piece_rail: float, art_rail: float
		) -> np.ndarray:
	"""Per point of joint line @p line, how far along @p side (its normals turned to one side) that side's rail stands:
	on the piece's own rail curve at @p piece_rail, moved along the diagonal until its straight part lies on the art's
	at @p art_rail (X16). A ramp along the arc turned the rail past the straight's heading and back."""
	points = line.points
	straight = straight_end_index(line, ends)
	diagonal = len(points) - 1 - straight
	toward = 1 if diagonal == 0 else -1
	heading = points[diagonal + toward * MOVE_PROBE] - points[diagonal]
	heading /= np.linalg.norm(heading)
	ahead = points[straight] - points[straight - toward * MOVE_PROBE]
	ahead /= np.linalg.norm(ahead)
	shift = (art_rail - piece_rail) / float(heading @ side[straight])
	curve = points + side * piece_rail + shift * heading
	reach = np.linspace(0.0, abs(shift) + 2, 60)[1:, None]
	lead, tail = curve[diagonal] - heading * reach, curve[straight] + ahead * reach
	curve = np.concatenate([lead[::-1], curve, tail] if diagonal == 0 else [tail[::-1], curve, lead])
	tangent = np.stack([side[:, 1], -side[:, 0]], 1)
	found = np.empty(len(points))
	for start in range(0, len(points), MOVE_BLOCK):
		block = slice(start, start + MOVE_BLOCK)
		apart = curve[None] - points[block, None]
		along = np.einsum("ijk,ik->ij", apart, tangent[block])
		across = np.einsum("ijk,ik->ij", apart, side[block])
		crossed = np.sign(along[:, :-1]) != np.sign(along[:, 1:])
		share = along[:, :-1] / np.where(crossed, along[:, :-1] - along[:, 1:], 1.0)
		hits = across[:, :-1] + share * (across[:, 1:] - across[:, :-1])
		# The curve meets a point's ray once near the rails, and again only far across a bend.
		nearness = np.where(crossed & (np.abs(hits - piece_rail) < MOVE_REACH), np.abs(hits - piece_rail), np.inf)
		found[block] = hits[np.arange(len(hits)), np.argmin(nearness, 1)]
	return found


@cache
def partner_half(strip: int, median: float) -> np.ndarray | None:
	"""Per point of strip @p strip's line, the distance to its pair's midline on the @p median side, where the strip
	bends out of a straight its partner bends out of a tile over, else None. The partner is the same strip a tile over,
	so the midline is the line moved half a tile toward it, one curve both pieces read whichever the game draws later."""
	lines, ends = strip_lines(), strip_ends()
	line, own_ends = lines[strip][1], ends[strip][1]
	if "straight" not in own_ends:
		return None
	partner = partner_of(strip, median)
	if partner is None:
		return None
	other, (dx, dy) = partner
	if other != strip:
		raise ValueError(f"strip {strip} pairs with strip {other}, so the pair has no midline halfway")
	return distance_across(line, median, line.points + 8 * np.array([dx, dy]))


def facing_band(strip: int, offset: tuple[int, int]) -> int:
	"""The JOINT_BANDS bit of strip @p strip's joint straight for its long edge toward the tile @p offset off the piece.
	A bend pair's two straights face each other across a median. Their pair tile runs its two pieces opposite ways, so
	each piece's bands hold its bit toward the partner."""
	joint = joint_of(strip_lines()[strip][1], strip_ends()[strip][1], 0)
	assert joint is not None, strip
	return 1 if offset[1 - joint.axis] < 0 else 2


def median_band(strip: int, median: float) -> int:
	"""The JOINT_BANDS bit of strip @p strip's joint straight for its long edge on the @p median side. A bend drawn with
	its bend partner has that partner's straight beside its own, so the game's bands hold this bit (MotorwayJointBands),
	while a piece bending away alone has a run there and never holds it."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	joint = joint_of(line, ends, 0)
	assert joint is not None, strip
	across = median * line.normals[straight_end_index(line, ends)]
	return 1 if across[1 - joint.axis] < 0 else 2


@cache
def partner_of(strip: int, median: float) -> tuple[int, tuple[int, int]] | None:
	"""The strip and tile offset of the pair partner of strip @p strip on its @p median side: a strip of the same ends
	whose straight end lies a tile across and whose diagonal runs 8 * sqrt(2) beside, else None."""
	lines, ends = strip_lines(), strip_ends()
	line, own_ends = lines[strip][1], ends[strip][1]
	end = straight_end_index(line, own_ends)
	middle = len(line.points) // 2
	side = median * line.normals[end]
	for other, ((_, other_line), (_, other_ends)) in enumerate(zip(lines, ends)):
		if other_ends != own_ends:
			continue
		for dx in range(-2, 3):
			for dy in range(-2, 3):
				points = other_line.points + 16 * np.array([dx, dy])
				beside = (points[middle] - line.points[middle]) @ (median * line.normals[middle])
				if np.allclose(points[end] - line.points[end], 2 * STRAIGHT_HALF * side, atol=0.05) and abs(beside - 2 * ms.PIECE_MEDIAN_RAIL) < 0.05:
					return other, (dx, dy)
	return None


@cache
def motorway_strips() -> tuple[int, ...]:
	"""The strips a motorway lays, by their row in the cut tables."""
	return tuple(strip for strip, (_, ends) in enumerate(strip_ends()) if set(ends) <= MOTORWAY_SHAPES)


def bend_shape(stub: bool = False) -> int:
	"""The partner shape of a bend or stub whose partner is the other carriageway's bend, or with @p stub its stub, a
	tile over (partner_half). Below them, a shape is 2 * the row of the partner strip beside, plus 1 where that strip
	bends and has no bend partner itself."""
	return 2 * len(motorway_strips()) + int(stub)


@cache
def bend_shapes() -> frozenset[int]:
	return frozenset((bend_shape(), bend_shape(True)))


def is_stub(strip: int) -> bool:
	"""Whether strip @p strip bends out of a straight and ends open, the first piece of a run laid out of a straight."""
	return set(strip_ends()[strip][1]) == {"open", "straight"}


@cache
def bend_kin(strip: int) -> int | None:
	"""The strip on the same track out of the same straight as bend or stub @p strip whose far end is open where this
	one's runs on, or the other way round, else None. Both lie on one line, the stub's cut short at its cap."""
	track, ends = strip_ends()[strip]
	swap = {"diagonal": "open", "open": "diagonal"}
	if "straight" not in ends or not all(end == "straight" or end in swap for end in ends):
		return None
	kin = tuple(swap.get(end, end) for end in ends)
	return next((other for other in motorway_strips() if strip_ends()[other] == (track, kin)), None)


@cache
def leads(strip: int, median: float) -> bool:
	"""Whether the run of bend or stub @p strip goes on, past its far end, into the tile of its bend partner on the
	@p median side. That tile's other track then holds the run's next piece, beside the partner."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	partner = partner_of(strip, median)
	assert partner is not None, (strip, median)
	inside = np.flatnonzero((line.points >= 0).all(1) & (line.points <= 16).all(1))
	edge = inside[-1] if ends.index("straight") == 0 else inside[0]
	step = line.points[edge] - line.points[edge - 1 if ends.index("straight") == 0 else edge + 1]
	past = line.points[edge] + 0.5 * step / np.linalg.norm(step)
	return (int(np.floor(past[0] / 16)), int(np.floor(past[1] / 16))) == partner[1]


def draws_midline(strip: int, median: float, shape: int | None) -> bool:
	"""Whether strip @p strip's pair piece beside partner @p shape on its @p median side draws the pair's one rail where
	the two meet on the midline. The later piece in draw order does. Bend partners share a track, so the next piece of
	the leading one's run (leads) draws it beside the other, and where the leading one is a stub, which has no next
	piece, both draw it and split its pixels by tile."""
	if strip_ends()[strip][0] in ("lower", "right"):
		return True
	if shape not in bend_shapes():
		return False
	return is_stub(strip) if leads(strip, median) else shape == bend_shape(True)


@cache
def track_middle(track: str) -> np.ndarray:
	"""The middle of @p track's piece on its tile."""
	return next(line.points[len(line.points) // 2] for (other, ends), (_, line) in zip(strip_ends(), strip_lines())
		if other == track and ends == ("diagonal", "diagonal"))


@cache
def partner_place(strip: int, median: float, partner: int) -> tuple[int, int] | None:
	"""The tile off strip @p strip's piece where strip @p partner lies beside it on its @p median side, on the partner
	track of the piece's own tile or of the facing one, as road_cmd.cpp's MotorwayPartnerShape finds it, else None."""
	ends = strip_ends()
	track = ends[strip][0]
	if ends[partner][0] != PAIR_TRACKS[track]:
		return None
	line = strip_lines()[strip][1]
	normal = median * line.normals[len(line.points) // 2]
	for dx, dy in ((0, 0), FACING_PARTNER[track]):
		beside = (track_middle(PAIR_TRACKS[track]) + 16 * np.array([dx, dy]) - track_middle(track)) @ normal
		if abs(beside - 2 * ms.PIECE_MEDIAN_RAIL) < 0.05:
			return dx, dy
	return None


# A cap across an open end: a point on its line and the heading back along the centreline into the piece.
Cap = tuple[float, float, float, float]


def caps_of(line: Centreline) -> tuple[Cap, ...]:
	"""The caps of @p line's open ends, the one way motorway code reads a cap (F9). Each moves along its heading onto
	the tile diagonal its line runs parallel to, so two caps meeting at a corner share one rail line (X18)."""
	if not line.open_end or line.cap is None:
		return ()
	if line.joint is not None:
		# A lone piece keeps a cap on each tile edge it ends on, since one diagonal cannot hold both (K12).
		return (line.cap, line.joint)
	cap_x, cap_y, heading_x, heading_y = line.cap
	corner = (0.0, 0.0) if heading_x * heading_y < 0 else (16.0, 0.0)
	past = (cap_x - corner[0]) * heading_x + (cap_y - corner[1]) * heading_y
	return ((cap_x - heading_x * past, cap_y - heading_y * past, heading_x, heading_y),)


def cap_end(cap: Cap) -> ms.End:
	"""F10's offsets in from @p cap's line, by how far its outward normal, against its heading, faces the viewer."""
	outward = -np.array(cap[2:])
	return ms.cap(float(ms.frontness(outward, 1.0)))


def carried_bend_partner(strip: int, partner: int, place: tuple[int, int]) -> tuple[int, int] | None:
	"""The tile off bend strip @p partner (at @p place off strip @p strip's piece) of its own bend partner, where that
	partner's line runs on strip @p strip's line, else None."""
	line = strip_lines()[strip][1]
	middle = line.points[len(line.points) // 2]
	partner_line = strip_lines()[partner][1]
	for side in (1.0, -1.0):
		found = partner_of(partner, side)
		if found is None:
			continue
		offset = found[1]
		carried = partner_line.points + 16 * (np.array(place) + np.array(offset))
		if np.linalg.norm(carried - middle, axis=1).min() < 0.05:
			return offset
	return None


# One side of a pairing: a strip, the median side its partner lies on, and whether it is a bend that pairs with its
# own bend partner (GetMotorwayBendPartner) and so draws its bend shape whatever lies beside it.
PairSide = tuple[int, float, bool]


def partner_median(strip: int, partner: int, place: tuple[int, int]) -> float:
	"""The median side of strip @p partner, @p place tiles off strip @p strip's piece, that this piece lies on."""
	back = (-place[0], -place[1])
	return next(side for side in (1.0, -1.0) if partner_place(partner, side, strip) == back)


def beside_points(strip: int, partner: int, place: tuple[int, int]) -> np.ndarray:
	"""Per point of strip @p strip's line, whether both it and strip @p partner @p place tiles off draw there, short of
	either's open cap, so a partner line nearer than the midline crosses this one."""
	line, own_ends = strip_lines()[strip][1], strip_ends()[strip][1]
	x, y = line.points[:, 0], line.points[:, 1]
	arc = centreline_arc(line)
	span = own_span(line, own_ends)
	beside = (arc >= span[0]) & (arc <= span[1])
	for cap_x, cap_y, heading_x, heading_y in caps_of(strip_lines()[partner][1]):
		beside &= cap_along((cap_x + 16 * place[0], cap_y + 16 * place[1], heading_x, heading_y), x, y) >= 0
	# An open span runs on past the piece's own cap, where it draws nothing for a partner to cross.
	for cap in caps_of(line):
		beside &= cap_along(cap, x, y) >= 0
	return beside


@cache
def pair_half(own: PairSide, other: PairSide) -> Points:
	"""Per point of side @p own's line, the distance across to its pair's midline beside side @p other. Beside a bend
	that pairs with its bend partner it is that bend pair's midline, which own's line runs on from. Raises ValueError
	where no such midline lies across."""
	strip, median, _ = own
	partner, _, partnered = other
	place = partner_place(strip, median, partner)
	assert place is not None, (own, other)
	line = strip_lines()[strip][1]
	points = strip_lines()[partner][1].points + 16 * np.array(place)
	if not partnered:
		return distance_across(line, median, points) / 2
	carried = carried_bend_partner(strip, partner, place)
	if carried is None:
		raise ValueError(f"the bend partner of strip {partner} runs on no line of strip {strip}")
	return distance_across(line, median, points + 8 * np.array(carried))


@cache
def pairing(first: PairSide, second: PairSide) -> bool:
	"""Whether two carriageways beside each other draw as one pair, from the side ordered first. A bend that pairs with
	its bend partner has no midline left for a third carriageway, so beside it only the piece its bend partner runs on
	into pairs. Two other sides pair where neither line comes nearer than the midline to the other where both draw."""
	if first[2] and second[2]:
		return False
	lone = [strip_ends()[side[0]][1] == LONE_ENDS for side in (first, second)]
	if any(lone) and not (all(lone) and partner_place(first[0], first[1], second[0]) == (0, 0)):
		# A lone piece pairs only with the lone piece on its own tile (K13).
		return False
	sides = (first, second) if not first[2] else (second, first)
	if sides[1][2] and "straight" in strip_ends()[sides[0][0]][1]:
		return False
	for own, other in (sides, sides[::-1]):
		if own[2]:
			continue
		try:
			half = pair_half(own, other)
		except ValueError:
			return False
		place = partner_place(own[0], own[1], other[0])
		assert place is not None, (own, other)
		beside = beside_points(own[0], other[0], place)
		if beside.any() and half[beside].min() < ms.PIECE_MEDIAN_RAIL - 0.05:
			return False
	return True


def pairs(own: PairSide, other: PairSide) -> bool:
	"""Whether sides @p own and @p other pair, one decision for both (pairing), so no side draws a pair whose partner
	draws lone."""
	return pairing(*sorted((own, other)))


@cache
def pair_partner(strip: int, median: float, shape: int) -> tuple[int, float, int, int, tuple[int, int]]:
	"""The piece beside strip @p strip's pair piece as the game draws it there. A partner that bends and has its own bend
	partner draws that bend pair, so its shape here says its bend partner is a bend, since only the piece a bend runs on
	into pairs with it (pairing).

	Args:
		strip: the strip, an index of strip_lines.
		median: the median's side as the sign of across.
		shape: the partner shape, bend_shape or 2 * row + alone.

	Returns:
		The partner's strip, median side, shape, joint bands and tile off this piece.
	"""
	ends = strip_ends()
	if shape in bend_shapes():
		_, place = partner_of(strip, median)
		back = (-place[0], -place[1])
		partner = strip if is_stub(strip) == (shape == bend_shape(True)) else bend_kin(strip)
		assert partner is not None, (strip, shape)
		median_back = next(side for side in (1.0, -1.0) if partner_of(partner, side) == (partner, back))
		assert median_band(partner, median_back) == facing_band(strip, back), (strip, median)
		return partner, median_back, bend_shape(is_stub(strip)), median_band(partner, median_back), place
	row, alone = divmod(shape, 2)
	partner = motorway_strips()[row]
	place = partner_place(strip, median, partner)
	assert place is not None, (strip, median, shape)
	median_back = partner_median(strip, partner, place)
	if "straight" in ends[partner][1] and not alone:
		return partner, median_back, bend_shape(), median_band(partner, median_back), place
	# A partner bending away alone has this piece's run, not a straight, beside its joint, so no median edge there.
	return partner, median_back, 2 * motorway_strips().index(strip) + int("straight" in ends[strip][1]), 0, place


@cache
def makes_pair(strip: int, median: float, shape: int) -> bool:
	"""Whether strip @p strip's piece beside partner @p shape (bend_shape, or 2 * row + alone) on its @p median side
	draws as a pair (pairs). A pair's median rail and a lone one's are one offset (X8), so a pair differs only in who
	draws the shared rail."""
	ends = strip_ends()
	if shape in bend_shapes():
		return partner_half(strip, median) is not None and (shape != bend_shape(True) or bend_kin(strip) is not None)
	row, alone = divmod(shape, 2)
	partner = motorway_strips()[row]
	place = partner_place(strip, median, partner)
	partner_bends = "straight" in ends[partner][1]
	if place is None or (alone and not partner_bends):
		return False
	own: PairSide = (strip, median, False)
	other: PairSide = (partner, partner_median(strip, partner, place), partner_bends and not alone)
	return pairs(own, other)


@cache
def pair_slots(strip: int, variant: int) -> tuple[tuple[int, ...], ...]:
	"""The partner shapes strip @p strip's pair piece in VARIANTS @p variant paints, grouped by what its cut on each tile
	reads (cut_signature), so every shape of a slot paints the same cells. A group's first shape is the one it paints.
	Kept in CELLS_CACHE, since working out one strip's slots takes seconds and each cut check worker reads most strips'
	slots."""
	return kept(f"slots_{strip}_{variant}", lambda: grouped_slots(strip, variant))


def grouped_slots(strip: int, variant: int) -> tuple[tuple[int, ...], ...]:
	"""pair_slots of strip @p strip in VARIANTS @p variant, worked out."""
	median = 1.0 if variant % 2 == 0 else -1.0
	slots: dict[tuple[bytes, ...], tuple[int, ...]] = {}
	for shape in range(bend_shape(True) + 1):
		if not makes_pair(strip, median, shape):
			continue
		read = tuple(cut_signature(strip, median, shape, tile) for tile in DIRECTIONS)
		slots[read] = slots.get(read, ()) + (shape,)
	return tuple(slots.values())


# How far past a tile's edges a median rail or edge still changes its cut's pixels, past the widest rail_hold.
SLOT_REACH = 4.5


def cut_signature(strip: int, median: float, shape: int | None, tile: tuple[int, int]) -> bytes:
	"""Everything strip @p strip's cut on @p tile reads of a pair: two shapes with one signature paint the same cut there.

	Args:
		strip: the strip, an index of strip_lines.
		median: the median's side as the sign of across.
		shape: the partner shape, None for a lone piece.
		tile: the cut's tile in the piece's frame.

	Returns:
		The left and front points of the median rail where it falls within SLOT_REACH of the tile, and the pieces whose
		rails it colours from (look_sources), as bytes.
	"""
	if shape is None:
		return b"lone"
	if shape in bend_shapes():
		return b"bend %d" % shape
	assert makes_pair(strip, median, shape), (strip, median, shape)
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	at = line.points + median * ms.PIECE_MEDIAN_RAIL * line.normals
	low, high = 16 * np.array(tile) - SLOT_REACH, 16 * np.array(tile) + 16 + SLOT_REACH
	near = ((at >= low) & (at <= high)).all(1)
	if line.open_end:
		near[len(line.points) // 2] = True
	read = [found(strip, median, shape, bands, zoom)[near] for found in (left_interval, median_facing)
		for bands in strip_bands(ends) for zoom in ZOOMS]
	sources = repr(look_sources(strip, median, shape)).encode()
	return np.stack(read).tobytes() + near.tobytes() + sources


def strip_bands(ends: tuple[str, str]) -> range:
	"""The bands a strip of @p ends paints: a joint's JOINT_BANDS, else 0 alone."""
	return range(JOINT_BANDS) if "straight" in ends else range(1)


def distance_across(line: Centreline, median: float, target: Points) -> Points:
	"""Per point of @p line, the distance along its normal on the @p median side to where it first crosses the @p target
	polyline. A normal that misses it past the target's end takes the nearest hit's distance."""
	distance = np.full(len(line.points), np.inf)
	normals = line.normals * median
	starts, steps = target[None, :-1, :], np.diff(target, axis=0)[None]
	for first in range(0, len(line.points), 256):
		offsets = starts - line.points[first:first + 256, None, :]
		normal = normals[first:first + 256, None, :]
		turn = normal[..., 0] * steps[..., 1] - normal[..., 1] * steps[..., 0]
		with np.errstate(divide="ignore", invalid="ignore"):
			along = (offsets[..., 0] * steps[..., 1] - offsets[..., 1] * steps[..., 0]) / turn
			share = (offsets[..., 0] * normal[..., 1] - offsets[..., 1] * normal[..., 0]) / turn
		crosses = (turn != 0) & (share >= 0) & (share <= 1) & (along > 0)
		distance[first:first + 256] = np.where(crosses, along, np.inf).min(1)
	hit = np.flatnonzero(np.isfinite(distance))
	if len(hit) == 0:
		raise ValueError("no normal of the line reaches its pair's midline")
	return np.interp(np.arange(len(distance)), hit, distance[hit])


NO_QUADS = np.zeros((0, 4, 2))


def rail_shapes(rails: list[Points], zoom: int, slope: Ground, heading: np.ndarray, shift: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The beam and post quads (N, 4, 2) of @p rails on @p slope's canvas at @p zoom, standing on its ground. Posts
	stand on a grid along @p heading fixed to the piece's own tile, @p shift off the rails' frame, so every cut shares it."""
	kept = [points for points in rails if len(points) >= 2]
	if not kept:
		return NO_QUADS, NO_QUADS
	points = np.concatenate(kept)
	top, bottom, middle = place_heights(zoom, slope, points[:, 0], points[:, 1], (RAIL_BEAM[1], RAIL_BEAM[0], RAIL_MIDDLE), True)
	joined = np.ones(len(points) - 1, bool)
	joined[np.cumsum([len(run) for run in kept])[:-1] - 1] = False
	start = np.flatnonzero(joined)
	# A rail running up the screen has no height on it, so its beam takes a pixel's width.
	half = np.array([zoom / 2, 0.0])
	beams = np.concatenate([
		np.stack([top[start], top[start + 1], bottom[start + 1], bottom[start]], 1),
		np.stack([middle[start] - half, middle[start + 1] - half, middle[start + 1] + half, middle[start] + half], 1)])
	post_points = []
	for run in kept:
		along = (run + shift) @ heading
		order = np.argsort(along, kind="stable")
		at = ms.post_places(float(along.min()), float(along.max()))
		# Between samples, so a run clipped at a tile edge puts its posts where the whole rail does.
		post_points.append(np.stack([np.interp(at, along[order], run[order, axis]) for axis in (0, 1)], 1))
	feet = np.concatenate(post_points)
	if not len(feet):
		return beams, NO_QUADS
	bottom, top = place_heights(zoom, slope, feet[:, 0], feet[:, 1], (0, RAIL_BEAM[1]), True)
	# Whole columns as the straight's column_posts takes them, so no post splits into two faint halves and vanishes.
	width = max(1, round(2 * POST_WIDTH * zoom))
	left = np.floor(bottom[:, 0] - width / 2 + 0.5)
	return beams, np.stack([
		np.stack([left, top[:, 1]], 1), np.stack([left + width, top[:, 1]], 1),
		np.stack([left + width, bottom[:, 1]], 1), np.stack([left, bottom[:, 1]], 1)], 1)


assert SUPER == 4, "coverage packs a pixel's SUPER samples in one uint32"


def coverage(mask: np.ndarray) -> np.ndarray:
	"""Per pixel, how many of the SUPER x SUPER samples of @p mask are set."""
	rows, columns = mask.shape[0] // SUPER, mask.shape[1] // SUPER
	# A word holds a pixel's SUPER (4) 0/1 bytes in one sample row, so the summed words' bytes stay under 256 and the
	# multiply adds them into the top byte with no carry.
	words = np.ascontiguousarray(mask).view(np.uint32).reshape(rows, SUPER, columns)
	summed = words.sum(1, dtype=np.uint32)
	return ((summed * np.uint32(0x01010101)) >> np.uint32(24)).astype(np.int64)


# shape_mask's threshold, 96 of 255 after its box filter rounds, in samples of SUPER².
COVERED = next(count for count in range(SUPER * SUPER + 1) if int(255 * count / (SUPER * SUPER) + 0.5) >= 96)


def rail_masks(rails: list[Points], zoom: int, slope: Ground, heading: np.ndarray, shift: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The beam and post pixels of rail_shapes."""
	beams, posts = rail_shapes(rails, zoom, slope, heading, shift)
	size = canvas_size(slope)
	beam = polygon_cover(zoom, beams, (size[1] * zoom, size[0] * zoom))
	return beam, polygon_cover(zoom, posts, (size[1] * zoom, size[0] * zoom)) & ~beam


def own_span(line: Centreline, ends: tuple[str, str]) -> tuple[float, float]:
	"""The arc of @p line its piece owns: to the tile edge at an end that runs on, where the next piece owns it, else to
	the line's end, so each point of a run is painted by one piece and its dashes stay that piece's."""
	arc = centreline_arc(line)
	inside = np.flatnonzero((line.points[:, 0] >= 0) & (line.points[:, 0] <= 16) & (line.points[:, 1] >= 0) & (line.points[:, 1] <= 16))
	first = arc[inside[0]] if ends[0] == "diagonal" else -np.inf
	second = arc[inside[-1]] if ends[1] == "diagonal" else np.inf
	return first, second


def snapped(centre: float, zoom: int) -> float:
	"""The first pixel edge of a band @p zoom pixels wide round @p centre, rounded first so a line sampled with float
	noise on a pixel edge snaps the same way along its length."""
	return float(np.floor(round(centre * 64) / 64 - zoom / 2 + 0.5))


def dash_stretch(line: Centreline, ends: tuple[str, str]) -> tuple[float, float]:
	"""The arcs of @p line's two joint lines (F8a, X15), between which its piece paints its dashes: the joint line at
	a straight's joint.start, DASH_CAP_INSIDE in from a cap's line, else the tile edge, or the line's end inside it."""
	arc = centreline_arc(line)
	x, y = line.points[:, 0], line.points[:, 1]
	found = []
	for end, kind in enumerate(ends):
		joint = joint_of(line, ends, 0)
		caps = caps_of(line)
		if kind == "straight" and joint is not None:
			inside = joint.along(x, y) - joint.start
		elif kind == "open" and caps:
			inside = cap_along(caps[end if len(caps) == 2 else 0], x, y) - DASH_CAP_INSIDE
		else:
			inside = np.minimum.reduce([x, 16 - x, y, 16 - y])
		changes = np.flatnonzero((inside[:-1] > 0) != (inside[1:] > 0))
		if not changes.size:
			found.append(float(arc[0] if end == 0 else arc[-1]))
			continue
		step = changes[0] if end == 0 else changes[-1]
		share = inside[step] / (inside[step] - inside[step + 1])
		found.append(float(arc[step] + share * (arc[step + 1] - arc[step])))
	return found[0], found[1]


def dash_mask(line: Centreline, ends: tuple[str, str], tile: tuple[int, int], zoom: int, slope: Ground) -> np.ndarray:
	"""The lane line's dashes of @p line's stretch (dash_stretch), drawn whole on a PIECE_CANVAS at @p zoom for @p tile
	of @p slope: F8's, as even on screen as the straight's, each a band one screen pixel wide along the line."""
	arc = centreline_arc(line)
	screen = ms.screen_arc(line.points)
	low, high = (np.interp(end, arc, screen) for end in dash_stretch(line, ends))
	count, period = ms.dash_plan(float(high - low))
	if ends == LONE_ENDS:
		# A lone piece's lines close a box with no dash in it (K12).
		count = 0
	polygons = []
	for index in range(count):
		along = np.linspace(low + (index + 0.25) * period, low + (index + 0.75) * period, 9)
		at = np.interp(along, screen, arc)
		points = np.stack([np.interp(at, arc, line.points[:, axis]) for axis in (0, 1)], 1) - 16 * np.array(tile)
		corners, = place_heights(zoom, slope, points[:, 0], points[:, 1], (0.0,))
		level = [abs(qx - px) >= abs(qy - py) for (px, py), (qx, qy) in zip(corners[:-1], corners[1:])]
		# A dash's ends on whole pixels along it, so it covers whole columns or rows.
		corners[0, 1 - level[0]] = np.round(corners[0, 1 - level[0]])
		corners[-1, 1 - level[-1]] = np.round(corners[-1, 1 - level[-1]])
		for (px, py), (qx, qy), flat in zip(corners[:-1], corners[1:], level):
			# A band snapped to whole pixels across, so a straight dash covers one column or row, never two half ones.
			if flat:
				top, bottom = snapped(py, zoom), snapped(qy, zoom)
				polygons.append([(px, top), (qx, bottom), (qx, bottom + zoom), (px, top + zoom)])
			else:
				left, right = snapped(px, zoom), snapped(qx, zoom)
				polygons.append([(left, py), (right, qy), (right + zoom, qy), (left + zoom, py)])
	size = canvas_size(slope)
	if not polygons:
		return np.zeros((size[1] * zoom, size[0] * zoom), bool)
	return shape_mask(zoom, polygons, [], size)


@cache
def edge_offsets(strip: int, median: float, bands: int, zoom: int) -> ms.Offsets:
	"""Per point of strip @p strip's line, where each edge stands across for paint_piece's @p median and @p bands at
	@p zoom: the one record of a piece's offsets, which N1 checks. Lone and paired pieces share it (X8). On a joint
	strip each side's rail moves from the straight art's edge to the piece's section (moved_rail), the asphalt edge
	with it (X16)."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	piece_kinds = (ms.SideKind.SHOULDER, ms.SideKind.MEDIAN)
	if joint_of(line, ends, bands) is None:
		arts = tuple((kind, ms.side(kind, 0.0).rail) for kind in piece_kinds)
	else:
		arts = joint_edges(strip, median, bands, zoom)
	offsets: list[np.ndarray] = []
	for piece_kind, (art_kind, art_rail), facing in zip(piece_kinds, arts, (-median, median)):
		piece_side = ms.side(piece_kind, 0.0)
		share = np.ones(len(line.points))
		rails = np.full(len(line.points), piece_side.rail)
		if art_rail != piece_side.rail:
			rails = moved_rail(line, ends, line.normals * facing, piece_side.rail, art_rail)
			share = np.clip((rails - art_rail) / (piece_side.rail - art_rail), 0.0, 1.0)
		front = ms.frontness(line.normals, facing)
		asphalt_art = ms.asphalt_edge(art_kind, rails, front, 0.0)
		asphalt_piece = ms.asphalt_edge(piece_kind, rails, front)
		offsets += [rails, (1 - share) * asphalt_art + share * asphalt_piece, np.full(len(share), piece_side.line_middle)]
	return ms.Offsets(*offsets)


@cache
def rail_keeps(strip: int, bands: int) -> tuple[np.ndarray, np.ndarray]:
	"""Which points of strip @p strip's line carry its piece's rails, and the rails it takes its colours from: past the
	joint's art, a little back into it, and RAIL_OVERLAP and RAIL_REACH past the piece's own arc."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	joint = joint_of(line, ends, bands)
	arc_line = centreline_arc(line)
	span = own_span(line, ends)
	past_art = np.ones(len(line.points), bool)
	if joint is not None:
		# A joint's painted rails start a little back into its art, whichever tile they stand on.
		on_joint = in_tile(line.points[:, 0], line.points[:, 1], joint.tile)
		past_art = ~on_joint | (joint.along(line.points[:, 0], line.points[:, 1]) >= joint.start - JOINT_OVERLAP)
	cover = past_art & (arc_line >= span[0] - RAIL_OVERLAP) & (arc_line <= span[1] + RAIL_OVERLAP)
	return cover, past_art & (arc_line >= span[0] - RAIL_REACH) & (arc_line <= span[1] + RAIL_REACH)


@dataclass(frozen=True)
class Scene:
	"""What a strip's cuts on one tile, slope and zoom all read, whatever their median, partner shape and bands: the
	ground points under the tile's pixels, the road's field there and the line's dashes."""
	canvas: tuple[int, ...]
	on: np.ndarray
	fx: Points
	fy: Points
	field: Field
	dashes: np.ndarray


def piece_scene(strip: int, zoom: int, tile: tuple[int, int], slope: Ground, before: Scene | None = None) -> Scene:
	"""Strip @p strip's Scene on @p tile of @p slope at @p zoom, which a joint's bands do not change. A pixel on the
	same tile point as in @p before, a Scene on a canvas of this size, takes its nearest line point from it."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	x, y, _ = piece_points(zoom, slope)
	on = tile_mask(zoom, slope)
	fx, fy = x[on] + 16 * tile[0], y[on] + 16 * tile[1]
	field = Road(line, PROFILE).field(fx, fy, None if before is None else known_nearest(before, on, fx, fy, line))
	dashes = dash_mask(line, ends, tile, zoom, slope)[on]
	return Scene(x.shape, on, fx, fy, field, dashes)


def known_nearest(before: Scene, on: np.ndarray, fx: Points, fy: Points, line: Centreline) -> np.ndarray:
	"""The nearest point of @p line to each tile point (@p fx, @p fy) of the pixels @p on. Taken from @p before where its
	pixel lies on the same point, since a point's nearest depends on nothing else, and found for the rest."""
	known = np.full(before.on.shape, -1)
	known[before.on] = before.field.nearest
	before_x, before_y = np.full(before.on.shape, np.nan), np.full(before.on.shape, np.nan)
	before_x[before.on], before_y[before.on] = before.fx, before.fy
	nearest = known[on]
	fresh = (nearest < 0) | (before_x[on] != fx) | (before_y[on] != fy)
	if fresh.any():
		nearest[fresh] = nearest_indices(np.stack([fx[fresh], fy[fresh]], 1), line.points)
	return nearest


class Form(StrEnum):
	"""How a run of rail is drawn: a wall in the back's or the front's colours, cells seen end-on (X11), or an open
	end's rail across its cap."""

	BACK = "back"
	FRONT = "front"
	UPRIGHT = "upright"
	END = "end"


# A rail of a piece: its form and its points along it.
Rail = tuple[Form, Points]


def cap_form(cap: Cap) -> Form:
	"""How @p cap's end rail is drawn: end-on cells where its line stands upright on screen, else a wall in the
	colours its outward normal shows (F3)."""
	heading = np.array([cap[2:]])
	if ms.upright(heading)[0]:
		return Form.UPRIGHT
	return Form.FRONT if ms.rail_front(heading, -1.0)[0] else Form.BACK


# An upright rail's cell and tick slots: the back's beam and post, since an upright rail is never front.
UPRIGHT_SLOTS = (ms.RAIL_BUILD.beam_slot[ms.Facing.BACK], ms.RAIL_BUILD.post_slot[ms.Facing.BACK])


def subdivided(points: Points, zoom: int) -> Points:
	"""@p points with a vertex wherever a coordinate crosses a tile edge or a line where held's hold or easing ends at
	@p zoom. Every canvas then places each stretch of rail between the same vertices, so two cuts that read a stretch
	draw it alike."""
	if len(points) < 2:
		return points
	hold = rail_hold(zoom)
	start, step = points[:-1], np.diff(points, axis=0)
	segments, shares = [np.arange(len(start))], [np.zeros(len(start))]
	for axis in (0, 1):
		low, high = np.minimum(start[:, axis], points[1:, axis]), np.maximum(start[:, axis], points[1:, axis])
		for mark in (0.0, hold, 2 * hold, 16 - 2 * hold, 16 - hold):
			level = 16 * np.floor((high - mark) / 16) + mark
			index = np.flatnonzero((level > low) & (level < high))
			segments.append(index)
			shares.append((level[index] - start[index, axis]) / step[index, axis])
	segment, share = np.concatenate(segments), np.concatenate(shares)
	order = np.lexsort((share, segment))
	segment, share = segment[order], share[order]
	return np.vstack([start[segment] + share[:, None] * step[segment], points[-1:]])


def own_front(line: Centreline, side: float) -> np.ndarray:
	"""Per point of @p line, whether a rail on its @p side (+1 along the normal, -1 against it) shows the
	viewer its front."""
	return ms.rail_front(line.normals, side)


RUN_FORMS = (Form.BACK, Form.FRONT, Form.UPRIGHT)


def rail_runs(line: Centreline, offsets: Points, keep: np.ndarray, front: np.ndarray) -> list[Rail]:
	"""The runs of the rail @p offsets across @p line where @p keep holds, in the piece's frame, one form each:
	upright where the line stands so (ms.upright), else front where @p front holds. A segment takes its first point's
	form, so runs meet at a switch point and never overlap."""
	points = line.points + line.normals * offsets[:, None]
	forms = np.where(ms.upright(line.normals), 2, front.astype(int))
	runs: list[Rail] = []
	edges = np.flatnonzero(np.diff(np.concatenate([[0], keep.astype(int), [0]])))
	for first, last in zip(edges[::2], edges[1::2]):
		# The run takes the segments on to the points either side, so a rail another piece draws on from there meets it.
		low, high = max(first - 1, 0), min(last, len(points) - 1)
		if high <= low:
			continue
		switches = low + 1 + np.flatnonzero(np.diff(forms[low:high]))
		starts, ends = np.concatenate([[low], switches]), np.concatenate([switches, [high]])
		runs += [(RUN_FORMS[forms[start]], points[start:end + 1]) for start, end in zip(starts, ends)]
	return runs


# Rails another piece colours, as rail_layer reads them: its strip, its tile off the piece and its rails in its frame.
Borrowed = tuple[int, tuple[int, int], list[Rail]]


def cut_short(points: Points, along: np.ndarray) -> Points:
	"""@p points where @p along is at least 0, with the point where they cross 0 added, so a side rail ends on its
	cap's line itself."""
	keep = along >= 0
	if keep.all() or not keep.any():
		return points[keep]
	steps = np.flatnonzero(keep[:-1] != keep[1:])
	share = along[steps] / (along[steps] - along[steps + 1])
	crossings = points[steps] + share[:, None] * (points[steps + 1] - points[steps])
	order = np.concatenate([np.flatnonzero(keep), steps + 0.5])
	return np.vstack([points[keep], crossings])[np.argsort(order, kind="stable")]


def finished_rails(line: Centreline, rails: list[Rail], ends: list[Points], zoom: int) -> list[Rail]:
	"""@p rails cut back at each open end's cap with the @p ends rails across them, subdivided at @p zoom."""
	for cap in caps_of(line):
		rails = [(form, cut_short(points, cap_along(cap, points[:, 0], points[:, 1]) - cap_end(cap).rail))
			for form, points in rails]
	rails = rails + [(Form.END, end) for end in ends]
	return [(form, subdivided(points, zoom)) for form, points in rails if len(points) >= 2]


def piece_rails(strip: int, median: float, shape: int | None, bands: int, zoom: int) -> tuple[list[Rail], list[Rail], list[Borrowed]]:
	"""The rails of strip @p strip's piece at @p zoom in its own frame, as paint_piece's arguments of the same names give
	them: those it draws, the outer rail, the median rail but where it leaves it (left_interval) and an open end's
	rail, then those it colours from, every rail on rail_keeps' reach, then the group drawers' it colours as they do
	(borrowed_rails)."""
	line = strip_lines()[strip][1]
	offsets = edge_offsets(strip, median, bands, zoom)
	keep, reach = rail_keeps(strip, bands)
	median_front = median_facing(strip, median, shape, bands, zoom)
	ends = [end_rail(cap, line, median) for cap in caps_of(line)]
	found = []
	for outer_keep, median_keep in ((keep, drawn_median(strip, median, shape, bands, zoom)), (reach, reach)):
		rails = rail_runs(line, -offsets.shoulder_rail * median, outer_keep, own_front(line, -median))
		rails += rail_runs(line, offsets.median_rail * median, median_keep, median_front)
		found.append(finished_rails(line, rails, ends, zoom))
	return found[0], found[1], borrowed_rails(strip, median, shape, bands, zoom)


def borrowed_rails(strip: int, median: float, shape: int | None, bands: int, zoom: int) -> list[Borrowed]:
	"""The median and end rails on rail_keeps' reach of each look source of strip @p strip's pair piece (look_sources), as
	the source's own cut lays them, each followed by those it borrows in turn. Where they lie the piece colours as the
	source does, so a pixel both draw, at a fork, a T or on the shared stretch, has one colour in either draw order."""
	found: list[Borrowed] = []
	for member in look_sources(strip, median, shape):
		partner, median_back, partner_shape, partner_bands, place = member
		far_band_free(member, zoom)
		line = strip_lines()[partner][1]
		offsets = edge_offsets(partner, median_back, partner_bands, zoom)
		reach = rail_keeps(partner, partner_bands)[1]
		front = median_facing(partner, median_back, partner_shape, partner_bands, zoom)
		ends = [end_rail(cap, line, median_back) for cap in caps_of(line)]
		rails = finished_rails(line, rail_runs(line, offsets.median_rail * median_back, reach, front), ends, zoom)
		found.append((partner, place, rails))
		for far, far_place, far_rails in borrowed_rails(partner, median_back, partner_shape, partner_bands, zoom):
			found.append((far, (place[0] + far_place[0], place[1] + far_place[1]), far_rails))
	return found


def read_rails(rails: list[Rail], tile: tuple[int, int], zoom: int) -> list[Rail]:
	"""The stretches of @p rails within rail_hold of @p tile's square, in its frame: all a cut there reads, each
	placed at heights its own corners give."""
	hold = rail_hold(zoom)
	found: list[Rail] = []
	for form, points in rails:
		local = points - 16 * np.array(tile, float)
		inside = ((local >= -hold - 1e-9) & (local <= 16 + hold + 1e-9)).all(1)
		edges = np.flatnonzero(np.diff(np.concatenate([[0], inside.astype(int), [0]])))
		found += [(form, local[first:last]) for first, last in zip(edges[::2], edges[1::2]) if last - first >= 2]
	return found


@cache
def tile_share(zoom: int, slope: int) -> np.ndarray:
	"""The pixels of a PIECE_CANVAS at @p zoom a cut on @p slope draws rails on: those whose centre, standing RAIL_MIDDLE
	over the ground, lies over the tile, its near edges the next tiles'. Each column's bounds are the rows of its two
	edge points, whose heights the neighbours share, so the cuts round a point split the screen with no gap or overlap."""
	width, rows = PIECE_CANVAS[0] * zoom, PIECE_CANVAS[1] * zoom
	d = ((np.arange(width) + 0.5) / zoom - PIECE_LEFT) / 2

	def row(x: Points, y: Points) -> Points:
		found = (x + y - 0.5 - RAIL_MIDDLE - slope_height(slope, x, y)) * zoom
		return PIECE_TOP * zoom + np.round(found * 1024) / 1024

	first, last = row(np.maximum(-d, 0), np.maximum(d, 0)), row(np.minimum(16 - d, 16), np.minimum(16 + d, 16))
	centres = np.arange(rows)[:, None] + 0.5
	return (np.abs(d) < 16)[None] & (centres >= first[None]) & (centres < last[None])


@lru_cache(maxsize=8)
def block_share(zoom: int, block: Block) -> np.ndarray:
	"""tile_share of each of @p block's tiles laid where the game draws its cut: the pixels some cut of the block
	draws."""
	cells = [tile_share(zoom, block.slope(tile)[0]).astype(np.uint8) for tile in BLOCK_ORDER]
	return block_place(cells, block, zoom) != 0


# polygon_cover's masks, bit-packed and keyed by a hash of their polygons, newest last. A Block reference fills a piece's
# rails alike on every block whose raised tiles they miss, and every band of a piece fills its look sources' alike.
COVERS: OrderedDict[bytes, np.ndarray] = OrderedDict()
COVERS_BYTES = 96 << 20
covers_held = 0


def polygon_cover(zoom: int, polygons: np.ndarray, shape: tuple[int, int]) -> np.ndarray:
	"""The pixels of a canvas of @p shape at @p zoom that @p polygons cover as shape_mask fills them, kept in COVERS."""
	if not len(polygons):
		return np.zeros(shape, bool)
	key = array_key(polygons) + f"{zoom} {shape}".encode()
	known = COVERS.get(key)
	if known is not None:
		COVERS.move_to_end(key)
		return np.unpackbits(known, count=shape[0] * shape[1]).reshape(shape).astype(bool)
	global covers_held
	found = filled_cover(zoom, polygons, shape)
	COVERS[key] = np.packbits(found)
	covers_held += len(COVERS[key])
	while covers_held > COVERS_BYTES:
		covers_held -= len(COVERS.popitem(last=False)[1])
	return found


def filled_cover(zoom: int, polygons: np.ndarray, shape: tuple[int, int]) -> np.ndarray:
	"""polygon_cover's pixels, filled. The polygons fill a box of whole pixels round them, so moving them by whole
	pixels fills the same samples."""
	found = np.zeros(shape, bool)
	corners = polygons.reshape(-1, 2)
	left, top = max(int(np.floor(corners[:, 0].min())) - 1, 0), max(int(np.floor(corners[:, 1].min())) - 1, 0)
	right, bottom = min(int(np.ceil(corners[:, 0].max())) + 1, shape[1]), min(int(np.ceil(corners[:, 1].max())) + 1, shape[0])
	if right <= left or bottom <= top:
		return found
	mask = Image.new("L", ((right - left) * SUPER, (bottom - top) * SUPER), 0)
	draw = ImageDraw.Draw(mask).draw
	ink = draw.draw_ink(255)
	for polygon in ((polygons - np.array([left, top], float)) * SUPER).reshape(len(polygons), -1).tolist():
		draw.draw_polygon(polygon, ink, 1)
	found[top:bottom, left:right] = coverage(np.asarray(mask) != 0) >= COVERED
	return found


def joint_rails(joint: Joint, tile: tuple[int, int], zoom: int, slope: Ground) -> np.ndarray:
	"""The joint art's rail pixels on the canvas of a cut on @p tile of @p slope, or on a Block's. The joint's tile lies
	flat at the level of the corners it shares with @p tile, so every cut round it places the art alike."""
	art = joint_art(joint, joint.tile, zoom)
	art = np.where(np.isin(art, RAIL_SLOTS), art, 0).astype(np.uint8)
	if isinstance(slope, Block):
		cells: list[np.ndarray | None] = [None] * len(BLOCK_ORDER)
		cells[BLOCK_ORDER.index(joint.tile)] = art
		return block_place(cells, slope, zoom)
	dx, dy = joint.tile[0] - tile[0], joint.tile[1] - tile[1]
	if max(abs(dx), abs(dy)) > 1:
		return np.zeros_like(art)
	shared = np.clip(16 * np.array([dx, dy], float) + 8, 0, 16)
	level = float(slope_height(slope, shared[0], shared[1]))
	rows, columns = int(round((16 * (dx + dy) - level) * zoom)), 32 * (dy - dx) * zoom
	moved = np.zeros_like(art)
	height, width = art.shape
	moved[max(rows, 0):height + min(rows, 0), max(columns, 0):width + min(columns, 0)] = \
		art[max(-rows, 0):height - max(rows, 0), max(-columns, 0):width - max(columns, 0)]
	return moved


def read_placed(rails: list[Rail], place: tuple[int, int], tile: tuple[int, int], slope: Ground,
		zoom: int) -> tuple[list[Rail], np.ndarray]:
	"""@p rails of the piece @p place off this one, in its frame, as a cut of this piece on @p tile of @p slope reads them
	(read_rails, all of them on a Block), and the shift from where they lie on its canvas to the rails' frame."""
	offset = 16 * np.array(place, float)
	if isinstance(slope, Block):
		return [(form, points + offset) for form, points in rails], -offset
	local = (tile[0] - place[0], tile[1] - place[1])
	return read_rails(rails, local, zoom), 16 * np.array(local, float)


def whole_rows(beams: np.ndarray, posts: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""@p beams with each quad that lies level on screen and under a pixel tall moved onto the one pixel row the
	straight's column_beam takes, and the tops of @p posts with them, so no post stands over its beam. Filled by cover,
	such a beam took 2 rows where it straddled a row border, which hid the gap under a front cap's turned line (P2)."""
	def row(values: np.ndarray) -> np.ndarray:
		# Rounded first as snapped does, so two caps on one line whose tops lie on a row border take the same row.
		return np.floor(np.round(values * 64) / 64 + 0.5)

	if not len(beams):
		return beams, posts
	rows = beams[:, :, 1]
	tall = rows[:, 3] - rows[:, 0]
	level = (np.abs(rows[:, 0] - rows[:, 1]) < 1e-3) & (np.abs(rows[:, 3] - rows[:, 2]) < 1e-3) & (tall > 0) & (tall < 1)
	if not level.any():
		return beams, posts
	moved = beams.copy()
	moved[level, 0, 1] = moved[level, 1, 1] = row(rows[level, 0])
	moved[level, 2, 1] = moved[level, 3, 1] = row(rows[level, 0]) + 1
	stood = posts.copy()
	stood[:, :2, 1] = row(posts[:, :2, 1])
	return moved, stood


def on_cap(cap: Cap, ends: list[Points], shift: np.ndarray) -> list[Points]:
	"""Those of the end rails @p ends, @p shift off their line's frame, that lie on @p cap's line: a lone piece has an
	end rail on each of its two caps, each drawn in its own cap's form."""
	return [points for points in ends if np.abs(cap_along(cap, points[:, 0] + shift[0], points[:, 1] + shift[1])).max() < 0.01]


def form_masks(strip: int, read: list[Rail], zoom: int, slope: Ground, shift: np.ndarray,
		size: tuple[int, int]) -> list[tuple[Form, np.ndarray, np.ndarray]]:
	"""Per form, back, front then upright, the beam and post pixels of strip @p strip's @p read rails on a canvas of
	@p size at @p zoom on @p slope, @p shift off the strip's frame, an open end's rail with its cap's form (cap_form). An
	upright run's are its cells and ticks (upright_cells)."""
	line = strip_lines()[strip][1]
	heading = post_heading(line)
	ends = [points for kind, points in read if kind == Form.END]
	# An end rail's posts stand on a grid along its cap line from the piece's cap.
	grids = [(cap_form(cap), np.array([-cap[3], cap[2]]), shift - np.array(cap[:2]), on_cap(cap, ends, shift))
		for cap in caps_of(line)]
	found = []
	for form in (Form.BACK, Form.FRONT):
		beams, posts = rail_shapes([points for kind, points in read if kind == form], zoom, slope, heading, shift)
		for _, across, cap_shift, own in (grid for grid in grids if grid[0] == form):
			end_beams, end_posts = whole_rows(*rail_shapes(own, zoom, slope, across, cap_shift))
			beams, posts = np.concatenate([beams, end_beams]), np.concatenate([posts, end_posts])
		beam = polygon_cover(zoom, beams, size)
		found.append((form, beam, polygon_cover(zoom, posts, size) & ~beam))
	upright = [points for kind, points in read if kind == Form.UPRIGHT]
	cells, ticks = upright_cells(upright, zoom, slope, heading, shift, size)
	for _, across, cap_shift, own in (grid for grid in grids if grid[0] == Form.UPRIGHT):
		end_cells, end_ticks = upright_cells(own, zoom, slope, across, cap_shift, size)
		cells, ticks = cells | end_cells, ticks | end_ticks
	found.append((Form.UPRIGHT, cells, ticks))
	return found


def upright_cells(runs: list[Points], zoom: int, slope: Ground, heading: np.ndarray, shift: np.ndarray,
		size: tuple[int, int]) -> tuple[np.ndarray, np.ndarray]:
	"""The cells and ticks of upright @p runs on a canvas of @p size: in each pixel row whose centre
	the beam's middle line crosses, zoom cells from ms.upright_column, and at each post place on @p heading, @p shift off
	the runs' frame as rail_shapes reads it, the run's cells of the zoom rows round its point.

	Args:
		runs: the upright runs' points, each running down or up the screen.
		zoom: the canvas zoom.
		slope: the ground the runs stand on.
		heading: the diagonal the posts stand along (post_heading).
		shift: from the runs' frame to the frame the post grid is fixed to.
		size: the canvas's rows and columns.

	Returns:
		The cell pixels, then the tick pixels, which lie on cells.
	"""
	cells, ticks = np.zeros(size, bool), np.zeros(size, bool)
	for run in runs:
		if len(run) < 2:
			continue
		middle, = place_heights(zoom, slope, run[:, 0], run[:, 1], (RAIL_MIDDLE,), True)
		if middle[-1, 1] < middle[0, 1]:
			middle = middle[::-1]
		# On a sloped tile the ground `held` eases can lift the line back up the screen by under a tenth of a pixel, so
		# rows read its running lowest point.
		lowest = np.maximum.accumulate(middle[:, 1])
		keep = np.concatenate([[True], np.diff(lowest) > 0])
		x, y = middle[keep, 0], lowest[keep]
		rows = np.arange(np.ceil(y[0] - 0.5), np.ceil(y[-1] - 0.5)).astype(int)
		if not len(rows):
			continue
		columns = ms.upright_column(np.interp(rows + 0.5, y, x), zoom)
		along = (run + shift) @ heading
		along_order = np.argsort(along, kind="stable")
		at = ms.post_places(float(along.min()), float(along.max()))
		feet = np.stack([np.interp(at, along[along_order], run[along_order, axis]) for axis in (0, 1)], 1)
		tick_rows = np.zeros(len(rows), bool)
		if len(feet):
			points, = place_heights(zoom, slope, feet[:, 0], feet[:, 1], (RAIL_MIDDLE,), True)
			for first in np.floor(points[:, 1] - zoom / 2 + 0.5).astype(int):
				tick_rows[max(first - rows[0], 0):max(first + zoom - rows[0], 0)] = True
		for row, column, ticked in zip(rows.tolist(), columns.tolist(), tick_rows.tolist()):
			if not 0 <= row < size[0]:
				continue
			cells[row, max(column, 0):max(column + zoom, 0)] = True
			if ticked:
				ticks[row, max(column, 0):max(column + zoom, 0)] = True
	return cells, ticks


def rail_layer(strip: int, rails: list[Rail], reach: list[Rail], borrowed: list[Borrowed], zoom: int, tile: tuple[int, int],
		slope: Ground, art: np.ndarray, share: np.ndarray | None) -> np.ndarray:
	"""The rail pixels of a cut of strip @p strip on @p tile of @p slope: those @p rails cover, coloured as all the rails
	on @p reach draw them in the straight's rail colours, then as each piece of @p borrowed draws its rails, the joint's
	@p art where no rail covers, kept on @p share.

	Args:
		strip: the strip, an index of strip_lines.
		rails: the rails the piece draws (piece_rails).
		reach: the rails it takes colours from, so where another piece draws on a rail both colour its pixels alike.
		borrowed: the group drawers' rails it colours as they do (borrowed_rails).
		zoom: the canvas zoom.
		tile: the tile the cut lies on, the piece's own (0, 0) or a neighbour.
		slope: the tile's slope, or a Block to paint the piece whole.
		art: the joint art's rail pixels on the canvas.
		share: the pixels the cut draws, None for all.

	Returns:
		The rail pixels, palette indices, 0 where clear.
	"""
	covered = np.zeros(art.shape, bool)
	read, shift = read_placed(rails, (0, 0), tile, slope, zoom)
	for _, beam, post in form_masks(strip, read, zoom, slope, shift, art.shape):
		covered |= beam | post
	painted = np.zeros(art.shape, np.uint8)
	for source_strip, place, source in [(strip, (0, 0), reach), *borrowed]:
		read, shift = read_placed(source, place, tile, slope, zoom)
		upright = []
		for form, beam, post in form_masks(source_strip, read, zoom, slope, shift, art.shape):
			if form == Form.UPRIGHT:
				upright.append((beam, post))
				continue
			beam_slot, top_slot, post_slot = LONG_RAIL_SLOTS[form]
			painted = np.where(post, post_slot, painted)
			painted = np.where(beam, beam_slot, painted)
			above = np.roll(beam, 1, 0)
			above[0] = False
			painted = np.where(beam & ~above, top_slot, painted)
		# A source's end-on cells beat only that source's walls. A borrowed source never knows this piece's cells, so
		# its walls cover them here as they do where it draws itself.
		for cells, _ in upright:
			painted = np.where(cells, UPRIGHT_SLOTS[0], painted)
		for _, ticks in upright:
			painted = np.where(ticks, UPRIGHT_SLOTS[1], painted)
	painted = np.where(covered, painted, art)
	return (painted if share is None else np.where(share, painted, 0)).astype(np.uint8)


# A piece beside a pair piece: its strip, median side, partner shape, joint bands and tile off the pair piece.
Beside = tuple[int, float, int, int, tuple[int, int]]


def curve_segment(points: Points, curve: Points, segments: np.ndarray) -> np.ndarray:
	"""Per one of @p points, the nearest of the @p segments of polyline @p curve where it lies within ON_RAIL of it, else
	-1."""
	found = np.full(len(points), -1)
	if not len(segments):
		return found
	starts, steps = curve[segments], curve[segments + 1] - curve[segments]
	lengths = np.maximum((steps ** 2).sum(1), 1e-12)
	for first in range(0, len(points), 256):
		part = points[first:first + 256, None, :] - starts[None]
		along = np.clip((part * steps[None]).sum(2) / lengths[None], 0, 1)
		gaps = ((part - along[..., None] * steps[None]) ** 2).sum(2)
		nearest = gaps.argmin(1)
		on = gaps[np.arange(len(nearest)), nearest] < ON_RAIL ** 2
		found[first:first + 256] = np.where(on, segments[nearest], -1)
	return found


def on_curve(points: Points, curve: Points, segments: np.ndarray) -> np.ndarray:
	"""Which of @p points lie on the @p segments of polyline @p curve, within ON_RAIL."""
	return curve_segment(points, curve, segments) >= 0


def far_band_free(member: Beside, zoom: int) -> None:
	"""Asserts that the far band of @p member, a piece of a pair piece's group, moves neither its median rail nor where
	that rail is kept, since the pair piece does not know that band."""
	partner, median_back, partner_shape, partner_bands, _ = member
	if len(strip_bands(strip_ends()[partner][1])) <= 1:
		return
	offsets = edge_offsets(partner, median_back, partner_bands, zoom)
	far = partner_bands | ((JOINT_BANDS - 1) & ~median_band(partner, median_back))
	offsets_far = edge_offsets(partner, median_back, far, zoom)
	for offset, offset_far in ((offsets.median_rail, offsets_far.median_rail), (offsets.median_asphalt, offsets_far.median_asphalt)):
		assert np.allclose(offset, offset_far), partner
	for kept, kept_far in zip(rail_keeps(partner, partner_bands), rail_keeps(partner, far)):
		assert np.array_equal(kept, kept_far), partner
	assert np.array_equal(median_cover(partner, median_back, partner_shape, partner_bands, zoom),
		median_cover(partner, median_back, partner_shape, far, zoom)), partner


def member_curve(member: Beside, zoom: int) -> Points:
	"""The median rail of a piece of a pair piece's group in that piece's frame, as the member's own cut lays it."""
	far_band_free(member, zoom)
	partner, median_back, _, partner_bands, place = member
	offsets = edge_offsets(partner, median_back, partner_bands, zoom)
	line = strip_lines()[partner][1]
	return line.points + 16 * np.array(place) + median_back * offsets.median_rail[:, None] * line.normals


def group_drawers(strip: int, median: float, shape: int, bands: int, zoom: int) -> list[tuple[Beside, Points]]:
	"""The pieces of strip @p strip's pair piece's group (pair_group) that draw the midline (draws_midline), each with its
	median rail in this piece's frame (member_curve)."""
	return [(member, member_curve(member, zoom)) for member in pair_group(strip, median, shape) if draws_midline(*member[:3])]


def ranks_later(track: str, other_track: str, place: tuple[int, int]) -> bool:
	"""Whether a piece on @p other_track @p place off one on @p track ranks after it: by tile row x+y, then column y-x
	(BLOCK_ORDER), then track (TRACK_ORDER). A fixed tie-break between two pieces, not the game's stack, which goes
	per tile (draw_key)."""
	key = (place[0] + place[1], place[1] - place[0])
	return key > (0, 0) if key != (0, 0) else TRACK_ORDER.index(other_track) > TRACK_ORDER.index(track)


@cache
def look_sources(strip: int, median: float, shape: int | None) -> tuple[Beside, ...]:
	"""The pieces of strip @p strip's pair piece's group (pair_group) whose look it takes where their rails meet its own:
	each that does not see it in turn, as a bend does not see the run beside its bend pair, and a partner that sees it
	and ranks above it, drawing the midline where it does not, or else drawn later by the game. So of two pieces that
	share pixels, one gives the look and the other, which knows it, follows."""
	if shape is None:
		return ()
	found = []
	draws = draws_midline(strip, median, shape)
	for member in pair_group(strip, median, shape):
		partner, median_back, partner_shape, _, place = member
		back = pair_partner(partner, median_back, partner_shape)
		if back[:2] == (strip, median) and back[4] == (-place[0], -place[1]):
			partner_draws = draws_midline(partner, median_back, partner_shape)
			if partner_draws != draws and not partner_draws:
				continue
			if partner_draws == draws and not ranks_later(strip_ends()[strip][0], strip_ends()[partner][0], place):
				continue
		found.append(member)
	return tuple(found)


@cache
def median_facing(strip: int, median: float, shape: int | None, bands: int, zoom: int) -> np.ndarray:
	"""Per point of strip @p strip's line, whether its piece's median rail shows its front. Wherever it lies on the rail a
	look source (look_sources) colours from (rail_keeps' reach), it takes that piece's facing there, so one rail two
	pieces draw has one look in either draw order. A point takes the facing of the source's segment it lies on,
	which is that segment's first point's (rail_runs)."""
	line = strip_lines()[strip][1]
	front = own_front(line, median)
	sources = look_sources(strip, median, shape)
	if not sources:
		return front
	own_curve = line.points + median * edge_offsets(strip, median, bands, zoom).median_rail[:, None] * line.normals
	for member in sources:
		partner, median_back, partner_shape, partner_bands, _ = member
		reach = rail_keeps(partner, partner_bands)[1]
		segment = curve_segment(own_curve, member_curve(member, zoom), np.flatnonzero(reach[:-1] & reach[1:]))
		partner_front = median_facing(partner, median_back, partner_shape, partner_bands, zoom)
		on = segment >= 0
		front[on] = partner_front[segment[on]]
	return front


@cache
def median_cover(strip: int, median: float, shape: int | None, bands: int, zoom: int) -> np.ndarray:
	"""Per point of strip @p strip's line, whether its piece's median rail runs there: on its kept stretch, short of an
	open end's rail."""
	line = strip_lines()[strip][1]
	cover = rail_keeps(strip, bands)[0]
	rail = line.points + median * edge_offsets(strip, median, bands, zoom).median_rail[:, None] * line.normals
	for cap in caps_of(line):
		cover = cover & (cap_along(cap, rail[:, 0], rail[:, 1]) >= cap_end(cap).rail)
	return cover


def drawn_median(strip: int, median: float, shape: int | None, bands: int, zoom: int) -> np.ndarray:
	"""Per point of strip @p strip's line, whether its piece draws its median rail there: median_cover but where it
	leaves the rail to another piece (left_interval)."""
	cover = median_cover(strip, median, shape, bands, zoom)
	return cover if shape is None else cover & ~left_interval(strip, median, shape, bands, zoom)


def inner_runs(keep: np.ndarray, arc: np.ndarray, margin: float) -> np.ndarray:
	"""The points of @p keep at least @p margin of @p arc inside both ends of their run."""
	edges = np.flatnonzero(np.diff(np.concatenate([[0], keep.astype(int), [0]])))
	inner = np.zeros_like(keep)
	for first, last in zip(edges[::2], edges[1::2]):
		inner[first:last] = (arc[first:last] >= arc[first] + margin) & (arc[first:last] <= arc[last - 1] - margin)
	return inner


@cache
def left_interval(strip: int, median: float, shape: int, bands: int, zoom: int) -> np.ndarray:
	"""Per point of strip @p strip's line, whether its pair piece, where it does not draw the pair's midline
	(draws_midline), leaves its median rail to a piece of its group (pair_group) that does. A point counts where it lies
	on that piece's rail RAIL_OVERLAP inside a stretch it covers (median_cover), so the two overlap where one stops and
	a fork's point is where the curves part. The drawer's far band, which this piece does not know, must not move it."""
	line = strip_lines()[strip][1]
	left = np.zeros(len(line.points), bool)
	if draws_midline(strip, median, shape):
		return left
	own_curve = line.points + median * edge_offsets(strip, median, bands, zoom).median_rail[:, None] * line.normals
	for (partner, median_back, partner_shape, partner_bands, _), curve in group_drawers(strip, median, shape, bands, zoom):
		cover = median_cover(partner, median_back, partner_shape, partner_bands, zoom)
		inner = inner_runs(cover, centreline_arc(strip_lines()[partner][1]), RAIL_OVERLAP)
		left |= on_curve(own_curve, curve, np.flatnonzero(inner[:-1] & inner[1:]))
	return left


@cache
def pair_group(strip: int, median: float, shape: int) -> tuple[Beside, ...]:
	"""The pieces whose rails meet those of strip @p strip's pair piece beside partner @p shape: its pair partner
	(pair_partner) and, where that partner draws a bend pair, the partner's own bend partner, whose run this piece
	goes on from."""
	partner = pair_partner(strip, median, shape)
	if shape in bend_shapes() or partner[2] not in bend_shapes():
		return (partner,)
	far_strip, far_median, far_shape, far_bands, far_place = pair_partner(*partner[:3])
	place = partner[4]
	return partner, (far_strip, far_median, far_shape, far_bands, (place[0] + far_place[0], place[1] + far_place[1]))


def paint_piece(strip: int, median: float, shape: int | None, zoom: int,
		tile: tuple[int, int] = (0, 0), slope: Ground = 0, bands: int = 0, owned: bool = True) -> tuple[np.ndarray, np.ndarray]:
	"""Strip @p strip's carriageway cut on @p tile, its own (0, 0) or a neighbour, on a PIECE_CANVAS at @p zoom, its median
	on the side of @p median's sign. A pair piece's median rail is left where its partner @p shape draws it
	(left_interval).
	Out of a straight the edges start where the straight's art draws them and reach the cross-section through the bend.

	Args:
		strip: the strip, an index of strip_lines.
		median: the median's side as the sign of across.
		shape: the partner shape beside a pair piece (makes_pair), None for a lone carriageway.
		zoom: the canvas zoom.
		tile: the tile the cut lies on, the piece's own (0, 0) or a neighbour.
		slope: the tile's slope (SLOPES), whose ground the cut lies on, or a Block to paint the strip whole on the 3x3
			tiles round its own (0, 0) as the cut check's reference.
		bands: the long edges of the straight a joint bends out of, a JOINT_BANDS index.
		owned: whether the rails hold only the pixels the cut's tile owns (tile_share), or every pixel its rails cover.

	Returns:
		The cut's ground and its rails, palette indices, 0 where clear. The game draws the rails after all ground
		(DrawMotorwayPieceCut), so they stand whole over every tile's ground.
	"""
	return CutPainter(strip).paint(median, shape, zoom, tile, slope, bands, owned)


class CutPainter:
	"""Paints strip cuts as paint_piece does and keeps what several cuts read alike: each Scene and each piece's rails.
	forget() drops the scenes at a caller's boundary. The rails stay for the painter's strip, since no tile or slope
	moves them."""

	def __init__(self, strip: int) -> None:
		self.strip = strip
		self.scenes: dict[tuple[tuple[int, int], Ground, int], Scene] = {}
		self.rails: dict[tuple, tuple[list[Rail], list[Rail], list[Borrowed]]] = {}
		# The last Block Scene per zoom, kept past forget(), since the next Block's scene shares most of its points.
		self.block_scenes: dict[int, Scene] = {}

	def forget(self) -> None:
		self.scenes.clear()

	def paint(self, median: float, shape: int | None, zoom: int, tile: tuple[int, int],
			slope: Ground, bands: int, owned: bool = True) -> tuple[np.ndarray, np.ndarray]:
		"""paint_piece's cut of this painter's strip, from the parts it already holds."""
		strip = self.strip
		scene = self.scenes.get((tile, slope, zoom))
		block = isinstance(slope, Block)
		if scene is None:
			before = self.block_scenes.get(zoom) if block else None
			scene = self.scenes[(tile, slope, zoom)] = piece_scene(strip, zoom, tile, slope, before)
			if block:
				self.block_scenes[zoom] = scene
		line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
		span = own_span(line, ends)
		on, fx, fy, field = scene.on, scene.fx, scene.fy, scene.field
		a = field.across * median
		arc_line = centreline_arc(line)
		offsets = edge_offsets(strip, median, bands, zoom)
		joint = joint_of(line, ends, bands)
		arc = arc_line[field.nearest]
		median_edge = offsets.median_asphalt[field.nearest]
		drawn = (a >= -offsets.shoulder_asphalt[field.nearest]) & (a <= median_edge) & field.keep & (arc >= span[0]) & (arc <= span[1])
		width = line_half_width(line.normals)[field.nearest]
		paint = np.abs(-a - offsets.shoulder_line[field.nearest]) < width
		paint |= np.abs(a - offsets.median_line[field.nearest]) < width
		for cap in caps_of(line):
			end, section = cap_along(cap, fx, fy), cap_end(cap)
			drawn &= end >= section.asphalt
			turned_width = float(line_half_width(np.array([cap[2:]]))[0])
			# The side lines end on the turned line, which reaches across to their outer edges (X17).
			paint &= end >= section.line_middle - turned_width
			reach = (a >= -offsets.shoulder_line[field.nearest] - width) & (a <= offsets.median_line[field.nearest] + width)
			paint |= (np.abs(end - section.line_middle) < turned_width) & reach
		result = np.zeros(scene.canvas, np.uint8)
		joint_start = -np.inf if joint is None else joint.start
		if joint is not None and (block or tile == joint.tile):
			on_joint_ground = block_owner(zoom, slope)[on] == BLOCK_ORDER.index(joint.tile) + 1 if block else np.True_
			drawn &= ~on_joint_ground | (joint.along(fx, fy) >= joint_start)
			art = joint_art(joint, joint.tile if block else tile, zoom)
			result = np.where(np.isin(art, RAIL_SLOTS), 0, art).astype(np.uint8)
			if isinstance(slope, Block):
				# The reference lays the copy as the joint tile's cut is drawn: a later tile's ground clears its ground
				# pixels past the joint tile's diamond, as it clears the straight's own.
				cells: list[np.ndarray | None] = [None] * len(BLOCK_ORDER)
				grounds = [tile_mask(zoom, slope.slope(here)[0]) for here in BLOCK_ORDER]
				cells[BLOCK_ORDER.index(joint.tile)] = result
				result = block_place(cells, slope, zoom, grounds)
		paint |= scene.dashes
		pixels = np.where(paint, paint_slot(zoom), sample_lanes(lanes_source(zoom), zoom, fx, 3.5 + np.mod(fy, 4)))
		result[on] = np.where(drawn, pixels, result[on])
		rails_at = (median, shape, bands, zoom)
		rails = self.rails.get(rails_at)
		if rails is None:
			rails = self.rails[rails_at] = piece_rails(strip, median, shape, bands, zoom)
		art = np.zeros(scene.canvas, np.uint8) if joint is None else joint_rails(joint, tile, zoom, slope)
		share = None if not owned else block_share(zoom, slope) if block else tile_share(zoom, slope)
		return result.astype(np.uint8), rail_layer(strip, *rails, zoom, tile, slope, art, share)


def post_heading(line: Centreline) -> np.ndarray:
	"""The diagonal nearest @p line's chord, along which its posts stand. A tile holds a whole number of posts along
	it, so every strip's grid is the same one on the map and two strips sharing a rail share its posts."""
	chord = line.points[-1] - line.points[0]
	return np.sign(chord) / np.sqrt(2)


def in_tile(x: Points, y: Points, tile: tuple[int, int]) -> np.ndarray:
	"""Which points of the own tile's frame lie on @p tile, edges included."""
	return (x >= 16 * tile[0]) & (x <= 16 * tile[0] + 16) & (y >= 16 * tile[1]) & (y <= 16 * tile[1] + 16)


def end_rail(cap: Cap, line: Centreline, median: float) -> Points:
	"""The rail along @p line's cap line at @p cap, from the outer rail's foot to the median rail's."""
	cap_x, cap_y, heading_x, heading_y = cap
	normal = np.array([-heading_y, heading_x])
	side = np.sign(normal @ line.normals[len(line.normals) // 2]) * median
	offsets = np.linspace(-ms.SHOULDER_RAIL, ms.PIECE_MEDIAN_RAIL, 40) * side
	return np.array([cap_x, cap_y]) + offsets[:, None] * normal


def cropped(painted: np.ndarray, zoom: int) -> tuple[Image.Image, int, int]:
	piece = Image.fromarray(painted, "P")
	box = piece.getbbox()
	# A sliver one zoom catches and another misses stays a clear pixel there.
	if box is None:
		return Image.new("P", (1, 1), 0), -(PIECE_LEFT - 1) * zoom, 0
	return piece.crop(box), -(PIECE_LEFT - 1) * zoom + box[0], -PIECE_TOP * zoom + box[1]


# A cut on a neighbour takes a sprite per slope of SLOPES, in SlopeToSpriteOffset order. A motorway piece tile is flat,
# so a cut on it takes a flat one alone.
OWN = len(DIRECTIONS) - 1
# Processes that paint rows at once, as many as the other generators can run beside this one.
WORKERS = 8


# A cut's layers: its ground, then its rails, which the game draws after all ground.
LAYERS = ("ground", "rails")
# A layer of a cut, per slope it takes and per CUT_ZOOMS its PIECE_CANVAS pixels packed by zlib, so a strip's cells stay
# small and one slope and zoom unpacks alone.
Layer = tuple[tuple[bytes, ...], ...]
Cells = list[tuple[Layer | None, Layer | None]]


def variant_shapes(strip: int, variant: int) -> tuple[int | None, ...]:
	"""The partner shape each slot of strip @p strip's cut in VARIANTS @p variant paints, None for a lone carriageway."""
	return (None,) if variant < 2 else tuple(group[0] for group in pair_slots(strip, variant))


# A strip's cuts by (VARIANTS index, JOINT_BANDS index), per slot (variant_shapes).
StripCells = dict[tuple[int, int], list[Cells]]


def forget_strips() -> None:
	"""Drops the caches that grow with every strip, shape, band and zoom a process paints, at a caller's strip or group
	boundary, so a worker's memory stays that of one strip."""
	for cached in (joint_edges, partner_half, pair_half, makes_pair, edge_offsets, rail_keeps, median_cover,
			left_interval, median_facing, look_sources):
		cached.cache_clear()
	global covers_held
	COVERS.clear()
	covers_held = 0


def packed_layer(painted: list[dict[int, np.ndarray]]) -> Layer:
	"""A cut's layer per slope and zoom, packed as Layer."""
	return tuple(tuple(zlib.compress(by_zoom[zoom].astype(np.uint8).tobytes(), 1) for zoom in CUT_ZOOMS) for by_zoom in painted)


def unpacked(layer: Layer, slope: int, zoom: int) -> np.ndarray:
	"""The pixels of @p layer on its @p slope, an index of the slopes it takes, at @p zoom. A zoom past CUT_ZOOMS is the
	last one's pixels in blocks, as the straight's 4x is its 2x doubled (X12)."""
	painted = min(zoom, CUT_ZOOMS[-1])
	pixels = np.frombuffer(zlib.decompress(layer[slope][CUT_ZOOMS.index(painted)]), np.uint8)
	pixels = pixels.reshape(PIECE_CANVAS[1] * painted, PIECE_CANVAS[0] * painted)
	return pixels if painted == zoom else scaled(pixels, zoom // painted)


# Painted strip cells, shared by motorway_grf.py and the cut check of one checkout, git-ignored.
CELLS_CACHE = Path(__file__).resolve().parent / "cells_cache"


def code_files() -> list[Path]:
	"""This module and every module of the project's tools it imports, found as this process imports them, so a module
	another folder lends, as gemini_cut's greens, counts too. The cut check and motorway_grf.py import it, not it them."""
	tools = Path(__file__).resolve().parents[1]
	code: set[Path] = set()
	waiting = [Path(__file__).resolve()]
	while waiting:
		path = waiting.pop()
		if path in code:
			continue
		code.add(path)
		names = [name for node in ast.walk(ast.parse(path.read_text())) for name in imported(node)]
		found = [module_file(name) for name in names]
		waiting += [path_found for path_found in found if path_found is not None and tools in path_found.parents]
	return sorted(code)


def module_file(name: str) -> Path | None:
	"""The source file module @p name loads from in this process, None for one it cannot find or one not in Python."""
	try:
		spec = importlib.util.find_spec(name)
	except (ImportError, ValueError):
		return None
	if spec is None or spec.origin is None or not spec.origin.endswith(".py"):
		return None
	return Path(spec.origin).resolve()


def cells_inputs() -> str:
	"""A hash of everything a strip's cells read: code_files, the cut art and the palette sources, so either of the cut
	check and motorway_grf.py reads the cells the other painted."""
	digest = hashlib.sha256(data_inputs().encode())
	for path in code_files():
		digest.update(path.name.encode())
		digest.update(path.read_bytes())
	return digest.hexdigest()[:16]


def data_inputs() -> str:
	"""A hash of what the painter reads besides code: the cut art, the palette sources and the library versions."""
	art = ART / f"cut_{CUT}"
	digest = hashlib.sha256(f"numpy {np.__version__} pillow {PIL.__version__} scipy {scipy.__version__}".encode())
	for path in [*(sorted(art.iterdir()) if art.is_dir() else []), PALETTE_SOURCE, OGFX]:
		digest.update(path.name.encode())
		digest.update(path.read_bytes() if path.is_file() else b"missing")
	return digest.hexdigest()


def imported(node: ast.AST) -> list[str]:
	"""The modules @p node, an import statement or any other node, imports."""
	if isinstance(node, ast.ImportFrom):
		return [node.module] if node.module else []
	if isinstance(node, ast.Import):
		return [alias.name for alias in node.names]
	return []


# Taken at import, so code edited while a check or grf runs never names the cells its workers paint.
CELLS_INPUTS = cells_inputs()


def strip_cells(strip: int) -> StripCells:
	"""painted_cells of strip @p strip, kept in CELLS_CACHE."""
	return kept(str(strip), lambda: painted_cells(strip))


def kept[T](stem: str, made: Callable[[], T]) -> T:
	"""What @p made returns, read from CELLS_CACHE when made by the same inputs (CELLS_INPUTS), else made and written
	there in place of the older file of @p stem. Every process and run in this folder then reads the result one process
	made."""
	path = CELLS_CACHE / f"{stem}_{CELLS_INPUTS}.pkl"
	try:
		return pickle.loads(path.read_bytes())
	except (OSError, EOFError, pickle.UnpicklingError):
		pass
	found = made()
	# Renamed into place, so a process reading the file beside this one never sees half of it.
	written = path.with_suffix(f".{multiprocessing.current_process().pid}")
	try:
		CELLS_CACHE.mkdir(exist_ok=True)
		written.write_bytes(pickle.dumps(found, pickle.HIGHEST_PROTOCOL))
		written.replace(path)
	except OSError:
		written.unlink(missing_ok=True)
		return found
	for stale in CELLS_CACHE.glob(f"{stem}_*"):
		if not stale.name.startswith(f"{stem}_{CELLS_INPUTS}."):
			stale.unlink(missing_ok=True)
	return found


def painted_cells(strip: int) -> StripCells:
	"""Per variant and band strip @p strip paints (piece_jobs), per slot, per DIRECTIONS, the ground and rail pixels at
	each of CUT_ZOOMS on every slope it takes (the joint's straight lies flat), None for a layer that draws nothing. A tile whose
	cut reads the same offsets in two slots (cut_signature) is painted once, and one CutPainter serves every cut on a
	tile, so the field and dashes are worked out once per slope and zoom, whatever the variant and band."""
	track, ends = strip_ends()[strip]
	joint = joint_of(strip_lines()[strip][1], ends, 0)
	found: StripCells = {(variant, bands): [[] for _ in variant_shapes(strip, variant)]
		for variant in range(len(VARIANTS)) for bands in strip_bands(ends)}
	painter = CutPainter(strip)
	for direction, tile in enumerate(DIRECTIONS):
		slopes = (0,) if direction == OWN or (joint is not None and tile == joint.tile) else SLOPES
		done: dict[tuple[int, int, bytes], tuple[Layer | None, Layer | None]] = {}
		for (variant, bands), slots in found.items():
			median = 1.0 if variant % 2 == 0 else -1.0
			for slot, shape in enumerate(variant_shapes(strip, variant)):
				signature = cut_signature(strip, median, shape, tile)
				if (variant, bands, signature) not in done:
					# A slope samples the tile's ground at other points than flat land does, so a sliver the flat cut misses can show.
					painted = {slope: {zoom: painter.paint(median, shape, zoom, tile, slope, bands) for zoom in CUT_ZOOMS}
						for slope in slopes}
					drawn = [any(painted[slope][zoom][layer].any() for slope in slopes for zoom in CUT_ZOOMS) for layer in range(len(LAYERS))]
					layers = [packed_layer([{zoom: painted[slope][zoom][layer] for zoom in CUT_ZOOMS} for slope in slopes]) if drawn[layer] else None
						for layer in range(len(LAYERS))]
					done[(variant, bands, signature)] = (layers[0], layers[1])
				slots[slot].append(done[(variant, bands, signature)])
		painter.forget()
	forget_strips()
	return found


@cache
def piece_slots() -> int:
	"""Slots per variant in the cut tables: the most partner shape groups any pair piece paints."""
	return max(len(variant_shapes(strip, variant)) for strip in motorway_strips() for variant in range(len(VARIANTS)))


def piece_jobs(chosen: set[int] | None = None) -> list[tuple[int, str, int, int]]:
	"""Every motorway strip's (strip, track, variant, bands) that strip_cells paints, only @p chosen strips if given."""
	return [(strip, strip_ends()[strip][0], variant, bands) for strip in motorway_strips() if not chosen or strip in chosen
		for variant in range(len(VARIANTS)) for bands in strip_bands(strip_ends()[strip][1])]


def painted_strips(strips: Iterable[int]) -> list[tuple[int, StripCells]]:
	"""strip_cells of each of @p strips, on WORKERS processes, the strips with the most cuts first so none runs on
	alone at the end."""
	chosen = sorted(strips, key=lambda strip: -len(strip_bands(strip_ends()[strip][1])))
	with ProcessPoolExecutor(WORKERS, mp_context=multiprocessing.get_context("fork")) as pool:
		return list(zip(chosen, pool.map(strip_cells, chosen)))


def casts() -> tuple[list[dict[int, tuple[Image.Image, int, int]]], list[int], list[list[list[int]]]]:
	"""Every motorway strip's cuts, deduplicated by pixels on all slopes at once: the sprites in SPR_MOTORWAY_PIECE_CASTS
	order, each strip's row in the table or 0xFF where a motorway lays no such strip, and per LAYERS, row, VARIANTS,
	piece_slots and JOINT_BANDS the first sprite of each of DIRECTIONS, 1-based, 0 for none, a neighbour's but the
	joint's followed by the rest of its SLOPES. Bands a strip does not paint (strip_bands) take its band 0, and slots a
	variant has none of its slot 0."""
	by_job = {(strip, strip_ends()[strip][0], *key): slots for strip, cells in painted_strips(motorway_strips())
		for key, slots in cells.items()}
	sprites: list[dict[int, tuple[Image.Image, int, int]]] = []
	seen: dict[Layer, int] = {}
	rows: list[int] = []
	tables: list[list[list[int]]] = [[] for _ in LAYERS]
	for strip, (track, ends) in enumerate(strip_ends()):
		if strip not in motorway_strips():
			rows.append(0xFF)
			continue
		rows.append(motorway_strips().index(strip))
		for variant, slot, bands in np.ndindex(len(VARIANTS), piece_slots(), JOINT_BANDS):
			band = bands if bands in strip_bands(ends) else 0
			slots = by_job[(strip, track, variant, band)]
			if not slots and ends == LONE_ENDS:
				# A lone piece no partner lies beside paints no pair slot, so its pair variants take its lone cut.
				slots = by_job[(strip, track, variant % 2, band)]
			cells = slots[slot if slot < len(slots) else 0]
			for layer, table in enumerate(tables):
				firsts = []
				for key in (cell[layer] for cell in cells):
					if key is None:
						firsts.append(0)
						continue
					if key not in seen:
						seen[key] = len(sprites) + 1
						sprites += [{zoom: cropped(unpacked(key, slope, zoom), zoom) for zoom in ZOOMS} for slope in range(len(key))]
					firsts.append(seen[key])
				table.append(firsts)
	assert len(rows) == ROAD_STRIPS + len(TRACKS), len(rows)
	# The engine adds a lone piece's track to MOTORWAY_PIECE_LONE_ROW.
	assert rows[ROAD_STRIPS:] == list(range(rows[ROAD_STRIPS], rows[ROAD_STRIPS] + len(TRACKS))), rows[ROAD_STRIPS:]
	return sprites, rows, tables


def lopsided_slots() -> list[tuple[int, int, int]]:
	"""Pairings the game can lay where one carriageway's table gives it a pair slot for its partner and the partner's
	none for it, as (row, variant, partner row). Both sides read their partner's shape only where neither is a bend that
	pairs with its own bend partner, so each bend there has no bend partner. The earlier piece of a pair leaves the
	midline rail to the later, so both must draw as a pair or both lone."""
	strips = motorway_strips()
	lopsided = []
	for row, strip in enumerate(strips):
		own_slots = shape_slots(strip)
		own_alone = int("straight" in strip_ends()[strip][1])
		for variant, median in ((0, 1.0), (1, -1.0)):
			for partner_row, partner in enumerate(strips):
				place = partner_place(strip, median, partner)
				if place is None:
					continue
				partner_slots = shape_slots(partner)[0 if partner_median(strip, partner, place) > 0 else 1]
				partner_alone = int("straight" in strip_ends()[partner][1])
				own_pairs = own_slots[variant][2 * partner_row + partner_alone] != 0xFF
				partner_pairs = partner_slots[2 * row + own_alone] != 0xFF
				if own_pairs != partner_pairs:
					lopsided.append((row, variant, partner_row))
	return lopsided


def shape_slots(strip: int) -> list[list[int]]:
	"""Per pair variant (2 and 3) of strip @p strip, the slot each partner shape takes, 0xFF where none lies beside."""
	found = []
	for variant in (2, 3):
		slots = [0xFF] * (bend_shape(True) + 1)
		for slot, group in enumerate(pair_slots(strip, variant)):
			for shape in group:
				slots[shape] = slot
		found.append(slots)
	return found


def joint_direction(strip: int) -> int:
	"""The index in DIRECTIONS of the straight strip @p strip's joint lies on, or 0xFF where it bends out of none."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	joint = joint_of(line, ends, 0)
	return 0xFF if joint is None else DIRECTIONS.index(joint.tile)


def partner_directions(strip: int) -> tuple[int, int]:
	"""The index in DIRECTIONS of the tile where strip @p strip's pair partner lies, with its median above 0 and below 0,
	or 0xFF for none. The partner is the bend or stub of the same track out of the same straight a tile over (bend_kin),
	which GetMotorwayBendPartner looks for there."""
	found = []
	bend = bend_kin(strip) is not None
	for median in (1.0, -1.0):
		partner = partner_of(strip, median) if bend else None
		if partner is not None and partner[0] != strip:
			raise ValueError(f"strip {strip} pairs with strip {partner[0]}, which the game's table cannot name")
		found.append(0xFF if partner is None else DIRECTIONS.index(partner[1]))
	return found[0], found[1]


def reach_bits(strip: int) -> int:
	"""The tiles round strip @p strip's piece, as bits by DIRECTIONS, that the cross-section reaches: those its owned
	arc of line comes within the outer rail's offset of, whatever the art draws there, so game rules never read pixels."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	span = own_span(line, ends)
	arc = centreline_arc(line)
	owned = (arc >= span[0]) & (arc <= span[1])
	for cap in caps_of(line):
		owned &= cap_along(cap, line.points[:, 0], line.points[:, 1]) >= 0
	points = line.points[owned]
	bits = 0
	for bit, (dx, dy) in enumerate(DIRECTIONS):
		nearest = np.clip(points, [16 * dx, 16 * dy], [16 * dx + 16, 16 * dy + 16])
		if (np.linalg.norm(points - nearest, axis=1) <= REACH).any():
			bits |= 1 << bit
	return bits


def header(rows: list[int], tables: list[list[list[int]]], count: int) -> str:
	"""table/motorway_piece_casts.h, which MotorwayPieceCuts indexes for a diagonal motorway's pieces."""
	table = tables[0]
	cells, rails = (",\n\t".join("{" + ", ".join(str(cell) for cell in cells) + "}" for cells in one) for one in tables)
	strips = [strip for strip, row in sorted(enumerate(rows), key=lambda item: item[1]) if row != 0xFF]
	reach = [reach_bits(strip) for strip in strips]
	joints = [joint_direction(strip) for strip in strips]
	shapes = ",\n\t".join("{" + ", ".join("{" + ", ".join(str(slot) for slot in side) + "}" for side in shape_slots(strip)) + "}"
		for strip in strips)
	partners = ", ".join("{" + ", ".join(str(index) for index in partner_directions(strip)) + "}" for strip in strips)
	kin = [0xFF if bend_kin(strip) is None else motorway_strips().index(bend_kin(strip)) for strip in strips]
	given = [bend_shape(is_stub(strip)) if bend_kin(strip) is not None else 0xFF for strip in strips]
	return f"""/* Written by tools/roadset/motorway_grf.py from motorway_pieces.py. Rerun it, never edit this file. */

#ifndef TABLE_MOTORWAY_PIECE_CASTS_H
#define TABLE_MOTORWAY_PIECE_CASTS_H

/** Sprites at SPR_MOTORWAY_PIECE_CASTS. */
static constexpr uint MOTORWAY_PIECE_CAST_SPRITES = {count};
/** Slots per variant: the partner shapes a pair piece's median tells apart, the first for a lone carriageway. */
static constexpr uint MOTORWAY_PIECE_SLOTS = {piece_slots()};
/** Partner shapes: 2 * the partner piece's row, plus 1 where that piece bends with no bend partner, then a bend partner
 * that is a bend, then one that is a stub. */
static constexpr uint MOTORWAY_PIECE_SHAPES = {bend_shape(True) + 1};
/** Variants of a motorway strip: apart with its median at across above 0, below 0, then the same in a pair, each in
 * MOTORWAY_PIECE_SLOTS slots by its partner, each out of a straight by MotorwayJointBands. */
static constexpr uint MOTORWAY_PIECE_VARIANTS = {len(VARIANTS) * piece_slots() * JOINT_BANDS};
/** A motorway strip's row by its road strip (RoadPieceStrip), or 0xFF where a motorway lays none. */
static constexpr uint8_t _motorway_piece_rows[{ROAD_STRIPS}] = {{{", ".join(str(row) for row in rows[:ROAD_STRIPS])}}};
/** The row of a lone piece on TRACK_UPPER, the first of four by track: a piece with both ends open, which no road strip draws. */
static constexpr uint8_t MOTORWAY_PIECE_LONE_ROW = {rows[ROAD_STRIPS]};
/** Per row, the ROAD_CAST_DIRECTIONS index of the straight whose art its cut there paints up to the bend, 0xFF for none. */
static constexpr uint8_t _motorway_piece_joint[{len(joints)}] = {{{", ".join(str(index) for index in joints)}}};
/** Per row and pair variant (2 and 3), the slot of each partner shape (MotorwayPartnerShape), 0xFF where no partner of
 * that shape can lie beside, so the piece draws as a lone carriageway. */
static constexpr uint8_t _motorway_piece_slot[{len(strips)}][2][MOTORWAY_PIECE_SHAPES] = {{
	{shapes}
}};
/** Per row, the ROAD_CAST_DIRECTIONS index of the tile where a piece of the same row is its pair partner, with the median
 * above 0 and below 0, 0xFF for none. */
static constexpr uint8_t _motorway_piece_partner[{len(strips)}][2] = {{{partners}}};
/** Per row, the other row a bend partner may hold: a bend's stub out of the same straight on the same track, or a
 * stub's bend, 0xFF for none. */
static constexpr uint8_t _motorway_piece_kin[{len(kin)}] = {{{", ".join(str(row) for row in kin)}}};
/** Per row, the partner shape a piece of this row gives its bend partner: a bend's, or a stub's, 0xFF for none. */
static constexpr uint8_t _motorway_piece_bend_shape[{len(given)}] = {{{", ".join(str(shape) for shape in given)}}};
/** Per row, the tiles off the piece's own by ROAD_CAST_DIRECTIONS bits that its cross-section reaches, for TakesRoadCast. */
static constexpr uint16_t _motorway_piece_reach[{len(reach)}] = {{{", ".join(str(bits) for bits in reach)}}};
/** Per row and variant, the 1-based sprite of the cut's ground on each tile off the piece's own by ROAD_CAST_DIRECTIONS, 0 for none: on a
 * neighbour the first of its sprites by SlopeToSpriteOffset, on the piece's own flat tile and its joint's flat straight
 * one. */
static constexpr uint16_t _motorway_piece_casts[{len(table)}][{len(DIRECTIONS)}] = {{
	{cells}
}};
/** Per row and variant, the 1-based sprite of the rails standing on each tile, as _motorway_piece_casts, which
 * DrawMotorwayPieceCut draws after all ground. */
static constexpr uint16_t _motorway_piece_rails[{len(table)}][{len(DIRECTIONS)}] = {{
	{rails}
}};

#endif /* TABLE_MOTORWAY_PIECE_CASTS_H */
"""
