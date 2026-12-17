"""The one painter of the diagonal roads' run sprites: each road a signed distance field round its centreline, every
pixel classed and coloured from it (docs/design/diagonal-drawing-rewrite.md).

A Road is a Centreline (half_piece_sprites.py) with an edge Profile. Its field d is the distance out from the asphalt's
edge, negative inside: the distance across the centreline, out from a kerb that turns into the stock arm's at a tapered
square end (taper_across), and cut by an open end's kerb line. A joint or a junction's cap clips the field, since the road it meets carries
on past it. Classes come from thresholds on d, a kerb's facing from d's gradient, a source row from d, and dashes from
the centreline's dash phase, each whole or not at all.
"""
from dataclasses import dataclass
from functools import cache

import numpy as np

import half_piece_sprites
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, DASH, DASH_HALF_WIDTH, DASH_LENGTH, END_APRON, END_COMBOS,
	END_DASH_GAP, END_KERB, KERB_INNER, KERB_TARGET, LABEL_KERB_DARK, LABEL_KERB_LIT, LABEL_PAVEMENT, LABEL_ROAD,
	TRACKS, Centreline, Points, Zoomed, class_fill, cropped_zoom, kerb_grain, kerb_shade, lit_weight, nearest_indices,
	piece_line, road_source, sample_road, taper_across)
from junction_sprites import PAINT_ZOOM, ZOOMS, scaled, tile_points

# A dash keeps END_DASH_GAP clear of any kerb across its road, so its centre lies this deep in the band: a cut dash
# reads as a dot.
DASH_CLEAR = END_DASH_GAP + DASH_LENGTH / 2
# The finite difference step of d's gradient, in tile units, under a 2x pixel.
GRADIENT_STEP = 0.1
# The stock pavement's rows either side of the kerb, as tile units across the road.
PAVEMENT_ROWS = (6.0, 7.5)
# How far out from the asphalt a kerb keeps its own light or dark shade, per sprite zoom: half the kerb, as on
# OpenGFX's straights, whose outer kerb half is pavement grey. At normal zoom half a unit is under a pixel on a
# kerb along the screen's rows, which breaks the line into dots.
KERB_LINE = {1: 0.75, 2: KERB_INNER - BAND_HALF_WIDTH, 4: KERB_INNER - BAND_HALF_WIDTH}


@dataclass(frozen=True)
class Profile:
	"""A road's cross-section out from its centreline: the asphalt, an edge band and a verge past it."""

	asphalt: float
	# "kerb" draws OpenGFX's kerb in the edge band, "bare" has none and greys the asphalt's last row instead.
	edge: str
	edge_width: float
	verge_width: float


PROFILES = {
	"paved": Profile(BAND_HALF_WIDTH, "kerb", END_KERB, END_APRON),
	"grass": Profile(BAND_HALF_WIDTH, "bare", 0.0, 0.0),
	"snow": Profile(BAND_HALF_WIDTH, "bare", 0.0, 0.0),
}


@dataclass(frozen=True)
class Field:
	"""A road's field at a set of tile points, flat arrays."""

	d: Points
	# The sign of each point's side of the centreline.
	side: Points
	# The distance across the centreline itself, which places the dashes.
	across: Points
	# The coordinate along the kerb nearest each point, which the source's columns read: the straight road's x, or
	# across an open end's kerb line.
	column: Points
	dash: Points
	# Points the open end's kerb line owns d at.
	at_end: np.ndarray
	# Points on the road's side of its joint and cap clips.
	keep: np.ndarray
	# Each point's nearest centreline point.
	nearest: np.ndarray


@dataclass(frozen=True)
class Road:
	line: Centreline
	profile: Profile

	def distance(self, x: Points, y: Points, nearest: np.ndarray | None = None) -> tuple[Points, Points, np.ndarray, np.ndarray]:
		"""d at tile points (@p x, @p y), with the distance across the centreline, the nearest centreline point
		(@p nearest when the caller knows it) and where the open end's kerb line owns d."""
		points = np.stack([x, y], 1)
		if nearest is None:
			nearest = nearest_indices(points, self.line.points)
		across = ((points - self.line.points[nearest]) * self.line.normals[nearest]).sum(1)
		band = np.abs(across if self.line.taper is None else taper_across(self.line.taper, x, y, self.line.joined))
		d = band - self.profile.asphalt
		at_end = np.zeros(len(x), bool)
		if self.line.open_end:
			end = END_KERB - cap_along(self.line.cap, x, y)
			at_end = end > d
			d = np.maximum(d, end)
		return d, across, nearest, at_end

	def keep(self, x: Points, y: Points) -> np.ndarray:
		keep = np.ones(len(x), bool)
		if self.line.joint is not None:
			keep &= cap_along(self.line.joint, x, y) >= -1e-6
		if self.line.cap is not None and not self.line.open_end:
			keep &= cap_along(self.line.cap, x, y) >= -1e-6
		return keep

	def field(self, x: Points, y: Points, nearest: np.ndarray | None = None) -> Field:
		d, across, nearest, at_end = self.distance(x, y, nearest)
		column = self.line.road_x[nearest]
		if self.line.open_end:
			column = np.where(at_end, across, column)
		dash = self.line.dash_offset()[nearest]
		return Field(d, np.where(across < 0, -1.0, 1.0), across, column, dash, at_end, self.keep(x, y), nearest)

	def outward(self, x: Points, y: Points) -> Points:
		"""The unit gradient of d at tile points (@p x, @p y): the way a kerb there faces."""
		step = GRADIENT_STEP
		dx = self.distance(x + step, y)[0] - self.distance(x - step, y)[0]
		dy = self.distance(x, y + step)[0] - self.distance(x, y - step)[0]
		gradient = np.stack([dx, dy], 1)
		return gradient / np.maximum(np.linalg.norm(gradient, axis=1, keepdims=True), 1e-9)

	def dash_clear(self, x: Points, y: Points, field: Field) -> np.ndarray:
		"""Whether the dash under each point has its centre DASH_CLEAR deep in the band."""
		if not self.line.open_end:
			return np.ones(len(x), bool)
		arc = centreline_arc(self.line)
		rate = np.gradient(self.line.road_x, arc)
		nearest = nearest_indices(np.stack([x, y], 1), self.line.points)
		centre_arc = arc[nearest] - field.dash / np.maximum(np.abs(rate[nearest]), 1e-6)
		centre_x = np.interp(centre_arc, arc, self.line.points[:, 0])
		centre_y = np.interp(centre_arc, arc, self.line.points[:, 1])
		end = END_KERB - cap_along(self.line.cap, centre_x, centre_y)
		return np.maximum(-self.profile.asphalt, end) <= -DASH_CLEAR


def kerb_weight(line: Centreline, x: Points, y: Points) -> Points:
	"""How far a kerb at tile points (@p x, @p y) beside @p line takes the light kerb, by the field's facing there."""
	return lit_weight(Road(line, PROFILES["paved"]).outward(x, y))


def cap_along(cap: tuple[float, float, float, float] | None, x: Points, y: Points) -> Points:
	"""How far tile points (@p x, @p y) lie in from @p cap along its heading, negative past it."""
	assert cap is not None
	cap_x, cap_y, heading_x, heading_y = cap
	return (x - cap_x) * heading_x + (y - cap_y) * heading_y


def centreline_arc(line: Centreline) -> np.ndarray:
	return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(line.points, axis=0), axis=1))])


def paint_points(road: Road, roadside: str, x: Points, y: Points, zoom: int, layer: str, labels: bool = False,
		grain: tuple[Points, Points] | None = None, field: Field | None = None, axis: str = "x",
		weight: Points | None = None, dashes: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray]:
	"""@p road's pixels at flat tile points (@p x, @p y) of its frame, at @p zoom: each pixel's colour, or with
	@p labels its class, and whether @p layer covers it.

	Args:
		road: the road whose field is painted.
		roadside: grass or paved, the stock straight the colours come from.
		x: tile x of each point in the road's frame.
		y: tile y of each point in the road's frame.
		zoom: the sprite's zoom, which sets the kerb grain.
		layer: "road" the asphalt and edge band, "strip" the verge, "kerb" the edge band alone.
		labels: paint road_source's classes instead of colours.
		grain: the receiving tile's own points, which the grain keys on, when they differ from (@p x, @p y).
		field: @p road's field at the points, when the caller already has it.
		axis: the stock straight the source rows come from, "y" for a junction's Y straight.
		weight: each point's light kerb weight, when a junction's field faces its kerbs.
		dashes: which points the dashes cover, when a junction's field hides some.

	Returns:
		The colours and the covered mask, flat.
	"""
	profile = road.profile
	field = field if field is not None else road.field(x, y)
	d = field.d
	grain_x, grain_y = grain if grain is not None else (x, y)
	edge_top = profile.edge_width

	def source(label: int, row: Points) -> np.ndarray:
		return sample_axis(class_fill(roadside, axis, label, labels), axis, field.column, row)

	if layer == "strip":
		on = (d > edge_top) & (d <= edge_top + profile.verge_width) & field.keep
		if not on.any():
			return np.full(len(d), CLEAR, np.uint8), on
		depth = np.clip(profile.asphalt + d, *PAVEMENT_ROWS)
		return source(LABEL_PAVEMENT, 8 + field.side * depth), on
	on = (d <= edge_top) & field.keep
	pixels = source(LABEL_ROAD, 8 + field.side * (profile.asphalt + d))
	if dashes is None:
		dashes = (np.abs(field.across) <= DASH_HALF_WIDTH) & (np.abs(field.dash) <= DASH_LENGTH / 2)
		dashes &= road.dash_clear(x, y, field)
	pixels = np.where(dashes, DASH, pixels)
	if profile.edge == "bare":
		# At 4x a level grass edge row otherwise runs one grey along the run, where stock's breaks every 8 px.
		edge_row = (d > -1) & (d <= 0)
		if not labels:
			pixels = np.where(edge_row, kerb_grain(pixels, grain_x, grain_y, zoom), pixels)
		return pixels, on
	kerb = on & (d > 0)
	if weight is None:
		weight = np.zeros(len(x))
		if kerb.any():
			weight[kerb] = kerb_weight(road.line, x[kerb], y[kerb])
	lit_row = KERB_TARGET if axis == "y" else -KERB_TARGET
	lit_side = source(LABEL_KERB_LIT, np.full(len(x), 8 + lit_row))
	dark_side = source(LABEL_KERB_DARK, np.full(len(x), 8 - lit_row))
	shade = kerb_shade(lit_side, dark_side, weight, labels)
	shade = shade if labels else kerb_grain(shade, grain_x, grain_y, zoom)
	pixels = np.where(kerb, shade, pixels)
	covers = kerb if layer == "kerb" else on
	paved = kerb & (d > KERB_LINE[zoom])
	# A label run keeps the kerb class whole, so the join checks see one kerb width on every sprite.
	if labels or half_piece_sprites.LABELS_EVERYWHERE or not paved.any():
		return pixels, covers
	depth = np.clip(profile.asphalt + d[paved], *PAVEMENT_ROWS)
	pavement = class_fill(roadside, axis, LABEL_PAVEMENT)
	pixels[paved] = sample_axis(pavement, axis, field.column[paved], 8 + field.side[paved] * depth)
	return pixels, covers


def sample_axis(source: np.ndarray, axis: str, along: Points, across: Points) -> np.ndarray:
	"""The stock straight @p source on @p axis at tile point @p along it and @p across it: an X road reads (along,
	across), a Y road (across, along)."""
	if axis == "x":
		return sample_road(source, along, across)
	return sample_road(source, across, np.mod(along, 16))


def paint_road(line: Centreline, roadside: str, name: str, labels: bool = False, strip: bool = False) -> Zoomed:
	"""@p line's road on @p roadside as a flat ground overlay of the tile, offset as a tile's ground sprite, in colours
	or with @p labels in road_source's classes, or with @p strip its paved strip beside the kerbs, which every piece of
	the tile draws under its road. @p name is what an error calls the sprite."""
	labels = labels or half_piece_sprites.LABELS_EVERYWHERE
	road = Road(line, PROFILES[roadside])
	tile_mask = road_source(roadside, "x", labels) != CLEAR
	result: Zoomed = {}
	for zoom in ZOOMS:
		paint_zoom = PAINT_ZOOM[zoom]
		x, y = tile_points(paint_zoom)
		pixels, on = paint_points(road, roadside, x.ravel(), y.ravel(), zoom, "strip" if strip else "road", labels)
		on = on.reshape(x.shape) & scaled(tile_mask, paint_zoom)
		painted = np.where(on, pixels.reshape(x.shape), CLEAR).astype(np.uint8)
		result[zoom] = cropped_zoom(scaled(painted, zoom // paint_zoom), zoom, name)
	return result


def point_asphalt(line: Centreline, x: Points, y: Points) -> np.ndarray:
	"""Which tile points (@p x, @p y) @p line's asphalt covers, d <= 0 inside its clips. The game's table of where
	vehicles drive reads it (half_piece_tables.py)."""
	road = Road(line, PROFILES["paved"])
	flat_x, flat_y = np.ravel(x).astype(float), np.ravel(y).astype(float)
	d = road.distance(flat_x, flat_y)[0]
	return ((d <= 0) & road.keep(flat_x, flat_y)).reshape(np.shape(x))


@cache
def half_piece(track: str, ends: tuple[str, str], roadside: str, labels: bool = False, strip: bool = False) -> Zoomed:
	"""One piece's road on @p roadside with @p ends of the half_piece_curve.py kinds, in colours or road_source's
	@p labels, or with @p strip its paved pavement strip."""
	return paint_road(piece_line(track, ends), roadside, f"{track} {ends}", labels=labels, strip=strip)


def half_pieces(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""One roadside's pieces, or with @p strip their pavement strips: first both ends diagonal in TRACK_UPPER,
	TRACK_LOWER, TRACK_LEFT, TRACK_RIGHT order, then per track in that order its END_COMBOS."""
	run_on = [half_piece(track, ("diagonal", "diagonal"), roadside, strip=strip) for track in TRACKS]
	ends = [half_piece(track, combo, roadside, strip=strip) for track in TRACKS for combo in END_COMBOS]
	return run_on + ends
