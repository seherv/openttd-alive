# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts a picked Gemini redraw of a mockup_kit mockup into 1x tile sprites: `INDSETS_WORK=<dir> uv run art_sprites.py <name>`.

Reads art/<name>/gemini_picked.png and writes <name>_sprites.png (a FIRS style sheet, one building cell per own
tile in the mockup's order) and previews beside it. The grid comes from the picture's block edges and each pixel goes
to its tile in the mockup Gemini saw, art/<name>/reference_mockup.png, which the first cut writes and later cuts keep.
So a new picture needs no measuring. Needs grfcodec for the preview ground.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import gemini_draw
import page
from gemini_cut import (
	COMPANY, GROUND_H, SLOTS, compose, dehalo, downsample, fit_grid, grain, is_background, opengfx_tiles, owners, quantise, save,
	sheet_image, smooth, tight_height,
)
from mockup_kit import BLUE, CROP, Mockup, corner

ART = Path(__file__).resolve().parent.parent.parent / "art"
# Any sheet in the DOS palette, which the slot ranges below count in. Some FIRS sheets are in the Windows one.
PALETTE_SHEET = ART / "bugfarm" / "bugfarm_sprites.png"


def seen_masks(mockup: Mockup, reference: Path) -> dict[tuple[int, int], np.ndarray]:
	"""Each tile's part of the mockup Gemini saw, as the committed reference scene records it.

	A module changed after the drawing no longer matches the picture. Its layers then only split the reference's pixels
	between the tiles, and a pixel no layer covers goes to the nearest one.
	"""
	layers = {tile: np.asarray(mockup.layer(tile))[..., 3] > 0 for tile in mockup.layers}
	if not reference.exists():
		return layers
	scene = np.asarray(Image.open(reference).convert("RGB")).astype(int)
	step = scene.shape[0] // (CROP[3] - CROP[1])
	drawn = np.abs(scene[::step, ::step] - BLUE).sum(axis=2) > 0
	owner = owners(drawn, layers)
	return {tile: owner == n for n, tile in enumerate(layers)}


def whole_blobs(owner: np.ndarray) -> np.ndarray:
	"""Each 4-connected blob of owned pixels given whole to the tile owning most of it, so a piece drawn bigger than its
	guide keeps the edges that reach over a neighbour's guide."""
	whole = owner.copy()
	seen = owner < 0
	height, width = owner.shape
	for start in zip(*np.nonzero(~seen)):
		if seen[start]:
			continue
		blob, queue = [], [start]
		seen[start] = True
		while queue:
			y, x = queue.pop()
			blob.append((y, x))
			for ny, nx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
				if 0 <= ny < height and 0 <= nx < width and not seen[ny, nx]:
					seen[ny, nx] = True
					queue.append((ny, nx))
		rows, columns = np.array(blob).T
		whole[rows, columns] = np.bincount(owner[rows, columns]).argmax()
	return whole


def main() -> None:
	name = sys.argv[1]
	mockup = gemini_draw.MOCKUPS[name]
	art = ART / name
	picture = art / "gemini_picked.png"
	palette = np.array(Image.open(PALETTE_SHEET).getpalette()[:768]).reshape(256, 3)
	size = (CROP[3] - CROP[1], CROP[2] - CROP[0])

	grid_x, grid_y = fit_grid(picture, size)
	scene_raw = downsample(picture, grid_x, grid_y, size)
	background = is_background(scene_raw)
	scene = smooth(dehalo(scene_raw, background))
	reference = art / "reference_mockup.png"
	tile_masks = seen_masks(mockup, reference)
	owner = owners(~background, tile_masks)
	if mockup.apart:
		owner = whole_blobs(owner)
	for x, y in mockup.filler_pixels:
		owner[y, x] = -1
	tiles = list(tile_masks)

	cells = []
	for tile in mockup.ours:
		mine = owner == tiles.index(tile)
		indices = grain(quantise(scene, mine, palette, SLOTS), palette, SLOTS)
		left, top = corner(*tile)
		left, bottom = left - CROP[0], top + GROUND_H - CROP[1]
		column = indices[:bottom, max(left, 0):left + 64]
		lost = mine.sum() - mine[:bottom, max(left, 0):left + 64].sum()
		cell = np.zeros((bottom, 64), np.uint8)
		cell[:, max(-left, 0):max(-left, 0) + column.shape[1]] = column
		cell = cell[-tight_height(cell):]
		cells.append(cell)
		print(f"tile {tile}: cell 64x{cell.shape[0]} offset (-31, {GROUND_H - cell.shape[0]}), {lost} pixels outside its column")
	print(f"grid x {grid_x[0]:.2f} + {grid_x[1]:.3f} n, y {grid_y[0]:.2f} + {grid_y[1]:.3f} n, company colour pixels "
		f"{sum(int(np.isin(cell, COMPANY).sum()) for cell in cells)}")

	sheet_image([], cells, palette).save(art / f"{name}_sprites.png")
	base = opengfx_tiles(page.WORK)
	buildings = {(tile[0] - 1, tile[1] - 1): cell for tile, cell in zip(mockup.ours, cells)}
	ground = {(x, y): base["grass"] for x in range(-1, 3) for y in range(-1, 3)} | {tile: base["concrete"] for tile in buildings}
	preview = compose(ground, buildings)
	save(preview, palette, art / "preview_1x.png")
	save(preview, palette, art / "preview_3x.png", 3)
	if not reference.exists():
		mockup.scene().save(reference)


if __name__ == "__main__":
	main()
