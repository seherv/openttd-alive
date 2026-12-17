# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Has Gemini draw a traffic light post with every lamp off, and cuts it into the lit state sprites light_sprites.py packs.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run light_posts.py draw <direction> <count>` sketches two copies of
the direction's post on magenta at SCALE times a normal zoom pixel, saves the sketch as
art/traffic_lights/<direction>/reference.png and sends it to Gemini, saving <work>/gemini/light_<direction>_<n>.png.
Copy the pick to gemini_picked.png beside the reference and name the post it keeps in DIRECTIONS. `uv run
light_posts.py cut` cuts every direction with a pick into sprites.png, sprites_2x.png, sprites_4x.png, sprites.json and
preview.png there. Each lamp is the sketch's disc centred on the tinted glass Gemini drew round it, and each state's
sprite maps the lit lamps onto clear bright slots of their colour and the others onto the dark slot nearest Gemini's glass.
"""
import json
import os
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from junction_sprites import PAINT_ZOOM, ZOOMS, nearest, palette_rgb, scaled

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "art/traffic_lights"
SIZE = (1376, 768)
SCALE = 40
KEY = (255, 0, 255)
# Each copy's foot in the sketch, in picture pixels: the middle of the pole's bottom edge.
FEET = ((430, 700), (946, 700))
# The front view's states, the vehicle lamp lit and whether the walk lamp is, which give the toolbar icon and cursor.
STATES = (("red", False), ("amber", False), ("green", False), ("red", True))
# Lens colours in the sketch, all off.
SKETCH_LAMPS = {"red": (100, 18, 18), "amber": (108, 66, 8), "green": (16, 76, 44)}
HOUSING = (36, 36, 38)
POLE = (112, 114, 118)
WHITE = (228, 228, 224)
YELLOW = (232, 194, 40)
# DOS palette slots a lit lens takes, darker to brighter: its body and, at 2x and up, its brightest pixels.
LIT_SLOTS = {"red": (184, 165), "amber": (194, 196), "green": (209, 103)}
# At normal zoom the lit don't walk lamp, a darker red so the vehicle lamp above it reads first from afar.
DONT_WALK_NORMAL = 180
# The slots an unlit lens can take, nearest to Gemini's dark glass.
UNLIT_SLOTS = {"red": [40, 41, 42, 178, 179], "amber": [53, 54, 55, 60, 61, 104, 105], "green": [80, 81, 88, 89, 96, 97, 98]}
# Everything else: greys, blue greys and, for the push button box, yellows. None of the lamp slots, so only a lens shows a lamp colour.
BODY_SLOTS = [*range(1, 16), *range(16, 24), 50, 51, 66, 67, 65]
# Times find_lenses moves a lamp's disc onto the glass it finds.
LENS_SEEKS = 4
# From 2x up a pixel counts as a lamp's when its round lamp covers this share of it, and each lamp keeps at least its best pixel.
LAMP_SHARE = 0.5


@dataclass(frozen=True)
class Lamp:
	colour: str
	x: float
	y: float
	radius: float
	walk: bool = False
	# The lens's width over its height, under 1 on a face turned from the camera.
	squeeze: float = 1.0


@dataclass(frozen=True)
class Direction:
	"""One post design to choose from, its boxes and lamps in normal zoom pixels from the post's foot, y up negative."""

	boxes: list[tuple[tuple[float, float, float, float], tuple[int, int, int]]]
	lamps: list[Lamp]
	prompt: str
	# Which sketched copy the cut keeps, 0 left or 1 right.
	post: int = 0
	# The top of the sprite, for the cut's grid.
	top: float = -16.0


def head(left: float, top: float, width: float, height: float) -> tuple[float, float, float, float]:
	return (left, top, left + width, top + height)


VEHICLE_LAMPS = [Lamp("red", 0.0, -13.85, 0.85), Lamp("amber", 0.0, -11.6, 0.85), Lamp("green", 0.0, -9.35, 0.85)]
WALK_LAMPS = [Lamp("red", 1.35, -6.6, 0.6, True), Lamp("green", 1.35, -4.85, 0.6, True)]
POLE_BOX = ((-0.45, -9.0, 0.45, 0.0), POLE)
VEHICLE_HEAD = (head(-1.4, -15.0, 2.8, 6.8), HOUSING)
WALK_HEAD = (head(0.45, -7.55, 1.8, 3.6), HOUSING)

COMMON = """Redraw this sketch as clean pixel art for the transport game OpenTTD, in the look and muted colours of its OpenGFX graphics, keeping everything exactly where the sketch puts it and exactly as big.
It shows the same European traffic light post twice, side by side, seen from the front at the game's view. {look}
Every lamp is switched off: draw each round lens as dark, unlit glass with only a faint tint of its colour (red at the top, amber in the middle, green at the bottom of the main head; on the small pedestrian head a red lens over a green one), a small dull reflection at most, no glow and no light. Keep each lens round and exactly where the sketch puts it.
Light comes from the upper left. Use flat colours with crisp edges, no anti-aliasing into the background, no shadow on the ground, no ground at all, no text. Keep the background the same flat magenta (#FF00FF) everywhere outside the two posts. Draw both posts alike and nothing else."""

DIRECTIONS = {
	"slim": Direction(
		[POLE_BOX, VEHICLE_HEAD, WALK_HEAD],
		VEHICLE_LAMPS + WALK_LAMPS,
		"Each post is one slim grey metal pole with a narrow black signal head on top holding three round lenses, and a "
		"smaller black pedestrian head fixed on the right side of the pole lower down, with two lenses. No backplate, "
		"no visors, nothing else on the pole.",
	),
	"backplate": Direction(
		[POLE_BOX, (head(-2.1, -15.6, 4.2, 8.0), WHITE), (head(-1.75, -15.25, 3.5, 7.3), (24, 24, 26)), VEHICLE_HEAD, WALK_HEAD],
		VEHICLE_LAMPS + WALK_LAMPS,
		"Each post is one slim grey metal pole with a narrow black signal head on top holding three round lenses, set on "
		"a flat black backplate a little bigger than the head with a thin white border all round it, as Dutch and British "
		"lights have. A smaller black pedestrian head with two lenses is fixed on the right side of the pole lower down, "
		"with no backplate.",
		top=-17.0,
	),
	"push_button": Direction(
		[POLE_BOX, VEHICLE_HEAD, WALK_HEAD, ((-0.75, -3.9, 0.75, -2.5), YELLOW)],
		VEHICLE_LAMPS + WALK_LAMPS,
		"Each post is one slim grey metal pole with a narrow black signal head on top holding three round lenses, a "
		"smaller black pedestrian head with two lenses fixed on the right side of the pole, and below it at hand height "
		"a small yellow push button box on the front of the pole, as German crossings have, with a tiny dark button.",
	),
}
# The direction road_lights.grf ships.
SHIPPED = "slim"


def to_picture(foot: tuple[int, int], x: float, y: float) -> tuple[float, float]:
	"""A point in normal zoom pixels from the foot to picture pixels."""
	return foot[0] + x * SCALE, foot[1] + y * SCALE


def sketch(direction: Direction) -> Image.Image:
	image = Image.new("RGB", SIZE, KEY)
	draw = ImageDraw.Draw(image)
	for foot in FEET:
		for (x0, y0, x1, y1), colour in direction.boxes:
			draw.rectangle([to_picture(foot, x0, y0), to_picture(foot, x1, y1)], fill=colour)
		for lamp in direction.lamps:
			cx, cy = to_picture(foot, lamp.x, lamp.y)
			r = lamp.radius * SCALE
			draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=SKETCH_LAMPS[lamp.colour])
	return image


def draw_candidates(name: str, count: int) -> None:
	# Here, not at the top, so light_sprites.py builds the grf without httpx.
	sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
	import gemini_api

	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	direction = DIRECTIONS[name]
	picture = sketch(direction)
	folder = ART / name
	folder.mkdir(parents=True, exist_ok=True)
	picture.save(folder / "reference.png")
	prompt = COMMON.format(look=direction.prompt)
	stem = f"light_{name}"
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{stem}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, [picture], out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


def opaque(picture: np.ndarray) -> np.ndarray:
	"""Pixels that are not the magenta key, which Gemini draws a little off."""
	return np.linalg.norm(picture - np.array(KEY, float), axis=-1) > 90


def bbox(mask: np.ndarray) -> tuple[int, int, int, int]:
	rows, columns = np.nonzero(mask)
	return columns.min(), rows.min(), columns.max() + 1, rows.max() + 1


def half(post: int) -> slice:
	return slice(0, SIZE[0] // 2) if post == 0 else slice(SIZE[0] // 2, SIZE[0])


def register(picture: np.ndarray, reference: np.ndarray, columns: slice) -> tuple[float, float, float]:
	"""Where Gemini drew the post in @p columns: its scale over the sketch's from the opaque heights, and its foot at the pole's bottom middle."""
	ref_box = bbox(opaque(reference)[:, columns])
	pic_mask = opaque(picture)[:, columns]
	pic_box = bbox(pic_mask)
	scale = (pic_box[3] - pic_box[1]) / (ref_box[3] - ref_box[1])
	# The pole alone reaches the bottom, so the opaque pixels of the lowest rows give its middle.
	low = pic_mask[pic_box[3] - int(2 * SCALE * scale):pic_box[3]]
	_, xs = np.nonzero(low)
	return scale, xs.mean() + columns.start, float(pic_box[3])


def is_lens(rgb: np.ndarray, colour: str) -> np.ndarray:
	"""Pixels of tinted glass of a lens colour, told from the black housing by their tint."""
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	chroma = rgb.max(-1) - rgb.min(-1)
	# Gemini draws a small head's green glass darkest.
	tinted = chroma > (16 if colour == "green" else 22)
	if colour == "red":
		return tinted & (r > g + 18) & (r > b + 18) & (g < 0.62 * r)
	if colour == "amber":
		return tinted & (r > b + 18) & (g >= 0.45 * r) & (g < 1.05 * r)
	return tinted & (g > r + 8) & (g > b - 10)


@dataclass(frozen=True)
class Lens:
	"""A lamp's lens as Gemini drew it, its tinted glass pixels, and the round lamp the cut draws there, in picture pixels."""

	glass: np.ndarray
	x: float
	y: float
	radius: float
	squeeze: float


def find_lenses(picture: np.ndarray, lamps: list[Lamp], placed: tuple[float, float, float]) -> list[Lens]:
	"""Each lamp's lens: the tinted glass of its colour within its sketched disc grown by half, centred near the glass.

	The lamp keeps the sketch's size, since Gemini's glass sits inside a dark bezel of its own drawing, and a lit lamp
	fills the bezel. The disc follows the glass it finds a few times, since Gemini can move a small head a little.
	"""
	scale, foot_x, foot_y = placed
	height, width = picture.shape[:2]
	ys, xs = np.mgrid[0:height, 0:width]
	lenses = []
	for lamp in lamps:
		cx, cy = foot_x + lamp.x * SCALE * scale, foot_y + lamp.y * SCALE * scale
		r = lamp.radius * SCALE * scale
		tinted = is_lens(picture, lamp.colour)
		for _ in range(LENS_SEEKS):
			near = ((xs - cx) / lamp.squeeze) ** 2 + (ys - cy) ** 2 <= (1.5 * r) ** 2
			glass = near & tinted
			if not glass.any():
				break
			cx, cy = xs[glass].mean(), ys[glass].mean()
		share = glass.sum() / (np.pi * r * r * lamp.squeeze)
		if share < 0.3:
			raise SystemExit(f"lamp {lamp.colour} at {lamp.x},{lamp.y}: Gemini's lens covers {share:.2f} of the disc, pick another picture")
		# On a 2x pixel corner, so every lamp cuts to the same round shape from 2x up. A narrowed vehicle lens sits on a
		# pixel's middle row instead, so it cuts as an upright oval, 2 pixels wide and 3 tall at 2x. A walk lens is too
		# small for that, since on a middle row it cuts a pixel tall.
		unit = SCALE * scale
		rows = 0.5 if lamp.squeeze < 1 and not lamp.walk else 0.0
		x = foot_x + np.round(2 * (xs[glass].mean() - foot_x) / unit) / 2 * unit
		y = foot_y + (np.round(2 * (ys[glass].mean() - foot_y) / unit - rows) + rows) / 2 * unit
		lenses.append(Lens(glass, x, y, r, lamp.squeeze))
	return lenses


def disc_share(lens: Lens, x0: float, y0: float, step: float) -> float:
	"""How much of a block the lens's round lamp covers, sampled on an 8 by 8 grid."""
	offsets = (np.arange(8) + 0.5) / 8 * step
	px, py = np.meshgrid(x0 + offsets, y0 + offsets)
	return float((((px - lens.x) / lens.squeeze) ** 2 + (py - lens.y) ** 2 <= lens.radius ** 2).mean())


def block_corner(placed: tuple[float, float, float], zoom: int, column: int, row: int) -> tuple[float, float]:
	"""The picture point at the top left of a sprite pixel at @p zoom, by its offset from the post's screen point.

	At normal zoom the pixel at offset (0, 0) sits over the pole's middle and its bottom pixel row, so the pole's
	middle runs down a pixel's centre there and, at 2x and 4x, between two pixels.
	"""
	scale, foot_x, foot_y = placed
	step = SCALE * scale / zoom
	return foot_x + (column - zoom / 2) * step, foot_y + (row - zoom) * step


@dataclass
class Cut:
	"""A post at one zoom before lighting: body slots, each pixel's lamp (-1 for none) and each lamp pixel's lightness."""

	body: np.ndarray
	lamp: np.ndarray
	light: np.ndarray
	unlit: np.ndarray
	left: int
	top: int


def cut_zoom(picture: np.ndarray, lamps: list[Lamp], top_row: float, zoom: int, placed: tuple[float, float, float], lenses: list[Lens]) -> Cut:
	"""The post on the grid of @p zoom: a pixel is the most common body slot of its block, or a lamp's when its lamp covers enough.

	Args:
		picture: Gemini's picture as RGB floats.
		lamps: The post's lamps, as the sketch drew them.
		top_row: The top of the sprite in normal zoom pixels from the foot, y up negative.
		zoom: The zoom to cut at.
		placed: The post's scale and foot in the picture, from register.
		lenses: Each lamp's lens, from find_lenses.

	Returns:
		The cut, still unlit.
	"""
	scale, foot_x, foot_y = placed
	palette = np.array(palette_rgb(), float)
	step = SCALE * scale / zoom
	mask = opaque(picture)
	left, top = -4 * zoom, int(np.floor((top_row + 1) * zoom))
	width, height = 8 * zoom, -top + zoom
	body = np.zeros((height, width), np.uint8)
	lamp_of = np.full((height, width), -1, int)
	light = np.zeros((height, width))
	unlit = np.zeros((height, width), np.uint8)
	shares = np.zeros((len(lenses), height, width))
	for row in range(height):
		for column in range(width):
			x0, y0 = block_corner(placed, zoom, left + column, top + row)
			ys = slice(max(int(round(y0)), 0), max(int(round(y0 + step)), 1))
			xs = slice(max(int(round(x0)), 0), max(int(round(x0 + step)), 1))
			block = mask[ys, xs]
			if block.size == 0:
				continue
			for k, lens in enumerate(lenses):
				shares[k, row, column] = disc_share(lens, x0, y0, step)
			# A post seen from behind has no lamps.
			if block.mean() < 0.5 and shares[:, row, column].max(initial=0.0) < LAMP_SHARE:
				continue
			# A lamp pixel past the opaque edge still needs a body colour under it.
			colours = picture[ys, xs][block] if block.any() else picture[ys, xs].reshape(-1, 3)
			slots = nearest(colours, palette, BODY_SLOTS)
			body[row, column] = int(np.bincount(slots).argmax())
	best = [np.unravel_index(shares[k].argmax(), shares[k].shape) for k in range(len(lenses))]
	for k, lens in enumerate(lenses):
		lamp = lamps[k]
		mine = (shares[k] >= LAMP_SHARE) & (shares[k] >= shares.max(0))
		if zoom == 1:
			mine = normal_zoom_lamp(shares[k], best, k, lamp.walk, lamp_of)
		elif not mine.any():
			mine = np.zeros_like(mine)
			mine[best[k]] = True
		lamp_of[mine] = k
		for row, column in zip(*np.nonzero(mine)):
			x0, y0 = block_corner(placed, zoom, left + column, top + row)
			ys = slice(max(int(round(y0)), 0), max(int(round(y0 + step)), 1))
			xs = slice(max(int(round(x0)), 0), max(int(round(x0 + step)), 1))
			# The glass gives an unlit pixel its tint, the whole block its lightness, Gemini's reflection included.
			glass = picture[ys, xs][lens.glass[ys, xs]]
			if glass.size == 0:
				glass = picture[lens.glass]
			light[row, column] = picture[ys, xs].mean()
			unlit[row, column] = nearest(glass.mean(0)[None, :], palette, UNLIT_SLOTS[lamp.colour])[0]
	for k, lamp in enumerate(lamps):
		wanted = 2 if zoom == 1 and not lamp.walk else 1
		if (lamp_of == k).sum() < wanted:
			raise SystemExit(f"lamp {lamp.colour} at {lamp.x},{lamp.y}: another lamp took its pixels at {zoom}x, pick another picture")
	return Cut(body, lamp_of, light, unlit, left, top)


def normal_zoom_lamp(share: np.ndarray, best: list[tuple[int, ...]], k: int, walk: bool, taken: np.ndarray) -> np.ndarray:
	"""A lamp's pixels at normal zoom: its best pixel, and for a vehicle lamp the one above or below it that it covers more.

	Two pixels a vehicle lamp, so the lit colour shows from afar, where coverage alone gives one or two by where Gemini
	centred the lens. A pixel another lamp has, or is best at, stays theirs.
	"""
	mine = np.zeros(share.shape, bool)
	mine[best[k]] = True
	if walk:
		return mine
	row, column = best[k]
	others = {tuple(b) for n, b in enumerate(best) if n != k}
	sides = sorted((r for r in (row - 1, row + 1) if 0 <= r < share.shape[0]), key=lambda r: -share[r, column])
	for r in sides:
		if taken[r, column] < 0 and (r, column) not in others:
			mine[r, column] = True
			break
	return mine


def lit(cut: Cut, lamps: list[Lamp], zoom: int, vehicle: str, walk: bool) -> np.ndarray:
	"""A state's sprite: each lit lens in its clear body slot, from 2x up with Gemini's reflection in the highlight slot."""
	indices = cut.body.copy()
	for k, lamp in enumerate(lamps):
		mine = cut.lamp == k
		on = (lamp.walk and walk == (lamp.colour == "green")) or (not lamp.walk and lamp.colour == vehicle)
		if not on:
			indices[mine] = cut.unlit[mine]
			continue
		body, bright = LIT_SLOTS[lamp.colour]
		if zoom == 1 and lamp.walk and lamp.colour == "red":
			body = DONT_WALK_NORMAL
		indices[mine] = body
		if zoom == 1 or mine.sum() < 4:
			continue
		# Only Gemini's own reflection, the pixels well above the lens's usual lightness, and at most a sixth of it.
		values = cut.light[mine]
		reflection = mine & (cut.light > np.median(values) + 12)
		if 0 < reflection.sum() <= mine.sum() / 6:
			indices[reflection] = bright
	return indices


def icon(cut: Cut, direction: Direction, zoom: int) -> tuple[Image.Image, int, int]:
	"""The toolbar button: the vehicle head with all three lamps lit on the top of its pole."""
	every = cut.body.copy()
	for k, lamp in enumerate(direction.lamps):
		mine = cut.lamp == k
		every[mine] = cut.unlit[mine] if lamp.walk else LIT_SLOTS[lamp.colour][0]
	# The head's columns alone, so the pedestrian head beside the pole stays out.
	# The head's boxes, a backplate's included, are the ones that reach its top.
	head = [box for box, _ in direction.boxes if box[1] <= -12.0]
	head_left = min(box[0] for box in head)
	head_right = max(box[2] for box in head)
	head_bottom = max(box[3] for box in head)
	(pole_left, _, pole_right, _), _ = POLE_BOX
	columns = np.arange(every.shape[1]) + cut.left
	rows = np.arange(every.shape[0]) + cut.top

	def outside(low: float, high: float) -> np.ndarray:
		return (columns + 1 <= (low + 0.5) * zoom) | (columns >= (high + 0.5) * zoom)

	every[:, outside(head_left, head_right)] = 0
	below = rows >= (head_bottom + 1) * zoom
	every[np.ix_(below, outside(pole_left, pole_right))] = 0
	every[rows >= (head_bottom + 2.5) * zoom, :] = 0
	image, _, _ = cropped(every, 0, 0)
	return image, 0, 0


def cropped(indices: np.ndarray, left: int, top: int) -> tuple[Image.Image, int, int]:
	image = Image.fromarray(indices.astype(np.uint8), "P")
	box = image.getbbox()
	if box is None:
		raise SystemExit("an empty light sprite")
	return image.crop(box), left + box[0], top + box[1]


def picked_directions() -> list[str]:
	return [name for name in DIRECTIONS if (ART / name / "gemini_picked.png").exists()]


def state_sprites(name: str) -> dict[int, list[tuple[Image.Image, int, int]]]:
	"""A direction's sprites by zoom: the four states, then the toolbar icon with every vehicle lamp lit.

	4x is cut on the 2x grid and doubled, as all road art is. The icon is the top of the post, cut a zoom finer than
	the interface it shows at, since a toolbar button is about twice a post's height.
	"""
	direction = DIRECTIONS[name]
	folder = ART / name
	picture = np.asarray(Image.open(folder / "gemini_picked.png").convert("RGB").resize(SIZE, Image.Resampling.LANCZOS)).astype(float)
	reference = np.asarray(Image.open(folder / "reference.png").convert("RGB")).astype(float)
	placed = register(picture, reference, half(direction.post))
	lenses = find_lenses(picture, direction.lamps, placed)
	cuts = {zoom: cut_zoom(picture, direction.lamps, direction.top, zoom, placed, lenses) for zoom in (1, 2, 4, 8)}
	result: dict[int, list[tuple[Image.Image, int, int]]] = {}
	for zoom in ZOOMS:
		paint_zoom = PAINT_ZOOM[zoom]
		cut = cuts[paint_zoom]
		factor = zoom // paint_zoom
		sprites = []
		for vehicle, walk in STATES:
			indices = scaled(lit(cut, direction.lamps, paint_zoom, vehicle, walk), factor)
			sprites.append(cropped(indices, cut.left * factor, cut.top * factor))
		sprites.append(icon(cuts[2 * zoom], direction, 2 * zoom))
		result[zoom] = sprites
	return result


def cut_all() -> None:
	palette_list = palette_rgb()
	flat_palette = [value for colour in palette_list for value in colour]
	for name in picked_directions():
		folder = ART / name
		by_zoom = state_sprites(name)
		layout: dict[str, dict[str, list[int]]] = {}
		previews = []
		for zoom, sprites in by_zoom.items():
			gap = 4
			width = sum(image.width for image, _, _ in sprites) + gap * (len(sprites) + 1)
			height = max(image.height for image, _, _ in sprites) + 2 * gap
			sheet = Image.new("P", (width, height), 0)
			sheet.putpalette(flat_palette)
			x = gap
			for n, (image, xoffs, yoffs) in enumerate(sprites):
				sheet.paste(image, (x, gap))
				layout.setdefault(str(n), {})[str(zoom)] = [x, gap, image.width, image.height, xoffs, yoffs]
				x += image.width + gap
			sheet.save(folder / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"))
			big = sheet.resize((sheet.width * 8 // zoom, sheet.height * 8 // zoom), Image.Resampling.NEAREST)
			ground = Image.new("RGB", big.size, (96, 128, 72))
			ground.paste(big.convert("RGB"), (0, 0), big.point(lambda i: 255 if i else 0, "1"))
			previews.append(ground)
		(folder / "sprites.json").write_text(json.dumps(layout, indent=1) + "\n")
		canvas = Image.new("RGB", (sum(p.width for p in previews) + 16 * len(previews), max(p.height for p in previews)), (80, 120, 80))
		x = 0
		for p in previews:
			canvas.paste(p, (x, 0))
			x += p.width + 16
		canvas.save(folder / "preview.png")
		print(f"{name}: cut")


def main() -> None:
	if len(sys.argv) == 4 and sys.argv[1] == "draw":
		draw_candidates(sys.argv[2], int(sys.argv[3]))
	elif len(sys.argv) == 2 and sys.argv[1] == "cut":
		cut_all()
	else:
		raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
