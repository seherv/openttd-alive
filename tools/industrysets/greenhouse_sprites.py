# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts the picked greenhouse picture (art/greenhouse/gemini_picked.png) into 1x OpenTTD industry tile sprites on a FIRS style sheet.

Run with `INDSETS_WORK=<dir> uv run greenhouse_sprites.py`, the same work dir as page.py. Needs grfcodec and the system OpenGFX for the preview ground,
and art/bugfarm/bugfarm_sprites.png for the style comparison preview.
"""
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import page
from gemini_cut import (
	ART_SLOTS, building_cells, compose, cut, dehalo, downsample, grain, is_background, opengfx_tiles, quantise, save, sheet_image, smooth, tight_height,
)

HERE = Path(__file__).parent
ART = HERE.parent.parent / "art" / "greenhouse"
PICTURE = ART / "gemini_picked.png"
BUGFARM_SHEET = HERE.parent.parent / "art" / "bugfarm" / "bugfarm_sprites.png"
FIRS_KEY = "firs_frozen_food_plant"
FIRS_SHED = (220, 60, 284, 111)

# Gemini redrew the 144x104 mockup crop one block per mockup pixel, 8.45 px each. Fitted to its block edges.
GRID_X = (2.97, 8.454)
GRID_Y = (3.58, 8.444)
CROP = (104, 144)
# Box top-left of the front tile in the crop, as in the bug farm picture.
FRONT_TILE = (40, 66)
# The front tunnel, which nothing hides, fitted by eye in mockup world units (16 per tile): x0, x1, y0, y1 and the arc
# height in pixels. It is the mockup's front tunnel on the front tile to within half a unit.
TUNNEL = (33, 46.75, 40.75, 47.1, 9)
# Gemini put the tile's back tunnel 9 units behind the front one, where the mockup had 7.5. Its door is 9 rows up and 18
# columns right. Copying it there keeps the dark gap between the two.
BACK_SHIFT = (-9, 18)


def at(wx: float, wy: float, wz: float) -> tuple[float, float]:
	"""Mockup world units to crop pixels, by the mockup's own projection, which the picture follows to half a pixel."""
	return 72 + 2 * (wx - wy), 2 + wx + wy - wz


def silhouette(x0: float, x1: float, y0: float, y1: float, height: float, segments: int = 16) -> np.ndarray:
	"""A polytunnel's outline in the crop, the half cylinder along x, drawn at 4x and reduced so edge pixels count by area.

	Args:
		x0: Back end of the tunnel.
		x1: Front end, where the doorway is.
		y0: Back side.
		y1: Front side.
		height: Height of the arc's top in pixels.
		segments: Strips the arc is drawn in.

	Returns:
		The crop's pixels the tunnel covers.
	"""
	scale = 4
	mask = Image.new("L", (CROP[1] * scale, CROP[0] * scale))
	draw = ImageDraw.Draw(mask)
	ym, radius = (y0 + y1) / 2, (y1 - y0) / 2
	arc = []
	for i in range(segments + 1):
		angle = math.pi * (1 - i / segments)
		arc.append((ym + radius * math.cos(angle), height * math.sin(angle)))

	def big(x: float, y: float, z: float) -> tuple[float, float]:
		col, row = at(x, y, z)
		return col * scale + scale / 2, row * scale + scale / 2

	for (ya, za), (yb, zb) in zip(arc, arc[1:]):
		draw.polygon([big(x0, ya, za), big(x1, ya, za), big(x1, yb, zb), big(x0, yb, zb)], fill=255)
	draw.polygon([big(x1, y, z) for y, z in arc], fill=255)
	reduced = mask.resize((CROP[1], CROP[0]), Image.BOX)
	return np.asarray(reduced) > 127


def shift(array: np.ndarray, rows: int, cols: int) -> np.ndarray:
	"""Moves an array's content by whole pixels, filling with zeros."""
	out = np.zeros_like(array)
	source = array[max(-rows, 0):array.shape[0] - max(rows, 0), max(-cols, 0):array.shape[1] - max(cols, 0)]
	out[max(rows, 0):max(rows, 0) + source.shape[0], max(cols, 0):max(cols, 0) + source.shape[1]] = source
	return out


def main() -> None:
	page.fetch(page.load_urls(), {FIRS_KEY})
	firs = Image.open(page.RAW / f"{FIRS_KEY}.png")
	palette = np.array(firs.getpalette()[:768]).reshape(256, 3)

	scene_raw = downsample(PICTURE, GRID_X, GRID_Y, CROP)
	background = is_background(scene_raw)
	scene = dehalo(scene_raw, background)
	scene_flat = smooth(scene)
	tunnel_mask = silhouette(*TUNNEL) & ~background
	tunnel = grain(quantise(scene_flat, tunnel_mask, palette), palette, ART_SLOTS)

	# Back tunnel first, then the front one over it, as the game would draw two buildings on one tile.
	pair = shift(tunnel, *BACK_SHIFT)
	pair[tunnel_mask] = tunnel[tunnel_mask]
	tunnels_full = cut(pair, *FRONT_TILE, 64)
	tunnels = tunnels_full[-tight_height(tunnels_full):]
	# Gemini drew the shed's door in the background blue, so the shed is the FIRS one it copied.
	shed = np.asarray(firs.crop(FIRS_SHED))

	sheet = sheet_image([], [tunnels, shed], palette)
	sheet.save(ART / "greenhouse_sprites.png")

	base = opengfx_tiles(page.WORK)
	farm = {(1, 1): shed, (2, 1): tunnels, (1, 2): tunnels, (2, 2): tunnels}
	ground = {(1, 1): base["concrete"]} | {tile: base["bare"] for tile in farm if tile != (1, 1)}
	alone = compose(ground, farm)
	save(alone, palette, ART / "preview_1x.png")
	save(alone, palette, ART / "preview_3x.png", 3)

	bug_shed, bug_cages, bug_crates = building_cells(np.asarray(Image.open(BUGFARM_SHEET)))
	bug_farm = {(9, 1): bug_shed, (10, 1): bug_shed, (9, 2): bug_cages, (10, 2): bug_crates}
	# Left to right: tunnels on bare land, tunnels on concrete, the bug farm for style.
	grass = {(x, y): base["grass"] for x in range(12) for y in range(4)}
	on_bare = {(x + 1, y): cell for (x, y), cell in ground.items()}
	on_concrete = {(x + 5, y): base["concrete"] for x, y in farm}
	bug_ground = {tile: base["concrete"] for tile in bug_farm}
	buildings = {(x + dx, y): cell for (x, y), cell in farm.items() for dx in (1, 5)} | bug_farm
	context = compose(grass | on_bare | on_concrete | bug_ground, buildings)
	save(context, palette, ART / "preview_context_2x.png", 2)
	print(f"sheet {sheet.size}, cells tunnels {tunnels.shape} shed {shed.shape}")


if __name__ == "__main__":
	main()
