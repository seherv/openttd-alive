# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts the picked bug farm picture (art/bugfarm/gemini_flash_picked.png) into 1x OpenTTD industry tile sprites on a FIRS style sheet.

Run with `INDSETS_WORK=<dir> uv run bugfarm_sprites.py`, the same work dir as page.py. Needs grfcodec and the system OpenGFX for the preview ground.
"""
from pathlib import Path

import numpy as np
from PIL import Image

import page
from gemini_cut import (
	ART_SLOTS, BLUE, GROUND_H, NEUTRAL, WHITE, compose, cut, dehalo, diamond, downsample, drop_isolated, grain, grow, is_background,
	opengfx_tiles, quantise, save, sheet_image, smooth, tight_height,
)

HERE = Path(__file__).parent
ART = HERE.parent.parent / "art" / "bugfarm"
PICTURE = ART / "gemini_flash_picked.png"
FIRS_KEY = "firs_frozen_food_plant"
FIRS_SHED = (220, 60, 284, 111)
FIRS_OFFICE = (10, 60, 74, 130)
FIRS_CRATES = (430, 60, 494, 91)

# Gemini redrew the 144x102 mockup crop as pixel art on a slightly larger grid than 1220/144. Fitted to its block edges.
GRID_X = (3.06, 8.48)
GRID_Y = (2.71, 8.484)
CROP = (102, 144)
# Box top-left of each farm tile in the crop. The mockup drew 32 row diamonds where the game draws 31, so the whole
# picture sits one row low: picture row top + 31 is the row the game draws as the tile's bottom tip.
TILES = {(1, 1): (40, 34), (2, 1): (72, 50), (1, 2): (8, 50), (2, 2): (40, 66)}
SEED = 7


def tile_mask(left: int, top: int) -> np.ndarray:
	"""A tile's ground diamond in picture coordinates, one row low like everything in the picture."""
	mask = np.zeros(CROP, bool)
	mask[top + 1:top + 1 + GROUND_H, left:left + 64] = diamond()
	return mask


def lower_edge(left: int, top: int) -> np.ndarray:
	"""Per picture column, the lowest picture row of the tile's diamond, -1 outside it."""
	tile = tile_mask(left, top)
	rows = np.where(tile.any(0), CROP[0] - 1 - np.argmax(tile[::-1], 0), -1)
	return rows


def firs_mask(sheet: Image.Image, box: tuple[int, int, int, int]) -> np.ndarray:
	cell = np.asarray(sheet.crop(box))
	return (cell != BLUE) & (cell != WHITE)


def segment(scene: np.ndarray, background: np.ndarray, sheet: Image.Image) -> dict[str, np.ndarray]:
	"""Masks in picture coordinates for the shed, the cages, the crates and the visible ground.

	The shed silhouette is the FIRS shed the mockup used, which Gemini traced to within a pixel. The right shed is
	the whole one, the back shed is the same building with the cages and the right shed in front of it. A cage pixel
	that matches the shed or the concrete behind it is a gap in the mesh and stays out of the cage sprite.
	"""
	r, b = scene[..., 0], scene[..., 2]
	warm = r - b
	light = scene.mean(2)
	groundlike = (warm >= 4) & (warm <= 30) & (light >= 88) & (light <= 145)
	brown = warm > 30

	rows = np.arange(CROP[0])[:, None]
	cols = np.arange(CROP[1])[None, :]

	shed_left, shed_top = TILES[(2, 1)]
	shed_firs = firs_mask(sheet, FIRS_SHED)
	shed_core = np.zeros(CROP, bool)
	height = shed_firs.shape[0]
	shed_core[shed_top + 32 - height:shed_top + 32, shed_left:shed_left + 64] = shed_firs
	back_core = np.zeros(CROP, bool)
	back_core[:-16, :-32] = shed_core[16:, 32:]
	core_wide = shed_core | np.roll(shed_core, 1, 1) | np.roll(shed_core, -1, 1)
	base = np.where(core_wide.any(0), CROP[0] - 1 - np.argmax(core_wide[::-1], 0), -1)
	# Gemini's outline strays a pixel past the FIRS silhouette, but not into the back shed or under the base.
	ring = grow(shed_core) & ~shed_core & ~back_core & ~groundlike & (rows <= base[None, :])
	shed = (shed_core | ring) & ~background

	behind = np.zeros_like(scene)
	behind_shed = np.zeros(CROP, bool)
	behind[:-16, :-32] = scene[16:, 32:]
	behind_shed[:-16, :-32] = shed[16:, 32:]
	matches_shed = behind_shed & (np.abs(scene - behind).sum(2) < 45)
	# Door seen through the mesh, half mixed with the wire in front of it.
	door = (b - r) > 25
	gap_to_shed = behind_shed & (matches_shed | door | (light < 70)) & ~brown

	# Hand-measured on the picture: the crates sit in the middle of their tile, the cages stand in its back 49 columns
	# and rise 10 rows above its box.
	crates_left, crates_top = TILES[(2, 2)]
	crate_box = np.zeros(CROP, bool)
	crate_box[crates_top + 4:crates_top + 26, crates_left + 6:crates_left + 42] = True
	crates = drop_isolated(crate_box & ~background & ((warm > 22) | ((light < 90) & (warm > 8))))

	cage_left, cage_top = TILES[(1, 2)]
	edge = lower_edge(cage_left, cage_top)
	cage_hull = (cols >= cage_left + 8) & (cols < cage_left + 57) & (rows <= edge[None, :] - 2) & (rows >= cage_top - 10)
	cages = drop_isolated(cage_hull & ~background & ~crates & ~gap_to_shed & ~(groundlike & ~behind_shed))

	farm = np.zeros(CROP, bool)
	for left, top in TILES.values():
		farm |= tile_mask(left, top)
	ground = farm & ~grow(background) & ~shed & ~cages & ~crates & groundlike
	return {"shed": shed, "cages": cages, "crates": crates, "ground": ground}


def ground_cell(indices: np.ndarray, ground: np.ndarray) -> np.ndarray:
	"""A concrete tile drawn from the picture's concrete: each pixel picks a slot with the frequency the picture uses it."""
	slots, counts = np.unique(indices[ground], return_counts=True)
	rng = np.random.default_rng(SEED)
	cell = rng.choice(slots, size=(GROUND_H, 64), p=counts / counts.sum()).astype(np.uint8)
	cell[~diamond()] = BLUE
	return cell


def main() -> None:
	page.fetch(page.load_urls(), {FIRS_KEY})
	firs = Image.open(page.RAW / f"{FIRS_KEY}.png")
	palette = np.array(firs.getpalette()[:768]).reshape(256, 3)

	scene_raw = downsample(PICTURE, GRID_X, GRID_Y, CROP)
	background = is_background(scene_raw)
	scene = dehalo(scene_raw, background)
	masks = segment(scene, background, firs)

	scene_flat = smooth(scene)
	slots = {name: NEUTRAL if name == "ground" else ART_SLOTS for name in masks}
	indices = {name: grain(quantise(scene_flat, mask, palette, slots[name]), palette, slots[name]) for name, mask in masks.items()}
	shed = cut(indices["shed"], *TILES[(2, 1)], 51)
	cages_full = cut(indices["cages"], *TILES[(1, 2)], 64)
	cages = cages_full[-tight_height(cages_full):]
	crates = cut(indices["crates"], *TILES[(2, 2)], GROUND_H)
	concrete = ground_cell(indices["ground"], masks["ground"])

	sheet = sheet_image([concrete], [shed, cages, crates], palette)
	sheet.save(ART / "bugfarm_sprites.png")

	farm = {(1, 1): shed, (2, 1): shed, (1, 2): cages, (2, 2): crates}
	alone = compose({t: concrete for t in farm}, farm)
	save(alone, palette, ART / "preview_1x.png")
	save(alone, palette, ART / "preview_3x.png", 3)

	base = opengfx_tiles(page.WORK)
	firs_cells = {box: np.asarray(firs.crop(box)) for box in (FIRS_OFFICE, FIRS_SHED, FIRS_CRATES)}
	# Left to right: the farm on its own concrete, the farm on the base set concrete, FIRS frozen food plant pieces.
	grass = {(x, y): base["grass"] for x in range(13) for y in range(4)}
	own_ground = {(x + 1, y): concrete for x, y in farm}
	base_ground = {(x + 5, y): base["concrete"] for x, y in farm} | {(x + 9, y): base["concrete"] for x, y in farm}
	firs_farm = {(10, 1): firs_cells[FIRS_OFFICE], (11, 1): firs_cells[FIRS_SHED], (10, 2): firs_cells[FIRS_SHED], (11, 2): firs_cells[FIRS_CRATES]}
	buildings = {(x + dx, y): cell for (x, y), cell in farm.items() for dx in (1, 5)} | firs_farm
	context = compose(grass | own_ground | base_ground, buildings)
	save(context, palette, ART / "preview_context_2x.png", 2)
	print(f"sheet {sheet.size}, cells shed {shed.shape} cages {cages.shape} crates {crates.shape} ground {concrete.shape}")


if __name__ == "__main__":
	main()
