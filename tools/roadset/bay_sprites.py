# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow", "scipy"]
# ///
"""Cut the lay-by sprites from Gemini's pictures of a drive-through bus or truck stop whose road widens into the pavement.

Each look's art/road_stops/<look>/<axis>/gemini_picked.png is Gemini's redraw of the reference.png bay_mockup.py sent:
three tiles of OpenGFX's straight road along one axis, the stop in the middle, with the widening, its line and the
stop's furniture sketched on. `uv run bay_sprites.py` writes each look's preview_4x.png beside its pictures, and
light_sprites.py takes bay_sprites(look) into road_lights.grf. The geometry matches road_bay.cpp. The cut is DEPTH
deep while Gemini drew the bay PICTURE_DEPTH deep. Needs grfcodec and the system OpenGFX.
"""
import argparse
import functools
import sys
import zlib
from collections.abc import Callable
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from junction_sprites import (
	CANON, PALE_YELLOW_SLOTS, PAINT_ZOOM, STRAIGHT_ROADS, ZOOMS, desaturated, nearest, ogfx_sprites, palette_rgb,
	scaled, tile_points, to_lab,
)
from regular_furniture import (
	Raster, Solid, distinct_faces, dot_problems, face_medians, face_problems, face_samples, face_slots, gentle,
	outline_problems, pooled, ramp_steps, raster, regular_colours, shade_edges, sibling_problems,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
from gemini_cut import GRASS_GREENS, grain, grain_steps  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "art/road_stops"

# Tile units across the road: OpenGFX's kerbs, and the widened kerbs on a stop tile, which leave a strip of pavement.
KERB_LOW, KERB_HIGH = 3.5, 12.5
DEPTH = 3.0
# How deep the bay was sketched in the pictures Gemini redrew. The bare reference the cut compares against must match it.
PICTURE_DEPTH = 2.0
# Along a straight road beside a stop, how far the taper reaches, road_bay.cpp's LEAD_UNITS.
LEAD = 6.0
# How far from the old kerb line Gemini's line paint can sit, in tile units.
LINE_BAND = 0.6
# Each line's marks: length and gap in tile units, a whole number of units apart so every mark covers the same pixels,
# and how many, centred on the stop tile with none across a tile edge, where two ground sprites would split it. A dash
# ending right on an edge still put a pixel on the next tile's sprite, so each mark stops short of it.
LINE_MARKS = {"dotted": (0.5, 0.5, 22), "dashed": (1.75, 1.25, 7)}
LINE_WIDTH = 0.4
AXES = ("x", "y")
# The three tiles of a picture by their place along the axis: the road before the stop, the stop, the road after.
TILES = (-1, 0, 1)
SIDES = ("low", "high")

# Gemini's 16:9 picture at 1K, holding the three tiles at REFERENCE_SCALE with HEADROOM pixels above for the furniture.
REFERENCE_SIZE = (1376, 768)
REFERENCE_SCALE = 9
HEADROOM = 18
STRIP_SIZE = (128, 63 + HEADROOM)
REFERENCE_AT = ((REFERENCE_SIZE[0] - STRIP_SIZE[0] * REFERENCE_SCALE) // 2, (REFERENCE_SIZE[1] - STRIP_SIZE[1] * REFERENCE_SCALE) // 2)
# The stop tile's top corner in the strip at normal zoom, where its sprites' offsets count from.
STOP_TOP = (63, 16 + HEADROOM)

BLUE = (0, 0, 255)
# What a new reference is sketched on. Gemini tints shelter glass with the backdrop behind it: pure blue turned it cyan
# and white turned it white, while a muted slate gives the X picture's blue grey and blends into the roof's edge.
BACKDROP = (100, 116, 140)
BACKDROP_NAME = "muted slate blue"
# backdrop_mask: the border it fits the background to, and how far from that a colour may sit, under the roofs' 40.
BORDER = 16
GROUND_DISTANCE = 26
SKETCH_ASPHALT = (78, 78, 80)
SKETCH_KERB = (176, 176, 172)
SKETCH_YELLOW = (240, 214, 90)
SKETCH_GLASS = (168, 196, 214)
SKETCH_GLASS_SIDE = (132, 160, 180)
SKETCH_ROOF = (58, 66, 78)
SKETCH_POST = (120, 120, 124)
SKETCH_SIGN = (236, 236, 232)
SKETCH_SIGN_EDGE = (40, 92, 164)
# The parts in the company colour, sketched and asked for in plain red so the cut can find them.
SKETCH_KEY = (196, 48, 40)
SKETCH_KEY_SIDE = (150, 36, 30)
SKETCH_WALL = (204, 204, 198)
SKETCH_WALL_SIDE = (164, 164, 160)
SKETCH_FENCE = (150, 152, 150)
SKETCH_LAMP = (240, 200, 70)
SKETCH_BRICK = (150, 58, 46)
SKETCH_POSTER = (246, 168, 64)
SKETCH_PLANTER = ((178, 174, 166), (150, 146, 140), (128, 124, 118))
SKETCH_FLOWERS = ((214, 66, 46), (86, 132, 58), (70, 112, 48))
SKETCH_SIGNAL = ((240, 186, 40), (226, 170, 30), (190, 140, 24))
SKETCH_WOOD = ((176, 132, 80), (150, 108, 62), (124, 88, 50))
SKETCH_CRATES_ORANGE = ((240, 140, 50), (220, 118, 36), (184, 96, 28))
SKETCH_CRATES_BLUE = ((136, 186, 226), (112, 164, 208), (90, 136, 178))
SKETCH_BOLLARD = ((40, 40, 40), (236, 196, 40), (200, 164, 30))
SKETCH_BOLLARD_BAND = ((40, 40, 40), (40, 40, 40), (32, 32, 32))
# A bollard's stripes from the ground up, one unit each, yellow at the foot and under the black cap as Gemini drew them.
BOLLARD_BANDS = (SKETCH_BOLLARD, SKETCH_BOLLARD_BAND, SKETCH_BOLLARD)
ALL_FACES = frozenset({"top", "along", "end"})

YELLOW_SATURATION = 0.55
# What furniture may be drawn in: greys, blue greys, yellows and reds. Not the company colour ramp, which the glass
# picks too, so another company's colour would show in patches. Not the sky blues, which speckle the roof's edge.
FURNITURE_SLOTS = [*range(1, 16), *range(16, 24), *range(63, 69), *range(42, 48)]
# The truck sheds' bottle green walls, open to truck furniture alone, since a few dark greys of the bus shelters map to it.
SHED_SLOTS = [*FURNITURE_SLOTS, *range(96, 102)]
# Gemini paints the company colour parts plain red, which ends up on these slots and nothing else does.
KEY_SLOTS = range(42, 48)
COMPANY_SLOTS = range(198, 206)
GREYS = [*range(1, 16), *range(16, 24)]
WARM_YELLOWS = [*range(50, 53), *range(63, 69), *range(186, 198)]
# What each part of the furniture can be drawn in. Only the key part reaches the key reds, so a flower or a poster red
# never turns company colour, and each part grains along its own slots.
PART_SLOTS = {
	"furniture": FURNITURE_SLOTS,
	"shed_green": SHED_SLOTS,
	"glass": [*GREYS, *range(32, 37)],
	"key": [*GREYS, *KEY_SLOTS],
	"post": GREYS,
	"lamp": [*GREYS, *range(63, 69)],
	"poster": [*GREYS, *WARM_YELLOWS, *range(162, 167)],
	"planter": [*GREYS, *range(32, 37), *GRASS_GREENS, *range(179, 185), *range(162, 166), *range(186, 190)],
	"shed_yellow": [*GREYS, *WARM_YELLOWS],
	"pallet": [*GREYS, *range(32, 40), *range(53, 56), *range(186, 190), *range(149, 154)],
	"bollard": [*range(1, 16), *range(50, 53), *range(63, 69), *range(55, 60)],
}
# The bay floor's red: each of OpenGFX's gutter greys takes the brick red of its lightness, BRICK_LIFT steps up, since
# red asphalt is lighter than black and at the grey's own lightness the floor read brown.
BRICK_SLOTS = range(72, 80)
BRICK_LIFT = 1
# A truck bay's loading box, after the mockup the user picked: a border HATCH_BORDER units out from the old kerb line,
# half a unit so it is one clean pixel row at normal zoom, and stripes running into it, HATCH_WIDTH wide every
# HATCH_PITCH of 3 * along - across, which the view draws as 1:1 pixel diagonals, straight at every zoom. Both are
# painted on the floor in the traffic yellow HATCH_RAMP[1], since Gemini's thin dashes average to mustard at sprite
# scale. HATCH_GRAIN of the paint steps a shade down or up the ramp, gemini_cut.grain's share.
HATCH_BORDER = (0.1, 0.6)
HATCH_PITCH = 6.0
HATCH_WIDTH = 1.0
HATCH_RAMP = (65, 67, 68)
HATCH_GRAIN = 0.35
# A canonical pixel this much darker than the median around it is a chain-link wire.
WIRE_DARKER = 12.0
# A pixel with at least this share of its canonical pixels on a wire is a fence post, per paint zoom.
POST_SHARES = {1: 0.4, 2: 0.5}
# The share from which a pixel is fence mesh.
MESH_SHARE = 0.1
# Lab distance from the reference past which a pixel counts as Gemini's change.
CHANGED = 14.0
GRAIN = 0.8
GRAIN_SPAN = 5
GRAIN_LIMIT = 16.0

Point = tuple[float, float]
Polygon = list[Point]
Box = tuple[float, float, float, float, float, float]  # along from, along to, across from, across to, bottom, top
Colour = tuple[int, int, int]
# The pavement the widening leaves on each side, in tile units across, where the furniture stands.
FURNITURE_STRIPS = {"low": (0.25, 1.25), "high": (14.75, 15.75)}


@dataclass(frozen=True)
class Look:
	"""One direction for the user: the taper's shape, the line along the bay's edge and the stop's furniture."""

	taper: Callable[[float], float]
	line: str
	furniture: str
	prompt: str
	stop: str = "bus"
	floor: str = "plain"


@dataclass(frozen=True)
class Sketched:
	"""A furniture box with its top, along side and end colours in the sketch, the PART_SLOTS its cut takes, and the
	faces that keep Gemini's drawing as a picture or as marks (regular_furniture.Solid)."""

	box: Box
	top: Colour
	along: Colour
	end: Colour
	part: str = "furniture"
	picture: frozenset[str] = frozenset()
	marks: frozenset[str] = frozenset()


def shaded(box: Box, shades: tuple[Colour, Colour, Colour], part: str, picture: frozenset[str] = frozenset()) -> Sketched:
	return Sketched(box, *shades, part, picture)


def bollard(along: float, middle: float) -> list[Sketched]:
	"""A bollard 3 units tall in its BOLLARD_BANDS, bottom band first."""
	box = (along, along + 0.5, middle - 0.25, middle + 0.25)
	return [shaded((*box, float(k), k + 1.0), shades, "bollard") for k, shades in enumerate(BOLLARD_BANDS)]


def straight(u: float) -> float:
	return u


def curved(u: float) -> float:
	return u * u * (3 - 2 * u)


def bay_depth(look: Look, along: float) -> float:
	"""The share of DEPTH the bay is cut into the pavement at @p along units from the stop tile's low edge."""
	if 0 <= along <= 16:
		return 1.0
	beyond = -along if along < 0 else along - 16
	return look.taper(max(0.0, 1 - beyond / LEAD))


def world(axis: str, along: float, across: float) -> Point:
	return (along, across) if axis == "x" else (across, along)


def strip_point(axis: str, along: float, across: float, z: float = 0.0) -> Point:
	"""A point's place in the strip at normal zoom, continuous, its pixel centres at half units."""
	x, y = world(axis, along, across)
	return STOP_TOP[0] + 1 + 2 * (y - x), STOP_TOP[1] + x + y - 0.5 - z


def tile_top(axis: str, tile: int) -> tuple[int, int]:
	"""The strip pixel a tile's ground sprite at offset (-31, 0) counts its offset from."""
	x, y = world(axis, 16 * tile, 0)
	return STOP_TOP[0] + 2 * (y - x), STOP_TOP[1] + x + y


def across_of(side: str, depth: float) -> float:
	return KERB_LOW - depth if side == "low" else KERB_HIGH + depth


def bay_polygon(look: Look, side: str, depth: float, samples: int = 97) -> Polygon:
	"""The widening on one side in (along, across), from the outer end of one taper to the other's."""
	alongs = np.linspace(-LEAD, 16 + LEAD, samples)
	kerb = KERB_LOW if side == "low" else KERB_HIGH
	outer = [(a, across_of(side, depth * bay_depth(look, a))) for a in alongs]
	return outer + [(a, kerb) for a in alongs[::-1]]


def kerb_polygon(look: Look, side: str, depth: float, width: float = 0.35, samples: int = 97) -> Polygon:
	alongs = np.linspace(-LEAD, 16 + LEAD, samples)
	outward = -1 if side == "low" else 1
	inner = [(a, across_of(side, depth * bay_depth(look, a))) for a in alongs]
	return inner + [(a, c + outward * width) for a, c in inner[::-1]]


def line_marks(look: Look, side: str) -> list[Polygon]:
	"""The marks along the bay's edge with the lane, on the old kerb line, where the bay is at least a third deep."""
	if look.line == "none":
		return []
	length, gap, count = LINE_MARKS[look.line]
	first = 8 - ((count - 1) * (length + gap) + length) / 2
	inner = KERB_LOW - 0.15 if side == "low" else KERB_HIGH + 0.15
	outer = inner - LINE_WIDTH if side == "low" else inner + LINE_WIDTH
	marks = []
	for k in range(count):
		along = first + k * (length + gap)
		marks.append([(along, inner), (along + length, inner), (along + length, outer), (along, outer)])
	return marks


def furniture_boxes(look: Look, side: str) -> list[Sketched]:
	"""The furniture's sketch as boxes, back to front, so a later box covers an earlier one where they overlap."""
	strip = FURNITURE_STRIPS[side]
	middle = sum(strip) / 2
	walls = (4.0, 12.0, *strip, 0.0, 10.0)
	roof = (3.7, 12.3, strip[0] - 0.1, strip[1] + 0.25, 10.0, 11.0)
	glass = Sketched(walls, SKETCH_GLASS, SKETCH_GLASS, SKETCH_GLASS_SIDE, "glass", ALL_FACES)
	key_roof = Sketched(roof, SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE, "key")
	sign_post = Sketched((14.05, 14.35, middle - 0.15, middle + 0.15, 0.0, 12.0), SKETCH_POST, SKETCH_POST, SKETCH_POST, "post")
	sign_plate = Sketched((13.6, 14.8, middle - 0.08, middle + 0.08, 9.0, 12.5), SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE, "key",
		frozenset({"along"}))
	lamp = [
		Sketched((7.0, 7.25, middle - 0.12, middle + 0.12, 0.0, 14.0), SKETCH_POST, SKETCH_POST, SKETCH_POST, "lamp"),
		Sketched((6.8, 7.6, middle - 0.2, middle + 0.2, 13.5, 14.5), SKETCH_LAMP, SKETCH_LAMP, SKETCH_LAMP, "lamp"),
	]
	fences = [Sketched(fence, SKETCH_FENCE, SKETCH_FENCE, SKETCH_FENCE) for fence in mesh_boxes(look, side)]
	shed_walls = (2.0, 6.4, *strip, 0.0, 8.0)
	shed_roof = Sketched((1.8, 6.6, strip[0] - 0.1, strip[1] + 0.2, 8.0, 9.0), SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE, "key")
	inside = (strip[0] + 0.1, strip[1] - 0.1)
	if look.furniture == "shelter":
		roof_blue = Sketched(roof, SKETCH_ROOF, SKETCH_ROOF, SKETCH_ROOF)
		return [Sketched(walls, SKETCH_GLASS, SKETCH_GLASS, SKETCH_GLASS_SIDE), roof_blue]
	if look.furniture == "shed":
		front = frozenset({"along"}) if side == "low" else frozenset()
		shed = Sketched(shed_walls, SKETCH_WALL, SKETCH_WALL, SKETCH_WALL_SIDE, marks=front)
		return [replace(part, part="shed_green") for part in (*fences, shed, shed_roof, *lamp)]
	if look.furniture == "shelter_sign":
		return [replace(part, part="furniture") for part in (glass, key_roof, sign_post, sign_plate)]
	if look.furniture == "shelter_planter":
		planter = shaded((0.7, 3.3, *inside, 0.0, 1.5), SKETCH_PLANTER, "planter", ALL_FACES)
		flowers = shaded((0.8, 3.2, inside[0] + 0.05, inside[1] - 0.05, 1.5, 2.8), SKETCH_FLOWERS, "planter", ALL_FACES)
		poster = Sketched((11.9, 12.05, *inside, 1.5, 8.5), SKETCH_POSTER, SKETCH_POSTER, SKETCH_POSTER, "poster", ALL_FACES)
		return [planter, flowers, glass, poster, key_roof, sign_post, sign_plate]
	if look.furniture == "shed_pallets":
		# Gemini drew the door and window on the front, the face toward the road on the far side.
		front = frozenset({"along"}) if side == "low" else frozenset()
		shed = replace(shaded(shed_walls, SKETCH_SIGNAL, "shed_yellow"), marks=front)
		pallets = [
			shaded((8.0, 9.5, *strip, 0.0, 0.6), SKETCH_WOOD, "pallet"),
			shaded((8.1, 9.4, *inside, 0.6, 3.0), SKETCH_CRATES_ORANGE, "pallet", ALL_FACES),
			shaded((9.9, 11.4, *strip, 0.0, 0.6), SKETCH_WOOD, "pallet"),
			shaded((10.0, 11.3, *inside, 0.6, 2.4), SKETCH_CRATES_BLUE, "pallet", ALL_FACES),
		]
		return [*fences, *bollard(0.4, middle), shed, shed_roof, *lamp, *pallets, *bollard(15.1, middle)]
	post = (10.85, 11.15, middle - 0.15, middle + 0.15, 0.0, 12.0)
	sign = (10.4, 11.6, middle - 0.08, middle + 0.08, 9.0, 12.5)
	return [Sketched(post, SKETCH_POST, SKETCH_POST, SKETCH_POST), Sketched(sign, SKETCH_SIGN, SKETCH_SIGN, SKETCH_SIGN_EDGE)]


def mesh_boxes(look: Look, side: str) -> list[Box]:
	"""The furniture's see-through parts: a chain-link fence along the back of the far pavement. Gemini never drew the
	near one where sketched on the Y stop, and there it would cover the trucks in the near bay."""
	if look.furniture not in ("shed", "shed_pallets") or side != "low":
		return []
	strip = FURNITURE_STRIPS[side]
	outer = (strip[0], strip[0] + 0.2)
	# Gemini runs the fence the whole tile long and leaves it out where the shed stands.
	return [(0.0, 1.8, *outer, 0.0, 6.0), (6.6, 16.0, *outer, 0.0, 6.0)]


def box_faces(axis: str, box: Box) -> list[tuple[str, Polygon]]:
	"""A box's three faces the view shows, in strip pixels: its top, and its sides facing high x and high y."""
	a0, a1, c0, c1, bottom, height = box
	if axis == "x":
		x0, x1, y0, y1 = a0, a1, c0, c1
	else:
		x0, x1, y0, y1 = c0, c1, a0, a1
	def at(x: float, y: float, z: float) -> Point:
		return STOP_TOP[0] + 1 + 2 * (y - x), STOP_TOP[1] + x + y - 0.5 - z

	top = [at(x0, y0, height), at(x1, y0, height), at(x1, y1, height), at(x0, y1, height)]
	face_x = [at(x1, y0, bottom), at(x1, y1, bottom), at(x1, y1, height), at(x1, y0, height)]
	face_y = [at(x0, y1, bottom), at(x1, y1, bottom), at(x1, y1, height), at(x0, y1, height)]
	# The face along the road takes the "along" colour, the end face the "across" one.
	along_face, end_face = (face_y, face_x) if axis == "x" else (face_x, face_y)
	return [("top", top), ("along", along_face), ("end", end_face)]


@functools.cache
def ground_strip(axis: str) -> np.ndarray:
	"""OpenGFX's straight road on the three tiles, a palette image of the strip at normal zoom."""
	ogfx = ogfx_sprites()
	image, xoffs, yoffs = ogfx[STRAIGHT_ROADS[axis]]
	if (xoffs, yoffs) != (-31, 0):
		raise SystemExit(f"OpenGFX's straight road sits at {(xoffs, yoffs)}, where the strip assumes (-31, 0)")
	strip = np.zeros(STRIP_SIZE[::-1], np.uint8)
	sprite = np.asarray(image)
	for tile in TILES:
		left, top = tile_top(axis, tile)
		region = strip[top:top + 31, left - 31:left + 33]
		np.copyto(region, sprite, where=sprite != 0)
	return strip


@functools.cache
def own_tile(axis: str) -> np.ndarray:
	"""Where a tile's own ground sprite at offset (-31, 0) draws at normal zoom. Its box in the strip also holds corners
	of the tiles before and after, which a piece must leave alone, since the next tile need not be a taper."""
	image, _, _ = ogfx_sprites()[STRAIGHT_ROADS[axis]]
	return np.asarray(image) != 0


def palette_image(indices: np.ndarray) -> Image.Image:
	palette = palette_rgb()
	image = Image.fromarray(indices.astype(np.uint8), "P")
	image.putpalette([value for colour in palette for value in colour])
	return image


def reference(look: Look, axis: str, furniture: bool = True, backdrop: tuple[int, int, int] = BACKDROP) -> Image.Image:
	"""The strip at REFERENCE_SCALE on @p backdrop: OpenGFX's ground smoothed up, the look's guides drawn sharp on it at PICTURE_DEPTH."""
	ground = palette_image(ground_strip(axis))
	rgb = ground.convert("RGB")
	scale = REFERENCE_SCALE
	size = (STRIP_SIZE[0] * scale, STRIP_SIZE[1] * scale)
	smooth = rgb.resize(size, Image.Resampling.BICUBIC).filter(ImageFilter.GaussianBlur(scale / 3))
	over = 4
	sketch = smooth.resize((size[0] * over, size[1] * over), Image.Resampling.NEAREST)
	draw = ImageDraw.Draw(sketch)
	unit = scale * over

	def polygon(points: Polygon, colour: tuple[int, int, int], z: float = 0.0) -> None:
		draw.polygon([(px * unit, py * unit) for px, py in (strip_point(axis, a, c, z) for a, c in points)], fill=colour)

	for side in SIDES:
		polygon(bay_polygon(look, side, PICTURE_DEPTH), SKETCH_BRICK if look.floor == "red" else SKETCH_ASPHALT)
		polygon(kerb_polygon(look, side, PICTURE_DEPTH), SKETCH_KERB)
		for mark in line_marks(look, side):
			polygon(mark, SKETCH_YELLOW)
	ground_mask = Image.fromarray((ground_strip(axis) != 0).astype(np.uint8) * 255).resize(size, Image.Resampling.NEAREST)
	mask = ground_mask.resize((size[0] * over, size[1] * over), Image.Resampling.NEAREST)
	if furniture:
		mask_draw = ImageDraw.Draw(mask)
		# Back furniture first, so the front one, nearer the viewer, draws over the road in front of it.
		for side in SIDES:
			for sketched in furniture_boxes(look, side):
				for name, face in box_faces(axis, sketched.box):
					colour = {"top": sketched.top, "along": sketched.along, "end": sketched.end}[name]
					points = [(px * unit, py * unit) for px, py in face]
					draw.polygon(points, fill=colour)
					mask_draw.polygon(points, fill=255)
	tile = sketch.resize(size, Image.Resampling.LANCZOS)
	mask_small = mask.resize(size, Image.Resampling.BOX).point(lambda v: 255 if v >= 128 else 0)
	canvas = Image.new("RGB", REFERENCE_SIZE, backdrop)
	canvas.paste(tile, REFERENCE_AT, mask_small)
	return canvas


LOOKS = {
	"dotted_shelter": Look(
		straight, "dotted", "shelter",
		"A short straight diagonal taper at each end. A dotted yellow line of small square dots runs along the bay's "
		"edge with the lane. On the narrow strip of pavement the widening leaves, a slim modern bus shelter stands "
		"exactly in the sketched box: thin grey frame, clear glass walls with a pale blue tint, a flat dark blue roof. "
		"Both shelters' glass is the same pale blue grey.",
	),
	"dashed_pole": Look(
		curved, "dashed", "pole",
		"A smooth curved S-shaped taper at each end. A dashed yellow line of short dashes runs along the bay's edge "
		"with the lane. On the narrow strip of pavement the widening leaves, a single bus stop sign stands exactly "
		"where sketched: a thin grey pole with a small white and blue sign plate on top. No shelter.",
	),
	"plain_shelter": Look(
		curved, "none", "shelter",
		"A smooth curved S-shaped taper at each end. No line or marking at all along the bay: only the widened asphalt "
		"and the new kerb. On the narrow strip of pavement the widening leaves, a slim modern bus shelter stands "
		"exactly in the sketched box: thin grey frame, clear glass walls with a pale blue tint, a flat dark blue roof.",
	),
	"loading_dashed": Look(
		straight, "dashed", "pole",
		"A short straight diagonal taper at each end. A dashed yellow line of short dashes runs along the bay's edge "
		"with the lane. On the narrow strip of pavement the widening leaves, on each side of the road, a loading zone "
		"sign stands exactly where sketched, two signs in all: a thin grey pole with a small square blue sign plate "
		"showing a simple white truck. No shelter, no bus sign.",
		stop="truck",
	),
	"truck_shed": Look(
		straight, "dashed", "shed",
		"A short straight diagonal taper at each end. A dashed yellow line of short dashes runs along the bay's edge "
		"with the lane. On the narrow strip of pavement the widening leaves, on each side of the road, an industrial "
		"loading corner stands exactly where sketched: a small industrial shed of corrugated metal painted dark bottle "
		"green, scuffed and dirty near the ground, with a small window and a steel door, under a flat roof in one plain "
		"even bright red, a tall street lamp with a warm yellow light, and a "
		"low chain-link wire fence on thin dark posts along the outer edge of the far pavement, the sketched length "
		"beside the shed. The roof is the only red. No shelter, no bus sign.",
		stop="truck",
	),
	"bus_shelter_sign": Look(
		straight, "dotted", "shelter_sign",
		"A short straight diagonal taper at each end. A dotted yellow line of small square dots runs along the bay's "
		"edge with the lane. On the narrow strip of pavement the widening leaves, on each side of the road, exactly "
		"where sketched: a slim modern bus shelter with a dark grey frame, clear glass walls with a pale blue tint, a "
		"flat roof in one plain even bright red, a wooden bench inside and a lit advertising poster in its end wall "
		"showing a colourful picture in blues and greens. Beside it a bus stop sign: a thin grey pole with a square "
		"plate in the same plain bright red showing a simple white bus. The roof and the sign plate are the only red.",
	),
	"bus_red_floor": Look(
		straight, "dotted", "shelter_planter",
		"A short straight diagonal taper at each end. A dotted yellow line of small square dots runs along the bay's "
		"edge with the lane. On the narrow strip of pavement the widening leaves, on each side of the road, exactly "
		"where sketched: a slim modern bus shelter with a dark grey frame, clear glass walls with a pale blue tint, a "
		"flat roof in one plain even bright red and a wooden bench inside. Its end wall, sketched orange, holds a "
		"brightly lit advertising poster glowing in warm orange and yellow with a colourful picture. Before the shelter, "
		"where sketched, a low grey concrete planter box full of scarlet and orange flowers among green leaves. Beside "
		"the shelter a bus stop sign: a thin grey pole with a square plate in the same plain bright red showing a simple "
		"white bus. The roof and the sign plate are the only plain bright red.",
		floor="red",
	),
	"truck_hatched": Look(
		straight, "dashed", "shed_pallets",
		"A short straight diagonal taper at each end. A dashed yellow line of short dashes runs along the bay's edge "
		"with the lane, the only marking on the bay. On the narrow strip of pavement the widening leaves, on each side "
		"of the road, an industrial loading corner stands exactly where sketched: a small industrial shed of corrugated "
		"metal painted bright warm signal yellow, scuffed near the ground, with a small window and a dark grey steel "
		"door, under a flat roof in one plain even bright red; a tall street lamp, switched off, its grey head with a small "
		"pale yellow lens and no glow or halo; two wooden pallets, each loaded with a neat stack of square crates, orange "
		"crates on one and light blue crates on the other; a short bollard striped yellow and black at each end of the "
		"pavement; and a low chain-link fence of see-through wire mesh on thin dark posts along the outer edge of the far "
		"pavement, the sketched length, never a solid wall. The roof is the only red. No shelter, no bus sign.",
		stop="truck", floor="hatched",
	),
}
def picture_dir(look: str, axis: str) -> Path:
	return ART / look / axis


def backdrop_mask(picture: np.ndarray) -> np.ndarray:
	"""The background. Gemini paints another shade than the reference's, often with a soft gradient, and the shelter
	roofs come close to a blue one, so the ground is a plane fitted to the picture's border and only colours near it count."""
	height, width = picture.shape[:2]
	ys, xs = np.mgrid[0:height, 0:width]
	border = np.zeros((height, width), bool)
	border[:BORDER], border[-BORDER:], border[:, :BORDER], border[:, -BORDER:] = True, True, True, True
	terms = np.stack([np.ones(border.sum()), xs[border], ys[border]], axis=1)
	coefficients, *_ = np.linalg.lstsq(terms, picture[border], rcond=None)
	ground = np.stack([np.ones_like(xs), xs, ys], axis=-1) @ coefficients
	return np.linalg.norm(picture - ground, axis=-1) < GROUND_DISTANCE


def register(picture: np.ndarray, target: np.ndarray) -> tuple[int, int, int, int]:
	"""The box in Gemini's picture that holds the strip, found by where its ground best overlaps the reference's.

	The furniture can change shape, so only what is not backdrop in both counts.
	"""
	left, top = REFERENCE_AT
	width, height = STRIP_SIZE[0] * REFERENCE_SCALE, STRIP_SIZE[1] * REFERENCE_SCALE
	step = 6
	small = (width // step, height // step)
	target_crop = Image.fromarray((~backdrop_mask(target)[top:top + height, left:left + width]).astype(np.uint8) * 255)
	target_small = np.asarray(target_crop.resize(small, Image.Resampling.BOX), float) / 255
	solid = Image.fromarray((~backdrop_mask(picture)).astype(np.uint8) * 255)

	def box_of(scale: float, dx: int, dy: int) -> tuple[int, int, int, int]:
		w, h = round(width * scale), round(height * scale)
		cx, cy = left + width / 2 + dx, top + height / 2 + dy
		return round(cx - w / 2), round(cy - h / 2), round(cx - w / 2) + w, round(cy - h / 2) + h

	def score(box: tuple[int, int, int, int]) -> float:
		crop = np.asarray(solid.crop(box).resize(small, Image.Resampling.BOX), float) / 255
		return 1 - np.abs(crop - target_small).mean()

	candidates = [(s, dx, dy) for s in np.arange(0.95, 1.051, 0.01) for dx in range(-30, 31, 3) for dy in range(-30, 31, 3)]
	scale, dx, dy = max(candidates, key=lambda c: score(box_of(*c)))
	finer = [(s, x, y) for s in (scale - 0.005, scale, scale + 0.005) for x in range(dx - 2, dx + 3) for y in range(dy - 2, dy + 3)]
	best = max(finer, key=lambda c: score(box_of(*c)))
	if score(box_of(*best)) < 0.93 or max(abs(best[1]), abs(best[2])) >= 30:
		raise SystemExit(f"Gemini's strip moved or rescaled past the search ({best}, match {score(box_of(*best)):.3f}): pick another picture")
	return box_of(*best)


@functools.cache
def canonical(look: str, axis: str) -> tuple[np.ndarray, np.ndarray]:
	"""Gemini's strip and the reference's without furniture, both at CANON pixels a normal zoom pixel."""
	folder = picture_dir(look, axis)
	picture = Image.open(folder / "gemini_picked.png").convert("RGB")
	if picture.size != REFERENCE_SIZE:
		picture = picture.resize(REFERENCE_SIZE, Image.Resampling.LANCZOS)
	target = Image.open(folder / "reference.png").convert("RGB")
	box = register(np.asarray(picture).astype(float), np.asarray(target).astype(float))
	print(f"{look} {axis}: strip at {box}")
	size = (STRIP_SIZE[0] * CANON, STRIP_SIZE[1] * CANON)
	canon = np.asarray(picture.crop(box).resize(size, Image.Resampling.BOX)).astype(float)
	# Older pictures were sketched on blue, so the bare strip takes the backdrop their reference has.
	red, green, blue = np.asarray(target)[0, 0].tolist()
	bare = reference(LOOKS[look], axis, furniture=False, backdrop=(red, green, blue))
	left, top = REFERENCE_AT
	strip = bare.crop((left, top, left + STRIP_SIZE[0] * REFERENCE_SCALE, top + STRIP_SIZE[1] * REFERENCE_SCALE))
	return canon, np.asarray(strip.resize(size, Image.Resampling.BOX)).astype(float)


def blocks(canon: np.ndarray, zoom: int) -> np.ndarray:
	"""The canonical strip averaged to @p zoom pixels a normal zoom pixel."""
	block = CANON // zoom
	height, width = canon.shape[0] // block, canon.shape[1] // block
	return canon.reshape(height, block, width, block, 3).mean((1, 3))


def is_yellow(rgb: np.ndarray) -> np.ndarray:
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	return (r > 140) & (g > 0.6 * r) & (b < 0.7 * g) & (r - b > 60)


def grain_of(ground: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""Each ground pixel's lightness against the ground round it at normal zoom, OpenGFX's speckle."""
	opaque = ground != 0
	luma = palette[ground].mean(2)
	pad = GRAIN_SPAN // 2

	def box_sum(values: np.ndarray) -> np.ndarray:
		return np.lib.stride_tricks.sliding_window_view(np.pad(values, pad), (GRAIN_SPAN, GRAIN_SPAN)).sum((2, 3))

	weight = opaque.astype(float)
	mean = box_sum(luma * weight) / np.maximum(box_sum(weight), 1)
	return np.where(opaque, np.clip(luma - mean, -GRAIN_LIMIT, GRAIN_LIMIT), 0.0)


@functools.cache
def road_rows(axis: str) -> dict[float, np.ndarray]:
	"""The plain stop tile's OpenGFX indices in each quarter unit row across, keyed by the row's centre."""
	left, top = tile_top(axis, 0)
	tile = ground_strip(axis)[top:top + 31, left - 31:left + 33]
	xs, ys = tile_points(1)
	across = ys if axis == "x" else xs
	centres = np.round(across * 8) / 8
	return {float(c): tile[(centres == c) & (tile != 0)] for c in np.unique(centres[tile != 0])}


def picked(pool: np.ndarray, columns: np.ndarray, rows: np.ndarray) -> np.ndarray:
	"""One pool pixel for each strip pixel, by a hash of its place, so the copies show no repeat."""
	return pool[((columns * 73856093) ^ (rows * 19349663)) % len(pool)]


def bay_ground(look: Look, axis: str, tile: int, side: str) -> tuple[np.ndarray, np.ndarray]:
	"""One tile's bay at normal zoom, clear but for the moved kerb and the floor inside it, and where the floor is.

	The bay is the road's pavement with a hole cut in it (user, 2026-10-22), so both copy the plain road's own pixels.
	Each row of the new kerb takes the matching row of the old one, and the floor takes the dark asphalt by the old kerb,
	in brick red on a red floor.
	"""
	xs, ys = tile_points(1)
	along, across = (xs, ys) if axis == "x" else (ys, xs)
	along = along + 16 * tile
	inside = (along > -LEAD) & (along < 16 + LEAD)
	share = np.where(inside, np.vectorize(lambda a: bay_depth(look, a))(np.clip(along, -LEAD, 16 + LEAD)), 0.0)
	rows_by_centre = road_rows(axis)
	outward = -1 if side == "low" else 1
	kerb_line = KERB_LOW if side == "low" else KERB_HIGH
	# The asphalt's new edge, half a unit short of the cut so the kerb's unit straddles it, never inside the old edge.
	edge = kerb_line + outward * np.maximum(DEPTH * share - 0.5, 0.0)
	beyond = outward * (across - edge)
	own = own_tile(axis)
	kerb = own & (beyond > 0) & (beyond <= 1) & (edge != kerb_line)
	floor = own & (outward * (across - kerb_line) > 0) & (beyond <= 0)
	columns, rows = np.meshgrid(np.arange(64) + 64 * tile, np.arange(31) + 31 * tile)
	indices = np.zeros(own.shape, np.uint8)
	# Each kerb pixel takes the road's kerb row as far out from the old edge as it sits from the new one.
	source = kerb_line + outward * (np.floor(beyond * 4 - 1e-9) + 0.5) / 4
	for centre in np.unique(source[kerb]):
		at = kerb & (source == centre)
		indices[at] = picked(rows_by_centre[float(centre)], columns[at], rows[at])
	gutter = np.concatenate([rows_by_centre[kerb_line - outward * (k + 0.5) / 4] for k in range(4)])
	if look.floor == "red":
		gutter = brick_of(gutter)
	indices[floor] = picked(gutter, columns[floor] + 7, rows[floor] + 3)
	return indices, floor


def brick_of(greys: np.ndarray) -> np.ndarray:
	"""Each grey slot's brick red of the nearest Lab lightness, BRICK_LIFT steps up, so the floor keeps OpenGFX's
	speckle."""
	palette = np.array(palette_rgb())
	bricks = np.array(BRICK_SLOTS)
	brick_lightness = to_lab(palette[bricks].astype(float))[:, 0]
	grey_lightness = to_lab(palette[greys].astype(float))[:, 0]
	step = np.abs(grey_lightness[:, None] - brick_lightness[None, :]).argmin(1) + BRICK_LIFT
	return bricks[np.minimum(step, len(bricks) - 1)].astype(np.uint8)


def ground_piece(look_name: str, axis: str, tile: int, side: str, zoom: int) -> tuple[Image.Image, int, int]:
	"""One tile's widening on one side at @p zoom, alone on a clear sprite at offset (-31 * zoom, 0) before cropping.

	The kerb and floor are bay_ground's at normal zoom, scaled up like OpenGFX's road under them. The line's marks go on
	top at the paint zoom (line_paint). A hatched floor takes the loading box instead of the line.
	"""
	look = LOOKS[look_name]
	paint_zoom = PAINT_ZOOM[zoom]
	xs, ys = tile_points(paint_zoom)
	along, across = (xs, ys) if axis == "x" else (ys, xs)
	along = along + 16 * tile
	kerb_line = KERB_LOW if side == "low" else KERB_HIGH
	indices, floor = bay_ground(look, axis, tile, side)
	marks = np.zeros(xs.shape, np.uint8)
	if look.floor == "hatched":
		out = (-1 if side == "low" else 1) * (across - kerb_line)
		border = (out > HATCH_BORDER[0]) & (out <= HATCH_BORDER[1])
		stripe = (np.floor(3 * along - across + 0.25) % HATCH_PITCH < HATCH_WIDTH) & (out > HATCH_BORDER[1])
		paint = scaled(floor, paint_zoom) & (border | stripe)
		shade = np.random.default_rng(zlib.crc32(f"{look_name} {axis} {tile} {side} {paint_zoom}".encode())).random(paint.shape)
		step = (shade > HATCH_GRAIN / 2).astype(int) + (shade > 1 - HATCH_GRAIN / 2)
		marks[paint] = np.array(HATCH_RAMP)[step[paint]]
	else:
		marks = line_paint(look_name, axis, tile, side, paint_zoom)[0]
	base = scaled(indices, zoom)
	marks = scaled(marks, zoom // paint_zoom)
	return palette_image(np.where(marks != 0, marks, base)), -31 * zoom, 0


@functools.cache
def line_paint(look_name: str, axis: str, tile: int, side: str, paint_zoom: int) -> tuple[np.ndarray, list[tuple[int, int]]]:
	"""The line's marks on one tile's ground sprite at @p paint_zoom, drawn from the sketch in line_colour speckled by
	OpenGFX's grain, and each mark's middle pixel in order along the line, as dot_problems takes them.

	Gemini's own marks wander and change size, and the furniture hid them on the near side. A mark is smaller than a
	pixel at normal zoom and can miss every pixel's middle, so it keeps the pixel under its own.
	"""
	left, top = tile_top(axis, tile)
	ground = ground_strip(axis)[top:top + 31, left - 31:left + 33]
	opaque = scaled(own_tile(axis), paint_zoom)
	over = 4
	xs, ys = tile_points(paint_zoom * over)
	along, across = (xs, ys) if axis == "x" else (ys, xs)
	along = along + 16 * tile
	inside = np.zeros(xs.shape, bool)
	middles = []
	for mark in line_marks(LOOKS[look_name], side):
		a0, a1 = min(a for a, _ in mark), max(a for a, _ in mark)
		c0, c1 = min(c for _, c in mark), max(c for _, c in mark)
		inside |= (along >= a0) & (along < a1) & (across >= c0) & (across < c1)
		middle_along = (a0 + a1) / 2 - 16 * tile
		if not 0 <= middle_along < 16:
			continue
		x, y = world(axis, middle_along, (c0 + c1) / 2)
		middles.append((int(np.floor((2 * (y - x) + 32) * paint_zoom)), int(np.floor((x + y - 0.5) * paint_zoom))))
	height, width = opaque.shape
	painted = inside.reshape(height, over, width, over).mean((1, 3)) >= 0.5
	for column, row in middles:
		painted[row, column] = True
	painted &= opaque
	marks = np.zeros(opaque.shape, np.uint8)
	if painted.any():
		palette = np.array(palette_rgb())
		speckle = scaled(grain_of(ground, palette), paint_zoom)
		colour = line_colour(look_name) + GRAIN * speckle[painted][:, None]
		marks[painted] = nearest(np.clip(colour, 0, 255), palette, PALE_YELLOW_SLOTS)
	return marks, middles


@functools.cache
def line_colour(look_name: str) -> np.ndarray:
	"""The median of Gemini's line paint by the old kerb lines over both axes' pictures at the finest paint zoom,
	desaturated, so every mark at every zoom takes this one colour."""
	finest = max(PAINT_ZOOM.values())
	xs, ys = tile_points(finest)
	colours = []
	for axis in AXES:
		gemini = blocks(canonical(look_name, axis)[0], finest)
		# Furniture on the near pavement rises over the bay on screen, and a yellow shed or poster there passed for paint.
		cover = np.zeros(gemini.shape[:2], bool)
		for side in SIDES:
			cover |= grown(grown(furniture_cut(look_name, axis, side, finest).sketch.mask))
		along_all, across = (xs, ys) if axis == "x" else (ys, xs)
		for tile in TILES:
			left, top = tile_top(axis, tile)
			rows = slice(top * finest, (top + 31) * finest)
			columns = slice((left - 31) * finest, (left + 33) * finest)
			opaque = scaled(own_tile(axis), finest)
			along = along_all + 16 * tile
			reach = (along > -LEAD - 0.5) & (along < 16 + LEAD + 0.5)
			near_kerb = (np.abs(across - KERB_LOW) < LINE_BAND) | (np.abs(across - KERB_HIGH) < LINE_BAND)
			line = opaque & reach & near_kerb & is_yellow(gemini[rows, columns]) & ~cover[rows, columns]
			colours.append(desaturated(gemini[rows, columns][line], YELLOW_SATURATION))
	gathered = np.concatenate(colours)
	if not len(gathered):
		raise SystemExit(f"{look_name}: no picture shows its line")
	return np.median(gathered, axis=0)


def line_problems(look_name: str) -> list[str]:
	"""dot_problems of the line on every ground piece of a look, at each paint zoom."""
	if LOOKS[look_name].floor == "hatched":
		return []
	problems = []
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		for axis in AXES:
			for tile in TILES:
				for side in SIDES:
					marks, middles = line_paint(look_name, axis, tile, side, paint_zoom)
					problems += dot_problems(f"{look_name} {axis} tile {tile} {side} at {paint_zoom}x", marks != 0, middles)
	return problems


def furniture_mask(boxes: list[Box], axis: str, zoom: int) -> np.ndarray:
	"""Where @p boxes are sketched, in strip pixels at @p zoom."""
	size = (STRIP_SIZE[0] * zoom * 4, STRIP_SIZE[1] * zoom * 4)
	mask = Image.new("L", size, 0)
	draw = ImageDraw.Draw(mask)
	unit = zoom * 4
	for box in boxes:
		for _, face in box_faces(axis, box):
			draw.polygon([(px * unit, py * unit) for px, py in face], fill=255)
	return np.asarray(mask.resize((STRIP_SIZE[0] * zoom, STRIP_SIZE[1] * zoom), Image.Resampling.BOX)) >= 128


@functools.cache
def furniture_solids(look_name: str, axis: str, side: str, paint_zoom: int) -> tuple[Solid, ...]:
	"""One side's sketched boxes but the fence mesh, back to front, in strip pixels at @p paint_zoom. A box's copies
	on both sides and axes share a key, so each face pools to one colour."""
	look = LOOKS[look_name]
	meshes = mesh_boxes(look, side)
	solids = []
	for sketched in furniture_boxes(look, side):
		if sketched.box in meshes:
			continue
		faces = tuple((name, tuple((x * paint_zoom, y * paint_zoom) for x, y in points)) for name, points in box_faces(axis, sketched.box))
		height = round(sketched.box[5] - sketched.box[4], 2)
		key = (sketched.part, sketched.top, sketched.along, sketched.end, height)
		colours = (sketched.top, sketched.along, sketched.end)
		solids.append(Solid(faces, colours, sketched.part, key, sketched.picture, sketched.marks))
	return tuple(solids)


@dataclass(frozen=True, eq=False)
class FurnitureCut:
	"""One side's furniture in strip pixels at a paint zoom: Gemini's picture, the pixels it changed from the bare
	reference, the raster of the sketched boxes, and each face key's median colour in this picture."""
	gemini: np.ndarray
	drawn: np.ndarray
	sketch: Raster
	medians: dict


@functools.cache
def furniture_cut(look_name: str, axis: str, side: str, paint_zoom: int) -> FurnitureCut:
	canon, bare = canonical(look_name, axis)
	gemini = blocks(canon, paint_zoom)
	before = blocks(bare, paint_zoom)
	drawn = np.sqrt(((to_lab(gemini) - to_lab(before)) ** 2).sum(-1)) > CHANGED
	drawn &= ~backdrop_mask(gemini)
	solids = list(furniture_solids(look_name, axis, side, paint_zoom))
	sketch = raster(solids, drawn.shape)
	return FurnitureCut(gemini, drawn, sketch, face_medians(canon, drawn, sketch, solids))


@functools.cache
def furniture_targets(look_name: str) -> dict:
	"""Each face key's colour on every side and axis of a look, the median of its pictures' at the finest paint zoom,
	so a roof is one red on every stop and at every zoom. A face only a coarser zoom's raster shows, a planter's rim
	beside its flowers, takes its median there."""
	targets = {}
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		targets |= pooled(furniture_cut(look_name, axis, side, paint_zoom).medians for axis in AXES for side in SIDES)
	return targets


# Each side's furniture box origin in the bay layout of road_bay.cpp, in (x, y) tile units.
FURNITURE_ORIGINS = {("x", "low"): (0, 0), ("x", "high"): (0, 14), ("y", "low"): (0, 0), ("y", "high"): (14, 0)}


@functools.cache
def furniture_indices(look_name: str, axis: str, side: str, paint_zoom: int) -> np.ndarray:
	"""One side's furniture in strip pixels at @p paint_zoom: each sketched box in its sketched outline, its faces in
	their pooled colours (regular_colours), each part grained along its own slots and the key red moved to the
	company colour, each face's edge rows stepped (shade_edges), and the fence's posts and mesh."""
	look = LOOKS[look_name]
	canon, _ = canonical(look_name, axis)
	palette = np.array(palette_rgb())
	cut = furniture_cut(look_name, axis, side, paint_zoom)
	solids = list(furniture_solids(look_name, axis, side, paint_zoom))
	indices = regular_colours(cut.gemini, cut.drawn, cut.sketch, solids, cut.medians, furniture_targets(look_name), palette, PART_SLOTS)
	# A chain-link fence keeps its holes: solid posts and rails, its mesh in a checkerboard like the stock fence's.
	rows, columns = np.indices(indices.shape)
	share, wire_colour = mesh_wires(canon, paint_zoom)
	checker = (rows + columns) % 2 == 0
	fence = grown(furniture_mask(mesh_boxes(look, side), axis, paint_zoom)) & ~cut.sketch.mask
	posts = fence & (share >= POST_SHARES[paint_zoom])
	mesh = fence & ~posts & (share >= MESH_SHARE) & checker
	# A post takes its wires' own colour, the mesh one colour, the median of Gemini's blend over it, lighter like the
	# stock fence's and free of the lane marks behind it.
	if posts.any():
		indices[posts] = nearest(wire_colour[posts], palette, FURNITURE_SLOTS)
	if mesh.any():
		mesh_colour = np.median(cut.gemini[mesh], axis=0)
		indices[mesh] = nearest(mesh_colour[None, :], palette, FURNITURE_SLOTS)[0]
	indices = company_coloured(indices, palette)
	targets = furniture_targets(look_name)
	slots = face_slots(solids, targets, palette, PART_SLOTS, company_coloured)
	indices, slots = distinct_faces(indices, cut.sketch, solids, targets, slots, furniture_ramps())
	steps = {part: gentle(palette, ramp) for part, ramp in furniture_ramps().items()}
	for part in sorted({solid.part for solid in solids}):
		at = np.isin(cut.sketch.solid, [n for n, solid in enumerate(solids) if solid.part == part])
		seed = zlib.crc32(f"{look_name} {axis} {side} {part} {paint_zoom}".encode())
		grained = grain(indices, palette, PART_SLOTS[part], seed=seed, steps=steps[part])
		indices = np.where(at, grained, indices)
	return shade_edges(indices, cut.sketch, solids, slots, furniture_ramps())


@functools.cache
def furniture_ramps() -> dict[str, tuple[np.ndarray, np.ndarray]]:
	"""Each part's next darker and lighter slot within its slots, the key's along the company colour where the key red
	moved to it and along the greys elsewhere."""
	palette = np.array(palette_rgb())
	ramps = {part: grain_steps(palette, slots) for part, slots in PART_SLOTS.items()}
	company_darker, company_lighter = ramp_steps(palette, list(COMPANY_SLOTS))
	key_darker, key_lighter = ramps["key"]
	on_company = np.isin(np.arange(256), list(COMPANY_SLOTS))
	ramps["key"] = (np.where(on_company, company_darker, key_darker), np.where(on_company, company_lighter, key_lighter))
	return ramps


def furniture_piece(look_name: str, axis: str, side: str, zoom: int) -> tuple[Image.Image, int, int]:
	"""One side's furniture at @p zoom, cropped, its offsets from the screen point of its box origin in the bay layout.
	It is cut at PAINT_ZOOM and scaled up like the ground."""
	paint_zoom = PAINT_ZOOM[zoom]
	image = palette_image(scaled(furniture_indices(look_name, axis, side, paint_zoom), zoom // paint_zoom))
	box = image.getbbox()
	if box is None:
		raise SystemExit(f"{look_name} {axis}: no {side} furniture found")
	origin = furniture_origin(axis, side, zoom)
	return image.crop(box), box[0] - origin[0], box[1] - origin[1]


def furniture_problems(look_name: str) -> list[str]:
	"""regular_furniture's checks on every furniture piece of a look, at each paint zoom."""
	look = LOOKS[look_name]
	palette = np.array(palette_rgb())
	problems = []
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		samples: dict = {}
		for axis in AXES:
			for side in SIDES:
				name = f"{look_name} {axis} {side} at {paint_zoom}x"
				indices = furniture_indices(look_name, axis, side, paint_zoom)
				sketch = furniture_cut(look_name, axis, side, paint_zoom).sketch
				solids = list(furniture_solids(look_name, axis, side, paint_zoom))
				fence = grown(furniture_mask(mesh_boxes(look, side), axis, paint_zoom))
				problems += outline_problems(name, indices, sketch, fence)
				problems += face_problems(name, indices, sketch, solids, palette, furniture_ramps())
				face_samples(name, indices, sketch, solids, palette, samples)
		problems += [f"{look_name} at {paint_zoom}x {problem}" for problem in sibling_problems(samples)]
	return problems


def mesh_wires(canon: np.ndarray, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""Each @p zoom pixel's share of canonical pixels on a wire, and those wires' mean colour. Gemini's chain-link wires
	are thinner than a game pixel, so an average blends them into whatever stands behind."""
	luma = canon @ np.array([0.3, 0.59, 0.11])
	surround = np.asarray(Image.fromarray(luma.astype(np.uint8)).filter(ImageFilter.MedianFilter(9))).astype(float)
	wire = luma < surround - WIRE_DARKER
	block = CANON // zoom
	height, width = wire.shape[0] // block, wire.shape[1] // block
	count = wire.reshape(height, block, width, block).sum((1, 3))
	colour_sum = (canon * wire[..., None]).reshape(height, block, width, block, 3).sum((1, 3))
	return count / block**2, colour_sum / np.maximum(count, 1)[..., None]


def company_coloured(indices: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""@p indices with the key red moved onto the company colour by lightness, lifted so a dark roof still reads."""
	out = indices.copy()
	for slot in KEY_SLOTS:
		red, green, blue = palette[slot]
		lightness = 0.3 * red + 0.59 * green + 0.11 * blue
		shade = int(np.clip(round((lightness - 40) / 120 * 7) + 1, 0, 7))
		out[indices == slot] = COMPANY_SLOTS[shade]
	return out


def grown(mask: np.ndarray) -> np.ndarray:
	"""@p mask and every pixel touching it."""
	return np.asarray(Image.fromarray(mask.astype(np.uint8) * 255).filter(ImageFilter.MaxFilter(3))) > 0


def filled(mask: np.ndarray) -> np.ndarray:
	"""@p mask with every hole it encloses filled. The roofs' front edge comes close to a blue backdrop, and a hole
	there lets a vehicle behind show through (user, 2026-10-23: no see-through pixels)."""
	# Pillow 12's floodfill silently does nothing on an image straight from fromarray.
	padded = Image.fromarray(np.pad(mask, 1).astype(np.uint8) * 255).copy()
	ImageDraw.floodfill(padded, (0, 0), 128)
	return np.asarray(padded)[1:-1, 1:-1] != 128


def furniture_origin(axis: str, side: str, zoom: int) -> tuple[int, int]:
	"""The strip pixel at @p zoom of one side's furniture box origin."""
	ox, oy = FURNITURE_ORIGINS[(axis, side)]
	return (STOP_TOP[0] + 2 * (oy - ox)) * zoom, (STOP_TOP[1] + ox + oy) * zoom


def cropped(sprite: tuple[Image.Image, int, int]) -> tuple[Image.Image, int, int]:
	image, xoffs, yoffs = sprite
	box = image.getbbox()
	if box is None:
		raise SystemExit("an empty bay sprite")
	return image.crop(box), xoffs + box[0], yoffs + box[1]


# A sprite at each zoom: image, xoffs, yoffs.
Zoomed = dict[int, tuple[Image.Image, int, int]]


def bay_sprites(look: str) -> list[Zoomed]:
	"""A look's sprites in road_bay.cpp's LayBySprite order for the X axis, then the Y axis.

	Per axis: the stop tile's widening on its low and high side, the taper on a road with the stop at its low end
	(the road after the stop) on both sides, then at its high end (the road before), then the low and high furniture.
	"""
	problems = furniture_problems(look) + line_problems(look)
	if problems:
		raise SystemExit(f"{look}: the regularity checks failed:\n  " + "\n  ".join(problems))
	result = []
	for axis in AXES:
		for side in SIDES:
			result.append({zoom: cropped(ground_piece(look, axis, 0, side, zoom)) for zoom in ZOOMS})
		for tile in (1, -1):
			for side in SIDES:
				result.append({zoom: cropped(ground_piece(look, axis, tile, side, zoom)) for zoom in ZOOMS})
		for side in SIDES:
			result.append({zoom: furniture_piece(look, axis, side, zoom) for zoom in ZOOMS})
	return result


def preview(look: str, sprites: list[Zoomed], zoom: int) -> Image.Image:
	"""Both axes' strips as the game draws them at @p zoom: OpenGFX's road scaled up, the bays and furniture on it."""
	views = []
	for n, axis in enumerate(AXES):
		ground = palette_image(ground_strip(axis)).resize((STRIP_SIZE[0] * zoom, STRIP_SIZE[1] * zoom), Image.Resampling.NEAREST)
		canvas = ground.copy()

		def paste(sprite: tuple[Image.Image, int, int], at: tuple[int, int]) -> None:
			image, xoffs, yoffs = sprite
			canvas.paste(image, (at[0] + xoffs, at[1] + yoffs), image.point(lambda i: 255 if i else 0, "1"))

		base = n * 8
		stop = tile_top(axis, 0)
		for side in range(2):
			paste(sprites[base + side][zoom], (stop[0] * zoom, stop[1] * zoom))
		for k, tile in enumerate((1, -1)):
			at = tile_top(axis, tile)
			for side in range(2):
				paste(sprites[base + 2 + 2 * k + side][zoom], (at[0] * zoom, at[1] * zoom))
		for k, side in enumerate(SIDES):
			paste(sprites[base + 6 + k][zoom], furniture_origin(axis, side, zoom))
		views.append(canvas.convert("RGB"))
	gap = 8 * zoom
	sheet = Image.new("RGB", (sum(v.width for v in views) + gap * 3, max(v.height for v in views) + 2 * gap), BLUE)
	x = gap
	for view in views:
		sheet.paste(view, (x, gap))
		x += view.width + gap
	return sheet


def looks_with_pictures() -> list[str]:
	return [name for name in LOOKS if all((picture_dir(name, axis) / "gemini_picked.png").exists() for axis in AXES)]


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.parse_args()
	for look in looks_with_pictures():
		sprites = bay_sprites(look)
		preview(look, sprites, 4).save(ART / look / "preview_4x.png")
		normal = preview(look, sprites, 1)
		normal.resize((normal.width * 4, normal.height * 4), Image.Resampling.NEAREST).save(ART / look / "preview_1x.png")


if __name__ == "__main__":
	main()
