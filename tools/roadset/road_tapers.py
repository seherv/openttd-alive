"""Taper scenes of the cast pass (docs/roads-diagonal-bend.md, Square end): a piece ending square at a stock road owns
the scene, and its cut on the stock tile is a cast in the road and kerb layers.

On its corner side the piece's band runs on as the plain diagonal up to the square edge (taper_across joined), so its
kerb reaches that edge nearer the shared corner than the stock arm's kerb. The piece's strip keeps the eased kerb, so
the scene's cut on the piece tile is the joined band where it differs from the eased one. On the stock tile the scene's
pavement is what lies outside both kerbs, and outside a corner arm's too where the stock tile has one, rounded by a
fillet where the diagonal's kerb leaves the arm's. The cut there is that scene where it differs from the stock road
drawn alone, inside the stock tile's quarter at the shared corner.
"""
from dataclasses import dataclass, replace
from functools import cache

import numpy as np

from bend_sprites import plain_ground, sample_tile
from diagonal_junctions import ASPHALT, GROUND, KERB, PAVEMENT, Cobbles, Painted, scene_surface, stock_dashes
from half_piece_curve import EDGE_INWARD, EDGE_NEIGHBOUR, PIECE_EDGES
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, STRAIGHTS, TRACKS, Centreline, Points, Zoomed, lit_weight,
	palette_rgb, piece_line, road_source, stock, straight_line, taper_frame)
from road_scene import GRADIENT_STEP, PROFILES, Field, Road, paint_points
from strip_spills import RISE, open_line, surface_points

# One (square edge, run-on edge) pair per square end, in strip_spills.strip_ends order, the order RoadTaperScene counts.
TAPERS = tuple((edge, other) for track in TRACKS for edge in PIECE_EDGES[track] for other in PIECE_EDGES[track] if other != edge)
# What the stock tile across the square edge has at the shared corner: no arm toward it (a straight or a T
# whose third arm leaves the far edge), or an arm (a T or crossroads, a stock corner).
TAPER_KINDS = ("straight", "corner")
# The stock tile's ground, as the bends take it (RoadBendScene).
TAPER_VARIANTS = ("grass", "paved", "snow")
# The piece's other end: run on, or open, where a one-tile stub's open cap shapes its own band (RoadTaperScene).
TAPER_FARS = ("diagonal", "open")
# The fillet where the diagonal's kerb leaves the arm's: the bend radius of a 135 degree join, or a 90 degree one
# where a corner arm leaves only a small island between them (diagonal_junctions.RADII).
TAPER_RADII = {"straight": 6.0, "corner": 1.5}
# How far inside the asphalt the scene's field may differ from the stock road's: deeper, the stock asphalt stands in.
ASPHALT_DEPTH = 1.5
# OpenGFX's sloped straights, by roadside, then each axis's slopes as offsets from it (_road_sloped_sprites).
SLOPED_STRAIGHT_BASE = {"grass": 1343, "paved": 1324, "snow": 1362}
SLOPED_STRAIGHTS = {"x": {12: 0, 3: 2}, "y": {6: 1, 9: 3}}
# Palette neighbours this far apart in RGB lie on different ramps, as where a run of 8 holds two hues.
RAMP_BREAK = 150.0
# A ramp shifts on a slope only from this many sampled pixels, since a few stray ones give a step OpenGFX never takes.
RAMP_SAMPLES = 16
# A big square round the tiles, which clips to the fillet's inner region.
FAR = ((-64.0, -64.0), (80.0, -64.0), (80.0, 80.0), (-64.0, 80.0))

# A kerb line: its normal toward the pavement and the offset its distance is measured from.
Plane = tuple[np.ndarray, float]


@dataclass(frozen=True)
class Taper:
	"""A taper scene in the piece tile's points: the stock tile's offset, its straight's axis and the corner arm's, the
	corner-side kerb lines of the scene and of the stock road alone, the fillet radius, and the stock tile's quarter at
	the shared corner as two lines its points lie on the inner side of."""

	shift: np.ndarray
	axis: str
	corner_axis: str
	planes: tuple[Plane, ...]
	stock_planes: tuple[Plane, ...]
	radius: float
	quarter: tuple[Plane, Plane]


def plane(normal: np.ndarray, through: np.ndarray, offset: float) -> Plane:
	return normal, float(normal @ through) + offset


@cache
def taper_case(index: int, kind: str) -> Taper:
	"""Square end @p index of TAPERS meeting a stock tile of @p kind."""
	square_edge, run_edge = TAPERS[index]
	frame = taper_frame(TAPERS[index])
	shift = np.array(EDGE_NEIGHBOUR[square_edge], float)
	corner = np.array([edge_coordinate(square_edge, run_edge, 0), edge_coordinate(square_edge, run_edge, 1)])
	towards = corner - frame.origin
	diagonal = np.sign(towards @ frame.run_normal) * frame.run_normal
	along = np.sign(towards @ frame.arm_normal) * frame.arm_normal
	middle = frame.origin + shift / 2
	inward = np.array(EDGE_INWARD[square_edge], float)
	arm = plane(along, frame.origin, BAND_HALF_WIDTH)
	corner_arm = plane(inward, middle, BAND_HALF_WIDTH)
	stock = (arm, corner_arm) if kind == "corner" else (arm,)
	axis = "x" if square_edge in (0, 2) else "y"
	quarter = (plane(along, frame.origin, 0.0), plane(inward, middle, 0.0))
	return Taper(shift, axis, "y" if axis == "x" else "x", (plane(diagonal, frame.origin, BAND_HALF_WIDTH), *stock), stock,
		TAPER_RADII[kind], quarter)


def edge_coordinate(square_edge: int, run_edge: int, axis: int) -> float:
	"""The shared corner of @p square_edge and @p run_edge, its coordinate on @p axis, 0 for x."""
	for edge in (square_edge, run_edge):
		if (edge in (0, 2)) == (axis == 0):
			return (0.0, 16.0, 16.0, 0.0)[edge]
	raise AssertionError("two edges of a piece cross")


def clip_polygon(polygon: list[np.ndarray], normal: np.ndarray, offset: float) -> list[np.ndarray]:
	"""The part of convex @p polygon where normal . p >= offset."""
	result = []
	for index, start in enumerate(polygon):
		end = polygon[(index + 1) % len(polygon)]
		start_in, end_in = start @ normal - offset, end @ normal - offset
		if start_in >= 0:
			result.append(start)
		if (start_in >= 0) != (end_in >= 0):
			result.append(start + (end - start) * start_in / (start_in - end_in))
	return result


def polygon_distance(polygon: list[np.ndarray], points: np.ndarray) -> np.ndarray:
	"""Each of @p points' distance to the edges of @p polygon."""
	best = np.full(len(points), np.inf)
	for index, start in enumerate(polygon):
		end = polygon[(index + 1) % len(polygon)]
		edge = end - start
		t = np.clip(((points - start) @ edge) / max(float(edge @ edge), 1e-12), 0.0, 1.0)
		best = np.minimum(best, np.hypot(*(points - start - t[:, None] * edge).T))
	return best


def opened(planes: tuple[Plane, ...], radius: float, points: np.ndarray) -> np.ndarray:
	"""The signed distance into the pavement outside every kerb line of @p planes, its corners rounded by @p radius:
	the pavement opened by a disc, so a fillet of @p radius joins each pair of kerbs."""
	raw = np.stack([points @ normal - offset for normal, offset in planes], 1).min(1)
	inner = [np.array(corner) for corner in FAR]
	for normal, offset in planes:
		inner = clip_polygon(inner, normal, offset + radius)
	if not inner:
		return np.minimum(raw, 0.0)
	return np.where(raw > radius, raw, radius - polygon_distance(inner, points))


def taper_sides(taper: Taper, planes: tuple[Plane, ...], points: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The scene's distance into the pavement at piece tile @p points from @p planes on the corner side, and past the
	straight's middle from the far kerb."""
	near = opened(planes, taper.radius, points)
	along, offset = taper.quarter[0]
	far = -(points @ along - offset) - BAND_HALF_WIDTH
	return near, far


def taper_field(taper: Taper, planes: tuple[Plane, ...], points: np.ndarray) -> np.ndarray:
	"""The scene's distance into the pavement at piece tile @p points from @p planes, its nearer kerb's."""
	near, far = taper_sides(taper, planes, points)
	return np.maximum(near, far)


def taper_scene_field(taper: Taper, points: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
	"""The scene's field as a road's at piece tile @p points: the signed distance across, + toward the shared corner,
	BAND_HALF_WIDTH at each kerb and spread evenly between them, since the band widens; the unit normal it runs square
	to, the distance across the straight's centreline, and the light kerb weight by the field's facing."""
	along, along_offset = taper.quarter[0]

	def across(at: np.ndarray) -> np.ndarray:
		near, far = taper_sides(taper, taper.planes, at)
		inside = BAND_HALF_WIDTH * (far - near) / np.minimum(far + near, -1e-9)
		return np.where(near > 0, BAND_HALF_WIDTH + near, np.where(far > 0, -BAND_HALF_WIDTH - far, inside))

	def field(at: np.ndarray) -> np.ndarray:
		return taper_field(taper, taper.planes, at)

	step = GRADIENT_STEP
	shifts = (np.array([step, 0.0]), np.array([0.0, step]))
	gradient = np.stack([across(points + shift) - across(points - shift) for shift in shifts], 1)
	normal = gradient / np.maximum(np.hypot(*gradient.T), 1e-9)[:, None]
	facing = np.stack([field(points + shift) - field(points - shift) for shift in shifts], 1)
	outward = facing / np.maximum(np.hypot(*facing.T), 1e-9)[:, None]
	return across(points), normal, points @ along - along_offset, lit_weight(outward)


def taper_painted(taper: Taper, variant: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points],
		planes: tuple[Plane, ...]) -> tuple[Painted, np.ndarray]:
	"""The scene of @p planes over the stock tile's ground at piece tile points (@p x, @p y), each point painted along
	the stock arm its kerb line belongs to, and its distance into the pavement."""
	points = np.stack([x, y], 1)
	local_x, local_y = x - taper.shift[0], y - taper.shift[1]
	d = taper_field(taper, planes, points)
	step = GRADIENT_STEP
	gradient = np.stack([
		taper_field(taper, planes, points + (step, 0.0)) - taper_field(taper, planes, points - (step, 0.0)),
		taper_field(taper, planes, points + (0.0, step)) - taper_field(taper, planes, points - (0.0, step))], 1)
	outward = gradient / np.maximum(np.hypot(*gradient.T), 1e-9)[:, None]
	weight = lit_weight(outward)
	ground = "snow" if variant == "snow" else "grass"
	value = sample_tile(plain_ground(ground, labels), local_x, local_y)
	kind = np.full(len(x), GROUND)
	corner_normal, corner_offset = taper.quarter[1]
	along, along_offset = taper.quarter[0]
	on_corner = (points @ corner_normal - corner_offset) < (points @ along - along_offset) if len(taper.stock_planes) > 1 else np.zeros(len(x), bool)
	for axis, mine in ((taper.axis, ~on_corner), (taper.corner_axis, on_corner)):
		if not mine.any():
			continue
		road = Road(straight_line(axis), PROFILES[variant])
		sub_x, sub_y = local_x[mine], local_y[mine]
		base = road.field(sub_x, sub_y)
		field = Field(d[mine], base.side, base.across, base.column, base.dash, base.at_end, base.keep, base.nearest)
		dashes = stock_dashes(variant, axis, sub_x, sub_y) & (d[mine] <= 0) if axis == taper.axis else np.zeros(len(sub_x), bool)
		grain_here = (grain[0][mine], grain[1][mine])
		sub_value = value[mine]
		sub_kind = kind[mine]
		for layer in ("strip", "road"):
			painted, covers = paint_points(road, variant, sub_x, sub_y, zoom, layer, labels, grain_here, field, axis, weight[mine],
				dashes if layer == "road" else None)
			sub_value = np.where(covers, painted, sub_value)
			layer_kind = np.where(d[mine] <= 0, ASPHALT, KERB) if layer == "road" else np.full(len(sub_x), PAVEMENT)
			sub_kind = np.where(covers, layer_kind, sub_kind)
		value[mine], kind[mine] = sub_value, sub_kind
	return Painted(value.astype(np.uint8), np.ones(len(x), bool), kind), d


def taper_changed(index: int, kind: str, variant: str, x: Points, y: Points, zoom: int, labels: bool,
		grain: tuple[Points, Points], slope: int = 0) -> Painted:
	"""Taper scene @p index of @p kind on @p variant where the stock road stands in for it nowhere: inside the stock
	tile's quarter at the shared corner, where its field differs from the stock road's down to ASPHALT_DEPTH, or, on a
	straight, where it paints otherwise than the stock road, or on a flat straight where the stock draws another class
	than its painted twin. A stock tile on @p slope draws OpenGFX's slope sprite, which no flat twin matches, so the cut
	takes its shade there (slope_shade)."""
	taper = taper_case(index, kind)
	points = np.stack([x, y], 1)
	scene, d = taper_painted(taper, variant, x, y, zoom, labels, grain, taper.planes)
	plain, d_plain = taper_painted(taper, variant, x, y, zoom, labels, grain, taper.stock_planes)
	quarter = np.ones(len(x), bool)
	for normal, offset in taper.quarter:
		quarter &= points @ normal - offset >= 0
	differs = (np.abs(d - d_plain) > 1e-6) & (np.maximum(d, d_plain) > -ASPHALT_DEPTH)
	if kind == "straight":
		differs |= scene.value != plain.value
	if kind == "straight" and slope == 0:
		scene_classes = scene.value if labels else taper_painted(taper, variant, x, y, zoom, True, grain, taper.planes)[0].value
		stock_classes = sample_tile(road_source(variant, taper.axis, True), x - taper.shift[0], y - taper.shift[1])
		differs |= scene_classes != stock_classes
	on = quarter & differs
	value = scene.value if labels else slope_shade(variant, taper.axis, slope)[scene.value]
	return Painted(np.where(on, value, CLEAR).astype(np.uint8), on, scene.kind)


@cache
def slope_shade(variant: str, axis: str, slope: int) -> np.ndarray:
	"""Each palette index shifted along its colour ramp by the median step from OpenGFX's flat straight along @p axis on
	@p variant to its sloped straight on @p slope at the same tile points: OpenGFX shades a slope, and a cut painted in
	the flat's tones read as a mottle on it. One step per ramp keeps the grain, which a per-index median flattens.
	Identity on a slope with no sloped straight along @p axis."""
	shade = np.arange(256, dtype=np.uint8)
	if slope not in SLOPED_STRAIGHTS[axis]:
		return shade
	sprite = SLOPED_STRAIGHT_BASE[variant] + SLOPED_STRAIGHTS[axis][slope]
	image, xoffs, yoffs = stock()[sprite][:3]
	sloped = np.array(image)
	x, y, mapped = surface_points(slope, 1)
	rows, columns = np.nonzero(mapped)
	sprite_rows, sprite_columns = rows - RISE - yoffs, columns - 31 - xoffs
	inside = (sprite_rows >= 0) & (sprite_rows < sloped.shape[0]) & (sprite_columns >= 0) & (sprite_columns < sloped.shape[1])
	slope_values = sloped[sprite_rows[inside], sprite_columns[inside]]
	flat_values = sample_tile(np.array(stock()[STRAIGHTS[variant][axis]][0]), x[rows[inside], columns[inside]],
		y[rows[inside], columns[inside]])
	flat_ramps, slope_ramps = palette_ramp(flat_values.astype(int)), palette_ramp(slope_values.astype(int))
	same = (slope_values != CLEAR) & (flat_values != CLEAR) & (flat_ramps == slope_ramps)
	ramps = palette_ramp(shade.astype(int))
	for ramp in np.unique(flat_ramps[same]):
		sampled = same & (flat_ramps == ramp)
		if sampled.sum() < RAMP_SAMPLES:
			continue
		steps = np.sort(slope_values[sampled].astype(int) - flat_values[sampled])
		step = steps[len(steps) // 2]
		members = np.nonzero(ramps == ramp)[0]
		shade[members] = np.clip(members + step, members.min(), members.max())
	return shade


@cache
def palette_ramps() -> np.ndarray:
	"""Each palette index's colour ramp: the greys 1 to 14, then the runs of 8, split where the colour jumps
	RAMP_BREAK. The dash white 15 stands alone, as OpenGFX's slopes keep it."""
	jumps = np.linalg.norm(np.diff(palette_rgb()[:256], axis=0), axis=1) > RAMP_BREAK
	starts = (np.arange(256) % 8 == 0) | np.r_[True, jumps]
	starts[1:17] = False
	starts[[1, 15, 16]] = True
	return np.cumsum(starts)


def palette_ramp(index: np.ndarray) -> np.ndarray:
	"""The colour ramp each palette @p index lies on (palette_ramps)."""
	return palette_ramps()[index]


def taper_line(index: int, joined: bool, far: str = "diagonal") -> tuple[str, Centreline]:
	"""The track of square end @p index of TAPERS and its piece's centreline, @p far at its other end (TAPER_FARS),
	@p joined or eased at the square one. A run-on far end stands in for every far end but an open one, whose cap can
	reach the square end on a one-tile stub."""
	track = TRACKS[index // 2]
	if far == "open":
		return track, replace(open_line(track, 1 - index % 2, "square"), joined=joined)
	ends = ("square", "diagonal") if index % 2 == 0 else ("diagonal", "square")
	return track, replace(piece_line(track, ends), joined=joined)


def taper_piece_painted(index: int, variant: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points],
		joined: bool, far: str) -> Painted:
	"""Square end @p index's piece on @p variant at piece tile points (@p x, @p y), @p joined or eased, its other end
	@p far."""
	_, line = taper_line(index, joined, far)
	road = Road(line, PROFILES[variant])
	field = road.field(x, y)
	value = np.full(len(x), CLEAR, np.uint8)
	kind = np.full(len(x), GROUND)
	for layer in ("strip", "road"):
		painted, covers = paint_points(road, variant, x, y, zoom, layer, labels, grain, field)
		value = np.where(covers, painted, value)
		layer_kind = np.where(field.d <= 0, ASPHALT, KERB) if layer == "road" else np.full(len(x), PAVEMENT)
		kind = np.where(covers, layer_kind, kind)
	return Painted(value.astype(np.uint8), kind != GROUND, kind)


def taper_piece_changed(index: int, variant: str, x: Points, y: Points, zoom: int, labels: bool,
		grain: tuple[Points, Points], far: str) -> Painted:
	"""Square end @p index's cut on its own piece tile, its other end @p far: the joined band where it differs from the
	eased one the strip draws."""
	joined = taper_piece_painted(index, variant, x, y, zoom, labels, grain, True, far)
	eased = taper_piece_painted(index, variant, x, y, zoom, labels, grain, False, far)
	on = joined.on & ((joined.value != eased.value) | (joined.kind != eased.kind))
	return Painted(np.where(on, joined.value, CLEAR).astype(np.uint8), on, joined.kind)


def stock_offset(index: int) -> tuple[int, int]:
	"""The stock tile across taper @p index's square edge, in tiles from its piece."""
	shift_x, shift_y = EDGE_NEIGHBOUR[TAPERS[index][0]]
	return int(shift_x) // 16, int(shift_y) // 16


def taper_cut(index: int, kind: str, variant: str, at: tuple[int, int], x: Points, y: Points, zoom: int, labels: bool,
		grain: tuple[Points, Points], far: str, slope: int = 0) -> Painted:
	"""Taper scene @p index's cut on the tile @p at from the piece at piece tile points (@p x, @p y): the piece's own
	cut with its other end @p far, the stock tile's on @p slope, else nothing."""
	if at == (0, 0):
		return taper_piece_changed(index, variant, x, y, zoom, labels, grain, far)
	if at == stock_offset(index):
		return taper_changed(index, kind, variant, x, y, zoom, labels, grain, slope)
	return Painted(np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool), np.full(len(x), GROUND))


@cache
def taper_surface(index: int, kind: str, variant: str, slope: int, part: str = "all", labels: bool = False,
		cobbles: Cobbles | None = None, own: bool = False, far: str = "diagonal") -> Zoomed | None:
	"""Taper scene @p index's cut on its stock tile of @p slope, or with @p own on its piece tile whose other end is
	@p far, its @p part, or its cobbled twin, as scene_surface lays it."""
	offset = (0, 0) if own else stock_offset(index)
	return scene_surface(lambda x, y, zoom, grain: taper_cut(index, kind, variant, offset, x, y, zoom, labels, grain, far, slope),
		slope,
		offset, part, f"taper {TAPERS[index]} {kind} {variant} {far}", cobbles)
