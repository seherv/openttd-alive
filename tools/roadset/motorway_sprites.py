# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Cut the motorway's pieces from Gemini's pictures of the sheets motorway_mockup.py sketched.

`uv run motorway_sprites.py` registers each art/motorway/<sheet>/try_<n>.png on its reference.png, takes each piece from
the tile of any sheet where Gemini drew it best and writes art/motorway/cut_<n>/sprites.png, sprites_2x.png,
sprites_4x.png and pieces.json for the picked try CUT. A sheet with fewer tries lends its last, a later sheet gives
the try PICKS names, and a piece in PIECE_PICKS comes from the sheet and try named there. A piece keeps only what
Gemini painted inside its exact shape: dark asphalt, white lines, guardrails, the median's shrubs and a gantry's steel
and signs, mapped to the DOS palette. Grass stays clear, since the engine draws OpenGFX's own grass under the pieces. A
median before a bridge head takes the plain median piece's hedge, and a deck has no holes, since a vehicle under the
bridge would show through. The asphalt and paint take OpenGFX's road speckle and the paint's edges wear as the
crossings' do (junction_sprites.py). The long peel pieces have no Gemini try, so the cut colours them from their
code sketch with the plain straight's asphalt grain. The cut covers 1x and 2x, and 4x is the 2x cut doubled.
"""
import json
import sys
from dataclasses import dataclass
from functools import cache
from pathlib import Path

import numpy as np
from PIL import Image

from bay_sprites import filled
from junction_sprites import GRAIN as OGFX_GRAIN
from junction_sprites import ROAD_GREYS, WEAR, WHITE, edge_of, ground_grain, nearest, ogfx_sprites, palette_rgb, scatter, to_lab
from motorway_tiles import (
	RAIL_BEAM,
	column_beam,
	column_posts,
	dead_end_pieces,
	ART,
	AXIS,
	CANVAS,
	DASH_PERIOD,
	DECK_LIFT,
	GANTRY_CANVAS,
	LANES,
	LATER_SHEETS,
	ORDINARY,
	ROAD_OFFSETS,
	ROAD_SLOPE_OFFSETS,
	ROAD_Y,
	SHEETS,
	TOP,
	Band,
	BendLanes,
	Deck,
	Edge,
	Gantry,
	Lanes,
	Layout,
	LongPeel,
	Piece,
	Pos,
	Rail,
	Ramp,
	canvas_origin,
	draws_pieces,
	gantry_origin,
	gantry_shape,
	ground_points,
	island_box,
	long_peel_pieces,
	long_peel_rails,
	paint,
	piece_slope,
	piece_top,
	shape_mask,
	span_pieces,
	straight_frame,
	tile_pieces,
	without_dead_end,
)

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "industrysets"))
from gemini_cut import GRASS_GREENS  # noqa: E402

# The cut the user picked (DESIGN.md Highways), the only one written.
CUT = 0
# Gemini's island resampled to this many pixels a normal zoom pixel, which every cut zoom divides.
CANON = 4
CUT_ZOOMS = (1, 2)
ZOOMS = (1, 2, 4)
ASPHALT_SLOTS = [*range(1, 10)]
LINE_SLOTS = [12, 13, 14, 15]
RAIL_SLOTS = [*range(7, 16), *range(19, 24)]
SHRUB_SLOTS = [*range(80, 101), 32, 33, 34]
# A gantry's steel shades darker than a rail's, and its signs take the palette's plain blues, clear of company colours.
STEEL_SLOTS = [*range(4, 16), *range(17, 24)]
SIGN_SLOTS = [*range(144, 151)]
# The try of a later sheet each cut takes, picked by eye, and the one its gantries come from: try 1 drew them oversized.
PICKS = {"features_x": 1, "features_y": 1}
# straight_y's first try drew zebra stripes across its ramp mouths, and straight_x's curved its low road end's shoulders
# off as a slip road, so those pieces come from each sheet's clean second try. parting_y, whose spots fit() scores
# best, spiked the shoulder's edge line past two inside corners, so those come from the sheets that round it.
PIECE_PICKS = {
	"edge_y_ne_ramp": ("straight_y", 1),
	"edge_y_sw_ramp": ("straight_y", 1),
	"edge_x_nw_S_loend": ("straight_x", 1),
	"edge_x_se_S_loend": ("straight_x", 1),
	"bend_sesw_inside_S": ("corners", 0),
	"bend_swnw_inside_S": ("parting_x", 0),
}
GANTRY_PICKS = {"features_x": 0, "features_y": 0}
# The later sheets that draw every sloped straight, plain ones too, since the slopes sheet's only try curled a rail.
SLOPE_SHEETS = ("hills_x", "hills_y")
# The asphalt's lightness the cut maps to: the dark motorway's, fading to OpenGFX's country road's.
DARK_LUMA, ORDINARY_LUMA = 46.0, 72.0
# How much of Gemini's grain the asphalt keeps: less under OpenGFX's speckle than in the unweathered cut.
GEMINI_GRAIN, BARE_GRAIN = 0.6, 0.8
# Gemini's own asphalt grain rises about this far above its median at most, so a lighter pixel is a stray line.
STRAY_LIFT = 40.0
# How far from a dip along the tile, and from the near edge across it, Gemini's rounded near edge line reaches.
DIP_REACH = (2.0, 3.0)
# A rail pixel is light and grey. A shrub pixel stands this far from Gemini's grass in Lab.
RAIL_LUMA = 118.0
# The plain pieces' guardrails' middle lightness, which a deck's take.
DECK_RAIL_LUMA = 165.0
RAIL_CHROMA = 40.0
SHRUB_DISTANCE = 9.0
# Under this share of green pixels a median counts as not drawn.
MEDIAN_LEAFY = 0.5
# A paint pixel is at least this light, and grass at least this colourful.
LINE_LUMA = 150.0
GRASS_CHROMA = 22.0
# blue_mask: the border it fits the background to, and how far from that a colour can sit.
BORDER = 24
GROUND_DISTANCE = 26
# The dark asphalt registration reads, and the overlap it needs with the sketch's.
DARK_LIMIT = 78.0
MIN_OVERLAP = 0.8
# The long peels' sketch. Gemini lit the back edges' rails blue-grey and the front edges' lighter. Each rail has a slot
# for its beam, its top and its posts, and the paint has a slot. A plain straight's lift above LIFT_OUTLIER is a stray line.
LONG_RAIL_SLOTS = {"back": (20, 21, 19), "front": (21, 22, 20)}
# The edge lines' slot, the one Gemini gave most of a straight's edge line pixels at normal zoom.
EDGE_LINE_SLOT = 12
LIFT_OUTLIER = 25.0

RGB = np.ndarray
# Where the cut took a piece: the sheet, the try's name and the tile.
Source = tuple[str, str, tuple[int, int]]


@dataclass(frozen=True)
class Placement:
	"""Where a sheet's island lies in its reference picture, and the island's normal zoom size and map origin."""

	box: tuple[int, int, int, int]
	island: tuple[int, int]
	origin: tuple[int, int]


def placement(sheet: str) -> Placement:
	data = json.loads((ART / sheet / "sheet.json").read_text())
	return Placement(tuple(data["box"]), tuple(data["island"]), tuple(data["origin"]))  # type: ignore[arg-type]


def blue_mask(picture: np.ndarray) -> np.ndarray:
	"""The background: colours near a plane fitted to the picture's border, since Gemini's blue is often a soft gradient.

	Only border pixels near the border's median colour fit it, since Gemini sometimes paints land into a border.
	"""
	height, width = picture.shape[:2]
	ys, xs = np.mgrid[0:height, 0:width]
	border = np.zeros((height, width), bool)
	border[:BORDER], border[-BORDER:], border[:, :BORDER], border[:, -BORDER:] = True, True, True, True
	median = np.median(picture[border], 0)
	border &= np.linalg.norm(picture - median, axis=-1) < 3 * GROUND_DISTANCE
	terms = np.stack([np.ones(border.sum()), xs[border], ys[border]], axis=1)
	coefficients, *_ = np.linalg.lstsq(terms, picture[border], rcond=None)
	ground = np.stack([np.ones_like(xs), xs, ys], axis=-1) @ coefficients
	return np.linalg.norm(picture - ground, axis=-1) < GROUND_DISTANCE


def dark_mask(picture: np.ndarray) -> np.ndarray:
	"""The motorway's dark asphalt, which Gemini keeps in place better than the land round it."""
	low, high = picture.min(-1), picture.max(-1)
	return (picture.mean(-1) < DARK_LIMIT) & (high - low < 30) & ~blue_mask(picture)


def register(picture: np.ndarray, reference: np.ndarray, box: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
	"""The box in Gemini's picture holding the reference's island, by where its dark asphalt best overlaps the sketch's.

	Gemini can move or scale the island a little. It redraws the land round the motorway freely and adds roads or
	water, so only the motorway's asphalt counts. The search runs coarse on a picture shrunk 8 times, then fine on one
	shrunk 2 times.
	"""
	left, top, width, height = box
	small = (width // 8, height // 8)
	target = Image.fromarray(dark_mask(reference)[top:top + height, left:left + width].astype(np.uint8) * 255)
	target_small = np.asarray(target.resize(small, Image.Resampling.BOX), float) / 255
	dark = Image.fromarray(dark_mask(picture).astype(np.uint8) * 255)
	shrunk = {factor: dark.resize((dark.width // factor, dark.height // factor), Image.Resampling.BOX) for factor in (8, 2)}

	def box_of(scale: float, dx: int, dy: int) -> tuple[int, int, int, int]:
		w, h = round(width * scale), round(height * scale)
		cx, cy = left + width / 2 + dx, top + height / 2 + dy
		return round(cx - w / 2), round(cy - h / 2), round(cx - w / 2) + w, round(cy - h / 2) + h

	def score(candidate: tuple[int, int, int, int], factor: int) -> float:
		scaled_box = tuple(round(v / factor) for v in candidate)
		crop = np.asarray(shrunk[factor].crop(scaled_box).resize(small, Image.Resampling.BOX), float) / 255
		return float((crop * target_small).sum() / np.sqrt((crop * crop).sum() * (target_small * target_small).sum() + 1e-9))

	reach = 64
	coarse = [(s, dx, dy) for s in np.arange(0.94, 1.061, 0.01) for dx in range(-reach, reach + 1, 8) for dy in range(-reach, reach + 1, 8)]
	scale, dx, dy = max(coarse, key=lambda c: score(box_of(*c), 8))
	fine = [(s, x, y) for s in (scale - 0.005, scale, scale + 0.005) for x in range(dx - 8, dx + 9, 2) for y in range(dy - 8, dy + 9, 2)]
	best = max(fine, key=lambda c: score(box_of(*c), 2))
	match = score(box_of(*best), 2)
	print(f"  scale {best[0]:.3f}, shift {best[1]}, {best[2]}, overlap {match:.3f}")
	if match < MIN_OVERLAP or max(abs(best[1]), abs(best[2])) >= reach:
		raise SystemExit(f"Gemini's motorway moved or rescaled past the search ({best}, overlap {match:.3f})")
	return box_of(*best)


def tries(sheet: str) -> list[Path]:
	return sorted((ART / sheet).glob("try_[0-9]*.png"), key=lambda path: int(path.stem.rsplit("_", 1)[1]))


@cache
def canonical(sheet: str, picture_path: Path) -> np.ndarray:
	"""Gemini's island at CANON pixels a normal zoom pixel."""
	where = placement(sheet)
	reference = Image.open(ART / sheet / "reference.png").convert("RGB")
	picture = Image.open(picture_path).convert("RGB")
	if picture.size != reference.size:
		picture = picture.resize(reference.size, Image.Resampling.LANCZOS)
	box = register(np.asarray(picture).astype(float), np.asarray(reference).astype(float), where.box)
	print(f"{sheet} {picture_path.name}: island at {box}")
	size = (where.island[0] * CANON, where.island[1] * CANON)
	return np.asarray(picture.crop(box).resize(size, Image.Resampling.BOX)).astype(np.float32)


def at_zoom(canon: np.ndarray, zoom: int) -> np.ndarray:
	block = CANON // zoom
	height, width = canon.shape[0] // block, canon.shape[1] // block
	return canon[:height * block, :width * block].reshape(height, block, width, block, 3).mean((1, 3))


def tile_canvas(island: np.ndarray, layout: Layout, origin: tuple[int, int], pos: tuple[int, int], zoom: int) -> np.ndarray:
	"""The island's pixels under one tile's piece canvas at @p zoom."""
	cx, cy = canvas_origin(layout, pos, origin)
	return island[cy * zoom:(cy + CANVAS[1]) * zoom, cx * zoom:(cx + CANVAS[0]) * zoom]


def piece_canvas(island: np.ndarray, layout: Layout, origin: tuple[int, int], pos: Pos, zoom: int, piece: Piece) -> np.ndarray:
	"""The island's pixels under a piece's canvas: a gantry's taller one, a span's deck lifted to the bridge, else the
	tile's own.

	Args:
		island: Gemini's island at @p zoom.
		layout: The sheet's layout.
		origin: The island's top left in normal zoom pixels.
		pos: The tile the piece stands on.
		zoom: The cut zoom.
		piece: The piece whose canvas to take.

	Returns:
		The colours under the canvas, one row per canvas pixel row.
	"""
	if isinstance(piece, Gantry):
		cx, cy = gantry_origin(layout, pos, origin)
		return island[cy * zoom:(cy + GANTRY_CANVAS[1]) * zoom, cx * zoom:(cx + GANTRY_CANVAS[0]) * zoom]
	cx, cy = canvas_origin(layout, pos, origin)
	if isinstance(piece, Deck) and pos in layout.spans:
		cy -= DECK_LIFT
	return island[cy * zoom:(cy + CANVAS[1]) * zoom, cx * zoom:(cx + CANVAS[0]) * zoom]


def moved(values: np.ndarray, rows: int, columns: int) -> np.ndarray:
	"""@p values shifted by @p rows and @p columns, zero where nothing moves in."""
	out = np.zeros_like(values)
	height, width = values.shape
	source = values[max(-rows, 0):height - max(rows, 0), max(-columns, 0):width - max(columns, 0)]
	out[max(rows, 0):height + min(rows, 0), max(columns, 0):width + min(columns, 0)] = source
	return out


@cache
def asphalt_grain(slope: str | None) -> np.ndarray:
	"""OpenGFX's road speckle over a whole ground piece canvas at normal zoom, from the country road sprite for @p slope.

	The country road's grain covers its own strip, and the rest of the canvas repeats it 8 units across either axis,
	whole pixels in the view, so the motorway's wider asphalt takes the same speckle.
	"""
	palette = np.array(palette_rgb())
	x, y, _ = ground_points(1, slope)
	grain = np.zeros((CANVAS[1], CANVAS[0]))
	known = np.zeros(grain.shape, bool)
	roads = [(ROAD_Y + ROAD_SLOPE_OFFSETS[slope], AXIS[slope])] if slope else [(ROAD_Y, "y"), (ROAD_Y + ROAD_OFFSETS[10], "x")]
	for number, axis in roads:
		image, xoffs, yoffs = ogfx_sprites()[number]
		sprite = np.asarray(image)
		base = np.zeros(grain.shape, np.uint8)
		base[TOP + yoffs:TOP + yoffs + sprite.shape[0], 31 + xoffs:31 + xoffs + sprite.shape[1]] = sprite
		_, across = straight_frame(axis, x, y)
		road = (base != 0) & (across >= ORDINARY[0]) & (across < ORDINARY[1])
		values = ground_grain(base, road, palette)
		asphalt = road & np.isin(base, ROAD_GREYS) & (base != WHITE)
		fresh = asphalt & ~known
		grain[fresh] = values[fresh]
		known |= asphalt
	shifts = [(8, 16), (-8, -16), (8, -16), (-8, 16)]
	while not known.all():
		count = known.sum()
		for rows, columns in shifts:
			take = moved(known, rows, columns) & ~known
			grain[take] = moved(grain, rows, columns)[take]
			known |= take
		if known.sum() == count:
			break
	return grain


def grass_colour(island: np.ndarray, layout: Layout, origin: tuple[int, int]) -> np.ndarray:
	"""Gemini's grass: the median colour of the plain tiles, those with no road, at normal zoom."""
	from motorway_tiles import footprint

	samples = []
	for pos, (slope, _) in layout.ground.items():
		if pos in layout.tiles:
			continue
		canvas = tile_canvas(island, layout, origin, pos, 1)
		samples.append(canvas[footprint(1, slope)])
	return np.median(np.concatenate(samples), 0)


def luma(rgb: np.ndarray) -> np.ndarray:
	return rgb.mean(-1)


def dilated(mask: np.ndarray, reach: int) -> np.ndarray:
	"""@p mask grown by @p reach pixels each way."""
	grown = mask.copy()
	height, width = mask.shape
	for dy in range(-reach, reach + 1):
		for dx in range(-reach, reach + 1):
			if dy == dx == 0:
				continue
			shifted = np.zeros_like(mask)
			shifted[max(dy, 0):height + min(dy, 0), max(dx, 0):width + min(dx, 0)] = mask[max(-dy, 0):height - max(dy, 0), max(-dx, 0):width - max(dx, 0)]
			grown |= shifted
	return grown


def cut_gantry(piece: Gantry, colours: np.ndarray, zoom: int, palette: np.ndarray) -> np.ndarray:
	"""One gantry part from Gemini's colours, kept to its exact shape: blue as sign, a front sign's white as its arrow
	and border, the rest as steel.

	Args:
		piece: The gantry part.
		colours: Gemini's colours under the gantry canvas at @p zoom.
		zoom: The cut zoom.
		palette: The DOS palette's colours.

	Returns:
		The part's palette indices over its canvas.
	"""
	shape = gantry_shape(piece, zoom)
	indices = np.zeros(shape.mask.shape, np.uint8)
	signs = shape_mask(zoom, [polygon for kind, polygon in shape.polygons if kind == "sign"], [], GANTRY_CANVAS) & shape.mask
	red, green, blue = colours[..., 0], colours[..., 1], colours[..., 2]
	bluish = shape.mask & (blue > red + 30) & (blue > green + 10)
	white = signs & ~bluish & (luma(colours) >= LINE_LUMA)
	steel = shape.mask & ~bluish & ~white
	for where, slots in ((bluish, SIGN_SLOTS), (white, LINE_SLOTS), (steel, STEEL_SLOTS)):
		if where.any():
			indices[where] = nearest(colours[where], palette, slots)
	return indices


def cut_piece(piece: Piece, colours: np.ndarray, zoom: int, palette: np.ndarray, grass: np.ndarray, weathered: bool = True) -> np.ndarray:
	"""One piece at @p zoom as palette indices over its canvas, from Gemini's @p colours under that canvas.

	The piece's shape bounds what it takes, and Gemini's colours say what each pixel is, since Gemini moves a rail or
	the median's edge by up to a unit: light grey near a sketched rail is guardrail (a long edge draws its rails and
	edge line from the sketch instead), the median keeps Gemini's grass and shrubs, other grass stays clear for
	OpenGFX's, white on the sketch's asphalt is paint and the rest of it is asphalt, lightened or darkened as a whole to
	the motorway's dark and the ordinary road's grey where it fades. When @p weathered, both take OpenGFX's road speckle
	and the paint's edge pixels above normal zoom wear to asphalt.
	"""
	if isinstance(piece, Gantry):
		return cut_gantry(piece, colours, zoom, palette)
	keep = GEMINI_GRAIN if weathered else BARE_GRAIN
	shape = paint(piece, zoom)
	under = np.zeros(shape.region.shape, bool)
	gemini_rail = np.zeros(shape.region.shape, bool)
	reach = zoom
	rail_zone = dilated(shape.rail_mask, reach)
	region = shape.region | rail_zone
	indices = np.zeros(region.shape, np.uint8)
	red, green, blue = colours[..., 0], colours[..., 1], colours[..., 2]
	light = luma(colours)
	chroma = colours.max(-1) - colours.min(-1)
	greenish = (green > red + 6) & (green > blue + 6) & (chroma > GRASS_CHROMA)
	rail = region & rail_zone & (light > RAIL_LUMA) & (chroma < RAIL_CHROMA) & ~greenish & ~shape.lines
	if isinstance(piece, (Ramp, Deck)):
		# Gemini paints the bridge's own railing over a deck's guardrails, so the deck keeps the sketch's, toned as rails.
		region = shape.region
		rail = shape.rail_mask
		if rail.any():
			grey = DECK_RAIL_LUMA + (light[rail] - np.median(light[rail])) * keep
			indices[rail] = nearest(np.repeat(np.clip(grey, 0, 255)[:, None], 3, 1), palette, RAIL_SLOTS)
	elif isinstance(piece, Edge):
		gemini_rail = rail
		rail, under = sketched_rails(piece, zoom, indices)
		# Grass shows under a beam only in columns where it stands at the asphalt's edge, so a bridge's rail standing
		# inside the asphalt keeps the asphalt and line under it whole.
		at_edge = (under & ~shape.asphalt).any(0)
		under &= at_edge[None, :] & ~shape.lines
	elif rail.any():
		indices[rail] = nearest(colours[rail], palette, RAIL_SLOTS)
	# The median keeps only Gemini's shrubs, so the tile's own ground shows round them as it does past a piece's rail.
	# Gemini's own rail beside an edge's sketched one stays out, since it reads as a grey shrub.
	median = shape.shrub_mask & region & ~rail & ~gemini_rail & ~shape.asphalt
	leafy = (green > red) & (green > blue)
	if median.any() and leafy[median].mean() < MEDIAN_LEAFY:
		# Gemini paved or railed this median over, so it keeps only what green it drew and OpenGFX's grass shows.
		median &= leafy
		print(f"  {piece.name()} {zoom}x: Gemini drew no median, so OpenGFX's grass shows there")
	if median.any():
		indices[median] = nearest(colours[median], palette, GRASS_GREENS)
	# Asphalt and paint keep to the sketch's asphalt, so a road Gemini added beside it never comes along.
	ground = shape.asphalt & ~rail & ~under
	# Gemini's lines wander as its rails do, so a plain straight draws the sketch's lines in one slot and paves its own.
	# A long peel's lines keep the plain straight's raster and slot, so the two meet with no seam.
	code_lines = isinstance(piece, (Edge, Lanes, LongPeel))
	paint_zone = dilated(shape.lines, reach) if isinstance(piece, BendLanes) else ground
	white = ground & paint_zone & (light >= LINE_LUMA)
	stray = np.zeros(white.shape, bool)
	if code_lines:
		stray = (dilated(white, reach) & ~shape.lines) | gemini_rail
		white = ground & shape.lines
	grain = np.zeros(white.shape)
	if weathered:
		grain = np.repeat(np.repeat(asphalt_grain(piece_slope(piece)), zoom, 0), zoom, 1) * OGFX_GRAIN
		if zoom > 1 and not code_lines:
			white &= ~(edge_of(white) & (scatter(white.shape) < WEAR))
	asphalt = ground & ~white
	if asphalt.any():
		target = DARK_LUMA + (ORDINARY_LUMA - DARK_LUMA) * shape.tone
		offset = np.median(target[asphalt] - light[asphalt])
		lift = light + offset - target
		lift[asphalt & (dip_corner(piece, zoom) | stray) & (lift > STRAY_LIFT)] = 0
		if isinstance(piece, (Edge, Lanes)):
			# Gemini's dashes run wider than the code's, so a pixel by a dash takes the asphalt half a period along, in the gap.
			gap_shift = along_shift(piece, zoom, DASH_PERIOD / 2)
			lift = borrowed(lift, asphalt & stray, asphalt & ~stray, gap_shift)
		grey = target[asphalt] + lift[asphalt] * keep + grain[asphalt]
		indices[asphalt] = nearest(np.repeat(np.clip(grey, 0, 255)[:, None], 3, 1), palette, ASPHALT_SLOTS)
	if code_lines:
		indices[white] = EDGE_LINE_SLOT
	elif white.any():
		speckled = np.clip(colours[white] + grain[white][:, None], 0, 255)
		indices[white] = nearest(speckled, palette, LINE_SLOTS)
	if isinstance(piece, (Ramp, Deck)):
		indices = without_holes(indices)
	return indices


def sketched_rails(piece: Edge, zoom: int, indices: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""Paints a straight edge's rails from its sketch into @p indices. Gives their pixels, and on a front edge the
	ground between each beam and its foot. Gemini's rail wanders by a pixel along a tile, so a rail cut from it stepped
	at every tile join. Asphalt seen under a front beam broke it into a stitch on a slope, so that ground stays grass."""
	drawn = np.zeros(indices.shape, bool)
	under = np.zeros(indices.shape, bool)
	edge_front = piece.edge in ("se", "sw")
	rails = paint(piece, zoom).rails
	# The edge's own rails first, then a dead end's rail in its own facing's slots over them at the corner.
	for front in (edge_front, not edge_front):
		facing = [rail for rail in rails if (edge_front if rail.front is None else rail.front) == front]
		beam = np.zeros(indices.shape, bool)
		post = np.zeros(indices.shape, bool)
		for rail in facing:
			beam |= column_beam(rail, zoom, indices.shape)
			post |= column_posts(rail, zoom, indices.shape)
			if front:
				under |= column_beam(run_on(rail, piece), zoom, indices.shape, (0.0, RAIL_BEAM[0]))
		post &= ~beam
		beam_slot, top_slot, post_slot = LONG_RAIL_SLOTS["front" if front else "back"]
		indices[post] = post_slot
		indices[beam] = beam_slot
		indices[beam & ~moved(beam, 1, 0)] = top_slot
		drawn |= beam | post
	return drawn, under & ~drawn


def run_on(rail: Rail, piece: Edge) -> Rail:
	"""@p rail one unit longer past each end on a plain tile edge, along its end segment. A column by the far edge holds
	this tile's ground below the next tile's rail, which the next tile's clear pixels cannot clear."""
	along = 0 if piece.axis == "x" else 1
	points, shares = list(rail.points), list(rail.shares)
	if len(points) < 2:
		return rail
	for end, inner, at in ((0, 1, 0), (-1, -2, len(points))):
		tip = np.array(points[end])
		feature = piece.band.low if tip[along] < 8 else piece.band.high
		if feature is not None or min(abs(tip[along]), abs(tip[along] - 16)) > 1e-6:
			continue
		step = tip - np.array(points[inner])
		points.insert(at, tuple((tip + step / np.hypot(step[0], step[1])).tolist()))
		shares.insert(at, shares[end])
	return Rail(points, shares, [])


def along_shift(piece: Edge | Lanes, zoom: int, units: float) -> tuple[int, int]:
	"""The rows and columns that move a straight piece's canvas pixel @p units along its axis at the same across."""
	x, y, _ = ground_points(zoom, piece_slope(piece))
	along, across = straight_frame(piece.axis, x, y)
	row, column = x.shape[0] // 2, x.shape[1] // 2
	steps = np.array([
		[along[row + 1, column] - along[row, column], along[row, column + 1] - along[row, column]],
		[across[row + 1, column] - across[row, column], across[row, column + 1] - across[row, column]],
	])
	rows, columns = np.linalg.solve(steps, [units, 0.0])
	return round(float(rows)), round(float(columns))


def borrowed(values: np.ndarray, wanted: np.ndarray, clean: np.ndarray, shift: tuple[int, int]) -> np.ndarray:
	"""@p values where each @p wanted pixel takes the value of the @p clean pixel @p shift away, else of the one the
	other way."""
	out = values.copy()
	left = wanted.copy()
	for rows, columns in (shift, (-shift[0], -shift[1])):
		source_values, source_clean = moved(values, -rows, -columns), moved(clean, -rows, -columns)
		take = left & source_clean
		out[take] = source_values[take]
		left &= ~take
	return out


def dip_corner(piece: Piece, zoom: int) -> np.ndarray:
	"""Where Gemini rounds the near edge line's bend at a dip onto a lanes piece: the near corner at the foot of a slope
	tilting toward the camera, unless a bridge stands there. On the other slopes that corner holds the near edge line
	the guardrail hides on the edge piece."""
	nowhere = np.zeros((CANVAS[1] * zoom, CANVAS[0] * zoom), bool)
	if not isinstance(piece, Lanes) or piece.slope not in ("ne", "nw") or piece.bridge_high:
		return nowhere
	x, y, _ = ground_points(zoom, piece.slope)
	along, across = straight_frame(piece.axis, x, y)
	return (along > 16 - DIP_REACH[0]) & (across > LANES[1] - DIP_REACH[1])


def without_holes(indices: np.ndarray) -> np.ndarray:
	"""@p indices, where each clear pixel the drawn ones enclose takes a drawn neighbour's colour, row before column."""
	out = indices.copy()
	holes = filled(out != 0) & (out == 0)
	while holes.any():
		for rows, columns in ((0, 1), (0, -1), (1, 0), (-1, 0)):
			source = np.roll(out, (rows, columns), (0, 1))
			take = holes & (source != 0)
			out[take] = source[take]
			holes &= ~take
	return out


def median_pixels(piece: Piece, indices: np.ndarray, zoom: int) -> np.ndarray:
	"""Where a median band's cut shows its median: hedge or clear pixels in its shrub zone, rails and asphalt left out."""
	shape = paint(piece, zoom)
	zone = dilated(shape.shrub_zone, zoom) & shape.region & ~shape.asphalt
	return zone & ((indices == 0) | np.isin(indices, SHRUB_SLOTS))


def plain_median(piece: Piece) -> Piece | None:
	"""The plain median piece a median band before a bridge borrows its hedge from, or None for any other piece. Gemini
	drew the Y axis's as flat grass, and the hedge beside a bridge head matches the plain tiles' on both axes."""
	if not isinstance(piece, Edge) or piece.band.kind != "M" or "bridge" not in (piece.band.low, piece.band.high):
		return None
	return Edge(piece.axis, piece.slope, piece.edge, Band("M"))


def fit(piece: Piece, colours: np.ndarray, grass: np.ndarray) -> float:
	"""How well Gemini drew a piece at normal zoom: its asphalt grey and dark, its rails light, its shrubs unlike
	from the grass, and the grass beside it green.

	Gemini sometimes adds a ramp or a road beside a carriageway, so the cut takes each piece from its best drawn tile.
	A sheet draws each gantry part once, so it has no rival to beat.
	"""
	if isinstance(piece, Gantry):
		return 0.0
	shape = paint(piece, 1)
	chroma = colours.max(-1) - colours.min(-1)
	grey = (chroma < 30) & (luma(colours) < 120)
	score = float(grey[shape.asphalt].mean())
	if shape.rail_mask.any():
		steel = dilated((luma(colours) > RAIL_LUMA) & (chroma < RAIL_CHROMA), 1)
		score += float(steel[shape.rail_mask].mean())
	beside = shape.region & ~shape.asphalt & ~dilated(shape.rail_mask, 1)
	if beside.any():
		green = (colours[..., 1] > colours[..., 0] + 6) & (colours[..., 1] > colours[..., 2] + 6)
		score += float(green[beside].mean())
	if shape.shrub_mask.any():
		distance = np.sqrt(((to_lab(colours[shape.shrub_mask]) - to_lab(grass[None, :])) ** 2).sum(-1))
		score += float((distance > SHRUB_DISTANCE).mean())
	return score


Island = tuple[Layout, tuple[int, int], np.ndarray, np.ndarray]


def sheet_try(sheet: str, n: int, gantry: bool = False) -> Path:
	"""The Gemini try a cut takes of a sheet: try n or the sheet's last, or for a later sheet the try picked by eye.

	Args:
		sheet: The sheet's name.
		n: The cut's number.
		gantry: Whether the try is for the sheet's gantries, which a later sheet can pick apart.

	Returns:
		The try's picture.
	"""
	paths = tries(sheet)
	if not paths:
		raise SystemExit(f"{sheet} has no try yet")
	if sheet in LATER_SHEETS:
		picks = GANTRY_PICKS if gantry else PICKS
		return paths[min(picks.get(sheet, 0), len(paths) - 1)]
	return paths[min(n, len(paths) - 1)]


def is_sloped(piece: Piece) -> bool:
	return isinstance(piece, (Lanes, Edge)) and piece.slope is not None


def under_gantry(layout: Layout, pos: Pos) -> bool:
	"""Whether a gantry stands on the tile at @p pos or rises over it from a tile in front."""
	x, y = pos
	return any(spot in layout.waypoints for spot in ((x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1)))


def sheet_spots(layout: Layout) -> list[tuple[Pos, Piece]]:
	"""Every tile and piece a sheet draws that the cut can take, leaving out the ground a gantry hides."""
	spots: list[tuple[Pos, Piece]] = []
	for pos in sorted(pos for pos in layout.tiles if draws_pieces(layout, pos)):
		for piece in tile_pieces(layout, pos):
			if isinstance(piece, Gantry) or not under_gantry(layout, pos):
				spots.append((pos, piece))
	spots += sorted(span_pieces(layout).items())
	return spots


def shipped_lift(lanes: np.ndarray, zoom: int) -> np.ndarray:
	"""The lift cut_piece gave a plain straight's @p lanes, cut at @p zoom, at each canvas pixel, so a piece cut with it
	shows the same texture. Lines and the bands borrow from 8 units along or across, since Gemini drew the shoulders
	lighter than the lanes, which a slip's middle shows as a stripe."""
	palette = np.array(palette_rgb(), float)
	grain = np.repeat(np.repeat(asphalt_grain(None), zoom, 0), zoom, 1) * OGFX_GRAIN
	lift = (palette[lanes].mean(-1) - DARK_LUMA - grain) / GEMINI_GRAIN
	# The cut gave the lines' worn edges and halos light asphalt slots, which ghost a line down a slip.
	halo = dilated(np.isin(lanes, LINE_SLOTS), zoom) | (lift > LIFT_OUTLIER)
	known = np.isin(lanes, ASPHALT_SLOTS) & ~halo
	lift = np.where(known, lift, 0.0)
	shifts = [(8 * zoom, 16 * zoom), (-8 * zoom, -16 * zoom), (8 * zoom, -16 * zoom), (-8 * zoom, 16 * zoom)]
	while not known.all():
		count = known.sum()
		for rows, columns in shifts:
			take = moved(known, rows, columns) & ~known
			lift[take] = moved(lift, rows, columns)[take]
			known |= take
		if known.sum() == count:
			break
	return lift


def long_peel_colours(piece: LongPeel, zoom: int, lift: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""The code sketch's colours under a long peel piece for cut_piece: asphalt at its tone with a plain straight's
	@p lift, white paint, and each rail's beam, top and posts in the slots Gemini gave the plain rails on that edge."""
	shape = paint(piece, zoom)
	target = DARK_LUMA + (ORDINARY_LUMA - DARK_LUMA) * shape.tone
	# Kept below RAIL_LUMA, so asphalt beside a rail never reads as rail.
	grey = np.clip(target + lift, 0, 110)
	colours = np.repeat(grey[..., None], 3, -1)
	colours[shape.lines] = palette[EDGE_LINE_SLOT]
	for rail, edge in long_peel_rails(piece):
		beam_slot, top_slot, post_slot = LONG_RAIL_SLOTS["back" if edge in ("nw", "ne") else "front"]
		beam = column_beam(rail, zoom, shape.region.shape)
		post = column_posts(rail, zoom, shape.region.shape) & ~beam
		colours[post] = palette[post_slot]
		colours[beam] = palette[beam_slot]
		colours[beam & ~moved(beam, 1, 0)] = palette[top_slot]
	return colours


@cache
def country_road(axis: str, zoom: int) -> np.ndarray:
	"""OpenGFX's flat country road along @p axis as palette indices over a piece canvas, scaled up as the game scales
	it, which is the road the next tile draws after a road slip. Each centre dash and its light halo take the asphalt
	from the gap between dashes, since a one-way slip has no centre line."""
	number = ROAD_Y if axis == "y" else ROAD_Y + ROAD_OFFSETS[10]
	image, xoffs, yoffs = ogfx_sprites()[number]
	sprite = np.asarray(image)
	canvas = np.zeros((CANVAS[1], CANVAS[0]), np.uint8)
	canvas[TOP + yoffs:TOP + yoffs + sprite.shape[0], 31 + xoffs:31 + xoffs + sprite.shape[1]] = sprite
	dash = dilated(canvas == WHITE, 1)
	columns = 2 * DASH_PERIOD if axis == "y" else -2 * DASH_PERIOD
	for sign in (1, -1):
		rows_along, columns_along = int(sign * DASH_PERIOD / 2), int(sign * columns / 2)
		gap = dash & ~moved(dash, rows_along, columns_along)
		canvas[gap] = moved(canvas, rows_along, columns_along)[gap]
		dash &= ~gap
	return np.repeat(np.repeat(canvas, zoom, 0), zoom, 1)


def road_handover(piece: LongPeel, indices: np.ndarray, zoom: int, palette: np.ndarray) -> np.ndarray:
	"""A road slip's fade tile whose far end matches OpenGFX's country road pixel for pixel, so the road tile after it
	meets the same asphalt grain and ragged verge. A pixel blends its grey toward the road's, or takes the road's
	verge or asphalt pixel outright with the fade's chance."""
	shape = paint(piece, zoom)
	fade = np.where(shape.region & ~shape.lines & ~dilated(shape.rail_mask, zoom), shape.tone, 0.0)
	if not fade.any():
		return indices
	road = country_road(AXIS[piece.out], zoom)
	greys = palette.mean(-1)
	road_asphalt = np.isin(road, ROAD_GREYS) & (road != WHITE)
	ours = fade > 0
	blend = ours & shape.asphalt & road_asphalt
	blended = greys[indices[blend]] * (1 - fade[blend]) + greys[road[blend]] * fade[blend]
	result = indices.copy()
	result[blend] = nearest(np.repeat(blended[:, None], 3, 1), palette, ASPHALT_SLOTS)
	# The road's verge inside the fade's asphalt, and its asphalt just past the fade's edge, drawn over the fade's grass ground.
	verge = shape.asphalt & ~road_asphalt & (road != 0) & (road != WHITE)
	edge = ~shape.asphalt & road_asphalt
	taken = ours & (verge | edge) & (scatter(fade.shape) < fade)
	result[taken] = road[taken]
	return result


def long_peel_cuts(pieces: dict[Piece, dict[int, np.ndarray]], weathered: bool) -> dict[Piece, dict[int, np.ndarray]]:
	"""Every long peel piece at each cut zoom from its code sketch, since no Gemini sheet draws them, with the texture
	of the plain straight lanes in @p pieces."""
	palette = np.array(palette_rgb(), float)
	no_grass = np.zeros(3)
	lifts = {(axis, zoom): shipped_lift(pieces[Lanes(axis)][zoom], zoom) for axis in ("x", "y") for zoom in CUT_ZOOMS}
	cuts: dict[Piece, dict[int, np.ndarray]] = {}
	for piece in long_peel_pieces():
		lifted = {zoom: long_peel_colours(piece, zoom, lifts[(AXIS[piece.out], zoom)], palette) for zoom in CUT_ZOOMS}
		cut_zooms = {zoom: cut_piece(piece, lifted[zoom], zoom, palette, no_grass, weathered) for zoom in CUT_ZOOMS}
		cuts[piece] = {zoom: road_handover(piece, indices, zoom, palette) for zoom, indices in cut_zooms.items()}
	return cuts


def cut(n: int, weathered: bool = True) -> tuple[dict[Piece, dict[int, np.ndarray]], dict[Piece, Source]]:
	"""Every piece at each zoom from the try sheet_try picks of each sheet for cut @p n, and where each came from. A later
	sheet gives only the pieces no first sheet draws, so the picked cut keeps its pieces, every sloped straight comes from
	SLOPE_SHEETS and a PIECE_PICKS piece from its own try."""
	palette = np.array(palette_rgb())
	islands: dict[str, Island] = {}
	gantry_canons: dict[str, np.ndarray] = {}
	candidates: dict[Piece, list[tuple[str, tuple[int, int]]]] = {}
	first_drawn: set[Piece] = set()
	picked: dict[Piece, np.ndarray] = {}
	picked_tries: dict[Piece, Path] = {}
	for sheet, make in SHEETS.items():
		canon = canonical(sheet, sheet_try(sheet, n))
		layout = make()
		box = island_box(layout)
		origin = box[:2]
		where = placement(sheet)
		if where.origin != origin or where.island != (box[2] - box[0], box[3] - box[1]):
			raise SystemExit(f"{sheet}'s layout changed since its reference was drawn, so its tries no longer fit it")
		islands[sheet] = (layout, origin, canon, grass_colour(at_zoom(canon, 1), layout, origin))
		gantry_canons[sheet] = canonical(sheet, sheet_try(sheet, n, gantry=True))
		for pos, piece in sheet_spots(layout):
			if is_sloped(piece) != (sheet in SLOPE_SHEETS):
				continue
			if sheet in LATER_SHEETS and piece in first_drawn:
				continue
			pick = PIECE_PICKS.get(piece.name())
			if pick and pick[0] != sheet:
				continue
			if pick:
				pick_paths = tries(sheet)
				if pick[1] >= len(pick_paths):
					raise SystemExit(f"PIECE_PICKS wants {sheet} try {pick[1]} for {piece.name()}, which has no such try")
				picked_tries[piece] = pick_paths[pick[1]]
				picked[piece] = canonical(sheet, pick_paths[pick[1]])
			if sheet not in LATER_SHEETS:
				first_drawn.add(piece)
			candidates.setdefault(piece, []).append((sheet, pos))
	small = {sheet: at_zoom(canon, 1) for sheet, (_, _, canon, _) in islands.items()}

	def canon_of(sheet: str, piece: Piece) -> np.ndarray:
		if piece in picked:
			return picked[piece]
		return gantry_canons[sheet] if isinstance(piece, Gantry) else islands[sheet][2]

	def score(piece: Piece, where: tuple[str, tuple[int, int]]) -> float:
		sheet, pos = where
		layout, origin, _, grass = islands[sheet]
		island = at_zoom(picked[piece], 1) if piece in picked else small[sheet]
		return fit(piece, piece_canvas(island, layout, origin, pos, 1, piece), grass)

	def try_of(sheet: str, piece: Piece) -> Path:
		if piece in picked_tries:
			return picked_tries[piece]
		return sheet_try(sheet, n, gantry=isinstance(piece, Gantry))

	pieces: dict[Piece, dict[int, np.ndarray]] = {}
	sources: dict[Piece, Source] = {}
	for piece, spots in candidates.items():
		sheet, pos = max(spots, key=lambda where: score(piece, where))
		layout, origin, _, grass = islands[sheet]
		canon = canon_of(sheet, piece)
		cuts = {}
		for zoom in CUT_ZOOMS:
			colours = piece_canvas(at_zoom(canon, zoom), layout, origin, pos, zoom, piece)
			cuts[zoom] = cut_piece(piece, colours, zoom, palette, grass, weathered)
		pieces[piece] = cuts
		sources[piece] = (sheet, try_of(sheet, piece).stem, pos)
	for piece in dead_end_pieces():
		# A dead end is the art of the piece without it, cut to the dead end's shape. tile_pieces never picks a piece no
		# sheet draws, so the engine never picks its dead end either.
		plain = without_dead_end(piece)
		if plain not in sources:
			continue
		sheet, _, pos = sources[plain]
		layout, origin, _, grass = islands[sheet]
		canon = canon_of(sheet, plain)
		cuts = {}
		for zoom in CUT_ZOOMS:
			colours = piece_canvas(at_zoom(canon, zoom), layout, origin, pos, zoom, piece)
			cuts[zoom] = cut_piece(piece, colours, zoom, palette, grass, weathered)
		pieces[piece] = cuts
		sources[piece] = sources[plain]
	for piece, cuts in pieces.items():
		plain = plain_median(piece)
		for zoom in CUT_ZOOMS:
			if plain is None or plain not in pieces:
				continue
			hedge = pieces[plain][zoom]
			gap = median_pixels(piece, cuts[zoom], zoom) & np.isin(hedge, SHRUB_SLOTS)
			cuts[zoom] = np.where(gap, hedge, cuts[zoom])
	for piece, cuts in long_peel_cuts(pieces, weathered).items():
		pieces[piece] = cuts
		sources[piece] = ("long_peel_paint", "sketch", (0, 0))
	for cuts in pieces.values():
		cuts[4] = np.repeat(np.repeat(cuts[2], 2, 0), 2, 1)
	return pieces, sources


def cropped(piece: Piece, indices: np.ndarray, zoom: int) -> tuple[Image.Image, tuple[int, int, int, int]]:
	"""A cut piece's sprite cropped to what it draws, and the crop's box in its canvas."""
	image = Image.fromarray(indices, "P")
	box = image.getbbox()
	if box is None:
		raise SystemExit(f"{piece.name()} cut empty at {zoom}x")
	return image.crop(box), box


def as_sprites(pieces: dict[Piece, dict[int, np.ndarray]]) -> dict[str, dict[int, tuple[Image.Image, int, int]]]:
	"""Cut pieces as load_cut gives a written cut's: each zoom's sprite and its offsets from the tile's top corner."""
	sprites: dict[str, dict[int, tuple[Image.Image, int, int]]] = {}
	for piece, zooms in pieces.items():
		for zoom, indices in zooms.items():
			crop, box = cropped(piece, indices, zoom)
			sprites.setdefault(piece.name(), {})[zoom] = (crop, -31 * zoom + box[0], -piece_top(piece) * zoom + box[1])
	return sprites


def write_sheets(n: int, pieces: dict[Piece, dict[int, np.ndarray]], sources: dict[Piece, Source]) -> None:
	"""Packs every piece, cropped, into one sheet a zoom, and writes each one's place and offsets to pieces.json.

	Offsets count from the tile's top corner, as OpenGFX's ground sprites at (-31, 0) do.
	"""
	folder = ART / f"cut_{n}"
	folder.mkdir(exist_ok=True)
	flat_palette = [value for colour in palette_rgb() for value in colour]
	index: dict[str, dict[str, list[int]]] = {}
	ordered = sorted(pieces, key=lambda piece: piece.name())
	for zoom in ZOOMS:
		gap = 2 * zoom
		row_width = 16 * 64 * zoom // 2
		placed = []
		x = y = gap
		row_height = 0
		for piece in ordered:
			crop, box = cropped(piece, pieces[piece][zoom], zoom)
			if x + crop.width + gap > row_width:
				x, y = gap, y + row_height + gap
				row_height = 0
			placed.append((piece, crop, x, y, box))
			x += crop.width + gap
			row_height = max(row_height, crop.height)
		sheet = Image.new("P", (row_width, y + row_height + gap), 0)
		sheet.putpalette(flat_palette)
		for piece, crop, px, py, box in placed:
			sheet.paste(crop, (px, py))
			index.setdefault(piece.name(), {})[f"{zoom}x"] = [px, py, crop.width, crop.height, -31 * zoom + box[0], -piece_top(piece) * zoom + box[1]]
		sheet.save(folder / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"))
	ordered_sources = sorted(sources.items(), key=lambda item: item[0].name())
	where = {piece.name(): [sheet, try_name, list(pos)] for piece, (sheet, try_name, pos) in ordered_sources}
	(folder / "pieces.json").write_text(json.dumps({"pieces": index, "sources": where}, indent=1) + "\n")


@cache
def load_cut(n: int) -> dict[str, dict[int, tuple[Image.Image, int, int]]]:
	"""A written cut's pieces by name: each zoom's sprite and its offsets from the tile's top corner."""
	folder = ART / f"cut_{n}"
	data = json.loads((folder / "pieces.json").read_text())
	sheets = {zoom: Image.open(folder / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png")) for zoom in ZOOMS}
	result: dict[str, dict[int, tuple[Image.Image, int, int]]] = {}
	for name, zooms in data["pieces"].items():
		for key, (x, y, w, h, xoffs, yoffs) in zooms.items():
			zoom = int(key[:-1])
			result.setdefault(name, {})[zoom] = (sheets[zoom].crop((x, y, x + w, y + h)), xoffs, yoffs)
	return result


def main() -> None:
	write_sheets(CUT, *cut(CUT))
	print(f"cut_{CUT} written")


if __name__ == "__main__":
	main()
