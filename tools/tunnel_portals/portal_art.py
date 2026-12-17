# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Draws the sunk rail tunnel portal (DESIGN.md City transit, direction B) in one of its looks: a guide of the four
portal tiles, Gemini's redraw of it, the cut into sprites, and tunnel_portals.grf for jgrpp.

A sunk portal is a flat tile whose track ramps down one level from its outer edge to a tunnel mouth on its inner edge,
an open concrete trough between two 3 unit ground strips. The geometry lives here as solids that rays are cast through,
so the guide, the cut and the preview share one exact shape and Gemini gives only surfaces and colours.

  uv run portal_art.py guide <look>             writes art/tunnel_portals/<look>/guide.png
  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run portal_art.py draw <look> <count>
  uv run portal_art.py cut <look> [picture]     cuts try_N.png, or the guide with `guide`, into sheets (default: the last cut's)
  uv run portal_art.py preview <look>           draws the cut in a town at normal zoom and 2x, close_<zoom>x.png
  uv run portal_art.py grf <look> [--jgrpp DIR]  writes media/baseset/tunnel_portals.grf from that look's cut

The GRF holds 8 sprites, for each DiagDirection NE, SE, SW, NW (from the portal tile into the tunnel) its BACK sprite,
drawn as ground, then its FRONT sprite, drawn over trains on the tile. Both sit on the tile's north corner at its height.
A ninth, the ghost recolour, lightens what lies under a train in a tunnel, so it shows faint over houses by day and night.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/industrysets"))
sys.path.insert(0, str(ROOT / "tools/roadset"))
import gemini_api
import gemini_cut
from junction_sprites import ogfx_sprites, palette_rgb, scaled

ART = ROOT / "art/tunnel_portals"
DIRECTIONS = ("ne", "se", "sw", "nw")
# The mouth faces away from the viewer for these, so FRONT carries the lip over it.
AWAY = ("sw", "se")

# Guide: four tiles in a 2 by 2 grid, SCALE guide pixels to a normal zoom pixel.
SCALE = 8
SIZE = (1200, 896)
ASPECT = "4:3"
KEY = (255, 0, 255)
# Each tile's raster box in normal zoom pixels from its north corner: left, top, width, height.
BOX = (-34, -8, 68, 50)
GAP = 48
MARGIN = (32, 24)
GRID = {"ne": (0, 0), "se": (1, 0), "sw": (0, 1), "nw": (1, 1)}

# Geometry in tile units along the axis from the mouth (a, 0 to 16) and across it (c, the near side at 16), z in pixels.
TROUGH = (3.0, 13.0)
BED = (4.0, 12.0)
OPENING = (4.0, 12.0)
COPING = 0.8
DEPTH = 8.0
OPENING_TOP = -1.0
HEADWALL_DEPTH = 1.0
HEADWALL_SPAN = (2.0, 14.0)
PARAPET_TOP = 2.0
RAIL_C = (2.7, 13.3)
RAIL_TOP = 3.0
LIP_DEPTH = 4.0
# The trough darkens toward the mouth, so a mouth facing away, its opening hidden by the headwall, still reads as a hole.
MOUTH_DARK = 1.0
MOUTH_FADE = 4.0
MOUTH_FLOOR = 0.3

# Ray labels. EMPTY means no solid yet, NONE a solid the sprite leaves clear (the neighbours' ground).
EMPTY, NONE, STRIP, COPE, WALL, GUTTER, BALLAST, HEADWALL, PARAPET, DARK, RAIL, LIP = range(-1, 11)
LABEL_NAMES = {STRIP: "strip", COPE: "coping", WALL: "wall", GUTTER: "gutter", BALLAST: "bed", HEADWALL: "headwall",
	PARAPET: "parapet", DARK: "opening", RAIL: "railing", LIP: "lip"}
# Entry normals in canonical axes.
UP, PLUS_A, MINUS_A, PLUS_C, MINUS_C = range(5)
# Faces in the game's light: flat, facing SW (+x, shaded), facing SE (+y, lit), and the floor's tilt.
FLAT, FACE_SW, FACE_SE, FLOOR, HIDDEN = range(5)
# Floor tilt light per direction, from OpenGFX's inclined grass: facing NE 78, SE 65, SW 40, NW 38 against flat 53.
FLOOR_SHADE = {"ne": 1.1, "se": 1.0, "sw": 0.74, "nw": 0.72}
FACE_SHADE = {FLAT: 0.92, FACE_SW: 0.64, FACE_SE: 1.0, HIDDEN: 0.5}
FRONT_BIT = 1 << 7

RAY_TOP = 7.0
RAY_BOTTOM = -12.0
RAY_STEP = 0.04

GRASS_SPRITE = 3981
# Flat track and road sprites for the preview, by axis, and each direction's floor slope (Slope bits) for the rails.
TRACK_FLAT = {"x": 1012, "y": 1011}
ROAD_FLAT = {"x": 1314, "y": 1313}
FLOOR_SLOPE = {"ne": 3, "sw": 12, "nw": 6, "se": 9}
TRACK_SLOPED = {3: 1033, 6: 1032, 9: 1034, 12: 1031}
PAVING_SPRITE = 1420
HOUSES = (1422, 1453, 1441, 1457)

ZOOMS = (1, 2, 4)
ZOOM_NAMES = {1: "normal", 2: "zi2", 4: "zi4"}

Floats = np.ndarray
Solid = Callable[[Floats, Floats, Floats, Floats, Floats, Floats], tuple[np.ndarray, np.ndarray]]


@dataclass(frozen=True)
class Look:
	"""One look of the portal: its ground strips, its railing kind, its opening's arch and the guide's colours."""
	name: str
	strip: str  # "paved" or "grass"
	railing: str  # "rail", "fence" or "wall"
	arch: float  # how far the opening's top drops at its sides, in pixels
	colours: dict[int, tuple[int, int, int]]
	slots: dict[int, list[int]]
	material: str  # "concrete" or "stone", the wall texture the guide sketches
	words: str

	@property
	def folder(self) -> Path:
		return ART / self.name


GREYS = list(range(2, 15))
PAVING = [*range(5, 15), 36, 37, 38]
BALLAST_SLOTS = [*range(4, 12), 34, 35, 36, 108, 109, 110]
DARK_SLOTS = [1, 2, 3, 4]
STONE = [*range(8, 14), *range(35, 40), 57, 58, 59, 110, 111, 119, 120, 121]

LOOKS = {look.name: look for look in [
	Look("plain", "paved", "rail", 0.0,
		{STRIP: (172, 168, 160), COPE: (206, 204, 198), WALL: (170, 168, 162), GUTTER: (128, 126, 120), BALLAST: (124, 112, 98),
			HEADWALL: (164, 162, 156), PARAPET: (198, 196, 190), DARK: (22, 22, 26), RAIL: (98, 106, 114), LIP: (168, 164, 156)},
		{STRIP: PAVING, COPE: GREYS, WALL: GREYS, GUTTER: GREYS, BALLAST: BALLAST_SLOTS, HEADWALL: GREYS, PARAPET: GREYS,
			DARK: DARK_SLOTS, RAIL: [*range(3, 11), *range(16, 22)], LIP: PAVING},
		"concrete",
		"Plain grey cast concrete: board-marked concrete retaining walls with faint panel joints, a pale concrete coping on top of each wall, pavements of pale grey concrete slabs on the ground strips, and a simple galvanised steel railing of posts and one top rail along both wall tops. The tunnel mouth is a plain rectangular concrete headwall with a low parapet on top and a dark rectangular opening."),
	Look("stone", "grass", "fence", 1.6,
		{STRIP: (92, 136, 52), COPE: (212, 200, 170), WALL: (178, 152, 114), GUTTER: (122, 118, 110), BALLAST: (118, 106, 92),
			HEADWALL: (178, 152, 114), PARAPET: (210, 198, 166), DARK: (20, 20, 22), RAIL: (44, 46, 50), LIP: (186, 174, 148)},
		{STRIP: list(gemini_cut.GRASS_GREENS), COPE: STONE, WALL: STONE, GUTTER: GREYS, BALLAST: BALLAST_SLOTS, HEADWALL: STONE,
			PARAPET: STONE, DARK: DARK_SLOTS, RAIL: [1, 2, 3, 4, 5, 16, 17], LIP: STONE},
		"stone",
		"Older continental European railway masonry: retaining walls faced with warm sandstone blocks in neat courses, a pale dressed stone coping on top, short grass on the ground strips, and a dark wrought iron fence of thin vertical bars along both wall tops. The tunnel mouth is a sandstone headwall with a gently arched dark opening and a stone parapet on top."),
	Look("modern", "paved", "wall", 0.8,
		{STRIP: (196, 194, 188), COPE: (218, 218, 214), WALL: (190, 190, 186), GUTTER: (140, 140, 136), BALLAST: (120, 116, 110),
			HEADWALL: (186, 186, 182), PARAPET: (216, 216, 212), DARK: (24, 24, 28), RAIL: (206, 206, 202), LIP: (200, 198, 192)},
		{STRIP: PAVING, COPE: GREYS, WALL: GREYS, GUTTER: GREYS, BALLAST: BALLAST_SLOTS, HEADWALL: GREYS, PARAPET: GREYS,
			DARK: DARK_SLOTS, RAIL: GREYS, LIP: PAVING},
		"concrete",
		"A modern light grey fair-faced concrete trough: smooth pale concrete walls with crisp panel joints, a low solid concrete parapet wall along both wall tops instead of a railing, pale concrete paving on the ground strips. The tunnel mouth is a smooth concrete headwall with a slightly arched dark opening and a clean flat parapet."),
]}


def canonical(direction: str, x: Floats, y: Floats) -> tuple[Floats, Floats]:
	"""Tile point to the portal's own axes: a from the mouth edge to the outer edge, c across with the near side at 16."""
	match direction:
		case "ne":
			return x, y
		case "sw":
			return 16 - x, y
		case "nw":
			return y, x
		case _:
			return 16 - y, x


def tile_normal(direction: str, normal: np.ndarray) -> np.ndarray:
	"""The face a canonical entry normal shows in the game's light."""
	plus_a = {"ne": FACE_SW, "sw": HIDDEN, "nw": FACE_SE, "se": HIDDEN}[direction]
	minus_a = {"ne": HIDDEN, "sw": FACE_SW, "nw": HIDDEN, "se": FACE_SE}[direction]
	plus_c = FACE_SE if direction in ("ne", "sw") else FACE_SW
	faces = np.full(normal.shape, HIDDEN, np.int8)
	faces[normal == UP] = FLAT
	faces[normal == PLUS_A] = plus_a
	faces[normal == MINUS_A] = minus_a
	faces[normal == PLUS_C] = plus_c
	return faces


def floor_z(a: Floats) -> Floats:
	return -DEPTH + a * DEPTH / 16


def opening_top(look: Look, c: Floats) -> Floats:
	half = (OPENING[1] - OPENING[0]) / 2
	middle = (OPENING[0] + OPENING[1]) / 2
	return OPENING_TOP - look.arch * ((c - middle) / half) ** 2


def entry_normal(inside: Callable[[Floats, Floats, Floats], np.ndarray], a: Floats, c: Floats, z: Floats, pa: Floats, pc: Floats, pz: Floats) -> np.ndarray:
	"""Which face a ray stepping from the previous point into a solid crossed: the coordinate whose move alone leaves it."""
	normal = np.full(a.shape, UP, np.int8)
	via_z = ~inside(a, c, pz)
	via_a = ~via_z & ~inside(pa, c, z)
	# A ray crossing a rising floor late in a step leaves it by no single move, and counts as entering from above.
	via_c = ~via_z & ~via_a & ~inside(a, pc, z)
	normal[via_a] = np.where(pa > a, PLUS_A, MINUS_A)[via_a]
	normal[via_c] = np.where(pc > c, PLUS_C, MINUS_C)[via_c]
	return normal


def portal_solid(look: Look, direction: str) -> Solid:
	"""The portal's solids, labelled by the surface a ray enters: strips, walls, floor, headwall, opening and railings."""

	def in_tile(a: Floats, c: Floats) -> np.ndarray:
		return (a >= 0) & (a <= 16) & (c >= 0) & (c <= 16)

	def railing(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		band = np.minimum(np.abs(c - RAIL_C[0]), np.abs(c - RAIL_C[1]))
		above = in_tile(a, c) & (z > 0)
		if look.railing == "wall":
			return above & (band < 0.35) & (z <= 2.0) & (a <= 14.0)
		top_rail = (band < 0.2) & (z >= RAIL_TOP - 1) & (z <= RAIL_TOP) & (a <= 12.4)
		if look.railing == "fence":
			bars = (band < 0.15) & (np.mod(a, 0.8) < 0.3) & (z <= RAIL_TOP) & (a <= 12.4)
			return above & (top_rail | bars)
		posts = (band < 0.22) & (np.mod(a, 2.0) < 0.45) & (z <= RAIL_TOP) & (a <= 12.45)
		return above & (top_rail | posts)

	def strip_earth(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		return in_tile(a, c) & ((c < TROUGH[0]) | (c > TROUGH[1])) & (z <= 0)

	def floor(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		return in_tile(a, c) & (c >= TROUGH[0]) & (c <= TROUGH[1]) & (z <= floor_z(a))

	def tube(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		return (a < 0) & (c > OPENING[0]) & (c < OPENING[1]) & (z >= -DEPTH) & (z < opening_top(look, c))

	def headwall(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		block = (a < 0) & (a >= -HEADWALL_DEPTH) & (c >= HEADWALL_SPAN[0]) & (c <= HEADWALL_SPAN[1]) & (z <= PARAPET_TOP)
		return block & ~tube(a, c, z)

	def beyond(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		return (a < 0) & (c >= 0) & (c <= 16) & (z <= 0) & ~headwall(a, c, z) & ~tube(a, c, z)

	def outside(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		return ((a > 16) | (c < 0) | (c > 16)) & (z <= 0)

	def solid(a: Floats, c: Floats, z: Floats, pa: Floats, pc: Floats, pz: Floats) -> tuple[np.ndarray, np.ndarray]:
		label = np.full(a.shape, EMPTY, np.int8)
		normal = np.full(a.shape, UP, np.int8)

		def put(mask: np.ndarray, value: np.ndarray | int, normals: np.ndarray) -> None:
			take = mask & (label == EMPTY)
			label[take] = value[take] if isinstance(value, np.ndarray) else value
			normal[take] = normals[take]

		mask = railing(a, c, z)
		if mask.any():
			put(mask, RAIL, entry_normal(railing, a, c, z, pa, pc, pz))
		mask = strip_earth(a, c, z)
		if mask.any():
			normals = entry_normal(strip_earth, a, c, z, pa, pc, pz)
			coping = (c >= TROUGH[0] - COPING) & (c <= TROUGH[1] + COPING)
			wall = np.where(a < MOUTH_DARK, DARK, WALL)
			put(mask, np.where(normals == UP, np.where(coping, COPE, STRIP), wall).astype(np.int8), normals)
		mask = floor(a, c, z)
		if mask.any():
			normals = entry_normal(floor, a, c, z, pa, pc, pz)
			bed = (c >= BED[0]) & (c <= BED[1])
			top = np.where(a < MOUTH_DARK, DARK, np.where(bed, BALLAST, GUTTER))
			put(mask, np.where(normals == UP, top, DARK).astype(np.int8), normals)
		mask = headwall(a, c, z)
		if mask.any():
			normals = entry_normal(headwall, a, c, z, pa, pc, pz)
			kind = np.select([tube(pa, pc, pz), (normals == UP) | (normals == MINUS_A)], [DARK, PARAPET], HEADWALL)
			put(mask, kind.astype(np.int8), normals)
		mask = beyond(a, c, z)
		if mask.any():
			normals = entry_normal(beyond, a, c, z, pa, pc, pz)
			surface = (normals == UP) & (z > -0.5)
			# Vertical on screen at the far end, as the band under the mouth it covers. The near end runs to the tile side,
			# since a wagon sunk at the mouth projects almost that far.
			lip = surface & (direction in AWAY) & (a >= -LIP_DEPTH) & (c + a >= HEADWALL_SPAN[0])
			put(mask, np.select([tube(pa, pc, pz), lip], [DARK, LIP], NONE).astype(np.int8), normals)
		mask = outside(a, c, z)
		if mask.any():
			put(mask, NONE, normal)
		return label, normal

	return solid


def march(solid: Solid, direction: str, px: Floats, py: Floats) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""Casts a ray into the scene behind each screen point, normal zoom pixels from the tile's north corner at its height.
	The ray steps away from the viewer until it enters a solid.

	Returns:
		The label, entry normal and canonical hit point (a, c, z) of each point, NONE where no solid was met.
	"""
	shape = px.shape
	d = ((px - 1) / 2).ravel()
	k = (py + 0.5).ravel()
	count = d.size
	label = np.full(count, NONE, np.int8)
	normal = np.zeros(count, np.int8)
	hit = np.zeros((count, 3))
	active = np.arange(count)
	s = k + RAY_TOP
	for _ in range(int((RAY_TOP - RAY_BOTTOM) / RAY_STEP)):
		dd, kk = d[active], k[active]
		pa, pc = canonical(direction, (s - dd) / 2, (s + dd) / 2)
		pz = s - kk
		s = s - RAY_STEP
		a, c = canonical(direction, (s - dd) / 2, (s + dd) / 2)
		z = s - kk
		got_label, got_normal = solid(a, c, z, pa, pc, pz)
		got = got_label != EMPTY
		if got.any():
			done = active[got]
			label[done] = got_label[got]
			normal[done] = got_normal[got]
			hit[done] = np.stack([a[got], c[got], z[got]], 1)
			active = active[~got]
			s = s[~got]
		if active.size == 0:
			break
	return label.reshape(shape), normal.reshape(shape), hit.reshape(*shape, 3)


def screen_points(zoom: int) -> tuple[Floats, Floats]:
	"""Each pixel centre of the raster BOX at @p zoom in normal zoom pixels from the north corner."""
	left, top, width, height = BOX
	columns = left + (np.arange(width * zoom) + 0.5) / zoom
	rows = top + (np.arange(height * zoom) + 0.5) / zoom
	return np.meshgrid(columns, rows)


@dataclass
class Raster:
	"""One direction's tile at SCALE: each guide pixel's class code, label, face and canonical hit point."""
	codes: np.ndarray
	labels: np.ndarray
	faces: np.ndarray
	hits: np.ndarray


def raster(look: Look, direction: str) -> Raster:
	px, py = screen_points(SCALE)
	labels, normals, hits = march(portal_solid(look, direction), direction, px, py)
	faces = tile_normal(direction, normals)
	faces[np.isin(labels, [BALLAST, GUTTER])] = FLOOR
	near = hits[..., 1] > 8
	front = (np.isin(labels, [STRIP, COPE, WALL, RAIL]) & near) | (direction in AWAY) & np.isin(labels, [PARAPET, LIP])
	codes = labels.astype(np.int16) | (faces.astype(np.int16) << 4) | np.where(front, FRONT_BIT, 0).astype(np.int16)
	codes[labels == NONE] = 0
	return Raster(codes, labels, faces, hits)


def label_of(codes: np.ndarray) -> np.ndarray:
	return (codes & 0xF).astype(np.int8) * (codes != 0)


def is_front(codes: np.ndarray) -> np.ndarray:
	return (codes & FRONT_BIT) != 0


def palette_array() -> np.ndarray:
	return np.array(palette_rgb(), float)


def hashed(cells_a: np.ndarray, cells_c: np.ndarray) -> np.ndarray:
	"""A fixed value from 0 to 1 per integer cell, for the guide's textures."""
	values = (cells_a.astype(np.int64) * 73856093) ^ (cells_c.astype(np.int64) * 19349663)
	return ((values * 2654435761) % (1 << 32)) / float(1 << 32)


def grass_at(direction: str, hits: np.ndarray) -> np.ndarray:
	"""OpenGFX's flat grass colour under each hit point, so a grass strip matches the tiles beside it."""
	a, c = hits[..., 0], hits[..., 1]
	x, y = {"ne": (a, c), "sw": (16 - a, c), "nw": (c, a), "se": (c, 16 - a)}[direction]
	grass = np.asarray(ogfx_sprites()[GRASS_SPRITE][0])
	column = np.clip(np.floor(2 * (y - x) + 1 + 31), 0, 63).astype(int)
	row = np.clip(np.floor(x + y - 0.5), 0, 30).astype(int)
	indices = grass[row, column]
	return palette_array()[np.where(indices == 0, 89, indices)]


def mouth_shade(grid: Raster) -> np.ndarray:
	"""Each pixel's light: 1 outside the trough, and on its floor and walls falling from 1 at MOUTH_FADE to MOUTH_FLOOR at MOUTH_DARK."""
	a = grid.hits[..., 0]
	fade = np.clip((a - MOUTH_DARK) / (MOUTH_FADE - MOUTH_DARK), 0, 1)
	trough = np.isin(grid.labels, [BALLAST, GUTTER, WALL])
	return np.where(trough, MOUTH_FLOOR + (1 - MOUTH_FLOOR) * fade, 1.0)


def guide_colours(look: Look, direction: str, grid: Raster) -> np.ndarray:
	"""Flat colours with light by face and a sketched texture, for Gemini to redraw: slab joints, wall panels or stone
	courses, ballast speckle."""
	labels, faces, hits = grid.labels, grid.faces, grid.hits
	a, c, z = hits[..., 0], hits[..., 1], hits[..., 2]
	rgb = np.zeros((*labels.shape, 3))
	for label, colour in look.colours.items():
		rgb[labels == label] = colour
	shade = np.ones(labels.shape)
	for face, value in FACE_SHADE.items():
		shade[faces == face] = value
	shade[faces == FLOOR] = FLOOR_SHADE[direction]
	joints = (np.mod(a, 2.0) < 0.14) | (np.mod(c, 2.0) < 0.14)
	paved = np.isin(labels, [STRIP, LIP]) & joints if look.strip == "paved" else (labels == LIP) & joints
	shade[paved] *= 0.86
	upright = np.isin(labels, [WALL, HEADWALL])
	if look.material == "stone":
		course = np.floor((z + 16) / 1.5)
		block = np.floor(a + c + course * 0.75)
		mortar = (np.mod(z + 16, 1.5) < 0.3) | (np.mod(a + c + course * 0.75, 1.5) < 0.18)
		shade[upright] *= np.where(mortar, 0.78, 0.94 + 0.12 * hashed(block, course))[upright]
	else:
		panel = (np.mod(a + c, 4.0) < 0.12) | (np.mod(z + 16, 4.0) < 0.25)
		shade[upright & panel] *= 0.88
	ballast = labels == BALLAST
	shade[ballast] *= (0.85 + 0.3 * hashed(np.floor(a * 3), np.floor(c * 3)))[ballast]
	rgb *= (shade * mouth_shade(grid))[..., None]
	if look.strip == "grass":
		grass = labels == STRIP
		rgb[grass] = grass_at(direction, hits)[grass]
	rgb[labels == NONE] = KEY
	return np.clip(rgb, 0, 255)


def tile_at(direction: str) -> tuple[int, int]:
	"""The guide pixel of a tile's raster box's top left."""
	column, row = GRID[direction]
	width, height = BOX[2] * SCALE, BOX[3] * SCALE
	return MARGIN[0] + column * (width + GAP), MARGIN[1] + row * (height + GAP)


def guide(look: Look) -> Image.Image:
	image = np.zeros((SIZE[1], SIZE[0], 3), np.uint8)
	image[:] = KEY
	for direction in DIRECTIONS:
		colours = guide_colours(look, direction, raster(look, direction))
		left, top = tile_at(direction)
		image[top:top + colours.shape[0], left:left + colours.shape[1]] = colours.astype(np.uint8)
	return Image.fromarray(image)


PROMPT = """Redraw this sketch as clean pixel art for the transport game OpenTTD, in the style of the second picture (the game's OpenGFX graphics), keeping every shape exactly where the sketch puts it and exactly as big.
The sketch shows four isometric game tiles, each the approach to a sunk railway tunnel in a continental European city: an open concrete U-trough cut into flat ground. On each tile the trough floor ramps down from the open end of the tile to a tunnel mouth at the other end, with a retaining wall on each side, a 3 unit ground strip on top of each wall, a railing on the wall tops, and a headwall over the tunnel mouth. On the upper left and lower right tiles the mouth faces the viewer and shows its dark opening; on the upper right and lower left tiles it faces away, so only the back of the parapet and a cover slab beyond it show, with no opening.
The tiles are flat ground with the trough cut into it: draw no side faces, thickness or plinth under any tile's outline, only what the sketch shows.
Look: {words}
The middle of the trough floor is a plain ballast bed for track: draw only grey-brown ballast there, with no rails, no sleepers and no train, since the game draws the rails itself. Keep the tunnel openings very dark.
Keep each tile's outline, the walls, the floor, the opening and every railing exactly where the sketch has them, and keep the light as the sketch has it: faces toward the lower right lit, faces toward the lower left in shade.
Use the game's muted colours with a slight dither and grain, flat pixel shading, crisp pixel edges, no anti-aliasing into the background, no cast shadows, no bright flat areas. Keep the background the same flat magenta (#FF00FF) everywhere outside the four tiles. Draw nothing else, no text."""


def style_picture() -> Image.Image:
	"""OpenGFX's own grass, track, road and a house, scaled up as Gemini's style reference."""
	path = ART / "style.png"
	if path.exists():
		return Image.open(path).convert("RGB")
	sprites = ogfx_sprites()
	palette = palette_array().astype(np.uint8)
	canvas = Image.new("RGB", (300, 170), KEY)

	def paste(number: int, at: tuple[int, int]) -> None:
		image, xoffs, yoffs = sprites[number]
		indices = np.asarray(image)
		rgb = Image.fromarray(palette[indices])
		canvas.paste(rgb, (at[0] + xoffs, at[1] + yoffs), Image.fromarray(((indices != 0) * 255).astype(np.uint8)))

	tiles = [(tx, ty) for tx in range(4) for ty in range(4)]
	for tx, ty in sorted(tiles, key=sum):
		at = (150 + 32 * (ty - tx), 40 + 16 * (tx + ty))
		if ty == 1:
			paste(TRACK_FLAT["x"], at)
		elif tx == 2:
			paste(ROAD_FLAT["y"], at)
		elif (tx, ty) == (3, 3):
			paste(PAVING_SPRITE, at)
			paste(HOUSES[3], at)
		else:
			paste(GRASS_SPRITE, at)
	style = canvas.resize((canvas.width * 4, canvas.height * 4), Image.Resampling.NEAREST)
	ART.mkdir(parents=True, exist_ok=True)
	style.save(path)
	return style


def draw_tries(look: Look, count: int) -> None:
	ledger = Path(os.environ["INDSETS_WORK"]) / "gemini_ledger.jsonl"
	sketch = guide(look)
	sketch.save(look.folder / "guide.png")
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in look.folder.glob("try_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(PROMPT.format(words=look.words), [sketch, style_picture()], look.folder / f"try_{n}.png", ledger, ASPECT)


def opaque(picture: np.ndarray) -> np.ndarray:
	"""Pixels off the magenta key, which Gemini draws a little off."""
	return np.linalg.norm(picture - np.array(KEY, float), axis=-1) > 90


def bbox(mask: np.ndarray) -> tuple[int, int, int, int]:
	rows, columns = np.nonzero(mask)
	return int(columns.min()), int(rows.min()), int(columns.max()) + 1, int(rows.max()) + 1


def warp(picture: np.ndarray, look: Look, direction: str, grid: Raster) -> np.ndarray:
	"""Gemini's drawing of one tile resampled onto the guide raster, matched by the opaque box of each."""
	left, top = tile_at(direction)
	height, width = grid.codes.shape
	guide_box = bbox(grid.codes != 0)
	search = (max(left - GAP // 2, 0), max(top - GAP // 2, 0), left + width + GAP // 2, top + height + GAP // 2)
	region = opaque(picture[search[1]:search[3], search[0]:search[2]])
	if not region.any():
		raise SystemExit(f"{look.name} {direction}: the picture has nothing drawn where the guide put this tile")
	drawn = bbox(region)
	drawn = (drawn[0] + search[0], drawn[1] + search[1], drawn[2] + search[0], drawn[3] + search[1])
	scale_x = (drawn[2] - drawn[0]) / (guide_box[2] - guide_box[0])
	scale_y = (drawn[3] - drawn[1]) / (guide_box[3] - guide_box[1])
	offset_x = drawn[0] - (left + guide_box[0]) * scale_x
	offset_y = drawn[1] - (top + guide_box[1]) * scale_y
	print(f"{look.name} {direction}: scale {scale_x:.3f} {scale_y:.3f}, shift {offset_x + left * (scale_x - 1):.1f} {offset_y + top * (scale_y - 1):.1f}")
	columns = np.clip(np.round(offset_x + (left + np.arange(width) + 0.5) * scale_x - 0.5), 0, picture.shape[1] - 1).astype(int)
	rows = np.clip(np.round(offset_y + (top + np.arange(height) + 0.5) * scale_y - 0.5), 0, picture.shape[0] - 1).astype(int)
	return picture[rows[:, None], columns[None, :]]


def diamond(zoom: int) -> np.ndarray:
	"""OpenGFX's flat tile outline at @p zoom on the raster BOX, as the neighbouring tiles draw it."""
	grass, xoffs, yoffs = ogfx_sprites()[GRASS_SPRITE]
	outline = scaled(np.asarray(grass) != 0, zoom)
	mask = np.zeros((BOX[3] * zoom, BOX[2] * zoom), bool)
	left, top = (xoffs - BOX[0]) * zoom, (yoffs - BOX[1]) * zoom
	mask[top:top + outline.shape[0], left:left + outline.shape[1]] = outline
	return mask


def blocks(values: np.ndarray, size: int) -> np.ndarray:
	"""@p values split into size by size blocks, as rows, columns, then the block's pixels."""
	height, width = values.shape[:2]
	shaped = values.reshape(height // size, size, width // size, size, *values.shape[2:])
	return np.moveaxis(shaped, 2, 1).reshape(height // size, width // size, size * size, *values.shape[2:])


# A railing's share of a pixel's block that draws the pixel as railing. At normal zoom a top rail crosses a block in a
# sliver, and only a low share keeps it an unbroken line.
RAIL_SHARE = {1: 0.08, 2: 0.25}


def choose(codes: np.ndarray, zoom: int) -> np.ndarray:
	"""Each pixel's class at @p zoom from its block of the SCALE raster: a railing that covers RAIL_SHARE of it, else the
	most common class if solids cover half. Flat ground keeps exactly OpenGFX's tile outline."""
	block = blocks(codes, SCALE // zoom)
	kinds = np.unique(codes)
	coverage = np.stack([(block == kind).mean(2) for kind in kinds], -1)
	labels = label_of(kinds)
	solid = kinds != 0
	railing = np.where(labels == RAIL, coverage, 0)
	best_rail = kinds[railing.argmax(-1)]
	shown = np.where(solid, coverage, 0)
	best = kinds[shown.argmax(-1)]
	chosen = np.where(shown.sum(-1) >= 0.5, best, 0)
	chosen = np.where(railing.sum(-1) >= RAIL_SHARE[zoom], best_rail, chosen)
	inside = diamond(zoom)
	flat = np.isin(labels, [STRIP, COPE])
	off_ground = np.where(solid & ~flat, coverage, 0)
	outside_pick = np.where(off_ground.sum(-1) >= 0.5, kinds[off_ground.argmax(-1)], 0)
	chosen = np.where(~inside & np.isin(label_of(chosen), [STRIP, COPE]), outside_pick, chosen)
	under = np.where(solid & (labels != LIP), coverage, 0)
	fill = np.where(under.sum(-1) > 0, kinds[under.argmax(-1)], 0)
	return np.where(inside & (chosen == 0) & (fill != 0), fill, chosen)


def class_colours(codes: np.ndarray, painted: np.ndarray) -> dict[int, np.ndarray]:
	"""Each class's median painted colour over the tile, for pixels whose block holds none of their own class."""
	return {int(code): np.median(painted[codes == code], 0) for code in np.unique(codes) if code != 0}


def paint(look: Look, direction: str, grid: Raster, painted: np.ndarray, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""One direction's tile at @p zoom in palette indices: each pixel the mean of the painted pixels of its own class in
	its block, mapped into that class's slots and grained there, with each pixel's class."""
	codes = choose(grid.codes, zoom)
	match = blocks(grid.codes, SCALE // zoom) == codes[..., None]
	sums = (blocks(painted, SCALE // zoom) * match[..., None]).sum(2)
	counts = match.sum(2)
	colours = sums / np.maximum(counts, 1)[..., None]
	fallback = class_colours(grid.codes, painted)
	for code, colour in fallback.items():
		colours[(codes == code) & (counts == 0)] = colour
	palette = palette_array()
	indices = np.zeros(codes.shape, np.uint8)
	labels = label_of(codes)
	seed = DIRECTIONS.index(direction) * 10 + zoom
	for label, slots in look.slots.items():
		mask = labels == label
		if not mask.any():
			continue
		region = np.zeros(codes.shape, np.uint8)
		region[mask] = gemini_cut.nearest(colours[mask], palette, slots)
		grained = gemini_cut.grain(region, palette, slots, seed=seed)
		indices[mask] = grained[mask]
	return np.where(codes != 0, indices, 0).astype(np.uint8), codes


Placed = tuple[np.ndarray, int, int]


def crop(indices: np.ndarray, mask: np.ndarray, zoom: int) -> Placed:
	"""The masked pixels cut to their box, with offsets from the tile's north corner."""
	left, top, right, bottom = bbox(mask)
	pixels = np.where(mask, indices, 0)[top:bottom, left:right].astype(np.uint8)
	return pixels, BOX[0] * zoom + left, BOX[1] * zoom + top


def cut(look: Look, source: str) -> None:
	"""BACK and FRONT for each direction at every zoom, from the guide itself or from one of Gemini's pictures in the
	look's folder, written as one sheet a zoom and sprites.json."""
	picture = None if source == "guide" else np.asarray(Image.open(look.folder / source).convert("RGB").resize(SIZE, Image.Resampling.LANCZOS), float)
	sprites: dict[str, dict[int, Placed]] = {}
	for direction in DIRECTIONS:
		grid = raster(look, direction)
		painted = guide_colours(look, direction, grid) if picture is None else warp(picture, look, direction, grid) * mouth_shade(grid)[..., None]
		for zoom in (1, 2):
			indices, codes = paint(look, direction, grid, painted, zoom)
			front = is_front(codes) & (codes != 0)
			back = ~is_front(codes) & (codes != 0)
			for layer, mask in (("back", back), ("front", front)):
				placed = crop(indices, mask, zoom)
				sprites.setdefault(f"{direction}_{layer}", {})[zoom] = placed
				if zoom == 2:
					sprites[f"{direction}_{layer}"][4] = (scaled(placed[0], 2), placed[1] * 2, placed[2] * 2)
	save_sheets(look, sprites)
	(look.folder / "source.txt").write_text(f"{source}\n")
	print(f"{look.name}: cut from {source}")


def sheet_path(look: Look, zoom: int) -> Path:
	return look.folder / f"sheet_{zoom}x.png"


def save_sheets(look: Look, sprites: dict[str, dict[int, Placed]]) -> None:
	"""One sheet a zoom with the 8 sprites side by side, and each one's place and offsets in sprites.json."""
	gap = 4
	palette = [value for colour in palette_rgb() for value in colour]
	placements: dict[str, dict[str, list[int]]] = {name: {} for name in sprites}
	for zoom in ZOOMS:
		images = [(name, *zoomed[zoom]) for name, zoomed in sprites.items()]
		width = sum(pixels.shape[1] for _, pixels, _, _ in images) + gap * (len(images) + 1)
		height = max(pixels.shape[0] for _, pixels, _, _ in images) + 2 * gap
		sheet = np.zeros((height, width), np.uint8)
		x = gap
		for name, pixels, xoffs, yoffs in images:
			sheet[gap:gap + pixels.shape[0], x:x + pixels.shape[1]] = pixels
			placements[name][str(zoom)] = [x, gap, pixels.shape[1], pixels.shape[0], xoffs, yoffs]
			x += pixels.shape[1] + gap
		image = Image.fromarray(sheet, "P")
		image.putpalette(palette)
		image.save(sheet_path(look, zoom))
	(look.folder / "sprites.json").write_text(json.dumps(placements, indent=1) + "\n")


def load_cut(look: Look) -> dict[str, dict[int, Placed]]:
	placements = json.loads((look.folder / "sprites.json").read_text())
	sheets = {zoom: np.asarray(Image.open(sheet_path(look, zoom))) for zoom in ZOOMS}
	result: dict[str, dict[int, Placed]] = {}
	for name, zooms in placements.items():
		for zoom_name, (x, y, width, height, xoffs, yoffs) in zooms.items():
			zoom = int(zoom_name)
			result.setdefault(name, {})[zoom] = (sheets[zoom][y:y + height, x:x + width], xoffs, yoffs)
	return result


# Where the tunnel leads from the portal tile, in tile steps, and each direction's track axis.
INTO = {"ne": (-1, 0), "se": (0, 1), "sw": (1, 0), "nw": (0, -1)}
AXIS = {"ne": "x", "sw": "x", "se": "y", "nw": "y"}
TRAIN_COLOURS = {FLAT: (150, 154, 160), FACE_SE: (178, 64, 52), FACE_SW: (122, 42, 36), HIDDEN: (90, 30, 26)}


def train_solid(direction: str) -> Solid:
	"""A plain box wagon on the trough floor for the preview, its front at the mouth as when the engine hides it."""
	start = 0.0

	def inside(a: Floats, c: Floats, z: Floats) -> np.ndarray:
		bottom = floor_z(a) + 1
		return (a >= start) & (a <= start + 13) & (c >= 5) & (c <= 11) & (z >= bottom) & (z <= bottom + 8)

	def solid(a: Floats, c: Floats, z: Floats, pa: Floats, pc: Floats, pz: Floats) -> tuple[np.ndarray, np.ndarray]:
		hit = inside(a, c, z)
		label = np.where(hit, RAIL, EMPTY).astype(np.int8)
		return label, entry_normal(inside, a, c, z, pa, pc, pz)

	return solid


def train_sprite(direction: str, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""The preview wagon at @p zoom as colours and a mask on the raster BOX."""
	px, py = screen_points(zoom)
	labels, normals, _ = march(train_solid(direction), direction, px, py)
	faces = tile_normal(direction, normals)
	rgb = np.zeros((*labels.shape, 3))
	for face, colour in TRAIN_COLOURS.items():
		rgb[faces == face] = colour
	return rgb, labels == RAIL


class Canvas:
	"""An RGB picture that sprites in palette indices are drawn onto at their offsets from a tile's north corner."""

	def __init__(self, width: int, height: int, origin: tuple[int, int], zoom: int) -> None:
		self.rgb = np.zeros((height, width, 3))
		self.rgb[:] = (70, 70, 70)
		self.origin = origin
		self.zoom = zoom
		self.palette = palette_array()

	def corner(self, tile: tuple[int, int], lift: int = 0) -> tuple[int, int]:
		tx, ty = tile
		return self.origin[0] + 32 * (ty - tx) * self.zoom, self.origin[1] + (16 * (tx + ty) + lift) * self.zoom

	def put(self, tile: tuple[int, int], placed: Placed, lift: int = 0, mask: np.ndarray | None = None) -> None:
		pixels, xoffs, yoffs = placed
		visible = (pixels != 0) if mask is None else mask & (pixels != 0)
		self.put_rgb(tile, self.palette[pixels], visible, xoffs, yoffs, lift)

	def put_rgb(self, tile: tuple[int, int], rgb: np.ndarray, visible: np.ndarray, xoffs: int, yoffs: int, lift: int = 0) -> None:
		x, y = self.corner(tile, lift)
		left, top = x + xoffs, y + yoffs
		height, width = visible.shape
		if left < 0 or top < 0 or left + width > self.rgb.shape[1] or top + height > self.rgb.shape[0]:
			raise SystemExit(f"a sprite at {left}, {top} leaves the preview canvas")
		view = self.rgb[top:top + height, left:left + width]
		view[visible] = rgb[visible]

	def ogfx(self, tile: tuple[int, int], number: int, lift: int = 0, mask: np.ndarray | None = None) -> None:
		image, xoffs, yoffs = ogfx_sprites()[number]
		pixels = scaled(np.asarray(image), self.zoom)
		zoomed_mask = None if mask is None else scaled(mask, self.zoom)
		self.put(tile, (pixels, xoffs * self.zoom, yoffs * self.zoom), lift, zoomed_mask)


def rail_overlay(direction: str) -> tuple[int, np.ndarray]:
	"""The sloped track sprite for the trough floor and its pixels that are neither bare sloped grass nor green: the track."""
	slope = FLOOR_SLOPE[direction]
	track = np.asarray(ogfx_sprites()[TRACK_SLOPED[slope]][0])
	grass = np.asarray(ogfx_sprites()[GRASS_SPRITE + slope][0])
	colours = palette_array()[track]
	greenish = (colours[..., 1] > colours[..., 0] + 8) & (colours[..., 1] > colours[..., 2] + 8)
	return TRACK_SLOPED[slope], (track != grass) & ~greenish


def scene(look: Look, direction: str, sprites: dict[str, dict[int, Placed]], zoom: int, train: bool) -> np.ndarray:
	"""The portal among a town's tiles in the game's draw order: ground, our BACK and the floor's rails, then a wagon,
	our FRONT and the houses."""
	step = INTO[direction]
	axis = AXIS[direction]
	far = (0, -1) if axis == "x" else (-1, 0)
	portal = (0, 0)
	outer = (-step[0], -step[1])
	outer_far = (-2 * step[0], -2 * step[1])
	mouth = step
	houses = {(far[0] + along[0], far[1] + along[1]): house for along, house in zip((outer_far, mouth), HOUSES)}
	tiles = sorted({(tx, ty) for tx in range(-2, 3) for ty in range(-2, 3)}, key=lambda tile: (tile[0] + tile[1], tile[0]))
	canvas = Canvas(330 * zoom, 220 * zoom, (165 * zoom, 100 * zoom), zoom)
	track_number, rails = rail_overlay(direction)
	for tile in tiles:
		if tile == portal:
			canvas.put(tile, sprites[f"{direction}_back"][zoom])
			canvas.ogfx(tile, track_number, lift=8, mask=rails)
		elif tile in (outer, outer_far):
			canvas.ogfx(tile, TRACK_FLAT[axis])
		elif tile == mouth or tile == (2 * step[0], 2 * step[1]):
			canvas.ogfx(tile, ROAD_FLAT[axis])
		elif tile in houses:
			canvas.ogfx(tile, PAVING_SPRITE)
		else:
			canvas.ogfx(tile, GRASS_SPRITE)
	for tile in tiles:
		if tile == portal:
			if train:
				rgb, mask = train_sprite(direction, zoom)
				canvas.put_rgb(tile, rgb, mask, BOX[0] * zoom, BOX[1] * zoom)
			canvas.put(tile, sprites[f"{direction}_front"][zoom])
		elif tile in houses:
			canvas.ogfx(tile, houses[tile])
	return canvas.rgb


def preview(look: Look) -> None:
	"""The four portals at normal zoom and at 2x side by side, each in a small town scene."""
	sprites = load_cut(look)
	for zoom in (1, 2):
		scenes = [scene(look, direction, sprites, zoom, train=False) for direction in DIRECTIONS]
		trains = [scene(look, direction, sprites, zoom, train=True) for direction in DIRECTIONS]
		Image.fromarray(np.concatenate(scenes, 1).astype(np.uint8)).save(look.folder / f"preview_{zoom}x.png")
		top, bottom, left, right = (100 - 34) * zoom, (100 + 40) * zoom, (165 - 48) * zoom, (165 + 48) * zoom
		close = np.concatenate([np.concatenate([picture[top:bottom, left:right] for picture in row], 1) for row in (scenes, trains)], 0)
		Image.fromarray(close.astype(np.uint8)).save(look.folder / f"close_{zoom}x.png")
	print(f"{look.name}: {look.folder / 'preview_1x.png'}")


NFO_HEADER = """// Written by tools/tunnel_portals/portal_art.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


GHOST_TINT = np.array([196.0, 212.0, 232.0])
GHOST_STRENGTH = 0.5
# DOS palette indices 217 to 254 cycle (water, lights), so a lightened colour must not fall on them.
ANIMATED_INDICES = range(217, 255)


def ghost_recolour() -> list[int]:
	"""Each palette index mapped to the nearest still colour half way to a pale blue grey, the ghost train's TransparentRemap."""
	palette = palette_array()
	still = np.array([i for i in range(1, 256) if i not in ANIMATED_INDICES])
	lightened = palette + (GHOST_TINT - palette) * GHOST_STRENGTH
	distances = ((lightened[:, None, :] - palette[still][None, :, :]) ** 2).sum(axis=2)
	return [int(still[i]) for i in distances.argmin(axis=1)]


def write_grf(look: Look, checkout: Path) -> None:
	"""The look's cut as <checkout>/media/baseset/tunnel_portals.grf, sprites in order NE, SE, SW, NW with BACK then FRONT
	and the ghost recolour last, its sheets and nfo kept in tunnel_portals/ beside it."""
	order = [f"{direction}_{layer}" for direction in DIRECTIONS for layer in ("back", "front")]
	placements = json.loads((look.folder / "sprites.json").read_text())
	baseset = checkout / "media/baseset"
	source_dir = baseset / "tunnel_portals"
	source_dir.mkdir(parents=True, exist_ok=True)
	sheet_names = {zoom: "tunnel_portals.png" if zoom == 1 else f"tunnel_portals_{zoom}x.png" for zoom in ZOOMS}
	for zoom, name in sheet_names.items():
		shutil.copy(sheet_path(look, zoom), source_dir / name)
	lines = []
	for number, sprite in enumerate(order):
		for zoom in ZOOMS:
			x, y, width, height, xoffs, yoffs = placements[sprite][str(zoom)]
			lead = f"{number:5}" if zoom == 1 else "    |"
			lines.append(f"{lead} sprites/{sheet_names[zoom]} 8bpp {x:4} {y:4} {width:4} {height:4} {xoffs:4} {yoffs:4} {ZOOM_NAMES[zoom]}")
	ghost_bytes = " ".join(f"{index:02X}" for index in ghost_recolour())
	lines.append(f"{len(order):5} * 257 00 {ghost_bytes}")
	(source_dir / "tunnel_portals.nfo").write_text(NFO_HEADER + f"// Look: {look.name}\n" + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "tunnel_portals.grf"], cwd=work, check=True, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
		shutil.copy(work / "tunnel_portals.grf", baseset / "tunnel_portals.grf")
	print(f"{len(order)} sprites of {look.name} and the ghost recolour written to {baseset / 'tunnel_portals.grf'}")


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("command", choices=["guide", "draw", "cut", "preview", "grf"])
	parser.add_argument("look", choices=sorted(LOOKS))
	parser.add_argument("extra", nargs="?", help="draw: how many pictures; cut: the picture in the look's folder, or guide, else the last one cut")
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp-tunnel", help="the jgrpp checkout the grf goes to")
	args = parser.parse_args()
	look = LOOKS[args.look]
	look.folder.mkdir(parents=True, exist_ok=True)
	match args.command:
		case "guide":
			guide(look).save(look.folder / "guide.png")
		case "draw":
			draw_tries(look, int(args.extra or 1))
		case "cut":
			cut(look, args.extra or (look.folder / "source.txt").read_text().strip())
			preview(look)
		case "preview":
			preview(look)
		case "grf":
			write_grf(look, args.jgrpp.resolve())


if __name__ == "__main__":
	main()
