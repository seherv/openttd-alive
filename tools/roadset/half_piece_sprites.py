"""Diagonal road pieces' road overlays, the paved roadside's ground under them, and the Road N-S and E-W tools.

A piece's overlay resamples OpenGFX's straight X road of its roadside (STRAIGHTS) along the piece's centreline
(half_piece_curve.py), so the asphalt, kerbs, dashes and grain are OpenGFX's own pixels bent onto the curve. It carries
road pixels only. The tile's ground shows around it and between the two pieces of a pair, grass for a grass verge and
paved_grounds() for a paved one. light_sprites.py ships the sprites in road_lights.grf after the yards (SPR_IMG_ROAD_NS
and on in table/sprites.h), the tools' icons from diagonal_icons.py's cut.
"""
import hashlib
from collections import OrderedDict
from dataclasses import dataclass, fields, replace
from functools import cache

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

from diagonal_icons import icons
from half_piece_curve import (BEND_REACH, EDGE_INWARD, EDGE_MIDPOINTS, PIECE_EDGES, SPREADS, Bend, bezier, bend_path,
	controls, spread_legs, v_partner)
from junction_sprites import PALETTE_SOURCE, ROAD_GREYS, ZOOMS, Sprite, ogfx_sprites, scaled, tile_points

Zoomed = dict[int, tuple[Image.Image, int, int]]
Points = np.ndarray

CLEAR = 0
DASH = 15
ARROW_ROWS, ARROW_COLUMNS = 17, 12
ROAD_CURSOR = 1312
TRACKS = ("upper", "lower", "left", "right")
# SPR_ROAD_HALF_PIECE_ENDS order within a track: first end diagonal and the second's bend spread into a straight road,
# the other way, both square.
END_COMBOS = (("diagonal", "straight"), ("straight", "diagonal"), ("square", "square"))
ROADSIDES = ("grass", "paved")
# OpenGFX's straight roads of each roadside, X running NE to SW and Y NW to SE. An X road's asphalt runs from tile y 3.5
# to 12.5, dashes centred on x 2.5 + 4k. The paved one's asphalt is the grass one's, edged by a kerb a unit wide, light
# on its NW side and dark on its SE side. Snow or desert draws the snow one.
STRAIGHTS = {
	"grass": {"x": 1333, "y": 1332},
	"paved": {"x": 1314, "y": 1313},
	"snow": {"x": 1352, "y": 1351},
}
BAND_HALF_WIDTH = 4.5
KERB_HALF_WIDTH = 5.5
# A paved roadside's pavement runs this far from a road's centreline, kerb to tile edge as on a stock straight, and is
# grass beyond (user, 2026-11-19).
STRIP_HALF_WIDTH = 8.0
KERB_GREYS = [*ROAD_GREYS, 20, 21]
# A kerb pixel takes the colour of OpenGFX's kerb half nearest the asphalt, where it reads solid. The outer half mixes in
# pavement greys, which a kerb one pixel wide shows as dots.
KERB_INNER = 5.0
KERB_TARGET = 4.75
# OpenGFX's grass ground, one sprite per SlopeToSpriteOffset, the land a paved piece tile's ground is recoloured from.
GRASS_GROUND = 3981
SLOPE_SPRITES = 19
DASH_FIRST = 2.5
DASH_PERIOD = 4
DASH_LENGTH = 1.5
DASH_HALF_WIDTH = 0.35
# An open end's kerb across the road, as wide as a side kerb, its pavement apron as deep as a side strip, and the
# asphalt a dash keeps clear before that kerb.
END_KERB = KERB_HALF_WIDTH - BAND_HALF_WIDTH
END_APRON = STRIP_HALF_WIDTH - KERB_HALF_WIDTH
END_DASH_GAP = 1.5
# Where the first dash centre sits in from an edge the band crosses square: OpenGFX's own phase, met by the stock
# straight beyond.
SQUARE_DASH_IN = {0: 2.5, 1: 1.5, 2: 1.5, 3: 2.5}
# Along diagonal pieces a dash centre sits every 8 pixels across the screen at 1x, on a pixel centre, as a stock
# straight's dashes step 8 pixels across. Every dash then draws alike at every zoom, and runs keep one phase.
DASH_SCREEN_PERIOD = 8
DASH_SCREEN_PHASE = 4
# How far the centreline runs on past each edge along its end heading, so pixels past the ends project onto it.
REACH = 12.0
# What a labelled source holds in place of colours, for bend_seams.py: road (asphalt) and DASH, the kerb on its lit and
# its dark side, pavement, a speck at the asphalt's edge, and other ground.
LABEL_ROAD, LABEL_KERB_LIT, LABEL_KERB_DARK, LABEL_PAVEMENT, LABEL_SPECK, LABEL_GROUND = 3, 20, 21, 9, 16, 82
# Set by light_sprites.py --labels before any painting, so every sprite of the set paints classes for the join check.
LABELS_EVERYWHERE = False


@dataclass(frozen=True)
class Centreline:
	"""Dense centreline points with their right-hand normals and the straight road's x each maps to, which places the
	dashes and the grain."""

	points: Points
	normals: Points
	road_x: Points
	# Per point, the straight road x from the nearest dash centre at the line's nominal rate (nominal_dashes), or None to
	# read it off road_x.
	dash: Points | None = None
	# A run-on piece's square edge and its run-on edge, its band narrowed at the square one to the stock arm's
	# (taper_across).
	taper: tuple[int, int] | None = None
	# The square end meets a stock road whose taper scene draws across the edge, so its corner side runs the plain
	# diagonal (road_tapers.py).
	joined: bool = False
	# A piece ending at a junction's joint: the joint's midpoint and the heading in from it. The band stops square across
	# the heading there, so the road it meets carries on alone (diagonal_junctions.py).
	cap: tuple[float, float, float, float] | None = None
	# The cap is a run's open end, KERB_HALF_WIDTH back from its edge: a kerb across it and a pavement apron past it.
	open_end: bool = False
	# An open run's other end capped as cap is: at a junction's joint (a one-tile run on from a junction's road), or
	# across a lone motorway piece's second end.
	joint: tuple[float, float, float, float] | None = None

	def dash_offset(self) -> Points:
		if self.dash is not None:
			return self.dash
		return np.mod(self.road_x - DASH_FIRST + DASH_PERIOD / 2, DASH_PERIOD) - DASH_PERIOD / 2


def centreline_dense(track: str, square: bool) -> tuple[Points, Points, Points, float]:
	"""Dense centreline points from the first edge to the second, both ends square or both diagonal as @p square says, run on past both along the end headings, with their
	arc position (0 at the first edge), right-hand normals and the arc length between the edges."""
	position, tangent = bezier(controls(track, (square, square)), np.linspace(0, 1, 1024))
	steps = np.linspace(REACH, 0, 256, endpoint=False)[:, None]
	before = position[0] - steps * tangent[0]
	after = position[-1] + steps[::-1] * tangent[-1]
	points = np.concatenate([before, position, after])
	tangents = np.concatenate([np.repeat(tangent[:1], len(steps), 0), tangent, np.repeat(tangent[-1:], len(steps), 0)])
	arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])
	arc -= arc[len(steps)]
	length = float(arc[len(steps) + len(position) - 1])
	return points, arc, np.stack([tangents[:, 1], -tangents[:, 0]], 1), length


def screen_pixels_per_unit(track: str) -> float:
	"""How many 1x pixels a unit along @p track's diagonal covers: upper and lower run across the screen, left and right
	down it."""
	return 2 * np.sqrt(2) if track in ("upper", "lower") else np.sqrt(2)


def screen_run(track: str, point: tuple[float, float]) -> float:
	"""Tile point @p point's 1x screen column for an upper or lower piece, or its row for a left or right one, each
	integer on a pixel centre."""
	x, y = point
	return 31.5 + 2 * (y - x) if track in ("upper", "lower") else x + y


def diagonal_dash_in(track: str, edge: int) -> float:
	"""How far in from its diagonal end at @p edge @p track's first dash centre sits, on the DASH_SCREEN_PHASE grid and
	at least a dash's half length in."""
	first, second = PIECE_EDGES[track]
	start = screen_run(track, EDGE_MIDPOINTS[edge])
	inward = np.sign(screen_run(track, EDGE_MIDPOINTS[second if edge == first else first]) - start)
	position = start + inward * 2
	while np.mod(position - DASH_SCREEN_PHASE, DASH_SCREEN_PERIOD) > 1e-6:
		position = np.ceil(position) if inward > 0 else np.floor(position)
		if np.mod(position - DASH_SCREEN_PHASE, DASH_SCREEN_PERIOD) > 1e-6:
			position += inward
	return float(abs(position - start) / screen_pixels_per_unit(track))


def diagonal_rate(track: str) -> float:
	"""Straight road x per unit along @p track's diagonal, so dashes fall DASH_SCREEN_PERIOD pixels apart."""
	return DASH_PERIOD * screen_pixels_per_unit(track) / DASH_SCREEN_PERIOD


def eased_road_x(points: Points, arc: Points, knots: tuple[float, float], values: tuple[float, float],
	rates: tuple[float, float]) -> Points:
	"""The straight road's x along @p points through @p values at @p knots, at @p rates per unit of @p arc past them.
	Between the knots the dashes' normal zoom screen gap eases linearly from the first knot's to the second's, plus a
	sine bump that fits the gain, so each knot keeps its neighbour's gap and the misfit spreads over the middle.

	Args:
		points: the dense centreline.
		arc: each point's arc position.
		knots: where the easing starts and ends.
		values: the road x at each knot.
		rates: the road x per unit of arc at each knot and past it.

	Returns:
		The road x at each point.
	"""
	screen = np.stack([2 * (points[:, 1] - points[:, 0]), points[:, 0] + points[:, 1]], 1)
	screen_arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(screen, axis=0), axis=1))])
	knot_screen = np.interp(knots, arc, screen_arc)
	step = 0.05
	pixels_per_unit = (np.interp(np.add(knots, step), arc, screen_arc) - np.interp(np.subtract(knots, step), arc, screen_arc)) / (2 * step)
	gaps = DASH_PERIOD * pixels_per_unit / np.array(rates)
	t = np.clip((screen_arc - knot_screen[0]) / (knot_screen[1] - knot_screen[0]), 0, 1)
	linear = gaps[0] + (gaps[1] - gaps[0]) * t
	bump = np.sin(np.pi * t)
	steps = np.diff(screen_arc)

	def gained(height: float) -> Points:
		"""The road x gained from the first knot, an integral of DASH_PERIOD over the gap."""
		per_pixel = DASH_PERIOD / (linear + height * bump)
		total = np.concatenate([[0.0], np.cumsum((per_pixel[1:] + per_pixel[:-1]) / 2 * steps)])
		return total - np.interp(knot_screen[0], screen_arc, total)

	want = values[1] - values[0]
	low, high = -0.9 * min(gaps), 4.0 * max(gaps)
	for _ in range(60):
		middle = (low + high) / 2
		reached = np.interp(knot_screen[1], screen_arc, gained(middle))
		low, high = (middle, high) if reached > want else (low, middle)
	shape = gained((low + high) / 2)
	inside = values[0] + want * shape / np.interp(knot_screen[1], screen_arc, shape)
	before = values[0] + (arc - knots[0]) * rates[0]
	after = values[1] + (arc - knots[1]) * rates[1]
	return np.where(arc < knots[0], before, np.where(arc > knots[1], after, inside))


def fitted_rise(points: Points, arc: Points, knots: tuple[float, float], start: float, rates: tuple[float, float],
	rise: float) -> float:
	"""The road x a dash run gains between @p knots: @p rise plus the whole periods that space the dashes along
	@p points most evenly on screen, its road x starting at @p start and easing between @p rates.

	Args:
		points: the dense centreline, run on past both knots.
		arc: each point's arc position.
		knots: where the easing starts and ends.
		start: the road x at the first knot.
		rates: the road x per unit at each knot.
		rise: the gain modulo DASH_PERIOD.

	Returns:
		The gain.
	"""
	natural = (knots[1] - knots[0]) * (rates[0] + rates[1]) / 2
	nearest = rise + DASH_PERIOD * round((natural - rise) / DASH_PERIOD)
	options = [nearest + DASH_PERIOD * step for step in (-1, 0, 1) if nearest + DASH_PERIOD * step > 0]
	return min(options, key=lambda option: dash_unevenness(points, eased_road_x(points, arc, knots, (start, start + option), rates)))


def dash_unevenness(points: Points, road_x: Points) -> float:
	"""The largest change in normal zoom screen gap between neighbouring dashes along @p points, or infinity when the
	road x runs backwards or two dashes crowd closer than a straight's own gap allows."""
	if (np.diff(road_x) < 0).any():
		return np.inf
	phase = np.floor((road_x - DASH_FIRST) / DASH_PERIOD + 0.5)
	dashes = points[np.nonzero(np.diff(phase))[0]]
	screen = np.stack([2 * (dashes[:, 1] - dashes[:, 0]), dashes[:, 0] + dashes[:, 1]], 1)
	gaps = np.linalg.norm(np.diff(screen, axis=0), axis=1)
	if len(gaps) < 2:
		return 0.0
	crowded = (gaps < DASH_SCREEN_PERIOD - 1).any()
	return np.inf if crowded else float(np.abs(np.diff(gaps)).max())


def nominal_dashes(arc: Points, road_x: Points, knots: tuple[float, float], rates: tuple[float, float]) -> Points:
	"""Each point's straight road x from its nearest dash centre at the nominal rate, eased linearly from @p rates[0]
	at @p knots[0] to @p rates[1] at @p knots[1]. Every dash keeps its nominal length, so one where eased_road_x
	crowds the dashes draws as long as its neighbours."""
	phase = (road_x - DASH_FIRST) / DASH_PERIOD
	indices = np.arange(np.ceil(phase.min()), np.floor(phase.max()) + 1)
	centres = np.interp(indices, phase, arc)
	nominal = np.interp(arc, knots, rates)
	nearest = centres[np.abs(arc[:, None] - centres[None, :]).argmin(1)]
	return (arc - nearest) * nominal


@dataclass(frozen=True)
class TaperFrame:
	"""A run-on band ending square, from the square edge's midpoint: the edge's inward direction, the stock arm's and
	the run-on diagonal's right-hand normals, the run-on edge's midpoint and inward direction, and the depth in from
	the square edge where the band's nearer kerb crosses the run-on edge."""

	origin: np.ndarray
	inward: np.ndarray
	arm_normal: np.ndarray
	run_normal: np.ndarray
	run_middle: np.ndarray
	run_inward: np.ndarray
	depth: float


@cache
def taper_frame(taper: tuple[int, int]) -> TaperFrame:
	"""The frame of a piece ending square at @p taper's first edge and running on at its second."""
	square_edge, run_edge = taper
	origin = np.array(EDGE_MIDPOINTS[square_edge])
	run_middle = np.array(EDGE_MIDPOINTS[run_edge])
	heading = (run_middle - origin) / np.linalg.norm(run_middle - origin)
	run_normal = np.array([heading[1], -heading[0]])
	inward = np.array(EDGE_INWARD[square_edge])
	run_inward = np.array(EDGE_INWARD[run_edge])
	depths = []
	for sign in (-1.0, 1.0):
		kerb = origin + sign * BAND_HALF_WIDTH * run_normal
		meets = float((run_middle - kerb) @ run_inward) / float(heading @ run_inward)
		depths.append(float((kerb + meets * heading - origin) @ inward))
	return TaperFrame(origin, inward, np.array([inward[1], -inward[0]]), run_normal, run_middle, run_inward, min(depths))


def taper_across(taper: tuple[int, int], x: Points, y: Points, joined: bool = False) -> Points:
	"""The signed distance across a run-on band ending square at @p taper's first edge, for tile points (@p x, @p y):
	the stock arm's across on the square edge, easing into the run-on diagonal's by a smoothstep of the depth in from
	the edge, all of it where the band's nearer kerb meets the next piece. It is the diagonal's on the whole run-on edge
	too, easing over the same depth in from it, since the paved kerb crosses that edge nearer the corner than the band
	does. With @p joined, on the side of the shared corner the band is never wider than the diagonal's, so that kerb
	runs straight to the square edge, where the stock tile's taper scene (road_tapers.py) takes it on. Only the band
	tapers: the dashes keep the run-on centreline."""
	frame = taper_frame(taper)
	points = np.stack([x, y], 1)
	square = smoothstep(np.clip((points - frame.origin) @ frame.inward / frame.depth, 0.0, 1.0))
	run = smoothstep(np.clip(1 - (points - frame.run_middle) @ frame.run_inward / frame.depth, 0.0, 1.0))
	ease = 1 - (1 - square) * (1 - run)
	offset = points - frame.origin
	eased = (1 - ease) * (offset @ frame.arm_normal) + ease * (offset @ frame.run_normal)
	if not joined:
		return eased
	corner = np.array([edge_line(edge) for edge in sorted(taper, key=lambda edge: edge % 2 == 1)])
	toward = float(np.sign((corner - frame.origin) @ frame.run_normal))
	nearer = np.clip(np.minimum(eased * toward, (offset @ frame.run_normal) * toward), 0.0, None)
	return np.where(eased * toward > 0, toward * nearer, eased)


def smoothstep(t: Points) -> Points:
	return t * t * (3 - 2 * t)


def edge_line(edge: int) -> float:
	return (0.0, 16.0, 16.0, 0.0)[edge]


# The gap between a straight road's dashes nearest its tile's middle, along x or y.
MIDDLE_GAP = DASH_FIRST + 1.5 * DASH_PERIOD


def half_depth(edge: int) -> float:
	"""How far a straight road's bent half at its @p edge reaches in, to the dash gap at the tile's middle. Each dash is
	drawn whole by one side, and a half at each end meets the other's there. The dashes past the bend ease back to the
	straight's spacing over a whole period past the fillet, as the chord between dash centres shortens round it."""
	depth = abs(edge_line(edge) - MIDDLE_GAP)
	assert depth >= BEND_REACH, f"edge {edge}'s half ends inside the bend"
	return depth


def straight_line(axis: str) -> Centreline:
	"""A stock straight road's centreline along @p axis, past its tile at both ends."""
	along = np.linspace(-12, 28, 641)
	middle = np.full_like(along, 8.0)
	points = np.stack([along, middle] if axis == "x" else [middle, along], 1)
	normal = (0.0, 1.0) if axis == "x" else (1.0, 0.0)
	return Centreline(points, np.tile(normal, (len(along), 1)), along)


def sample_road(source: np.ndarray, road_x: Points, road_y: Points) -> np.ndarray:
	"""OpenGFX's straight X road's pixel at tile point (@p road_x, @p road_y)."""
	source_x = np.clip(np.mod(road_x, 16), 0.5, 15.5)
	source_y = np.clip(road_y, 0.5, 15.5)
	row = np.clip(np.rint(source_x + source_y - 1), 0, source.shape[0] - 1).astype(int)
	column = np.clip(np.rint(31.5 + 2 * (source_y - source_x)), 0, source.shape[1] - 1).astype(int)
	return source[row, column]


@cache
def stock() -> dict[int, Sprite]:
	return ogfx_sprites()


@cache
def road_source(roadside: str, axis: str, labels: bool = False) -> np.ndarray:
	"""OpenGFX's straight road on @p roadside along @p axis, or with @p labels each pixel's class (LABEL_ROAD and the
	rest) as the painters read it, so painting from it shows where each class ends up."""
	source = np.array(stock()[STRAIGHTS[roadside][axis]][0])
	if not (labels or LABELS_EVERYWHERE):
		return source
	x, y = tile_points(1)
	across = y - 8 if axis == "x" else x - 8
	lit = across < 0 if axis == "x" else across > 0
	return pixel_classes(source, across, lit, roadside)


def pixel_classes(source: np.ndarray, across: Points, lit: np.ndarray, roadside: str) -> np.ndarray:
	"""Each pixel's class in OpenGFX road sprite @p source on @p roadside, from its distance @p across the road's
	centreline and whether a kerb there is @p lit."""
	greys = KERB_GREYS if roadside == "paved" else ROAD_GREYS
	road = np.isin(source, greys) & (np.abs(across) <= KERB_HALF_WIDTH + 1e-6)
	kerb = road & (np.abs(across) > BAND_HALF_WIDTH + 1e-6) & (roadside == "paved")
	speck = ~np.isin(source, greys) & (np.abs(across) <= BAND_HALF_WIDTH + 1e-6)
	label = np.where(road, LABEL_ROAD, np.where(np.isin(source, greys), LABEL_PAVEMENT, LABEL_GROUND))
	label = np.where(speck, LABEL_SPECK, label)
	label = np.where(road & (source == DASH), DASH, label)
	label = np.where(kerb, np.where(lit, LABEL_KERB_LIT, LABEL_KERB_DARK), label)
	return np.where(source == CLEAR, CLEAR, label).astype(np.uint8)


def class_pool(roadside: str, axis: str, label: int) -> np.ndarray:
	"""The pixels of OpenGFX's straight road on @p roadside along @p axis a class_fill of @p label reads: the asphalt
	without its dashes, or a kerb's half nearest the asphalt."""
	classes = road_source(roadside, axis, True)
	x, y = tile_points(1)
	across = y - 8 if axis == "x" else x - 8
	if label == LABEL_ROAD:
		return np.isin(classes, (LABEL_ROAD, LABEL_SPECK))
	if label == LABEL_PAVEMENT:
		return classes == LABEL_PAVEMENT
	return (classes == label) & (np.abs(across) <= KERB_INNER)


@cache
def class_fill(roadside: str, axis: str, label: int, labels: bool = False) -> np.ndarray:
	"""OpenGFX's straight road on @p roadside along @p axis with every pixel taking the colour, or with @p labels the
	class, of the nearest pixel of its class_pool for @p label. A resample then never ends up on another class, however
	it rounds, and keeps the grain along the road."""
	source = road_source(roadside, axis, labels)
	pool = class_pool(roadside, axis, label)
	x, y = tile_points(1)
	along, across = (x, y - 8) if axis == "x" else (y, x - 8)
	along_step = np.mod(along[..., None] - along[pool] + 8, 16) - 8
	distance = np.hypot(along_step, across[..., None] - across[pool])
	return source[pool][np.argmin(distance, axis=-1)].astype(np.uint8)


def lit_kerb(outward: Points) -> np.ndarray:
	"""Whether a kerb facing @p outward from the road takes OpenGFX's light kerb: one facing screen left or straight up,
	as the paved straights and corners shade theirs."""
	return 0.5 * outward[:, 0] - 1.5 * outward[:, 1] > 0


# A kerb turning from the light to the dark shade fades across this much of lit_kerb's facing either side of the turn,
# under a third of a Y road kerb's facing.
KERB_FADE = 0.15


def lit_weight(outward: Points) -> np.ndarray:
	"""How far a kerb facing @p outward takes OpenGFX's light kerb, 0 to 1: lit_kerb's facing, faded over KERB_FADE."""
	facing = 0.5 * outward[:, 0] - 1.5 * outward[:, 1]
	return np.clip(0.5 + facing / (2 * KERB_FADE), 0.0, 1.0)


@cache
def palette_rgb() -> np.ndarray:
	palette = Image.open(PALETTE_SOURCE).getpalette()
	if palette is None:
		raise SystemExit(f"{PALETTE_SOURCE} has no palette")
	return np.array(palette, float).reshape(-1, 3)


def kerb_shade(lit_value: np.ndarray, dark_value: np.ndarray, weight: Points, labels: bool = False) -> np.ndarray:
	"""A kerb pixel from its light sample @p lit_value and its dark one @p dark_value by @p weight: the kerb grey nearest
	their mix, so a fading kerb steps through the greys between them. An ordered dither read as a checkerboard on a
	kerb two pixels wide. With @p labels, the class of the nearer shade."""
	if labels or LABELS_EVERYWHERE:
		return np.where(weight >= 0.5, lit_value, dark_value)
	rgb = palette_rgb()
	share = weight[..., None]
	mixed = share * rgb[lit_value] + (1 - share) * rgb[dark_value]
	greys = np.array(KERB_GREYS)
	distance = ((mixed[..., None, :] - rgb[greys]) ** 2).sum(-1)
	# The tinted kerb greys 20 and 21 stand in a mix only as one of its ends, or a fade flickers blue in between.
	tinted = (greys > 15) & (greys != np.asarray(lit_value)[..., None]) & (greys != np.asarray(dark_value)[..., None])
	nearest = greys[np.argmin(np.where(tinted, np.inf, distance), -1)]
	return np.where(weight >= 1, lit_value, np.where(weight <= 0, dark_value, nearest)).astype(np.uint8)


# The plain greys OpenGFX's kerbs use, light and dark.
KERB_GRAIN_RAMP = (4, 10)


def kerb_grain(shade: np.ndarray, x: Points, y: Points, zoom: int) -> np.ndarray:
	"""Kerb pixels @p shade at tile points (@p x, @p y), at 4x each a grey lighter or darker by the 1x pixel the point
	falls in, as OpenGFX's kerbs vary block by block when scaled. Painted at 2x, a kerb along the screen's rows otherwise
	runs flat for the length of its source's streaks (DESIGN.md Diagonal roads)."""
	if zoom != 4 or LABELS_EVERYWHERE:
		return shade
	row = np.rint(np.asarray(x) + y - 1).astype(np.int64)
	column = np.rint(31.5 + 2 * (np.asarray(y) - x)).astype(np.int64)
	mixed = (row * 0x9E3779B1 + column * 0x85EBCA77) & 0xFFFFFFFF
	mixed = ((mixed ^ (mixed >> 15)) * 0x2C1B3C6D) & 0xFFFFFFFF
	mixed ^= mixed >> 12
	step = np.array([-1, 0, 0, 1])[mixed & 3]
	low, high = KERB_GRAIN_RAMP
	# A shade at a ramp end steps inward instead, so the light and dark kerbs both vary.
	grained = shade.astype(np.int64) + np.where((shade + step < low) | (shade + step > high), -step, step)
	in_ramp = (shade >= low) & (shade <= high)
	return np.where(in_ramp, grained, shade).astype(np.uint8)


def frozen(line: Centreline) -> Centreline:
	"""@p line with its arrays read-only, since a cached line is shared by every caller."""
	for field in fields(line):
		value = getattr(line, field.name)
		if isinstance(value, np.ndarray):
			value.flags.writeable = False
	return line


@cache
def piece_centreline(track: str, square: bool) -> Centreline:
	"""@p track's centreline with both ends square, the stock corner's, or both diagonal, with its dashes."""
	points, arc, normals, length = centreline_dense(track, square)
	first, second = PIECE_EDGES[track]
	# A square end's easing starts at the stock straight's last dash beyond the edge, one more gap to spread the misfit.
	first_in = SQUARE_DASH_IN[first] - DASH_PERIOD if square else diagonal_dash_in(track, first)
	second_in = SQUARE_DASH_IN[second] - DASH_PERIOD if square else diagonal_dash_in(track, second)
	rate = 1.0 if square else diagonal_rate(track)
	rates = (rate, rate)
	knots = (first_in, length - second_in)
	start = DASH_FIRST - DASH_PERIOD if square else DASH_FIRST
	rise = fitted_rise(points, arc, knots, start, rates, 0.0)
	return frozen(Centreline(points, normals, eased_road_x(points, arc, knots, (start, start + rise), rates)))


def last_grid_dash(bend: Bend, dash: float, toward: int, tangent: np.ndarray, rate: float) -> float:
	"""The arc of the last dash on a diagonal's grid from the dash at arc @p dash, stepping by @p toward, that still
	sits before the bend's @p tangent point, so every dash on the straight chord keeps the 8 pixel grid."""
	period = DASH_PERIOD / rate
	steps = np.floor((bend.at(tangent) - dash) * toward / period)
	return dash + toward * max(0.0, float(steps)) * period


@cache
def bend_centreline(track: str, ends: tuple[str, str]) -> Centreline:
	"""@p track's centreline with one spread end, in its tile's points. Dashes keep the diagonal's grid up to the bend's
	tangent point, and past the bend a straight road's dashes keep OpenGFX's phase and a V's other piece its own grid."""
	bend = bend_path(track, ends)
	spread_end = 0 if ends[0] in SPREADS else 1
	toward_spread = 1 if spread_end == 1 else -1
	diagonal_edge = PIECE_EDGES[track][1 - spread_end]
	corner, into_piece, past = spread_legs(track, spread_end, ends[spread_end])
	dash_first = bend.at(np.array(EDGE_MIDPOINTS[diagonal_edge])) + toward_spread * diagonal_dash_in(track, diagonal_edge)
	dash_diagonal = last_grid_dash(bend, dash_first, toward_spread, corner + BEND_REACH * into_piece, diagonal_rate(track))
	if ends[spread_end] == "v":
		partner = v_partner(track, spread_end)
		partner_edge = next(edge for edge in PIECE_EDGES[partner] if edge != PIECE_EDGES[track][spread_end] ^ 2)
		far_first = bend.at(corner + 8 * np.sqrt(2) * past) - toward_spread * diagonal_dash_in(partner, partner_edge)
		far_end = last_grid_dash(bend, far_first, -toward_spread, corner + BEND_REACH * past, diagonal_rate(partner))
		near_rate, far_rate = diagonal_rate(track), diagonal_rate(partner)
		knots, rates = ((dash_diagonal, far_end), (near_rate, far_rate)) if spread_end == 1 else (
			(far_end, dash_diagonal), (far_rate, near_rate))
		rise = fitted_rise(bend.points, bend.arc, knots, DASH_FIRST, rates, 0.0)
		road_x = eased_road_x(bend.points, bend.arc, knots, (DASH_FIRST, DASH_FIRST + rise), rates)
		return frozen(Centreline(bend.points, bend.normals(), road_x, nominal_dashes(bend.arc, road_x, knots, rates)))
	# The easing reaches on past the bent half's inner end, a gap, to the stock straight's first dash beyond it, so the
	# bent half's last dash spreads the misfit too and the stock dash keeps its place.
	straight_point = corner + (half_depth(PIECE_EDGES[track][spread_end] ^ 2) + DASH_PERIOD / 2) * past
	straight_arc = bend.at(straight_point)
	axis = 0 if PIECE_EDGES[track][spread_end] in (0, 2) else 1
	# On the straight road's side the road x is its own x or y, flipped to grow along the arc.
	sigma = float(toward_spread * past[axis])
	straight_value = DASH_FIRST + sigma * (straight_point[axis] - DASH_FIRST)
	if spread_end == 1:
		knots, rates = (dash_diagonal, straight_arc), (diagonal_rate(track), 1.0)
		rise = fitted_rise(bend.points, bend.arc, knots, DASH_FIRST, rates, np.mod(straight_value - DASH_FIRST, DASH_PERIOD))
		road_x = eased_road_x(bend.points, bend.arc, knots, (straight_value - rise, straight_value), rates)
	else:
		knots, rates = (straight_arc, dash_diagonal), (1.0, diagonal_rate(track))
		rise = fitted_rise(bend.points, bend.arc, knots, straight_value, rates, np.mod(DASH_FIRST - straight_value, DASH_PERIOD))
		road_x = eased_road_x(bend.points, bend.arc, knots, (straight_value, straight_value + rise), rates)
	return frozen(Centreline(bend.points, bend.normals(), road_x, nominal_dashes(bend.arc, road_x, knots, rates)))


# A tree's nearest few by its own distance always hold the brute-force argmin, which they then rank exactly.
NEAREST_CANDIDATES = 8


# A scene asks for the same few lines over the same tile pixels at every slope, layer and neighbour. A worker keeps
# each line's tree and the latest answers up to this many bytes, keyed by the arrays' bytes.
NEAREST_MEMO_BYTES = 64 << 20
_trees: dict[bytes, cKDTree] = {}
_nearest_memo: OrderedDict[tuple[bytes, bytes], np.ndarray] = OrderedDict()
_nearest_memo_bytes = 0


def array_key(values: np.ndarray) -> bytes:
	digest = hashlib.blake2b(np.ascontiguousarray(values).tobytes(), digest_size=16)
	digest.update(f"{values.dtype.str}{values.shape}".encode())
	return digest.digest()


def nearest_indices(pixels: Points, points: Points) -> np.ndarray:
	"""Index of the point of @p points nearest each of @p pixels, the lowest index on a tie, as a brute-force argmin
	picks: a KD tree gives each pixel's nearest few and the squared distances rank them."""
	global _nearest_memo_bytes
	points_key = array_key(points)
	key = (points_key, array_key(pixels))
	known = _nearest_memo.get(key)
	if known is not None:
		_nearest_memo.move_to_end(key)
		return known.copy()
	tree = _trees.get(points_key)
	if tree is None:
		tree = _trees[points_key] = cKDTree(points, copy_data=True)
	count = min(NEAREST_CANDIDATES, len(points))
	candidates = np.sort(tree.query(pixels, k=count)[1].reshape(len(pixels), count), axis=1)
	distances = ((pixels[:, None, :] - points[candidates]) ** 2).sum(2)
	result = candidates[np.arange(len(pixels)), np.argmin(distances, axis=1)]
	_nearest_memo[key] = result
	_nearest_memo_bytes += result.nbytes
	while _nearest_memo_bytes > NEAREST_MEMO_BYTES:
		_nearest_memo_bytes -= _nearest_memo.popitem(last=False)[1].nbytes
	return result.copy()


def projected(line: Centreline, paint_zoom: int, shift: tuple[float, float] = (0.0, 0.0)) -> tuple[Points, ...]:
	"""Each pixel of a tile at @p paint_zoom projected onto @p line, which lies @p shift tile points off the tile's
	frame: tile x and y, road x, signed distance across, how far a kerb there takes the light kerb (lit_weight), and the
	dash offset."""
	x, y = tile_points(paint_zoom)
	pixels = np.stack([x.ravel() + shift[0], y.ravel() + shift[1]], 1)
	nearest = nearest_indices(pixels, line.points)
	across_flat = ((pixels - line.points[nearest]) * line.normals[nearest]).sum(1)
	lit = kerb_lit(line, nearest, across_flat).reshape(x.shape)
	return x, y, line.road_x[nearest].reshape(x.shape), across_flat.reshape(x.shape), lit, line.dash_offset()[nearest].reshape(x.shape)


def kerb_lit(line: Centreline, nearest: np.ndarray, across: np.ndarray) -> np.ndarray:
	"""How far a kerb at @p across from @p line, its nearest line point @p nearest, takes the light kerb (lit_weight)."""
	side = np.sign(across)
	lit = lit_weight(side[:, None] * line.normals[nearest])
	# On the inner side of a turn tighter than the kerb's reach the normals sweep round one point and flip the
	# shade mid-kerb. A side that faces the same shade at both ends keeps it all along instead.
	for sign in (1.0, -1.0):
		end_lit = lit_kerb(sign * line.normals[[0, -1]])
		if end_lit[0] == end_lit[1]:
			lit = np.where(side == sign, float(end_lit[0]), lit)
	return lit


def dashed(road: np.ndarray, dash_offset: Points, across: Points) -> np.ndarray:
	"""@p road with each dash drawn whole: DASH_LENGTH long, one pixel row across a diagonal and two along a straight,
	as OpenGFX's. Resampled dashes break into stray pixels on a curve."""
	return np.where((np.abs(across) <= DASH_HALF_WIDTH) & (np.abs(dash_offset) <= DASH_LENGTH / 2), DASH, road)


def cropped_zoom(painted: np.ndarray, zoom: int, name: str) -> tuple[Image.Image, int, int]:
	piece = Image.fromarray(painted, "P")
	box = piece.getbbox()
	if box is None:
		raise SystemExit(f"the {name} sprite is empty")
	return piece.crop(box), -31 * zoom + box[0], box[1]


@cache
def piece_line(track: str, ends: tuple[str, str]) -> Centreline:
	if any(kind in SPREADS for kind in ends):
		return bend_centreline(track, ends)
	if ends == ("square", "square"):
		return piece_centreline(track, True)
	# A square end beside a run-on end keeps the run-on centreline with its band tapered. The user took that over a
	# kinked S.
	line = piece_centreline(track, False)
	if "square" not in ends:
		return line
	square_end = ends.index("square")
	taper = (PIECE_EDGES[track][square_end], PIECE_EDGES[track][1 - square_end])
	return frozen(replace(line, taper=taper, dash=square_end_dashes(track, square_end, line)))


# A dash nearer than this, in 1x pixels, to a stock straight's first dash across a square end reads as doubled.
SQUARE_DASH_CLEARANCE = 6.5


def square_end_dashes(track: str, square_end: int, line: Centreline) -> Points:
	"""@p line's dash offsets, with the dash nearest its square end at @p square_end pulled a 1x pixel inward when it sits
	nearer than SQUARE_DASH_CLEARANCE to a stock straight's first dash across the edge, as at a slope's foot."""
	edge = PIECE_EDGES[track][square_end]
	points, arc, _, length = centreline_dense(track, False)
	# The arc below indexes line's points, so @p line must be the run-on centreline.
	assert np.allclose(points, line.points), f"{track} square end dashes need the run-on centreline"
	phase = (line.road_x - DASH_FIRST) / DASH_PERIOD
	centres = np.interp(np.arange(np.ceil(phase.min()), np.floor(phase.max()) + 1), phase, arc)
	# Only a dash inside the tile is drawn. The run-on past the edge belongs to the next tile.
	inside = np.nonzero((centres > 0) & (centres < length))[0]
	last = int(inside[0] if square_end == 0 else inside[-1])
	beyond = np.array(EDGE_MIDPOINTS[edge]) - np.array(EDGE_INWARD[edge]) * SQUARE_DASH_IN[edge ^ 2]
	last_point = np.array([np.interp(centres[last], arc, line.points[:, axis]) for axis in (0, 1)])
	gap = last_point - beyond
	if np.hypot(2 * (gap[1] - gap[0]), gap[0] + gap[1]) < SQUARE_DASH_CLEARANCE:
		centres[last] += (1.0 if square_end == 0 else -1.0) / screen_pixels_per_unit(track)
	nearest = centres[np.abs(arc[:, None] - centres[None, :]).argmin(1)]
	return (arc - nearest) * diagonal_rate(track)


def luminance(palette: list[int], index: np.ndarray) -> np.ndarray:
	rgb = np.array(palette, float).reshape(-1, 3)[index]
	return rgb @ np.array([0.299, 0.587, 0.114])


def paved_grounds() -> list[Zoomed]:
	"""SPR_ROAD_PAVED_GROUND: OpenGFX's grass ground of each slope recoloured to the paved straight's pavement. Each
	green's brightness is matched to the pavement's mean and spread and takes the nearest grey, so the slopes keep their
	shading and the grain its grain."""
	sprites = stock()
	if LABELS_EVERYWHERE:
		return [{zoom: (Image.fromarray(scaled(np.where(np.array(image) != CLEAR, LABEL_PAVEMENT, CLEAR).astype(np.uint8), zoom), "P"),
			xoffs * zoom, yoffs * zoom) for zoom in ZOOMS} for image, xoffs, yoffs in (sprites[GRASS_GROUND + slope] for slope in range(SLOPE_SPRITES))]
	palette = Image.open(PALETTE_SOURCE).getpalette()
	paved = road_source("paved", "x")
	_, tile_y = tile_points(1)
	pavement = paved[(np.abs(tile_y - 8) > KERB_HALF_WIDTH + 0.5) & (paved != CLEAR)]
	flat = np.array(sprites[GRASS_GROUND][0])
	grass = flat[flat != CLEAR]
	greys = np.array(ROAD_GREYS)
	grey_light = luminance(palette, greys)
	pavement_light, grass_light = luminance(palette, pavement), luminance(palette, grass)
	scale = pavement_light.std() / grass_light.std()
	result: list[Zoomed] = []
	for slope in range(SLOPE_SPRITES):
		image, xoffs, yoffs = sprites[GRASS_GROUND + slope]
		ground = np.array(image)
		light = (luminance(palette, ground) - grass_light.mean()) * scale + pavement_light.mean()
		recoloured = greys[np.abs(light[..., None] - grey_light).argmin(-1)]
		pixels = np.where(ground != CLEAR, recoloured, CLEAR).astype(np.uint8)
		result.append({zoom: (Image.fromarray(scaled(pixels, zoom), "P"), xoffs * zoom, yoffs * zoom) for zoom in ZOOMS})
	return result


def cursor(icon: np.ndarray, left: int, top: int) -> np.ndarray:
	"""OpenGFX's road cursor arrow with @p icon at (@p left, @p top), as the rail N-S and E-W cursors place theirs."""
	arrow, _, _ = stock()[ROAD_CURSOR]
	height = max(ARROW_ROWS, top + icon.shape[0])
	width = max(ARROW_COLUMNS, left + icon.shape[1])
	pixels = np.zeros((height, width), np.uint8)
	pixels[:ARROW_ROWS, :ARROW_COLUMNS] = np.array(arrow)[:ARROW_ROWS, :ARROW_COLUMNS]
	window = pixels[top:top + icon.shape[0], left:left + icon.shape[1]]
	window[:] = np.where(icon != CLEAR, icon, window)
	return pixels


def normal_only(pixels: np.ndarray, xoffs: int, yoffs: int) -> Zoomed:
	return {1: (Image.fromarray(pixels, "P"), xoffs, yoffs)}


def tools() -> list[Zoomed]:
	"""SPR_IMG_ROAD_NS, SPR_IMG_ROAD_EW, SPR_CURSOR_ROAD_NS and SPR_CURSOR_ROAD_EW, at normal zoom only."""
	cut = icons()
	ns, ew = cut["ns"], cut["ew"]
	return [
		normal_only(ns, 0, 0),
		normal_only(ew, 0, 0),
		normal_only(cursor(ns, ARROW_COLUMNS, 11), 0, 0),
		normal_only(cursor(ew, 7, 18), 0, 0),
	]
