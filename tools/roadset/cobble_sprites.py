# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Draws the granite fans (Bogenpflaster) of a town's old centre as road ground sprites (DESIGN.md Old centre cobbles).

`guide` lays the fans into OpenGFX's flat paved road sprites at 2x, upscaled into one sheet. `draw <count>` has
Seedream redraw the sheet as pixel art (INDSETS_WORK, OPENROUTER_KEY_FILE), `pick <n>` keeps a pull as picked.png, and
`cut` takes each sprite's carriageway from the pick down to normal zoom. The game doubles them when zoomed in, as it
does OpenGFX's ground. With `--diagonal`, `draw`, `pick` and `cut` work on the diagonal roads' sheet.
`figures` measures the cut against OpenGFX's pavement and asphalt. `preview <shots dir> <out dir>` lays the cut
sprites into the standing save's shots of town 0's centre, and `--source guide` the code-drawn layout, to judge a
layout before paying for a pull. cobble_items gives cobbles.grf's sprites from the cut, which light_sprites.py writes
with the casts' cobbled twins last: the grounds and the border overlays, where asphalt breaks up into the cobbles of an
arm leaving the zone, at normal zoom, flat and sheared up each slope, crosswalks and zebras painted on the cobbles at
every zoom, and the no-trucks signs and post plates truck_sign.py cut. Needs grfcodec and the system OpenGFX.
"""
import argparse
import json
import multiprocessing
import os
import shutil
import sys
import zlib
from collections.abc import Callable
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from functools import cache, partial
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

from junction_sprites import (
	ARMS, CANON, CROSSWALK_DEPTH, CUTS, DIAG_ORDER, JUNCTION_ARMS, PAINT_ZOOM, ROAD_GREYS, ZOOMS, across_crosswalk, apply_paint,
	canonical_tile, ground_grain, in_arm, junction_crosswalks, ogfx_sprites, on_road, palette_rgb, plain_sprites, scaled,
	tile_points, to_lab,
)
from bend_seams import STRAIGHT_AXIS
from diagonal_junctions import CLOSED_CASES, Junction, capped_piece, element_parts, junction_cases, junction_cut
from half_piece_curve import PIECE_EDGES
from half_piece_sprites import (
	BAND_HALF_WIDTH, CLEAR, DASH, END_COMBOS, LABEL_ROAD, LABEL_SPECK, TRACKS, Centreline, half_depth, nearest_indices, piece_line, taper_across,
)
from road_scene import half_piece, paint_road
from piece_crosswalks import bent_straight_crosswalks, piece_crosswalks
from strip_spills import OPEN_FARS, capped_line, open_line
from grf_sheets import LEVEL_PIXELS, SLOPES, ZEBRA_NEAR, Zoomed, cropped, shear_to_slope
from sign_art import load_signs

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api  # noqa: E402
import gemini_cut  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "art/old_centre/cobbles/granite_fans_v2"
PAVED_STRAIGHT_Y = 1313

# The standing save's town 0, Puerto de la Merced: the test's old centre, 9 by 9 from its corner, and the tile the shots
# centre on.
CORNER = (292, 512)
SIDE = 9
CENTRE = (296, 516)

# GetRoadSpriteOffset of the flat paved road sprites, with the arms each reaches. 11 to 14 are slopes.
FLAT_OFFSETS: dict[int, tuple[str, ...]] = {
	0: ("nw", "se"), 1: ("ne", "sw"), **dict(JUNCTION_ARMS),
	7: ("nw", "sw"), 8: ("nw", "ne"), 9: ("se", "ne"), 10: ("sw", "se"),
	15: ("ne",), 16: ("se",), 17: ("sw",), 18: ("nw",),
}

# The carriageway between OpenGFX's kerbs, across the road in tile units.
KERB_LOW, KERB_HIGH = 3.5, 12.5
# The straight row of setts along each kerb.
GUTTER = 1.25
# Fans across the carriageway between the gutter rows, and arc rows a tile along the street. Even, since setts stagger
# every other row, so the period and the stagger both meet at the tile edge.
ARCS = 2
ROWS_PER_TILE = 10
# An arc's radius over its chord: smaller curves more.
RADIUS = 0.55
# A sett's length along its arc, and along a straight row, whose setts must divide the tile.
STONE = 1.1
ROW_STONE = 16 / 10
# The guide draws at the 2x paint zoom, each pixel SHEET_SCALE pixels wide, cells in COLUMNS on Seedream's 16:9 frame.
GUIDE_ZOOM = 2
SHEET_SCALE = 4
# Pick pixels a normal zoom sprite pixel spans each way.
BLOCK = GUIDE_ZOOM * SHEET_SCALE
COLUMNS = 4
SHEET_SIZE = (2560, 1440)
SHEET_GAP = (64, 32)
BACKDROP = (92, 98, 104)


@dataclass(frozen=True)
class Cell:
	"""One sprite on the sheet, by its GetRoadSpriteOffset."""

	offset: int

	@property
	def name(self) -> str:
		return f"{self.offset}"


CELLS = [Cell(offset) for offset in FLAT_OFFSETS]
ARM_AXIS = {"ne": "x", "sw": "x", "nw": "y", "se": "y"}
# The flat straight's GetRoadSpriteOffset on each axis.
STRAIGHT = {"x": 1, "y": 0}
# Along its axis, where each arm meets its tile edge.
ARM_EDGE = {"ne": 0.0, "sw": 16.0, "nw": 0.0, "se": 16.0}


def middle_axis(arms: tuple[str, ...]) -> str:
	"""The axis the fans run along in a tile's middle square: a straight's or end's own, a T's through road, else X."""
	axes = [ARM_AXIS[arm] for arm in arms]
	for axis in ("x", "y"):
		if axes.count(axis) == 2:
			return axis
	return axes[0] if len(axes) == 1 else "x"


def fan_stones(across: np.ndarray, along: np.ndarray) -> np.ndarray:
	"""Each point's sett in the fans, as a number unique within the fans: arcs between the gutter rows, bulging along."""
	low, high = KERB_LOW + GUTTER, KERB_HIGH - GUTTER
	chord = (high - low) / ARCS
	radius = RADIUS * chord
	column = np.clip(np.floor((across - low) / chord), 0, ARCS - 1)
	offset = across - low - (column + 0.5) * chord
	sag = radius - np.sqrt(np.maximum(radius ** 2 - offset ** 2, 0))
	depth = 16 / ROWS_PER_TILE
	row = np.floor((along + sag) / depth)
	arc_length = radius * np.arcsin(np.clip(offset / radius, -1, 1))
	# Odd rows start half a sett over, so the cross joints stagger as laid setts do.
	stone = np.floor(arc_length / STONE + 0.5 * np.mod(row, 2) + 0.5)
	return (column * 1000 + row) * 100 + stone + 50


def row_stones(along: np.ndarray) -> np.ndarray:
	"""Each point's sett in a straight row of setts running along: ROW_STONE long, the joints across."""
	return np.floor(along / ROW_STONE)


# Sett ids of a row across the street that closes the fans at a kerb.
CLOSING_ROW = 25_000_000


def road_reach(x: np.ndarray, y: np.ndarray, arms: tuple[str, ...], low: float, high: float) -> dict[str, np.ndarray]:
	"""The points between @p low and @p high across the road: the middle square under "middle", and each arm out to its
	tile edge."""
	inside_x = (low <= x) & (x < high)
	inside_y = (low <= y) & (y < high)
	reach = {"ne": inside_y & (x < high), "sw": inside_y & (x >= low), "nw": inside_x & (y < high), "se": inside_x & (y >= low)}
	return {"middle": inside_x & inside_y, **{arm: reach[arm] for arm in arms}}


def tile_stones(x: np.ndarray, y: np.ndarray, cell: Cell) -> tuple[np.ndarray, np.ndarray]:
	"""Each point's sett id on a flat road tile, and which points are carriageway.

	The middle square and the arms on its axis take fans with a gutter row along each kerb. An arm on the other axis
	takes its own fans and gutter rows, and ends on the middle's gutter row, which runs on across its mouth. Where the
	middle's axis meets a kerb, a row runs across the street.
	"""
	arms = FLAT_OFFSETS[cell.offset]
	axis = middle_axis(arms)
	reach = road_reach(x, y, arms, KERB_LOW, KERB_HIGH)
	middle = reach["middle"]
	area = np.logical_or.reduce(list(reach.values()))
	none = np.zeros(x.shape, bool)
	stones = np.zeros(x.shape, np.int64)
	for part_axis in ("x", "y"):
		along, across = (x, y) if part_axis == "x" else (y, x)
		if part_axis == axis:
			part = middle | np.logical_or.reduce([reach[arm] for arm in arms if ARM_AXIS[arm] == axis] + [none])
		else:
			part = np.logical_or.reduce([reach[arm] & ~middle for arm in arms if ARM_AXIS[arm] == part_axis] + [none])
		code = 1_000_000 * (1 if part_axis == "x" else 2)
		fans = fan_stones(across, along)
		gutter_low = across < KERB_LOW + GUTTER
		gutter_high = across >= KERB_HIGH - GUTTER
		gutters = np.where(gutter_low, 10_000_000, 20_000_000) + row_stones(along)
		ids = np.where(gutter_low | gutter_high, gutters, fans) + code
		if part_axis == axis:
			for edge, arm in ((KERB_LOW, "ne" if axis == "x" else "nw"), (KERB_HIGH, "sw" if axis == "x" else "se")):
				if arm in arms:
					continue
				band = (np.abs(along - edge) < GUTTER) & (across >= KERB_LOW + GUTTER) & (across < KERB_HIGH - GUTTER)
				cross = CLOSING_ROW + 1000 * int(edge) + row_stones(across)
				ids = np.where(band, cross + code, ids)
		stones = np.where(part, ids, stones)
	return stones.astype(np.int64), area


def joints_of(stones: np.ndarray, area: np.ndarray) -> np.ndarray:
	"""Pixels on a joint, as one pixel lines: a sett pixel whose lower neighbour is another sett, or on a steep joint, whose
	right neighbour is another sett that also lies below that neighbour. A plain right test would thicken shallow joints."""
	down = np.zeros(stones.shape, bool)
	down[:-1] = (stones[:-1] != stones[1:]) & area[1:]
	steep = np.zeros(stones.shape, bool)
	steep[:-1, :-1] = (stones[:-1, :-1] != stones[:-1, 1:]) & (stones[1:, 1:] == stones[:-1, 1:]) & area[:-1, 1:]
	return area & (down | steep)


@cache
def ogfx_ground(offset: int) -> np.ndarray:
	"""OpenGFX's flat paved road ground for road sprite @p offset, as palette indices at 1x."""
	return np.array(ogfx_sprites()[PAVED_STRAIGHT_Y + offset][0])


# OpenGFX's asphalt greys, without the lane dash's white: under a crosswalk the white is a bar, which stays.
ASPHALT_GREYS = list(range(2, 10))
# OpenGFX's asphalt, its lane dashes and the halo round them. Kerb tops and pavement lights are 10 and up.
ASPHALT_INDICES = [*ASPHALT_GREYS, 15]


def carriageway(cell: Cell, zoom: int) -> np.ndarray:
	"""The pixels at @p zoom the cobbles take: OpenGFX's asphalt between the kerbs at 1x, scaled, so kerbs keep their blocks."""
	ground = ogfx_ground(cell.offset)
	_stones, area = tile_stones(*tile_points(1), cell)
	asphalt = area & np.isin(ground, ASPHALT_INDICES)
	# OpenGFX dots its asphalt with odd slots and lights its end sprites' dashes with kerb tops, specks among the setts.
	return scaled(area & ndimage.binary_fill_holes(asphalt), zoom)


# The layout's palette slots: setts mostly mid greys, a few warm, bluish and pinkish, each lit one step along its upper
# edge. Arc and row joints are dark, the joints between setts of one row a step lighter, so the arcs carry the pattern.
SETT_SLOTS = (6, 7, 7, 7, 8, 6, 7, 35, 19, 7, 6, 126, 7, 6, 8, 7, 6, 7, 8, 7)
LIT = {6: 7, 7: 8, 8: 9, 35: 36, 19: 20, 126: 127}
ROW_JOINT_SLOT, SETT_JOINT_SLOT = 3, 5


def hash_of(values: np.ndarray, seed: int) -> np.ndarray:
	"""A well mixed hash of each integer, so neighbouring setts' ids pick unrelated tones."""
	hashed = (values.astype(np.uint64) + np.uint64(seed)) * np.uint64(0x9E3779B97F4A7C15)
	hashed ^= hashed >> np.uint64(29)
	hashed *= np.uint64(0xBF58476D1CE4E5B9)
	hashed ^= hashed >> np.uint64(32)
	return (hashed % np.uint64(1 << 31)).astype(np.int64)


def layout_sprite(cell: Cell, zoom: int, seed: int) -> np.ndarray:
	"""The layout drawn by code into OpenGFX's sprite at @p zoom: what Seedream redraws, and a check of arc size in game."""
	stones, _area = tile_stones(*tile_points(zoom), cell)
	area = carriageway(cell, zoom)
	rows = stones // 100
	row_joint = joints_of(rows, area)
	sett_joint = joints_of(stones, area) & ~row_joint
	slots = np.array(SETT_SLOTS)
	slot = slots[hash_of(stones, seed) % len(slots)]
	lit = np.vectorize(lambda value: LIT.get(int(value), int(value)))(slot)
	above = np.zeros(area.shape, bool)
	above[1:] = row_joint[:-1] | sett_joint[:-1]
	value = np.where(row_joint, ROW_JOINT_SLOT, np.where(sett_joint, SETT_JOINT_SLOT, np.where(above, lit, slot)))
	sprite = scaled(ogfx_ground(cell.offset), zoom).copy()
	sprite[area] = value[area]
	return sprite


def guide_cell(cell: Cell) -> np.ndarray:
	"""One cell of the guide: the layout at GUIDE_ZOOM, RGB on BACKDROP."""
	palette = np.array(palette_rgb())
	sprite = layout_sprite(cell, GUIDE_ZOOM, 0)
	return np.where((sprite == 0)[..., None], np.array(BACKDROP), palette[sprite]).astype(float)


def sheet_boxes(names: list[str]) -> dict[str, tuple[int, int]]:
	"""The top left of each cell @p names on a new guide sheet, in rows of COLUMNS centred on the sheet."""
	width, height = 64 * BLOCK, 31 * BLOCK
	rows = (len(names) + COLUMNS - 1) // COLUMNS
	left0 = (SHEET_SIZE[0] - COLUMNS * width - (COLUMNS - 1) * SHEET_GAP[0]) // 2
	top0 = (SHEET_SIZE[1] - rows * height - (rows - 1) * SHEET_GAP[1]) // 2
	return {
		name: (left0 + (n % COLUMNS) * (width + SHEET_GAP[0]), top0 + (n // COLUMNS) * (height + SHEET_GAP[1]))
		for n, name in enumerate(names)
	}


def guide_boxes() -> dict[str, tuple[int, int]]:
	"""The top left of each cell on the stored guide, from the guide.json written with it. The pick keeps the guide's
	layout, which a later change to CELLS must not move."""
	boxes = json.loads((ART / "guide.json").read_text())
	missing = [cell.name for cell in CELLS if cell.name not in boxes]
	if missing:
		raise SystemExit(f"the guide has no cell {', '.join(missing)}: draw a new guide and pull")
	return {name: (left, top) for name, (left, top) in boxes.items() if not name.startswith(DIAGONAL_GUIDE_PREFIX)}


def command_guide() -> None:
	sheet = np.zeros((SHEET_SIZE[1], SHEET_SIZE[0], 3), np.uint8)
	sheet[:] = BACKDROP
	boxes = sheet_boxes([cell.name for cell in CELLS])
	for cell in CELLS:
		left, top = boxes[cell.name]
		big = scaled(guide_cell(cell), SHEET_SCALE).astype(np.uint8)
		sheet[top:top + big.shape[0], left:left + big.shape[1]] = big
	ART.mkdir(parents=True, exist_ok=True)
	Image.fromarray(sheet).save(ART / "guide.png")
	boxes_all = {**boxes, **diagonal_guide()}
	(ART / "guide.json").write_text(json.dumps(boxes_all, indent=1) + "\n")
	print(ART / "guide.png", ART / "guide_diagonal.png")


PROMPT = (
	"The picture is a sheet of isometric road tiles from the game OpenTTD, at 8 times size: each diamond is one tile "
	"with grey pavements and kerbs along its edges, and between the kerbs a street paved in granite setts laid in "
	"segmental arcs (Bogenpflaster), with a straight row of setts along each kerb. Redraw the whole sheet as crisp "
	"OpenTTD pixel art in the style of OpenGFX: every sett a small rounded block of a few flat tones with a lighter top "
	"edge and a darker lower edge, separated by thin dark joints, with only a light dither. Keep every sett, joint, arc "
	"and row exactly where the guide draws it and the same size, and keep every diamond, kerb, pavement and edge "
	"exactly where it is, unchanged. The setts are calm mid grey granite, a little warm, mostly warm and light grey "
	"with a few pinkish and a few bluish grey stones, low contrast inside each stone. No lane markings, no objects, no "
	"text, no shadows, no perspective change, the same flat grey-blue backdrop."
)


def ledger() -> Path:
	return Path(os.environ["INDSETS_WORK"]) / "gemini_ledger.jsonl"


# The diagonal sheet's streets cross the diamonds at an angle and bend into straights, so its prompt says so.
PROMPT_DIAGONAL = PROMPT.replace(
	"between the kerbs a street paved",
	"between the kerbs a street, running across the diamond at an angle or bending into a straight, paved",
)


def sheet_names(diagonal: bool) -> tuple[str, str, str]:
	"""The guide, a pull's stem and the pick of the straights' sheet or, if @p diagonal, the diagonal one."""
	if diagonal:
		return "guide_diagonal.png", "pull_diagonal", "picked_diagonal.png"
	return "guide.png", "pull", "picked.png"


def command_draw(count: int, diagonal: bool) -> None:
	guide_name, stem, _picked = sheet_names(diagonal)
	guide = Image.open(ART / guide_name).convert("RGB")
	prompt = PROMPT_DIAGONAL if diagonal else PROMPT
	n = 0
	for _ in range(count):
		while (ART / f"{stem}_{n}.png").exists():
			n += 1
		gemini_api.redraw(prompt, [guide], ART / f"{stem}_{n}.png", ledger(), "16:9", model=gemini_api.SEEDREAM)


def command_pick(number: int, diagonal: bool) -> None:
	_guide, stem, picked = sheet_names(diagonal)
	shutil.copyfile(ART / f"{stem}_{number}.png", ART / picked)


# How strongly the cut draws the fans, so the arcs read at 2x and 4x: how far an arc line darkens in L*, how far a
# block's dark share pulls each pixel toward its joint, the contrast of the pick's stones around the street's lightness,
# and the share of flat pixels grain moves a shade.
ARC_DROP = 8.0
SETT_JOINT = 0.4
CONTRAST = 0.24
GRAIN = 0.04
# Arc lines at normal zoom follow every ARC_EVERY-th row joint of the layout, since a line at each one stripes the street.
ARC_EVERY = 2
# The pick's stones centre on this L*, between palette greys 5 and 6. With its arcs and joints the street averages 37,
# over the asphalt's 34 and under the pavement's 46. Its rust brown setts set it apart from both.
TARGET_LIGHTNESS = 39.0
# The quantiser's lightness noise in L*, which dithers flat areas as OpenGFX does.
DITHER = 0.5
# Setts are greys, and some whole stones rust brown or bluish.
GREY_SLOTS = (2, 3, 4, 5, 6, 7, 8, 9)
# Warm setts take rust brown, since the house bricks' own ramp (124 to 127) read as loose bricks.
TINTS = {"warm": (114, 115, 116, 117), "blue": (16, 17, 18, 19, 20, 21)}
# A pick sett is tinted when its stone pixels' mean lies this far toward red or blue in Lab.
PINK_A, BLUE_B = 6.0, -6.0
# The share of the pick's grey setts the cut turns rust brown, picked by sett id, so the street reads warm against the
# grey asphalt as a porphyry mix does.
WARM_SHARE = 0.3
WARM_SEED = 77
# A tinted sett keeps its tint at normal zoom only on pixels it covers this much of, and only with this many of them.
TINT_COVER = 0.6
TINT_PIXELS = 3
# A pick pixel is joint when this much darker than its block's median in L*.
JOINT_DROP = 9.0


# A good pull matches its guide about 0.93, one drawn from a guide with other rows about 0.5: below this it is refused.
MIN_MATCH = 0.75
# The most a stored guide cell may differ from the same cell drawn again, in mean RGB per channel. A right box differs
# by about 1, one a cell off by over 10.
GUIDE_DRIFT = 4.0


def register_cell(picture: np.ndarray, guide: np.ndarray, setts: np.ndarray, box: tuple[int, int]) -> tuple[int, int, float]:
	"""Where a cell drawn at @p box on the guide sits in the pull: the shift whose lightness on the cell's carriageway
	@p setts, at sheet scale, correlates best with the guide's, and that correlation. It leaves out kerbs and pavements,
	which match even when the setts do not."""
	left, top = box
	width, height = 64 * BLOCK, 31 * BLOCK
	target = guide[top:top + height, left:left + width].mean(-1)[setts]
	target = (target - target.mean()) / target.std()
	lightness = picture.mean(-1)

	def scored(shift: tuple[int, int]) -> float:
		dx, dy = shift
		if top + dy < 0 or left + dx < 0:
			return -np.inf
		window = lightness[top + dy:top + dy + height, left + dx:left + dx + width]
		if window.shape != setts.shape:
			return -np.inf
		window = window[setts]
		return float(((window - window.mean()) * target).mean() / max(window.std(), 1e-6))

	reach = 24
	coarse = [(dx, dy) for dy in range(-reach, reach + 1, 2) for dx in range(-reach, reach + 1, 2)]
	best = max(coarse, key=scored)
	fine = [(best[0] + dx, best[1] + dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1)]
	best = max(fine, key=scored)
	return best[0], best[1], scored(best)


def blocks(values: np.ndarray) -> np.ndarray:
	"""A pick-scale array cut into one BLOCK by BLOCK block a normal zoom pixel, the block's values on the last axis."""
	height, width = values.shape[0] // BLOCK, values.shape[1] // BLOCK
	shaped = values.reshape(height, BLOCK, width, BLOCK, *values.shape[2:])
	return np.moveaxis(shaped, 2, 1).reshape(height, width, BLOCK * BLOCK, *values.shape[2:])


@dataclass
class CellCut:
	"""What one cell's cut takes from the pick at normal zoom, before its lightness is set: each pixel's stone and
	joint lightness and its share of joint, the layout's arc lines at normal zoom, and the tint each pixel keeps."""

	cell: Cell
	stone: np.ndarray
	joint: np.ndarray
	share: np.ndarray
	arc_line: np.ndarray
	tint: np.ndarray


def cell_cut(crop_lab: np.ndarray, cell: Cell) -> CellCut:
	"""The pick's cell at normal zoom: each block's stone pixels and joint pixels averaged apart, the layout's arc lines
	at normal zoom, and the tinted setts: those the pick tints, judged on the layout at pick scale, and WARM_SHARE of the
	rest rust brown."""
	stone, joint, share = pick_blocks(crop_lab)
	x_fine, y_fine = tile_points(BLOCK)
	stones_fine, area_fine = tile_stones(x_fine, y_fine, cell)
	# An arm's reach runs on past the tile's edge into the sprite's corners, where the pick shows its backdrop.
	area_fine &= (x_fine >= 0) & (x_fine < 16) & (y_fine >= 0) & (y_fine < 16)
	arc_fine = joints_of(stones_fine // 100, area_fine)
	sett_fine = joints_of(stones_fine, area_fine) & ~arc_fine
	x_sprite, y_sprite = tile_points(1)
	stones_sprite, area_sprite = tile_stones(x_sprite, y_sprite, cell)
	area_sprite &= (x_sprite >= 0) & (x_sprite < 16) & (y_sprite >= 0) & (y_sprite < 16)
	arc_line = joints_of(stones_sprite // (100 * ARC_EVERY), area_sprite)
	tinted = tinted_setts(crop_lab, stones_fine, area_fine & ~arc_fine & ~sett_fine, area_fine, carriageway(cell, 1))
	return CellCut(cell, stone, joint, share, arc_line, tints_of(tinted, WARM_SHARE, share.shape))


def pick_blocks(crop_lab: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""Splits each normal zoom pixel's BLOCK of a pick cell into stone and joint. A joint pixel is darker than the block
	median by JOINT_DROP. Returns the stone's and the joint's mean lightness and the joint's share."""
	lightness = blocks(crop_lab[..., 0])
	median = np.median(lightness, -1, keepdims=True)
	dark = lightness < median - JOINT_DROP
	share = dark.mean(-1)
	stone = (lightness * ~dark).sum(-1) / np.maximum((~dark).sum(-1), 1)
	joint = np.where(share > 0, (lightness * dark).sum(-1) / np.maximum(dark.sum(-1), 1), stone)
	return stone, joint, share


@dataclass
class TintedSett:
	"""A sett big enough at normal zoom to show a tint: its id, the tint its pick pixels lean to, 0 for none, the
	normal zoom pixels at least TINT_COVER of whose block it fills, and the summed a and b of its pick pixels and their
	count."""

	sett: int
	kind: int
	kept: np.ndarray
	chroma: np.ndarray
	inside: int


def tint_kind(chroma: np.ndarray, inside: int) -> int:
	"""The tint a sett's pick pixels lean to from their summed a and b: 1 pink, 2 blue, 0 none."""
	if inside == 0:
		return 0
	mean_a, mean_b = chroma / inside
	return 1 if mean_a > PINK_A else 2 if mean_b < BLUE_B else 0


def tinted_setts(crop_lab: np.ndarray, stones_fine: np.ndarray, inside_fine: np.ndarray, area_fine: np.ndarray,
		shown: np.ndarray, min_pixels: int = TINT_PIXELS) -> list[TintedSett]:
	"""The setts of a pick cell that fill at least TINT_COVER of the block of @p min_pixels or more pixels of @p shown,
	each with the tint its pick pixels @p inside_fine lean to, pink, blue or none.

	Args:
		crop_lab: The pick cell in Lab at pick scale.
		stones_fine: Sett ids at pick scale.
		inside_fine: The pick pixels inside a sett, off its joints.
		area_fine: The carriageway at pick scale.
		shown: The carriageway at normal zoom.
		min_pixels: The fewest pixels of @p shown a sett must fill to be kept.
	"""
	ids = blocks(stones_fine)
	chroma = crop_lab[..., 1:]
	found = []
	for sett in np.unique(stones_fine[area_fine]):
		inside = (stones_fine == sett) & inside_fine
		chroma_sum = chroma[inside].sum(0)
		kept = ((ids == sett).mean(-1) >= TINT_COVER) & shown
		if kept.sum() >= min_pixels:
			found.append(TintedSett(int(sett), tint_kind(chroma_sum, int(inside.sum())), kept, chroma_sum, int(inside.sum())))
	return found


def tints_of(setts: list[TintedSett], warm_share: float, shape: tuple[int, ...]) -> np.ndarray:
	"""Each normal zoom pixel's tint, 1 rust brown or 2 bluish: the setts the pick tints, and @p warm_share of the rest
	rust brown by sett id."""
	tint = np.zeros(shape, np.int8)
	for tinted in setts:
		kind = tinted.kind
		if kind == 0 and hash_of(np.array([tinted.sett]), WARM_SEED)[0] % 1000 < warm_share * 1000:
			kind = 1
		if kind:
			tint[tinted.kept] = kind
	return tint


def quantise(lightness: np.ndarray, slots: tuple[int, ...], palette_lightness: np.ndarray, rng: np.random.Generator) -> np.ndarray:
	"""The slot of nearest lightness to each pixel, with slight lightness noise so flat areas dither like OpenGFX."""
	noisy = lightness + rng.normal(0, DITHER, lightness.shape)
	choices = palette_lightness[list(slots)]
	return np.array(slots)[np.abs(noisy[..., None] - choices).argmin(-1)]


def stone_lightness(stone: np.ndarray, joint: np.ndarray, share: np.ndarray) -> np.ndarray:
	"""Each pixel's stone lightness pulled toward its joint by its dark share times SETT_JOINT."""
	return stone + SETT_JOINT * share * (joint - stone)


def cut_indices(lightness: np.ndarray, tint: np.ndarray, seed: int) -> np.ndarray:
	"""Palette slots for the cut's @p lightness in L*: greys with OpenGFX grain, the @p tint pixels on their ramps."""
	palette = np.array(palette_rgb())
	palette_lightness = to_lab(palette.astype(float))[..., 0]
	rng = np.random.default_rng(seed)
	indices = quantise(lightness, GREY_SLOTS, palette_lightness, rng)
	indices = gemini_cut.grain(indices.astype(np.uint8), palette, list(GREY_SLOTS), share=GRAIN, seed=seed)
	for kind, slots in enumerate(TINTS.values(), 1):
		tinted = tint == kind
		indices[tinted] = quantise(lightness[tinted], slots, palette_lightness, rng)
	return indices


def sett_sprite(cut: CellCut, mean_stone: float, seed: int) -> np.ndarray:
	"""One cell's palette sprite at normal zoom: OpenGFX's ground with the pick's setts on its carriageway."""
	lightness = TARGET_LIGHTNESS + CONTRAST * (stone_lightness(cut.stone, cut.joint, cut.share) - mean_stone) - ARC_DROP * cut.arc_line
	indices = cut_indices(lightness, cut.tint, seed)
	area = carriageway(cut.cell, 1)
	sprite = ogfx_ground(cut.cell.offset).copy()
	sprite[area] = indices[area]
	return sprite


def cell_cuts(picture: np.ndarray, guide: np.ndarray) -> list[CellCut]:
	"""Each cell of the pick registered on the guide and taken down to normal zoom."""
	width, height = 64 * BLOCK, 31 * BLOCK
	boxes = guide_boxes()
	cuts = []
	for cell in CELLS:
		left, top = boxes[cell.name]
		# Registration compares pick and guide at the same box, so a wrong box still matches. The guide's own cell does not.
		drawn = scaled(guide_cell(cell), SHEET_SCALE).astype(float)
		drift = np.abs(guide[top:top + height, left:left + width] - drawn).mean()
		if drift > GUIDE_DRIFT:
			raise SystemExit(f"guide.json puts cell {cell.name} where the guide drew something else: draw a new guide and pull")
		dx, dy, match = register_cell(picture, guide, scaled(carriageway(cell, GUIDE_ZOOM), SHEET_SCALE), (left, top))
		print(f"{cell.name}: shifted {dx},{dy}, match {match:.2f}")
		if match < MIN_MATCH:
			raise SystemExit(f"{cell.name} matches the guide only {match:.2f}: pick another pull")
		crop = picture[top + dy:top + dy + height, left + dx:left + dx + width]
		cuts.append(cell_cut(to_lab(crop), cell))
	return cuts


def cut_sprites(cuts: list[CellCut]) -> dict[str, np.ndarray]:
	"""Each cell's sprite, the pick's stones centred on TARGET_LIGHTNESS over all cells."""
	stones = np.concatenate([cut.stone[carriageway(cut.cell, 1)] for cut in cuts])
	return {cut.cell.name: sett_sprite(cut, float(stones.mean()), n) for n, cut in enumerate(cuts)}


def guide_sprites() -> dict[str, np.ndarray]:
	"""The code-drawn layout as palette sprites, to judge arc size and joints in game before a pull."""
	return {cell.name: layout_sprite(cell, 1, n) for n, cell in enumerate(CELLS)}


def write_sheet(sprites: dict[str, np.ndarray], path: Path) -> dict[str, list[int]]:
	"""The sprites in a row on one palette sheet, and each one's box and offsets."""
	palette = [value for colour in palette_rgb() for value in colour]
	gap = 4
	width = sum(sprite.shape[1] + gap for sprite in sprites.values()) + gap
	sheet = np.zeros((31 + 2 * gap, width), np.uint8)
	layout: dict[str, list[int]] = {}
	left = gap
	for name, sprite in sprites.items():
		sheet[gap:gap + sprite.shape[0], left:left + sprite.shape[1]] = sprite
		layout[name] = [left, gap, sprite.shape[1], sprite.shape[0], -31, 0]
		left += sprite.shape[1] + gap
	image = Image.fromarray(sheet)
	image.putpalette(palette)
	image.save(path)
	return layout


def command_cut() -> None:
	picture_image = Image.open(ART / "picked.png").convert("RGB").resize(SHEET_SIZE, Image.Resampling.LANCZOS)
	picture = np.array(picture_image).astype(float)
	guide = np.array(Image.open(ART / "guide.png").convert("RGB")).astype(float)
	cuts = cell_cuts(picture, guide)
	layout = write_sheet(cut_sprites(cuts), ART / "sprites.png")
	print(ART / "sprites.png")
	(ART / "sprites.json").write_text(json.dumps(layout, indent=1) + "\n")


def load_sprites() -> dict[str, np.ndarray]:
	layout = json.loads((ART / "sprites.json").read_text())
	sheet = np.array(Image.open(ART / "sprites.png"))
	sprites: dict[str, np.ndarray] = {}
	for name, (left, top, width, height, _xoffs, _yoffs) in layout.items():
		sprites[name] = sheet[top:top + height, left:left + width]
	return sprites


@dataclass(frozen=True)
class Figures:
	"""How a ground reads at normal zoom: its mean L*, the slots that cover at least 1% of it, the mean L* step between
	neighbouring pixels, and the share of neighbouring pairs on different slots."""

	lightness: float
	shades: int
	step: float
	differ: float


def figures(sprites: list[np.ndarray], masks: list[np.ndarray]) -> Figures:
	"""Figures over the masked pixels of @p sprites, counting the pairs right and below with both pixels masked."""
	palette_lightness = to_lab(np.array(palette_rgb()).astype(float))[..., 0]
	values = np.concatenate([sprite[mask] for sprite, mask in zip(sprites, masks)])
	_slots, counts = np.unique(values, return_counts=True)
	steps: list[np.ndarray] = []
	differs: list[np.ndarray] = []
	for sprite, mask in zip(sprites, masks):
		for first, second in ((np.s_[:, :-1], np.s_[:, 1:]), (np.s_[:-1, :], np.s_[1:, :])):
			both = mask[first] & mask[second]
			a, b = sprite[first][both], sprite[second][both]
			steps.append(np.abs(palette_lightness[a] - palette_lightness[b]))
			differs.append(a != b)
	shades = int((counts >= 0.01 * len(values)).sum())
	lightness = float(palette_lightness[values].mean())
	return Figures(lightness, shades, float(np.concatenate(steps).mean()), float(np.concatenate(differs).mean()))


def ground_figures() -> dict[str, Figures]:
	"""OpenGFX's pavement and asphalt on the flat paved road sprites, and the cobbles on the same tiles.
	Pavement leaves out a unit next to the kerb. Asphalt counts greys under 9, which leaves out the lane dashes and
	their halo along with the lightest asphalt grey."""
	flat = [Cell(offset) for offset in FLAT_OFFSETS]
	grounds = [ogfx_ground(cell.offset) for cell in flat]
	x, y = tile_points(1)
	pavement = []
	for cell, ground in zip(flat, grounds):
		near = road_reach(x, y, FLAT_OFFSETS[cell.offset], KERB_LOW - 1, KERB_HIGH + 1)
		pavement.append((ground != 0) & ~np.logical_or.reduce(list(near.values())))
	asphalt = [carriageway(cell, 1) & (ground < 9) for cell, ground in zip(flat, grounds)]
	sprites = load_sprites()
	cobbles = figures([sprites[cell.name] for cell in flat], [carriageway(cell, 1) for cell in flat])
	return {"pavement": figures(grounds, pavement), "asphalt": figures(grounds, asphalt), "cobbles": cobbles}


def command_figures() -> None:
	print(f"{'ground':10} {'L*':>5} {'shades':>6} {'step L*':>8} {'differ':>7}")
	for name, figure in ground_figures().items():
		print(f"{name:10} {figure.lightness:5.1f} {figure.shades:6} {figure.step:8.2f} {figure.differ:7.2f}")


@dataclass
class RoadTile:
	"""A paved road tile found in a shot: its map tile, the sprite drawn, where its sprite's top left sits at normal zoom."""

	tile: tuple[int, int]
	offset: int
	left: int
	top: int
	share: float


def shot_palette(shot: np.ndarray) -> np.ndarray:
	"""The palette as the shot draws it: the game shows a few greys a step off palette_rgb (100,100,100 as 98,101,98 and
	the like), so each slot takes the shot's commonest colour within a few steps of it."""
	palette = np.array(palette_rgb(), np.int16)
	colours, counts = np.unique(shot.reshape(-1, 3), axis=0, return_counts=True)
	distance = np.abs(colours[:, None, :].astype(np.int32) - palette[None, :, :]).max(-1)
	for index in range(1, 256):
		near = distance[:, index] <= 3
		if near.any():
			palette[index] = colours[near][counts[near].argmax()]
	return palette


@dataclass
class Candidate:
	"""A flat paved road sprite as the game may draw it, and which of its pixels are asphalt the cobbles take."""

	sprite: np.ndarray
	asphalt: np.ndarray


@cache
def road_candidates(zoom: int) -> dict[int, list[Candidate]]:
	"""Each flat paved road sprite at @p zoom: OpenGFX's, and for a junction the road set's plain one, bare and with
	road_lights.grf's crosswalk on every arm, whose bars stay while the asphalt between them goes."""
	ogfx = ogfx_sprites()
	plain = plain_sprites(ogfx)
	candidates: dict[int, list[Candidate]] = {}
	for offset in FLAT_OFFSETS:
		sprite = scaled(np.array(ogfx[PAVED_STRAIGHT_Y + offset][0]), zoom)
		candidates[offset] = [Candidate(sprite, np.isin(sprite, ASPHALT_INDICES))]
	crosswalks = junction_crosswalks(zoom)
	for n, (offset, _arms) in enumerate(JUNCTION_ARMS):
		bare = scaled(np.array(plain[n]), zoom)
		candidates[offset].append(Candidate(bare, np.isin(bare, ASPHALT_INDICES)))
		walked = bare.copy()
		painted = np.zeros(bare.shape, bool)
		for number, _arm, (overlay, xoffs, yoffs) in crosswalks:
			if number != PAVED_STRAIGHT_Y + offset:
				continue
			pixels = np.array(overlay)
			left, top = xoffs + 31 * zoom, yoffs
			region = (slice(top, top + pixels.shape[0]), slice(left, left + pixels.shape[1]))
			walked[region] = np.where(pixels != 0, pixels, walked[region])
			painted[region] |= pixels != 0
		between_bars = painted & np.isin(walked, ASPHALT_GREYS)
		candidates[offset].append(Candidate(walked, between_bars | ~painted & np.isin(walked, ASPHALT_INDICES)))
	return candidates


def north_corner(tile: tuple[int, int], centre_pixel: tuple[int, int]) -> tuple[int, int]:
	"""The screen pixel of @p tile's north corner at normal zoom, at the height of CENTRE, whose north corner the shot
	centres on (peeps_shot scrolls to the tile's corner)."""
	dx, dy = tile[0] - CENTRE[0], tile[1] - CENTRE[1]
	return centre_pixel[0] + 32 * (dy - dx), centre_pixel[1] + 16 * (dx + dy)


# A match share under this is no paved road tile. Roads partly hidden by vehicles and trees score 0.46 and up on the
# standing save, houses and squares 0.25 and under.
MATCH_FLOOR = 0.35


def find_roads(shot: np.ndarray, palette: np.ndarray) -> list[RoadTile]:
	"""Each tile of the old centre drawn with a flat paved road sprite, by the share of the sprite's pixels the shot shows."""
	candidates = road_candidates(1)
	centre_pixel = (shot.shape[1] // 2, shot.shape[0] // 2)
	found = []
	for tx in range(CORNER[0], CORNER[0] + SIDE):
		for ty in range(CORNER[1], CORNER[1] + SIDE):
			north_x, north_y = north_corner((tx, ty), centre_pixel)
			best = RoadTile((tx, ty), -1, 0, 0, 0.0)
			for height in (-8, 0, 8):
				for jitter_y in range(-2, 3):
					for jitter_x in range(-2, 3):
						left, top = north_x - 31 + jitter_x, north_y + jitter_y + height
						window = shot[top:top + 31, left:left + 64]
						if window.shape[:2] != (31, 64):
							continue
						for offset, options in candidates.items():
							for option in options:
								opaque = option.sprite != 0
								same = (window == palette[option.sprite]).all(-1) & opaque
								share = same.sum() / opaque.sum()
								if share > best.share:
									best = RoadTile((tx, ty), offset, left, top, share)
			if best.share >= MATCH_FLOOR:
				found.append(best)
	return found


# The share of a pixel's neighbourhood that must match the road sprite for the pixel to count as the road's.
NEIGHBOURS_SAME = 0.75


def mostly(same: np.ndarray, zoom: int) -> np.ndarray:
	"""Pixels whose 3 by 3 game pixels round them mostly match the sprite: a house or vehicle in front matches a grey
	here and there by chance, never most of a neighbourhood."""
	reach = 3 * zoom
	padded = np.pad(same, (reach // 2, reach - 1 - reach // 2))
	windows = np.lib.stride_tricks.sliding_window_view(padded, (reach, reach))
	return windows.mean((-2, -1)) >= NEIGHBOURS_SAME


def zone_box(centre_pixel: tuple[int, int], margin: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
	"""The old centre's screen box at normal zoom, grown by margin left, top, right and bottom."""
	north = north_corner(CORNER, centre_pixel)
	west = north_corner((CORNER[0] + SIDE, CORNER[1]), centre_pixel)
	east = north_corner((CORNER[0], CORNER[1] + SIDE), centre_pixel)
	south = north_corner((CORNER[0] + SIDE, CORNER[1] + SIDE), centre_pixel)
	return west[0] - margin[0], north[1] - margin[1], east[0] + margin[2], south[1] + margin[3]


PAGE = (38, 40, 44)
LABEL = (214, 210, 200)
GAP = 6


def labelled(picture: np.ndarray, label: str) -> Image.Image:
	"""A crop with its label in a thin strip above it, small and light on the page's dark ground."""
	strip = 18
	image = Image.new("RGB", (picture.shape[1], picture.shape[0] + strip), PAGE)
	image.paste(Image.fromarray(picture.astype(np.uint8)), (0, strip))
	font = ImageFont.load_default(12)
	ImageDraw.Draw(image).text((4, 2), label, fill=LABEL, font=font)
	return image


def grid(pictures: list[Image.Image], columns: int) -> Image.Image:
	width = max(picture.width for picture in pictures)
	height = max(picture.height for picture in pictures)
	rows = (len(pictures) + columns - 1) // columns
	sheet = Image.new("RGB", (columns * width + (columns - 1) * GAP, rows * height + (rows - 1) * GAP), PAGE)
	for n, picture in enumerate(pictures):
		sheet.paste(picture, ((n % columns) * (width + GAP), (n // columns) * (height + GAP)))
	return sheet


def border_arms(tile: tuple[int, int], offset: int) -> tuple[str, ...]:
	"""The arms of a zone tile whose neighbour lies outside the old centre, where the cobbles meet asphalt."""
	steps = {"ne": (-1, 0), "sw": (1, 0), "nw": (0, -1), "se": (0, 1)}
	borders = []
	for arm in FLAT_OFFSETS[offset]:
		nx, ny = tile[0] + steps[arm][0], tile[1] + steps[arm][1]
		if not (CORNER[0] <= nx < CORNER[0] + SIDE and CORNER[1] <= ny < CORNER[1] + SIDE):
			borders.append(arm)
	return tuple(borders)


# How far in from the tile edge the asphalt breaks up into the cobbles on an arm leaving the zone, in tile units, and
# the seed that picks which setts the asphalt covers.
FEATHER_DEPTH = 7.0
FEATHER_SEED = 9
# OpenGFX's lane dash and its halo. A patch of asphalt in the cobbles takes asphalt greys there instead.
DASH_SLOTS = (9, 15)
DASH_FILL = (4, 5)


def side_arm(arm: str, arms: tuple[str, ...]) -> bool:
	"""Whether @p arm of a flat ground with @p arms crosses its middle square's fans, as a T's lone arm does."""
	return middle_axis(arms) != ARM_AXIS[arm]


@cache
def border_mask(arm: str, side: bool) -> np.ndarray:
	"""The pixels of @p arm's border overlay at normal zoom, for the flat grounds where it is a side arm or not as
	@p side says. Whole setts, each covered with a chance falling from 1 at the tile edge to 0 at FEATHER_DEPTH in, so
	the asphalt beyond breaks up into the cobbles. Only setts every one of those grounds lays alike, on the carriageway
	they share, so the overlay fits each of them."""
	x, y = tile_points(1)
	axis = ARM_AXIS[arm]
	along = x if axis == "x" else y
	distance = np.abs(along - ARM_EDGE[arm])
	offsets = [offset for offset, arms in FLAT_OFFSETS.items() if arm in arms and side_arm(arm, arms) == side]
	layouts = [tile_stones(x, y, Cell(offset))[0] for offset in offsets]
	stones = layouts[0]
	unlike = np.logical_or.reduce([layout != stones for layout in layouts])
	# A sett another ground lays differently would be cut in half there, so it stays cobbles on every ground.
	split = np.isin(stones, np.concatenate([layout[unlike] for layout in layouts]))
	_ids, sett_of = np.unique(stones, return_inverse=True)
	sett_of = sett_of.reshape(stones.shape)
	sett_distance = np.bincount(sett_of.ravel(), distance.ravel()) / np.bincount(sett_of.ravel())
	chance = np.clip(1 - sett_distance / FEATHER_DEPTH, 0, 1)[sett_of]
	roll = (hash_of(stones, FEATHER_SEED) % 1000) / 1000
	shared = np.logical_and.reduce([carriageway(Cell(offset), 1) for offset in offsets])
	return shared & (roll < chance) & ~split


@cache
def border_overlay(arm: str, side: bool) -> np.ndarray:
	"""@p arm's border overlay on a flat tile: OpenGFX's asphalt of the straight on its axis on border_mask, its lane
	dash filled with asphalt greys, clear elsewhere."""
	asphalt = ogfx_ground(STRAIGHT[ARM_AXIS[arm]]).copy()
	dash = np.isin(asphalt, DASH_SLOTS)
	rows, columns = np.indices(asphalt.shape)
	fill_slots = np.array(DASH_FILL)[hash_of(rows * 97 + columns, FEATHER_SEED) % len(DASH_FILL)]
	asphalt[dash] = fill_slots[dash]
	return np.where(border_mask(arm, side), asphalt, 0).astype(np.uint8)


def tile_sprite(sprites: dict[str, np.ndarray], offset: int, borders: tuple[str, ...]) -> np.ndarray:
	"""The sprite a tile gets at normal zoom: its ground, with the border overlay laid on each arm leaving the zone."""
	sprite = sprites[str(offset)].copy()
	for arm in borders:
		overlay = border_overlay(arm, side_arm(arm, FLAT_OFFSETS[offset]))
		sprite[overlay != 0] = overlay[overlay != 0]
	return sprite


# Close-up spots: a found road tile and the point on it, in tiles from its north corner. A T junction's middle, and
# the NE end of a straight street that leaves the zone there.
ZOOM_SPOTS = {"junction": ((296, 518), (0.5, 0.5)), "zone edge": ((292, 518), (0.0, 0.5))}
ZOOM_CROP = (760, 400)
# Each normal zoom panel's width, so three fit side by side in 1568 pixels.
NORMAL_WIDTH = 516


def fill(shot: np.ndarray, roads: list[RoadTile], sprites: dict[str, np.ndarray], palette: np.ndarray, zoom: int) -> np.ndarray:
	"""The shot with each found road tile's carriageway, where the shot still shows the road, drawn from @p sprites at
	normal zoom, doubled to @p zoom as the game draws a sprite with no zoomed-in art."""
	filled = shot.copy()
	candidates = road_candidates(zoom)
	for road in roads:
		if str(road.offset) not in sprites:
			continue
		left, top = road.left * zoom, road.top * zoom
		original = shot[top:top + 31 * zoom, left:left + 64 * zoom]
		sprite = scaled(tile_sprite(sprites, road.offset, border_arms(road.tile, road.offset)), zoom)
		area = carriageway(Cell(road.offset), zoom)
		shown = np.zeros(area.shape, bool)
		for option in candidates[road.offset]:
			same = (original == palette[option.sprite]).all(-1)
			shown |= area & option.asphalt & same & mostly(same, zoom)
		window = filled[top:top + 31 * zoom, left:left + 64 * zoom]
		window[shown] = palette[sprite][shown]
	return filled


def command_preview(shots: Path, out: Path, source: str) -> None:
	looks = {"guide": guide_sprites()} if source == "guide" else {"cobbles": load_sprites()}
	shot_by_zoom = {zoom: np.array(Image.open(shots / f"{name}.png").convert("RGB")).astype(np.int16) for zoom, name in ((1, "cob_normal"), (2, "cob_big"), (4, "cob_huge"))}
	palette = shot_palette(shot_by_zoom[1])
	roads = find_roads(shot_by_zoom[1], palette)
	print(f"{len(roads)} road tiles")
	centre_pixel = (shot_by_zoom[1].shape[1] // 2, shot_by_zoom[1].shape[0] // 2)
	left, top, right, bottom = zone_box(centre_pixel, (24, 70, 24, 24))
	trim = max(0, (right - left - NORMAL_WIDTH) // 2)
	left, right = left + trim, left + trim + NORMAL_WIDTH
	panels = [labelled(shot_by_zoom[1][top:bottom, left:right], "today")]
	close_ups: list[Image.Image] = []
	for name, sprites in looks.items():
		filled = {zoom: fill(shot, roads, sprites, palette, zoom) for zoom, shot in shot_by_zoom.items()}
		panels.append(labelled(filled[1][top:bottom, left:right], name))
		for label, (tile, (fx, fy)) in ZOOM_SPOTS.items():
			road = next(road for road in roads if road.tile == tile)
			px, py = road.left + 31 + round(32 * (fy - fx)), road.top + round(16 * (fx + fy))
			for zoom in (2, 4):
				half_w, half_h = ZOOM_CROP[0] // 2, ZOOM_CROP[1] // 2
				crop = filled[zoom][py * zoom - half_h:py * zoom + half_h, px * zoom - half_w:px * zoom + half_w]
				close_ups.append(labelled(crop, f"{name}, {label}, {zoom}x"))
	out.mkdir(parents=True, exist_ok=True)
	grid(panels, len(panels)).save(out / "cobbles.png")
	# One column a look, its close-ups down it.
	per_look = len(close_ups) // len(looks)
	by_row = [close_ups[look * per_look + row] for row in range(per_look) for look in range(len(looks))]
	grid(by_row, len(looks)).save(out / "cobbles_zoom.png")
	print(out / "cobbles.png", out / "cobbles_zoom.png")


def palette_flat() -> list[int]:
	return [value for colour in palette_rgb() for value in colour]


# A sloped sprite's canvas is a level's pixels taller than a flat one, its top that far above the flat one's.
SLOPE_LIFT = LEVEL_PIXELS
# Where an OpenGFX asphalt pixel the sheared carriageway misses takes its sett from, nearest first.
FILL_SHIFTS = sorted(((rows, columns) for rows in range(-2, 3) for columns in range(-3, 4) if rows or columns), key=lambda shift: abs(shift[0]) * 2 + abs(shift[1]))


def palette_image(pixels: np.ndarray) -> Image.Image:
	image = Image.fromarray(pixels.astype(np.uint8), "P")
	image.putpalette(palette_flat())
	return image


def sheared(pixels: np.ndarray, zoom: int, slope: int) -> np.ndarray:
	"""Flat ground pixels at @p zoom moved up inclined slope @p slope (SLOPES order), on a canvas SLOPE_LIFT levels taller
	than a flat sprite whose top sits that much above it."""
	_road_axis, axis, edge = SLOPES[slope]
	piece, xoffs, yoffs = shear_to_slope(palette_image(pixels), zoom, axis, edge)
	lift = SLOPE_LIFT * zoom
	canvas = np.zeros((31 * zoom + lift, 64 * zoom), np.uint8)
	left, top = xoffs + 31 * zoom, yoffs + lift
	canvas[top:top + piece.height, left:left + piece.width] = np.asarray(piece)
	return canvas


def slope_straight(slope: int) -> int:
	"""The flat straight's GetRoadSpriteOffset that runs up inclined slope @p slope."""
	return STRAIGHT[SLOPES[slope][0]]


@cache
def sloped_ground(slope: int) -> tuple[np.ndarray, np.ndarray, int]:
	"""OpenGFX's paved road up inclined slope @p slope with the flat straight's cobbles sheared onto its asphalt, the
	pixels that took cobbles, and the sprite's yoffs. Kerbs and pavement stay OpenGFX's own, so the joins to the next
	tiles match theirs. Asphalt the shear misses by a pixel takes the nearest sheared sett."""
	sprites = load_sprites()
	straight = slope_straight(slope)
	cobbles = sheared(sprites[str(straight)], 1, slope)
	covered = sheared(carriageway(Cell(straight), 1).astype(np.uint8), 1, slope) == 1
	_stones, area = tile_stones(*tile_points(1), Cell(straight))
	band = sheared(area.astype(np.uint8), 1, slope) == 1
	image, xoffs, yoffs = ogfx_sprites()[PAVED_STRAIGHT_Y + 11 + slope]
	if xoffs != -31 or yoffs not in (-SLOPE_LIFT, 0):
		raise SystemExit(f"OpenGFX's sloped road {11 + slope} sits at {xoffs},{yoffs}, where the shear assumes -31 and -8 or 0")
	ground = np.zeros(cobbles.shape, np.uint8)
	top = yoffs + SLOPE_LIFT
	ground[top:top + image.height] = np.asarray(image)
	asphalt = np.isin(ground, ASPHALT_INDICES)
	taken = covered & asphalt
	sprite = np.where(taken, cobbles, ground)
	height, width = ground.shape
	for row, column in zip(*np.nonzero(band & asphalt & ~covered)):
		sources = ((row + rows, column + columns) for rows, columns in FILL_SHIFTS)
		source = next(((r, c) for r, c in sources if 0 <= r < height and 0 <= c < width and taken[r, c]), None)
		if source is None:
			raise SystemExit(f"no sett near the sloped asphalt pixel at {row},{column} of slope {slope}")
		sprite[row, column] = sprite[source]
		taken[row, column] = True
	return sprite[top:top + image.height], taken[top:top + image.height], yoffs


def ground_items() -> list[Zoomed]:
	"""The 19 cobbled grounds in GetRoadSpriteOffset order, at normal zoom alone, which the game doubles as OpenGFX's."""
	sprites = load_sprites()
	items: list[Zoomed] = []
	for offset in range(19):
		if 11 <= offset <= 14:
			pixels, _taken, yoffs = sloped_ground(offset - 11)
			items.append({1: (palette_image(pixels), -31, yoffs)})
			continue
		items.append({1: (palette_image(sprites[str(offset)]), -31, 0)})
	return items


# The arms in DiagDirection order, and each inclined slope's two arms: its raised one, then its low one.
DIAG_ARMS = ("ne", "se", "sw", "nw")
OPPOSITE = {"ne": "sw", "sw": "ne", "se": "nw", "nw": "se"}


def border_items() -> list[Zoomed]:
	"""The border overlays, normal zoom alone: on flat ground one per arm in DiagDirection order, then one per side arm,
	then for each inclined slope NE to NW its raised arm and its low arm, sheared as the ground and kept to the pixels
	that took cobbles. A slope holds only a straight, so it has no side arm."""
	items: list[Zoomed] = [
		{1: cropped(palette_image(border_overlay(arm, side)), -31, 0)} for side in (False, True) for arm in DIAG_ARMS
	]
	for slope, raised in enumerate(DIAG_ARMS):
		_pixels, taken, yoffs = sloped_ground(slope)
		top = yoffs + SLOPE_LIFT
		for arm in (raised, OPPOSITE[raised]):
			overlay = sheared(border_overlay(arm, False), 1, slope)[top:top + taken.shape[0]]
			items.append({1: cropped(palette_image(np.where(taken, overlay, 0)), -31, yoffs)})
	return items


# Paint covers the tinted setts too, or they show through a bar as specks.
PAINTABLE = (*ROAD_GREYS, *(slot for slots in TINTS.values() for slot in slots))


def painted(ground: np.ndarray, arms: tuple[str, ...], allowed: np.ndarray, canon: np.ndarray, zoom: int) -> np.ndarray:
	"""The plain look's Gemini paint on the cobble @p ground (normal zoom, a road with @p arms) where @p allowed at the
	paint zoom, grained by the setts as junction_sprites grains it by the asphalt, alone on a clear sprite at @p zoom."""
	palette = np.array(palette_rgb())
	paint_zoom = PAINT_ZOOM[zoom]
	grain = scaled(ground_grain(ground, on_road(*tile_points(1), arms), palette), paint_zoom)
	base = scaled(ground, paint_zoom)
	indices = base.copy()
	apply_paint(indices, canon, paint_zoom, palette, allowed & np.isin(base, PAINTABLE), grain, CUTS["plain"])
	return scaled(np.where(indices != base, indices, 0), zoom // paint_zoom).astype(np.uint8)


def crosswalk_items() -> list[Zoomed]:
	"""Each junction's crosswalk on each of its arms on cobbles, in junction_crosswalks' order for one ground."""
	sprites = load_sprites()
	canon = canonical_tile(CUTS["plain"].picture)
	items: list[Zoomed] = []
	for offset, arms in JUNCTION_ARMS:
		for arm in (arm for arm in DIAG_ORDER if arm in arms):
			zoomed = {}
			for zoom in ZOOMS:
				xs, ys = tile_points(PAINT_ZOOM[zoom])
				across = ys if ARMS[arm][0] == "x" else xs
				allowed = in_arm(xs, ys, arm) & across_crosswalk(across)
				zoomed[zoom] = cropped(palette_image(painted(sprites[str(offset)], arms, allowed, canon, zoom)), -31 * zoom, 0)
			items.append(zoomed)
	return items


def zebra_flat(axis: str, zoom: int, canon: np.ndarray) -> np.ndarray:
	"""The zebra's stripes on the cobbled straight on @p axis at @p zoom, a full flat sprite: the X junction's bars of the
	north arm on that axis moved ZEBRA_NEAR along, as junction_sprites.crosswalk_overlay moves them onto asphalt."""
	steps = round(ZEBRA_NEAR * CANON)
	# Moving a ground point along x shifts it 2 pixels left and 1 down a unit, along y 2 right and 1 down.
	dx, dy = (-2 * steps, steps) if axis == "x" else (2 * steps, steps)
	moved = np.zeros_like(canon)
	height, width = canon.shape[:2]
	moved[max(dy, 0):height + min(dy, 0), max(dx, 0):width + min(dx, 0)] = canon[max(-dy, 0):height - max(dy, 0), max(-dx, 0):width - max(dx, 0)]
	xs, ys = tile_points(PAINT_ZOOM[zoom])
	along, across = (xs, ys) if axis == "x" else (ys, xs)
	band = (along >= ZEBRA_NEAR) & (along < ZEBRA_NEAR + CROSSWALK_DEPTH) & across_crosswalk(across)
	straight = load_sprites()["1" if axis == "x" else "0"]
	return painted(straight, tuple(arm for arm, (arm_axis, _edge) in ARMS.items() if arm_axis == axis), band, moved, zoom)


def zebra_items() -> list[Zoomed]:
	"""The zebra on cobbles in SPR_ROAD_ZEBRA_X's order: X, Y, then up each inclined slope NE to NW, sheared as the ground."""
	canon = canonical_tile(CUTS["plain"].picture)
	items: list[Zoomed] = [{zoom: cropped(palette_image(zebra_flat(axis, zoom, canon)), -31 * zoom, 0) for zoom in ZOOMS} for axis in ("x", "y")]
	for slope, (road_axis, axis, edge) in enumerate(SLOPES):
		items.append({zoom: shear_to_slope(palette_image(zebra_flat(road_axis, zoom, canon)), zoom, axis, edge) for zoom in ZOOMS})
	return items


# Diagonal roads (DESIGN.md Diagonal roads, step 5e): setts on pieces, bent halves, piece junctions and their crosswalks.
# The fans lay one of two ways. "a" follows the run, a straight's fans turned to its heading. "b" keeps to the map grid
# as on an X straight, cut by the run's kerbs. The pick changes only this switch and the art.
FAN_LAYOUT = "a"
ROW_DEPTH = 16 / ROWS_PER_TILE
# A run repeats its sprites every 2 tiles, 16 * sqrt(2) units along it, so rows there must come whole: 14 of them.
RUN_PERIOD = 32 / np.sqrt(2)
RUN_ROWS = 14
# Along each track the way its rows count up, as an X straight's do along +x, and each track's row phase: an upper or
# left piece at tile (0, 0), its lower or right neighbour at (0, -1), so a run's tiles meet with no step.
RUN_HEADING = {
	"upper": np.array([1.0, -1.0]) / np.sqrt(2), "lower": np.array([1.0, -1.0]) / np.sqrt(2),
	"left": np.array([1.0, 1.0]) / np.sqrt(2), "right": np.array([1.0, 1.0]) / np.sqrt(2),
}
RUN_PHASE = {track: (16 * np.array([0.0, -1.0 if track in ("lower", "right") else 0.0])) @ heading * RUN_ROWS / RUN_PERIOD
	for track, heading in RUN_HEADING.items()}
GUTTER_AT = BAND_HALF_WIDTH - GUTTER
# Sett ids of the closing row across the road where the fans change their lay.
RUN_CLOSING_ROW = 40_000_000


def grid_fans(across: np.ndarray, along: np.ndarray) -> np.ndarray:
	"""Layout B's fans on the map grid along x: 5 arcs a tile across, so every piece tile of a track lays alike, their
	joints at 4.8, 8 and 11.2 where an X straight's fans have 4.75, 8 and 11.25."""
	chord = 16 / 5
	low = 4.8
	radius = RADIUS * chord
	column = np.floor((across - low) / chord)
	offset = across - low - (column + 0.5) * chord
	sag = radius - np.sqrt(np.maximum(radius ** 2 - offset ** 2, 0))
	row = np.floor((along + sag) / ROW_DEPTH)
	arc_length = radius * np.arcsin(np.clip(offset / radius, -1, 1))
	stone = np.floor(arc_length / STONE + 0.5 * np.mod(row, 2) + 0.5)
	return ((column + 500) * 1000 + row + 500) * 100 + stone + 50


Layout = Callable[[np.ndarray, np.ndarray, np.ndarray, np.ndarray], np.ndarray]


def run_fans(across: np.ndarray, along: np.ndarray, gx: np.ndarray, gy: np.ndarray) -> np.ndarray:
	"""Layout A: the fans follow the run, a straight's turned to its heading."""
	return fan_stones(across + 8, along)


def map_fans(across: np.ndarray, along: np.ndarray, gx: np.ndarray, gy: np.ndarray) -> np.ndarray:
	"""Layout B: the fans keep to the map grid as on an X straight, cut by the run's kerbs."""
	return grid_fans(gy, gx)


@dataclass(frozen=True)
class Direction:
	"""A fan layout, and the straight axis its grid keeps to, for B, so a straight off it closes the fans."""

	layout: Layout
	grid_axis: str | None


DIRECTIONS = {"a": Direction(run_fans, None), "b": Direction(map_fans, "x")}


@dataclass
class MainLine:
	"""A run's centreline in world or tile points, in order, with the rows' count along it and where a closing row
	crosses, if the fans change their lay there."""

	points: np.ndarray
	normals: np.ndarray
	rows: np.ndarray
	arc: np.ndarray
	closing: float | None


def eased_rows(arc: np.ndarray, run_rows: np.ndarray, straight_rows: np.ndarray, start: int, end: int,
		grid_off: bool) -> tuple[np.ndarray, float | None]:
	"""Rows along a line that runs diagonal up to point @p start and straight from point @p end on, and the closing
	row's arc, if any.

	Where both counts climb the same way along the line, the count eases linearly from @p start to @p end, as a spread
	end eases its dashes, the straight's count moved by an even number to keep the stagger. Where they climb opposite
	ways, or @p grid_off, a straight off layout B's grid, the fans cannot turn over smoothly: a closing row crosses the
	road at @p end.
	"""
	low, high = (max(start - 40, 0), start) if start > 0 else (0, 40)
	run_slope = (run_rows[high] - run_rows[low]) / (arc[high] - arc[low])
	straight_slope = np.sign(straight_rows[-1] - straight_rows[end]) if end < len(arc) - 1 else np.sign(straight_rows[end] - straight_rows[end - 1])
	if np.sign(run_slope) != straight_slope or grid_off:
		rows = np.where(arc <= arc[end], run_rows[start] + (arc - arc[start]) * run_slope, straight_rows)
		rows = np.where(arc < arc[start], run_rows, rows)
		return rows, float(arc[end]) - GUTTER / 2
	# The rows are a phase: the straight's count moves by an even number, keeping the stagger, to meet the run's count
	# after as many rows as the bend is long.
	wanted = run_rows[start] + straight_slope * (arc[end] - arc[start]) / ROW_DEPTH
	straight_rows = straight_rows + 2 * np.round((wanted - straight_rows[end]) / 2)
	share = np.clip((arc - arc[start]) / (arc[end] - arc[start]), 0, 1)
	rows = run_rows[start] + (straight_rows[end] - run_rows[start]) * share
	return np.where(arc < arc[start], run_rows, np.where(arc > arc[end], straight_rows, rows)), None


def main_stones(points: np.ndarray, line: MainLine, layout: Layout) -> tuple[np.ndarray, np.ndarray]:
	"""Sett ids at @p points on a run, and their distance across it: gutter rows along each kerb, the layout's fans
	between, and the closing row across where the line has one."""
	nearest = nearest_indices(points, line.points)
	across = ((points - line.points[nearest]) * line.normals[nearest]).sum(1)
	along = line.rows[nearest] * ROW_DEPTH
	fans = layout(across, along, points[:, 0], points[:, 1])
	if line.closing is not None:
		# Past the closing row the straight is stock, so its fans are the stock ones in either layout.
		fans = np.where(line.arc[nearest] > line.closing, fan_stones(across + 8, along), fans)
	gutter_low = across < -GUTTER_AT
	gutters = np.where(gutter_low, 10_000_000, 20_000_000) + row_stones(along)
	ids = np.where(np.abs(across) > GUTTER_AT, gutters, fans) + 1_000_000
	if line.closing is not None:
		closing = np.abs(line.arc[nearest] - line.closing) < GUTTER / 2
		ids = np.where(closing & (np.abs(across) <= GUTTER_AT), RUN_CLOSING_ROW + row_stones(across + 8), ids)
	return ids.astype(np.int64), across


def components(mask: np.ndarray) -> list[np.ndarray]:
	"""The 8-connected parts of @p mask, each as a mask: the lane dashes, a few dozen pixels."""
	found = []
	left = mask.copy()
	while left.any():
		part = np.zeros(mask.shape, bool)
		part[tuple(np.argwhere(left)[0])] = True
		while True:
			grown = part.copy()
			grown[1:] |= part[:-1]
			grown[:-1] |= part[1:]
			grown[:, 1:] |= grown[:, :-1]
			grown[:, :-1] |= grown[:, 1:]
			grown &= mask
			if (grown == part).all():
				break
			part = grown
		found.append(part)
		left &= ~part
	return found


def guide_painted(picture: np.ndarray, ids: np.ndarray, area: np.ndarray) -> np.ndarray:
	"""Setts @p ids painted into @p picture on @p area as layout_sprite paints a guide cell."""
	row_joint = joints_of(ids // 100, area)
	sett_joint = joints_of(ids, area) & ~row_joint
	slots = np.array(SETT_SLOTS)
	slot = slots[hash_of(ids, 0) % len(slots)]
	lit = np.vectorize(lambda value: LIT.get(int(value), int(value)))(slot)
	above = np.zeros(area.shape, bool)
	above[1:] = row_joint[:-1] | sett_joint[:-1]
	value = np.where(row_joint, ROW_JOINT_SLOT, np.where(sett_joint, SETT_JOINT_SLOT, np.where(above, lit, slot)))
	painting = picture.copy()
	painting[area] = value[area]
	return painting


def exit_edge(point: np.ndarray) -> int:
	"""The tile edge a centreline point beyond the tile lies across."""
	reach = np.array([-point[0], point[1] - 16, point[0] - 16, -point[1]])
	return int(np.argmax(reach))


def piece_main_line(line: Centreline, track: str, direction: Direction) -> MainLine:
	"""A piece's centreline as a run, in its own tile's points, ordered so an end that changes the lay comes last. Its
	rows count along the track's heading at the track's phase. An end spread into a straight, which the line carries on
	along an axis past the edge, eases into the straight's rows over the piece and the bent half (eased_rows). A V end
	closes the fans at the joint."""
	points, normals = line.points, line.normals
	heading = RUN_HEADING[track]
	on_tile = (points[:, 0] >= 0) & (points[:, 0] <= 16) & (points[:, 1] >= 0) & (points[:, 1] <= 16)
	tangent = np.gradient(points, axis=0)
	tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
	straight_at = [not on_tile[index] and np.abs(tangent[index]).max() > 0.995 for index in (0, -1)]
	v_at = [not on_tile[index] and not straight_at[k] and abs((tangent[index] * heading).sum()) < 0.9 for k, index in enumerate((0, -1))]
	if (straight_at[0] and not straight_at[1]) or (v_at[0] and not v_at[1] and not straight_at[1]):
		points, normals, on_tile = points[::-1], normals[::-1], on_tile[::-1]
		straight_at, v_at = straight_at[::-1], v_at[::-1]
	reference = np.array([-heading[1], heading[0]])
	# One right-hand side for every piece of a track, so a sett split by a tile edge keeps one tone.
	normals = normals * (np.sign((normals[len(normals) // 2] * reference).sum()) or 1.0)
	arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])
	run_rows = points @ heading * RUN_ROWS / RUN_PERIOD + RUN_PHASE[track]
	inside = np.nonzero(on_tile)[0]
	joint = int(inside[-1])
	if straight_at[1]:
		edge = exit_edge(points[-1])
		axis = 0 if STRAIGHT_AXIS[edge] == "x" else 1
		beyond = np.abs(points[:, axis] - (0 if edge in (0, 3) else 16))
		bent = np.nonzero((np.arange(len(points)) > joint) & (beyond <= half_depth(edge ^ 2)))[0]
		end = int(bent[-1]) if len(bent) else len(points) - 1
		grid_off = direction.grid_axis is not None and direction.grid_axis != STRAIGHT_AXIS[edge]
		rows, closing = eased_rows(arc, run_rows, points[:, axis] / ROW_DEPTH, int(inside[0]), end, grid_off)
		return MainLine(points, normals, rows, arc, closing)
	if v_at[1]:
		return MainLine(points, normals, run_rows, arc, float(arc[joint]))
	return MainLine(points, normals, run_rows, arc, None)


@dataclass(frozen=True)
class Lay:
	"""One road a cobbled sprite's setts follow, in that sprite's tile points: a piece's run (@p line), else a straight's
	stock fans on @p axis."""

	line: MainLine | None = None
	taper: tuple[int, int] | None = None
	cap: tuple[float, float, float, float] | None = None
	axis: str = ""
	track: str = ""


def piece_lay(line: Centreline, track: str, shift: np.ndarray | None = None) -> Lay:
	"""A piece's Lay, its line moved by @p shift into the tile that draws it (a bent half's straight, a junction's A)."""
	main = piece_main_line(line, track, DIRECTIONS[FAN_LAYOUT])
	if shift is not None:
		main = MainLine(main.points - shift, main.normals, main.rows, main.arc, main.closing)
	return Lay(main, line.taper if shift is None else None, track=track)


STOCK_CELL = {"y": 0, "x": 1}


def lay_stones(x: np.ndarray, y: np.ndarray, lays: list[Lay]) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""Each point's sett id, for a stock straight's sett that straight's cell offset, else -1, and for a piece's sett
	its track's index in TRACKS, else -1. A point takes the piece whose band it lies in, the nearest one where bands
	overlap, else the straight."""
	points = np.stack([x, y], 1)
	ids = np.zeros(len(points), np.int64)
	cells = np.full(len(points), -1)
	tracks = np.full(len(points), -1)
	best = np.full(len(points), np.inf)
	direction = DIRECTIONS[FAN_LAYOUT]
	for number, lay in enumerate(lays):
		if lay.line is None:
			continue
		lay_ids, across = main_stones(points, lay.line, direction.layout)
		distance = np.abs(across if lay.taper is None else taper_across(lay.taper, x, y))
		closer = distance < best
		ids = np.where(closer, lay_ids + LAY_STRIDE * number, ids)
		tracks = np.where(closer, TRACKS.index(lay.track), tracks)
		best = np.where(closer, distance, best)
	straights = [lay for lay in lays if lay.line is None]
	if straights:
		off_band = best > BAND_HALF_WIDTH + 0.5
		cell = Cell(STOCK_CELL[straights[0].axis])
		stock_ids, _area = tile_stones(x, y, cell)
		ids = np.where(off_band, stock_ids + 3_000_000_000, ids)
		cells = np.where(off_band, cell.offset, cells)
		tracks = np.where(off_band, -1, tracks)
	return ids, cells, tracks


# Each lay of a sprite numbers its setts apart by this much.
LAY_STRIDE = 100_000_000


def sett_keys(ids: np.ndarray, tracks: np.ndarray) -> np.ndarray:
	"""Each sett's key: its id without the lay number, and its run, upper and lower one run and left and right another,
	since RUN_PHASE lays a run's two tiles on one grid. A sett split by a tile edge has one key in both sprites."""
	return (tracks.astype(np.int64) // 2 + 1) * 10_000_000_000 + ids % LAY_STRIDE


ASPHALT_LABELS = (LABEL_ROAD, DASH, LABEL_SPECK)


def junction_lays(junction: Junction, shift: np.ndarray | None = None) -> list[Lay]:
	"""The roads of @p junction: each piece by its line, moved by @p shift from J into the tile that draws it, then each
	straight by its axis, whose stock fans repeat every tile."""
	lays = []
	for element in junction.elements:
		if element.axis:
			lays.append(Lay(axis=element.axis))
			continue
		own, _ = element_parts(junction, element, "paved")
		lays.append(piece_lay(own.road.line, element.track, shift))
	return lays


Spec = tuple[str, Callable[[bool], Zoomed], Callable[[], list[Lay]], bool]


@cache
def paved_piece_crosswalks() -> list[Zoomed]:
	return piece_crosswalks()[:PIECE_CROSSWALKS_A_GROUND]


@cache
def paved_bent_crosswalks() -> list[Zoomed]:
	return bent_straight_crosswalks()[:4]


def piece_lays(line: Callable[[], Centreline], track: str) -> Callable[[], list[Lay]]:
	return lambda: [piece_lay(line(), track)]


def diagonal_specs() -> list[Spec]:
	"""Every paved road_lights.grf sprite with asphalt the cobbles replace, in cobbles.grf order after the stock 61: a
	name, the sprite in colours or classes, its roads, and whether it is paint alone. Each block keeps road_lights.grf's
	order inside, so the game finds a cobbled sprite at its paved one's place in the block."""
	specs: list[Spec] = []

	def add(name: str, sprite: Callable[[bool], Zoomed], lays: Callable[[], list[Lay]], paint: bool = False) -> None:
		specs.append((name, sprite, lays, paint))

	def piece(track: str, ends: tuple[str, str]) -> Callable[[bool], Zoomed]:
		return lambda labels: half_piece(track, ends, "paved", labels)

	piece_ends = [(track, ("diagonal", "diagonal")) for track in TRACKS] + [(track, combo) for track in TRACKS for combo in END_COMBOS]
	for track, ends in piece_ends:
		add(f"piece {track} {ends[0]} {ends[1]}", piece(track, ends), piece_lays(partial(piece_line, track, ends), track))
	for track in TRACKS:
		for end in (0, 1):
			ends = ("v", "diagonal") if end == 0 else ("diagonal", "v")
			add(f"v end {track} {end}", piece(track, ends), piece_lays(partial(piece_line, track, ends), track))
	for track in TRACKS:
		for end in (0, 1):
			ends = ("square", "diagonal") if end == 0 else ("diagonal", "square")
			add(f"square end {track} {end}", piece(track, ends), piece_lays(partial(piece_line, track, ends), track))
	for far in ("diagonal", "square"):
		for track in TRACKS:
			for end in (0, 1):
				add(f"capped {track} {end} {far}", partial(capped_piece, track, end, far, "paved"),
					piece_lays(partial(capped_line, track, end, far), track))
	def add_junctions(first: int, end: int) -> None:
		for number, junction in enumerate(junction_cases()[first:end], first):
			add(f"junction {number}", partial(lambda j, labels: junction_cut(j, "paved", labels), junction),
				partial(junction_lays, junction))

	add_junctions(0, CLOSED_CASES)
	for track in TRACKS:
		for end in (0, 1):
			add(f"capped spread {track} {end}", partial(capped_piece, track, end, "straight", "paved"),
				piece_lays(partial(capped_line, track, end, "straight"), track))
	for far in OPEN_FARS:
		for track in TRACKS:
			for end in (0, 1):
				add(f"open {track} {end} {far}",
					partial(lambda t, e, f, labels: paint_road(open_line(t, e, f), "paved", f"{t} open at {e}, {f}", labels), track, end, far),
					piece_lays(partial(open_line, track, end, far), track))
	for number in range(PIECE_CROSSWALKS_A_GROUND):
		add(f"piece crosswalk {number}", partial(lambda n, labels: paved_piece_crosswalks()[n], number), list, True)
	for arm in range(4):
		add(f"bent crosswalk {arm}", partial(lambda a, labels: paved_bent_crosswalks()[a], arm), list, True)
	add_junctions(CLOSED_CASES, len(junction_cases()))
	return specs


PIECE_CROSSWALKS_A_GROUND = 52


TILE_SHAPE = (31, 64)


def on_tile_canvas(sprite: tuple[Image.Image, int, int], zoom: int = 1) -> np.ndarray:
	"""A ground sprite at @p zoom placed on a whole flat tile's canvas, offset (-31 * zoom, 0)."""
	image, xoffs, yoffs = sprite
	pixels = np.array(image)
	shape = (TILE_SHAPE[0] * zoom, TILE_SHAPE[1] * zoom)
	canvas = np.zeros(shape, np.uint8)
	top, left = yoffs, xoffs + 31 * zoom
	if top < 0 or left < 0 or top + pixels.shape[0] > shape[0] or left + pixels.shape[1] > shape[1]:
		raise SystemExit("a diagonal sprite reaches past its tile")
	canvas[top:top + pixels.shape[0], left:left + pixels.shape[1]] = pixels
	return canvas


@dataclass
class SpecLayout:
	"""A paved sprite at some zoom and its asphalt. On the asphalt, each pixel's sett id, stock cell offset and track
	index, as lay_stones gives them, and the pixel of a flat normal zoom tile canvas at its tile point (flat_places)."""

	pixels: np.ndarray
	area: np.ndarray
	ids: np.ndarray
	cells: np.ndarray
	tracks: np.ndarray
	places: tuple[np.ndarray, np.ndarray]


def flat_places(x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The row and column of a flat normal zoom tile canvas whose pixel centre lies nearest tile points (@p x, @p y),
	tile_points inverted, so a sprite of any shape or slope reads the canvas-sized cuts at its own points."""
	rows = np.clip(np.rint(x + y - 1), 0, TILE_SHAPE[0] - 1).astype(int)
	columns = np.clip(np.rint(2 * (y - x) + 31.5), 0, TILE_SHAPE[1] - 1).astype(int)
	return rows, columns


def laid(pixels: np.ndarray, area: np.ndarray, x: np.ndarray, y: np.ndarray, lays: list[Lay]) -> SpecLayout:
	"""@p pixels at normal zoom with @p area laid by @p lays at the pixels' tile points (@p x, @p y)."""
	ids = np.zeros(pixels.shape, np.int64)
	cells = np.full(pixels.shape, -1)
	tracks = np.full(pixels.shape, -1)
	ids[area], cells[area], tracks[area] = lay_stones(x[area], y[area], lays)
	return SpecLayout(pixels, area, ids, cells, tracks, flat_places(x, y))


def spec_layout(spec: Spec, zoom: int) -> SpecLayout:
	_name, sprite, lays_of, _paint = spec
	pixels = on_tile_canvas(sprite(False)[zoom], zoom)
	labels = on_tile_canvas(sprite(True)[zoom], zoom)
	area = np.isin(labels, ASPHALT_LABELS) & (pixels != CLEAR)
	x, y = tile_points(zoom)
	return laid(pixels, area, x, y, lays_of())


@dataclass
class DiagCobbled:
	"""A cobbled sprite at normal zoom, and its sett ids and cobbled pixels for the zone edge feathers."""

	name: str
	pixels: np.ndarray
	paved: np.ndarray
	ids: np.ndarray
	area: np.ndarray


def cobble_one(spec: Spec) -> DiagCobbled:
	"""One spec's sprite on its tile canvas with its asphalt laid with setts: a piece's from the diagonal cut, a
	straight's from the cut cobbles of that straight, so an overlay meets the stock ground under it. A crosswalk keeps
	its bars alone, painted as they are, since the cobbles carry no dashes to wipe."""
	name, sprite, _lays_of, paint = spec
	if paint:
		pixels = on_tile_canvas(sprite(False)[1])
		bars = np.where(np.isin(pixels, ASPHALT_GREYS), CLEAR, pixels).astype(np.uint8)
		return DiagCobbled(name, bars, pixels, np.zeros(pixels.shape, np.int64), np.zeros(pixels.shape, bool))
	layout = spec_layout(spec, 1)
	return DiagCobbled(name, cobbled_layout(layout, zlib.crc32(name.encode())), layout.pixels, layout.ids, layout.area)


def cobbled_layout(layout: SpecLayout, seed: int) -> np.ndarray:
	"""@p layout's pixels with its asphalt laid with setts: a piece's from the diagonal cut (art_painted), a straight's
	from the cut cobbles of that straight at the same tile point, so the cobbled sprite meets the stock ground under it."""
	painting = art_painted(layout, seed)
	cut = load_sprites()
	rows, columns = layout.places
	for offset in np.unique(layout.cells[layout.cells >= 0]):
		stock_area = layout.area & (layout.cells == offset)
		painting[stock_area] = cut[str(int(offset))][rows[stock_area], columns[stock_area]]
	return painting


# One seed for every cast's twin, so casts alike in their paved pixels and their setts share a slot (road_casts.py).
CAST_SEED = 0xCA57


def cobbled_cast(pixels: np.ndarray, asphalt: np.ndarray, x: np.ndarray, y: np.ndarray, lays: list[Lay]) -> np.ndarray:
	"""A scene cast's cobbled twin at normal zoom: its paved @p pixels with the @p asphalt laid by the scene's own
	@p lays, which lie in the receiving tile's points (@p x, @p y)."""
	return cobbled_layout(laid(pixels, asphalt, x, y, lays), CAST_SEED)


# The diagonal sprites Seedream redraws, on a second guide sheet: each run-on piece and V end. The other
# blocks lay the same runs, cut back, tapered or met by a straight's stock fans, so art_painted takes their setts'
# tones from these and, where the taper lays a sett again, a donor's detail.
DIAGONAL_GUIDE_CELLS = (
	*(f"piece {track} diagonal diagonal" for track in TRACKS),
	*(f"v end {track} {end}" for track in TRACKS for end in (0, 1)),
)
DIAGONAL_GUIDE_PREFIX = "diagonal:"


def diagonal_guide_cell(spec: Spec) -> np.ndarray:
	"""One diagonal cell of the guide: @p spec's sprite at GUIDE_ZOOM with its asphalt laid as the grf lays it, painted
	as layout_sprite paints a straight's, RGB on BACKDROP."""
	layout = spec_layout(spec, GUIDE_ZOOM)
	painting = guide_painted(layout.pixels, layout.ids, layout.area)
	palette = np.array(palette_rgb())
	return np.where((painting == CLEAR)[..., None], np.array(BACKDROP), palette[painting]).astype(float)


def diagonal_guide() -> dict[str, tuple[int, int]]:
	"""guide_diagonal.png beside guide.png, laid as sheet_boxes lays the straights, and its cells' boxes."""
	specs = {spec[0]: spec for spec in diagonal_specs()}
	sheet = np.zeros((SHEET_SIZE[1], SHEET_SIZE[0], 3), np.uint8)
	sheet[:] = BACKDROP
	boxes = sheet_boxes(list(DIAGONAL_GUIDE_CELLS))
	for name, (left, top) in boxes.items():
		big = scaled(diagonal_guide_cell(specs[name]), SHEET_SCALE).astype(np.uint8)
		sheet[top:top + big.shape[0], left:left + big.shape[1]] = big
	Image.fromarray(sheet).save(ART / "guide_diagonal.png")
	return {f"{DIAGONAL_GUIDE_PREFIX}{name}": box for name, box in boxes.items()}


def command_guide_diagonal() -> None:
	"""Adds the diagonal sheet to the stored guide, its boxes merged into guide.json so the straights' cells keep theirs."""
	boxes = json.loads((ART / "guide.json").read_text())
	boxes = {name: box for name, box in boxes.items() if not name.startswith(DIAGONAL_GUIDE_PREFIX)}
	(ART / "guide.json").write_text(json.dumps({**boxes, **diagonal_guide()}, indent=1) + "\n")
	print(ART / "guide_diagonal.png")


DIAGONAL_CUT = "sprites_diagonal.npz"


def diagonal_guide_cuts(picture: np.ndarray, guide: np.ndarray) -> dict[str, np.ndarray]:
	"""Each diagonal cell of the pick registered on guide_diagonal.png, under the straights' guide match and drift checks,
	and taken down to normal zoom as the straights are: its lightness in L* without arc lines, its tints, and its sett
	keys and carriageway, stacked in DIAGONAL_GUIDE_CELLS order. It matches the share of rust brown setts, the contrast
	and the lightness to the cut straights' figures (matched_to_straights)."""
	width, height = 64 * BLOCK, 31 * BLOCK
	boxes = json.loads((ART / "guide.json").read_text())
	specs = {spec[0]: spec for spec in diagonal_specs()}
	stones, tinted, keys, areas = [], [], [], []
	for name in DIAGONAL_GUIDE_CELLS:
		box = boxes.get(f"{DIAGONAL_GUIDE_PREFIX}{name}")
		if box is None:
			raise SystemExit(f"the guide has no diagonal cell {name}: draw a new guide and pull")
		left, top = box
		guide_layout = spec_layout(specs[name], GUIDE_ZOOM)
		drawn = scaled(diagonal_guide_cell(specs[name]), SHEET_SCALE)
		drift = np.abs(guide[top:top + height, left:left + width] - drawn).mean()
		if drift > GUIDE_DRIFT:
			raise SystemExit(f"guide.json puts diagonal cell {name} where the guide drew something else: draw a new guide and pull")
		area_fine = scaled(guide_layout.area, SHEET_SCALE)
		dx, dy, match = register_cell(picture, guide, area_fine, (left, top))
		print(f"{name}: shifted {dx},{dy}, match {match:.2f}")
		if match < MIN_MATCH:
			raise SystemExit(f"{name} matches the guide only {match:.2f}: pick another pull")
		crop_lab = to_lab(picture[top + dy:top + dy + height, left + dx:left + dx + width])
		stone, joint, share = pick_blocks(crop_lab)
		x_fine, y_fine = tile_points(BLOCK)
		ids_fine = np.zeros(area_fine.shape, np.int64)
		tracks_fine = np.full(area_fine.shape, -1)
		ids_fine[area_fine], _cells, tracks_fine[area_fine] = lay_stones(x_fine[area_fine], y_fine[area_fine], specs[name][2]())
		keys_fine = sett_keys(ids_fine, tracks_fine)
		inside_fine = area_fine & ~joints_of(keys_fine, area_fine)
		layout = spec_layout(specs[name], 1)
		stones.append(stone_lightness(stone, joint, share))
		tinted.append(tinted_setts(crop_lab, keys_fine, inside_fine, area_fine, layout.area, 1))
		keys.append(sett_keys(layout.ids, layout.tracks))
		areas.append(layout.area)
	stone_all = np.stack(stones)
	area_all = np.stack(areas)
	keys_all = np.stack(keys)
	lightness = TARGET_LIGHTNESS + CONTRAST * (stone_all - stone_all[area_all].mean())
	return matched_to_straights(lightness, tinted, keys_all, area_all)


@dataclass
class CutFigures:
	"""The figures the diagonal cut matches to the straights': mean L*, mean L* step between neighbouring pixels, and
	the share of rust brown pixels, on the carriageway."""

	lightness: float
	step: float
	warm: float


def cut_figures(sprites: list[np.ndarray], areas: list[np.ndarray]) -> CutFigures:
	palette_lightness = to_lab(np.array(palette_rgb()).astype(float))[..., 0]
	values = np.concatenate([sprite[area] for sprite, area in zip(sprites, areas)])
	steps = []
	for sprite, area in zip(sprites, areas):
		both = area[:, 1:] & area[:, :-1]
		steps.append(np.abs(palette_lightness[sprite[:, 1:]] - palette_lightness[sprite[:, :-1]])[both])
	warm = float(np.isin(values, TINTS["warm"]).mean())
	return CutFigures(float(palette_lightness[values].mean()), float(np.concatenate(steps).mean()), warm)


# What matched_to_straights tries: rust brown shares, lightness offsets in L* and contrast factors.
MATCH_WARM_SHARES = np.arange(0.2, 0.61, 0.01)
MATCH_OFFSETS = np.arange(-2.0, 1.01, 0.25)
MATCH_CONTRASTS = np.arange(1.0, 1.81, 0.1)


def matched_to_straights(lightness: np.ndarray, tinted: list[list[TintedSett]], keys: np.ndarray,
		area: np.ndarray) -> dict[str, np.ndarray]:
	"""The diagonal cut fields with the straights' look: each sett's tint settled once from its pick colour over all
	cells, the rust brown share whose pixels come closest to the cut straights', then the lightness offset and contrast
	whose cells come closest to their mean L* and step. It measures the cells as art_painted draws them, each sett at
	its tone over all cells and tinted only where a cell shows TINT_PIXELS of it. Diagonal setts cover fewer whole
	pixels and their arcs cross the pixel grid at another angle, so the same settings draw them lighter, flatter and
	greyer.

	Args:
		lightness: Each cell's lightness in L* without arc lines, centred on TARGET_LIGHTNESS.
		tinted: Each cell's tintable setts, at any size.
		keys: Each cell's sett keys at normal zoom.
		area: Each cell's carriageway at normal zoom.

	Returns:
		The fields sprites_diagonal.npz stores: lightness, tint, keys and area.
	"""
	stock = load_sprites()
	straights = cut_figures([stock[cell.name] for cell in CELLS], [carriageway(cell, 1) for cell in CELLS])
	shape = lightness.shape[1:]
	chroma_sums: dict[int, np.ndarray] = {}
	inside_counts: dict[int, int] = {}
	for cell in tinted:
		for sett in cell:
			chroma_sums[sett.sett] = chroma_sums.get(sett.sett, np.zeros(2)) + sett.chroma
			inside_counts[sett.sett] = inside_counts.get(sett.sett, 0) + sett.inside
	for cell in tinted:
		for sett in cell:
			sett.kind = tint_kind(chroma_sums[sett.sett], inside_counts[sett.sett])
	painted = lightness.copy()
	for key in np.unique(keys[area]):
		pixels = area & (keys == key)
		mean_all = lightness[pixels].mean()
		for number in range(len(keys)):
			if pixels[number].any():
				painted[number][pixels[number]] += mean_all - lightness[number][pixels[number]].mean()
	small = np.zeros(lightness.shape, bool)
	for number in range(len(keys)):
		cell_keys = np.where(area[number], keys[number], -1)
		counts = dict(zip(*np.unique(cell_keys[area[number]], return_counts=True)))
		small[number] = area[number] & np.isin(cell_keys, [key for key, count in counts.items() if count < TINT_PIXELS])

	def tints_at(share: float) -> np.ndarray:
		return np.stack([tints_of(cell, share, shape) for cell in tinted])

	def warm_of(share: float) -> float:
		return float(((tints_at(share) == 1) & ~small)[area].mean())

	warm_share = min(MATCH_WARM_SHARES, key=lambda share: abs(warm_of(share) - straights.warm))
	tint = tints_at(warm_share)
	tint_shown = np.where(small, 0, tint)
	arc_lines = np.stack([joints_of(cell_keys // (100 * ARC_EVERY), cell_area) for cell_keys, cell_area in zip(keys, area)])

	def adjusted(cells: np.ndarray, offset: float, contrast: float) -> np.ndarray:
		return TARGET_LIGHTNESS + contrast * (cells - TARGET_LIGHTNESS) + offset

	def miss(offset: float, contrast: float) -> float:
		drawn_lightness = adjusted(painted, offset, contrast) - ARC_DROP * arc_lines
		drawn = [cut_indices(cell, cell_tint, number) for number, (cell, cell_tint) in enumerate(zip(drawn_lightness, tint_shown))]
		figures = cut_figures(drawn, list(area))
		return (figures.lightness - straights.lightness) ** 2 + (figures.step - straights.step) ** 2

	offset, contrast = min(((offset, contrast) for offset in MATCH_OFFSETS for contrast in MATCH_CONTRASTS), key=lambda pair: miss(*pair))
	print(f"matched to the straights: rust brown share {warm_share:.2f}, offset {offset:+.2f} L*, contrast x{contrast:.1f}")
	return {"lightness": adjusted(lightness, offset, contrast).astype(np.float32), "tint": tint, "keys": keys, "area": area}


@dataclass
class Donor:
	"""One sett of the diagonal cut: its tone, its tint, and its pixels' offsets from its middle and their lightness
	about its tone."""

	tone: float
	kind: int
	offsets: np.ndarray
	detail: np.ndarray


@dataclass
class DiagonalArt:
	"""The diagonal cut's cells, each pixel's lightness about its sett's tone, and per sett key its tone and tint over
	every cell that lays it, so a sett split by a tile edge keeps one tone in both sprites. Setts no cell lays borrow a
	donor's, picked by key."""

	cut: dict[str, np.ndarray]
	detail: np.ndarray
	tones: dict[int, tuple[float, int]]
	donors: list[Donor]


@cache
def diagonal_art() -> DiagonalArt:
	path = ART / DIAGONAL_CUT
	if not path.exists():
		raise SystemExit(f"no {path}: pick a pull of guide_diagonal.png and cut it with cut --diagonal")
	with np.load(path) as stored:
		cut = {name: stored[name] for name in stored.files}
	detail = np.zeros(cut["lightness"].shape)
	sums: dict[int, list[float]] = {}
	kinds: dict[int, int] = {}
	donors = []
	for number in range(len(cut["keys"])):
		area, keys = cut["area"][number], cut["keys"][number]
		for key in np.unique(keys[area]):
			pixels = area & (keys == key)
			values = cut["lightness"][number][pixels]
			detail[number][pixels] = values - values.mean()
			total = sums.setdefault(int(key), [0.0, 0])
			total[0] += float(values.sum())
			total[1] += len(values)
			tinted = cut["tint"][number][pixels]
			if tinted.any() and int(key) not in kinds:
				kinds[int(key)] = int(tinted[tinted > 0][0])
			if pixels.sum() >= TINT_PIXELS:
				where = np.argwhere(pixels).astype(float)
				donors.append(Donor(float(values.mean()), int(tinted.max()), where - where.mean(0), detail[number][pixels]))
	tones = {key: (total / count, kinds.get(key, 0)) for key, (total, count) in sums.items()}
	return DiagonalArt(cut, detail, tones, donors)


DONOR_SEED = 31


def art_painted(layout: SpecLayout, seed: int) -> np.ndarray:
	"""@p layout's sprite with its pieces' setts drawn from the diagonal cut. A pixel that a cut cell lays with the same
	sett keeps that cell's lightness and tint. Each sett takes its tone over all cells. A sett no cell lays, or its
	pixels no cell lays, borrows a donor sett's. A sett is tinted only when the sprite shows TINT_PIXELS of it. Arc
	lines follow the sprite's own layout, as on the straights."""
	art = diagonal_art()
	piece = layout.area & (layout.tracks >= 0)
	keys = sett_keys(layout.ids, layout.tracks)
	detail = np.zeros(piece.shape)
	tint = np.zeros(piece.shape, np.int8)
	tone = np.zeros(piece.shape)
	matched = np.zeros(piece.shape, bool)
	rows, columns = layout.places
	for number in range(len(art.cut["keys"])):
		same = piece & ~matched & art.cut["area"][number][rows, columns] & (art.cut["keys"][number][rows, columns] == keys)
		detail[same] = art.detail[number][rows, columns][same]
		tint[same] = art.cut["tint"][number][rows, columns][same]
		matched |= same
	# A sprite with two runs of one pair, such as a pair cap, can lay one key twice, as two setts.
	for key, track in np.unique(np.stack([keys[piece], layout.tracks[piece]], 1), axis=0):
		pixels = piece & (keys == key) & (layout.tracks == track)
		donor = art.donors[int(hash_of(np.array([key]), DONOR_SEED)[0]) % len(art.donors)]
		tone_of, kind = art.tones.get(int(key), (donor.tone, donor.kind))
		tone[pixels] = tone_of
		loose = pixels & ~matched
		if pixels.sum() < TINT_PIXELS:
			tint[pixels] = 0
		elif loose.any():
			tint[loose] = kind
		if not loose.any():
			continue
		where = np.argwhere(pixels).astype(float)
		middle = where.mean(0)
		for row, column in np.argwhere(loose):
			nearest = (((donor.offsets - (np.array([row, column]) - middle)) * (2, 1)) ** 2).sum(1).argmin()
			detail[row, column] = donor.detail[nearest]
	arc_line = joints_of(layout.ids // (100 * ARC_EVERY), layout.area)
	lightness = tone + detail - ARC_DROP * arc_line
	painting = layout.pixels.copy()
	painting[piece] = cut_indices(lightness, tint, seed)[piece]
	return painting


def command_cut_diagonal() -> None:
	"""sprites_diagonal.npz from picked_diagonal.png, and sprites_diagonal.png, the guide cells drawn from it, to look at."""
	picture_image = Image.open(ART / "picked_diagonal.png").convert("RGB").resize(SHEET_SIZE, Image.Resampling.LANCZOS)
	picture = np.array(picture_image).astype(float)
	guide = np.array(Image.open(ART / "guide_diagonal.png").convert("RGB")).astype(float)
	np.savez_compressed(ART / DIAGONAL_CUT, **diagonal_guide_cuts(picture, guide))
	specs = {spec[0]: spec for spec in diagonal_specs()}
	cells = {name: cobble_one(specs[name]).pixels for name in DIAGONAL_GUIDE_CELLS}
	write_sheet(cells, ART / "sprites_diagonal.png")
	print(ART / DIAGONAL_CUT, ART / "sprites_diagonal.png")


def cobble_worker(index: int) -> DiagCobbled:
	return cobble_one(diagonal_specs()[index])


def diagonal_cobbled() -> list[DiagCobbled]:
	"""Every spec cobbled, on a fork pool as light_sprites builds road_lights.grf."""
	count = len(diagonal_specs())
	workers = max(1, min(8, (os.cpu_count() or 1) - int(os.getloadavg()[0])))
	with ProcessPoolExecutor(workers, mp_context=multiprocessing.get_context("fork")) as pool:
		return list(pool.map(cobble_worker, range(count)))


def feather_overlay(cobbled: DiagCobbled, others: list[DiagCobbled], depth: np.ndarray) -> np.ndarray:
	"""The asphalt patches on @p cobbled's setts by a zone edge @p depth away: whole setts, each with a chance falling
	from 1 at the edge to 0 FEATHER_DEPTH in, painted with the paved sprite's own asphalt, its lane dash pixels in
	asphalt greys. A sett that one of @p others, sprites drawn at the same end, lays differently or covers with kerb
	stays cobbles."""
	area, ids = cobbled.area, cobbled.ids
	split = np.zeros(area.shape, bool)
	near_edge = area & (depth < FEATHER_DEPTH)
	for other in others:
		differs = (other.area & (other.ids != ids)) | ~other.area
		split |= np.isin(ids, ids[near_edge & differs])
	_unique, sett_of = np.unique(np.where(area, ids, -1), return_inverse=True)
	sett_of = sett_of.reshape(ids.shape)
	sett_depth = np.bincount(sett_of.ravel(), np.where(area, depth, 0).ravel()) / np.maximum(np.bincount(sett_of.ravel()), 1)
	chance = np.clip(1 - sett_depth / FEATHER_DEPTH, 0, 1)[sett_of]
	roll = (hash_of(ids, FEATHER_SEED) % 1000) / 1000
	mask = area & (roll < chance) & ~split
	asphalt = cobbled.paved.copy()
	dash = np.isin(asphalt, DASH_SLOTS)
	rows, columns = np.indices(asphalt.shape)
	fill_slots = np.array(DASH_FILL)[hash_of(rows * 97 + columns, FEATHER_SEED) % len(DASH_FILL)]
	asphalt[dash] = fill_slots[dash]
	return np.where(mask, asphalt, CLEAR).astype(np.uint8)


def edge_depth(edge: int) -> np.ndarray:
	"""Each pixel's distance in from tile edge @p edge, in tile units."""
	x, y = tile_points(1)
	return (x, 16 - y, 16 - x, y)[edge]


def feather_items(cobbled: list[DiagCobbled]) -> list[Zoomed]:
	"""SPR_COBBLES_PIECE_FEATHERS: per track from TRACK_UPPER its first then second edge, on the piece running on there,
	where the piece across lies outside the zone; then per track and edge as the first block, the
	end spread into a straight, then the end spread into a V, where that tile lies outside. Each piece feather keeps to
	the setts every sprite with that end lays alike, so one serves them all."""
	by_name = {item.name: item for item in cobbled}

	def piece_feathers(base: Callable[[str, int], str], others: Callable[[str, int], list[str]]) -> list[np.ndarray]:
		feathers = []
		for track in TRACKS:
			for end in (0, 1):
				other_items = [by_name[name] for name in others(track, end)]
				feathers.append(feather_overlay(by_name[base(track, end)], other_items, edge_depth(PIECE_EDGES[track][end])))
		return feathers

	def run_others(track: str, end: int) -> list[str]:
		spread = ("diagonal", "straight") if end == 0 else ("straight", "diagonal")
		return [f"piece {track} {spread[0]} {spread[1]}", f"square end {track} {1 - end}", f"v end {track} {1 - end}",
			f"capped spread {track} {1 - end}", f"capped {track} {1 - end} diagonal",
			*(f"open {track} {1 - end} {far}" for far in OPEN_FARS)]

	def spread_base(track: str, end: int) -> str:
		ends = ("straight", "diagonal") if end == 0 else ("diagonal", "straight")
		return f"piece {track} {ends[0]} {ends[1]}"

	overlays = piece_feathers(lambda track, end: f"piece {track} diagonal diagonal", run_others)
	overlays += piece_feathers(spread_base, lambda track, end: [f"open {track} {1 - end} straight", f"capped spread {track} {1 - end}"])
	overlays += piece_feathers(lambda track, end: f"v end {track} {end}", lambda track, end: [f"open {track} {1 - end} v"])
	return [{1: cropped_or_clear((palette_image(pixels), -31, 0))} for pixels in overlays]


def cropped_or_clear(sprite: tuple[Image.Image, int, int]) -> tuple[Image.Image, int, int]:
	image, xoffs, yoffs = sprite
	box = image.getbbox()
	if box is None:
		return palette_image(np.zeros((1, 1), np.uint8)), 0, 0
	return image.crop(box), xoffs + box[0], yoffs + box[1]


def diagonal_items() -> list[Zoomed]:
	"""The cobbled diagonal sprites after the stock 61, normal zoom alone: diagonal_specs' order, then the feathers."""
	cobbled = diagonal_cobbled()
	items: list[Zoomed] = [{1: cropped_or_clear((palette_image(item.pixels), -31, 0))} for item in cobbled]
	return items + feather_items(cobbled)


def cobble_items() -> list[Zoomed]:
	"""cobbles.grf up to its cast block, in SPR_COBBLES_* order: grounds, border overlays, crosswalks, zebras, the
	no-trucks signs, then the plates for a light post, truck_sign.py cut for an X and a Y road, and the diagonal roads'
	cobbled sprites and their zone edge feathers (diagonal_items). light_sprites.py writes the grf, since the casts'
	cobbled twins come last and share its cast table."""
	signs = ROOT / "art/truck_sign"
	items = [*ground_items(), *border_items(), *crosswalk_items(), *zebra_items(), *load_signs(signs), *load_signs(signs, "plate")]
	return items + diagonal_items()


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	commands = parser.add_subparsers(dest="command", required=True)
	commands.add_parser("guide")
	commands.add_parser("guide-diagonal")
	draw = commands.add_parser("draw")
	draw.add_argument("count", type=int)
	draw.add_argument("--diagonal", action="store_true", help="redraw guide_diagonal.png")
	pick = commands.add_parser("pick")
	pick.add_argument("number", type=int)
	pick.add_argument("--diagonal", action="store_true", help="keep a pull of guide_diagonal.png")
	cut = commands.add_parser("cut")
	cut.add_argument("--diagonal", action="store_true", help="cut picked_diagonal.png into the diagonal roads' setts")
	commands.add_parser("figures")
	preview = commands.add_parser("preview")
	preview.add_argument("shots", type=Path)
	preview.add_argument("out", type=Path)
	preview.add_argument("--source", choices=("guide", "cut"), default="cut")
	args = parser.parse_args()
	if args.command == "guide":
		command_guide()
	elif args.command == "guide-diagonal":
		command_guide_diagonal()
	elif args.command == "draw":
		command_draw(args.count, args.diagonal)
	elif args.command == "pick":
		command_pick(args.number, args.diagonal)
	elif args.command == "cut" and args.diagonal:
		command_cut_diagonal()
	elif args.command == "cut":
		command_cut()
	elif args.command == "figures":
		command_figures()
	else:
		command_preview(args.shots, args.out, args.source)


if __name__ == "__main__":
	main()
