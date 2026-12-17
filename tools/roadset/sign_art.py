"""Road signs on a post drawn by an image model from a sketch, and cut into sprites at every zoom, for zebra_sign.py and
truck_sign.py.

A sheet holds one sign for an X road and one for a Y road on magenta, at `scale` times a normal zoom pixel. Each sign's
panel stands across its road and faces the camera, so on an X road it spans the y axis and on a Y road the x axis.
"""
import json
import os
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api  # noqa: E402

from junction_sprites import ZOOMS, palette_rgb  # noqa: E402

KEY = (255, 0, 255)
AXES = ("x", "y")


@dataclass(frozen=True)
class SignSheet:
	"""Where one tool's two signs sit in its sketch and what the cut may use.

	`feet` is each sign's post foot in picture pixels. `box_left`, `box_width` and `box_top` bound a cut sprite in normal
	zoom pixels from the foot, the top above it. `slots` are the DOS palette slots the cut may use.
	"""
	name: str
	art: Path
	size: tuple[int, int]
	scale: int
	feet: dict[str, tuple[int, int]]
	post_top: float
	box_left: float
	box_width: int
	box_top: float
	slots: tuple[int, ...]


def panel_point(axis: str, along: float, height: float) -> tuple[float, float]:
	"""A point of a sign's panel in normal zoom screen pixels from the post's foot.

	The panel stands across the road, so on an X road it spans the y axis, 2 pixels right and 1 down a unit, and on a Y
	road the x axis, 2 left and 1 down.
	"""
	return (2 * along, along - height) if axis == "x" else (-2 * along, along - height)


def to_picture(sheet: SignSheet, foot: tuple[int, int], point: tuple[float, float]) -> tuple[float, float]:
	return foot[0] + point[0] * sheet.scale, foot[1] + point[1] * sheet.scale


def panel_polygon(sheet: SignSheet, axis: str, points: list[tuple[float, float]]) -> list[tuple[float, float]]:
	"""Panel points given as (along, height) in the sketch's picture pixels."""
	foot = sheet.feet[axis]
	return [to_picture(sheet, foot, panel_point(axis, along, height)) for along, height in points]


def draw_post(sheet: SignSheet, draw: ImageDraw.ImageDraw, axis: str) -> None:
	foot = sheet.feet[axis]
	half = sheet.scale * 0.5
	draw.rectangle([foot[0] - half, foot[1] - sheet.scale * sheet.post_top, foot[0] + half, foot[1]], fill=(120, 120, 124))


def draw_candidates(sheet: SignSheet, sketch: Image.Image, prompt: str, count: int, model: str) -> None:
	"""Saves @p sketch as the sheet's reference.png and has @p model redraw it @p count times into <INDSETS_WORK>/gemini."""
	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	sheet.art.mkdir(parents=True, exist_ok=True)
	sketch.save(sheet.art / "reference.png")
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{sheet.name}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, [sketch], out / f"{sheet.name}_{n}.png", work / "gemini_ledger.jsonl", "16:9", model=model)


def opaque(picture: np.ndarray) -> np.ndarray:
	"""Pixels that are not the magenta key, which the model draws a little off."""
	key = np.array(KEY, float)
	return np.linalg.norm(picture - key, axis=-1) > 90


def bbox(mask: np.ndarray) -> tuple[int, int, int, int]:
	rows, columns = np.nonzero(mask)
	return columns.min(), rows.min(), columns.max() + 1, rows.max() + 1


def register(sheet: SignSheet, picture: np.ndarray, reference: np.ndarray, axis: str) -> tuple[float, float, float]:
	"""Where the model drew a sign: the picture's scale over the sketch's and its post foot, from each half's opaque box."""
	half = slice(0, sheet.size[0] // 2) if axis == "x" else slice(sheet.size[0] // 2, sheet.size[0])
	ref_box = bbox(opaque(reference)[:, half])
	pic_box = bbox(opaque(picture)[:, half])
	scale = ((pic_box[2] - pic_box[0]) / (ref_box[2] - ref_box[0]) + (pic_box[3] - pic_box[1]) / (ref_box[3] - ref_box[1])) / 2
	foot = sheet.feet[axis]
	offset = half.start
	foot_x = pic_box[0] + (foot[0] - offset - ref_box[0]) * scale + offset
	foot_y = pic_box[1] + (foot[1] - ref_box[1]) * scale
	return scale, foot_x, foot_y


def block_slot(sheet: SignSheet, picture: np.ndarray, mask: np.ndarray, allowed: np.ndarray, x0: float, y0: float, step: float) -> int:
	"""The palette slot of the sprite pixel covering the picture's block from (@p x0, @p y0) @p step wide: the commonest
	allowed colour in it, or clear where the key covers most of it."""
	ys = slice(max(int(round(y0)), 0), max(int(round(y0 + step)), 1))
	xs = slice(max(int(round(x0)), 0), max(int(round(x0 + step)), 1))
	block = mask[ys, xs]
	if block.size == 0 or block.mean() < 0.5:
		return 0
	# The most common colour, not the mean, so the panel keeps its strong colour where symbol pixels mix in.
	colours = picture[ys, xs][block]
	nearest = np.argmin(np.linalg.norm(colours[:, None, :] - allowed[None, :, :], axis=2), axis=1)
	return sheet.slots[int(np.bincount(nearest).argmax())]


def cut(sheet: SignSheet, picture: np.ndarray, zoom: int, palette: np.ndarray, placed: tuple[float, float, float]) -> tuple[Image.Image, int, int]:
	"""One sign at @p zoom: each sprite pixel the commonest slot of its block of the picture, clear where the key covers most of it."""
	scale, foot_x, foot_y = placed
	step = sheet.scale * scale / zoom
	mask = opaque(picture)
	left, top = int(np.floor(sheet.box_left * zoom)), int(np.floor(-sheet.box_top * zoom))
	# Rows run from the box top down to row 0, the ground row the game stands the sprite on.
	width, height = sheet.box_width * zoom, 1 - top
	indices = np.zeros((height, width), np.uint8)
	allowed = palette[list(sheet.slots)]
	# A post one normal zoom pixel wide stands centred on the foot, so at an odd zoom the pixel grid sits half a pixel over.
	shift = 0.5 if zoom % 2 else 0.0
	for row in range(height):
		for column in range(width):
			x0 = foot_x + (left + column - shift) * step
			# Row 0 takes the block ending at the foot, the post's last.
			y0 = foot_y + (top + row - 1) * step
			indices[row, column] = block_slot(sheet, picture, mask, allowed, x0, y0, step)
	image = Image.fromarray(indices, "P")
	box = image.getbbox()
	return image.crop(box), left + box[0], top + box[1]


def cut_all(sheet: SignSheet) -> None:
	"""Cuts the sheet's picked picture into sprites.png, sprites_2x.png, sprites_4x.png, sprites.json and preview.png."""
	picked = Image.open(sheet.art / "gemini_picked.png").convert("RGB").resize(sheet.size, Image.Resampling.LANCZOS)
	picture = np.asarray(picked).astype(float)
	reference = np.asarray(Image.open(sheet.art / "reference.png").convert("RGB")).astype(float)
	palette_list = palette_rgb()
	palette = np.array(palette_list, float)
	flat_palette = [value for colour in palette_list for value in colour]
	layout: dict[str, dict[str, list[int]]] = {axis: {} for axis in AXES}
	previews = []
	for zoom in ZOOMS:
		cuts = {axis: cut(sheet, picture, zoom, palette, register(sheet, picture, reference, axis)) for axis in AXES}
		gap = 4
		width = sum(image.width for image, _, _ in cuts.values()) + 3 * gap
		height = max(image.height for image, _, _ in cuts.values()) + 2 * gap
		sprites = Image.new("P", (width, height), 0)
		sprites.putpalette(flat_palette)
		x = gap
		for axis, (image, xoffs, yoffs) in cuts.items():
			sprites.paste(image, (x, gap))
			layout[axis][str(zoom)] = [x, gap, image.width, image.height, xoffs, yoffs]
			x += image.width + gap
		sprites.save(sheet.art / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"))
		big = sprites.resize((sprites.width * 8 // zoom, sprites.height * 8 // zoom), Image.Resampling.NEAREST)
		ground = Image.new("RGB", big.size, (96, 128, 72))
		ground.paste(big.convert("RGB"), (0, 0), big.point(lambda i: 255 if i else 0, "1"))
		previews.append(ground)
	(sheet.art / "sprites.json").write_text(json.dumps(layout, indent=1) + "\n")
	canvas = Image.new("RGB", (sum(p.width for p in previews) + 16 * len(previews), max(p.height for p in previews)), (80, 120, 80))
	x = 0
	for p in previews:
		canvas.paste(p, (x, 0))
		x += p.width + 16
	canvas.save(sheet.art / "preview.png")


def load_signs(art: Path, stem: str = "sprites") -> list[dict[int, tuple[Image.Image, int, int]]]:
	"""The cut signs in @p art's @p stem sheets for an X and a Y road, as grf items: per zoom, the sprite and its offsets."""
	layout = json.loads((art / f"{stem}.json").read_text())
	result = []
	for axis in AXES:
		zoomed: dict[int, tuple[Image.Image, int, int]] = {}
		for zoom in ZOOMS:
			sprites = Image.open(art / (f"{stem}.png" if zoom == 1 else f"{stem}_{zoom}x.png"))
			left, top, width, height, xoffs, yoffs = layout[axis][str(zoom)]
			zoomed[zoom] = (sprites.crop((left, top, left + width, top + height)), xoffs, yoffs)
		result.append(zoomed)
	return result


def main(sheet: SignSheet, sketch: Callable[[], Image.Image], prompt: str, model: str, usage: str) -> None:
	if len(sys.argv) == 3 and sys.argv[1] == "draw":
		draw_candidates(sheet, sketch(), prompt, int(sys.argv[2]), model)
	elif len(sys.argv) == 2 and sys.argv[1] == "cut":
		cut_all(sheet)
	elif len(sys.argv) == 2 and sys.argv[1] == "sketch":
		sheet.art.mkdir(parents=True, exist_ok=True)
		sketch().save(sheet.art / "reference.png")
	else:
		raise SystemExit(usage)
