"""Prototype of the world generation depth model on a maps.sh map, the reference for water depth step 5a
(docs/design/water-depth.md). Writes depth<seed>.npy in metres (picture coords) and bands<seed>.png, the depth view.

  uv run --with numpy --with pillow --with scipy --with scikit-image python -I tools/worldgen/depth_model.py \\
      <maps.sh shots dir> <seed> <out dir>
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage
from skimage.graph import MCP_Geometric

shots = Path(sys.argv[1])
seed = sys.argv[2]
out = Path(sys.argv[3])

WATER_RGB = (28, 68, 140)
GREY_PER_LEVEL = 244 / 21
FLATS, SHALLOW, MEDIUM, DEEP = 3.0, 7.0, 12.0, 99.0
BANDS = [(0, FLATS, "flats"), (FLATS, SHALLOW, "shallow"), (SHALLOW, MEDIUM, "medium"), (MEDIUM, DEEP, "deep")]

topo_rgb = np.asarray(Image.open(shots / f"t{seed}.png").convert("RGB"))
water = np.all(topo_rgb == WATER_RGB, axis=2)
level = np.rint(np.asarray(Image.open(shots / f"h{seed}.png")).astype(float) / GREY_PER_LEVEL)
h, w = water.shape

# Industries out at sea show as small land specks, so they count as water.
labels, count = ndimage.label(~water)
sizes = ndimage.sum(np.ones((h, w)), labels, range(1, count + 1))
specks = np.isin(labels, np.flatnonzero(sizes <= 12) + 1)
water |= specks
# The map's border tiles are no coast: each takes the tile inside it.
water[:2, :] = water[2:3, :]
water[-2:, :] = water[-3:-2, :]
water[:, :2] = water[:, 2:3]
water[:, -2:] = water[:, -3:-2]
land = ~water


def noise(scale: float, seed_offset: int) -> np.ndarray:
	"""Smooth noise with a spread of about 1, features about @p scale tiles across."""
	field = np.random.default_rng(int(seed) * 7 + seed_offset).standard_normal((h, w))
	smooth = ndimage.gaussian_filter(field, scale)
	return smooth / smooth.std()


def disk(radius: int) -> np.ndarray:
	y, x = np.ogrid[-radius:radius + 1, -radius:radius + 1]
	return (x * x + y * y <= radius * radius).astype(float)


dist, (iy, ix) = ndimage.distance_transform_edt(water, return_indices=True)
# Bays and headlands: the share of water round the nearest coast cell.
kernel = disk(8)
water_share = ndimage.convolve(water.astype(float), kernel / kernel.sum(), mode="nearest")[iy, ix]
hills = ndimage.maximum_filter(np.where(land, level, 0), size=17)[iy, ix]
along = noise(25, 1)[iy, ix]

shelf = 12.0 * 2 ** ((0.5 - water_share) * 4) * 2 ** (-(hills - 2) * 0.35) * 2 ** (1.6 * along)
shelf = np.clip(shelf, 1.5, 40)
shelf_edge = 14.0
depth = np.where(dist < shelf, shelf_edge * (dist / shelf) ** 0.8, shelf_edge + 16 * (1 - np.exp(-(dist - shelf) / 5)))
depth += 1.2 * noise(4, 2) * np.clip(dist / 3, 0, 1)
# The tile off the shore keeps a ferry's depth, except in bays and on wide shelves, where tidal flats run up to the land.
bay = water_share < 0.38
depth = np.where((dist <= 1.5) & ~bay, np.maximum(depth, 3.5), depth)
# Sand banks on wide shelves.
bank_strength = np.clip((noise(4, 3) - 2.0) / 0.5, 0, 1) * ((dist > 4) & (dist < shelf * 0.9) & (shelf > 10))
depth = depth * (1 - 0.8 * bank_strength)

# Rivers and narrow straits: water whose widest point near it is under 4 tiles from land.
channel = water & (ndimage.maximum_filter(np.where(water, dist, 0), size=21) <= 3.5)
open_sea = water & ~channel & (dist >= 6)
near_sea = ndimage.distance_transform_edt(~open_sea) <= 24
river_depth = np.where(near_sea, 8.0, 4.5)
depth = np.where(channel, river_depth, depth)
above_sea = water & (level > 0)
depth = np.where(above_sea, 3.5, depth)

# The lower reach of a river, too close to the sea for the wide test, is still river.
narrow = water & ~above_sea & (ndimage.maximum_filter(np.where(water, dist, 0), size=7) <= 2.5)
depth = np.where(narrow & ~channel, np.maximum(depth, river_depth), depth)
river = (channel | narrow) & ~above_sea
# Each river mouth scours a channel through the flats to water as deep as the river, the shortest way over water.
mouth_cells = river & ndimage.binary_dilation(water & ~river, iterations=2)
mouth_labels, mouth_count = ndimage.label(ndimage.binary_dilation(mouth_cells, iterations=2) & mouth_cells)
water_cost = np.where(water, 1.0, np.inf)
carved = np.zeros_like(water)
for mouth in range(1, mouth_count + 1):
	starts = np.argwhere(mouth_labels == mouth)
	cy0, cx0 = starts.mean(axis=0).astype(int)
	y0, y1, x0, x1 = max(cy0 - 48, 0), min(cy0 + 49, h), max(cx0 - 48, 0), min(cx0 + 49, w)
	mouth_depth = depth[tuple(starts.T)].max()
	target = (depth[y0:y1, x0:x1] >= mouth_depth) & water[y0:y1, x0:x1] & ~river[y0:y1, x0:x1]
	if not target.any():
		continue
	mcp = MCP_Geometric(water_cost[y0:y1, x0:x1])
	costs, _ = mcp.find_costs(starts - (y0, x0))
	end = np.unravel_index(np.argmin(np.where(target, costs, np.inf)), target.shape)
	if not np.isfinite(costs[end]):
		continue
	path = np.zeros_like(target)
	path[tuple(np.array(mcp.traceback(end)).T)] = True
	carved[y0:y1, x0:x1] |= ndimage.binary_dilation(path, iterations=1) & water[y0:y1, x0:x1]
	depth[y0:y1, x0:x1] = np.where(carved[y0:y1, x0:x1], np.maximum(depth[y0:y1, x0:x1], mouth_depth), depth[y0:y1, x0:x1])
print(f"river mouths {mouth_count}, carved channel tiles {np.count_nonzero(carved)}")

depth = np.clip(depth, 0.5, 40)
depth[land] = 0
np.save(out / f"depth{seed}.npy", depth)
np.save(out / f"water{seed}.npy", water)

for lo, hi, name in BANDS:
	share = np.count_nonzero(water & (depth >= lo) & (depth < hi)) / np.count_nonzero(water)
	print(f"{name:8s} {lo:4.0f}-{hi:3.0f} m: {share * 100:5.1f}% of water")
coast_cells = ndimage.binary_dilation(water) & land
for need, name in ((FLATS, "shallow or deeper"), (SHALLOW, "medium or deeper"), (MEDIUM, "deep")):
	reach = ndimage.binary_dilation(water & (depth >= need) & (dist <= 3), iterations=3) & coast_cells
	print(f"coast tiles with {name} water within 3 tiles: {np.count_nonzero(reach) / np.count_nonzero(coast_cells) * 100:.1f}%")

CHART = {"flats": (214, 222, 190), "shallow": (150, 196, 222), "medium": (78, 132, 196), "deep": (30, 62, 128)}
picture = topo_rgb.copy()
for lo, hi, name in BANDS:
	picture[water & (depth >= lo) & (depth < hi)] = CHART[name]
Image.fromarray(picture).save(out / f"bands{seed}.png")
