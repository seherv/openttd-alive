# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts the restaurant's plain and drawing terrace tiles: `INDSETS_WORK=<dir> uv run terrace_sprites.py [plain] [open] [out]`.

Reads art/store_restaurant_village/terrace_plain_picked.png, a redraw of the stores.py plain terrace scene, and
terrace_open_picked.png, a refine of a REFINE_BOX crop of it that opens the parasols (`terrace_sprites.py refine <n>
[seedream]` asks for candidates). Writes store_restaurant_terrace_sprites.png beside the restaurant's sheet: cell 0
folded parasols, cell 1 open ones, both in sprite 1's box. Both keep sprite 1's building pixels and deck colours, and the
drawing tile is the plain one with only the refine's canopies, planters and lights on top, so the swap in game moves no
chair (docs/design/restaurant-attractions.md). The light string's wire, posts and bulbs and the planters' flowers are
too thin for the cut's median, so fine_parts takes them from the full-size refine by their share of each pixel. To try
candidates outside the art folder, pass the pictures and an out folder.
"""
import dataclasses
import sys
from collections.abc import Callable
from pathlib import Path

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view
from PIL import Image, ImageFilter

import gemini_api
import page
import stores
from art_sprites import PALETTE_SHEET, SLOTS
from gemini_cut import (
	GROUND_H, building_cells, compose, dehalo, fit_grid, grain, grow, nearest, opengfx_tiles, save, sheet_image, smooth, to_lab,
)
import mockup_kit
from mockup_kit import CROP, at, corner
from quarter_tiles import REACH, bluish, register, sample, touching

# Importing quarter_tiles swaps the kit's projection for its own canvases' origin, while the stores scenes need the kit's.
mockup_kit.at = at

ART = Path(__file__).resolve().parent.parent.parent / "art" / "store_restaurant_village"
TILE = (2, 1)
# Sprite 1's wall, window, gable and roof slots, which the deck never uses.
BUILDING_SLOTS = (31, 37, 38, 58, 59, 73, 74, 162, 196)
# The roof slots among them, which no parasol reaches.
ROOF_SLOTS = (73, 74, 162)
# Sprite 1's lit window slot.
WINDOW_SLOTS = (196,)
# How far apart in Lab a pixel of the two pictures must be to count as dressing the refine added.
CHANGED_LAB = 25
# How far past the guide's canopies, planters, posts and lights a canopy may change pixels.
DRESSING_REACH = 3
# Sprite 1's deck and railing slots, which both tiles keep so the terrace reads as today's.
DECK_SLOTS = (33, 34, 57, 108, 109, 110, 111)
# Where jgrpp's peep_walker.cpp seats restaurant guests on this tile, in tile units (RESTAURANT_TERRACE_SEATS).
SEATS = ((10, 9), (6, 11), (6, 8), (10, 6), (3, 11), (7, 10))
# A bulb is a yellow speck narrower than this many picture pixels, and lights a cell pixel covering this share of it.
BULB_SIZE = 25
BULB = (252, 232, 120)
BULB_SHARE = 0.12
# How far in picture pixels a yellow speck must stand from a canopy to be a bulb or flower, not the canopy's rim.
CANOPY_CLEAR = 9
# A yellow speck this close to a pink flower, in picture pixels, is a flower too.
FLOWER_REACH = 41
# Share of a cell pixel's block the planters' flowers must cover to show.
FLOWER_SHARE = 0.2
# The wire is a dark line thinner than this many picture pixels, within this reach of a bulb.
WIRE_THICK = 9
WIRE_REACH = 61
# Least share of a block that the wire's one pixel line runs through. The picture's wire is about 3 of 16 pixels.
WIRE_SHARE = 0.05
WIRE = (24, 24, 24)
# A light post is a brown stripe narrower than POST_WIDTH and taller than POST_HEIGHT picture pixels.
POST_WIDTH = 19
POST_HEIGHT = 49
POST_SHARE = 0.2
# Longest run of rows a flower or bulb drawn across a post can hide, filled back as post.
POST_GAP = 3
# Fewest pixels a separate piece of the sprite needs, below which it is a speck the cut left.
SPECK = 4


Grids = tuple[tuple[float, float], tuple[float, float]]


def cut_tile(picture: Path | Image.Image, height: int, grids: Grids | None = None) -> tuple[np.ndarray, np.ndarray, Grids]:
	"""The terrace tile's cell from a picture. Seedream rescales and shifts a scene, so the tile is registered as a
	piece, the way quarter_tiles cuts its houses.

	Args:
		picture: A redraw of the plain terrace scene as a file, or a picture laid over one when grids is given.
		height: Sprite 1's cell height.
		grids: The sampling grid of the picture this one refines, which fits it too.

	Returns:
		The cell in palette indices, the cell in cleaned RGB, and the grid that fits the picture to the guide.
	"""
	palette = np.array(Image.open(PALETTE_SHEET).getpalette()[:768]).reshape(256, 3)
	size = (CROP[3] - CROP[1], CROP[2] - CROP[0])
	mockup = stores.RESTAURANT_TERRACE_PLAIN
	mine = np.asarray(mockup.layer(TILE))[..., 3] > 0
	other = np.asarray(mockup.layer((1, 1)))[..., 3] > 0
	image = picture if isinstance(picture, Image.Image) else Image.open(picture).convert("RGB")
	source = np.asarray(image).astype(float)
	if grids is None:
		assert isinstance(picture, Path), "a laid over picture reuses the grid of the file it refines"
		grids = register(~bluish(source), fit_grid(picture, size), [mine, other])[0]
	raw = sample(source, *grids, size)
	background = bluish(raw) | ~grow(mine, REACH)
	background |= ~touching(~background, mine)
	clean = smooth(dehalo(raw, background))
	# Not quantise, whose company colour door reads the blue cast of the white tables as a door.
	flat = np.zeros(background.shape, np.uint8)
	flat[~background] = nearest(clean[~background], palette, SLOTS)
	indices = grain(flat, palette, SLOTS)
	return in_cell(indices, height), in_cell(np.where(background[..., None], 0, clean), height), grids


def placed(refined: Path, plain: Path) -> Image.Image:
	"""The refined crop laid back over the plain picture where its drawing matches best, since the model redraws the
	crop up to a few percent larger and shifted."""
	base = Image.open(plain).convert("RGB")
	crop = base.crop(REFINE_BOX)
	crop_small = crop.resize((crop.width // 4, crop.height // 4))
	target = ~bluish(np.asarray(crop_small).astype(float))
	drawn = Image.open(refined).convert("RGB")
	scales = np.arange(0.9, 1.101, 0.01)
	shown_at = {}
	for scale in scales:
		drawn_small = drawn.resize((round(crop.width * scale) // 4, round(crop.height * scale) // 4))
		shown_at[scale] = ~bluish(np.asarray(drawn_small).astype(float))

	def fit(scale: float, dx: int, dy: int) -> float:
		shown = shown_at[scale]
		size = shown.shape[1], shown.shape[0]
		canvas = np.zeros_like(target)
		h, w = canvas.shape
		y0, x0 = max(dy, 0), max(dx, 0)
		y1, x1 = min(dy + size[1], h), min(dx + size[0], w)
		canvas[y0:y1, x0:x1] = shown[y0 - dy:y1 - dy, x0 - dx:x1 - dx]
		return (canvas & target).sum() / (canvas | target).sum()

	centred = [(scale, round(crop.width * (1 - scale) / 8), round(crop.height * (1 - scale) / 8)) for scale in scales]
	options = [(scale, cx + dx, cy + dy) for scale, cx, cy in centred for dx in range(-8, 9) for dy in range(-8, 9)]
	scale, dx, dy = max(options, key=lambda option: fit(*option))
	print(f"refined picture placed at {scale:.2f} times its crop, offset ({dx * 4:+d}, {dy * 4:+d}) px, overlap {fit(scale, dx, dy):.3f}")
	resized = drawn.resize((round(crop.width * scale), round(crop.height * scale)), Image.LANCZOS)
	layer = Image.new("RGB", crop.size, (0, 0, 255))
	layer.paste(resized, (dx * 4, dy * 4))
	base.paste(layer, REFINE_BOX[:2])
	return base


def deck_colours(cut: np.ndarray, terrace: np.ndarray, building: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""A lookup that moves the cut's wood browns onto sprite 1's paler deck slots, matched by lightness rank, since the
	model draws the deck darker and more orange than the restaurant's art.

	Args:
		cut: The plain tile's cell, whose browns set the ranks.
		terrace: Sprite 1's cell, whose deck sets the target lightness.
		building: Sprite 1's building pixels, left out of the ranks.
		palette: The sheet's palette.

	Returns:
		A palette index lookup.
	"""
	lab = to_lab(palette.astype(float))
	chroma = np.hypot(lab[:, 1], lab[:, 2])
	hue = np.degrees(np.arctan2(lab[:, 2], lab[:, 1]))
	wood = (hue > 45) & (hue < 95) & (chroma > 15) & (chroma < 62) & (lab[:, 0] < 60)
	wood[0] = False
	wood[list(BUILDING_SLOTS)] = False
	wood &= ~is_canopy(lab)
	drawn = cut[~building & wood[cut]]
	today = terrace[np.isin(terrace, DECK_SLOTS)]
	slots = np.array(DECK_SLOTS)
	lookup = np.arange(256)
	for index in np.nonzero(wood)[0]:
		rank = (lab[drawn, 0] < lab[index, 0]).mean() + (lab[drawn, 0] == lab[index, 0]).mean() / 2
		target = np.quantile(lab[today, 0], rank)
		lookup[index] = slots[np.argmin(np.abs(lab[slots, 0] - target))]
	return lookup.astype(np.uint8)


def sprite_pixels(terrace: np.ndarray, slots: tuple[int, ...]) -> np.ndarray:
	"""Sprite 1's pixels in the slots, with the grain specks that took a neighbouring shade's slot. Grain swaps only
	pixels inside a flat area, so the specks are the holes no path from the cell's edge reaches."""
	mask = np.isin(terrace, slots)
	reached = ~mask & np.pad(np.zeros((mask.shape[0] - 2, mask.shape[1] - 2), bool), 1, constant_values=True)
	while True:
		grown = grow(reached) & ~mask
		if (grown == reached).all():
			return ~reached
		reached = grown


def seat_boxes(height: int) -> tuple[np.ndarray, np.ndarray]:
	"""The chair backs, and the seats with their table edges, around each seat in cell pixels, with the ground's top
	corner at row height - 31."""
	backs = np.zeros((height, 64), bool)
	seats = np.zeros((height, 64), bool)
	for x, y in SEATS:
		column, row = 31 + 2 * (y - x), height - 31 + x + y
		backs[row - 3:row - 1, column - 2:column + 3] = True
		seats[row - 1:row + 2, column - 2:column + 3] = True
	return backs & ~seats, seats


def is_canopy(lab: np.ndarray) -> np.ndarray:
	"""Strong warm colours, an open canopy and its shade. The seat boxes keep the plain tile's red chairs, and the
	refine draws its own chairs in brown wood."""
	hue = np.degrees(np.arctan2(lab[..., 2], lab[..., 1]))
	return (np.hypot(lab[..., 1], lab[..., 2]) > 55) & (lab[..., 0] > 25) & (hue > 20) & (hue < 100)


def enclosed(mask: np.ndarray, reach: int = 6) -> np.ndarray:
	"""Pixels with the mask on all four sides within reach, such as a canopy's white centre and its pole top."""
	height, width = mask.shape
	sides = []
	for axis in (0, 1):
		for flip in (False, True):
			shown = np.flip(mask, axis) if flip else mask
			seen = np.zeros_like(mask)
			for step in range(1, reach + 1):
				shifted = np.zeros_like(mask)
				if axis == 0:
					shifted[step:] = shown[:height - step]
				else:
					shifted[:, step:] = shown[:, :width - step]
				seen |= shifted
			sides.append(np.flip(seen, axis) if flip else seen)
	return np.logical_and.reduce(sides)


def square_filter(mask: np.ndarray, size: int, shape_filter: Callable[[int], ImageFilter.Filter]) -> np.ndarray:
	"""A picture mask through PIL's square min or max filter."""
	image = Image.fromarray((mask * 255).astype(np.uint8))
	return np.asarray(image.filter(shape_filter(size))) > 0


def opened_along(mask: np.ndarray, size: int, axis: int) -> np.ndarray:
	"""The mask's runs of at least size pixels along one axis, an opening with a line. Size is odd."""
	pad = [(0, 0), (0, 0)]
	pad[axis] = (size // 2, size // 2)
	eroded = sliding_window_view(np.pad(mask, pad), size, axis=axis).all(-1)
	return sliding_window_view(np.pad(eroded, pad), size, axis=axis).any(-1)


def block_sums(values: np.ndarray, grids: Grids, height: int) -> tuple[np.ndarray, np.ndarray]:
	"""The sum of a picture array over each cell pixel's block, and each block's area, both over the cell."""
	summed = np.pad(values.astype(float).cumsum(0).cumsum(1), ((1, 0), (1, 0)) + ((0, 0),) * (values.ndim - 2))
	(x0, x_step), (y0, y_step) = grids
	rows, cols = CROP[3] - CROP[1], CROP[2] - CROP[0]
	left = np.rint(x0 + x_step * (np.arange(cols) - 0.5)).astype(int).clip(0, values.shape[1])
	right = np.rint(x0 + x_step * (np.arange(cols) + 0.5)).astype(int).clip(0, values.shape[1])
	top = np.rint(y0 + y_step * (np.arange(rows) - 0.5)).astype(int).clip(0, values.shape[0])
	bottom = np.rint(y0 + y_step * (np.arange(rows) + 0.5)).astype(int).clip(0, values.shape[0])
	total = summed[bottom][:, right] - summed[top][:, right] - summed[bottom][:, left] + summed[top][:, left]
	return in_cell(total, height), in_cell(np.outer(bottom - top, right - left), height)


def block_share(mask: np.ndarray, grids: Grids, height: int) -> np.ndarray:
	"""The share of each cell pixel's block of the picture that the mask covers."""
	total, area = block_sums(mask, grids, height)
	return total / np.maximum(area, 1)


def block_colour(rgb: np.ndarray, mask: np.ndarray, grids: Grids, height: int) -> np.ndarray:
	"""The mean colour of the mask's pixels in each cell pixel's block, where the picture draws a thin part's shading."""
	total, _ = block_sums(np.where(mask[..., None], rgb, 0), grids, height)
	count, _ = block_sums(mask, grids, height)
	return total / np.maximum(count, 1)[..., None]


def ridge(share: np.ndarray, axis: int, floor: float) -> np.ndarray:
	"""Cell pixels whose share tops both neighbours along an axis, the one pixel line through a thin part that a share
	threshold draws one or two pixels thick or breaks."""
	padded = np.pad(share, [(1, 1) if a == axis else (0, 0) for a in (0, 1)])
	before, after = (np.take(padded, np.arange(start, start + share.shape[axis]), axis) for start in (0, 2))
	return (share > floor) & (share >= before) & (share > after)


@dataclasses.dataclass
class FineParts:
	"""The refined picture's parts thinner than a picture block, which the cut's 5x5 median drops, over the cell."""
	wire: np.ndarray
	posts: np.ndarray
	post_rgb: np.ndarray
	bulbs: np.ndarray
	flowers: np.ndarray
	flower_rgb: np.ndarray


def bridged(mask: np.ndarray, gap: int) -> np.ndarray:
	"""The mask with each column's runs of up to gap missing rows between two set rows filled."""
	out = mask.copy()
	for col in range(mask.shape[1]):
		rows = np.nonzero(mask[:, col])[0]
		for above, below in zip(rows, rows[1:]):
			if below - above - 1 <= gap:
				out[above:below, col] = True
	return out


def fine_parts(picture: Image.Image, grids: Grids, height: int) -> FineParts:
	"""Finds the string lights and planter flowers in the refined picture at full size and samples each as a line or
	speck, the way the game draws them a pixel thin.

	Args:
		picture: The refined picture laid over the plain one.
		grids: The plain picture's sampling grid.
		height: Sprite 1's cell height.

	Returns:
		Each part's mask over the cell, with the picture's own colours for posts and flowers.
	"""
	rgb = np.asarray(picture).astype(int)
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	yellow = (r > 200) & (g > 160) & (b < 140)
	big_yellow = square_filter(square_filter(yellow, BULB_SIZE, ImageFilter.MinFilter), BULB_SIZE, ImageFilter.MaxFilter)
	# A canopy's stepped rim leaves yellow specks too, so a speck must stand clear of every canopy.
	specks = yellow & ~square_filter(big_yellow, CANOPY_CLEAR, ImageFilter.MaxFilter)
	# The red canopy's blend into its white centre is pink too, so flowers count only by the guide's planters.
	planters = on_picture(grow(guide_planters(), DRESSING_REACH), grids, r.shape)
	pink = (r > 170) & (g < 130) & (b > 80) & (r - b > 40) & planters
	in_planter = square_filter(pink, FLOWER_REACH, ImageFilter.MaxFilter)
	bulbs = specks & ~in_planter
	flower_yellow = specks & in_planter
	# The wire's thin line blends into the sky behind it, so dark allows a blue cast.
	dark = (r < 70) & (g < 70) & (b < 160)
	wire = dark & ~opened_along(dark, WIRE_THICK, 0) & square_filter(bulbs, WIRE_REACH, ImageFilter.MaxFilter)
	brown = (r > g) & (g > b) & (r > 70) & (r < 190) & (g > 0.35 * r) & (g < 0.75 * r) & (r - b > 50)
	posts = opened_along(brown & ~opened_along(brown, POST_WIDTH, 1), POST_HEIGHT, 0)

	post_share = block_share(posts, grids, height)
	# A post stands straight, so it keeps the column its whole height covers most, never a jog where it straddles two.
	post_columns = ridge(post_share.sum(0, keepdims=True), 1, POST_SHARE * POST_HEIGHT / grids[1][1])
	around = post_share + np.pad(post_share, ((0, 0), (1, 0)))[:, :-1] + np.pad(post_share, ((0, 0), (0, 1)))[:, 1:]
	covered = post_columns & (around > POST_SHARE)
	# A flower or bulb drawn across a post in the picture leaves a gap that the post fills.
	posts_cell = bridged(covered, POST_GAP)
	wire_cell = ridge(block_share(wire, grids, height), 0, WIRE_SHARE)
	bulbs_cell = ridge(block_share(bulbs, grids, height), 1, BULB_SHARE) & grow(wire_cell)
	# The string hangs from the post tops, so a dark seam between canopies, or a window and its frame by a post, is
	# no part of it.
	post_tops = posts_cell & ~np.pad(posts_cell, ((1, 0), (0, 0)))[:-1]
	string = touching(wire_cell | bulbs_cell, grow(post_tops, 2))
	return FineParts(
		wire=wire_cell & string,
		posts=posts_cell,
		post_rgb=block_colour(rgb, posts, grids, height),
		bulbs=bulbs_cell & string,
		flowers=block_share(pink | flower_yellow, grids, height) > FLOWER_SHARE,
		# Each pixel takes the block's commoner flower, since their mean is a brown no flower has.
		flower_rgb=np.where(
			(block_share(pink, grids, height) >= block_share(flower_yellow, grids, height))[..., None],
			block_colour(rgb, pink, grids, height), block_colour(rgb, flower_yellow, grids, height),
		),
	)


def dressed(cell: np.ndarray, parts: FineParts, building: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""The drawing tile with the fine parts drawn on, behind the canopies and off the chairs where lunch guests sit.
	The refine draws the left post and wire in front of the building, so they cover sprite 1's pixels there as the
	picture does."""
	backs, seats = seat_boxes(cell.shape[0])
	off_seats = ~backs & ~seats
	# Sprite 1's roof and lit windows are canopy coloured too, and a post stands in front of the wall.
	canopy = is_canopy(to_lab(palette.astype(float)))[cell] & ~building
	out = cell.copy()
	# The cut's own flowers are canopy coloured, so flowers go wherever the picture draws them off the chairs. The
	# refine's left planter stands where sprite 1 has its wall, and without its box the flowers read as paint there.
	flowers = parts.flowers & off_seats & ~building
	out[flowers] = nearest(parts.flower_rgb[flowers], palette, SLOTS)
	posts = parts.posts & off_seats & ~canopy
	out[posts] = nearest(parts.post_rgb[posts], palette, SLOTS)
	# The wire hangs just over the canopies' tops, where the cut's canopies come out a pixel big.
	out[parts.wire & off_seats] = nearest(np.array([WIRE]), palette, SLOTS)[0]
	out[parts.bulbs & off_seats] = nearest(np.array([BULB]), palette, SLOTS)[0]
	return out


def without_specks(cell: np.ndarray) -> np.ndarray:
	"""The cell without pieces of under SPECK pixels that touch nothing else, the cut's leftovers from the model's
	stray strokes."""
	out = cell.copy()
	seen = np.zeros(cell.shape, bool)
	height, width = cell.shape
	for start in zip(*np.nonzero(cell)):
		if seen[start]:
			continue
		piece, stack = [], [start]
		seen[start] = True
		while stack:
			y, x = stack.pop()
			piece.append((y, x))
			for ny in range(max(y - 1, 0), min(y + 2, height)):
				for nx in range(max(x - 1, 0), min(x + 2, width)):
					if cell[ny, nx] and not seen[ny, nx]:
						seen[ny, nx] = True
						stack.append((ny, nx))
		if len(piece) < SPECK:
			for y, x in piece:
				out[y, x] = 0
	return out


def beyond_building(building: np.ndarray) -> np.ndarray:
	"""Pixels left of sprite 1's building or above its roofline, where the picture draws the rest of the building that
	sprite 0 and 1 already show, a little longer or taller."""
	outside = np.zeros_like(building)
	columns = np.nonzero(building.any(0))[0]
	outside[:, :columns[0]] = True
	for column in columns:
		outside[:np.argmax(building[:, column]), column] = True
	return outside


def guide_planters() -> np.ndarray:
	"""The guide's planters over the cropped scene."""
	planters_mockup = dataclasses.replace(stores.RESTAURANT_TERRACE_OPEN, layers={TILE: stores.terrace_planters})
	return np.asarray(planters_mockup.layer(TILE))[..., 3] > 0


def on_picture(scene: np.ndarray, grids: Grids, shape: tuple[int, ...]) -> np.ndarray:
	"""A cropped scene mask spread over the picture, each scene pixel over the block the grid samples it from."""
	(x0, x_step), (y0, y_step) = grids
	cols = np.rint((np.arange(shape[1]) - x0) / x_step).astype(int)
	rows = np.rint((np.arange(shape[0]) - y0) / y_step).astype(int)
	inside = ((rows >= 0) & (rows < scene.shape[0]))[:, None] & ((cols >= 0) & (cols < scene.shape[1]))[None, :]
	spread = scene[rows.clip(0, scene.shape[0] - 1)][:, cols.clip(0, scene.shape[1] - 1)]
	return spread & inside


def in_cell(scene: np.ndarray, height: int) -> np.ndarray:
	"""The tile's 64 wide column of a cropped scene array, ending on the tile's bottom tip."""
	left, top = corner(*TILE)
	left, bottom = left - CROP[0], top + GROUND_H - CROP[1]
	return scene[bottom - height:bottom, left:left + 64]


REFINE_PROMPT = """Edit the first attached picture, isometric pixel art of a restaurant and its wooden terrace for Transport Tycoon Deluxe. Keep every pixel of it as it is, the same layout, size, colours and 1990s 8-bit pixel art style, and change only the terrace:
- Open the three folded parasols into big round parasols over the same three tables, wide enough to almost touch each other: the back one bright yellow, the right one red and the front one orange. Each canopy is one flat bright colour with a small white centre and a slightly darker far half, with no dark outline.
- Put low wooden flower boxes along the inside of the back and right railings, each a solid row of bright pink and yellow flowers.
- Add a string of small bright yellow lights in a slight sag along the back and right railings, hung from three thin wooden posts at the deck's back left, back right and front right corners.
The second attached picture is a rough guide to where the parasols, flower boxes and lights go. The finished sprite is shown at a sixteenth of this size, so favour big clear shapes and flat colours over fine detail. Keep the flat pure blue background (#0000FF) everywhere it is now, and use no blue anywhere else. No people, no text."""


# The picked plain picture's terrace and building end, framed so the model keeps the scale instead of zooming in on them.
REFINE_BOX = (1000, 450, 2200, 1350)


def refine(count: int, model: str) -> None:
	"""Asks a model to open the picked plain picture's parasols and dress its deck, candidates for the drawing tile."""
	plain_full = Image.open(ART / "terrace_plain_picked.png").convert("RGB")
	guide = stores.RESTAURANT_TERRACE_OPEN.scene().resize(plain_full.size, Image.NEAREST).crop(REFINE_BOX)
	plain = plain_full.crop(REFINE_BOX)
	out = page.WORK / "gemini"
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob("store_restaurant_terrace_refine_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(REFINE_PROMPT, [plain, guide], out / f"store_restaurant_terrace_refine_{n}.png", page.WORK / "gemini_ledger.jsonl", "4:3", "2K", model)


def drawing_changes(plain: np.ndarray, plain_rgb: np.ndarray, opened_cut: np.ndarray, opened_rgb: np.ndarray, terrace: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""The pixels the drawing tile takes from the refined picture: its canopies, planters, posts and lights.

	The refine redraws the whole deck a shade off, and its own chairs and planks would read as litter, so only what it
	changed comes across: a canopy near the guide's canopies, anything else only on empty pixels or the planters.

	Args:
		plain: The plain tile's cell, in palette indices.
		plain_rgb: The plain picture's cell, cleaned, before quantising.
		opened_cut: The refined picture's cell, in palette indices.
		opened_rgb: The refined picture's cell, cleaned, before quantising.
		terrace: Sprite 1's cell.
		palette: The sheet's palette.

	Returns:
		A mask over the cell.
	"""
	height = terrace.shape[0]
	building = sprite_pixels(terrace, BUILDING_SLOTS)
	outside = beyond_building(building)
	changed = np.sqrt(((to_lab(plain_rgb) - to_lab(opened_rgb)) ** 2).sum(2)) > CHANGED_LAB
	guide_plain, guide_open = (in_cell(np.asarray(mockup.layer(TILE)), height) for mockup in (stores.RESTAURANT_TERRACE_PLAIN, stores.RESTAURANT_TERRACE_OPEN))
	near_guide = grow((guide_plain != guide_open).any(2), DRESSING_REACH)
	planters = in_cell(guide_planters(), height)
	palette_lab = to_lab(palette.astype(float))
	canopy = is_canopy(palette_lab)[opened_cut]
	canopy_drawn = canopy & changed & near_guide
	# Sprite 1's roof and lit windows come out canopy coloured where the refine redraws them, so they bound no centre.
	glowing = sprite_pixels(terrace, ROOF_SLOTS) | sprite_pixels(terrace, WINDOW_SLOTS)
	canopy_or_centre = canopy | enclosed(canopy & changed & ~glowing)
	near_dressing = np.where(canopy_or_centre, near_guide, (plain == 0) | grow(planters))
	on_deck = grow(changed) & ~building & near_dressing & (opened_cut != 0) & ~outside
	# A canopy opened in front of the wall covers it, while the wall the refine merely redrew stays sprite 1's.
	wall = building & ~sprite_pixels(terrace, ROOF_SLOTS)
	on_wall = wall & changed & (opened_cut != 0) & canopy_or_centre
	# Blue in the cut is the background's halo round a canopy, since the prompt allows no blue.
	blue = (np.hypot(palette_lab[:, 1], palette_lab[:, 2]) > 10) & (palette_lab[:, 2] < -5)
	kept = touching(on_deck | on_wall, on_deck) & ~blue[opened_cut]
	# jgrpp seats lunch guests on these chairs, so only a canopy's rim may hang over a chair back, and nothing else moves.
	backs, seats = seat_boxes(height)
	canopy_body = touching(kept & canopy, canopy_drawn & ~(backs | seats))
	return kept & ~seats & (~backs | canopy_body)


def main() -> None:
	if sys.argv[1:2] == ["refine"]:
		refine(int(sys.argv[2]), gemini_api.SEEDREAM if sys.argv[3:] == ["seedream"] else gemini_api.GEMINI)
		return
	sheet = Image.open(stores.RESTAURANT_SHEET)
	palette = np.array(sheet.getpalette()[:768]).reshape(256, 3)
	end, terrace = building_cells(np.asarray(sheet))[:2]
	height = terrace.shape[0]
	building = sprite_pixels(terrace, BUILDING_SLOTS)

	plain_picture, open_picture = (Path(arg) for arg in sys.argv[1:3]) if len(sys.argv) > 2 else (ART / "terrace_plain_picked.png", ART / "terrace_open_picked.png")
	out = Path(sys.argv[3]) if len(sys.argv) > 3 else ART
	plain, plain_rgb, grids = cut_tile(plain_picture, height)
	outside = beyond_building(building)
	plain[outside] = 0
	plain[building] = terrace[building]
	plain = without_specks(plain)
	open_placed = placed(open_picture, plain_picture)
	opened_cut, opened_rgb, _ = cut_tile(open_placed, height, grids)
	changed = drawing_changes(plain, plain_rgb, opened_cut, opened_rgb, terrace, palette)
	# The fine parts go on after the speck pass, since a bulb hangs alone in the air.
	opened = without_specks(np.where(changed, opened_cut, plain))
	deck = deck_colours(plain, terrace, building, palette)
	# Off the building, since its grain specks take slots the lookup reads as wood.
	plain, opened = (np.where(building & (cell == terrace), cell, deck[cell]) for cell in (plain, opened))
	# After the deck colours, so the posts keep the picture's darker wood and show against the wall.
	opened = dressed(opened, fine_parts(open_placed, grids, height), building, palette)

	sheet_image([], [plain, opened], palette).save(out / "store_restaurant_terrace_sprites.png")
	base = opengfx_tiles(page.WORK)
	# Today's restaurant, the plain one and the one drawing visitors, a road apart, as the game draws them.
	rows = {0: terrace, 3: plain, 6: opened}
	buildings = {(0, y): end for y in rows} | {(1, y): cell for y, cell in rows.items()}
	ground = {(x, y): base["grass"] for x in range(-1, 3) for y in range(-1, 8)}
	ground |= {(x, y): base["road_y"] for x in range(-1, 3) for y in (1, 4)} | {tile: base["concrete"] for tile in buildings}
	preview = compose(ground, buildings)
	save(preview, palette, out / "terrace_preview_1x.png")
	save(preview, palette, out / "terrace_preview_3x.png", 3)


if __name__ == "__main__":
	main()
