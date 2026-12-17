"""The crosswalks round a junction on a diagonal road (DESIGN.md Diagonal roads, step 5d), off the junction tile's own
straight, whose crosswalk is the stock T's.

Each lies just past the corners beside its arm, where the fillets end: 4.36 units from the joint past a 135 degree corner,
6 past a right angle, 13.27 past a 45 degree corner, which is 1.96 units into the piece beyond a mixed tile's. A
straight's is the stock zebra moved there (junction_sprites.crosswalk_overlay). A piece's is drawn on the pixel grid in
code, never turned from the stock sprite: the stock's six bars in whole pixels across the road, as wide and as far
apart as the stock's, 3 units deep along it, in the stock zebra's light grey with its share of white grain. Between the
bars, and one pixel either side of them, it paints the asphalt over the centre dash, as the stock zebra has no
dash, and wipes whole any run dash that would be cut. A piece crosswalk crosses its tile's edge at 45 degrees, so the
part past the edge is a spill the tile across that edge draws, each part clipped to its tile's ground (tile_inside). The
4x sprite is the 2x one doubled, as all road paint.
light_sprites.py appends piece_crosswalks() after the open ends, SPR_ROAD_PIECE_CROSSWALKS:
per ground, paved then grass, the 4 straights by arm in DiagDirection order, then 8 pieces each across a mixed tile's
joint, beyond its piece and on a V, per track from TRACK_UPPER by the arm's end of the piece, then the 24 pieces' spills
in the same order (PieceCrosswalkSprite in road_cmd.cpp).
bent_straight_crosswalks() is the stock one on a plain straight a mixed tile's piece bends into, past the bend, per ground
and arm: SPR_ROAD_BENT_STRAIGHT_CROSSWALKS, which a zebra there draws too. Its wipe also takes the bent half's dashes.
"""
import numpy as np
from PIL import Image

from diagonal_junctions import RADII
from half_piece_curve import BEND_REACH, EDGE_MIDPOINTS, EDGE_NEIGHBOUR, EDGE_PIECES, PIECE_EDGES
from half_piece_sprites import BAND_HALF_WIDTH, CLEAR, DASH_SCREEN_PERIOD, DASH_SCREEN_PHASE, TRACKS, Zoomed, screen_run
from road_bends import BEND_CASES, bend_surface
from junction_sprites import (CANON, CROSSWALK_DEPTH, GROUNDS, NEIGHBOURS, ROAD_GREYS, WHITE, crosswalk_overlay, lane_dashes, ogfx_sprites, on_road,
	scaled, tile_points)

# Where the 135 degree corner's fillet (RADII) ends along a straight from the joint: its centre lies the band's half
# width plus the radius off both centrelines.
FILLET_135_END = float((BAND_HALF_WIDTH + RADII[135]) * (np.sqrt(2) - 1))
# Each arm in DiagDirection order: the straight's axis and where its crosswalk starts along x or y, the first whole 1x
# pixel (half a unit) past the fillet in from a joint at that edge.
STRAIGHT_START = float(np.ceil(FILLET_135_END * 2) / 2)
STRAIGHT_ARMS = (("x", STRAIGHT_START), ("y", 16.0 - STRAIGHT_START - CROSSWALK_DEPTH), ("x", 16.0 - STRAIGHT_START - CROSSWALK_DEPTH), ("y", STRAIGHT_START))
# Each arm in DiagDirection order: the straight's axis and where its crosswalk starts along x or y on a plain straight a
# mixed tile's piece at that edge bends into, the first step crosswalk_overlay takes past BEND_REACH, where the bend's
# spread ends (DESIGN.md Diagonal roads).
BENT_START = float(np.ceil(BEND_REACH * CANON) / CANON)
BENT_ARMS = (("x", BENT_START), ("y", 16.0 - BENT_START - CROSSWALK_DEPTH), ("x", 16.0 - BENT_START - CROSSWALK_DEPTH), ("y", BENT_START))
# Where a piece's crosswalk starts along its chord from the edge it is measured from, by spot: from the joint across a
# mixed tile, from the arm beyond a mixed tile's piece, and from the joint on a V.
PIECE_STARTS = {"joint": 4.36, "beyond": 13.27 - 8.0 * np.sqrt(2), "v": 6.0}
BARS = 6
# The pieces that run across the screen; the others run up it. Across and along the road a unit spans this many 1x pixels.
FLAT_TRACKS = ("upper", "lower")
ACROSS_PIXELS = {True: np.sqrt(2), False: 2 * np.sqrt(2)}
ALONG_PIXELS = {True: 2 * np.sqrt(2), False: np.sqrt(2)}
# A unit along a plain straight spans two 1x screen columns.
STRAIGHT_ALONG_PIXELS = 2.0
# Bar and gap widths in whole pixels by flat and zoom: the stock zebra's six bars between the kerbs, as wide as their
# gaps. A span's parity matches where the centreline falls (a pixel centre for flat 1x, an edge else), so bars centre.
BAR_GAP = {(True, 1): (1, 1), (True, 2): (2, 2), (False, 1): (2, 2), (False, 2): (4, 4)}
# How far either side of the centreline the lane dash and OpenGFX's light ring round it reach, which the gaps wipe.
DASH_WIPE = {True: 1.2, False: 0.9}
# The wipe runs on along the road this many normal zoom pixels past each end of the bars, so the run's dash stops short
# of them as the stock zebra's does.
DASH_GAP = 1
# A run dash's pixel centres lie within DASH_REACH normal zoom pixels of its centre at 1x and 2x, and its pixels within
# DASH_EXTENT, so a wipe touching any of them takes the whole dash.
DASH_REACH = 1.25
DASH_EXTENT = 1.5
# The stock zebra's paint: light grey, with this share of white grain, and at 2x a little mid grey.
BAR_GREY = 14
BAR_WHITE = 15
BAR_DARK = 13
WHITE_SHARE = 0.22
DARK_SHARE = 0.02


def asphalt_greys() -> tuple[np.ndarray, np.ndarray]:
	"""The asphalt colours of OpenGFX's straight road on grass away from its dashes, and each one's share. Every ground's
	asphalt is the same, and the paved road's band also catches its kerbs' light greys."""
	pixels = np.asarray(ogfx_sprites()[GROUNDS["grass"]][0])
	dashes = np.logical_or.reduce([np.zeros(pixels.shape, bool), *lane_dashes(pixels)])
	asphalt = np.isin(pixels, ROAD_GREYS) & (pixels != WHITE) & ~dashes & on_road(*tile_points(1), ("nw", "se"))
	values, counts = np.unique(pixels[asphalt], return_counts=True)
	return values, counts / counts.sum()


def tile_inside(zoom: int) -> np.ndarray:
	"""The pixels a flat ground sprite covers at @p zoom: OpenGFX's normal zoom tile scaled up, as the game scales every
	road ground, so a crosswalk's own part and its spill split the pixels as the grounds drawn over them do."""
	tile = np.asarray(ogfx_sprites()[GROUNDS["grass"]][0])
	return scaled(tile != CLEAR, zoom)


def piece_frame(track: str, from_edge: int, x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""Ground points along piece @p track's chord from edge @p from_edge's midpoint, and across it."""
	first, second = PIECE_EDGES[track]
	to_edge = second if from_edge == first else first
	start, end = np.array(EDGE_MIDPOINTS[from_edge]), np.array(EDGE_MIDPOINTS[to_edge])
	direction = (end - start) / np.linalg.norm(end - start)
	dx, dy = x - start[0], y - start[1]
	return dx * direction[0] + dy * direction[1], -dx * direction[1] + dy * direction[0]


def whole_dash_wipe(track: str, from_edge: int, near: float, far: float) -> tuple[float, float]:
	"""The wipe from @p near to @p far along @p track's chord from @p from_edge, widened over every run dash it cuts, so
	a dash beside a crosswalk is whole or gone. Run dashes centre on the screen grid diagonal_dash_in keeps."""
	first, second = PIECE_EDGES[track]
	start_run = screen_run(track, EDGE_MIDPOINTS[from_edge])
	inward = np.sign(screen_run(track, EDGE_MIDPOINTS[second if from_edge == first else first]) - start_run)
	pixels = ALONG_PIXELS[track in FLAT_TRACKS]
	low, high = sorted(start_run + inward * along * pixels for along in (near, far))
	first_dash = np.floor((low - DASH_SCREEN_PHASE) / DASH_SCREEN_PERIOD) * DASH_SCREEN_PERIOD + DASH_SCREEN_PHASE
	for centre in np.arange(first_dash, high + DASH_SCREEN_PERIOD, DASH_SCREEN_PERIOD):
		if centre + DASH_REACH < low or centre - DASH_REACH >= high:
			continue
		low, high = min(low, centre - DASH_EXTENT), max(high, centre + DASH_EXTENT)
	alongs = sorted((run - start_run) * inward / pixels for run in (low, high))
	return alongs[0], alongs[1]


def crop(pixels: np.ndarray, zoom: int) -> tuple[Image.Image, int, int]:
	"""A ground sprite's pixels at offset (-31 * zoom, 0) cropped to its paint, a clear pixel when it has none."""
	ys, xs = np.nonzero(pixels)
	if len(xs) == 0:
		return Image.fromarray(np.zeros((1, 1), np.uint8), "P"), 0, 0
	top, bottom, left, right = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
	return Image.fromarray(pixels[top:bottom, left:right], "P"), int(left) - 31 * zoom, int(top)


def piece_sprite(track: str, from_edge: int, start: float, spill_edge: int | None, zoom: int, seed: int, asphalt: tuple[np.ndarray, np.ndarray]) -> tuple[Image.Image, int, int]:
	"""A piece crosswalk's pixels on its own tile, or with @p spill_edge on the tile across that edge, at @p zoom 1 or 2.

	Bars are laid on whole pixels, and the gaps take asphalt where the lane dash would show through.

	Args:
		track: the piece.
		from_edge: the edge its start is measured from along the chord.
		start: where it starts along the chord, in road units.
		spill_edge: None for its own tile, else the edge whose tile across draws the part past it.
		zoom: the sprite's zoom.
		seed: the grain's draw.
		asphalt: the asphalt colours and their shares, as asphalt_greys gives them.
	"""
	x, y = tile_points(zoom)
	inside = tile_inside(zoom)
	if spill_edge is not None:
		shift = EDGE_NEIGHBOUR[spill_edge]
		x, y = x + shift[0], y + shift[1]
	along, across = piece_frame(track, from_edge, x, y)
	flat = track in FLAT_TRACKS
	bar, gap = BAR_GAP[(flat, zoom)]
	span = BARS * bar + (BARS - 1) * gap
	cell = np.floor(across * zoom * ACROSS_PIXELS[flat] + span / 2 + 1e-4)
	on_bar = (cell >= 0) & (cell < span) & (np.mod(cell, bar + gap) < bar)
	deep = inside & (along >= start) & (along < start + CROSSWALK_DEPTH)
	clear = DASH_GAP / ALONG_PIXELS[flat]
	near, far = whole_dash_wipe(track, from_edge, start - clear, start + CROSSWALK_DEPTH + clear)
	past = inside & (along >= near) & (along < far) & ~deep
	rng = np.random.default_rng(seed)
	grain = rng.random(on_bar.shape)
	paint = np.where(grain < WHITE_SHARE, BAR_WHITE, BAR_GREY)
	if zoom > 1:
		paint = np.where(grain > 1 - DARK_SHARE, BAR_DARK, paint)
	# The fill keeps OpenGFX's grain, a colour a 1x pixel, as the ground the game scales up from 1x.
	colours, shares = asphalt
	fill = scaled(rng.choice(colours, size=(on_bar.shape[0] // zoom, on_bar.shape[1] // zoom), p=shares), zoom)
	wipe = np.abs(across) < DASH_WIPE[flat]
	pixels = np.where(deep & on_bar, paint, np.where((deep | past) & wipe, fill, CLEAR))
	return crop(pixels.astype(np.uint8), zoom)


def straight_sprite(axis: str, near: float, zoom: int, ground: str, seed: int, asphalt: tuple[np.ndarray, np.ndarray], bent_arm: int | None = None) -> tuple[Image.Image, int, int]:
	"""The stock zebra moved onto a plain straight, with asphalt over every centre dash of that straight it touches or
	comes within DASH_GAP pixels of, so a dash beside it is whole or gone and none shows between its bars. With
	@p bent_arm the dashes of the halves bent at that edge (bent_grounds) are wiped alike."""
	bars = np.asarray(crosswalk_overlay(axis, near, zoom, ground))
	straight_y = GROUNDS[ground]
	straight = np.asarray(ogfx_sprites()[straight_y + 1 if axis == "x" else straight_y][0])
	xs, ys = tile_points(1)
	along = xs if axis == "x" else ys
	clear = DASH_GAP / STRAIGHT_ALONG_PIXELS
	reach = (along >= near - clear) & (along < near + CROSSWALK_DEPTH + clear)
	wiped = np.zeros(straight.shape, bool)
	grounds = [straight] if bent_arm is None else [straight, *bent_grounds(bent_arm, ground, 1)]
	for base in grounds:
		for dash in lane_dashes(base):
			if (dash & reach).any():
				wiped |= dash
	wiped_zoomed = scaled(wiped, zoom)
	if bent_arm is not None and zoom > 1:
		xs_zoomed, ys_zoomed = tile_points(zoom)
		along_zoomed = xs_zoomed if axis == "x" else ys_zoomed
		reach_zoomed = (along_zoomed >= near - clear) & (along_zoomed < near + CROSSWALK_DEPTH + clear)
		for base in bent_grounds(bent_arm, ground, zoom):
			for dash in zoomed_dashes(base, zoom):
				if (dash & reach_zoomed).any():
					wiped_zoomed |= dash
	colours, shares = asphalt
	rng = np.random.default_rng(seed)
	fill = scaled(rng.choice(colours, size=straight.shape, p=shares), zoom)
	pixels = np.where(bars != 0, bars, np.where(wiped_zoomed, fill, CLEAR))
	return crop(pixels.astype(np.uint8), zoom)


def bent_grounds(arm: int, ground: str, zoom: int) -> list[np.ndarray]:
	"""The stock straight of @p ground across @p arm at @p zoom with the bend cast at that edge drawn over it as the game
	draws it, once for each piece across the edge that can bend into it."""
	axis = BENT_ARMS[arm][0]
	straight_y = GROUNDS[ground]
	stock = scaled(np.asarray(ogfx_sprites()[straight_y + 1 if axis == "x" else straight_y][0]), zoom)
	grounds = []
	for track in EDGE_PIECES[arm ^ 2]:
		image, xoffs, yoffs = bend_surface(BEND_CASES.index((arm, track)), ground)[zoom]
		half = np.asarray(image)
		left, top = xoffs + 31 * zoom, yoffs
		canvas = np.zeros(stock.shape, np.uint8)
		canvas[top:top + half.shape[0], left:left + half.shape[1]] = half[:stock.shape[0] - top, :stock.shape[1] - left]
		grounds.append(np.where(canvas != CLEAR, canvas, stock))
	return grounds


def zoomed_dashes(pixels: np.ndarray, zoom: int) -> list[np.ndarray]:
	"""Each white group of a ground at @p zoom with a ring a normal zoom pixel wide, as lane_dashes takes at normal zoom."""
	height, width = pixels.shape
	dashes = []
	for dash in lane_dashes(pixels):
		for _ in range(zoom - 1):
			padded = np.pad(dash, 1)
			dash = np.logical_or.reduce([padded[1 + rows:1 + rows + height, 1 + columns:1 + columns + width] for rows, columns in NEIGHBOURS])
		dashes.append(dash & (pixels != CLEAR))
	return dashes


def zoomed(draw) -> Zoomed:
	"""A sprite at 1x and 2x from @p draw(zoom), and at 4x the 2x one doubled."""
	one, two = draw(1), draw(2)
	image, xoffs, yoffs = two
	four = Image.fromarray(scaled(np.asarray(image), 2), "P"), 2 * xoffs, 2 * yoffs
	return {1: one, 2: two, 4: four}


def piece_slots() -> list[tuple[str, int, float, int | None]]:
	"""The 24 piece crosswalks in sprite order: track, the edge the start is measured from, the start, and the edge the
	part past it spills across, or None. Each slot is named by its arm, which for a V is the far edge."""
	slots = []
	for spot in ("joint", "beyond", "v"):
		for track in TRACKS:
			for arm in PIECE_EDGES[track]:
				other = PIECE_EDGES[track][1] if arm == PIECE_EDGES[track][0] else PIECE_EDGES[track][0]
				from_edge = other if spot == "v" else arm
				spill = None if spot == "joint" else arm
				slots.append((track, from_edge, PIECE_STARTS[spot], spill))
	return slots


def ground_sprites(ground_index: int, ground: str) -> list[Zoomed]:
	items: list[Zoomed] = []
	asphalt = asphalt_greys()
	for arm, (axis, near) in enumerate(STRAIGHT_ARMS):
		seed = 1000 * ground_index + 900 + arm
		items.append({zoom: straight_sprite(axis, near, zoom, ground, seed, asphalt) for zoom in (1, 2, 4)})
	slots = piece_slots()
	for spill in (False, True):
		for number, (track, from_edge, start, spill_edge) in enumerate(slots):
			if spill and spill_edge is None:
				items.append({1: (Image.fromarray(np.zeros((1, 1), np.uint8), "P"), 0, 0)})
				continue
			seed = 1000 * ground_index + number
			items.append(zoomed(lambda zoom, t=track, f=from_edge, s=start, e=spill_edge if spill else None, sd=seed: piece_sprite(t, f, s, e, zoom, sd, asphalt)))
	return items


def bent_straight_crosswalks() -> list[Zoomed]:
	"""SPR_ROAD_BENT_STRAIGHT_CROSSWALKS: per ground, paved then grass, the crosswalk past the bend on a plain straight
	a mixed tile's piece bends into, per arm in DiagDirection order, the arm being the edge with that tile."""
	asphalt = asphalt_greys()
	return [{zoom: straight_sprite(axis, near, zoom, ground, 1000 * index + 950 + arm, asphalt, arm) for zoom in (1, 2, 4)}
		for index, ground in enumerate(GROUNDS) for arm, (axis, near) in enumerate(BENT_ARMS)]


def piece_crosswalks() -> list[Zoomed]:
	"""Every ground's crosswalks round junctions on a diagonal, in SPR_ROAD_PIECE_CROSSWALKS order."""
	return [item for index, ground in enumerate(GROUNDS) for item in ground_sprites(index, ground)]
