# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Cut the road set's junction ground from Gemini's pictures: OpenGFX's T and X junctions with the paint Gemini drew.

`uv run junction_sprites.py <option>` reads each art/road_junctions/<look>/gemini_picked.png that junction_mockup.py's
reference became, keeps only its paint in the junction middle over OpenGFX's own ground, and writes sprites.png,
sprites_2x.png, sprites_4x.png and preview_4x.png beside it, and roadset/src/junction_sprites.pnml for the option the
set ships. The crosswalks on the arms are no part of these: the engine draws them from road_lights.grf, cut here by
junction_crosswalks from the plain look's picture, so the engine can leave out one of two that touch. Plain paints no
middle. Its sprites are OpenGFX's own with the middle's lane dashes wiped, at normal zoom alone. Needs grfcodec and the
system OpenGFX.
"""
import argparse
import functools
import re
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
PALETTE_SOURCE = ROOT / "jgrpp/media/baseset/openttd/roadstops.png"
OGFX = Path("/usr/share/openttd/baseset/ogfx1_base.grf")
ART = ROOT / "art/road_junctions"
PNML = ROOT / "roadset/src/junction_sprites.pnml"

WHITE = 15

# Tile units. The road surface runs between the pavement strips.
ROAD_FROM, ROAD_TO = 3.0, 13.0
# Along the road, how deep a crosswalk is: an arm's road from the tile edge to the junction middle.
CROSSWALK_DEPTH = 3.0
# Across the road, where a crosswalk's bars may go. It keeps out Gemini's light kerb lines by the pavement corners.
CROSSWALK_ACROSS = (3.4, 12.6)

# Each junction's GetRoadSpriteOffset in replace order, with its arms.
JUNCTION_ARMS = [
	(2, ("ne", "nw", "se", "sw")),
	(3, ("nw", "se", "ne")),
	(4, ("nw", "sw", "ne")),
	(5, ("nw", "sw", "se")),
	(6, ("sw", "se", "ne")),
]
# OpenGFX's road grounds a flat junction is drawn from, by their straight Y road: paved for a town road, grass for a
# country road and, through the bare land palette, a barren one. Temperate has no snow or desert roads. road_lights.grf
# holds each ground's crosswalks in this order, as JUNCTION_GROUNDS in road_cmd.cpp counts them.
GROUNDS = {"paved": 1313, "grass": 1332}
JUNCTIONS = [(straight_y + offset, arms) for straight_y in GROUNDS.values() for offset, arms in JUNCTION_ARMS]
# Each arm's traffic axis and the tile edge it meets, in tile units.
ARMS = {"ne": ("x", 0.0), "sw": ("x", 16.0), "nw": ("y", 0.0), "se": ("y", 16.0)}
# The arms in DiagDirection order. road_lights.grf holds each junction's crosswalks in JUNCTIONS order, its arms in
# this order, as JunctionCrosswalkSprite in road_cmd.cpp counts them.
DIAG_ORDER = ("ne", "se", "sw", "nw")

Sprite = tuple[Image.Image, int, int]
Points = float | np.ndarray
Mask = bool | np.ndarray

ZOOMS = (1, 2, 4)
# Gemini's tile resampled to this many pixels a 1x pixel, which every zoom divides.
CANON = 8
# Gemini's 16:9 picture at 1K, the X junction's 64x31 sprite in it at REFERENCE_SCALE, its top left at REFERENCE_AT.
REFERENCE_SIZE = (1376, 768)
REFERENCE_SCALE = 20
REFERENCE_AT = (48, 74)

# DOS palette slots each kind of paint maps to: white and pale greys, and yellows.
PAINT_SLOTS = {
	"white": [12, 13, 14, 15],
	"yellow": [*range(63, 69)],
}
# The lemon yellows down to cream, for a paler yellow than Gemini's. The palette's pale oranges would turn it peach.
PALE_YELLOW_SLOTS = [*range(50, 53), *range(65, 70)]
ASPHALT_SLOTS = [*range(3, 10)]
# The DOS palette's grey ramp, which holds all of OpenGFX's asphalt and lane dashes. Paint keeps to it, since a country
# road's grass verge reaches raggedly into the road's band.
ROAD_GREYS = [*range(1, 16)]
# The share of a sprite pixel a paint must cover, lower at normal zoom so a thin line still keeps a pixel.
COVER = {1: 0.35, 2: 0.5, 4: 0.5}
# The zoom paint is cut at before scaling up. 4x paint is cut at 2x and doubled (user, 2026-10-20), so its pixels match
# OpenGFX's upscaled blocks at both zooms.
PAINT_ZOOM = {1: 1, 2: 2, 4: 2}
# How much of the ground's speckle the paint takes, so it greys and lightens with the asphalt under it.
GRAIN = 0.8
# The share of paint edge pixels worn off, from 2x up, since a normal zoom bar is a pixel wide.
WEAR = 0.08
# The grain's limit either way. OpenGFX darkens the asphalt by each kerb, which would grey a bar beside it.
GRAIN_LIMIT = 16.0
# The grain is each road pixel against the mean of the road in this many pixels round it at normal zoom.
GRAIN_SPAN = 5
STRAIGHT_ROADS = {"x": 1314, "y": 1313}


@dataclass(frozen=True)
class Cut:
	"""How one look cuts from a Gemini picture: the look whose picture it reads, its yellow, and a plateau's surface.

	A surface takes over the whole junction middle, mapped to its slots, where paint takes only the pixels Gemini
	painted.
	"""

	picture: str
	yellow_saturation: float = 1.0
	surface: tuple[int, ...] = ()


CUTS = {
	"plain": Cut("plain"),
	"boxed_x": Cut("boxed_x"),
	# Gemini's amber dithered with pale lemon by the grain, then pale lemon fading to cream.
	"boxed_x_pale": Cut("boxed_x", 0.65),
	"boxed_x_paler": Cut("boxed_x", 0.55),
	"lane_box": Cut("lane_box"),
	"plateau_red": Cut("plateau_red", surface=(*ASPHALT_SLOTS, *range(41, 47), *range(72, 80), 162, 163, 179, 180, 181)),
	"plateau_setts": Cut("plateau_setts", surface=(*ASPHALT_SLOTS, *range(10, 14), *range(18, 24))),
}


# The road tests take a point or arrays of points alike, hence & over and.
def in_middle(x: Points, y: Points) -> Mask:
	return (ROAD_FROM <= x) & (x < ROAD_TO) & (ROAD_FROM <= y) & (y < ROAD_TO)


def in_arm(x: Points, y: Points, arm: str) -> Mask:
	"""Whether a point lies on an arm's road between its tile edge and the junction middle."""
	axis, edge = ARMS[arm]
	along, across = (x, y) if axis == "x" else (y, x)
	near = along < ROAD_FROM if edge == 0 else along >= edge - ROAD_FROM
	return near & (ROAD_FROM <= across) & (across < ROAD_TO)


def on_road(x: Points, y: Points, arms: tuple[str, ...]) -> Mask:
	return np.logical_or.reduce([in_middle(x, y), *(in_arm(x, y, arm) for arm in arms)])


def across_crosswalk(across: Points) -> Mask:
	return (CROSSWALK_ACROSS[0] <= across) & (across < CROSSWALK_ACROSS[1])


def paintable(x: np.ndarray, y: np.ndarray, arms: tuple[str, ...], crosswalks: bool) -> np.ndarray:
	"""Where a junction's paint may go: the whole middle, and on each arm the crosswalk alone when @p crosswalks."""
	arm_paint = [in_arm(x, y, arm) & across_crosswalk(y if ARMS[arm][0] == "x" else x) for arm in arms if crosswalks]
	return np.logical_or.reduce([in_middle(x, y), *arm_paint])


def fill_shift_distance(shift: tuple[int, int]) -> float:
	"""The squared ground distance a sprite shift of (rows, columns) moves, half a unit a row and a quarter a column on each axis."""
	rows, columns = shift
	return rows * rows / 2 + columns * columns / 8


# Where a wiped lane dash pixel takes its asphalt from, nearest on the ground first. Each moves two rows or more, off the dash's line.
FILL_SHIFTS = sorted(((rows, columns) for rows in (-4, -2, 2, 4) for columns in (-4, -2, 0, 2, 4)), key=fill_shift_distance)
NEIGHBOURS = [(rows, columns) for rows in (-1, 0, 1) for columns in (-1, 0, 1) if rows or columns]


def lane_dashes(pixels: np.ndarray) -> list[np.ndarray]:
	"""Each lane dash of a ground sprite as a mask. A dash is a touching group of white pixels and the ring of pixels round it.

	OpenGFX lightens the asphalt round each dash, so wiping the white alone leaves a pale ghost of it.
	"""
	height, width = pixels.shape
	unseen = pixels == WHITE
	dashes = []
	for start in zip(*np.nonzero(unseen)):
		if not unseen[start]:
			continue
		dash = np.zeros(pixels.shape, bool)
		todo = [start]
		unseen[start] = False
		while todo:
			row, column = todo.pop()
			dash[row, column] = True
			for rows, columns in NEIGHBOURS:
				r, c = row + rows, column + columns
				if 0 <= r < height and 0 <= c < width and unseen[r, c]:
					unseen[r, c] = False
					todo.append((r, c))
		padded = np.pad(dash, 1)
		ring = np.logical_or.reduce([padded[1 + rows:1 + rows + height, 1 + columns:1 + columns + width] for rows, columns in NEIGHBOURS])
		dashes.append(dash | ring & (pixels != 0))
	return dashes


def clean_ground(sprite: Sprite, arms: tuple[str, ...], where: np.ndarray) -> Sprite:
	"""A copy of OpenGFX's junction with every lane dash that touches @p where, a mask of its pixels, wiped, ring and all.

	Each wiped pixel takes the colour of the nearest road pixel along FILL_SHIFTS on the junction's @p arms or middle that
	no dash touches, so the hole shows OpenGFX's own grain. The source depends on that pixel alone, so two cuts wiping the
	same pixel agree.
	"""
	image, xoffs, yoffs = sprite
	pixels = np.asarray(image)
	dashes = lane_dashes(pixels)
	near_dash = np.logical_or.reduce([np.zeros(pixels.shape, bool), *dashes])
	road = on_road(*tile_points(1), arms) & (pixels != 0) & ~near_dash
	holes = np.logical_or.reduce([np.zeros(pixels.shape, bool), *(dash for dash in dashes if (dash & where).any())])
	cleaned = pixels.copy()
	height, width = pixels.shape
	for row, column in zip(*np.nonzero(holes)):
		sources = ((row + rows, column + columns) for rows, columns in FILL_SHIFTS)
		source = next(((r, c) for r, c in sources if 0 <= r < height and 0 <= c < width and road[r, c]), None)
		if source is None:
			raise SystemExit(f"no asphalt near the lane dash pixel at row {row}, column {column} to fill it from")
		cleaned[row, column] = pixels[source]
	return Image.fromarray(cleaned, "P"), xoffs, yoffs


def arm_area(arms: tuple[str, ...]) -> np.ndarray:
	"""The normal zoom pixels of a flat ground sprite whose centre lies on one of @p arms, where crosswalks go."""
	xs, ys = tile_points(1)
	return np.logical_or.reduce([np.zeros(xs.shape, bool), *(in_arm(xs, ys, arm) for arm in arms)])


def middle_reach() -> np.ndarray:
	"""The normal zoom pixels of a flat ground sprite that reach into the junction middle at any zoom.

	A lane dash pixel just outside the middle at normal zoom covers part of it once scaled up to 4x.
	"""
	return in_middle(*tile_points(4)).reshape(31, 4, 64, 4).any((1, 3))


def palette_rgb() -> list[tuple[int, int, int]]:
	values = Image.open(PALETTE_SOURCE).getpalette()
	if values is None:
		raise SystemExit(f"{PALETTE_SOURCE} has no palette")
	return [(values[3 * i], values[3 * i + 1], values[3 * i + 2]) for i in range(256)]


def decode_ogfx(work: Path) -> dict[int, Sprite]:
	"""Each sprite of OpenGFX's base grf by number, cut from a grfcodec decode in @p work."""
	grf = work / OGFX.name
	grf.write_bytes(OGFX.read_bytes())
	subprocess.run(["grfcodec", "-d", grf.name], cwd=work, check=True, capture_output=True, timeout=120)
	nfo = (work / "sprites" / f"{OGFX.stem}.nfo").read_bytes().decode("latin-1")
	line = re.compile(r"^\s*(\d+) (\S+\.png) +8bpp +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+) +(-?\d+)", re.M)
	sheets: dict[str, Image.Image] = {}
	sprites = {}
	for match in line.finditer(nfo):
		number, sheet_name, *numbers = match.groups()
		x, y, w, h, xoffs, yoffs = (int(n) for n in numbers)
		sheet = sheets.setdefault(sheet_name, Image.open(work / sheet_name))
		sprites[int(number)] = (sheet.crop((x, y, x + w, y + h)), xoffs, yoffs)
	return sprites


def to_lab(rgb: np.ndarray) -> np.ndarray:
	linear = rgb / 255
	linear = np.where(linear > 0.04045, ((linear + 0.055) / 1.055) ** 2.4, linear / 12.92)
	xyz = linear @ np.array([[0.4124, 0.2126, 0.0193], [0.3576, 0.7152, 0.1192], [0.1805, 0.0722, 0.9505]])
	xyz /= np.array([0.9505, 1.0, 1.089])
	f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
	return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def nearest(colours: np.ndarray, palette: np.ndarray, slots: list[int]) -> np.ndarray:
	"""Palette index closest in Lab to each colour, from the given slots only."""
	choices = to_lab(palette[slots].astype(float))
	distance = ((to_lab(colours)[:, None, :] - choices[None, :, :]) ** 2).sum(2)
	return np.array(slots)[distance.argmin(1)]


@functools.cache
def ogfx_sprites() -> dict[int, Sprite]:
	with tempfile.TemporaryDirectory() as work:
		return decode_ogfx(Path(work))


def classify(rgb: np.ndarray) -> dict[str, np.ndarray]:
	"""Which of Gemini's pixels are white or yellow paint, the asphalt and pavement greys being none."""
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	low, high = rgb.min(2), rgb.max(2)
	# Gemini draws the pavement up to about 210 and the paint from about 230.
	white = (low > 218) & (high - low < 45)
	yellow = (r > 150) & (g > 0.55 * r) & (b < 0.6 * g) & (r - b > 90)
	return {"white": white, "yellow": yellow}


def paint_mask(picture: np.ndarray) -> np.ndarray:
	return np.logical_or.reduce(list(classify(picture).values()))


def register(picture: np.ndarray, reference: np.ndarray) -> tuple[int, int, int, int]:
	"""The box in Gemini's picture that holds the reference's tile, found by where its paint best overlaps the guides.

	Gemini keeps the layout but can move or scale the tile a little and can add road round it, so the paint is the
	only part to trust.
	"""
	left, top = REFERENCE_AT
	width, height = 64 * REFERENCE_SCALE, 31 * REFERENCE_SCALE
	step = 4
	target = paint_mask(reference)[top:top + height, left:left + width]
	# As 8-bit, since Pillow resizes a 1-bit image by nearest neighbour whatever filter it is given.
	target_small = np.asarray(Image.fromarray(target.astype(np.uint8) * 255).resize((width // step, height // step), Image.Resampling.BOX), float) / 255
	painted = Image.fromarray(paint_mask(picture).astype(np.uint8) * 255)

	def score(box: tuple[int, int, int, int]) -> float:
		crop = np.asarray(painted.crop(box).resize(target_small.shape[::-1], Image.Resampling.BOX), float) / 255
		return (crop * target_small).sum() / np.sqrt((crop * crop).sum() * (target_small * target_small).sum() + 1e-9)

	def box_of(scale: float, dx: int, dy: int) -> tuple[int, int, int, int]:
		w, h = round(width * scale), round(height * scale)
		cx, cy = left + width / 2 + dx, top + height / 2 + dy
		return round(cx - w / 2), round(cy - h / 2), round(cx - w / 2) + w, round(cy - h / 2) + h

	candidates = [(scale, dx, dy) for scale in np.arange(0.95, 1.051, 0.01) for dx in range(-24, 25, 3) for dy in range(-24, 25, 3)]
	scale, dx, dy = max(candidates, key=lambda c: score(box_of(*c)))
	finer = [(s, x, y) for s in (scale - 0.005, scale, scale + 0.005) for x in range(dx - 2, dx + 3) for y in range(dy - 2, dy + 3)]
	best = max(finer, key=lambda c: score(box_of(*c)))
	best_score = score(box_of(*best))
	_, best_dx, best_dy = best
	if best_score < 0.5 or max(abs(best_dx), abs(best_dy)) >= 24 or not 0.955 <= best[0] <= 1.045:
		raise SystemExit(f"Gemini's tile moved or rescaled past the search (scale {best[0]:.3f}, shift {best_dx}, {best_dy}, "
			f"overlap {best_score:.2f}): pick another picture")
	return box_of(*best)


@functools.cache
def canonical_tile(look: str) -> np.ndarray:
	"""Gemini's X junction resampled to CANON pixels a 1x sprite pixel."""
	picture = Image.open(ART / look / "gemini_picked.png").convert("RGB")
	reference = Image.open(ART / look / "reference.png").convert("RGB")
	if picture.size != reference.size:
		picture = picture.resize(reference.size, Image.Resampling.LANCZOS)
	box = register(np.asarray(picture).astype(float), np.asarray(reference).astype(float))
	print(f"{look}: tile at {box}")
	return np.asarray(picture.crop(box).resize((64 * CANON, 31 * CANON), Image.Resampling.BOX)).astype(float)


def stem_overrun(x: Points, y: Points, arms: tuple[str, ...]) -> Mask:
	"""Whether a point lies on a T's side road centre line past the through road's centre, toward the missing arm.

	A lane guide drawn on the X runs on there, where a T has no road to guide into.
	"""
	missing = [arm for arm in ARMS if arm not in arms]
	if not missing:
		return np.zeros_like(x, bool)
	axis, edge = ARMS[missing[0]]
	along, across = (x, y) if axis == "x" else (y, x)
	low, high = (8.6, 12.4) if edge else (3.6, 7.4)
	return (low < along) & (along < high) & (abs(across - 8) < 0.7)


def tile_points(zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""The tile point x and y of each pixel centre of a flat ground sprite at @p zoom, offset (-31 * zoom, 0)."""
	width, height = 64 * zoom, 31 * zoom
	columns, rows = np.meshgrid((np.arange(width) + 0.5) / zoom - 0.5, (np.arange(height) + 0.5) / zoom - 0.5)
	s = rows + 1
	d = (columns - 31.5) / 2
	return (s - d) / 2, (s + d) / 2


def scaled(pixels: np.ndarray, factor: int) -> np.ndarray:
	return np.repeat(np.repeat(pixels, factor, 0), factor, 1)


def ground_grain(base: np.ndarray, road: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""Each asphalt pixel's lightness at normal zoom against the asphalt round it: the speckle of OpenGFX's road.

	Lane dashes count as no asphalt, so a crossing over them takes no light blot.
	"""
	asphalt_pixels = road & np.isin(base, ROAD_GREYS) & (base != WHITE)
	luma = palette[base].mean(2)
	pad = GRAIN_SPAN // 2

	def box_sum(values: np.ndarray) -> np.ndarray:
		windows = np.lib.stride_tricks.sliding_window_view(np.pad(values, pad), (GRAIN_SPAN, GRAIN_SPAN))
		return windows.sum((2, 3))

	weight = asphalt_pixels.astype(float)
	mean = box_sum(luma * weight) / np.maximum(box_sum(weight), 1)
	return np.where(asphalt_pixels, np.clip(luma - mean, -GRAIN_LIMIT, GRAIN_LIMIT), 0.0)


def scatter(shape: tuple[int, ...]) -> np.ndarray:
	"""A fixed value from 0 to 1 for each pixel, hashed from its place, so every cut wears the same pixels."""
	rows, columns = np.indices(shape, np.uint64)
	hashed = (rows * np.uint64(73856093)) ^ (columns * np.uint64(19349663))
	hashed = (hashed * np.uint64(2654435761)) % np.uint64(1 << 32)
	return hashed / float(1 << 32)


def edge_of(mask: np.ndarray) -> np.ndarray:
	"""The pixels of @p mask with a side neighbour outside it."""
	padded = np.pad(mask, 1)
	inner = padded[:-2, 1:-1] & padded[2:, 1:-1] & padded[1:-1, :-2] & padded[1:-1, 2:]
	return mask & ~inner


def desaturated(colours: np.ndarray, share: float) -> np.ndarray:
	"""Colours with their HSV saturation scaled by @p share, keeping hue and value."""
	value = colours.max(-1, keepdims=True)
	return value - (value - colours) * share


def apply_paint(
	indices: np.ndarray, canon: np.ndarray, zoom: int, palette: np.ndarray, allowed: np.ndarray, grain: np.ndarray, cut: Cut,
) -> None:
	"""Writes Gemini's paint into @p indices wherever it covers enough of an allowed pixel, speckled by the ground's grain.

	Args:
		indices: A palette sprite at @p zoom, changed in place.
		canon: Gemini's tile at CANON pixels a 1x pixel.
		zoom: 1, 2 or 4 sprite pixels a 1x pixel.
		palette: The DOS palette as a 256x3 array.
		allowed: The pixels paint may go on.
		grain: The ground's grain at @p zoom, added to each paint colour before it maps to the palette.
		cut: The look's cut, for its yellow.
	"""
	block = CANON // zoom
	height, width = indices.shape
	shaped = canon.reshape(height, block, width, block, 3)
	classes = classify(canon)
	cover = {name: mask.reshape(height, block, width, block).mean((1, 3)) for name, mask in classes.items()}
	names = list(PAINT_SLOTS)
	stacked = np.stack([cover[name] for name in names])
	best = stacked.argmax(0)
	painted = allowed & (stacked.max(0) >= COVER[zoom])
	if zoom > 1:
		painted &= ~(edge_of(painted) & (scatter(painted.shape) < WEAR))
	for n, name in enumerate(names):
		mine = painted & (best == n)
		if not mine.any():
			continue
		weights = classes[name].reshape(height, block, width, block)[..., None]
		colour = (shaped * weights).sum((1, 3)) / np.maximum(weights.sum((1, 3)), 1)
		slots = PAINT_SLOTS[name]
		if name == "yellow" and cut.yellow_saturation < 1:
			colour = desaturated(colour, cut.yellow_saturation)
			slots = PALE_YELLOW_SLOTS
		speckled = np.clip(colour[mine] + GRAIN * grain[mine][:, None], 0, 255)
		indices[mine] = nearest(speckled, palette, slots)


def cut_sprite(
	canon: np.ndarray, ground: Sprite, arms: tuple[str, ...], zoom: int, palette: np.ndarray, look: str, crosswalks: bool,
) -> Image.Image:
	"""One junction at @p zoom: the cleaned OpenGFX ground scaled up, with Gemini's paint wherever it covers enough road.

	Paint is cut at PAINT_ZOOM and scaled up from there, like the ground.

	Args:
		canon: Gemini's X junction at CANON pixels a 1x pixel.
		ground: OpenGFX's sprite, its lane dashes wiped where paint goes.
		arms: The junction's arms, so a T keeps no paint on its missing arm's pavement.
		zoom: 1, 2 or 4 sprite pixels a 1x pixel.
		palette: The DOS palette as a 256x3 array.
		look: The look's name. A plateau's surface covers the middle. A lane box's T loses the side road's guide past the middle.
		crosswalks: Whether the arms take Gemini's crosswalks, else only the middle takes paint.

	Returns:
		The palette sprite, 64 * zoom by 31 * zoom.
	"""
	cut = CUTS[look]
	paint_zoom = PAINT_ZOOM[zoom]
	base = np.asarray(ground[0])
	grain = scaled(ground_grain(base, on_road(*tile_points(1), arms), palette), paint_zoom)
	indices = scaled(base, paint_zoom)
	xs, ys = tile_points(paint_zoom)
	road = paintable(xs, ys, arms, crosswalks) & np.isin(indices, ROAD_GREYS)
	if cut.picture == "lane_box":
		road &= ~stem_overrun(xs, ys, arms)
	if not cut.surface:
		apply_paint(indices, canon, paint_zoom, palette, road, grain, cut)
		return Image.fromarray(scaled(indices, zoom // paint_zoom), "P")
	# A plateau's lit ramp is as light as paint, so the middle is all surface and only the crosswalks take paint.
	middle = road & in_middle(xs, ys)
	apply_paint(indices, canon, paint_zoom, palette, road & ~middle, grain, cut)
	height, width = indices.shape
	block = CANON // paint_zoom
	mean = canon.reshape(height, block, width, block, 3).mean((1, 3))
	speckled = np.clip(mean[middle] + GRAIN * grain[middle][:, None], 0, 255)
	indices[middle] = nearest(speckled, palette, list(cut.surface))
	return Image.fromarray(scaled(indices, zoom // paint_zoom), "P")


def crosswalk_overlay(axis: str, near: float, zoom: int, ground: str, look: str = "plain") -> Image.Image:
	"""A look's Gemini zebra crossing moved to span 3 units from @p near along a straight road on @p axis, alone.

	For a ground overlay such as a lit crossing's: a palette sprite of 64 * zoom by 31 * zoom at offset (-31 * zoom, 0),
	clear but for the bars, with the DOS palette. It takes the bars of the X junction's north arm on that axis, on the
	asphalt of OpenGFX's straight road of @p ground on that axis and speckled by its grain, as the junction paint is.
	@p near * CANON must be whole.
	"""
	cut = CUTS[look]
	canon = canonical_tile(cut.picture)
	steps = round(near * CANON)
	# Moving a ground point along x shifts it 2 pixels left and 1 down a unit, along y 2 right and 1 down.
	dx, dy = (-2 * steps, steps) if axis == "x" else (2 * steps, steps)
	moved = np.zeros_like(canon)
	height, width = canon.shape[:2]
	moved[max(dy, 0):height + min(dy, 0), max(dx, 0):width + min(dx, 0)] = canon[max(-dy, 0):height - max(dy, 0), max(-dx, 0):width - max(dx, 0)]
	paint_zoom = PAINT_ZOOM[zoom]
	xs, ys = tile_points(paint_zoom)
	along, across = (xs, ys) if axis == "x" else (ys, xs)
	straight_y = GROUNDS[ground]
	straight = np.asarray(ogfx_sprites()[straight_y + 1 if axis == "x" else straight_y][0])
	asphalt = np.isin(scaled(straight, paint_zoom), ROAD_GREYS)
	band = (along >= near) & (along < near + CROSSWALK_DEPTH) & across_crosswalk(across) & asphalt
	palette = palette_rgb()
	palette_array = np.array(palette)
	arms = tuple(arm for arm, (arm_axis, _) in ARMS.items() if arm_axis == axis)
	grain = scaled(ground_grain(straight, on_road(*tile_points(1), arms), palette_array), paint_zoom)
	indices = np.zeros(xs.shape, np.uint8)
	apply_paint(indices, moved, paint_zoom, palette_array, band, grain, cut)
	image = Image.fromarray(scaled(indices, zoom // paint_zoom), "P")
	image.putpalette([value for colour in palette for value in colour])
	return image


def check_offset(ogfx: dict[int, Sprite], number: int) -> None:
	if ogfx[number][1:] != (-31, 0):
		raise SystemExit(f"OpenGFX sprite {number} sits at {ogfx[number][1:]}, where tile_points and the sheets assume (-31, 0)")


def plain_sprites(ogfx: dict[int, Sprite]) -> list[Image.Image]:
	"""OpenGFX's paved and grass junctions with the lane dashes wiped from the middle the crosswalks bound, at normal zoom alone.

	The game scales them up as it does every other OpenGFX road, so they match their neighbours at 2x and 4x.
	"""
	sprites = []
	for number, arms in JUNCTIONS:
		check_offset(ogfx, number)
		sprites.append(clean_ground(ogfx[number], arms, middle_reach())[0])
	return sprites


def look_sprites(look: str, ogfx: dict[int, Sprite], palette: np.ndarray) -> dict[int, list[Image.Image]]:
	"""Each zoom's junction sprites cut from the look's picked picture of the X: its middle paint, no crosswalks.

	The arms keep OpenGFX's lane dashes, which the engine's crosswalks wipe where they are drawn.
	"""
	canon = canonical_tile(CUTS[look].picture)
	out: dict[int, list[Image.Image]] = {zoom: [] for zoom in ZOOMS}
	for number, arms in JUNCTIONS:
		check_offset(ogfx, number)
		ground = clean_ground(ogfx[number], arms, middle_reach())
		for zoom in ZOOMS:
			out[zoom].append(cut_sprite(canon, ground, arms, zoom, palette, look, False))
	return out


# One crosswalk overlay: the palette image, its xoffs and yoffs.
Overlay = tuple[Image.Image, int, int]


@functools.cache
def junction_crosswalks(zoom: int) -> tuple[tuple[int, str, Overlay], ...]:
	"""Every junction's crosswalk on each of its arms at @p zoom, alone on a clear sprite, in road_lights.grf's order.

	Each is the plain look's Gemini zebra as the junction's whole cut puts it there. The ground's lane dashes under it
	are wiped and the paint is grained by that junction's own OpenGFX ground, so the X and each T get their own. None
	reaches into the middle, which is the look's. The whole cut wipes every dash the middle's wipe takes too, so drawn
	over the plain look's sprite the crosswalks give back the whole cut on every pixel, which it checks. Each entry is the
	OpenGFX sprite, the arm and the overlay.
	"""
	ogfx = ogfx_sprites()
	palette = np.array(palette_rgb())
	canon = canonical_tile(CUTS["plain"].picture)
	normal_points = tile_points(1)
	xs, ys = tile_points(zoom)
	result = []
	for number, arms in JUNCTIONS:
		check_offset(ogfx, number)
		ground_whole = clean_ground(ogfx[number], arms, arm_area(arms) | middle_reach())
		whole = np.asarray(cut_sprite(canon, ground_whole, arms, zoom, palette, "plain", True))
		original = scaled(np.asarray(ogfx[number][0]), zoom)
		plain = scaled(np.asarray(clean_ground(ogfx[number], arms, middle_reach())[0]), zoom)
		middle = in_middle(xs, ys)
		# Against both grounds the engine draws them over, since a bar on a wiped dash pixel can match OpenGFX's white.
		changed = ((whole != original) | (whole != plain)) & ~middle
		# A wiped dash is a normal zoom pixel, which at 2x and 4x can reach past the arm's edge.
		regions = {arm: in_arm(xs, ys, arm) | scaled(in_arm(*normal_points, arm), zoom) & ~middle for arm in arms}
		if (np.sum(list(regions.values()), 0)[changed] != 1).any():
			raise SystemExit(f"sprite {number} at {zoom}x changes pixels outside its arms, or in two at once")
		for arm in (arm for arm in DIAG_ORDER if arm in arms):
			pixels = np.where(changed & regions[arm], whole, 0).astype(np.uint8)
			image = Image.fromarray(pixels, "P")
			box = image.getbbox()
			if box is None:
				raise SystemExit(f"sprite {number} has no crosswalk on its {arm} arm at {zoom}x")
			result.append((number, arm, (image.crop(box), -31 * zoom + box[0], box[1])))
		if (np.where(changed, whole, plain) != whole).any():
			raise SystemExit(f"sprite {number}'s crosswalks at {zoom}x do not give back its whole cut over the plain look")
	return tuple(result)


def sheet_name(zoom: int) -> str:
	return "sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"


def write_sheet(look: str, zoom: int, sprites: list[Image.Image], palette: list[int]) -> list[str]:
	"""Saves a look's sheet at one zoom and returns its sprite lines, offsets scaled to the zoom."""
	gap = 4
	width = sum(s.width for s in sprites) + gap * (len(sprites) + 1)
	height = max(s.height for s in sprites) + 2 * gap
	sheet = Image.new("P", (width, height), 0)
	sheet.putpalette(palette)
	lines = []
	x = gap
	for image in sprites:
		sheet.paste(image, (x, gap))
		lines.append(f"\t[{x}, {gap}, {image.width}, {image.height}, {-31 * zoom}, 0]")
		x += image.width + gap
	sheet.save(ART / look / sheet_name(zoom))
	return lines


def write_pnml(look: str, lines: dict[int, list[str]]) -> None:
	"""Writes the shipped look's replacements, one block a ground, with alternative sprites for each zoom past normal it has."""
	header = f"// Written by tools/roadset/junction_sprites.py {look}, rerun it instead of editing.\n"

	def path(zoom: int) -> Path:
		return Path("..") / (ART / look / sheet_name(zoom)).relative_to(ROOT)

	count = len(JUNCTION_ARMS)
	blocks = []
	for n, (ground, straight_y) in enumerate(GROUNDS.items()):
		block = f"{ground}_junctions"
		first = straight_y + JUNCTION_ARMS[0][0]
		body = "\n".join(lines[1][n * count:(n + 1) * count])
		blocks.append(f'replace {block}({first}, "{path(1)}") {{\n{body}\n}}\n')
		for zoom in (zoom for zoom in ZOOMS[1:] if zoom in lines):
			body = "\n".join(lines[zoom][n * count:(n + 1) * count])
			blocks.append(
				f'alternative_sprites({block}, ZOOM_LEVEL_IN_{zoom}X, BIT_DEPTH_8BPP, "{path(zoom)}") {{\n{body}\n}}\n'
			)
	PNML.write_text(header + "".join(blocks))


# A street patch for the preview: roads by tile, (x, y) from the top corner, giving every T and the X.
PREVIEW_ROADS = (
	{(x, 1) for x in range(7)} | {(x, 5) for x in range(1, 7)} | {(1, y) for y in range(7)}
	| {(4, y) for y in range(1, 6)} | {(6, y) for y in range(3, 7)}
)
GRASS = 3981


def road_sprite(tile: tuple[int, int], roads: set[tuple[int, int]], straight_y: int) -> int:
	"""@p straight_y + GetRoadSpriteOffset for a flat tile, with RoadBits NW 1, SW 2, SE 4, NE 8."""
	x, y = tile
	bits = (
		((x, y - 1) in roads) * 1 | ((x + 1, y) in roads) * 2
		| ((x, y + 1) in roads) * 4 | ((x - 1, y) in roads) * 8
	)
	offsets = [0, 18, 17, 7, 16, 0, 10, 5, 15, 8, 1, 4, 9, 3, 6, 2]
	return straight_y + offsets[bits]


def preview(look: str, sprites: list[Image.Image], ogfx: dict[int, Sprite], palette: list[int]) -> None:
	"""The street patch on each ground, side by side, as the game draws it at 4x zoom: the look's 4x junctions among
	OpenGFX's tiles scaled up, and the engine's crosswalks on every arm, since no two junctions in the patch touch.
	"""
	zoom = 4
	ours = {number: sprite for (number, _), sprite in zip(JUNCTIONS, sprites)}
	crosswalks: dict[int, list[Overlay]] = {}
	for number, _, overlay in junction_crosswalks(zoom):
		crosswalks.setdefault(number, []).append(overlay)
	patch_width = (7 * 64 + 16) * zoom
	canvas = Image.new("P", (patch_width * len(GROUNDS), (7 * 32 + 16) * zoom), 0)
	canvas.putpalette(palette)
	for n, straight_y in enumerate(GROUNDS.values()):
		origin = (patch_width * n + patch_width // 2, 8 * zoom)
		for x in range(7):
			for y in range(7):
				number = road_sprite((x, y), PREVIEW_ROADS, straight_y) if (x, y) in PREVIEW_ROADS else GRASS
				image, xoffs, yoffs = ogfx[number]
				image = ours.get(number) or image.resize((image.width * zoom, image.height * zoom), Image.Resampling.NEAREST)
				top = (origin[0] + 32 * (y - x) * zoom, origin[1] + 16 * (x + y) * zoom)
				layers = [(image, xoffs * zoom, yoffs * zoom), *crosswalks.get(number, [])]
				for layer, layer_x, layer_y in layers:
					canvas.paste(layer, (top[0] + layer_x, top[1] + layer_y), layer.point(lambda i: 255 if i else 0, "1"))
	canvas.convert("RGB").save(ART / look / "preview_4x.png")


def main() -> None:
	looks = [name for name, cut in CUTS.items() if (ART / cut.picture / "gemini_picked.png").exists()]
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("option", choices=looks, help="the look the roads set ships")
	args = parser.parse_args()
	palette = palette_rgb()
	flat_palette = [value for colour in palette for value in colour]
	palette_array = np.array(palette)
	ogfx = ogfx_sprites()
	for look in looks:
		(ART / look).mkdir(exist_ok=True)
		sprites = {1: plain_sprites(ogfx)} if look == "plain" else look_sprites(look, ogfx, palette_array)
		lines = {zoom: write_sheet(look, zoom, images, flat_palette) for zoom, images in sprites.items()}
		previewed = sprites.get(4) or [image.resize((image.width * 4, image.height * 4), Image.Resampling.NEAREST) for image in sprites[1]]
		preview(look, previewed, ogfx, flat_palette)
		if look == args.option:
			write_pnml(look, lines)


if __name__ == "__main__":
	main()
