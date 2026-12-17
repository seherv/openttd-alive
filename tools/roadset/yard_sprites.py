# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow", "scipy"]
# ///
"""Cut the yard stop sprites from Gemini's pictures of bus and truck yards, two bays wide, sketched on OpenGFX's road.

Each art/deep_bays/yards/<kind>/<facing>/<picture>/gemini_picked.png is Gemini's redraw of the reference.png beside it,
which yard_mockup.py sent: a yard 3 deep ("deep") or 1 deep ("single"), the platforms, furniture and markings of DESIGN.md
Yard looks sketched as boxes. The cut takes every Gemini pixel inside a platform's outline for the ground pieces, and
draws each furniture box in its sketched outline and its faces in their colour over every picture of the kind
(regular_furniture.py), checking every piece before it writes anything.
`uv run yard_sprites.py` writes art/deep_bays/yard_sprites{,_2x,_4x}.png, yard_sprites.json and the previews. Needs
grfcodec and the system OpenGFX.

Each sprite's offsets count from its tile's north corner at ground level, where a ground sprite sits at (-31, 0).
"""
import argparse
import functools
import json
import sys
import zlib
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from bay_sprites import (
	ALL_FACES,
	BACKDROP,
	FURNITURE_SLOTS,
	GRAIN,
	HATCH_GRAIN,
	HATCH_PITCH,
	HATCH_RAMP,
	HATCH_WIDTH,
	PART_SLOTS,
	SKETCH_CRATES_BLUE,
	SKETCH_CRATES_ORANGE,
	SKETCH_FENCE,
	SKETCH_FLOWERS,
	SKETCH_GLASS,
	SKETCH_GLASS_SIDE,
	SKETCH_KEY,
	SKETCH_KEY_SIDE,
	SKETCH_LAMP,
	SKETCH_PLANTER,
	SKETCH_POST,
	SKETCH_POSTER,
	SKETCH_SIGNAL,
	SKETCH_WOOD,
	YELLOW_SATURATION,
	backdrop_mask,
	blocks,
	brick_of,
	company_coloured,
	furniture_ramps,
	grain_of,
	grown,
	is_yellow,
	palette_image,
)
from junction_sprites import (
	CANON,
	GRASS,
	PAINT_ZOOM,
	PALE_YELLOW_SLOTS,
	PALETTE_SOURCE,
	STRAIGHT_ROADS,
	ZOOMS,
	desaturated,
	nearest,
	ogfx_sprites,
	palette_rgb,
	road_sprite,
	scaled,
	to_lab,
)

from regular_furniture import (
	Point,
	Raster,
	Solid,
	distinct_faces,
	dot_problems,
	face_medians,
	face_problems,
	face_samples,
	face_slots,
	gentle,
	outline_problems,
	pooled,
	raster,
	regular_colours,
	shade_edges,
	sibling_problems,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
from gemini_cut import grain  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "art/deep_bays"
PICTURES_DIR = ART / "yards"

KINDS = ("bus", "truck")
# The direction from the yard toward the street, as the engine's GetRoadYardFacing gives it.
FACINGS = ("ne", "se", "sw", "nw")
# Each facing's unit step into the yard from the street, in world (x, y).
FORWARD = {"ne": (1, 0), "sw": (-1, 0), "nw": (0, 1), "se": (0, -1)}
# Where the shed stands behind the trucks, so it is full height (user, 2026-10-29). Elsewhere it is dock height.
FULL_SHED = ("ne", "se")
# The pictures of each yard and the tiles from the street that give each place along a bay.
PICTURES = {"deep": 3, "single": 1}
PLACES = {"single": ("single", 0), "entry": ("deep", 0), "middle": ("deep", 1), "head": ("deep", 2)}
BAYS = 2
# The bay each variant is cut from: the left side's outer edge is the leftmost bay's, the right side's the rightmost's.
VARIANT_BAYS = {("left", "outer"): 0, ("left", "inner"): 1, ("right", "inner"): 0, ("right", "outer"): 1, ("head", "all"): 0}

# Gemini's 16:9 picture at 1K holds the yard at REFERENCE_SCALE, with HEADROOM pixels above for the lamps.
REFERENCE_SIZE = (1376, 768)
REFERENCE_SCALE = 7
HEADROOM = 20
MARGIN = 2

# Tile units across a bay from its left edge looking in: the pavements OpenGFX draws, which the platforms raise.
KERB_LEFT, KERB_RIGHT = 3.5, 12.5
PLATFORM_HEIGHT = 1.5
SHED_HEIGHTS = {"full": 9.5, "dock": 5.5}

SKETCH_CONCRETE = ((198, 194, 184), (156, 152, 144), (138, 134, 126))
SKETCH_YELLOW = (240, 214, 90)
SKETCH_BOLLARD = ((236, 196, 40), (214, 172, 30), (184, 146, 24))
SKETCH_BOLLARD_TOP = ((44, 44, 44), (36, 36, 36), (30, 30, 30))
SKETCH_DOOR = ((92, 94, 98), (92, 94, 98), (80, 82, 86))
SKETCH_KERB_STRIP = ((182, 182, 176), (150, 150, 146), (140, 140, 136))

# The paint on each bay's inbound lane, from clear of the centre line's grey fringe at 8.5 to under the right platform,
# from FLOOR_ENTRY to FLOOR_SHORT short of the bay's end: a bus lane runs red under its head platform, a truck's
# hatched box ends before the kerb strip and its bollards. HATCH_LINE is a border's width, one pixel row at normal zoom.
FLOOR_ACROSS = (8.9, KERB_RIGHT + 0.5)
FLOOR_ENTRY = 0.6
FLOOR_SHORT = {"bus": 1.0, "truck": 2.6}
HATCH_LINE = 0.5

# Lab distance from Gemini's ground round the furniture past which a pixel is furniture.
CHANGED = 14.0
# What platforms and kerbs can be drawn in: the plain greys, taken by lightness alone, since Gemini's warm concrete
# sits between a grey and a blue grey in Lab and flips between them pixel by pixel.
GROUND_SLOTS = list(range(1, 16))
LIGHTNESS = np.array([0.299, 0.587, 0.114])
# Lightness away from a face's median past which a pixel is a joint or an edge Gemini drew, kept rather than flattened.
FACE_DETAIL = 20.0
# Gemini's concrete read too grey (user, 2026-12-02), so platforms are drawn at this share of its median over all
# pictures.
GROUND_SHADE = 0.8

Colour = tuple[int, int, int]
Shades = tuple[Colour, Colour, Colour]
Point3 = tuple[float, float, float]


@dataclass(frozen=True)
class Box:
	"""A sketched box in a yard's frame: along from the street, across from the left edge looking in, and height.

	Its shades colour the top, the faces along the bay and the faces across it. Role says which piece cuts it: the
	left or right side of a bay or the head band between them, and layer whether it is ground or furniture. Part names
	the PART_SLOTS a furniture box is drawn in, and picture the faces that keep Gemini's drawing (regular_furniture.Solid).
	Clipped marks the faces that a tile or bay split made, which no picture shows.
	"""

	a0: float
	a1: float
	c0: float
	c1: float
	z0: float
	z1: float
	shades: Shades
	layer: str
	role: str
	bay: int
	part: str = "ground"
	mesh: bool = False
	picture: frozenset[str] = frozenset()
	clipped: frozenset[str] = frozenset()


@dataclass(frozen=True)
class Layout:
	"""A yard of @p bays bays @p depth tiles deep opening toward @p facing, placed so its world points are not negative."""

	facing: str
	bays: int
	depth: int

	@property
	def right(self) -> tuple[int, int]:
		fx, fy = FORWARD[self.facing]
		return fy, -fx

	@functools.cached_property
	def origin(self) -> tuple[float, float]:
		corners = [self.world_raw(a, c) for a in (0, 16 * self.depth) for c in (0, 16 * self.bays)]
		return -min(p[0] for p in corners), -min(p[1] for p in corners)

	def world_raw(self, along: float, across: float) -> tuple[float, float]:
		fx, fy = FORWARD[self.facing]
		rx, ry = self.right
		return along * fx + across * rx, along * fy + across * ry

	def world(self, along: float, across: float) -> tuple[float, float]:
		x, y = self.world_raw(along, across)
		return x + self.origin[0], y + self.origin[1]

	@property
	def extent(self) -> tuple[int, int]:
		"""The yard's size in world units along x and y."""
		along_x = FORWARD[self.facing][0] != 0
		return (16 * self.depth, 16 * self.bays) if along_x else (16 * self.bays, 16 * self.depth)

	@property
	def strip_size(self) -> tuple[int, int]:
		wx, wy = self.extent
		return 2 * (wx + wy) + 2 * MARGIN + 2, wx + wy + HEADROOM + 1

	def screen(self, point: Point3, zoom: int = 1) -> tuple[float, float]:
		"""A world point's place in the strip at @p zoom, continuous, pixel centres at half units at normal zoom."""
		x, y, z = point
		x0 = 2 * self.extent[0] + MARGIN
		return (x0 + 1 + 2 * (y - x)) * zoom, (HEADROOM + x + y - 0.5 - z) * zoom

	def tile(self, bay: int, d: int) -> tuple[int, int]:
		x, y = self.world(16 * d + 8, 16 * bay + 8)
		return int(x // 16), int(y // 16)

	def tile_top(self, tile: tuple[int, int], zoom: int = 1) -> tuple[int, int]:
		"""The strip pixel at @p zoom that a tile's sprite offsets count from."""
		x0 = 2 * self.extent[0] + MARGIN
		return (x0 + 32 * (tile[1] - tile[0])) * zoom, (HEADROOM + 16 * (tile[0] + tile[1])) * zoom

	def faces(self, box: Box, skip_clipped: bool = False) -> list[tuple[list[Point3], Colour]]:
		"""A box's faces the view shows in world points with their shade: the top, then its sides facing +x and +y."""
		return [(face, shade) for name, face, shade in self.named_faces(box) if not (skip_clipped and name == "cut")]

	def named_faces(self, box: Box) -> list[tuple[str, list[Point3], Colour]]:
		"""faces with each one's role: top, along the bay, across its end, or cut by a tile or bay split."""
		corners = [self.world(a, c) for a in (box.a0, box.a1) for c in (box.c0, box.c1)]
		x0, x1 = min(p[0] for p in corners), max(p[0] for p in corners)
		y0, y1 = min(p[1] for p in corners), max(p[1] for p in corners)
		z0, z1 = box.z0, box.z1
		top = [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
		face_x = [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)]
		face_y = [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)]
		along_x = FORWARD[self.facing][0] != 0
		result = [("top", top, box.shades[0])]
		for name, face, world_normal in (("x", face_x, (1, 0)), ("y", face_y, (0, 1))):
			is_end = (name == "x") == along_x
			shade = box.shades[2] if is_end else box.shades[1]
			role = "cut" if self.frame_side(world_normal) in box.clipped else "end" if is_end else "along"
			result.append((role, face, shade))
		return result

	def frame_side(self, world_normal: tuple[int, int]) -> str:
		"""Which frame side of a box faces @p world_normal: a0, a1, c0 or c1."""
		fx, fy = FORWARD[self.facing]
		rx, ry = self.right
		along = world_normal[0] * fx + world_normal[1] * fy
		across = world_normal[0] * rx + world_normal[1] * ry
		if along:
			return "a1" if along > 0 else "a0"
		return "c1" if across > 0 else "c0"

	def world_box(self, box: Box) -> tuple[float, float, float, float, float, float]:
		corners = [self.world(a, c) for a in (box.a0, box.a1) for c in (box.c0, box.c1)]
		return min(p[0] for p in corners), max(p[0] for p in corners), min(p[1] for p in corners), max(p[1] for p in corners), box.z0, box.z1


def street_word(layout: Layout, frame_direction: tuple[int, int]) -> str:
	"""The screen corner a frame direction (along, across) points to, for the prompt."""
	fx, fy = FORWARD[layout.facing]
	rx, ry = layout.right
	x = frame_direction[0] * fx + frame_direction[1] * rx
	y = frame_direction[0] * fy + frame_direction[1] * ry
	return {(1, 0): "bottom left", (-1, 0): "top right", (0, 1): "bottom right", (0, -1): "top left"}[(x, y)]


def shed_height(facing: str) -> str:
	return "full" if facing in FULL_SHED else "dock"


def yard_boxes(kind: str, facing: str, depth: int) -> list[Box]:
	"""The yard's sketch per DESIGN.md Yard looks: platforms both sides of each bay, the head, and the kind's furniture.

	Each side's platform is its own box, the island halves and the tiles along a bay meeting edge to edge.
	"""
	length = 16 * depth
	boxes: list[Box] = []

	def add(a0: float, a1: float, c0: float, c1: float, z0: float, z1: float, shades: Shades, layer: str, role: str, bay: int, part: str = "ground", mesh: bool = False, picture: frozenset[str] = frozenset()) -> None:
		boxes.append(Box(a0, a1, c0, c1, z0, z1, shades, layer, role, bay, part, mesh, picture))

	base = PLATFORM_HEIGHT
	for bay in range(BAYS):
		left, right = 16 * bay, 16 * bay + 16
		add(0, length, left, left + KERB_LEFT, 0, base, SKETCH_CONCRETE, "ground", "left", bay)
		add(0, length, left + KERB_RIGHT, right, 0, base, SKETCH_CONCRETE, "ground", "right", bay)
		rightmost, leftmost = bay == BAYS - 1, bay == 0
		if kind == "bus":
			add(length - 3, length, left + KERB_LEFT, left + KERB_RIGHT, 0, base, SKETCH_CONCRETE, "ground", "head", bay)
		else:
			add(length - 2.2, length, left + KERB_LEFT, left + KERB_RIGHT, 0, 0.3, SKETCH_KERB_STRIP, "ground", "head", bay)
			for c in np.arange(left + 4.3, left + 12.0, 1.6):
				add_bollard(add, length - 1.5, float(c), 0.3, "head", bay)
		if leftmost:
			for a in np.arange(0.2, length, 4.0):
				# As thin as Gemini drew them: 2 pixels wide at 2x, 1 at 1x.
				add(float(a) + 0.05, float(a) + 0.3, left + 0.35, left + 0.6, base, base + 6, (SKETCH_POST,) * 3, "furniture", "left", bay, "post")
			add(0, length, left + 0.4, left + 0.55, base, base + 6, (SKETCH_FENCE,) * 3, "furniture", "left", bay, "post", mesh=True)
		if kind == "truck":
			# Only on an island, since the outer platform's fence hides what stands behind it on two facings.
			if not leftmost:
				for c in (left + 1.2, left + 2.6):
					add_bollard(add, 0.4, c, base, "left", bay)
				for d in range(depth):
					# Level with the lamp across the island, the only spot no facing draws its pole over the crates.
					add_pallets(add, 16 * d + 6.3, left + 1.0, base, bay)
			for c in ((right - 2.6,) if rightmost else (right - 2.6, right - 1.2)):
				add_bollard(add, 0.4, c, base, "right", bay)
			if rightmost:
				add_shed(add, length, right, base, SHED_HEIGHTS[shed_height(facing)], bay)
			else:
				for d in range(depth):
					add_lamp(add, 16 * d + 8, right - 1.8, base, bay)
		else:
			for d in range(depth):
				add_shelter(add, 16 * d, right, base, bay, toward_viewer(facing))
	return boxes


def toward_viewer(facing: str) -> bool:
	"""Whether a yard facing @p facing runs from the street toward the viewer, so its tiles' far ends are nearest."""
	return sum(FORWARD[facing]) > 0


def add_bollard(add, a: float, c: float, base: float, role: str, bay: int) -> None:
	add(a, a + 0.6, c - 0.3, c + 0.3, base, base + 2, SKETCH_BOLLARD, "furniture", role, bay, "bollard")
	add(a, a + 0.6, c - 0.3, c + 0.3, base + 2, base + 2.8, SKETCH_BOLLARD_TOP, "furniture", role, bay, "bollard")


def add_lamp(add, a: float, c: float, base: float, bay: int) -> None:
	add(a - 0.15, a + 0.15, c - 0.15, c + 0.15, base, base + 14, (SKETCH_POST,) * 3, "furniture", "right", bay, "lamp")
	add(a - 0.4, a + 0.4, c - 1.4, c + 0.15, base + 14, base + 14.7, (SKETCH_LAMP,) * 3, "furniture", "right", bay, "lamp")
	add(a - 0.25, a - 0.15, c - 0.6, c + 0.6, base + 9, base + 11.5, (SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE), "furniture", "right", bay, "key")


def add_pallets(add, a: float, c: float, base: float, bay: int) -> None:
	"""Two wooden pallets of crates on a left platform, orange then light blue, as the truck lay-by's."""
	for start, crates, top in ((a, SKETCH_CRATES_ORANGE, 3.0), (a + 1.9, SKETCH_CRATES_BLUE, 2.4)):
		add(start, start + 1.5, c, c + 2.0, base, base + 0.6, SKETCH_WOOD, "furniture", "left", bay, "pallet")
		add(start + 0.1, start + 1.4, c + 0.1, c + 1.9, base + 0.6, base + top, crates, "furniture", "left", bay, "pallet", picture=ALL_FACES)


def add_shelter(add, a0: float, right: float, base: float, bay: int, near_end_high: bool) -> None:
	"""A bus shelter on one tile, as the bus lay-by's from the tile's far end to its near one: a planter of flowers, the
	glass with a lit poster in its near end wall, then the stop sign, so every facing shows the poster."""
	def span(u0: float, u1: float) -> tuple[float, float]:
		return (a0 + u0, a0 + u1) if near_end_high else (a0 + 16 - u1, a0 + 16 - u0)

	c0, c1 = right - 2.6, right - 0.8
	inside = (c0 + 0.1, c1 - 0.1)
	add(*span(0.8, 3.2), *inside, base, base + 1.5, SKETCH_PLANTER, "furniture", "right", bay, "planter", picture=ALL_FACES)
	add(*span(0.9, 3.1), inside[0] + 0.05, inside[1] - 0.05, base + 1.5, base + 2.8, SKETCH_FLOWERS, "furniture", "right", bay, "planter", picture=ALL_FACES)
	add(*span(4, 10.85), c0, c1, base, base + 8, (SKETCH_GLASS, SKETCH_GLASS, SKETCH_GLASS_SIDE), "furniture", "right", bay, "glass", picture=ALL_FACES)
	add(*span(10.85, 11), *inside, base + 1, base + 7, (SKETCH_POSTER,) * 3, "furniture", "right", bay, "poster", picture=ALL_FACES)
	add(*span(3.7, 11.3), c0 - 0.4, c1 + 0.3, base + 8, base + 9, (SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE), "furniture", "right", bay, "key")
	add(*span(13.5, 13.8), right - 1.9, right - 1.6, base, base + 12, (SKETCH_POST,) * 3, "furniture", "right", bay, "post")
	# The sign's broad face, across the bay, carries Gemini's bus.
	add(*span(13.45, 13.6), right - 2.4, right - 1.1, base + 9, base + 12.5, (SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE), "furniture", "right", bay, "key", picture=frozenset({"end"}))


def add_shed(add, length: float, right: float, base: float, height: float, bay: int) -> None:
	"""The freight shed along the rightmost bay's right platform, the whole bay long, roll-up doors toward the lane."""
	c0, c1 = right - 2.4, right - 0.05
	a0, a1 = 0.6, length - 0.6
	add(a0, a1, c0, c1, base, base + height, SKETCH_SIGNAL, "furniture", "right", bay, "shed_yellow")
	add(a0 - 0.2, a1 + 0.2, c0 - 0.4, c1, base + height, base + height + 0.8, (SKETCH_KEY, SKETCH_KEY, SKETCH_KEY_SIDE), "furniture", "right", bay, "key")
	door_top = base + min(6.5, height - 1)
	for k in range(int((a1 - a0) // 4)):
		start = a0 + 0.8 + 4 * k
		# A roll-up door keeps the ribs Gemini drew.
		add(start, start + 2.6, c0 - 0.06, c0, base, door_top, SKETCH_DOOR, "furniture", "right", bay, "shed_yellow", picture=frozenset({"along"}))


def sort_boxes(layout: Layout, boxes: list[Box]) -> list[Box]:
	"""Back to front: a box goes after every box wholly behind it on x or y, or below it where they overlap."""
	keyed = [(box, layout.world_box(box)) for box in boxes]
	remaining = sorted(keyed, key=lambda item: (item[1][0] + item[1][1] + item[1][2] + item[1][3], item[1][4]))
	ordered = []

	def behind(a: tuple, b: tuple) -> bool:
		ax0, ax1, ay0, ay1, _, az1 = a
		bx0, bx1, by0, by1, bz0, _ = b
		if ax1 <= bx0 and not by1 <= ay0:
			return True
		if ay1 <= by0 and not bx1 <= ax0:
			return True
		overlap = ax0 < bx1 and bx0 < ax1 and ay0 < by1 and by0 < ay1
		return overlap and az1 <= bz0

	while remaining:
		for n, (_, extent) in enumerate(remaining):
			if not any(behind(other, extent) for _, other in remaining if other is not extent):
				ordered.append(remaining.pop(n)[0])
				break
		else:
			ordered.append(remaining.pop(0)[0])
	return ordered


def line_marks(kind: str, depth: int) -> list[tuple[float, float, float, float]]:
	"""The dotted loading line along each bus bay's inbound lane by its right platform. A truck lane has none, since its
	hatched box is lane_floor's."""
	if kind != "bus":
		return []
	# A whole unit apart, so every dot covers the same pixels at every zoom, each in the middle of its unit, so none
	# crosses into the next tile.
	length, gap = 0.5, 0.5
	marks = []
	for bay in range(BAYS):
		c1 = 16 * bay + KERB_RIGHT - 0.4
		along = np.ceil(FLOOR_ENTRY) + 0.25
		while along + length <= 16 * depth - 3.2:
			marks.append((along, along + length, c1 - 0.4, c1))
			along += length + gap
	return marks


@functools.cache
def ground_strip(facing: str, depth: int) -> np.ndarray:
	"""OpenGFX's straight road on each yard tile, a palette image of the strip at normal zoom."""
	layout = Layout(facing, BAYS, depth)
	axis = "x" if FORWARD[facing][0] else "y"
	image, xoffs, yoffs = ogfx_sprites()[STRAIGHT_ROADS[axis]]
	strip = np.zeros(layout.strip_size[::-1], np.uint8)
	sprite = np.asarray(image)
	for bay in range(BAYS):
		for d in range(depth):
			left, top = layout.tile_top(layout.tile(bay, d))
			region = strip[top + yoffs:top + yoffs + sprite.shape[0], left + xoffs:left + xoffs + sprite.shape[1]]
			np.copyto(region, sprite, where=sprite != 0)
	return strip


def reference(kind: str, facing: str, depth: int) -> Image.Image:
	"""The strip at REFERENCE_SCALE on BACKDROP: OpenGFX's road smoothed up, the yard's boxes drawn sharp on it."""
	layout = Layout(facing, BAYS, depth)
	ground = ground_strip(facing, depth)
	scale = REFERENCE_SCALE
	strip_w, strip_h = layout.strip_size
	size = (strip_w * scale, strip_h * scale)
	smooth = palette_image(ground).convert("RGB").resize(size, Image.Resampling.BICUBIC).filter(ImageFilter.GaussianBlur(scale / 3))
	over = 4
	unit = scale * over
	sketch = smooth.resize((size[0] * over, size[1] * over), Image.Resampling.NEAREST)
	mask = Image.fromarray((ground != 0).astype(np.uint8) * 255).resize(sketch.size, Image.Resampling.NEAREST)
	draw, mask_draw = ImageDraw.Draw(sketch), ImageDraw.Draw(mask)

	def polygon(points: list[Point3], colour: Colour) -> None:
		pixels = [(px * unit, py * unit) for px, py in (layout.screen(p) for p in points)]
		draw.polygon(pixels, fill=colour)
		mask_draw.polygon(pixels, fill=255)

	for a0, a1, c0, c1 in line_marks(kind, depth):
		polygon([(*layout.world(a, c), 0.0) for a, c in ((a0, c0), (a1, c0), (a1, c1), (a0, c1))], SKETCH_YELLOW)
	boxes = yard_boxes(kind, facing, depth)
	ground_boxes = [box for box in boxes if box.layer == "ground"]
	furniture_boxes = [box for box in boxes if box.layer == "furniture"]
	for box in [*sort_boxes(layout, ground_boxes), *sort_boxes(layout, furniture_boxes)]:
		for face, colour in layout.faces(box):
			polygon(face, colour)
	tile = sketch.resize(size, Image.Resampling.LANCZOS)
	mask_small = mask.resize(size, Image.Resampling.BOX).point(lambda v: 255 if v >= 128 else 0)
	canvas = Image.new("RGB", REFERENCE_SIZE, BACKDROP)
	canvas.paste(tile, reference_at(layout), mask_small)
	return canvas


def reference_at(layout: Layout) -> tuple[int, int]:
	strip_w, strip_h = layout.strip_size
	return (REFERENCE_SIZE[0] - strip_w * REFERENCE_SCALE) // 2, (REFERENCE_SIZE[1] - strip_h * REFERENCE_SCALE) // 2


def picture_dir(kind: str, facing: str, picture: str) -> Path:
	return PICTURES_DIR / kind / facing / picture


def register(picture: np.ndarray, target: np.ndarray, at: tuple[int, int], size: tuple[int, int]) -> tuple[int, int, int, int]:
	"""The box in Gemini's picture that holds the strip, where its solid parts best overlap the reference's, as bay_sprites does."""
	left, top = at
	width, height = size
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

	candidates = [(s, dx, dy) for s in np.arange(0.94, 1.061, 0.01) for dx in range(-36, 37, 3) for dy in range(-36, 37, 3)]
	scale, dx, dy = max(candidates, key=lambda c: score(box_of(*c)))
	finer = [(s, x, y) for s in (scale - 0.005, scale, scale + 0.005) for x in range(dx - 2, dx + 3) for y in range(dy - 2, dy + 3)]
	best = max(finer, key=lambda c: score(box_of(*c)))
	if score(box_of(*best)) < 0.92 or max(abs(best[1]), abs(best[2])) >= 36:
		raise SystemExit(f"Gemini's yard moved or rescaled past the search ({best}, match {score(box_of(*best)):.3f}): pick another picture")
	return box_of(*best)


@functools.cache
def canonical(kind: str, facing: str, picture: str) -> np.ndarray:
	"""Gemini's strip at CANON pixels a normal zoom pixel."""
	folder = picture_dir(kind, facing, picture)
	layout = Layout(facing, BAYS, PICTURES[picture])
	drawn = Image.open(folder / "gemini_picked.png").convert("RGB")
	if drawn.size != REFERENCE_SIZE:
		drawn = drawn.resize(REFERENCE_SIZE, Image.Resampling.LANCZOS)
	target = Image.open(folder / "reference.png").convert("RGB")
	strip_w, strip_h = layout.strip_size
	box = register(np.asarray(drawn).astype(float), np.asarray(target).astype(float), reference_at(layout), (strip_w * REFERENCE_SCALE, strip_h * REFERENCE_SCALE))
	print(f"{kind} {facing} {picture}: strip at {box}")
	return np.asarray(drawn.crop(box).resize((strip_w * CANON, strip_h * CANON), Image.Resampling.BOX)).astype(float)


def clip(box: Box, a0: float, a1: float, c0: float, c1: float) -> Box | None:
	"""@p box within the frame range, its new faces marked clipped, or None when nothing is left."""
	na0, na1, nc0, nc1 = max(box.a0, a0), min(box.a1, a1), max(box.c0, c0), min(box.c1, c1)
	if na0 >= na1 or nc0 >= nc1:
		return None
	cut = set(box.clipped)
	for name, old, new in (("a0", box.a0, na0), ("a1", box.a1, na1), ("c0", box.c0, nc0), ("c1", box.c1, nc1)):
		if old != new:
			cut.add(name)
	return replace(box, a0=na0, a1=na1, c0=nc0, c1=nc1, clipped=frozenset(cut))


def faces_mask(layout: Layout, boxes: list[Box], zoom: int, skip_clipped: bool = True) -> np.ndarray:
	"""Where @p boxes' shown faces lie, in strip pixels at @p zoom."""
	return polygons_mask(layout, [face for box in boxes for face, _ in layout.faces(box, skip_clipped)], zoom)


def polygons_mask(layout: Layout, polygons: list[list[Point3]], zoom: int) -> np.ndarray:
	"""Where the world polygons lie, in strip pixels at @p zoom."""
	strip_w, strip_h = layout.strip_size
	over = 4
	mask = Image.new("L", (strip_w * zoom * over, strip_h * zoom * over), 0)
	draw = ImageDraw.Draw(mask)
	for polygon in polygons:
		draw.polygon([(px * over, py * over) for px, py in (layout.screen(p, zoom) for p in polygon)], fill=255)
	return np.asarray(mask.resize((strip_w * zoom, strip_h * zoom), Image.Resampling.BOX)) >= 128


def flat_mask(layout: Layout, quads: list[tuple[float, float, float, float]], zoom: int) -> np.ndarray:
	"""Where the ground rectangles (a0, a1, c0, c1) lie, in strip pixels at @p zoom."""
	polygons = [[(*layout.world(a, c), 0.0) for a, c in ((a0, c0), (a1, c0), (a1, c1), (a0, c1))] for a0, a1, c0, c1 in quads]
	return polygons_mask(layout, polygons, zoom)


def inpainted(image: np.ndarray, hole: np.ndarray) -> np.ndarray:
	"""@p image with @p hole filled from its edge inward by the mean of each pixel's known neighbours."""
	out = image.copy()
	known = ~hole
	while not known.all():
		padded = np.pad(out * known[..., None], ((1, 1), (1, 1), (0, 0)))
		weight = np.pad(known.astype(float), 1)
		total = np.zeros_like(out)
		count = np.zeros(known.shape)
		for dy in (-1, 0, 1):
			for dx in (-1, 0, 1):
				if dy == 0 and dx == 0:
					continue
				rows = slice(1 + dy, 1 + dy + known.shape[0])
				columns = slice(1 + dx, 1 + dx + known.shape[1])
				total += padded[rows, columns]
				count += weight[rows, columns]
		fill = ~known & (count > 0)
		if not fill.any():
			break
		out[fill] = total[fill] / count[fill][:, None]
		known = known | fill
	return out


@dataclass
class Cut:
	"""One picture's pixels at a paint zoom, with Gemini's ground estimated under all its furniture."""

	layout: Layout
	gemini: np.ndarray
	ground: np.ndarray
	backdrop: np.ndarray
	furniture: np.ndarray


@functools.cache
def picture_cut(kind: str, facing: str, picture: str, paint_zoom: int) -> Cut:
	layout = Layout(facing, BAYS, PICTURES[picture])
	canon = canonical(kind, facing, picture)
	gemini = blocks(canon, paint_zoom)
	furniture = [box for box in yard_boxes(kind, facing, layout.depth) if box.layer == "furniture"]
	sketch = faces_mask(layout, furniture, paint_zoom, skip_clipped=False)
	hole = grown(grown(sketch))
	return Cut(layout, gemini, inpainted(gemini, hole), backdrop_mask(gemini), sketch)


def bay_boxes(kind: str, facing: str, picture: str, layer: str, role: str, bay: int) -> list[Box]:
	"""The sketch boxes of one role on one bay, whole."""
	layout = Layout(facing, BAYS, PICTURES[picture])
	return [box for box in yard_boxes(kind, facing, layout.depth) if box.layer == layer and box.role == role and box.bay == bay]


def tile_part(box: Box, bay: int, d: int) -> Box | None:
	"""The part of @p box on tile @p d of @p bay, split from the rest of the bay and from the next bay."""
	return clip(box, 16 * d, 16 * d + 16, 16 * bay, 16 * bay + 16)


def piece_boxes(kind: str, facing: str, picture: str, layer: str, role: str, bay: int, d: int) -> list[Box]:
	"""The sketch boxes one piece cuts: its role's on its tile."""
	parts = [tile_part(box, bay, d) for box in bay_boxes(kind, facing, picture, layer, role, bay)]
	return [part for part in parts if part is not None]


@functools.cache
def face_lightness(kind: str, facing: str, picture: str, paint_zoom: int) -> dict[Colour, float]:
	"""The median lightness Gemini gave each sketched shade of ground face, over all its faces clear of furniture.

	Gemini's concrete is flat but noisy. Mapped pixel by pixel, it flips between two greys in blotches. A median for
	each face alone would split an island into two tones.
	"""
	cut = picture_cut(kind, facing, picture, paint_zoom)
	hidden = grown(grown(cut.furniture))
	lightness = cut.gemini @ LIGHTNESS
	faces: dict[Colour, list[list[Point3]]] = {}
	for box in yard_boxes(kind, facing, cut.layout.depth):
		if box.layer == "ground":
			for face, shade in cut.layout.faces(box):
				faces.setdefault(shade, []).append(face)
	medians = {}
	for shade, polygons in faces.items():
		shown = polygons_mask(cut.layout, polygons, paint_zoom) & ~cut.backdrop
		clear = shown & ~hidden
		# At 1x the truck head's kerb strip lies wholly under its grown bollards.
		sample = lightness[clear] if clear.any() else lightness[shown]
		if sample.size:
			medians[shade] = float(np.median(sample))
	return medians


@functools.cache
def face_targets(paint_zoom: int) -> dict[Colour, float]:
	"""The lightness each sketched shade of ground face is drawn at in every yard, its median over all pictures.

	Gemini drew one truck facing's concrete two greys lighter than the rest, and each picture's own median kept it.
	"""
	samples: dict[Colour, list[float]] = {}
	for kind, facing in pictures_present():
		for picture in PICTURES:
			for shade, median in face_lightness(kind, facing, picture, paint_zoom).items():
				samples.setdefault(shade, []).append(median)
	return {shade: float(np.median(values)) * GROUND_SHADE for shade, values in samples.items()}


def piece_seed(kind: str, facing: str, place: str, role: str, variant: str, paint_zoom: int, what: str) -> int:
	"""The grain seed of @p what in a piece, the same at 2x and 4x, so 4x is the grained 2x paint doubled, like the road
	set's 4x."""
	return zlib.crc32(f"{kind}/{facing}/{place}/{role}/{variant}/{what}/{paint_zoom}".encode())


def ground_piece(kind: str, facing: str, place: str, role: str, variant: str, zoom: int) -> np.ndarray | None:
	"""One tile's platform or kerb at @p zoom, Gemini's pixels with its ground under the furniture."""
	picture, d = PLACES[place]
	bay = VARIANT_BAYS[(role, variant)]
	paint_zoom = PAINT_ZOOM[zoom]
	cut = picture_cut(kind, facing, picture, paint_zoom)
	layout = cut.layout
	palette = np.array(palette_rgb())
	boxes = piece_boxes(kind, facing, picture, "ground", role, bay, d)
	region = faces_mask(layout, boxes, paint_zoom) & ~cut.backdrop if boxes else np.zeros(cut.backdrop.shape, bool)
	hidden = grown(grown(cut.furniture))
	lightness = cut.gemini @ LIGHTNESS
	shaded = lightness * GROUND_SHADE
	medians = face_lightness(kind, facing, picture, paint_zoom)
	targets = face_targets(paint_zoom)
	for box in boxes:
		for face, shade in layout.faces(box, skip_clipped=True):
			median = medians.get(shade)
			if median is None:
				continue
			face_mask = polygons_mask(layout, [face], paint_zoom) & region
			# A joint or edge keeps its step from its own picture's median.
			shaded[face_mask] = targets[shade] + (lightness[face_mask] - median) * GROUND_SHADE
			shaded[face_mask & (hidden | (np.abs(lightness - median) < FACE_DETAIL))] = targets[shade]
	indices = np.zeros(region.shape, np.uint8)
	if region.any():
		indices[region] = nearest(np.repeat(np.clip(shaded[region], 0, 255)[:, None], 3, axis=1), palette, GROUND_SLOTS)
	seed = piece_seed(kind, facing, place, role, variant, paint_zoom, "ground")
	indices = grain(indices, palette, GROUND_SLOTS, seed=seed)
	if not indices.any():
		return None
	return scaled(indices, zoom // paint_zoom)


def box_solid(layout: Layout, box: Box, paint_zoom: int) -> Solid:
	"""@p box as a solid in strip pixels at @p paint_zoom. Its copies in every picture of a kind share a key, so each
	face pools to one colour."""
	named = layout.named_faces(box)
	faces = tuple((name, tuple(layout.screen(p, paint_zoom) for p in face)) for name, face, _ in named)
	key = (box.part, box.shades, round(box.z1 - box.z0, 2))
	return Solid(faces, tuple(shade for _, _, shade in named), box.part, key, box.picture)


def changed(cut: Cut) -> np.ndarray:
	"""Where Gemini drew something on its own ground."""
	return (np.sqrt(((to_lab(cut.gemini) - to_lab(cut.ground)) ** 2).sum(-1)) > CHANGED) & ~cut.backdrop


@functools.cache
def picture_medians(kind: str, facing: str, picture: str, paint_zoom: int) -> dict:
	"""Each furniture face key's colour in one picture (regular_furniture.face_medians), over its whole yard."""
	cut = picture_cut(kind, facing, picture, paint_zoom)
	boxes = [box for box in yard_boxes(kind, facing, cut.layout.depth) if box.layer == "furniture" and not box.mesh]
	solids = [box_solid(cut.layout, box, paint_zoom) for box in sort_boxes(cut.layout, boxes)]
	sketch = raster(solids, cut.backdrop.shape)
	return face_medians(canonical(kind, facing, picture), changed(cut), sketch, solids)


@functools.cache
def furniture_targets(kind: str) -> dict:
	"""Each face key's colour in every yard of @p kind, the median of its pictures' at the finest paint zoom, so a
	roof is one red on every facing and at every zoom. A face only a coarser zoom's raster shows takes its median
	there."""
	present = [facing for k, facing in pictures_present() if k == kind]
	targets = {}
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		targets |= pooled(picture_medians(kind, facing, picture, paint_zoom) for facing in present for picture in PICTURES)
	return targets


@functools.cache
def piece_solids(kind: str, facing: str, place: str, role: str, variant: str, paint_zoom: int) -> tuple[tuple[Solid, ...], Raster]:
	"""One tile's furniture on one side but the fence mesh, back to front at @p paint_zoom, and its raster.

	A box a tile split cuts keeps the outline it has whole: each of its pixels goes to the tile whose part covers most
	of it, and the other tiles' parts still hide what lies behind it there (regular_furniture.raster). Its edge rows
	are the whole box's within the bay.
	"""
	picture, d = PLACES[place]
	layout = Layout(facing, BAYS, PICTURES[picture])
	bay = VARIANT_BAYS[(role, variant)]
	rivals_of: dict[Box, list[Box]] = {}
	whole_of: dict[Box, Box] = {}
	for box in bay_boxes(kind, facing, picture, "furniture", role, bay):
		part = tile_part(box, bay, d)
		if box.mesh or part is None:
			continue
		tiles = range(int(box.a0 // 16), int(np.ceil(box.a1 / 16)))
		others = [tile_part(box, bay, k) for k in tiles if k != d]
		rivals_of[part] = [other for other in others if other is not None]
		whole_of[part] = clip(box, box.a0, box.a1, 16 * bay, 16 * bay + 16)
	solids = []
	for part in sort_boxes(layout, list(rivals_of)):
		solid = box_solid(layout, part, paint_zoom)
		kept = [f for f, (name, _) in enumerate(solid.faces) if name != "cut"]
		rivals = tuple(shown_faces(box_solid(layout, other, paint_zoom)) for other in rivals_of[part])
		faces = tuple(solid.faces[f] for f in kept)
		whole = box_solid(layout, whole_of[part], paint_zoom).faces if rivals else ()
		solids.append(replace(solid, faces=faces, sketched=tuple(solid.sketched[f] for f in kept), rivals=rivals, whole=whole))
	return tuple(solids), raster(solids, picture_cut(kind, facing, picture, paint_zoom).backdrop.shape)


def shown_faces(solid: Solid) -> tuple[tuple[Point, ...], ...]:
	"""The corners of @p solid's faces but the ones a tile split cut."""
	return tuple(points for name, points in solid.faces if name != "cut")


def fence_mask(kind: str, facing: str, place: str, role: str, variant: str, paint_zoom: int) -> np.ndarray:
	"""Where a piece's chain-link mesh draws: its mesh boxes' shown faces."""
	picture, d = PLACES[place]
	cut = picture_cut(kind, facing, picture, paint_zoom)
	meshes = [box for box in piece_boxes(kind, facing, picture, "furniture", role, VARIANT_BAYS[(role, variant)], d) if box.mesh]
	return faces_mask(cut.layout, meshes, paint_zoom) if meshes else np.zeros(cut.backdrop.shape, bool)


@functools.cache
def mesh_colour(kind: str) -> np.ndarray:
	"""The mesh's one colour in every yard of @p kind, its posts' long face, so the fence reads as one metal over the
	grass behind a far fence and the concrete behind a near one. Gemini drew the mesh thick on some facings and barely
	at all on others, so the mesh covers its sketched box in a checkerboard, never Gemini's wires."""
	targets = furniture_targets(kind)
	post = next(colour for (key, face), colour in targets.items() if key[0] == "post" and key[2] == 6.0 and face == "along")
	return np.array(post)


@functools.cache
def furniture_indices(kind: str, facing: str, place: str, role: str, variant: str, paint_zoom: int) -> np.ndarray:
	"""One tile's furniture on one side at @p paint_zoom: each sketched box in its outline, its faces in their pooled
	colours, each part grained along its own slots and the key red moved to the company colour, each face's edge rows
	stepped (regular_furniture.shade_edges), and the fence's mesh in a checkerboard."""
	picture, _ = PLACES[place]
	cut = picture_cut(kind, facing, picture, paint_zoom)
	palette = np.array(palette_rgb())
	solids, sketch = piece_solids(kind, facing, place, role, variant, paint_zoom)
	targets = furniture_targets(kind)
	medians = picture_medians(kind, facing, picture, paint_zoom)
	indices = regular_colours(cut.gemini, changed(cut), sketch, list(solids), medians, targets, palette, PART_SLOTS)
	rows, columns = np.indices(indices.shape)
	mesh = fence_mask(kind, facing, place, role, variant, paint_zoom) & ~sketch.mask & ((rows + columns) % 2 == 0)
	if mesh.any():
		indices[mesh] = nearest(mesh_colour(kind)[None, :], palette, FURNITURE_SLOTS)[0]
	indices = company_coloured(indices, palette)
	slots = face_slots(list(solids), targets, palette, PART_SLOTS, company_coloured)
	indices, slots = distinct_faces(indices, sketch, list(solids), targets, slots, furniture_ramps())
	steps = {part: gentle(palette, ramp) for part, ramp in furniture_ramps().items()}
	for part in sorted({solid.part for solid in solids}):
		at = np.isin(sketch.solid, [n for n, solid in enumerate(solids) if solid.part == part])
		seed = piece_seed(kind, facing, place, role, variant, paint_zoom, part)
		indices = np.where(at, grain(indices, palette, PART_SLOTS[part], seed=seed, steps=steps[part]), indices)
	return shade_edges(indices, sketch, list(solids), slots, furniture_ramps())


def furniture_piece(kind: str, facing: str, place: str, role: str, variant: str, zoom: int) -> np.ndarray | None:
	"""One tile's furniture on one side at @p zoom, cut at PAINT_ZOOM and scaled up like the ground."""
	indices = furniture_indices(kind, facing, place, role, variant, PAINT_ZOOM[zoom])
	if not indices.any():
		return None
	return scaled(indices, zoom // PAINT_ZOOM[zoom])


def split_problems(kind: str) -> list[str]:
	"""Pixels of a yard's furniture that no piece draws: each picture's sketched boxes rastered whole against every
	piece cut from it laid together, at each paint zoom. A box a tile split cut once left a pixel clear on both
	sides of the split."""
	problems = []
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		for facing in [f for k, f in pictures_present() if k == kind]:
			for picture in PICTURES:
				cut = picture_cut(kind, facing, picture, paint_zoom)
				drawn = np.zeros(cut.backdrop.shape, bool)
				cut_from: set[tuple[str, int]] = set()
				for role, variants in PIECE_ROLES.items():
					for variant in variants:
						for place in [p for p in piece_places(role) if PLACES[p][0] == picture]:
							cut_from.add((role, VARIANT_BAYS[(role, variant)]))
							drawn |= furniture_indices(kind, facing, place, role, variant, paint_zoom) != 0
				boxes = [box for box in yard_boxes(kind, facing, cut.layout.depth) if box.layer == "furniture" and not box.mesh and (box.role, box.bay) in cut_from]
				solids = [box_solid(cut.layout, box, paint_zoom) for box in sort_boxes(cut.layout, boxes)]
				holes = raster(solids, cut.backdrop.shape).mask & ~drawn
				if holes.any():
					rows, columns = np.nonzero(holes)
					problems.append(f"{kind} {facing} {picture} at {paint_zoom}x: {int(holes.sum())} furniture pixels no piece draws, first at row {rows[0]} column {columns[0]}")
	return problems


def furniture_problems(kind: str) -> list[str]:
	"""regular_furniture's checks on every furniture piece of a kind's yards, at each paint zoom."""
	palette = np.array(palette_rgb())
	problems = []
	for paint_zoom in sorted(set(PAINT_ZOOM.values())):
		samples: dict = {}
		for facing in [f for k, f in pictures_present() if k == kind]:
			for role, variants in PIECE_ROLES.items():
				for variant in variants:
					for place in piece_places(role):
						solids, sketch = piece_solids(kind, facing, place, role, variant, paint_zoom)
						if not solids:
							continue
						name = f"{kind} {facing} {role}/{variant}/{place} at {paint_zoom}x"
						indices = furniture_indices(kind, facing, place, role, variant, paint_zoom)
						fence = fence_mask(kind, facing, place, role, variant, paint_zoom)
						problems += outline_problems(name, indices, sketch, fence)
						problems += face_problems(name, indices, sketch, list(solids), palette, furniture_ramps())
						face_samples(name, indices, sketch, list(solids), palette, samples)
		problems += [f"{kind} yards at {paint_zoom}x {problem}" for problem in sibling_problems(samples)]
	return problems


@functools.cache
def dot_colour() -> np.ndarray:
	"""The median colour of Gemini's dotted line over every bus picture at the finest paint zoom, since its dots wander
	and change size from one to the next, so the floor draws the sketch's dots in this one colour on every facing and
	at every zoom."""
	paint_zoom = max(PAINT_ZOOM.values())
	colours = []
	for facing in FACINGS:
		for picture, depth in PICTURES.items():
			layout = Layout(facing, BAYS, depth)
			cut = picture_cut("bus", facing, picture, paint_zoom)
			platforms = faces_mask(layout, [box for box in yard_boxes("bus", facing, depth) if box.layer == "ground"], paint_zoom, skip_clipped=False)
			band = [(0, 16 * depth, c0 - 0.6, c1 + 0.4) for _, _, c0, c1 in line_marks("bus", depth) if c1 < 16][:1]
			# Furniture on a platform nearer the viewer rises over the lane on screen, and its orange poster passed for paint.
			painted = flat_mask(layout, band, paint_zoom) & is_yellow(cut.gemini) & ~platforms & ~grown(grown(cut.furniture))
			colours.append(desaturated(cut.gemini[painted], YELLOW_SATURATION))
	gathered = np.concatenate(colours)
	if not len(gathered):
		raise SystemExit("no bus picture shows its dotted line")
	return np.median(gathered, axis=0)


@functools.cache
def floor_dots(facing: str, place: str, paint_zoom: int) -> tuple[np.ndarray, list[tuple[int, int]]]:
	"""The bus lane's dots on one tile at @p paint_zoom, and the middle pixel (column, row) of each, in order along the
	lane."""
	picture, d = PLACES[place]
	layout = Layout(facing, BAYS, PICTURES[picture])
	lane = floor_lane("bus", facing, place, paint_zoom)
	marks = [m for m in line_marks("bus", layout.depth) if m[2] < 16]
	dots = flat_mask(layout, marks, paint_zoom)
	middles = []
	# A dot is smaller than a pixel at normal zoom and can miss every pixel's middle, so it keeps the pixel under its own.
	for a0, a1, c0, c1 in marks:
		column, row = layout.screen((*layout.world((a0 + a1) / 2, (c0 + c1) / 2), 0.0), paint_zoom)
		dots[int(row), int(column)] = True
		if lane[int(row), int(column)]:
			middles.append((int(column), int(row)))
	return dots & lane, middles


def floor_problems() -> list[str]:
	"""dot_problems on every bus lane floor at each paint zoom."""
	problems = []
	for facing in [f for k, f in pictures_present() if k == "bus"]:
		for place in PLACES:
			for paint_zoom in sorted(set(PAINT_ZOOM.values())):
				dots, middles = floor_dots(facing, place, paint_zoom)
				problems += dot_problems(f"bus {facing} floor/{place} at {paint_zoom}x", dots, middles)
	return problems


@dataclass(frozen=True, eq=False)
class LaneFrame:
	"""Each strip pixel of one tile at a paint zoom in the leftmost bay's frame: world x and y, along and across, and
	whether it lies on the inbound lane's paint, from FLOOR_ENTRY to FLOOR_SHORT short of the bay's end."""

	x: np.ndarray
	y: np.ndarray
	along: np.ndarray
	across: np.ndarray
	end: float
	lane: np.ndarray


@functools.cache
def lane_frame(kind: str, facing: str, place: str, paint_zoom: int) -> LaneFrame:
	picture, d = PLACES[place]
	layout = Layout(facing, BAYS, PICTURES[picture])
	strip_w, strip_h = layout.strip_size
	rows, columns = np.indices((strip_h * paint_zoom, strip_w * paint_zoom))
	difference = ((columns + 0.5) / paint_zoom - 2 * layout.extent[0] - MARGIN - 1) / 2
	total = (rows + 0.5) / paint_zoom - HEADROOM + 0.5
	x, y = (total - difference) / 2, (total + difference) / 2
	fx, fy = FORWARD[facing]
	rx, ry = layout.right
	ox, oy = layout.origin
	along = (x - ox) * fx + (y - oy) * fy
	across = (x - ox) * rx + (y - oy) * ry
	end = 16 * layout.depth - FLOOR_SHORT[kind]
	road = scaled(ground_strip(facing, layout.depth), paint_zoom)
	lane = (road != 0) & (along >= max(16 * d, FLOOR_ENTRY)) & (along < min(16 * d + 16, end))
	lane &= (across >= FLOOR_ACROSS[0]) & (across < FLOOR_ACROSS[1])
	return LaneFrame(x, y, along, across, end, lane)


def floor_lane(kind: str, facing: str, place: str, paint_zoom: int) -> np.ndarray:
	"""Where a bay's inbound lane paint lies on one tile at @p paint_zoom."""
	return lane_frame(kind, facing, place, paint_zoom).lane


def floor_piece(kind: str, facing: str, place: str, zoom: int) -> np.ndarray:
	"""A bay's inbound lane on one tile at @p zoom, a ground sprite the engine draws under the platforms and vehicles.

	A bus lane is OpenGFX's asphalt in brick red under the sketch's dotted line in dot_colour. A truck lane is the truck
	lay-by's yellow hatched box, bordered along its traffic side and at its ends, its stripes counted in tile units so
	tiles join. Every bay's floor is the same, so it is cut from the leftmost.
	"""
	picture, _ = PLACES[place]
	paint_zoom = PAINT_ZOOM[zoom]
	layout = Layout(facing, BAYS, PICTURES[picture])
	frame = lane_frame(kind, facing, place, paint_zoom)
	x, y, along, across, end, lane = frame.x, frame.y, frame.along, frame.across, frame.end, frame.lane
	indices = np.zeros(lane.shape, np.uint8)
	if kind == "bus":
		road = scaled(ground_strip(facing, layout.depth), paint_zoom)
		indices[lane] = brick_of(road[lane])
		palette = np.array(palette_rgb())
		dots = floor_dots(facing, place, paint_zoom)[0]
		speckle = scaled(grain_of(ground_strip(facing, layout.depth), palette), paint_zoom)
		colour = dot_colour() + GRAIN * speckle[dots][:, None]
		indices[dots] = nearest(np.clip(colour, 0, 255), palette, PALE_YELLOW_SLOTS)
		return scaled(indices, zoom // paint_zoom)
	slant = 3 * (x % 16) - y % 16 if FORWARD[facing][0] else 3 * (y % 16) - x % 16
	border = (across < FLOOR_ACROSS[0] + HATCH_LINE) | (along < FLOOR_ENTRY + HATCH_LINE) | (along >= end - HATCH_LINE)
	stripe = np.floor(slant + 0.25) % HATCH_PITCH < HATCH_WIDTH
	paint = lane & (border | stripe)
	shade = np.random.default_rng(piece_seed(kind, facing, place, "floor", "all", paint_zoom, "hatch")).random(paint.shape)
	step = (shade > HATCH_GRAIN / 2).astype(int) + (shade > 1 - HATCH_GRAIN / 2)
	indices[paint] = np.array(HATCH_RAMP)[step[paint]]
	return scaled(indices, zoom // paint_zoom)


# A sprite at each zoom: image, xoffs, yoffs.
Zoomed = dict[int, tuple[Image.Image, int, int]]


def as_sprite(indices: np.ndarray, layout: Layout, tile: tuple[int, int], zoom: int) -> tuple[Image.Image, int, int]:
	image = palette_image(indices)
	box = image.getbbox()
	assert box is not None
	left, top = layout.tile_top(tile, zoom)
	return image.crop(box), box[0] - left, box[1] - top


# Each piece by role, its variants, and the places it has.
PIECE_ROLES = {"left": ("outer", "inner"), "right": ("outer", "inner"), "head": ("all",)}


def piece_places(role: str) -> tuple[str, ...]:
	# Gemini leaves a 1-deep bus yard open at a head nearest the viewer, so a single yard's head takes the deep one's.
	return ("head",) if role == "head" else tuple(PLACES)


def yard_sprites(kind: str, facing: str) -> dict[str, Zoomed]:
	"""Every piece of one kind's yard facing @p facing, keyed <layer>/<role>/<variant>/<place>, empty pieces left out, and
	each place's lane floor, keyed floor/<place>."""
	result = {}
	for place, (picture, d) in PLACES.items():
		layout = Layout(facing, BAYS, PICTURES[picture])
		tile = layout.tile(0, d)
		result[f"floor/{place}"] = {zoom: as_sprite(floor_piece(kind, facing, place, zoom), layout, tile, zoom) for zoom in ZOOMS}
	for role, variants in PIECE_ROLES.items():
		for variant in variants:
			for place in piece_places(role):
				picture, d = PLACES[place]
				layout = Layout(facing, BAYS, PICTURES[picture])
				tile = layout.tile(VARIANT_BAYS[(role, variant)], d)
				for layer, cutter in (("ground", ground_piece), ("furniture", furniture_piece)):
					zoomed = {}
					for zoom in ZOOMS:
						indices = cutter(kind, facing, place, role, variant, zoom)
						if indices is not None:
							zoomed[zoom] = as_sprite(indices, layout, tile, zoom)
					name = f"{layer}/{role}/{variant}/{place}"
					if zoomed and len(zoomed) != len(ZOOMS):
						raise SystemExit(f"{kind} {facing} {name} is empty at some zooms only: {sorted(zoomed)}")
					if zoomed:
						result[name] = zoomed
	return result


def write_sheets(sprites: dict[str, Zoomed]) -> None:
	"""One sheet a zoom in the game palette, shelf packed, and the json of each sprite's place and offsets per zoom."""
	palette = Image.open(PALETTE_SOURCE).getpalette()
	assert palette is not None
	gap = 2
	layout_json: dict[str, dict[str, list[int]]] = {name: {} for name in sprites}
	for zoom in ZOOMS:
		width = 1024 * zoom
		places = {}
		x, y, row_h = gap, gap, 0
		for name, zoomed in sprites.items():
			image = zoomed[zoom][0]
			if x + image.width + gap > width:
				x, y, row_h = gap, y + row_h + gap, 0
			places[name] = (x, y)
			x += image.width + gap
			row_h = max(row_h, image.height)
		sheet = Image.new("P", (width, y + row_h + gap), 0)
		sheet.putpalette(palette)
		for name, zoomed in sprites.items():
			image, xoffs, yoffs = zoomed[zoom]
			sheet.paste(image, places[name])
			layout_json[name][str(zoom)] = [*places[name], image.width, image.height, xoffs, yoffs]
		sheet.save(ART / ("yard_sprites.png" if zoom == 1 else f"yard_sprites_{zoom}x.png"))
	(ART / "yard_sprites.json").write_text(json.dumps(layout_json, indent=1) + "\n")


@dataclass(frozen=True)
class Yard:
	"""A yard in a preview scene: its bays, depth, and the across offset of its left edge from the scene's first yard."""

	bays: int
	depth: int
	offset: int = 0


PREVIEW_BACKGROUND = (43, 47, 54)
# The preview's scenes: yards 1, 2 and 4 deep, and two yards side by side.
SCENES = {
	"1 deep": (Yard(2, 1),),
	"2 deep": (Yard(2, 2),),
	"4 deep": (Yard(2, 4),),
	"2 yards side by side": (Yard(2, 2), Yard(1, 3, 2)),
}


def scene_image(kind: str, facing: str, yards: tuple[Yard, ...], sprites: dict[str, Zoomed], zoom: int) -> Image.Image:
	"""The yards on OpenGFX's grass with a street along their entries, as the game would draw them at @p zoom."""
	width_bays = max(y.offset + y.bays for y in yards)
	depth = max(y.depth for y in yards)
	# One tile of grass past the heads and the street ends, the street in front of the entries.
	frame = Layout(facing, width_bays + 2, depth + 2)
	ogfx = ogfx_sprites()
	palette = palette_rgb()
	flat_palette = [v for c in palette for v in c]

	def tile_at(bay: int, d: int) -> tuple[int, int]:
		return frame.tile(bay + 1, d + 1)

	axis = "x" if FORWARD[facing][0] else "y"
	roads: dict[tuple[int, int], int] = {}
	pieces: list[tuple[tuple[int, int], str, str]] = []
	floors: list[tuple[tuple[int, int], str]] = []
	for yard in yards:
		for k in range(yard.bays):
			bay = yard.offset + k
			leftmost, rightmost = k == 0, k == yard.bays - 1
			for d in range(yard.depth):
				tile = tile_at(bay, d)
				roads[tile] = STRAIGHT_ROADS[axis]
				place = "single" if yard.depth == 1 else "entry" if d == 0 else "head" if d == yard.depth - 1 else "middle"
				floors.append((tile, f"floor/{place}"))
				variants = {"left": "outer" if leftmost else "inner", "right": "outer" if rightmost else "inner", "head": "all"}
				for role, variant in variants.items():
					if role == "head" and place not in ("single", "head"):
						continue
					piece_place = "head" if role == "head" else place
					pieces.append((tile, role, f"{role}/{variant}/{piece_place}"))
	street = {tile_at(bay, -1) for bay in range(-1, width_bays + 1)}
	entries = {tile_at(bay, 0) for bay in range(width_bays) if tile_at(bay, 0) in roads}
	beyond = street | {tile_at(-2, -1), tile_at(width_bays + 1, -1)}
	for tile in street:
		roads[tile] = road_sprite(tile, beyond | entries, STRAIGHT_ROADS["y"])
	strip_w, strip_h = frame.strip_size
	canvas = Image.new("P", (strip_w * zoom, strip_h * zoom), 0)
	canvas.putpalette(flat_palette)

	def paste(image: Image.Image, at: tuple[int, int]) -> None:
		canvas.paste(image, at, image.point(lambda i: 255 if i else 0, "1"))

	tiles = sorted({frame.tile(b, d) for b in range(width_bays + 2) for d in range(depth + 2)}, key=lambda t: (t[0] + t[1], t[0]))
	for tile in tiles:
		image, xoffs, yoffs = ogfx[roads.get(tile, GRASS)]
		image = image.resize((image.width * zoom, image.height * zoom), Image.Resampling.NEAREST)
		left, top = frame.tile_top(tile, zoom)
		paste(image, (left + xoffs * zoom, top + yoffs * zoom))
	for tile, name in sorted(floors, key=lambda floor: floor[0][0] + floor[0][1]):
		image, xoffs, yoffs = sprites[name][zoom]
		left, top = frame.tile_top(tile, zoom)
		paste(image, (left + xoffs, top + yoffs))
	for layer in ("ground", "furniture"):
		ordered = sorted(pieces, key=lambda p: (p[0][0] + p[0][1], side_depth(frame, p[1])))
		for tile, _, name in ordered:
			sprite = sprites.get(f"{layer}/{name}")
			if sprite is None:
				continue
			image, xoffs, yoffs = sprite[zoom]
			left, top = frame.tile_top(tile, zoom)
			paste(image, (left + xoffs, top + yoffs))
	bbox = Image.fromarray((np.asarray(canvas) != 0).astype(np.uint8)).getbbox()
	canvas.putpalette([*PREVIEW_BACKGROUND, *flat_palette[3:]])
	return canvas.convert("RGB").crop(bbox)


def side_depth(frame: Layout, role: str) -> float:
	"""How far toward the viewer a side of a tile lies, so the nearer side's furniture draws over the farther's."""
	across = {"left": 1.75, "head": 8.0, "right": 14.25}[role]
	x, y = frame.world_raw(8, across)
	return x + y


def preview(sprites_by: dict[tuple[str, str], dict[str, Zoomed]], zoom: int, scenes: dict[str, tuple[Yard, ...]], show: int, out: Path) -> None:
	"""A row a kind and facing, a scene a column, labelled, at @p zoom shown @p show times bigger."""
	font = ImageFont.truetype("/usr/share/fonts/dejavu/DejaVuSans.ttf", 14)
	rows = [(kind, facing) for kind in KINDS for facing in FACINGS]
	images = {(row, name): scene_image(*row, yards, sprites_by[row], zoom) for row in rows for name, yards in scenes.items()}
	images = {key: image.resize((image.width * show, image.height * show), Image.Resampling.NEAREST) for key, image in images.items()}
	pad, label_w, head_h = 12, 110, 24
	column_w = {name: max(images[(row, name)].width for row in rows) for name in scenes}
	row_h = {row: max(images[(row, name)].height for name in scenes) for row in rows}
	width = label_w + sum(column_w.values()) + pad * (len(scenes) + 1)
	height = head_h + sum(row_h.values()) + pad * (len(rows) + 1)
	sheet = Image.new("RGB", (width, height), PREVIEW_BACKGROUND)
	draw = ImageDraw.Draw(sheet)
	x = label_w + pad
	for name in scenes:
		draw.text((x, 6), name, font=font, fill=(222, 224, 228))
		x += column_w[name] + pad
	y = head_h + pad
	for row in rows:
		draw.text((pad, y + 4), f"{row[0]} {row[1].upper()}", font=font, fill=(222, 224, 228))
		x = label_w + pad
		for name in scenes:
			sheet.paste(images[(row, name)], (x, y))
			x += column_w[name] + pad
		y += row_h[row] + pad
	sheet.save(out)


def pictures_present() -> list[tuple[str, str]]:
	return [(kind, facing) for kind in KINDS for facing in FACINGS if all((picture_dir(kind, facing, p) / "gemini_picked.png").exists() for p in PICTURES)]


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.parse_args()
	present = pictures_present()
	missing = [f"{k} {f}" for k in KINDS for f in FACINGS if (k, f) not in present]
	if missing:
		raise SystemExit(f"no picked pictures for: {', '.join(missing)}")
	problems = [*furniture_problems("bus"), *furniture_problems("truck"), *split_problems("bus"), *split_problems("truck"), *floor_problems()]
	if problems:
		raise SystemExit("the yard pieces are not regular:\n" + "\n".join(problems))
	sprites_by = {(kind, facing): yard_sprites(kind, facing) for kind, facing in present}
	flat = {f"{kind}/{facing}/{name}": zoomed for (kind, facing), sprites in sprites_by.items() for name, zoomed in sprites.items()}
	write_sheets(flat)
	preview(sprites_by, 1, SCENES, 2, ART / "yard_preview_1x.png")
	preview(sprites_by, 4, {"2 deep": SCENES["2 deep"]}, 1, ART / "yard_preview_4x.png")


if __name__ == "__main__":
	main()
