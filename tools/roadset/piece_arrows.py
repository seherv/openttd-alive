"""The one-way arrows on a diagonal road run's piece, drawn in code: arrow_shape.py's arrow in each lane on the piece's
half, the centre dashes left clear, as on a one-way straight.

Each arrow lies flat on the ground at the straight's size, the straight's arrow turned onto the piece, so it shows
longer on a piece running across the screen and shorter on one running down it. Each lane's arrow sits near the half's
middle with its head in a gap between the centre dashes, and on its lane's middle as near as its shaft can while
spanning whole pixels, fitted to the pixel grid as the motorway's, in its plain paint. The 4x sprite is the 2x one
doubled. DRD_BOTH's no-entry signs turn OpenGFX's own X one-way sprite on the ground by 45 degrees onto the piece. Each
sprite's offsets are from the middle of the piece's half, where DrawRoadHalfPieceArrow draws it. light_sprites.py ships
piece_arrows() in road_lights.grf as SPR_ROAD_HALF_PIECE_ARROWS: per track from TRACK_UPPER, DRD_SOUTHBOUND's sprite,
DRD_NORTHBOUND's, then DRD_BOTH's, as the base set's one-way sprites count them. motorway_grf.py ships
motorway_piece_arrows() in motorway.grf: the same arrow on a diagonal motorway piece's two lanes.
"""
import functools
import re
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from arrow_shape import (ACROSS_REACH, ALONG_REACH, ARROW_GREY, ARROW_WHITE, HEAD_FROM, HEAD_WIDTH, LENGTH, MAX_OFF,
	SHAFT_WIDTH, SUB as ARROW_SUB, best_pair, lane_fits, pixels_centre)
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, DASH_SCREEN_PERIOD, DASH_SCREEN_PHASE, TRACKS, Zoomed,
	screen_pixels_per_unit, screen_run)
from motorway_section import LANE as MOTORWAY_LANE

OGFX_EXTRA = Path("/usr/share/openttd/baseset/ogfxe_extra.grf")
# OpenGFX's no-entry one-way sprite on a level X straight, DRD_BOTH's.
STOCK_SIGNS_SPRITE = 2006
# Where each piece's arrows point on the ground per way, per track from TRACK_UPPER: DRD_NORTHBOUND leaves trackdirs
# 0 to 5, which run toward higher y on the upper and lower pieces and toward higher x and y on the left and right ones.
SQRT_HALF = np.sqrt(0.5)
NORTHBOUND_FLOWS = ((-SQRT_HALF, SQRT_HALF), (-SQRT_HALF, SQRT_HALF), (SQRT_HALF, SQRT_HALF), (SQRT_HALF, SQRT_HALF))
# road_cmd.cpp HALF_PIECE_MIDDLES: the ground point inside each half the engine draws a piece's arrows from.
HALF_MIDDLES = ((4.0, 4.0), (12.0, 12.0), (12.0, 4.0), (4.0, 12.0))
# Each lane's middle across from the centreline, which a run's piece crosses at the half's middle, half way to the
# asphalt's edge.
LANE_MIDDLE = BAND_HALF_WIDTH / 2
# The pixel window drawn around the half's middle, in 1x pixels.
REACH = 20
# Samples a 1x pixel takes across and down when turning the no-entry sprite. A pixel is white from WHITE_FROM of white
# cover, else grey from GREY_FROM, and takes a sign's colour from SIGN_FROM of its samples on the sign.
SUB = 8
WHITE_FROM = 0.5
GREY_FROM = 0.25
SIGN_FROM = 0.4


@functools.cache
def stock_signs() -> tuple[np.ndarray, int, int]:
	"""OpenGFX's level X no-entry sprite as palette indices with its offsets, from a grfcodec decode."""
	with tempfile.TemporaryDirectory() as work_name:
		work = Path(work_name)
		(work / OGFX_EXTRA.name).write_bytes(OGFX_EXTRA.read_bytes())
		subprocess.run(["grfcodec", "-d", OGFX_EXTRA.name], cwd=work, check=True, capture_output=True, timeout=120)
		nfo = (work / "sprites" / f"{OGFX_EXTRA.stem}.nfo").read_bytes().decode("latin-1")
		line = re.compile(rf"^\s*{STOCK_SIGNS_SPRITE} (\S+\.png) +8bpp +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+)", re.M)
		found = line.search(nfo)
		if found is None:
			raise SystemExit(f"no sprite {STOCK_SIGNS_SPRITE} in {OGFX_EXTRA}")
		sheet_name, *numbers = found.groups()
		x, y, w, h, xoffs, yoffs = (int(n) for n in numbers)
		pixels = np.array(Image.open(work / sheet_name).crop((x, y, x + w, y + h)))
	return pixels, xoffs, yoffs


def signs_sprite_1x(track: int) -> tuple[Image.Image, int, int]:
	"""DRD_BOTH's no-entry signs on piece @p track at 1x, turned from the stock X straight's, cropped, with their offsets
	from the half's middle."""
	pixels, xoffs, yoffs = stock_signs()
	flow = (-NORTHBOUND_FLOWS[track][0], -NORTHBOUND_FLOWS[track][1])
	side = REACH * 2
	at = (np.arange(side * SUB) + 0.5) / SUB - REACH
	columns, rows = np.meshgrid(at, at)
	ground_x, ground_y = (rows - columns / 2) / 2, (rows + columns / 2) / 2
	# Along and across the piece's flow are the stock straight's x and y: a turn, never a mirror.
	stock_x = ground_x * flow[0] + ground_y * flow[1]
	stock_y = -ground_x * flow[1] + ground_y * flow[0]
	stock_column = np.floor(2 * (stock_y - stock_x) - xoffs).astype(int)
	stock_row = np.floor(stock_x + stock_y - yoffs).astype(int)
	inside = (stock_column >= 0) & (stock_column < pixels.shape[1]) & (stock_row >= 0) & (stock_row < pixels.shape[0])
	values = np.where(inside, pixels[np.clip(stock_row, 0, pixels.shape[0] - 1), np.clip(stock_column, 0, pixels.shape[1] - 1)], CLEAR)
	samples = values.reshape(side, SUB, side, SUB).transpose(0, 2, 1, 3).reshape(side, side, SUB * SUB)
	# The bars' white and grey shade by how much white they cover, a grey counting half, so a turned line stays one clean
	# line. The signs' colours go by the colour most of a pixel's samples hit.
	white_share = ((samples == ARROW_WHITE).sum(axis=2) + 0.5 * (samples == ARROW_GREY).sum(axis=2)) / (SUB * SUB)
	out = np.where(white_share >= WHITE_FROM, ARROW_WHITE, np.where(white_share >= GREY_FROM, ARROW_GREY, CLEAR)).astype(np.uint8)
	for row in range(side):
		for column in range(side):
			signs = samples[row, column][(samples[row, column] != CLEAR) & (samples[row, column] != ARROW_WHITE) & (samples[row, column] != ARROW_GREY)]
			if len(signs) < SIGN_FROM * SUB * SUB:
				continue
			colours, counts = np.unique(signs, return_counts=True)
			out[row, column] = colours[counts.argmax()]
	return cropped(out, 1)


def cropped(out: np.ndarray, zoom: int) -> tuple[Image.Image, int, int]:
	"""A sprite drawn over the window round the half's middle at @p zoom, cropped, with its offsets from that middle."""
	ys, xs = np.nonzero(out)
	top, bottom, left, right = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
	return Image.fromarray(out[top:bottom, left:right], "P"), int(left) - REACH * zoom, int(top) - REACH * zoom


def ground_under(columns: np.ndarray, rows: np.ndarray, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""The level ground offsets from the half's middle under window points, in tile_points' frame: a 1x pixel i columns
	and j rows from the anchor has its centre at 2 (y - x) = i - 0.5 and x + y = j + 1.

	Args:
		columns: the points' columns from the window's corner, in pixels at @p zoom.
		rows: their rows.
		zoom: the sprite's zoom.
	"""
	screen_x = (columns - REACH * zoom) / zoom - 1
	screen_y = (rows - REACH * zoom) / zoom + 0.5
	return (screen_y - screen_x / 2) / 2, (screen_y + screen_x / 2) / 2


def along_across(track: int, ground_x: np.ndarray, ground_y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""Ground offsets along DRD_NORTHBOUND's flow on piece @p track and across it, positive to the flow's left."""
	flow_x, flow_y = NORTHBOUND_FLOWS[track]
	return ground_x * flow_x + ground_y * flow_y, -ground_x * flow_y + ground_y * flow_x


def pixel_scale(track: int, zoom: int) -> float:
	"""Screen pixels a ground unit across the road spans at @p zoom: up a column on the upper and lower pieces, which
	run across the screen, along a row on the left and right ones."""
	return (np.sqrt(2) if track < 2 else 2 * np.sqrt(2)) * zoom


def arrow_centre(track: int, sign: int) -> float:
	"""Where along piece @p track from the half's middle, in road units, the arrow flowing @p sign centres, so its head
	sits in the middle of the nearest gap between the centre dashes, which it would merge with beside it."""
	# Along the run in 1x screen pixels, which the dashes are spaced by.
	per_unit = screen_pixels_per_unit(TRACKS[track])
	run = screen_run(TRACKS[track], HALF_MIDDLES[track])
	gap = np.mod(DASH_SCREEN_PHASE + DASH_SCREEN_PERIOD / 2 - run, DASH_SCREEN_PERIOD)
	head_middle = ((HEAD_FROM + LENGTH) / 2 - LENGTH / 2) * per_unit
	choices = gap - sign * head_middle + DASH_SCREEN_PERIOD * np.arange(-2, 3)
	return float(choices[np.abs(choices).argmin()] / per_unit)


def on_grid(track: int, zoom: int, middle: float) -> float:
	"""The place across the road nearest the lane's middle where the arrow's shaft spans whole pixels: on a pixel's
	centre for an odd count, between two for an even one.

	Args:
		track: the piece, from TRACK_UPPER.
		zoom: the sprite's zoom, 1 or 2.
		middle: the lane's middle across the road, in road units.
	"""
	scale = pixel_scale(track, zoom)
	shaft_pixels = round(SHAFT_WIDTH * scale)
	# Across runs up the screen on the upper and lower pieces and to the right on the left and right ones, as screen
	# edges from the half's middle counted in ground_under's frame.
	shift, sign = (-0.5 * zoom, -1) if track < 2 else (float(zoom), 1)
	screen = sign * middle * scale + shift
	snapped = np.floor(screen) + 0.5 if shaft_pixels % 2 else np.round(screen)
	return float(sign * (snapped - shift) / scale)


def arrow_sprite_drawn(track: int, way: int, zoom: int, lane_middle: float, centre: float) -> np.ndarray:
	"""A way's arrows on a piece over the window round the half's middle, one on each lane's middle, moved along
	together.

	Args:
		track: the piece, from TRACK_UPPER.
		way: 1 for DRD_SOUTHBOUND, 2 for DRD_NORTHBOUND.
		zoom: the sprite's zoom, 1 or 2.
		lane_middle: each lane's middle across from the centreline, in road units.
		centre: where along the piece from the half's middle the arrows centre, in road units.

	"""
	side = REACH * 2 * zoom
	centres = np.arange(side) + 0.5
	centre_x, centre_y = ground_under(*np.meshgrid(centres, centres), zoom)
	along_pixels, across_pixels = along_across(track, centre_x, centre_y)
	sign = 1 if way == 2 else -1
	middles = tuple(on_grid(track, zoom, side_sign * lane_middle) for side_sign in (-1, 1))
	steps = (np.arange(ARROW_SUB) + 0.5) / ARROW_SUB
	name = f"{TRACKS[track]} way {way} at {zoom}x"
	lanes = []
	for middle in middles:
		near = (np.abs(along_pixels - centre) < LENGTH / 2 + ALONG_REACH + 1) & (np.abs(across_pixels - middle) < HEAD_WIDTH / 2 + ACROSS_REACH + 1)
		rows, columns = np.nonzero(near)
		window = slice(rows.min(), rows.max() + 1), slice(columns.min(), columns.max() + 1)
		sample_columns = (np.arange(side)[window[1]][:, None] + steps).reshape(1, -1, 1, ARROW_SUB)
		sample_rows = (np.arange(side)[window[0]][:, None] + steps).reshape(-1, 1, ARROW_SUB, 1)
		along, across = along_across(track, *ground_under(sample_columns, sample_rows, zoom))
		fits = lane_fits(along - centre, across - middle, across_pixels[window], middle, pixel_scale(track, zoom), sign, 1.0, name)
		lanes.append((window, fits))
	best = best_pair(lanes[0][1], lanes[1][1])
	out = np.zeros((side, side), np.uint8)
	for (window, fits), middle in zip(lanes, middles):
		colours = fits[best][3]
		out[window] = np.maximum(out[window], colours)
		off = (pixels_centre(colours, across_pixels[window]) - middle) * pixel_scale(track, zoom)
		if not abs(off) <= MAX_OFF:
			raise SystemExit(f"{name}: an arrow sits {off:+.3f} px off its lane's middle")
	return out


def arrow_sprite(track: int, way: int) -> dict[int, tuple[Image.Image, int, int]]:
	"""Way @p way's sprite on piece @p track at each zoom: DRD_BOTH's turned signs doubled as the game doubles
	OpenGFX's, the arrows drawn at 1x and 2x and doubled to 4x."""
	if way == 3:
		normal = signs_sprite_1x(track)
		image, xoffs, yoffs = normal
		return {zoom: (image.resize((image.width * zoom, image.height * zoom), Image.Resampling.NEAREST), xoffs * zoom, yoffs * zoom) for zoom in (1, 2, 4)}
	return drawn_zooms(track, way, LANE_MIDDLE, arrow_centre(track, 1 if way == 2 else -1))


def drawn_zooms(track: int, way: int, lane_middle: float, centre: float) -> dict[int, tuple[Image.Image, int, int]]:
	"""A way's arrows (arrow_sprite_drawn) at each zoom, drawn at 1x and 2x and doubled to 4x, with their offsets from
	the half's middle."""
	plain = {zoom: arrow_sprite_drawn(track, way, zoom, lane_middle, centre) for zoom in (1, 2)}
	plain[4] = np.repeat(np.repeat(plain[2], 2, 0), 2, 1)
	return {zoom: cropped(out, zoom) for zoom, out in plain.items()}


def motorway_piece_arrows() -> list[Zoomed]:
	"""SPR_MOTORWAY_PIECE_ARROWS in slot order: per track from TRACK_UPPER, DRD_SOUTHBOUND's sprite, then
	DRD_NORTHBOUND's. A diagonal motorway piece is one carriageway, so both its lanes' arrows point one way, each on its
	lane's middle beside the half's middle, clear of the lane dashes between them and of the edge lines."""
	return [drawn_zooms(track, way, MOTORWAY_LANE / 2, 0.0) for track in range(4) for way in (1, 2)]


def piece_arrows() -> list[Zoomed]:
	"""SPR_ROAD_HALF_PIECE_ARROWS in slot order."""
	return [arrow_sprite(track, way) for track in range(4) for way in (1, 2, 3)]
