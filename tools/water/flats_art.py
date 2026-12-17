# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts the tidal flats' sand overlay from a Seedream picture (docs/sets-water.md).

  uv run flats_art.py [picture]

writes art/water/flats/sprites.png, sprites.json and preview_2x.png, and the same three in art/water/flats_specks/ for
the zoomed in sprites: one sprite per mask of which corners of a water tile show sand (15 masks, bit 1 north, 2 east,
4 south, 8 west) and per variant, named `flats_<mask>_<variant>`. Sand pixels are opaque, everything else is index 0 so
the water between them keeps animating. A blue noise threshold mask spreads them evenly, so a tile reads as one texture
whose density fades from its sand corners.

The 8 variants are windows on one 128x64 ground pattern repeating over the screen: a tile at (x, y) shows the window
at (32 (y - x), 16 (x + y)) mod the period, so a tile's sand lines up with each neighbour's for any pair of masks, and the
pattern repeats only every 4 tiles. A tile's variant is `variant_of(x, y)`. The pipeline's grain and tone come from
gemini_cut and airport_art by import.
"""
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
os.environ["AIRPORT_ART"] = str(ROOT / "art" / "water")
sys.path.insert(0, str(HERE.parent / "airport"))
sys.path.insert(0, str(HERE.parent / "industrysets"))

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

import airport_art  # noqa: E402
import gemini_cut  # noqa: E402

ART = ROOT / "art" / "water" / "flats"
PICTURE = ART / "sand.png"
PERIOD_X, PERIOD_Y = 128, 64
# Side of the picture's square crop that becomes one period: fewer pixels, bigger ripples.
CROP = 2048
# The share of sand pixels at a tile whose four corners show sand, low enough that it reads as sandy water.
PEAK = 0.11
# Thins the bilinear fade toward the edges, so sand gathers on the sand corners as the stand-in's depth fade did.
FADE_POWER = 1.4
# A corner shallower than this shows sand, WATER_SAND_DEPTH in jgrpp's water_depth_look.h.
SAND_DEPTH_M = 2.0
# The blue noise's spacing in screen pixels: wider spreads grains further apart before they fill in.
BLUE_SIGMA = 1.5
# Pixels per grain, side by side, since the ground is squashed 2:1 on screen. One pixel grains read as white frost.
GRAIN_WIDTH = 2
# The picture's lightness ranks, darkest first, onto warm slots that meet the stock beach line (118, 119, 167), each
# with its share. The grey-green sand slots 29, 30 and 57 read as frost on the water.
SAND_RAMP = [(35, 0.12), (36, 0.18), (118, 0.35), (119, 0.25), (37, 0.10)]
SAND_SLOTS = [slot for slot, _ in SAND_RAMP]
CORNERS = {1: (0, 0), 2: (0, 1), 4: (1, 1), 8: (1, 0)}


def make_periodic(picture: np.ndarray) -> np.ndarray:
	"""The picture blended with itself shifted half a side, weighted by a window that is 0 on the picture's edges, so it
	wraps with no visible join. The blend halves contrast where it mixes, which the ripples can take."""
	height, width = picture.shape[:2]
	ramp_y = np.sin(np.pi * (np.arange(height) + 0.5) / height) ** 2
	ramp_x = np.sin(np.pi * (np.arange(width) + 0.5) / width) ** 2
	window = (ramp_y[:, None] * ramp_x[None, :])[..., None]
	shifted = np.roll(picture, (height // 2, width // 2), axis=(0, 1))
	return picture * window + shifted * (1 - window)


def ground_colours(picture_path: Path) -> np.ndarray:
	"""The periodic pattern in palette slots: the picture's crop made periodic, squashed 2:1 as the ground
	is on screen, its lightness ranks set to SAND_RAMP's slots, then grained across the wrap."""
	image = Image.open(picture_path).convert("RGB")
	left, top = (image.width - CROP) // 2, (image.height - CROP) // 2
	crop = np.asarray(image.crop((left, top, left + CROP, top + CROP))).astype(float)
	small = Image.fromarray(np.clip(make_periodic(crop), 0, 255).astype(np.uint8)).resize((PERIOD_X, PERIOD_Y), Image.BOX)
	lab = gemini_cut.to_lab(np.asarray(small).astype(float))
	rank = lab[..., 0].argsort(axis=None).argsort().reshape(lab.shape[:2]) / lab[..., 0].size
	bounds = np.cumsum([share for _, share in SAND_RAMP])[:-1]
	indices = np.array(SAND_SLOTS)[np.searchsorted(bounds, rank, side="right")]
	colours = airport_art.palette()
	padded = np.pad(indices, 2, mode="wrap").astype(np.uint8)
	grained = gemini_cut.grain(padded, colours, SAND_SLOTS, share=0.35, seed=5, narrow=True)
	return grained[2:-2, 2:-2]


def blue_noise() -> np.ndarray:
	"""A 0..1 threshold mask on the pattern's torus by void and cluster: every prefix of its ranks is an even spread with
	no clumps and no lattice, so sand at any density reads as one even texture across tile joins."""
	width = PERIOD_X // GRAIN_WIDTH
	rows, columns = np.mgrid[0:PERIOD_Y, 0:width]
	dy = np.minimum(rows, PERIOD_Y - rows)
	# A grain is GRAIN_WIDTH pixels wide, so spacing counts in screen pixels across.
	dx = np.minimum(columns, width - columns) * GRAIN_WIDTH
	kernel = np.exp(-(dx**2 + dy**2) / (2 * BLUE_SIGMA**2))
	size = PERIOD_Y * width

	def splat(energy: np.ndarray, flat: int, sign: float) -> None:
		energy += sign * np.roll(kernel, divmod(flat, width), axis=(0, 1))

	rng = np.random.default_rng(11)
	ones = np.zeros(size, bool)
	ones[rng.choice(size, size // 10, replace=False)] = True
	energy = np.zeros((PERIOD_Y, width))
	for flat in np.flatnonzero(ones):
		splat(energy, flat, 1)
	# Move the tightest cluster's pixel to the largest void until they are the same pixel.
	while True:
		tightest = int(np.where(ones, energy.ravel(), -np.inf).argmax())
		ones[tightest] = False
		splat(energy, tightest, -1)
		void = int(np.where(ones, np.inf, energy.ravel()).argmin())
		ones[void] = True
		splat(energy, void, 1)
		if void == tightest:
			break
	rank = np.zeros(size, int)
	seeds, seed_energy = ones.copy(), energy.copy()
	for index in range(int(ones.sum()) - 1, -1, -1):
		tightest = int(np.where(seeds, seed_energy.ravel(), -np.inf).argmax())
		seeds[tightest] = False
		splat(seed_energy, tightest, -1)
		rank[tightest] = index
	for index in range(int(ones.sum()), size):
		void = int(np.where(ones, np.inf, energy.ravel()).argmin())
		ones[void] = True
		splat(energy, void, 1)
		rank[void] = index
	return np.repeat(rank.reshape(PERIOD_Y, width) / size, GRAIN_WIDTH, axis=1)


def density(mask: int) -> np.ndarray:
	"""The share of sand over a tile's 64x31 sprite: bilinear from its corners (1 on a sand corner, else 0), so it
	thins across the tile and an edge's value depends on the edge's two corners alone, as its neighbour's does."""
	rows, columns = np.mgrid[0:gemini_cut.GROUND_H, 0:64].astype(float)
	dx, dy = columns + 0.5 - 32, rows + 0.5
	u = np.clip((dy - dx / 2) / 32, 0, 1)
	v = np.clip((dy + dx / 2) / 32, 0, 1)
	field = np.zeros_like(u)
	for bit, (cu, cv) in CORNERS.items():
		if mask & bit:
			field += (u if cu else 1 - u) * (v if cv else 1 - v)
	return PEAK * field**FADE_POWER


VARIANTS = [(a, b) for a in range(4) for b in range(4) if (a - b) % 2 == 0]


def variant_of(x: int, y: int) -> int:
	"""The variant (0 to 7) of the tile at (x, y): which of the 8 classes of (x + y) and (x - y) mod 4 it is in."""
	return VARIANTS.index(((x + y) % 4, (x - y) % 4))


def window(pattern: np.ndarray, variant: int) -> np.ndarray:
	"""The sprite-sized window of the repeating pattern a tile of this variant sees."""
	a, b = VARIANTS[variant]
	tall = np.tile(pattern, (3, 3))
	x0, y0 = PERIOD_X + (-32 * b) % PERIOD_X, PERIOD_Y + 16 * a
	return tall[y0:y0 + gemini_cut.GROUND_H, x0:x0 + 64]


def flats_sprites(picture_path: Path = PICTURE) -> tuple[dict[str, airport_art.Sprite], dict[str, airport_art.Sprite]]:
	"""The normal zoom sprites and the specks the zoomed in sprites scale up, each named `flats_<mask>_<variant>`.

	A speck is one normal zoom pixel, so at 2x and 4x in it matches the size of the stock pixels around it. The specks
	of a tile are its grains under `GRAIN_WIDTH` times the share, one pixel each, so every grain keeps a speck in its
	place with its colour and the area of sand stays the same."""
	# Each grain takes its first pixel's colour, so it holds one colour at normal zoom.
	ground = np.repeat(ground_colours(picture_path)[:, ::GRAIN_WIDTH], GRAIN_WIDTH, axis=1)
	noise = blue_noise()
	rows, columns = np.mgrid[0:PERIOD_Y, 0:PERIOD_X]
	# The speck's pixel in its grain shifts by row, so two grains side by side never make touching specks.
	speck_pixel = columns % GRAIN_WIDTH == rows % GRAIN_WIDTH
	diamond = gemini_cut.diamond()
	sprites, specks = {}, {}
	for mask in range(1, 16):
		share = density(mask)
		for variant in range(len(VARIANTS)):
			colours = window(ground, variant)
			sand = (window(noise, variant) < share) & diamond
			speck = (window(noise, variant) < GRAIN_WIDTH * share) & window(speck_pixel, variant) & diamond
			name = f"flats_{mask}_{variant}"
			sprites[name] = (np.where(sand, colours, 0).astype(np.uint8), -31, 0)
			specks[name] = (np.where(speck, colours, 0).astype(np.uint8), -31, 0)
	return sprites, specks


def main() -> None:
	picture = Path(sys.argv[1]) if sys.argv[1:] else PICTURE
	ART.mkdir(parents=True, exist_ok=True)
	(ART.parent / "flats_specks").mkdir(exist_ok=True)
	sprites, specks = flats_sprites(picture)
	for name, (cell, _, _) in sprites.items():
		print(f"{name}: {int((cell != 0).sum())} sand pixels, {int((specks[name][0] != 0).sum())} specks")
	airport_art.ART = ART.parent
	airport_art.write_sheet("flats", sprites, airport_art.palette())
	airport_art.write_sheet("flats_specks", specks, airport_art.palette())


if __name__ == "__main__":
	main()
