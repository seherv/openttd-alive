"""Bend scenes of the cast pass (docs/design/diagonal-drawing-rewrite.md, The cast pass): a piece whose end spreads its
bend into the stock straight across its edge (DESIGN.md Diagonal roads, Bend across the joint) owns the scene, and its
cut on the straight's tile is a cast in the bend layer, under the other runs' strips.

The piece's own sprite already draws the bend on its tile. On the straight's tile the scene is the bent band over the
ground inside the half at the joint edge, and the straight painted alone outside it. The cut is where that differs from
the straight painted alone, by the same painter over the same ground, so the stock straight shows everywhere else.
"""
from dataclasses import replace
from functools import cache

import numpy as np

from bend_sprites import plain_ground, sample_tile
from diagonal_junctions import Cobbles, stock_dashes
from half_piece_curve import EDGE_NEIGHBOUR, EDGE_PIECES, PIECE_EDGES
from half_piece_sprites import (CLEAR, DASH, LABEL_KERB_DARK, LABEL_KERB_LIT, LABEL_ROAD, LABEL_SPECK, Centreline, Points,
	Zoomed, bend_centreline, cropped_zoom, edge_line, half_depth, road_source, straight_line)
from junction_sprites import PAINT_ZOOM, ZOOMS, scaled
from road_scene import PROFILES, Road, paint_points
from strip_spills import EDGE_OFFSETS, RISE, clear_sprite, ground_outline, surface_points

# Per straight tile edge from NE, the piece across it whose end bends in: the upper or lower piece, then the left or
# right one (RoadBendScene).
BEND_CASES = tuple((edge, track) for edge in range(4) for track in EDGE_PIECES[edge ^ 2])
# The straight tile's ground a bend scene's rows take, in DrawRoadCasts' order: grass, a paved roadside, then snow or
# desert. A barren roadside draws the grass rows recoloured.
BEND_VARIANTS = ("grass", "paved", "snow")


def bend_offset(case: int) -> tuple[int, int]:
	"""Where bend @p case's straight tile lies from its piece's."""
	edge, _ = BEND_CASES[case]
	return EDGE_OFFSETS[edge ^ 2]


def bend_piece(case: int) -> tuple[str, Centreline, np.ndarray, str]:
	"""Bend @p case's piece: its track, its centreline in its own tile's points, how far the straight's tile lies from
	the piece's in tile points, and the straight's axis."""
	edge, track = BEND_CASES[case]
	piece_edge = edge ^ 2
	ends = ("straight", "diagonal") if PIECE_EDGES[track].index(piece_edge) == 0 else ("diagonal", "straight")
	return track, bend_centreline(track, ends), np.array(EDGE_NEIGHBOUR[piece_edge]), "x" if edge in (0, 2) else "y"


@cache
def bend_roads(case: int, variant: str) -> tuple[Road, Road]:
	"""Bend @p case's bent band and its straight on @p variant, both in the straight tile's points."""
	_track, line, shift, axis = bend_piece(case)
	bent = replace(line, points=line.points - shift)
	return Road(bent, PROFILES[variant]), Road(straight_line(axis), PROFILES[variant])


def layered(road: Road, variant: str, axis: str, x: Points, y: Points, zoom: int, labels: bool,
		dashes: np.ndarray | None) -> np.ndarray:
	"""@p road's verge and band over the straight tile's ground at its points (@p x, @p y)."""
	ground = "snow" if variant == "snow" else "grass"
	value = sample_tile(plain_ground(ground, labels), x, y)
	for layer in ("strip", "road"):
		painted, covers = paint_points(road, variant, x, y, zoom, layer, labels, axis=axis, dashes=dashes if layer == "road" else None)
		value = np.where(covers, painted, value)
	return value


def bend_changed(case: int, variant: str, x: Points, y: Points, zoom: int, labels: bool = False) -> tuple[np.ndarray, np.ndarray]:
	"""Bend @p case's scene on @p variant at the straight tile's points (@p x, @p y) where the stock straight under it
	does not stand in for it: its colours, or with @p labels its classes, and which points the cut covers. The stock
	stands in where the scene's colour is the straight's painted alone and the stock draws that point as the same
	class, which a finer zoom's painted kerb edge can miss."""
	edge, _ = BEND_CASES[case]
	axis = "x" if edge in (0, 2) else "y"
	bent, straight = bend_roads(case, variant)
	scene = layered(bent, variant, axis, x, y, zoom, False, None)
	field = straight.field(x, y)
	dashes = stock_dashes(variant, axis, x, y) & (field.d <= 0)
	plain = layered(straight, variant, axis, x, y, zoom, False, dashes)
	plain_classes = layered(straight, variant, axis, x, y, zoom, True, dashes)
	stock_classes = sample_tile(road_source(variant, axis, True), x, y)
	coordinate = x if axis == "x" else y
	stands_in = (scene == plain) & (plain_classes == stock_classes)
	on = (np.abs(coordinate - edge_line(edge)) <= half_depth(edge)) & ~stands_in
	if labels:
		scene = layered(bent, variant, axis, x, y, zoom, True, None)
	return np.where(on, scene, CLEAR).astype(np.uint8), on


def bend_part(case: int, variant: str, x: Points, y: Points, zoom: int, part: str, labels: bool = False) -> tuple[np.ndarray, np.ndarray]:
	"""bend_changed's @p part at the straight tile's points: all of it, its kerb class alone (the kerb cast layer), or
	the rest (bend)."""
	value, on = bend_changed(case, variant, x, y, zoom, labels)
	if part == "all":
		return value, on
	classes = value if labels else bend_changed(case, variant, x, y, zoom, True)[0]
	kerb = np.isin(classes, (LABEL_KERB_LIT, LABEL_KERB_DARK))
	on = on & (kerb if part == "kerb" else ~kerb)
	return np.where(on, value, CLEAR).astype(np.uint8), on


@cache
def bend_surface(case: int, variant: str, labels: bool = False, part: str = "all", cobbles: Cobbles | None = None) -> Zoomed | None:
	"""Bend @p case's cut on its straight tile, always flat, on @p variant, as a flat ground sprite of that tile: its
	@p part (bend_part), None where that draws nothing at any zoom. With @p cobbles, its cobbled twin at normal zoom
	alone, None where the cut has no asphalt."""
	result: Zoomed = {}
	for zoom in ZOOMS if cobbles is None else (1,):
		paint_zoom = PAINT_ZOOM[zoom]
		x, y, mapped = surface_points(0, paint_zoom)
		keep = (mapped & ground_outline(0, paint_zoom)).ravel()
		value, on = bend_part(case, variant, x.ravel()[keep], y.ravel()[keep], zoom, part, labels)
		if not on.any():
			result[zoom] = clear_sprite()
			continue
		painted = np.full(x.size, CLEAR, np.uint8)
		painted[np.nonzero(keep)[0][on]] = value[on]
		if cobbles is not None:
			classes, _ = bend_part(case, variant, x.ravel()[keep], y.ravel()[keep], zoom, part, True)
			asphalt = np.zeros(x.size, bool)
			asphalt[np.nonzero(keep)[0][on]] = np.isin(classes[on], (LABEL_ROAD, DASH, LABEL_SPECK))
			if not asphalt.any():
				return None
			painted = cobbles(painted.reshape(x.shape), asphalt.reshape(x.shape), x, y).ravel()
		image, xoffs, yoffs = cropped_zoom(scaled(painted.reshape(x.shape), zoom // paint_zoom), zoom, f"bend {case} {variant}")
		result[zoom] = (image, xoffs, yoffs - RISE * zoom)
	if all(item == clear_sprite() for item in result.values()):
		return None
	return result
