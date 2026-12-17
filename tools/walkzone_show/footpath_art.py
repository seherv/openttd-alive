# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Draws the footpath plot's lawn look in one of its layouts: a guide of its pieces, Gemini's redraw of it, the cut into
sprites, and footpath.grf with the shapes towns draw.

Layouts are in LAYOUTS: cross (in art/passages/footpath/), plaza, corners or winding (each in a folder of its name under
it). The cross draws the lamp, the bench along each axis and the footpath sign for each path axis, and the other layouts
borrow them, so their pictures hold only their ground and their own tree. `uv run footpath_art.py guide <layout>`
sketches the ground tile and the layout's pieces on magenta at SCALE times a normal zoom pixel into guide.png.
`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run footpath_art.py draw <layout> <count>` sends the guide with a
style picture and saves try_<n>.png beside it: the user's picked look for the cross, the cross's own tile for the others
so their colours match it. Copy the pick to picked.png. `uv run footpath_art.py cut <layout> [picture]` cuts it, or
another picture of the guide's layout, into sprites.png, sprites_2x.png, sprites_4x.png, sprites.json and mockup.png,
the tile with every piece in place. `uv run footpath_art.py grf <jgrpp checkout>` writes the MIX sprites from the cuts
as media/baseset/footpath.grf, in the order SPR_FOOTPATH_* in table/sprites.h and DrawFootpathTile in object_cmd.cpp
index.
"""
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "industrysets"))
sys.path.insert(0, str(HERE.parent / "roadset"))
import gemini_api
from junction_sprites import GRAIN, GRAIN_LIMIT, GRAIN_SPAN, PAINT_ZOOM, WEAR, ZOOMS, ogfx_sprites, palette_rgb, scaled, scatter

ROOT = HERE.parents[1]
ART = ROOT / "art/passages/footpath"
# The user's pick, look_lawn.jpg at its 2400x1792 size, and where the footpath plot by the fountain lies in it.
STYLE = ROOT / "art/passages/look_lawn.jpg"
STYLE_SIZE = (2400, 1792)
STYLE_CROP = (1029, 891, 1886, 1457)
SIZE = (1376, 768)
SCALE = 12
KEY = (255, 0, 255)
GRASS_SPRITE = 3981

# Tile units from the north corner: x runs down-left on screen, y down-right, 16 to a tile.
PATH_HALF = 2.0
BRANCH_HALF = 1.0
PLAZA_RADIUS = 4.5
BED_RADIUS = 1.8
SPOT_RADIUS = 3.5
# How far the winding path's bends swing off the tile's middle line.
WIND_SWAY = 2.0

# Ground classes at tile points.
OUTSIDE, LAWN, PATH, BED = 0, 1, 2, 3

# DOS palette slots each class of pixel may take: OpenGFX's grass greens and their lighter steps for the lawn, pale
# stone for the paths, and for the furniture any colour short of the animated and company ranges.
LAWN_SLOTS = [*range(81, 87), *range(89, 94), 97, 98]
PATH_SLOTS = [*range(6, 14), *range(28, 32), *range(35, 40), *range(56, 60), *range(110, 112), *range(118, 122)]
PIECE_SLOTS = [*range(1, 16), *range(24, 40), *range(50, 60), *range(104, 122), *range(144, 154)]
BED_SLOTS = [*LAWN_SLOTS, *range(24, 32), 50, 51, 66, 67, 162, 163, 164, 182, 183, 190, 191]
TREE_SLOTS = [*PIECE_SLOTS, *range(80, 104)]

Foot = tuple[int, int]


@dataclass(frozen=True)
class Piece:
	"""A furniture piece in the guide: its sprite name, its foot there and its box around the foot in normal zoom pixels."""
	name: str
	foot: tuple[int, int]
	left: int
	top: int
	right: int
	bottom: int
	slots: list[int] = field(default_factory=lambda: PIECE_SLOTS)


# The guide's ground tile: its top left corner, a tile being 64 by 31 normal zoom pixels.
GROUND_AT = (16, (SIZE[1] - 31 * SCALE) // 2)
PIECES = [
	Piece("lamp", (880, 420), -3, -20, 4, 1),
	Piece("sign_x", (1000, 420), -3, -14, 6, 2),
	Piece("sign_y", (1170, 420), -6, -14, 3, 2),
	Piece("bench_x", (950, 650), -5, -6, 6, 4),
	Piece("bench_y", (1170, 650), -5, -6, 6, 4),
]
TREE = Piece("tree", (1296, 420), -5, -12, 5, 2, TREE_SLOTS)
# The cross's sprites, the lamp, benches and signs every layout stands on its ground.
SPRITES = ["ground", "lamp", "bench_x", "bench_y", "sign_x", "sign_y"]
SHARED = SPRITES[1:]
# The sign at an end of the X path guards an edge along the Y axis, and the other way round.
SIGN_SPRITES = {"ne": "sign_x", "sw": "sign_x", "nw": "sign_y", "se": "sign_y"}
# Each foot is the last turned a quarter, so the four serve every layout that turns into itself. On the cross a sign
# stands right of its path's mouth for someone walking in. On the corners the NE sign stands by the mouth at the north
# corner, and the others by the east, south and west corners in turn.
SIGN_FEET = {"ne": (1, 5), "sw": (15, 11), "nw": (11, 1), "se": (5, 15)}
# Half the extent along x and y of what each piece stands on, in tile units.
FOOTPRINTS = {"lamp": (0.5, 0.5), "sign_x": (0.5, 0.5), "sign_y": (0.5, 0.5), "bench_x": (1.5, 0.4), "bench_y": (0.4, 1.5), "tree": (1.0, 1.0)}


def turn[T: (int, float, np.ndarray)](x: T, y: T) -> tuple[T, T]:
	"""A tile point turned a quarter about the middle, carrying axis X's layout onto axis Y's."""
	return y, 16 - x


def unturn[T: (int, float, np.ndarray)](x: T, y: T) -> tuple[T, T]:
	return 16 - y, x


def cross_ground(x: np.ndarray, y: np.ndarray) -> np.ndarray:
	path = (np.abs(x - 8) < PATH_HALF) | (np.abs(y - 8) < PATH_HALF)
	return np.where(path, PATH, LAWN)


def plaza_ground(x: np.ndarray, y: np.ndarray) -> np.ndarray:
	radius = np.hypot(x - 8, y - 8)
	return np.where(radius < BED_RADIUS, BED, np.where(radius < PLAZA_RADIUS, PATH, cross_ground(x, y)))


def corners_ground(x: np.ndarray, y: np.ndarray) -> np.ndarray:
	reach = PATH_HALF * math.sqrt(2)
	path = (np.abs(x - y) < reach) | (np.abs(x + y - 16) < reach) | (np.hypot(x - 8, y - 8) < SPOT_RADIUS)
	return np.where(path, PATH, LAWN)


def wind_point(t: np.ndarray) -> np.ndarray:
	"""The winding path's middle line along axis X, flat at both mouths: the bulge toward SE peaks at t 1/3, NW at 2/3."""
	angle = 2 * np.pi * t
	sway = np.sin(angle) * (1 - np.cos(angle)) / 2 / (3 * math.sqrt(3) / 8)
	return np.stack([16 * t, 8 + WIND_SWAY * sway], 1)


def bezier(points: list[tuple[float, float]]) -> np.ndarray:
	"""A cubic Bezier curve through its four control @p points, sampled finely."""
	t = np.linspace(0, 1, 120)[:, None]
	p0, p1, p2, p3 = (np.array(point, float) for point in points)
	return (1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t**2 * p2 + t**3 * p3


def wind_branches() -> np.ndarray:
	"""The two narrow paths. They leave the tile's middle at right angles to the S and curve the same way round as it, like
	a pinwheel, to reach their edges at right angles."""
	toward_sw = wind_point(np.array([0.501]))[0] - wind_point(np.array([0.499]))[0]
	toward_sw /= np.linalg.norm(toward_sw)
	toward_nw = np.array([toward_sw[1], -toward_sw[0]])
	northwest = bezier([(8, 8), tuple(np.array([8, 8]) + 3 * toward_nw), (8, 3), (8, -1)])
	return np.concatenate([northwest, 16 - northwest])


WIND_MAIN = wind_point(np.linspace(-0.1, 1.1, 360))
WIND_BRANCHES = wind_branches()


def near(x: np.ndarray, y: np.ndarray, curve: np.ndarray, reach: float) -> np.ndarray:
	"""Whether each tile point lies within @p reach of a point of @p curve, sampled finely enough to stand for its line."""
	points = np.stack([x.ravel(), y.ravel()], 1)
	hit = np.zeros(len(points), bool)
	for start in range(0, len(curve), 16):
		chunk = curve[start:start + 16]
		distance = ((points[:, None, :] - chunk[None, :, :]) ** 2).sum(2).min(1)
		hit |= distance < reach**2
	return hit.reshape(np.shape(x))


def winding_ground(x: np.ndarray, y: np.ndarray) -> np.ndarray:
	path = near(x, y, WIND_MAIN, PATH_HALF) | near(x, y, WIND_BRANCHES, BRANCH_HALF)
	return np.where(path, PATH, LAWN)


def both(foot: Foot) -> dict[str, Foot]:
	return {"x": foot, "y": foot}


@dataclass(frozen=True)
class Layout:
	"""A footpath plot's ground and where its pieces stand, which DrawFootpathTile's feet tables copy for the MIX shapes.

	`ground` gives the class at tile points of the axis X tile. A layout that turns draws axis Y's tile as X's turned a
	quarter, as its own ground_y sprite, with feet by axis. `shape` tells Gemini the ground.
	Pieces in `paved` stand on the paving, the rest on the lawn. Only the cross draws the SHARED pieces.
	"""
	name: str
	folder: Path
	ground: Callable[[np.ndarray, np.ndarray], np.ndarray]
	lamp: dict[str, Foot]
	benches: dict[str, Foot]
	shape: str
	turns: bool = False
	tree: dict[str, Foot] = field(default_factory=dict)
	paved: frozenset[str] = frozenset()

	@property
	def shares(self) -> bool:
		return self.folder != ART

	@property
	def pieces(self) -> list[Piece]:
		"""The pieces its picture holds."""
		return ([] if self.shares else PIECES) + ([TREE] if self.tree else [])

	@property
	def sprites(self) -> list[str]:
		"""The sprites its cut holds."""
		grounds = ["ground"] + (["ground_y"] if self.turns else [])
		return grounds + ([] if self.shares else SHARED) + (["tree"] if self.tree else [])

	def placed(self, axis: str) -> list[tuple[str, Foot]]:
		"""Each sprite on the tile walked along @p axis with its foot, every sign drawn."""
		pieces = [("lamp", self.lamp[axis]), (f"bench_{axis}", self.benches[axis])]
		pieces += [("tree", self.tree[axis])] if self.tree else []
		return pieces + [(SIGN_SPRITES[side], foot) for side, foot in SIGN_FEET.items()]


LAYOUTS = {layout.name: layout for layout in [
	Layout("cross", ART, cross_ground, both((4, 11)), {"x": (12, 5), "y": (5, 4)},
		"a short-mown lawn crossed by two pale paved footpaths that meet in a small paved square in its middle. Each path runs straight from one edge of the tile to the opposite edge and stays open there, so the tile opens to all four sides."),
	Layout("plaza", ART / "plaza", plaza_ground, both((4, 12)), {"x": (13, 4), "y": (4, 3)},
		"a short-mown lawn crossed by two pale paved footpaths, each running straight from the middle of one edge of the tile to the middle of the opposite edge and open there, so the tile opens to all four sides. In the middle the paths widen into a round paved plaza, and in the plaza's centre lies a small round bed of low red and yellow flowers, flat on the ground, drawn as clusters of small blossoms among green leaves rather than the sketch's chequer pattern."),
	Layout("corners", ART / "corners", corners_ground, both((8, 8)), {"x": (8, 2), "y": (2, 8)},
		"a short-mown lawn crossed by two pale paved footpaths that run corner to corner: one straight down the picture from the tile's top corner to its bottom corner, the other straight across from its left corner to its right corner. They meet in a small round paved spot in the middle, and each path stays open at its corner, so the tile opens to all four sides.", paved=frozenset({"lamp"})),
	Layout("winding", ART / "winding", winding_ground, {"x": (15, 3), "y": turn(15, 3)}, {"x": (4, 5), "y": turn(4, 5)},
		"a short-mown lawn with one pale paved footpath that winds through it in a gentle S curve, from the middle of the tile's upper right edge to the middle of its lower left edge, and two narrower paved paths that branch off its middle in soft curves, bending the same way round as the S, to the middle of the other two edges. Every path stays open at the tile's edge, so the tile opens to all four sides. Draw the curves smooth and round, never as straight lines with corners.",
		turns=True, tree={"x": (3, 3), "y": (13, 5)}),
]}
# footpath.grf's sprites in order, each a layout's cut and a sprite of it: the plaza's ground, the shared pieces, then
# the winding shape's grounds and tree.
MIX = [("plaza", "ground"), *(("cross", name) for name in SHARED), ("winding", "ground"), ("winding", "ground_y"), ("winding", "tree")]

PROMPT = """Redraw this sketch as clean pixel art for the transport game OpenTTD, in the style of the second picture, keeping every item exactly where the sketch puts it and exactly as big.
The second picture shows the look to match: a small public footpath plot in a continental European town, a lawn crossed by two pale paved paths, with a slim black lamp post, a wooden bench and small round blue footpath signs.
On the left is one isometric ground tile seen from above: {shape}{follow} Pave the paths in pale warm grey slabs with fine joints and a thin darker kerb line along their edges, and give the lawn the game's grass texture with a little variation. Keep the diamond exactly its shape and size, with nothing standing on it: no wall, fence, hedge, kerb stone row, lamp, bench, sign or tree on the tile.
On the right, each item stands on its own with its foot where the sketch's foot is:
- a slim black cast iron lamp post with a small lantern on top, its glass pale yellow;
- two continental European footpath signs, each a small round blue disc with a thin white rim and a white adult and child walking hand in hand, on a thin grey metal post. Each disc is turned the way the sketch slants it;
- two wooden park benches with a dark metal frame, a slatted seat and backrest, each turned along the way the sketch draws it, the seat toward the viewer.{tree}
Use flat colours and crisp pixel edges, no anti-aliasing into the background, no shadows. Keep the background the same flat magenta (#FF00FF) everywhere outside the tile and the items. Draw nothing else, no text."""
FOLLOW = " Follow the sketch's path shape exactly, not the second picture's."
TREE_LINE = "\n- a small round deciduous tree, a short dark trunk under a dense round crown of mid green leaves."
SHARED_PROMPT = """Redraw this sketch as clean pixel art for the transport game OpenTTD, keeping every item exactly where the sketch puts it and exactly as big.
On the left is one isometric ground tile seen from above: {shape} Follow the sketch's path shape exactly, not the second picture's.
The second picture is a finished tile of the same set, and this tile must look like its sibling: copy its colours and textures exactly. The lawn takes the same bright short-mown green with the same fine grass texture, and the paths the same pale cream slabs with fine joints and the same thin darker kerb line along their edges. Do not darken, grey or mottle the lawn or the paving.
Keep the diamond exactly its shape, size and place, in the left half of the picture with wide magenta margins above and below it, and draw nothing standing on it: no wall, fence, hedge, kerb stone row, lamp, bench, sign or tree on the tile.{tree}
Use flat colours and crisp pixel edges, no anti-aliasing into the background, no shadows. Keep the background the same flat magenta (#FF00FF) everywhere else. Draw nothing else, no text."""
SHARED_TREE = "\nOn the right a small round deciduous tree stands on its own with its foot where the sketch's foot is: a short dark trunk under a dense round crown of mid green leaves."


def prompt(layout: Layout) -> str:
	if layout.shares:
		return SHARED_PROMPT.format(shape=layout.shape, tree=SHARED_TREE if layout.tree else "")
	follow = FOLLOW if layout.name != "cross" else ""
	return PROMPT.format(shape=layout.shape, follow=follow, tree=TREE_LINE if layout.tree else "")


def tile_screen(x: float, y: float, height: float = 0.0) -> tuple[float, float]:
	"""Normal zoom screen pixels of a tile point from the tile's north corner, a height in pixels raising it."""
	return 2 * (y - x), x + y - height


def ground_class(layout: Layout, x: np.ndarray, y: np.ndarray, axis: str = "x") -> np.ndarray:
	"""The class at tile points of the tile walked along @p axis, OUTSIDE off the tile."""
	inside = (x >= 0) & (x < 16) & (y >= 0) & (y < 16)
	source_x, source_y = (x, y) if axis == "x" else unturn(x, y)
	return np.where(inside, layout.ground(source_x, source_y), OUTSIDE)


def ground_points(width: int, height: int, step: float) -> tuple[np.ndarray, np.ndarray]:
	"""The tile point of each pixel centre of a ground image @p step pixels to a normal zoom pixel, its left edge 31 normal
	zoom pixels left of the north corner."""
	columns, rows = np.meshgrid((np.arange(width) + 0.5) / step, (np.arange(height) + 0.5) / step)
	# As junction_sprites.tile_points, which matches OpenGFX's flat ground.
	along = rows + 0.5
	across = (columns - 32) / 2
	return (along - across) / 2, (along + across) / 2


def guide_point(x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The guide pixel of tile points of its ground tile, the inverse of ground_points."""
	along, across = x + y, y - x
	return GROUND_AT[0] + (2 * across + 32) * SCALE, GROUND_AT[1] + (along - 0.5) * SCALE


def palette_array() -> np.ndarray:
	return np.array(palette_rgb(), float)


def grass_grain(palette: np.ndarray) -> np.ndarray:
	"""Each pixel's lightness in OpenGFX's normal zoom grass against the grass round it. Added to the ground's colours,
	it speckles them like the grass tiles beside it, as the crossings' paint is speckled like the asphalt under it."""
	grass = np.asarray(ogfx_sprites()[GRASS_SPRITE][0])
	inside = grass != 0
	luma = palette[grass].mean(2)
	pad = GRAIN_SPAN // 2

	def box_sum(values: np.ndarray) -> np.ndarray:
		return np.lib.stride_tricks.sliding_window_view(np.pad(values, pad), (GRAIN_SPAN, GRAIN_SPAN)).sum((2, 3))

	weight = inside.astype(float)
	mean = box_sum(luma * weight) / np.maximum(box_sum(weight), 1)
	return np.where(inside, np.clip(luma - mean, -GRAIN_LIMIT, GRAIN_LIMIT), 0.0)


def beside(mask: np.ndarray) -> np.ndarray:
	"""The pixels with a side neighbour in @p mask."""
	padded = np.pad(mask, 1)
	return padded[:-2, 1:-1] | padded[2:, 1:-1] | padded[1:-1, :-2] | padded[1:-1, 2:]


def sketch_ground(image: Image.Image, layout: Layout) -> None:
	"""The lawn from OpenGFX's grass, scaled up, the paths flat pale grey with a darker edge where they meet the lawn, and
	the flower bed red and yellow on soil."""
	width, height = 64 * SCALE, 31 * SCALE
	x, y = ground_points(width, height, SCALE)
	classes = ground_class(layout, x, y)
	grass, _, _ = ogfx_sprites()[GRASS_SPRITE]
	grass_indices = np.asarray(grass.resize((width, height), Image.Resampling.NEAREST))
	# The sprite's clear rim shows blue, so it takes a green the sprite uses.
	grass_rgb = palette_array()[np.where(grass_indices == 0, 89, grass_indices)]
	edge = np.zeros_like(classes, bool)
	for dx, dy in ((0.25, 0), (-0.25, 0), (0, 0.25), (0, -0.25)):
		edge |= ground_class(layout, x + dx, y + dy) == LAWN
	edge &= classes == PATH
	joint = (np.mod(x, 2) < 0.2) | (np.mod(y, 2) < 0.2)
	slab_rgb = np.where(joint[..., None], np.array([160, 150, 136]), np.array([192, 182, 166]))
	path_rgb = np.where(edge[..., None], np.array([132, 126, 118]), slab_rgb)
	columns, rows = np.meshgrid(np.arange(width) // SCALE, np.arange(height) // SCALE)
	flowers = np.array([[212, 52, 52], [252, 212, 0], [56, 104, 40]])
	bed_rgb = flowers[(columns + 2 * rows) % 3]
	pixels = np.asarray(image).copy()
	block = pixels[GROUND_AT[1]:GROUND_AT[1] + height, GROUND_AT[0]:GROUND_AT[0] + width]
	block[classes == LAWN] = grass_rgb[classes == LAWN]
	block[classes == PATH] = path_rgb[classes == PATH]
	block[classes == BED] = bed_rgb[classes == BED]
	image.paste(Image.fromarray(pixels))


def at(piece: Piece, x: float, y: float, height: float) -> tuple[float, float]:
	"""A point of @p piece, in tile units and pixels up from its foot, in guide pixels."""
	sx, sy = tile_screen(x, y, height)
	return piece.foot[0] + (sx + 0.5) * SCALE, piece.foot[1] + (sy + 1) * SCALE


def sketch_lamp(draw: ImageDraw.ImageDraw, piece: Piece) -> None:
	fx, fy = piece.foot
	draw.rectangle([fx, fy - 16 * SCALE, fx + SCALE - 1, fy + SCALE - 1], fill=(36, 36, 40))
	draw.rectangle([fx - SCALE, fy - 19 * SCALE, fx + 2 * SCALE - 1, fy - 16 * SCALE - 1], fill=(36, 36, 40))
	draw.rectangle([fx - SCALE // 2, fy - 18.5 * SCALE, fx + 1.5 * SCALE - 1, fy - 16.5 * SCALE], fill=(240, 224, 150))


def sketch_sign(draw: ImageDraw.ImageDraw, piece: Piece, plane: str) -> None:
	"""A round sign whose disc stands along @p plane, the axis of the plot edge it guards."""
	fx, fy = piece.foot
	draw.rectangle([fx, fy - 7 * SCALE, fx + SCALE - 1, fy + SCALE - 1], fill=(130, 130, 136))

	def disc(radius: float, height_radius: float) -> list[tuple[float, float]]:
		points = []
		for step in range(32):
			angle = 2 * math.pi * step / 32
			along = radius * math.cos(angle)
			x, y = (0.0, along) if plane == "y" else (along, 0.0)
			points.append(at(piece, x, y, 8.5 + height_radius * math.sin(angle)))
		return points

	draw.polygon(disc(1.0, 2.0), fill=(250, 250, 250))
	draw.polygon(disc(0.8, 1.6), fill=(0, 72, 184))
	figures = [at(piece, *((0.0, -0.3) if plane == "y" else (-0.3, 0.0)), 8.5), at(piece, *((0.0, 0.3) if plane == "y" else (0.3, 0.0)), 8.0)]
	for (x, y), size in zip(figures, (0.45, 0.3)):
		draw.rectangle([x - 0.3 * SCALE, y - size * 2 * SCALE, x + 0.3 * SCALE, y + size * 2 * SCALE], fill=(250, 250, 250))


def sketch_bench(draw: ImageDraw.ImageDraw, piece: Piece, axis: str) -> None:
	"""A bench 3 tile units long along @p axis, its seat toward the viewer and its backrest behind."""

	def p(along: float, across: float, height: float) -> tuple[float, float]:
		return at(piece, along, across, height) if axis == "x" else at(piece, across, along, height)

	wood, frame = (150, 100, 52), (44, 44, 48)
	for along in (-1.3, 1.3):
		draw.line([p(along, 0.3, 0), p(along, 0.3, 1.5)], fill=frame, width=SCALE // 2)
		draw.line([p(along, -0.4, 0), p(along, -0.4, 3.5)], fill=frame, width=SCALE // 2)
	draw.polygon([p(-1.5, -0.4, 1.5), p(1.5, -0.4, 1.5), p(1.5, 0.4, 1.5), p(-1.5, 0.4, 1.5)], fill=wood)
	draw.polygon([p(-1.5, -0.4, 2.0), p(1.5, -0.4, 2.0), p(1.5, -0.4, 3.5), p(-1.5, -0.4, 3.5)], fill=(128, 84, 40))


def sketch_tree(draw: ImageDraw.ImageDraw, piece: Piece) -> None:
	fx, fy = piece.foot
	draw.rectangle([fx, fy - 4 * SCALE, fx + SCALE - 1, fy + SCALE - 1], fill=(92, 60, 32))
	middle = (fx + SCALE / 2, fy - 7.5 * SCALE)
	radius = 4.5 * SCALE
	draw.ellipse([middle[0] - radius, middle[1] - radius, middle[0] + radius, middle[1] + radius], fill=(60, 120, 44))
	draw.ellipse([middle[0] - radius / 2, middle[1] - radius * 0.8, middle[0] + radius / 4, middle[1] - radius / 4], fill=(96, 156, 64))


def ground_box() -> tuple[int, int, int, int]:
	return 0, 0, GROUND_AT[0] + 64 * SCALE + 2 * SCALE, SIZE[1]


def check_layout(layout: Layout) -> None:
	"""Each fit reads its region's opaque box, so a region that reaches another item stretches the fit."""
	boxes = {"ground": ground_box()} | {piece.name: piece_box(piece) for piece in layout.pieces}
	for first, a in boxes.items():
		for second, b in boxes.items():
			if first < second and a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]:
				raise SystemExit(f"the guide regions of {first} and {second} overlap")


def check_feet(layout: Layout) -> None:
	"""Each piece on each axis' tile stands with all its footprint on its ground, lawn unless the layout paves it, so no
	path edge runs under it."""
	spread = np.linspace(-1, 1, 9)
	along_x, along_y = np.meshgrid(spread, spread)
	for axis in ("x", "y"):
		for name, (x, y) in layout.placed(axis):
			half_x, half_y = FOOTPRINTS[name]
			classes = ground_class(layout, x + along_x * half_x, y + along_y * half_y, axis)
			wanted = PATH if name in layout.paved else LAWN
			if (classes != wanted).any():
				raise SystemExit(f"{layout.name}: {name} at {(x, y)} on the axis {axis} tile stands off its {'paving' if wanted == PATH else 'lawn'}")


def guide(layout: Layout) -> Image.Image:
	check_layout(layout)
	check_feet(layout)
	image = Image.new("RGB", SIZE, KEY)
	sketch_ground(image, layout)
	draw = ImageDraw.Draw(image)
	by_name = {piece.name: piece for piece in layout.pieces}
	if not layout.shares:
		sketch_lamp(draw, by_name["lamp"])
		sketch_sign(draw, by_name["sign_x"], "y")
		sketch_sign(draw, by_name["sign_y"], "x")
		sketch_bench(draw, by_name["bench_x"], "x")
		sketch_bench(draw, by_name["bench_y"], "y")
	if layout.tree:
		sketch_tree(draw, by_name["tree"])
	return image


def style(layout: Layout) -> Image.Image:
	"""The user's picked look for the cross, the cross's drawn tile for a layout that must match it."""
	if layout.shares:
		return Image.open(ART / "picked.png").convert("RGB").resize(SIZE, Image.Resampling.LANCZOS).crop(ground_box())
	picture = Image.open(STYLE).convert("RGB").resize(STYLE_SIZE, Image.Resampling.LANCZOS)
	return picture.crop(STYLE_CROP)


def draw_tries(layout: Layout, count: int) -> None:
	work = Path(os.environ["INDSETS_WORK"])
	layout.folder.mkdir(parents=True, exist_ok=True)
	sketch = guide(layout)
	sketch.save(layout.folder / "guide.png")
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in layout.folder.glob("try_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt(layout), [sketch, style(layout)], layout.folder / f"try_{n}.png", work / "gemini_ledger.jsonl", "16:9")


def opaque(picture: np.ndarray) -> np.ndarray:
	"""Pixels off the magenta key, which Gemini draws a little off."""
	return np.linalg.norm(picture - np.array(KEY, float), axis=-1) > 90


def bbox(mask: np.ndarray) -> tuple[int, int, int, int]:
	rows, columns = np.nonzero(mask)
	return int(columns.min()), int(rows.min()), int(columns.max()) + 1, int(rows.max()) + 1


def region_box(picture: np.ndarray, box: tuple[int, int, int, int]) -> tuple[float, float, float, float]:
	"""The opaque box of @p picture inside @p box, in picture pixels."""
	left, top, right, bottom = box
	inner = bbox(opaque(picture[top:bottom, left:right]))
	return left + inner[0], top + inner[1], left + inner[2], top + inner[3]


@dataclass(frozen=True)
class Fit:
	"""How a guide region maps onto Gemini's picture: a guide point g maps to offset + g * scale."""
	scale_x: float
	scale_y: float
	offset_x: float
	offset_y: float

	def place(self, x: float, y: float) -> tuple[float, float]:
		return self.offset_x + x * self.scale_x, self.offset_y + y * self.scale_y

	def block(self, left: float, top: float, step: float) -> tuple[slice, slice]:
		"""The picture's rows and columns under the guide square at @p left, @p top, @p step wide, at least one pixel."""
		x0, y0 = self.place(left, top)
		x1, y1 = self.place(left + step, top + step)
		column, row = max(round(x0), 0), max(round(y0), 0)
		return slice(row, max(round(y1), row + 1)), slice(column, max(round(x1), column + 1))


def fit(picture: np.ndarray, reference: np.ndarray, box: tuple[int, int, int, int]) -> Fit:
	"""Gemini's drawing of the guide's item in @p box, matched by the opaque box of each."""
	ref = region_box(reference, box)
	pic = region_box(picture, box)
	scale_x = (pic[2] - pic[0]) / (ref[2] - ref[0])
	scale_y = (pic[3] - pic[1]) / (ref[3] - ref[1])
	return Fit(scale_x, scale_y, pic[0] - ref[0] * scale_x, pic[1] - ref[1] * scale_y)


def nearest_slots(colours: np.ndarray, palette: np.ndarray, slots: list[int]) -> np.ndarray:
	choices = palette[slots]
	distance = ((colours[:, None, :] - choices[None, :, :]) ** 2).sum(2)
	return np.array(slots)[distance.argmin(1)]


def is_green(colours: np.ndarray) -> np.ndarray:
	return (colours[..., 1] > colours[..., 0] + 8) & (colours[..., 1] > colours[..., 2] + 8)


def cut_ground(picture: np.ndarray, placed: Fit, zoom: int, palette: np.ndarray, layout: Layout, axis: str) -> tuple[Image.Image, int, int]:
	"""The tile walked along @p axis at @p zoom: each pixel's class from the layout, its colour the mean of Gemini's
	pixels of that class in its block of the drawn tile, so a path edge Gemini drew a little off never paints grass on
	the path. A flower bed pixel takes its block's most common slot instead, as a mean of reds and yellows is brown. Axis
	Y's tile of a turning layout reads the drawn tile turned back. The outline is OpenGFX's normal zoom one scaled up, as
	the neighbouring tiles draw it, or a gap shows between them. Lawn and path take OpenGFX's grass speckle, and from 2x
	up WEAR of the path's edge pixels grass over, as the crossings' paint wears. 4x is cut at PAINT_ZOOM and doubled."""
	cut_zoom = PAINT_ZOOM[zoom]
	width, height = 64 * cut_zoom, 31 * cut_zoom
	x, y = ground_points(width, height, cut_zoom)
	outline = np.asarray(ogfx_sprites()[GRASS_SPRITE][0]) != 0
	inside = scaled(outline, cut_zoom)
	clipped_x, clipped_y = np.clip(x, 0, 15.99), np.clip(y, 0, 15.99)
	classes = np.where(inside, ground_class(layout, clipped_x, clipped_y, axis), OUTSIDE)
	if cut_zoom > 1:
		path = classes == PATH
		worn = path & beside(classes == LAWN) & (scatter(classes.shape) < WEAR)
		classes = np.where(worn, LAWN, classes)
	grain = scaled(grass_grain(palette), cut_zoom) * GRAIN
	source_x, source_y = (x, y) if axis == "x" else unturn(x, y)
	guide_x, guide_y = guide_point(source_x, source_y)
	step = SCALE / cut_zoom
	indices = np.zeros((height, width), np.uint8)
	mask = opaque(picture)
	green = is_green(picture)
	fallback = {LAWN: picture[green].mean(0), PATH: picture[mask & ~green].mean(0)}
	for row in range(height):
		for column in range(width):
			wanted = classes[row, column]
			if wanted == OUTSIDE:
				continue
			ys, xs = placed.block(guide_x[row, column] - step / 2, guide_y[row, column] - step / 2, step)
			colours = picture[ys, xs].reshape(-1, 3)
			if wanted == BED:
				shown = colours[mask[ys, xs].ravel()]
				if len(shown) == 0:
					shown = fallback[LAWN][None, :]
				indices[row, column] = np.bincount(nearest_slots(shown, palette, BED_SLOTS)).argmax()
				continue
			# The key counts as no colour, or a path at the drawn tile's edge takes its pink.
			matching = colours[mask[ys, xs].ravel() & (is_green(colours) == (wanted == LAWN))]
			colour = matching.mean(0) if len(matching) else fallback[wanted]
			speckled = np.clip(colour + grain[row, column], 0, 255)[None, :]
			indices[row, column] = nearest_slots(speckled, palette, LAWN_SLOTS if wanted == LAWN else PATH_SLOTS)[0]
	return Image.fromarray(scaled(indices, zoom // cut_zoom), "P"), -31 * zoom, 0


def cut_piece(picture: np.ndarray, placed: Fit, piece: Piece, zoom: int, palette: np.ndarray) -> tuple[Image.Image, int, int]:
	"""One piece at @p zoom, offsets from its foot: each pixel the most common nearest slot of its block, clear where the
	key covers most of it. 4x is cut at PAINT_ZOOM and doubled, as the ground."""
	cut_zoom = PAINT_ZOOM[zoom]
	factor = zoom // cut_zoom
	mask = opaque(picture)
	left, top = piece.left * cut_zoom, piece.top * cut_zoom
	width, height = (piece.right - piece.left) * cut_zoom, (piece.bottom - piece.top) * cut_zoom
	step = SCALE / cut_zoom
	indices = np.zeros((height, width), np.uint8)
	for row in range(height):
		for column in range(width):
			ys, xs = placed.block(piece.foot[0] + (left + column) * step, piece.foot[1] + (top + row) * step, step)
			block = mask[ys, xs]
			if block.size == 0 or block.mean() < 0.5:
				continue
			nearest = nearest_slots(picture[ys, xs][block], palette, piece.slots)
			indices[row, column] = np.bincount(nearest).argmax()
	box = Image.fromarray(indices, "P").getbbox()
	if box is None:
		raise SystemExit(f"{piece.name} came out empty at zoom {zoom}")
	cropped = indices[box[1]:box[3], box[0]:box[2]]
	return Image.fromarray(scaled(cropped, factor), "P"), (left + box[0]) * factor, (top + box[1]) * factor


def piece_box(piece: Piece) -> tuple[int, int, int, int]:
	"""The guide region an item is looked for in: its box with a margin, in guide pixels."""
	margin = SCALE
	fx, fy = piece.foot
	return fx + piece.left * SCALE - margin, fy + piece.top * SCALE - margin, fx + piece.right * SCALE + margin, fy + piece.bottom * SCALE + margin


Zoomed = dict[int, tuple[Image.Image, int, int]]


def cut_all(layout: Layout, source: Path) -> dict[str, Zoomed]:
	check_feet(layout)
	picture = np.asarray(Image.open(source).convert("RGB").resize(SIZE, Image.Resampling.LANCZOS)).astype(float)
	reference = np.asarray(Image.open(layout.folder / "guide.png").convert("RGB")).astype(float)
	palette = palette_array()
	flat_palette = [int(value) for colour in palette for value in colour]
	ground_fit = fit(picture, reference, ground_box())
	sprites: dict[str, Zoomed] = {}
	grounds = [("ground", "x")] + ([("ground_y", "y")] if layout.turns else [])
	for name, axis in grounds:
		sprites[name] = {}
		for zoom in ZOOMS:
			image, xoffs, yoffs = cut_ground(picture, ground_fit, zoom, palette, layout, axis)
			image.putpalette(flat_palette)
			sprites[name][zoom] = (image, xoffs, yoffs)
	for piece in layout.pieces:
		placed = fit(picture, reference, piece_box(piece))
		sprites[piece.name] = {}
		for zoom in ZOOMS:
			image, xoffs, yoffs = cut_piece(picture, placed, piece, zoom, palette)
			image.putpalette(flat_palette)
			sprites[piece.name][zoom] = (image, xoffs, yoffs)
	return sprites


def sheet_name(zoom: int) -> str:
	return "sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"


Placements = dict[str, dict[str, list[int]]]


def save_sheets(sprites: list[tuple[str, Zoomed]], sheets: dict[int, Path]) -> Placements:
	"""One sheet a zoom of the @p sprites side by side, and each sprite's place and offsets in it by name and zoom."""
	gap = 4
	placements: Placements = {name: {} for name, _ in sprites}
	palette = sprites[0][1][1][0].getpalette()
	for zoom in ZOOMS:
		images = [(name, *zoomed[zoom]) for name, zoomed in sprites]
		width = sum(image.width for _, image, _, _ in images) + gap * (len(images) + 1)
		height = max(image.height for _, image, _, _ in images) + 2 * gap
		sheet = Image.new("P", (width, height), 0)
		sheet.putpalette(palette)
		x = gap
		for name, image, xoffs, yoffs in images:
			sheet.paste(image, (x, gap))
			placements[name][str(zoom)] = [x, gap, image.width, image.height, xoffs, yoffs]
			x += image.width + gap
		sheet.save(sheets[zoom])
	return placements


def save_cut(layout: Layout, sprites: dict[str, Zoomed]) -> None:
	sheets = {zoom: layout.folder / sheet_name(zoom) for zoom in ZOOMS}
	placements = save_sheets([(name, sprites[name]) for name in layout.sprites], sheets)
	(layout.folder / "sprites.json").write_text(json.dumps(placements, indent=1) + "\n")


def load_cut(layout: Layout) -> dict[str, Zoomed]:
	layout_json = json.loads((layout.folder / "sprites.json").read_text())
	sheets = {zoom: Image.open(layout.folder / sheet_name(zoom)) for zoom in ZOOMS}
	result: dict[str, Zoomed] = {}
	for name in layout.sprites:
		result[name] = {}
		for zoom in ZOOMS:
			left, top, width, height, xoffs, yoffs = layout_json[name][str(zoom)]
			result[name][zoom] = (sheets[zoom].crop((left, top, left + width, top + height)), xoffs, yoffs)
	return result


def mockup(layout: Layout, sprites: dict[str, Zoomed], zoom: int, axis: str) -> Image.Image:
	"""The tile walked along @p axis at @p zoom with its lamp, bench, tree and all four signs, drawn back to front."""
	ground_name = "ground_y" if axis == "y" and layout.turns else "ground"
	ground, gx, gy = sprites[ground_name][zoom]
	origin = (40 * zoom, 30 * zoom)
	canvas = Image.new("RGB", (origin[0] + 40 * zoom, origin[1] + 40 * zoom), (72, 76, 84))
	canvas.paste(ground.convert("RGB"), (origin[0] + gx, origin[1] + gy), ground.point(lambda i: 255 if i else 0, "1"))
	placed = sorted(layout.placed(axis), key=lambda item: item[1][0] + item[1][1])
	for name, (x, y) in placed:
		image, xoffs, yoffs = sprites[name][zoom]
		sx, sy = tile_screen(x, y)
		at_x, at_y = origin[0] + int(sx * zoom) + xoffs, origin[1] + int(sy * zoom) + yoffs
		canvas.paste(image.convert("RGB"), (at_x, at_y), image.point(lambda i: 255 if i else 0, "1"))
	return canvas


def save_mockup(layout: Layout, sprites: dict[str, Zoomed]) -> None:
	"""Each axis' tile at every zoom, scaled up to the 4x size, side by side. The SHARED pieces come from the cross's cut."""
	if layout.shares:
		sprites = load_cut(LAYOUTS["cross"]) | sprites
	panels = []
	for axis in ("x", "y"):
		for zoom in ZOOMS:
			panel = mockup(layout, sprites, zoom, axis)
			panels.append(panel.resize((panel.width * 4 // zoom, panel.height * 4 // zoom), Image.Resampling.NEAREST))
	canvas = Image.new("RGB", (sum(panel.width for panel in panels), max(panel.height for panel in panels)), (72, 76, 84))
	x = 0
	for panel in panels:
		canvas.paste(panel, (x, 0))
		x += panel.width
	canvas.save(layout.folder / "mockup.png")


# grfcodec 6.1 hangs on an nfo without its escape and format lines, so the header copies the one it writes.
NFO_HEADER = """// Written by tools/walkzone_show/footpath_art.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""
ZOOM_NAMES = {1: "normal", 2: "zi2", 4: "zi4"}


def write_grf(checkout: Path) -> None:
	"""The MIX sprites from their layouts' cuts in sheets and an nfo listing each sprite at normal zoom then its
	alternatives, in <checkout>/media/baseset/footpath/, encoded by grfcodec as a container 2 footpath.grf beside it."""
	for name in {layout for layout, _ in MIX}:
		check_feet(LAYOUTS[name])
	baseset = checkout / "media/baseset"
	source_dir = baseset / "footpath"
	source_dir.mkdir(parents=True, exist_ok=True)
	cuts = {name: load_cut(LAYOUTS[name]) for name in {layout for layout, _ in MIX}}
	mixed = [(f"{layout}_{sprite}", cuts[layout][sprite]) for layout, sprite in MIX]
	sheet_names = {zoom: "footpath.png" if zoom == 1 else f"footpath_{zoom}x.png" for zoom in ZOOMS}
	placements = save_sheets(mixed, {zoom: source_dir / name for zoom, name in sheet_names.items()})
	lines = []
	for zoom in ZOOMS:
		for number, (sprite, _) in enumerate(mixed):
			x, y, width, height, xoffs, yoffs = placements[sprite][str(zoom)]
			lead = f"{number:5}" if zoom == 1 else "    |"
			lines.append((number, zoom, f"{lead} sprites/{sheet_names[zoom]} 8bpp {x:4} {y:4} {width:4} {height:4} {xoffs:4} {yoffs:4} {ZOOM_NAMES[zoom]}"))
	lines.sort(key=lambda line: (line[0], line[1]))
	(source_dir / "footpath.nfo").write_text(NFO_HEADER + "\n".join(line for _, _, line in lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "footpath.grf"], cwd=work, check=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "footpath.grf", baseset / "footpath.grf")
	print(f"{len(mixed)} sprites written to {baseset / 'footpath.grf'}")


def main() -> None:
	if len(sys.argv) == 3 and sys.argv[1] == "grf":
		write_grf(Path(sys.argv[2]).resolve())
		return
	wanted = {"guide": 0, "draw": 1, "cut": 0}
	if len(sys.argv) < 3 or sys.argv[2] not in LAYOUTS or len(sys.argv) - 3 < wanted.get(sys.argv[1], 0):
		raise SystemExit(__doc__)
	command, layout, rest = sys.argv[1], LAYOUTS[sys.argv[2]], sys.argv[3:]
	if command == "guide":
		layout.folder.mkdir(parents=True, exist_ok=True)
		guide(layout).save(layout.folder / "guide.png")
	elif command == "draw":
		draw_tries(layout, int(rest[0]))
	elif command == "cut":
		sprites = cut_all(layout, Path(rest[0]) if rest else layout.folder / "picked.png")
		save_cut(layout, sprites)
		save_mockup(layout, load_cut(layout))
	else:
		raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
