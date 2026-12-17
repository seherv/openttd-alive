# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""Composites the tidal flats sprites (flats_art.py) onto the smooth shaded water of a game shot, beside the old speckle
stand-in, as look_art.png and look_standin.png in the out dir (docs/sets-water.md).

  uv run flats_preview.py <shot.png> <depth.npy> <heights.png> <centre tile x> <centre tile y> <out dir> [x0,y0,x1,y1]

The shot's centre pixel is the centre of the scrollto tile at height 0. A water pixel (palette 245 to 254) at height h
is drawn 8 h pixels higher, so each one is matched to the first water tile of its own height down its screen column.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

shot_path, depth_path, heights_path = sys.argv[1], sys.argv[2], sys.argv[3]
cx_tile, cy_tile, out = int(sys.argv[4]), int(sys.argv[5]), Path(sys.argv[6])
im = Image.open(shot_path)
idx = np.asarray(im).astype(int)
pal = np.array(im.getpalette()[:768]).reshape(-1, 3)
rgb = pal[idx].astype(float)
H, W = idx.shape
# Picture x is mirrored: tile (tx, ty) sits at picture (ty, SIZE - 1 - tx).
depth_tile = np.load(depth_path)[:, ::-1].T
SIZE = depth_tile.shape[0]
level_pic = np.rint(np.asarray(Image.open(heights_path)).astype(float) / (244 / 21))
level_tile = level_pic[:, ::-1].T
water_tile = depth_tile > 0

water_px = (idx >= 245) & (idx <= 254)
py_grid, px_grid = np.mgrid[0:H, 0:W].astype(float)


def world(shift_x: float, shift_y: float) -> tuple[np.ndarray, np.ndarray]:
	"""World x and y in tile units of every pixel, as if it lay at height 0."""
	dx = px_grid - W / 2 + shift_x
	dy = py_grid - H / 2 + shift_y
	y_minus_x = dx / 2 + (cy_tile - cx_tile) * 16
	y_plus_x = dy + (cy_tile + cx_tile) * 16 + 16
	return (y_plus_x - y_minus_x) / 32, (y_plus_x + y_minus_x) / 32


def tiles_of(wx: np.ndarray, wy: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	return np.clip(np.floor(wx).astype(int), 0, SIZE - 1), np.clip(np.floor(wy).astype(int), 0, SIZE - 1)


SHIFT_X, SHIFT_Y = -2, 6
wx = np.full((H, W), np.nan)
wy = np.full((H, W), np.nan)
hmatch = np.zeros((H, W), int)
for height in range(0, 16):
	cand_x, cand_y = world(SHIFT_X, SHIFT_Y + 8 * height)
	tx_c, ty_c = tiles_of(cand_x, cand_y)
	match = water_px & np.isnan(wx) & water_tile[tx_c, ty_c] & (np.abs(level_tile[tx_c, ty_c] - height) <= 0.5)
	wx[match] = cand_x[match]
	wy[match] = cand_y[match]
	hmatch[match] = height
base_x, base_y = world(SHIFT_X, SHIFT_Y)
unmatched = np.isnan(wx)
print(f"water pixels matched to a water tile of their height: {100 * (1 - np.mean(unmatched[water_px])):.2f}%")
wx[unmatched] = base_x[unmatched]
wy[unmatched] = base_y[unmatched]
tx, ty = tiles_of(wx, wy)
tile_depth = depth_tile[tx, ty]
# Pixels still on a land tile take their nearest water tile's depth.
_, (near_x, near_y) = ndimage.distance_transform_edt(~water_tile, return_indices=True)
depth_filled = depth_tile[near_x, near_y]
tile_depth = depth_filled[tx, ty]

corner_src = np.pad(depth_filled, 1, mode="edge")
corner = (corner_src[:-1, :-1] + corner_src[1:, :-1] + corner_src[:-1, 1:] + corner_src[1:, 1:]) / 4


def bilinear(field: np.ndarray, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	x0 = np.clip(np.floor(x).astype(int), 0, field.shape[0] - 2)
	y0 = np.clip(np.floor(y).astype(int), 0, field.shape[1] - 2)
	fx = x - x0
	fy = y - y0
	return (field[x0, y0] * (1 - fx) * (1 - fy) + field[x0 + 1, y0] * fx * (1 - fy) + field[x0, y0 + 1] * (1 - fx) * fy
		+ field[x0 + 1, y0 + 1] * fx * fy)


def adjust_brightness(colour: np.ndarray, brightness: np.ndarray) -> np.ndarray:
	"""The engine's AdjustBrightness: scale by brightness / 128, spreading half the overflow into the other channels."""
	scaled = colour * (brightness / 128.0)[..., None]
	over = np.clip(scaled - 255, 0, None).sum(axis=-1, keepdims=True) / 2
	spread = np.where(scaled >= 255, 255, np.minimum(scaled + over * (255 - scaled) / 256, 255))
	return np.clip(spread, 0, 255)


def nearest_palette(colour: tuple[int, int, int]) -> np.ndarray:
	return pal[np.argmin(((pal[:200] - np.array(colour)) ** 2).sum(axis=1))].astype(float)


# Sand speckle in stock palette colours, scattered by noise so it reads as grain, not a screen door.
SAND = pal[[29, 36, 30]].astype(float)
rng = np.random.default_rng(7)
grain = ndimage.gaussian_filter(rng.random((H, W)), 0.7)
grain = (grain - grain.mean()) / grain.std()
grain = 0.5 * (1 + np.tanh(grain))
sand_pick = rng.integers(0, 3, (H, W))


def brightness_for(depth: np.ndarray) -> np.ndarray:
	"""Lighter over shallow water, darker over deep, on a log scale from 1.5 m to 22 m."""
	t = np.clip((np.log(np.maximum(depth, 0.5)) - np.log(1.5)) / (np.log(22) - np.log(1.5)), 0, 1)
	return 166 - (166 - 104) * t


def speckle(shaded: np.ndarray, sand_share: np.ndarray) -> np.ndarray:
	sand = grain < sand_share
	shaded[sand] = SAND[sand_pick[sand]]
	return shaded


def tile_look() -> np.ndarray:
	steps = np.array([1.5, 2.5, 4, 6, 9, 13, 20])
	stepped = steps[np.clip(np.searchsorted(steps, tile_depth), 0, len(steps) - 1)]
	shaded = adjust_brightness(rgb, brightness_for(stepped))
	shaded = speckle(shaded, np.where(tile_depth < 3, 0.09, 0.0))
	return np.where(water_px[..., None], shaded, rgb)


def smooth_look() -> np.ndarray:
	smooth_depth = bilinear(corner, wx, wy)
	shaded = adjust_brightness(rgb, brightness_for(smooth_depth))
	shaded = speckle(shaded, np.clip((3.2 - smooth_depth) / 2.5, 0, 0.12))
	return np.where(water_px[..., None], shaded, rgb)


CHART = np.array([(226, 222, 178), (170, 212, 230), (96, 150, 210), (38, 70, 140)], float)
FLATS, SHALLOW, MEDIUM = 3.0, 7.0, 12.0


def chart_look() -> np.ndarray:
	band = np.select([tile_depth < FLATS, tile_depth < SHALLOW, tile_depth < MEDIUM], [0, 1, 2], 3)
	mixed = rgb * 0.35 + CHART[band] * 0.65
	edge = np.zeros_like(water_px)
	edge[:, 1:] |= band[:, 1:] != band[:, :-1]
	edge[1:, :] |= band[1:, :] != band[:-1, :]
	mixed[edge & water_px] = (30, 30, 40)
	return np.where(water_px[..., None], mixed, rgb)


def chart_numbers(picture: np.ndarray, box: tuple[int, int, int, int]) -> np.ndarray:
	"""Depth figures on every fourth water tile, as a chart prints soundings."""
	img = Image.fromarray(picture.astype(np.uint8))
	draw = ImageDraw.Draw(img)
	x0, y0, x1, y1 = box
	seen = set()
	for py in range(y0 + 8, y1 - 8, 2):
		for px in range(x0 + 8, x1 - 16, 2):
			if not water_px[py, px]:
				continue
			t = (int(tx[py, px]), int(ty[py, px]))
			if t in seen or t[0] % 3 or t[1] % 3:
				continue
			if abs(wx[py, px] - t[0] - 0.5) > 0.08 or abs(wy[py, px] - t[1] - 0.5) > 0.08:
				continue
			seen.add(t)
			metres = depth_tile[t]
			if metres <= 0:
				continue
			draw.text((px - 5, py - 6), f"{metres:.0f}", fill=(20, 20, 24) if metres < 7 else (236, 236, 230))
	return np.asarray(img)



sys.path.insert(0, str(Path(__file__).resolve().parent))
import flats_art

def sprite_look() -> np.ndarray:
	smooth_depth = bilinear(corner, wx, wy)
	shaded = adjust_brightness(rgb, brightness_for(smooth_depth))
	flat_corner = corner < flats_art.SAND_DEPTH_M
	sprites = flats_art.flats_sprites()
	palette = flats_art.airport_art.palette().astype(float)
	# Sprite pixel of every water pixel: its tile's north corner on screen.
	sx = 31 + px_grid.astype(int) - (W // 2 - SHIFT_X + 32 * ((ty - tx) - (cy_tile - cx_tile)))
	sy = py_grid.astype(int) - (H // 2 - (SHIFT_Y + 8 * hmatch) + 16 * (tx + ty) - 16 * (cy_tile + cx_tile) - 16)
	inside = water_px & (sx >= 0) & (sx < 64) & (sy >= 0) & (sy < 31) & ~unmatched
	print("sprite coords inside:", inside.sum() / water_px.sum())
	mask = (flat_corner[tx, ty] * 1 + flat_corner[tx, ty + 1] * 2 + flat_corner[tx + 1, ty + 1] * 4 + flat_corner[tx + 1, ty] * 8)
	variant = np.zeros_like(tx)
	for xi in range(4):
		for yi in range(4):
			if (xi - yi) % 2 == 0:
				variant[((tx + ty) % 4 == xi) & ((tx - ty) % 4 == yi)] = flats_art.VARIANTS.index((xi, yi))
	out = shaded.copy()
	for m in range(1, 16):
		for v in range(8):
			cell = sprites[f"flats_{m}_{v}"][0]
			sel = inside & (mask == m) & (variant == v)
			vals = cell[np.clip(sy, 0, 30), np.clip(sx, 0, 63)]
			put = sel & (vals != 0)
			out[put] = palette[vals[put]]
	return np.where(water_px[..., None], out, rgb)

cx, cy = W // 2, H // 2
box = tuple(int(v) for v in sys.argv[7].split(",")) if len(sys.argv) > 7 else (cx - 640, cy - 360, cx + 640, cy + 360)
looks = {"look_standin.png": smooth_look(), "look_art.png": sprite_look()}
for name, picture in looks.items():
	Image.fromarray(picture.astype(np.uint8)).crop(box).save(out / name)
