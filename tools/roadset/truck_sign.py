# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Has Seedream draw the old centre's no-trucks sign on its post, and cuts it into the sprites cobble_sprites.py packs
(DESIGN.md Trucks off the old centre).

The sign is the Vienna Convention C,3e roundel: a white disc in a red ring with a black lorry, on a grey post.
`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run truck_sign.py draw <count>` sketches the sign for an X road and
for a Y road on magenta, saves the sketch as art/truck_sign/reference.png and sends it to Seedream, saving
<work>/gemini/truck_sign_<n>.png. `sketch` saves the sketch alone. Copy the pick to art/truck_sign/gemini_picked.png.
`uv run truck_sign.py cut` cuts the pick into sprites.png, sprites_2x.png, sprites_4x.png, sprites.json and preview.png.
`uv run truck_sign.py plate` cuts the pick's disc alone, shrunk to hang on a traffic light post, into plate.png,
plate_2x.png, plate_4x.png, plate.json and plate_preview.png.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from junction_sprites import ZOOMS, palette_rgb
from sign_art import AXES, KEY, SignSheet, block_slot, draw_post, main, opaque, panel_polygon, register

import gemini_api  # noqa: E402, sign_art puts tools/industrysets on the path

ROOT = Path(__file__).resolve().parents[2]
# The disc in normal zoom pixels from the post's foot: its half width along the road crossing it in tile units, its
# half height and its centre's height. A unit runs 2 pixels across the screen, so these look round.
DISC_HALF = 1.75
DISC_HALF_HEIGHT = 3.6
DISC_MIDDLE = 10.5
RING = 0.3
SHEET = SignSheet(
	name="truck_sign", art=ROOT / "art/truck_sign", size=(1376, 768), scale=24, feet={"x": (440, 620), "y": (936, 620)},
	post_top=DISC_MIDDLE, box_left=-4, box_width=9, box_top=DISC_MIDDLE + DISC_HALF_HEIGHT + 2,
	slots=(*range(1, 16), *range(178, 185)),
)

PROMPT = """Redraw this sketch as clean pixel art for the transport game OpenTTD, keeping everything exactly where the sketch puts it and exactly as big.
It shows two European "no goods vehicles" road signs (Vienna Convention sign C,3e: a round white disc with a thick red ring and a black side view of a lorry in the middle, cab on the left), each on a thin grey metal post, seen from above at the game's isometric angle. The left sign faces one way and the right one the other, so each round disc is drawn as the slanted ellipse the sketch shows.
Keep the ring a strong pure red and the inside clean white. Keep the lorry a crisp solid black silhouette exactly as sketched: a short cab with a small white window on the left, a thin white gap, a tall box body on the right, a chassis line under both and two round wheels below, with clean white all round it. Keep the post one thin grey pole with a slight highlight. No plate under the sign.
Use flat colours and crisp pixel edges, no anti-aliasing into the background, no shadow on the ground, no ground at all. Keep the background the same flat magenta (#FF00FF) everywhere outside the two signs. Draw nothing else."""


def ellipse(scale: float) -> list[tuple[float, float]]:
	"""The disc's rim shrunk by @p scale, as (along, height) points."""
	steps = 48
	return [
		(DISC_HALF * scale * math.cos(2 * math.pi * n / steps), DISC_MIDDLE + DISC_HALF_HEIGHT * scale * math.sin(2 * math.pi * n / steps))
		for n in range(steps)
	]


def lorry(axis: str) -> tuple[list[list[tuple[float, float]]], list[tuple[float, float]]]:
	"""The lorry's dark parts (cab, box body, chassis, wheels) and its cab window as (along, height) polygons, its cab on
	the screen's left on either axis."""
	# Along runs right on screen on an X road and left on a Y road.
	flip = 1 if axis == "x" else -1
	m = DISC_MIDDLE
	cab = [(-0.95, m - 0.7), (-0.5, m - 0.7), (-0.5, m + 0.55), (-0.8, m + 0.55), (-0.95, m + 0.15)]
	body = [(-0.35, m - 0.6), (0.95, m - 0.6), (0.95, m + 1.15), (-0.35, m + 1.15)]
	chassis = [(-0.95, m - 0.95), (0.95, m - 0.95), (0.95, m - 0.6), (-0.95, m - 0.6)]
	wheels = [[(c - 0.2, m - 1.45), (c + 0.2, m - 1.45), (c + 0.2, m - 0.9), (c - 0.2, m - 0.9)] for c in (-0.68, 0.62)]
	window = [(-0.88, m + 0.0), (-0.6, m + 0.0), (-0.6, m + 0.4), (-0.78, m + 0.4), (-0.88, m + 0.2)]

	def flipped(shape: list[tuple[float, float]]) -> list[tuple[float, float]]:
		return [(flip * along, height) for along, height in shape]

	return [flipped(shape) for shape in [cab, body, chassis, *wheels]], flipped(window)


def sketch() -> Image.Image:
	image = Image.new("RGB", SHEET.size, KEY)
	draw = ImageDraw.Draw(image)
	for axis in SHEET.feet:
		draw_post(SHEET, draw, axis)
		draw.polygon(panel_polygon(SHEET, axis, ellipse(1.0)), fill=(210, 16, 24))
		draw.polygon(panel_polygon(SHEET, axis, ellipse(1.0 - RING)), fill=(250, 250, 250))
		dark, window = lorry(axis)
		for shape in dark:
			draw.polygon(panel_polygon(SHEET, axis, shape), fill=(20, 20, 20))
		draw.polygon(panel_polygon(SHEET, axis, window), fill=(250, 250, 250))
	return image


# The plate on a lit junction's light post, in normal zoom pixels: its width, and where its box sits from the post's
# foot, right of the pole's pixel column and touching the vehicle head's bottom. Where the walk head hangs on the right,
# the engine moves it left by its width plus the pole's pixel. A world move shifts 2 pixels a unit, so that sum must be
# even and PLATE_WIDTH stays odd.
PLATE_WIDTH = 5
PLATE_LEFT = 1
PLATE_TOP = -7
PLATE_SHRINK = PLATE_WIDTH / (4 * DISC_HALF)


def in_disc(axis: str, x: float, y: float) -> bool:
	"""Whether the point @p x, @p y in normal zoom pixels from the sign's foot lies on its disc. The plate keeps only these pixels and leaves the post out."""
	along = x / 2 if axis == "x" else -x / 2
	height = along - y
	return (along / DISC_HALF) ** 2 + ((height - DISC_MIDDLE) / DISC_HALF_HEIGHT) ** 2 <= 1.1


def cut_plate(picture: np.ndarray, axis: str, zoom: int, allowed: np.ndarray, placed: tuple[float, float, float]) -> Image.Image:
	"""The disc of the sign for @p axis at @p zoom, shrunk by PLATE_SHRINK into a box PLATE_WIDTH pixels wide."""
	scale, foot_x, foot_y = placed
	step = SHEET.scale * scale / (zoom * PLATE_SHRINK)
	mask = opaque(picture)
	# The disc's screen height: its rim runs along the road's slant as it climbs.
	half_height = math.hypot(DISC_HALF, DISC_HALF_HEIGHT) * PLATE_SHRINK
	width, height = PLATE_WIDTH * zoom, math.ceil(2 * half_height) * zoom
	indices = np.zeros((height, width), np.uint8)
	for row in range(height):
		for column in range(width):
			# The pixel's corner in the sign's normal zoom pixels from its foot, the disc's middle on the box's.
			x = (column - width / 2) / (zoom * PLATE_SHRINK)
			y = (row - height / 2) / (zoom * PLATE_SHRINK) - DISC_MIDDLE
			middle = 0.5 / (zoom * PLATE_SHRINK)
			if not in_disc(axis, x + middle, y + middle):
				continue
			x0 = foot_x + x * SHEET.scale * scale
			y0 = foot_y + y * SHEET.scale * scale
			indices[row, column] = block_slot(SHEET, picture, mask, allowed, x0, y0, step)
	return Image.fromarray(indices, "P")


def cut_plates() -> None:
	"""Cuts the picked picture's discs into the plates, one sheet a zoom, plate.json giving each place and offsets."""
	picked = Image.open(SHEET.art / "gemini_picked.png").convert("RGB").resize(SHEET.size, Image.Resampling.LANCZOS)
	picture = np.asarray(picked).astype(float)
	reference = np.asarray(Image.open(SHEET.art / "reference.png").convert("RGB")).astype(float)
	palette_list = palette_rgb()
	allowed = np.array(palette_list, float)[list(SHEET.slots)]
	flat_palette = [value for colour in palette_list for value in colour]
	layout: dict[str, dict[str, list[int]]] = {axis: {} for axis in AXES}
	previews = []
	for zoom in ZOOMS:
		plates = {axis: cut_plate(picture, axis, zoom, allowed, register(SHEET, picture, reference, axis)) for axis in AXES}
		gap = 4
		sheet = Image.new("P", (sum(plate.width for plate in plates.values()) + 3 * gap, max(plate.height for plate in plates.values()) + 2 * gap), 0)
		sheet.putpalette(flat_palette)
		x = gap
		for axis, plate in plates.items():
			sheet.paste(plate, (x, gap))
			layout[axis][str(zoom)] = [x, gap, plate.width, plate.height, PLATE_LEFT * zoom, PLATE_TOP * zoom]
			x += plate.width + gap
		sheet.save(SHEET.art / ("plate.png" if zoom == 1 else f"plate_{zoom}x.png"))
		big = sheet.resize((sheet.width * 8 // zoom, sheet.height * 8 // zoom), Image.Resampling.NEAREST)
		ground = Image.new("RGB", big.size, (96, 128, 72))
		ground.paste(big.convert("RGB"), (0, 0), big.point(lambda i: 255 if i else 0, "1"))
		previews.append(ground)
	(SHEET.art / "plate.json").write_text(json.dumps(layout, indent=1) + "\n")
	canvas = Image.new("RGB", (sum(p.width for p in previews) + 16 * len(previews), max(p.height for p in previews)), (80, 120, 80))
	x = 0
	for preview in previews:
		canvas.paste(preview, (x, 0))
		x += preview.width + 16
	canvas.save(SHEET.art / "plate_preview.png")


if __name__ == "__main__":
	if sys.argv[1:] == ["plate"]:
		cut_plates()
	else:
		main(SHEET, sketch, PROMPT, gemini_api.SEEDREAM, __doc__)
