"""Checks for diagonal road joins (DESIGN.md Diagonal roads, Look feedback).

Each join is composited as the game places its tiles, flat at one height, at every zoom and on the grass and paved
roadsides: once in colours and once painted from road_source's labels, which mark where the road, dashes, kerbs and
ground end up. Checks: road or kerb more than a pixel off its centreline's band, ground holes and stray pixels, a step in
the road's or the asphalt's edges across a tile edge or a bent half's inner end, dashes off the 4 unit period, a kerb
shade that flips, and a grain or colour step in the asphalt or kerb across a boundary. Stock pixels count only at a
boundary, so OpenGFX's own speckle never flags.
"""
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from functools import cache
from typing import TYPE_CHECKING

import numpy as np
from PIL import Image

from road_bends import BEND_CASES, bend_surface
from half_piece_curve import EDGE_NEIGHBOUR, EDGE_PIECES, PARALLEL, PIECE_EDGES, v_partner
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, DASH, DASH_HALF_WIDTH, GRASS_GROUND,
	KERB_HALF_WIDTH, LABEL_GROUND, LABEL_KERB_DARK, LABEL_KERB_LIT, LABEL_PAVEMENT, LABEL_ROAD, LABEL_SPECK, TRACKS,
	Centreline, Points, Zoomed, lit_kerb, nearest_indices, paved_grounds, piece_centreline,
	piece_line, KERB_INNER, STRIP_HALF_WIDTH, class_pool, edge_line, half_depth, pixel_classes, road_source, stock,
	straight_line, taper_across)
from road_scene import GRADIENT_STEP, half_piece, kerb_weight
from road_tapers import TAPERS, Taper, taper_case, taper_scene_field, taper_surface
from junction_sprites import PALETTE_SOURCE, ZOOMS, scaled, tile_points

if TYPE_CHECKING:
	from diagonal_junctions import Junction

ASPHALT_LABELS = (LABEL_ROAD, DASH, LABEL_SPECK)
ROAD_LABELS = (*ASPHALT_LABELS, LABEL_KERB_LIT, LABEL_KERB_DARK)
KERB_LABELS = (LABEL_KERB_LIT, LABEL_KERB_DARK)
GROUND_LABELS = (LABEL_GROUND, LABEL_PAVEMENT)
# A kerb, band or extent can sit this many pixels of its zoom's base grid off the ideal, OpenGFX's own rounding.
TOLERANCE = 1.0
# How deep a strip either side of a boundary reaches, in tile units, for its edges and for its grain.
STRIP = 1.0
GRAIN_STRIP = 3.0
# A brightness step either side of a boundary can exceed OpenGFX's own between neighbouring stretches of a straight by
# this much, 0 to 255. Asphalt greys lie 16 apart, so under half a grey is a pixel or two of the next, unseen at 2x.
GRAIN_MARGIN = 8.0
# A kerb side holds 3 to 6 pixels at 1x, so the next grey on most of them steps it by up to 21, as faint as the stock
# kerb's own light flecks.
KERB_GRAIN_MARGIN = 22.0
# Brightness is compared between pixels at the same distance across the road, in bins this wide, since a kerb and the
# asphalt shade across it. A boundary near a tile corner holds a different mix of distances on each side.
GRAIN_BIN = 0.25
# A kerb is a pixel or two across, too few to bin, and a generated one carries OpenGFX's solid kerb half nearest the asphalt
# (class_pool) right across. Its tone is compared unbinned, against stock kerb pixels of that half.
KERB_CLASSES = (LABEL_KERB_LIT, LABEL_KERB_DARK)
# Generated asphalt or kerb pixels across a whole scene can differ in tone from the stock pixels the sprites read
# (class_pool) by this much more than OpenGFX's X and Y straights differ from each other, 0 to 255.
TONE_MARGIN = 1.0
# Their spread can differ by this much more: 4 is one grey in sixteen pixels changed, a grain no zoom shows.
TONE_SPREAD_MARGIN = 4.0
# Neighbouring dashes sit this many normal zoom pixels apart: 8 on a diagonal piece, 8.9 along a straight, 11.3 round
# OpenGFX's corners. The gaps either side of a dash match to a pixel's rounding on a straight stretch and to 2 round a
# bend. Next to a stock dash they match to OpenGFX's own change from a straight into a corner.
DASH_SPACING = (6.5, 11.5)
DASH_EVEN_STRAIGHT = 1.25
DASH_EVEN_BEND = 2.0
DASH_EVEN_STOCK = 2.35
# The cosine between a dash's length and the step to a neighbour on its own road, at least.
DASH_ALONG = np.cos(np.radians(40))
VERTEX = 1.0
# Fewer road pixels than this beside a boundary with none across it is a road grazing a tile corner, not one that stops.
STOP_PIXELS = 4
STRAIGHT_AXIS = {0: "x", 2: "x", 1: "y", 3: "y"}
# road_land.h _road_tile_sprites_1, OpenGFX's road of each set of road bits (NW 1, SW 2, SE 4, NE 8) on grass, and how
# far the paved roadside's sprites sit before them.
ROAD_TILE_SPRITES = (0, 0x546, 0x545, 0x53B, 0x544, 0x534, 0x53E, 0x539, 0x543, 0x53C, 0x535, 0x538, 0x53D, 0x537, 0x53A,
	0x536)
ROADSIDE_SHIFT = {"grass": 0, "paved": -19}
CORNER_TRACKS = {9: "upper", 6: "lower", 3: "left", 12: "right"}
EDGE_BITS = {0: 8, 1: 4, 2: 2, 3: 1}

Keep = Callable[[Points, Points], np.ndarray]


@dataclass(frozen=True)
class Tile:
	"""One tile of a scene: a piece, a straight road with bent halves at some edges, or OpenGFX's road of some road
	@p bits, cut to @p clip's half of the tile when set, as a lone pair draws each stock corner."""

	at: tuple[int, int]
	kind: str
	track: str = ""
	ends: tuple[str, str] = ("diagonal", "diagonal")
	axis: str = ""
	bends: tuple[tuple[int, str], ...] = ()
	bits: int = 0
	clip: str = ""
	# A lone piece drawn as the stock corner of @p bits, which takes no taper scene.
	lone: bool = False


@dataclass(frozen=True)
class Scene:
	name: str
	tiles: tuple[Tile, ...]


@dataclass(frozen=True)
class Road:
	"""A tile's ideal centreline in its own points, over the pixels @p region keeps."""

	at: tuple[int, int]
	line: Centreline
	region: Keep | None = None
	# A taper scene judges by its own field instead of the line's: on the piece's tile it gives across, normal,
	# centreline distance and light kerb weight (taper_scene_field).
	scene: Callable[[Points], tuple[Points, Points, Points, Points]] | None = None


@dataclass
class Composite:
	"""A drawn scene: @p made marks the pixels to judge, piece tiles whole, @p own the ones the generated sprites drew."""

	picture: np.ndarray
	label: np.ndarray
	made: np.ndarray
	own: np.ndarray
	gx: np.ndarray
	gy: np.ndarray
	zoom: int
	flags: dict[str, list[tuple[float, float]]] = field(default_factory=dict)

	def flag(self, kind: str, where: np.ndarray) -> None:
		if not where.any():
			return
		points = list(zip(self.gx[where].round(1).tolist(), self.gy[where].round(1).tolist()))
		self.flags.setdefault(kind, []).extend(points)


def neighbour(at: tuple[int, int], edge: int) -> tuple[int, int]:
	shift = EDGE_NEIGHBOUR[edge]
	return at[0] + int(shift[0]) // 16, at[1] + int(shift[1]) // 16


def clip_keep(track: str) -> Keep:
	upper_or_lower = track in ("upper", "lower")
	own_low = track in ("upper", "left")

	def keep(x: Points, y: Points) -> np.ndarray:
		lateral = x + y - 16 if upper_or_lower else y - x
		return lateral < 0 if own_low else lateral >= 0

	return keep


def half_region(edge: int) -> Keep:
	depth = half_depth(edge)

	def keep(x: Points, y: Points) -> np.ndarray:
		coordinate = x if edge in (0, 2) else y
		return np.abs(coordinate - edge_line(edge)) <= depth

	return keep


def outside(regions: list[Keep]) -> Keep:
	def keep(x: Points, y: Points) -> np.ndarray:
		inside = np.zeros(np.shape(x), bool)
		for region in regions:
			inside |= region(x, y)
		return ~inside

	return keep


def arm_line(edge: int) -> Centreline:
	"""A junction's arm from the tile's middle out over @p edge."""
	axis = STRAIGHT_AXIS[edge]
	outward = edge in (1, 2)
	along = np.linspace(8, 28, 321) if outward else np.linspace(-12, 8, 321)
	middle = np.full_like(along, 8.0)
	points = np.stack([along, middle] if axis == "x" else [middle, along], 1)
	normal = (0.0, 1.0) if axis == "x" else (1.0, 0.0)
	return Centreline(points, np.tile(normal, (len(along), 1)), along)


def stock_lines(bits: int) -> list[Centreline]:
	if bits in CORNER_TRACKS:
		return [piece_centreline(CORNER_TRACKS[bits], True)]
	return [arm_line(edge) for edge, bit in EDGE_BITS.items() if bits & bit]


@cache
def stock_road(bits: int, clip: str, roadside: str, labels: bool) -> Zoomed:
	"""OpenGFX's road of @p bits on @p roadside, cut to @p clip's half by whole normal zoom pixels as a SubSprite cuts
	it, in colours or in road_source's classes from the nearest of stock_lines."""
	image, xoffs, yoffs = stock()[ROAD_TILE_SPRITES[bits] + ROADSIDE_SHIFT[roadside]]
	source = np.array(image)
	x, y = tile_points(1)
	if source.shape != x.shape or (xoffs, yoffs) != (-31, 0):
		raise SystemExit(f"road sprite {bits} is not a whole flat tile")
	if clip:
		source = np.where(clip_keep(clip)(x, y), source, CLEAR).astype(np.uint8)
	if labels:
		pixels = np.stack([x.ravel(), y.ravel()], 1)
		across = np.full(len(pixels), np.inf)
		normal = np.zeros((len(pixels), 2))
		for line in stock_lines(bits):
			nearest = nearest_indices(pixels, line.points)
			distance = ((pixels - line.points[nearest]) * line.normals[nearest]).sum(1)
			closer = np.abs(distance) < np.abs(across)
			across = np.where(closer, distance, across)
			normal = np.where(closer[:, None], line.normals[nearest], normal)
		lit = lit_kerb(np.sign(across)[:, None] * normal)
		source = pixel_classes(source, across.reshape(x.shape), lit.reshape(x.shape), roadside)
	return {zoom: (Image.fromarray(scaled(source, zoom), "P"), -31 * zoom, 0) for zoom in ZOOMS}


def roads_of(tile: Tile) -> list[Road]:
	if tile.kind == "piece":
		return [Road(tile.at, piece_line(tile.track, tile.ends))]
	if tile.kind == "stock":
		region = clip_keep(tile.clip) if tile.clip else None
		return [Road(tile.at, line, region) for line in stock_lines(tile.bits)]
	roads = [Road(tile.at, straight_line(tile.axis), outside([half_region(edge) for edge, _ in tile.bends]))]
	for edge, track in tile.bends:
		piece_edge = edge ^ 2
		ends = ("straight", "diagonal") if PIECE_EDGES[track].index(piece_edge) == 0 else ("diagonal", "straight")
		line = piece_line(track, ends)
		shift = np.array(EDGE_NEIGHBOUR[piece_edge])
		roads.append(Road(tile.at, Centreline(line.points - shift, line.normals, line.road_x), half_region(edge)))
	return roads


def layers_of(tile: Tile, roadside: str, labels: bool) -> list[tuple[Zoomed, bool]]:
	"""The sprites the game draws on @p tile in order, each with whether it is generated."""
	if tile.kind == "straight":
		source = road_source(roadside, tile.axis, labels)
		base = {zoom: (Image.fromarray(scaled(source, zoom), "P"), -31 * zoom, 0) for zoom in ZOOMS}
		halves = [(bend_surface(BEND_CASES.index((edge, track)), roadside, labels), True) for edge, track in tile.bends]
		return [(base, False), *halves]
	if tile.kind == "piece":
		return [(half_piece(tile.track, tile.ends, roadside, labels), True)]
	return [(stock_road(tile.bits, tile.clip, roadside, labels), False)]


def taper_of(scene: Scene, tile: Tile) -> tuple[Tile, int, str] | None:
	"""The square end of @p scene whose taper scene RoadTaperScene draws over stock @p tile: its piece, its TAPERS index
	and the stock kind there, the corner kind where @p tile has an arm toward the shared corner, else the straight kind
	where it runs on across, else none."""
	if tile.lone or tile.kind not in ("stock", "straight"):
		return None
	for piece in scene.tiles:
		if piece.kind != "piece" or "square" not in piece.ends:
			continue
		square = PIECE_EDGES[piece.track][piece.ends.index("square")]
		run = PIECE_EDGES[piece.track][1 - piece.ends.index("square")]
		if neighbour(piece.at, square) != tile.at:
			continue
		bits = tile.bits if tile.kind == "stock" else STRAIGHT_BITS[tile.axis]
		if not bits & EDGE_BITS[square ^ 2]:
			return None
		if bits & EDGE_BITS[run]:
			return piece, TAPERS.index((square, run)), "corner"
		if bits & EDGE_BITS[square]:
			return piece, TAPERS.index((square, run)), "straight"
		return None
	return None


def tapers_in(scene: Scene) -> list[tuple[Tile, Tile, int, str]]:
	"""Each taper scene @p scene draws: the stock tile, the piece, the TAPERS index and the kind."""
	found = []
	for tile in scene.tiles:
		taper = taper_of(scene, tile)
		if taper is not None:
			found.append((tile, *taper))
	return found


def taper_layers(scene: Scene, tile: Tile, roadside: str, labels: bool) -> list[tuple[Zoomed, bool]]:
	"""The taper casts a square end in @p scene draws on @p tile, the stock tile's or the piece's own, as RoadTaperScene
	picks them."""
	layers = []
	for stock, piece, index, kind in tapers_in(scene):
		if tile not in (stock, piece):
			continue
		own = tile == piece
		far = "open" if "open" in piece.ends else "diagonal"
		casts = [taper_surface(index, kind, roadside, 0, part, labels, own=own, far=far) for part in ("road", "kerb")]
		layers += [(cast, True) for cast in casts if cast is not None]
	return layers


def scene_roads(scene: Scene) -> list[Road]:
	"""@p scene's ideal roads: each tile's, a joined square end's line, and over the stock tile's quarter at the shared
	corner its taper scene's field in place of the stock lines."""
	tapers = tapers_in(scene)
	joined = {piece for _, piece, _, _ in tapers}
	roads = []
	for tile in scene.tiles:
		mine = [taper for taper in tapers if taper[0] == tile]
		for road in roads_of(tile):
			if tile in joined:
				road = replace(road, line=replace(road.line, joined=True))
			if mine:
				road = replace(road, region=outside([taper_quarter(taper_case(index, kind)) for _, _, index, kind in mine]))
			roads.append(road)
		for _, _, index, kind in mine:
			taper = taper_case(index, kind)
			roads.append(Road(tile.at, straight_line(taper.axis), taper_quarter(taper), partial_scene(taper)))
	return roads


def taper_quarter(taper: Taper) -> Keep:
	"""The stock tile's quarter at the shared corner, in its own points, which its taper scene's field owns."""
	def keep(x: Points, y: Points) -> np.ndarray:
		points = np.stack([np.ravel(x) + taper.shift[0], np.ravel(y) + taper.shift[1]], 1)
		inside = np.ones(len(points), bool)
		for normal, offset in taper.quarter:
			inside &= points @ normal - offset >= 0
		return inside.reshape(np.shape(x))

	return keep


def partial_scene(taper: Taper) -> Callable[[Points], tuple[Points, Points, Points, Points]]:
	return lambda pixels: taper_scene_field(taper, pixels + taper.shift)


@cache
def ground(roadside: str, labels: bool) -> Zoomed:
	if roadside == "paved":
		sprite = paved_grounds()[0]
	else:
		image, xoffs, yoffs = stock()[GRASS_GROUND]
		sprite = {zoom: (Image.fromarray(scaled(np.array(image), zoom), "P"), xoffs * zoom, yoffs * zoom) for zoom in ZOOMS}
	if not labels:
		return sprite
	return {zoom: (Image.fromarray(np.where(np.array(image) != CLEAR, LABEL_GROUND, CLEAR).astype(np.uint8), "P"), xoffs,
		yoffs) for zoom, (image, xoffs, yoffs) in sprite.items()}


def screen_corner(at: tuple[int, int], zoom: int) -> tuple[int, int]:
	return 32 * zoom * (at[1] - at[0]), 16 * zoom * (at[0] + at[1])


def composite(scene: Scene, roadside: str, zoom: int) -> Composite:
	"""@p scene drawn flat at @p zoom, in colours and in labels, with each pixel's ground point in tile (0, 0)'s frame."""
	places = sorted({tile.at for tile in scene.tiles}, key=lambda at: (at[0] + at[1], at[0]))
	corners = [screen_corner(at, zoom) for at in places]
	left = min(x for x, _ in corners) - 32 * zoom - 2
	top = min(y for _, y in corners) - 2
	width = max(x for x, _ in corners) + 33 * zoom + 2 - left
	height = max(y for _, y in corners) + 32 * zoom + 2 - top
	picture = np.zeros((height, width), np.uint8)
	label = np.zeros((height, width), np.uint8)
	made = np.zeros((height, width), bool)
	own = np.zeros((height, width), bool)

	def draw(sprite: Zoomed, label_sprite: Zoomed, at: tuple[int, int], ours: bool) -> None:
		corner = screen_corner(at, zoom)
		image, xoffs, yoffs = sprite[zoom]
		column, row = corner[0] + xoffs - left, corner[1] + yoffs - top
		pixels = np.array(image)
		window = (slice(row, row + pixels.shape[0]), slice(column, column + pixels.shape[1]))
		drawn = pixels != CLEAR
		picture[window] = np.where(drawn, pixels, picture[window])
		made[window] |= drawn & ours
		own[window] = np.where(drawn, ours, own[window])
		# A scene's cut crops its labels apart from its colours.
		label_image, label_xoffs, label_yoffs = label_sprite[zoom]
		label_column, label_row = corner[0] + label_xoffs - left, corner[1] + label_yoffs - top
		label_pixels = np.array(label_image)
		label_window = (slice(label_row, label_row + label_pixels.shape[0]), slice(label_column, label_column + label_pixels.shape[1]))
		label[label_window] = np.where(label_pixels != CLEAR, label_pixels, label[label_window])

	for at in places:
		here = [tile for tile in scene.tiles if tile.at == at]
		if here[0].kind == "piece" or here[0].clip:
			draw(ground(roadside, False), ground(roadside, True), at, False)
			# A piece tile is judged whole, since a hole in its road shows the ground.
			_, xoffs, yoffs = ground(roadside, True)[zoom]
			corner = screen_corner(at, zoom)
			tile_mask = np.array(ground(roadside, True)[zoom][0]) != CLEAR
			row, column = corner[1] + yoffs - top, corner[0] + xoffs - left
			made[row:row + tile_mask.shape[0], column:column + tile_mask.shape[1]] |= tile_mask
		for tile in here:
			colour_layers = [*layers_of(tile, roadside, False), *taper_layers(scene, tile, roadside, False)]
			label_layers = [*layers_of(tile, roadside, True), *taper_layers(scene, tile, roadside, True)]
			for (sprite, ours), (label_sprite, _) in zip(colour_layers, label_layers):
				draw(sprite, label_sprite, at, ours)
	columns, rows = np.meshgrid(np.arange(width) + left, np.arange(height) + top)
	s = (rows + 0.5) / zoom + 0.5
	d = ((columns + 31 * zoom + 0.5) / zoom - 0.5 - 31.5) / 2
	return Composite(picture, label, made, own, (s - d) / 2, (s + d) / 2, zoom)


def screen_scale(direction: np.ndarray) -> np.ndarray:
	"""Screen pixels at normal zoom per tile unit along each ground @p direction."""
	return np.hypot(2 * (direction[..., 1] - direction[..., 0]), direction[..., 0] + direction[..., 1])


@dataclass
class Nearest:
	"""Per pixel, its own tile's nearest ideal road: signed distance across its band, normal, and road index (-1 for
	none)."""

	across: np.ndarray
	# The distance across the centreline, which the dashes keep where a square end tapers the band.
	centre: np.ndarray
	normal: np.ndarray
	road: np.ndarray
	# How far a kerb there takes the light kerb (lit_weight of the field's facing).
	lit: np.ndarray


def taper_normals(taper: tuple[int, int], joined: bool, pixels: Points) -> Points:
	"""The unit gradient of a tapered band's across (taper_across) at tile @p pixels, which the band runs square to."""
	step = GRADIENT_STEP
	gradient = np.stack([
		taper_across(taper, pixels[:, 0] + step, pixels[:, 1], joined) - taper_across(taper, pixels[:, 0] - step, pixels[:, 1], joined),
		taper_across(taper, pixels[:, 0], pixels[:, 1] + step, joined) - taper_across(taper, pixels[:, 0], pixels[:, 1] - step, joined),
	], 1)
	return gradient / np.linalg.norm(gradient, axis=1, keepdims=True)


def road_across(road: Road, pixels: Points) -> tuple[Points, Points]:
	"""@p road's signed distance across at points @p pixels of its own tile, and the unit normal it runs square to
	there."""
	if road.scene is not None:
		across, normal, _, _ = road.scene(pixels)
		return across, normal
	if road.line.taper is not None:
		taper, joined = road.line.taper, road.line.joined
		return taper_across(taper, pixels[:, 0], pixels[:, 1], joined), taper_normals(taper, joined, pixels)
	return centre_across(road, pixels), road.line.normals[nearest_indices(pixels, road.line.points)]


def centre_across(road: Road, pixels: Points) -> Points:
	if road.scene is not None:
		return road.scene(pixels)[2]
	nearest = nearest_indices(pixels, road.line.points)
	return ((pixels - road.line.points[nearest]) * road.line.normals[nearest]).sum(1)


def nearest_roads(comp: Composite, roads: list[Road]) -> Nearest:
	shape = comp.gx.shape
	across = np.full(shape, np.inf)
	centre = np.full(shape, np.inf)
	normal = np.zeros((*shape, 2))
	index = np.full(shape, -1)
	lit = np.zeros(shape)
	scene = comp.label != CLEAR
	for n, road in enumerate(roads):
		local_x, local_y = comp.gx - 16 * road.at[0], comp.gy - 16 * road.at[1]
		mine = scene & (local_x >= -1e-6) & (local_x < 16) & (local_y >= -1e-6) & (local_y < 16)
		if road.region is not None:
			mine &= road.region(local_x, local_y)
		if not mine.any():
			continue
		pixels = np.stack([local_x[mine], local_y[mine]], 1)
		distance, normals = road_across(road, pixels)
		# The shade as road_scene paints it, by the field's facing.
		weight = road.scene(pixels)[3] if road.scene is not None else kerb_weight(road.line, pixels[:, 0], pixels[:, 1])
		closer = np.abs(distance) < np.abs(across[mine])
		rows, columns = np.nonzero(mine)
		rows, columns = rows[closer], columns[closer]
		across[rows, columns] = distance[closer]
		centre[rows, columns] = centre_across(road, pixels)[closer]
		normal[rows, columns] = normals[closer]
		index[rows, columns] = n
		lit[rows, columns] = weight[closer]
	return Nearest(across, centre, normal, index, lit)


def check_bands(comp: Composite, near: Nearest, roadside: str, zoom: int) -> None:
	"""Road, kerb and dash pixels more than TOLERANCE pixels off the ideal band, and ground holes inside it."""
	found = near.road >= 0
	scale = screen_scale(near.normal)
	distance = np.where(found, np.abs(near.across), 0.0)
	outer = KERB_HALF_WIDTH if roadside == "paved" else BAND_HALF_WIDTH
	road = np.isin(comp.label, ROAD_LABELS)
	ours = comp.made & found
	comp.flag("road poking out", ours & road & ((distance - outer) * scale > TOLERANCE))
	hole = (outer - distance) * scale > TOLERANCE
	comp.flag("ground hole in the road", ours & np.isin(comp.label, GROUND_LABELS) & hole)
	centre = np.where(found, np.abs(near.centre), 0.0)
	comp.flag("dash off the centreline", ours & (comp.label == DASH) & ((centre - DASH_HALF_WIDTH) * scale > TOLERANCE))
	if roadside != "paved":
		return
	kerb = np.isin(comp.label, KERB_LABELS)
	comp.flag("kerb inside the asphalt", ours & kerb & ((BAND_HALF_WIDTH - distance) * scale > TOLERANCE))
	asphalt_out = (distance - BAND_HALF_WIDTH) * scale > TOLERANCE
	comp.flag("asphalt over the kerb", ours & np.isin(comp.label, ASPHALT_LABELS) & asphalt_out)
	weight = near.lit
	middle = np.abs(distance - (BAND_HALF_WIDTH + KERB_HALF_WIDTH) / 2) * scale < 0.75
	# Where the facing turns between shades the kerb dithers by design (kerb_shade).
	settled = (weight == 0) | (weight == 1)
	comp.flag("kerb shade flipped", ours & middle & kerb & settled & ((comp.label == LABEL_KERB_LIT) != (weight == 1)))


def check_strays(comp: Composite) -> None:
	"""A road pixel nearly alone in the ground, or a ground pixel nearly alone in the road."""
	road = np.isin(comp.label, ROAD_LABELS)
	grounded = np.isin(comp.label, GROUND_LABELS)
	padded_road, padded_ground = np.pad(road, 1), np.pad(grounded, 1)
	height, width = road.shape
	road_around = np.zeros(road.shape, int)
	ground_around = np.zeros(road.shape, int)
	for dy in (-1, 0, 1):
		for dx in (-1, 0, 1):
			if dx or dy:
				road_around += padded_road[1 + dy:1 + dy + height, 1 + dx:1 + dx + width]
				ground_around += padded_ground[1 + dy:1 + dy + height, 1 + dx:1 + dx + width]
	# Only our own pixels: a lone pair's stock corners meet in a median tip, one stock ground pixel between their kerbs.
	comp.flag("stray road pixel", comp.made & comp.own & road & (road_around <= 1) & (ground_around >= 5))
	comp.flag("stray ground pixel", comp.made & comp.own & grounded & (ground_around <= 1) & (road_around >= 5))


@dataclass(frozen=True)
class Boundary:
	"""A line two sides of a join meet at: from @p start along @p direction for 16 units, @p normal toward side A."""

	name: str
	start: tuple[float, float]
	direction: tuple[float, float]
	normal: tuple[float, float]
	tiles: tuple[tuple[int, int], ...] = ()


def boundaries(scene: Scene) -> list[Boundary]:
	"""Each tile edge two road tiles share, and each bent half's inner end."""
	found: list[Boundary] = []
	places = {tile.at for tile in scene.tiles}
	for at in sorted(places):
		for edge in (1, 2):
			if neighbour(at, edge) not in places:
				continue
			base_x, base_y = 16 * at[0], 16 * at[1]
			if edge == 2:
				found.append(Boundary(f"edge {at} SW", (base_x + 16.0, float(base_y)), (0.0, 1.0), (-1.0, 0.0), (at, neighbour(at, edge))))
			else:
				found.append(Boundary(f"edge {at} SE", (float(base_x), base_y + 16.0), (1.0, 0.0), (0.0, -1.0), (at, neighbour(at, edge))))
	for tile in scene.tiles:
		for edge, _ in tile.bends:
			depth = half_depth(edge)
			line = edge_line(edge) + (depth if edge in (0, 3) else -depth)
			inward = 1.0 if edge in (0, 3) else -1.0
			base_x, base_y = 16 * tile.at[0], 16 * tile.at[1]
			if edge in (0, 2):
				found.append(Boundary(f"half end {tile.at} edge {edge}", (base_x + line, float(base_y)), (0.0, 1.0), (-inward, 0.0)))
			else:
				found.append(Boundary(f"half end {tile.at} edge {edge}", (float(base_x), base_y + line), (1.0, 0.0), (0.0, -inward)))
	return found


def extents(t: np.ndarray, where: np.ndarray) -> tuple[float, float] | None:
	if not where.any():
		return None
	return float(t[where].min()), float(t[where].max())


def grain_step(light: np.ndarray, across: np.ndarray, a: np.ndarray, b: np.ndarray) -> tuple[float, float] | None:
	"""tone_step between the pixels of masks @p a and @p b."""
	return tone_step((light[a], across[a]), (light[b], across[b]))


def tone_step(a: tuple[np.ndarray, np.ndarray], b: tuple[np.ndarray, np.ndarray]) -> tuple[float, float] | None:
	"""The steps in mean brightness and in its spread between pixel sets @p a and @p b, each a brightness and a distance
	across the road per pixel, compared bin by bin of that distance and pixel weighted, or None when the bins both sets fill
	hold too few pixels to tell."""
	bins_a, bins_b = (np.floor(np.abs(side[1]) / GRAIN_BIN).astype(int) for side in (a, b))
	mean_steps, weights = [], []
	residuals: dict[str, list[np.ndarray]] = {"a": [], "b": []}
	for value in np.intersect1d(bins_a, bins_b):
		in_a, in_b = a[0][bins_a == value], b[0][bins_b == value]
		mean_steps.append(abs(in_a.mean() - in_b.mean()))
		weights.append(min(len(in_a), len(in_b)))
		if len(in_a) >= 2 and len(in_b) >= 2:
			residuals["a"].append(in_a - in_a.mean())
			residuals["b"].append(in_b - in_b.mean())
	if sum(weights) < STOP_PIXELS:
		return None
	mean_step = float(np.average(mean_steps, weights=weights))
	if not residuals["a"]:
		return mean_step, 0.0
	spread_a, spread_b = (float(np.sqrt(np.mean(np.concatenate(residuals[side]) ** 2))) for side in ("a", "b"))
	return mean_step, abs(spread_a - spread_b)


@cache
def stock_tone(roadside: str, label: int) -> tuple[list[tuple[np.ndarray, np.ndarray]], tuple[float, float]]:
	"""The brightness and distance across of the stock pixels our sprites read for @p label, the X straight's then the
	Y straight's, and the tone_step between them."""
	light = palette_light()
	x, y = tile_points(1)
	sides = []
	for axis in ("x", "y"):
		pool = class_pool(roadside, axis, label)
		across = (y - 8 if axis == "x" else x - 8) * (label not in KERB_CLASSES)
		sides.append((light[road_source(roadside, axis)][pool], across[pool]))
	return sides, tone_step(*sides) or (0.0, 0.0)


def check_tone(comp: Composite, near: Nearest, roadside: str, light: np.ndarray) -> None:
	"""Generated asphalt and kerbs across the whole scene against the stock pixels they read, in mean and in spread, each
	against the nearer straight's, since a sprite reads one straight's pixels."""
	classes = (LABEL_ROAD, LABEL_KERB_LIT, LABEL_KERB_DARK) if roadside == "paved" else (LABEL_ROAD,)
	for label in classes:
		mask = comp.own & (comp.label == label) & (near.road >= 0)
		references, natural = stock_tone(roadside, label)
		across = near.across * (label not in KERB_CLASSES)
		steps = [tone_step((light[comp.picture][mask], across[mask]), reference) for reference in references]
		if None in steps:
			continue
		step = (min(one[0] for one in steps), min(one[1] for one in steps))
		for kind, value, limit in (("tone", step[0], natural[0] + TONE_MARGIN), ("grain spread", step[1], natural[1] + TONE_SPREAD_MARGIN)):
			if value > limit:
				comp.flag(f"class {label} {kind} off the stock by {value:.1f}", mask)


@cache
def stock_grain_step(roadside: str, label: int) -> tuple[float, float]:
	"""The largest grain_step of @p label's pixels, mean and spread, between two neighbouring GRAIN_STRIP stretches of
	OpenGFX's straights on @p roadside."""
	light = palette_light()
	x, y = tile_points(1)
	largest = [0.0, 0.0]
	for axis in ("x", "y"):
		colours, labels = road_source(roadside, axis), road_source(roadside, axis, True)
		along, across = (x, y - 8) if axis == "x" else (y, x - 8)
		pixel_light = light[colours]
		members = class_pool(roadside, axis, label) if label in KERB_CLASSES else labels == label
		across = across * (label not in KERB_CLASSES)
		for start in range(16):
			first = members & (np.mod(along - start, 16) < GRAIN_STRIP)
			second = members & (np.mod(along - start - GRAIN_STRIP, 16) < GRAIN_STRIP)
			step = grain_step(pixel_light, across, first, second)
			if step is not None:
				largest = [max(largest[0], step[0]), max(largest[1], step[1])]
	return largest[0], largest[1]


def carry(near: Nearest, roads: list[Road], boundary: Boundary, t: np.ndarray) -> np.ndarray:
	"""Each pixel's place along @p boundary carried there along its road: the boundary point where that road's across
	equals the pixel's, on the stretch round the road's centre where that across is steady. A pixel whose road does
	not cross the boundary keeps its own place @p t."""
	carried = t.copy()
	steps = np.linspace(0, 16, 641)
	line = np.array(boundary.start) + steps[:, None] * np.array(boundary.direction)
	for number, road in enumerate(roads):
		mine = near.road == number
		if not mine.any():
			continue
		across = road_across(road, line - 16 * np.array(road.at))[0]
		centre = int(np.argmin(np.abs(across)))
		steady = np.sign(np.diff(across))
		if centre == len(steps) - 1 or steady[centre] == 0:
			continue
		# The stretch round the road's centre where its across keeps rising or falling, all of its band.
		breaks = np.nonzero(steady != steady[centre])[0]
		first = int(breaks[breaks < centre].max() + 1) if (breaks < centre).any() else 0
		last = int(breaks[breaks > centre].min()) if (breaks > centre).any() else len(steps) - 1
		stretch = slice(first, last + 1)
		if across[stretch].min() > 0 or across[stretch].max() < 0:
			continue
		order = np.argsort(across[stretch])
		carried[mine] = np.interp(near.across[mine], across[stretch][order], steps[stretch][order])
	return carried


def check_boundary(comp: Composite, near: Nearest, roads: list[Road], boundary: Boundary, roadside: str,
	palette_light: np.ndarray, stock_corner: bool) -> None:
	"""The road's and the asphalt's extents along @p boundary either side, carried to the line along each pixel's road
	(carry), and the asphalt's and kerbs' brightness either side. @p stock_corner: one side is OpenGFX's corner, T or
	crossroads."""
	offset_x, offset_y = comp.gx - boundary.start[0], comp.gy - boundary.start[1]
	t = offset_x * boundary.direction[0] + offset_y * boundary.direction[1]
	n = offset_x * boundary.normal[0] + offset_y * boundary.normal[1]
	carried_raw = carry(near, roads, boundary, t)
	# Within a unit of a tile's corner its diamond is a pixel or two wide, too few to place an edge by.
	carried = np.clip(carried_raw, VERTEX, 16 - VERTEX)
	span = (t >= 0) & (t <= 16) & (near.road >= 0)
	sides = {"A": span & (n > 0) & (n <= STRIP), "B": span & (n < 0) & (n >= -STRIP)}
	tolerance = TOLERANCE / screen_scale(np.array(boundary.direction)) + 0.25
	classes = {"road": np.isin(comp.label, ROAD_LABELS), "asphalt": np.isin(comp.label, ASPHALT_LABELS)}
	for name, members in classes.items():
		a, b = extents(carried, sides["A"] & members), extents(carried, sides["B"] & members)
		if a is None and b is None:
			continue
		where = (sides["A"] | sides["B"]) & members
		if a is None or b is None:
			if where.sum() >= STOP_PIXELS:
				comp.flag(f"{name} stops at {boundary.name}", where)
			continue
		if abs(a[0] - b[0]) > tolerance or abs(a[1] - b[1]) > tolerance:
			comp.flag(f"{name} edge steps at {boundary.name} ({a[0]:.1f}..{a[1]:.1f} to {b[0]:.1f}..{b[1]:.1f})", where)
	grain_sides = {"A": span & (n > 0) & (n <= GRAIN_STRIP), "B": span & (n < 0) & (n >= -GRAIN_STRIP)}
	light = palette_light[comp.picture]
	for name, label in (("asphalt", LABEL_ROAD), ("lit kerb", LABEL_KERB_LIT), ("dark kerb", LABEL_KERB_DARK)):
		members = comp.label == label
		across = near.across
		if label in KERB_CLASSES:
			# A stock corner's kerb rounds into its other road and shades unlike the straights stock_grain_step measures.
			if stock_corner:
				continue
			members &= comp.made | (np.abs(near.across) <= KERB_INNER)
			across = np.zeros_like(near.across)
		a, b = grain_sides["A"] & members, grain_sides["B"] & members
		# Stock sprites either side, as a lone pair's clipped corners, step as OpenGFX steps. Nothing generated to judge.
		if not (comp.own & (a | b)).any():
			continue
		step = grain_step(light, across, a, b)
		if step is None:
			continue
		stock_mean, stock_spread = stock_grain_step(roadside, label)
		margin = KERB_GRAIN_MARGIN if label in KERB_CLASSES else GRAIN_MARGIN
		if step[0] > stock_mean + margin:
			comp.flag(f"{name} brightness steps {step[0]:.1f} at {boundary.name}", a | b)
		if step[1] > stock_spread + margin:
			comp.flag(f"{name} grain spread steps {step[1]:.1f} at {boundary.name}", a | b)


def dash_components(label: np.ndarray) -> list[tuple[np.ndarray, np.ndarray]]:
	"""Each 8-connected run of dash pixels, as its rows and columns."""
	remaining = label == DASH
	found = []
	for start in zip(*np.nonzero(remaining)):
		if not remaining[start]:
			continue
		stack, rows, columns = [start], [], []
		remaining[start] = False
		while stack:
			row, column = stack.pop()
			rows.append(row)
			columns.append(column)
			for dy in (-1, 0, 1):
				for dx in (-1, 0, 1):
					r, c = row + dy, column + dx
					if 0 <= r < label.shape[0] and 0 <= c < label.shape[1] and remaining[r, c]:
						remaining[r, c] = False
						stack.append((r, c))
		found.append((np.array(rows), np.array(columns)))
	return found


def dash_axis(rows: np.ndarray, columns: np.ndarray) -> np.ndarray:
	"""A dash's long direction on screen, its pixels' principal axis."""
	spread = np.cov(np.stack([columns, rows]).astype(float)) if len(rows) > 1 else np.eye(2)
	return np.linalg.eigh(np.atleast_2d(spread))[1][:, -1]


def check_dashes(comp: Composite) -> None:
	"""Each dash's nearest neighbour sits DASH_SPACING away on screen, a nearer one a broken or doubled dash and a
	farther one a dropped dash, and the gaps either side of it match within DASH_EVEN_STRAIGHT, DASH_EVEN_BEND or,
	beside a stock dash, DASH_EVEN_STOCK."""
	dashes = dash_components(comp.label)
	if len(dashes) < 2:
		return
	centres = np.array([(columns.mean() / comp.zoom, rows.mean() / comp.zoom) for rows, columns in dashes])
	offsets = centres[None, :, :] - centres[:, None, :]
	gaps = np.hypot(*offsets.transpose(2, 0, 1))
	np.fill_diagonal(gaps, np.inf)
	# A dash's neighbours on its own road lie along its length. One beside it lies on a parallel road.
	axes = np.array([dash_axis(rows, columns) for rows, columns in dashes])
	along = np.abs((offsets * axes[:, None, :]).sum(2)) / np.maximum(gaps, 1e-9)
	gaps = np.where(along >= DASH_ALONG, gaps, np.inf)
	for n, (rows, columns) in enumerate(dashes):
		if not comp.own[rows, columns].any():
			continue
		order = np.argsort(gaps[n])
		nearest = gaps[n][order[0]]
		if not np.isfinite(nearest):
			continue
		where = np.zeros(comp.label.shape, bool)
		where[rows, columns] = True
		if nearest < DASH_SPACING[0] or nearest > DASH_SPACING[1]:
			comp.flag(f"dash {nearest:.1f} px from the next", where)
			continue
		if len(order) < 2 or not np.isfinite(gaps[n][order[1]]):
			continue
		first, second = centres[order[0]] - centres[n], centres[order[1]] - centres[n]
		# Only a neighbour on the far side of the dash makes a pair of gaps along the road.
		if (first * second).sum() > -0.5 * np.hypot(*first) * np.hypot(*second):
			continue
		straight = (first * second).sum() < -0.985 * np.hypot(*first) * np.hypot(*second)
		beside_stock = any(not comp.own[dashes[order[k]]].any() for k in (0, 1))
		limit = DASH_EVEN_STRAIGHT if straight else (DASH_EVEN_STOCK if beside_stock else DASH_EVEN_BEND)
		if abs(gaps[n][order[1]] - nearest) > limit:
			comp.flag(f"dash gaps {nearest:.1f} and {gaps[n][order[1]]:.1f} px", where)


def straight_beyond(at: tuple[int, int], edge: int) -> Tile:
	return Tile(neighbour(at, edge), "straight", axis=STRAIGHT_AXIS[edge])


def run_on(at: tuple[int, int], track: str, end: int) -> Tile:
	"""The parallel piece a diagonal end runs on into, both ends diagonal."""
	return Tile(neighbour(at, PIECE_EDGES[track][end]), "piece", PARALLEL[track])


def spread(track: str, end: int, kind: str) -> tuple[str, str]:
	return (kind, "diagonal") if end == 0 else ("diagonal", kind)


def scenes() -> list[Scene]:
	"""Every kind of join the pieces make: stock to stock as the control, a run, each spread into a straight and its
	straight on, a straight bent at both ends, each V, each square end and the pairs."""
	origin = (0, 0)
	found = [Scene("control: stock straights", (Tile(origin, "straight", axis="x"), Tile((1, 0), "straight", axis="x")))]
	for track in TRACKS:
		first, second = PIECE_EDGES[track]
		found.append(Scene(f"run {track}", (Tile(origin, "piece", track), run_on(origin, track, 0), run_on(origin, track, 1))))
		for end in (0, 1):
			edge = PIECE_EDGES[track][end]
			across = neighbour(origin, edge)
			bent = Tile(across, "straight", axis=STRAIGHT_AXIS[edge], bends=((edge ^ 2, track),))
			piece = Tile(origin, "piece", track, spread(track, end, "straight"))
			found.append(Scene(f"spread {track} end {end}", (piece, run_on(origin, track, 1 - end), bent, straight_beyond(across, edge))))
			partner = v_partner(track, end)
			square = (Tile(origin, "piece", track, spread(track, end, "square")), run_on(origin, track, 1 - end))
			mouth = EDGE_BITS[edge ^ 2]
			junction_bits = (STRAIGHT_BITS["y"] if STRAIGHT_AXIS[edge] == "x" else STRAIGHT_BITS["x"]) | mouth
			partner_bits = sum(EDGE_BITS[partner_edge] for partner_edge in PIECE_EDGES[partner])
			# A square end meets what no bend spreads into: a junction or crossroads, a stock straight standing in for a
			# slope's foot, a lone piece's stock corner, and nothing at a dead end.
			for name, beyond in (("junction", (Tile(across, "stock", bits=junction_bits),)),
				("crossroads", (Tile(across, "stock", bits=15),)), ("straight", (straight_beyond(origin, edge),)),
				("lone corner", (Tile(across, "stock", bits=partner_bits, lone=True),)), ("open end", ())):
				found.append(Scene(f"square {track} end {end} at a {name}", (*square, *beyond)))
			partner_end = PIECE_EDGES[partner].index(edge ^ 2)
			v_scene = (Tile(origin, "piece", track, spread(track, end, "v")), run_on(origin, track, 1 - end),
				Tile(across, "piece", partner, spread(partner, partner_end, "v")), run_on(across, partner, 1 - partner_end))
			found.append(Scene(f"V {track} end {end} with {partner}", v_scene))
	for axis, (low_edge, high_edge) in (("y", (3, 1)), ("x", (0, 2))):
		for low_track in EDGE_PIECES[low_edge ^ 2]:
			for high_track in EDGE_PIECES[high_edge ^ 2]:
				low_at, high_at = neighbour(origin, low_edge), neighbour(origin, high_edge)
				low_end = PIECE_EDGES[low_track].index(low_edge ^ 2)
				high_end = PIECE_EDGES[high_track].index(high_edge ^ 2)
				tiles = (Tile(origin, "straight", axis=axis, bends=((low_edge, low_track), (high_edge, high_track))),
					Tile(low_at, "piece", low_track, spread(low_track, low_end, "straight")), run_on(low_at, low_track, 1 - low_end),
					Tile(high_at, "piece", high_track, spread(high_track, high_end, "straight")),
					run_on(high_at, high_track, 1 - high_end))
				found.append(Scene(f"straight {axis} between {low_track} and {high_track}", tiles))
	for low, high, step in (("upper", "lower", (1, -1)), ("left", "right", (1, 1))):
		# A dual carriageway's pair tiles lie a tile corner apart, its median running on through the corner between them.
		pairs = [(step[0] * n, step[1] * n) for n in (-1, 0, 1)]
		singles = {run_on(at, track, end) for at in pairs for track in (low, high) for end in (0, 1)} - {
			Tile(at, "piece", track) for at in pairs for track in (low, high)}
		run = (*(Tile(at, "piece", track) for at in pairs for track in (low, high)), *sorted(singles, key=lambda tile: tile.at))
		found.append(Scene(f"pair {low} and {high}", run))
	for low, high in (("upper", "lower"), ("left", "right")):
		halves = (Tile(origin, "stock", bits=bits, clip=track) for bits, track in CORNER_TRACKS.items() if track in (low, high))
		found.append(Scene(f"lone pair {low} and {high}", (*halves, *(straight_beyond(origin, edge) for edge in range(4)))))
	# The carriageways of a pair run end together, each bending into its own straight road.
	pair_end = (Tile(origin, "piece", "upper", ("diagonal", "straight")), Tile(origin, "piece", "lower", ("diagonal", "straight")),
		run_on(origin, "upper", 0), run_on(origin, "lower", 0), Tile((-1, 1), "piece", "upper"), Tile((-1, 1), "piece", "lower"),
		Tile(neighbour(origin, 3), "straight", axis="y", bends=((1, "upper"),)), straight_beyond(neighbour(origin, 3), 3),
		Tile(neighbour(origin, 2), "straight", axis="x", bends=((0, "lower"),)), straight_beyond(neighbour(origin, 2), 2))
	found.append(Scene("pair ending at straights", pair_end))
	return found


@cache
def palette_light() -> np.ndarray:
	palette = np.array(Image.open(PALETTE_SOURCE).getpalette()[:768], float).reshape(-1, 3)
	return palette @ np.array([0.299, 0.587, 0.114])


def check_scene(scene: Scene, roadside: str, zoom: int, light: np.ndarray) -> Composite:
	comp = composite(scene, roadside, zoom)
	roads = scene_roads(scene)
	near = nearest_roads(comp, roads)
	check_bands(comp, near, roadside, zoom)
	check_strays(comp)
	check_tone(comp, near, roadside, light)
	stock_corners = {tile.at for tile in scene.tiles if tile.kind == "stock" and tile.bits not in STRAIGHT_BITS.values()}
	for boundary in boundaries(scene):
		check_boundary(comp, near, roads, boundary, roadside, light, not stock_corners.isdisjoint(boundary.tiles))
	check_dashes(comp)
	return comp


def check(zooms: tuple[int, ...] = (1, 2), roadsides: tuple[str, ...] = ("grass", "paved")) -> int:
	"""Run every scene and print each flag with its count and first place in tile (0, 0)'s points. Returns the count of
	flagged scene, roadside and zoom runs."""
	light = palette_light()
	failed = 0
	for scene in scenes():
		for roadside in roadsides:
			for zoom in zooms:
				comp = check_scene(scene, roadside, zoom, light)
				if not comp.flags:
					continue
				failed += 1
				for kind, points in comp.flags.items():
					print(f"{scene.name}, {roadside} {zoom}x: {kind}: {len(points)} px, first at {points[0]}")
	print(f"seams: {failed} flagged runs")
	return failed


def sheet(names: list[str], roadside: str, zoom: int, out: str) -> None:
	"""The named scenes in colours side by side, for a look through peek.py."""
	palette = Image.open(PALETTE_SOURCE).getpalette()
	pictures = [composite(scene, roadside, zoom).picture for scene in scenes() if scene.name in names]
	height = max(picture.shape[0] for picture in pictures)
	width = sum(picture.shape[1] + 8 for picture in pictures)
	canvas = np.zeros((height, width), np.uint8)
	column = 0
	for picture in pictures:
		canvas[:picture.shape[0], column:column + picture.shape[1]] = picture
		column += picture.shape[1] + 8
	image = Image.fromarray(canvas, "P")
	image.putpalette(palette)
	image.convert("RGB").save(out)


# road_land.h's street lamps and roadside trees per road bits (NW 1, SW 2, SE 4, NE 8): sprite and the box's north
# corner in tile points. A piece tile reads its corner's bits, a pair reads RoadDetailLayout's one median lamp.
LAMP_NE, LAMP_SW, TREE = 0x57E, 0x57F, 0x1212
LAMPS = {
	3: ((LAMP_SW, 1, 8),), 5: ((LAMP_SW, 1, 8), (LAMP_NE, 14, 8)), 6: ((LAMP_NE, 8, 1),), 9: ((LAMP_SW, 8, 14),),
	10: ((LAMP_SW, 8, 14), (LAMP_NE, 8, 1)), 12: ((LAMP_NE, 8, 1),), 15: ((LAMP_NE, 8, 8),),
}
TREES = {
	3: ((TREE, 0, 2), (TREE, 3, 9), (TREE, 10, 12)),
	5: ((TREE, 0, 2), (TREE, 0, 10), (TREE, 12, 2), (TREE, 12, 10)),
	6: ((TREE, 10, 0), (TREE, 3, 3), (TREE, 0, 10)),
	9: ((TREE, 12, 2), (TREE, 9, 9), (TREE, 2, 12)),
	10: ((TREE, 2, 0), (TREE, 10, 0), (TREE, 2, 12), (TREE, 10, 12)),
	12: ((TREE, 2, 0), (TREE, 9, 3), (TREE, 12, 10)),
	15: (),
}
STRAIGHT_BITS = {"x": 10, "y": 5}
# A detail's foot clears the asphalt by at least this, so it stands on the kerb or beyond, and by at most FOOT_REACH, so
# it stands on the paved roadside's pavement strip (STRIP_HALF_WIDTH), not on the grass past it.
FOOT_CLEARANCE = 0.5
FOOT_REACH = STRIP_HALF_WIDTH - BAND_HALF_WIDTH - 0.5


def foot_fits(clear: float) -> bool:
	return FOOT_CLEARANCE <= clear <= FOOT_REACH


@cache
def foot(sprite: int) -> tuple[float, float]:
	"""Where @p sprite's lowest pixels meet the ground, in tile points from the point it is drawn at."""
	image, xoffs, yoffs = stock()[sprite]
	pixels = np.array(image)
	rows, columns = np.nonzero(pixels)
	bottom = rows.max()
	screen_x = xoffs + columns[rows == bottom].mean() + 0.5
	screen_y = yoffs + bottom + 0.5
	return (screen_y - screen_x / 2) / 2, (screen_y + screen_x / 2) / 2


def clearance(roads: list[Road], point: tuple[float, float]) -> float:
	"""How far @p point stands outside the asphalt of every road on its tile, negative on the asphalt."""
	at = np.array([point])
	nearest_edge = np.inf
	for road in roads:
		if road.region is not None and not road.region(at[:, 0], at[:, 1])[0]:
			continue
		nearest = nearest_indices(at, road.line.points)[0]
		across = float(((at[0] - road.line.points[nearest]) * road.line.normals[nearest]).sum())
		nearest_edge = min(nearest_edge, abs(across) - BAND_HALF_WIDTH)
	return nearest_edge


def junction_clearance(junction: "Junction", point: tuple[float, float]) -> float:
	"""How far @p point stands outside @p junction's asphalt on its own tile as diagonal_junctions paints it, the corner
	rounds and capped ends included, negative on the asphalt."""
	from diagonal_junctions import asphalt_clearance

	return asphalt_clearance(junction, point)


def spot_clearance(roads: list[Road], junctions: tuple["Junction", ...], point: tuple[float, float]) -> float:
	"""@p point's clearance from the tile's roads, and from every junction the tile can take."""
	return min([clearance(roads, point), *(junction_clearance(junction, point) for junction in junctions)])


def moved_spot(roads: list[Road], junctions: tuple["Junction", ...], sprite: int, spot: tuple[int, int]) -> tuple[int, int] | None:
	"""The box corner nearest @p spot, on the tile, whose foot clears every road and junction by FOOT_CLEARANCE."""
	offset = foot(sprite)
	options = sorted((abs(x - spot[0]) + abs(y - spot[1]), (x, y)) for x in range(15) for y in range(15))
	for _, (x, y) in options:
		if foot_fits(spot_clearance(roads, junctions, (x + offset[0], y + offset[1]))):
			return x, y
	return None


# RoadDetailLayout's own spots in road_cmd.cpp: a single piece's lamp and trees by track, on the pavement strip clear
# of every end it can draw (moved_spot found each from the stock corner's), and a lone pair's lamp on its median.
PIECE_LAMPS = {"upper": ((LAMP_SW, 8, 9),), "lower": ((LAMP_NE, 8, 6),), "left": ((LAMP_SW, 5, 8),),
	"right": ((LAMP_NE, 6, 4),)}
PIECE_TREES = {
	"upper": ((TREE, 10, 2), (TREE, 7, 8), (TREE, 1, 11)), "lower": ((TREE, 10, 2), (TREE, 4, 6), (TREE, 2, 10)),
	"left": ((TREE, 2, 2), (TREE, 3, 5), (TREE, 10, 10)), "right": ((TREE, 2, 2), (TREE, 6, 4), (TREE, 10, 10)),
}
LONE_PAIR_LAMPS = {"upper": ((LAMP_NE, 3, 13),), "left": ((LAMP_NE, 13, 13),)}
# A junction tile's lamps and trees in road_cmd.cpp: those of its two roads that still stand on the strip, closer ones
# dropped, so each road's row carries on across it as a stock T tile's does. A mixed tile's by its piece and the end of
# it at the joint, a V tile's by its joint. The upper piece's tree at (1, 11) would stand on a 45 degree gore's
# rounded kerb, which clearance does not model, so a mixed upper tile joined at end 1 drops it.
JUNCTION_MIXED_LAMPS = {
	("upper", 0): ((LAMP_SW, 8, 14),), ("upper", 1): ((LAMP_NE, 14, 8),), ("lower", 0): ((LAMP_SW, 1, 8),),
	("lower", 1): ((LAMP_NE, 8, 1),), ("left", 0): ((LAMP_SW, 8, 14),), ("left", 1): ((LAMP_SW, 1, 8),),
	("right", 0): ((LAMP_NE, 8, 1),), ("right", 1): ((LAMP_NE, 14, 8),),
}
JUNCTION_MIXED_TREES = {
	("upper", 0): ((TREE, 2, 12), (TREE, 10, 12)), ("upper", 1): ((TREE, 12, 2), (TREE, 12, 10)),
	("lower", 0): ((TREE, 0, 2), (TREE, 0, 10)), ("lower", 1): ((TREE, 2, 0), (TREE, 10, 0)),
	("left", 0): ((TREE, 2, 12), (TREE, 10, 12)), ("left", 1): ((TREE, 0, 2), (TREE, 0, 10)),
	("right", 0): ((TREE, 2, 0), (TREE, 10, 0)), ("right", 1): ((TREE, 12, 2), (TREE, 12, 10)),
}
JUNCTION_V_LAMPS = {0: ((LAMP_SW, 8, 9),), 1: ((LAMP_NE, 8, 6),), 2: ((LAMP_SW, 5, 8),), 3: ((LAMP_SW, 8, 9),)}
JUNCTION_V_TREES = {
	0: ((TREE, 10, 2), (TREE, 7, 8), (TREE, 10, 10)), 1: ((TREE, 10, 2), (TREE, 2, 2), (TREE, 6, 4)),
	2: ((TREE, 4, 6), (TREE, 2, 10), (TREE, 2, 2)), 3: ((TREE, 7, 8), (TREE, 1, 11), (TREE, 10, 10)),
}
Spots = tuple[tuple[int, int, int], ...]


def spot_tiles() -> list[tuple[str, list[Road], tuple["Junction", ...], Spots, Spots]]:
	"""Each tile a diagonal road draws its own details on, with its roads, every junction it can take, and the lamps and
	trees it stands."""
	from diagonal_junctions import MIXED_KINDS, mixed, v_tile

	tiles: list[tuple[str, list[Road], tuple[Junction, ...], Spots, Spots]] = []
	for track in TRACKS:
		for ends in (("diagonal", "diagonal"), *((spread(track, end, kind)) for end in (0, 1) for kind in ("straight", "v"))):
			roads = roads_of(Tile((0, 0), "piece", track, ends))
			tiles.append((f"{track} {ends}", roads, (), PIECE_LAMPS[track], PIECE_TREES[track]))
	for edge in range(4):
		for track in EDGE_PIECES[edge ^ 2]:
			axis = STRAIGHT_AXIS[edge]
			roads = roads_of(Tile((0, 0), "straight", axis=axis, bends=((edge, track),)))
			bits = STRAIGHT_BITS[axis]
			tiles.append((f"straight {axis} bent at edge {edge} into {track}", roads, (), LAMPS[bits], TREES[bits]))
	for first, second in (("upper", "lower"), ("left", "right")):
		pair = [*roads_of(Tile((0, 0), "piece", first)), *roads_of(Tile((0, 0), "piece", second))]
		tiles.append((f"pair {first} and {second}", pair, (), LAMPS[15], ()))
		lone = [road for bits, track in CORNER_TRACKS.items() if track in (first, second)
			for road in roads_of(Tile((0, 0), "stock", bits=bits, clip=track))]
		tiles.append((f"lone pair {first} and {second}", lone, (), LONE_PAIR_LAMPS[first], ()))
	for track in TRACKS:
		for end in (0, 1):
			joint = PIECE_EDGES[track][end]
			mixed_roads = [*roads_of(Tile((0, 0), "piece", track)), *roads_of(Tile((0, 0), "straight", axis=STRAIGHT_AXIS[joint]))]
			kinds = tuple(mixed(track, joint, kind) for kind in range(len(MIXED_KINDS)))
			tiles.append((f"mixed {track} joined at end {end}", mixed_roads, kinds, JUNCTION_MIXED_LAMPS[track, end], JUNCTION_MIXED_TREES[track, end]))
	for joint, (first, second) in EDGE_PIECES.items():
		v = [*roads_of(Tile((0, 0), "piece", first)), *roads_of(Tile((0, 0), "piece", second))]
		kinds = tuple(v_tile(joint, kind) for kind in range(4))
		tiles.append((f"V at joint {joint}", v, kinds, JUNCTION_V_LAMPS[joint], JUNCTION_V_TREES[joint]))
	return tiles


def check_spots() -> list[tuple[str, str, tuple[int, int], tuple[int, int] | None]]:
	"""Every lamp or tree a diagonal road's tile stands whose foot is closer than FOOT_CLEARANCE to its asphalt, a
	junction's corner rounds included, or past its pavement strip (foot_fits), with the nearest spot that fits."""
	moves = []
	for name, roads, junctions, lamps, trees in spot_tiles():
		for kind, spots in (("lamp", lamps), ("tree", trees)):
			for sprite, x, y in spots:
				offset = foot(sprite)
				if foot_fits(spot_clearance(roads, junctions, (x + offset[0], y + offset[1]))):
					continue
				moves.append((name, kind, (x, y), moved_spot(roads, junctions, sprite, (x, y))))
	return moves
