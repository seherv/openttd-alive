"""The one-way arrows on a straight road, drawn in code in place of OpenGFX's: arrow_shape.py's arrow in each lane, as
on the diagonal pieces and the motorways, level and on the two slopes a straight road climbs.

Each tile's arrows centre so their heads sit in a gap between the stock straight's centre dashes, the gap nearest
OpenGFX's own arrows downstream of the tile's middle, and on their lane's middle, fitted to the pixel grid as the
pieces' arrows, in arrow_shape's plain paint. The 4x sprite is the 2x one doubled. Each sprite's offsets are from the
tile's middle, half way up a slope, where the engine draws it. light_sprites.py ships straight_arrows() in
road_lights.grf as SPR_ROAD_STRAIGHT_ARROWS: level, rising to the north, rising to the south, each along X then Y, each
DRD_SOUTHBOUND's then DRD_NORTHBOUND's. The no-entry sign of a road closed both ways stays OpenGFX's.
"""
import numpy as np
from PIL import Image

from arrow_shape import (ACROSS_REACH, ALONG_REACH, HEAD_FROM, HEAD_WIDTH, LENGTH, MAX_OFF, SUB, best_pair, lane_fits,
	pixels_centre)
from half_piece_sprites import BAND_HALF_WIDTH, Zoomed

# The ground's rise per unit along x and y on each slope kind: level, the north end up (SLOPE_NE for X, SLOPE_NW for Y),
# the south end up (SLOPE_SW, SLOPE_SE). A tile rises 8 units over its 16.
RISES = (0.0, -0.5, 0.5)
# The stock straight's centre dashes' gaps' middles along the road, every DASH_PERIOD from DASH_GAP.
DASH_GAP = 0.5
DASH_PERIOD = 4.0
# How far past the tile's middle OpenGFX's arrows sit the way traffic flows, which picks the dash gap.
DOWNSTREAM = 2.25
LANE_MIDDLE = BAND_HALF_WIDTH / 2
# The pixel window drawn around the tile's middle, in 1x pixels.
REACH = 20


def rises(axis: str, slope: int) -> tuple[float, float]:
	"""The ground's rise per unit along x and along y on a straight along @p axis on slope kind @p slope."""
	rise = RISES[slope]
	return (rise, 0.0) if axis == "x" else (0.0, rise)


def ground_under(columns: np.ndarray, rows: np.ndarray, zoom: int, rise: tuple[float, float]) -> tuple[np.ndarray, np.ndarray]:
	"""The ground offsets from the tile's middle under window points, on a plane rising by @p rise, in piece_arrows'
	frame: a 1x pixel i columns and j rows from the anchor has its centre at 2 (y - x) = i - 0.5 and x + y - z = j + 1.

	Args:
		columns: the points' columns from the window's corner, in pixels at @p zoom.
		rows: their rows.
		zoom: the sprite's zoom.
		rise: the plane's rise per unit along x and y.
	"""
	screen_x = (columns - REACH * zoom) / zoom - 1
	screen_y = (rows - REACH * zoom) / zoom + 0.5
	rise_x, rise_y = rise
	ground_x = (screen_y - (1 - rise_y) * screen_x / 2) / (2 - rise_x - rise_y)
	return ground_x, ground_x + screen_x / 2


def across_scale(axis: str, zoom: int, rise: tuple[float, float]) -> float:
	"""Screen pixels a ground unit across the road spans at right angles to the road on screen."""
	rise_x, rise_y = rise
	along_x, across_x = (-2.0, 1 - rise_x), (2.0, 1 - rise_y)
	along, across = (along_x, across_x) if axis == "x" else (across_x, along_x)
	return abs(along[0] * across[1] - along[1] * across[0]) / float(np.hypot(*along)) * zoom


def arrow_centre(sign: int) -> float:
	"""Where along the road from the tile's middle the arrow flowing @p sign centres: its head in the dash gap nearest
	OpenGFX's arrows."""
	head_middle = (HEAD_FROM + LENGTH) / 2 - LENGTH / 2
	gaps = DASH_GAP - 8 + DASH_PERIOD * np.arange(5)
	centres = gaps - sign * head_middle
	return float(centres[np.abs(centres - sign * DOWNSTREAM).argmin()])


def drawn(axis: str, slope: int, way: int, zoom: int) -> np.ndarray:
	"""A way's two arrows over the window round the tile's middle at @p zoom.

	Args:
		axis: "x" or "y".
		slope: the slope kind, as RISES.
		way: 1 for DRD_SOUTHBOUND, 2 for DRD_NORTHBOUND.
		zoom: 1 or 2.
	"""
	rise = rises(axis, slope)
	side = REACH * 2 * zoom
	centres = np.arange(side) + 0.5
	columns, rows = np.meshgrid(centres, centres)
	centre_x, centre_y = ground_under(columns, rows, zoom, rise)
	along_pixels, across_pixels = (centre_x, centre_y) if axis == "x" else (centre_y, centre_x)
	# OpenGFX's DRD_SOUTHBOUND arrows point south west along X and north west along Y, as motorway_arrows' FLOWS.
	sign = 1 if (way == 1) == (axis == "x") else -1
	centre = arrow_centre(sign)
	scale = across_scale(axis, zoom, rise)
	steps = (np.arange(SUB) + 0.5) / SUB
	name = f"straight {axis} slope {slope} way {way} at {zoom}x"
	lanes = []
	for middle in (-LANE_MIDDLE, LANE_MIDDLE):
		near = (np.abs(along_pixels - centre) < LENGTH / 2 + ALONG_REACH + 1) & (np.abs(across_pixels - middle) < HEAD_WIDTH / 2 + ACROSS_REACH + 1)
		rows, columns = np.nonzero(near)
		window = slice(rows.min(), rows.max() + 1), slice(columns.min(), columns.max() + 1)
		sample_columns = (np.arange(side)[window[1]][:, None] + steps).reshape(1, -1, 1, SUB)
		sample_rows = (np.arange(side)[window[0]][:, None] + steps).reshape(-1, 1, SUB, 1)
		sample_x, sample_y = ground_under(sample_columns, sample_rows, zoom, rise)
		along, across = (sample_x, sample_y) if axis == "x" else (sample_y, sample_x)
		fits = lane_fits(along - centre, across - middle, across_pixels[window], middle, scale, sign, 1.0, name)
		lanes.append((window, middle, fits))
	best = best_pair(lanes[0][2], lanes[1][2])
	out = np.zeros((side, side), np.uint8)
	for window, middle, fits in lanes:
		colours = fits[best][3]
		out[window] = np.maximum(out[window], colours)
		off = (pixels_centre(colours, across_pixels[window]) - middle) * scale
		if not abs(off) <= MAX_OFF:
			raise SystemExit(f"{name}: an arrow sits {off:+.3f} px off its lane's middle")
	return out


def cropped(out: np.ndarray, zoom: int) -> tuple[Image.Image, int, int]:
	ys, xs = np.nonzero(out)
	top, bottom, left, right = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
	return Image.fromarray(out[top:bottom, left:right], "P"), int(left) - REACH * zoom, int(top) - REACH * zoom


def arrow_sprite(axis: str, slope: int, way: int) -> Zoomed:
	"""One sprite at each zoom, the 4x the 2x doubled."""
	plain = {1: drawn(axis, slope, way, 1), 2: drawn(axis, slope, way, 2)}
	plain[4] = np.repeat(np.repeat(plain[2], 2, 0), 2, 1)
	return {zoom: cropped(out, zoom) for zoom, out in plain.items()}


def straight_arrows() -> list[Zoomed]:
	"""SPR_ROAD_STRAIGHT_ARROWS in slot order."""
	return [arrow_sprite(axis, slope, way) for slope in range(3) for axis in ("x", "y") for way in (1, 2)]
