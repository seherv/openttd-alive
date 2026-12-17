# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Has Gemini draw the shipped light post turned to face its traffic, four posts a picture, and cuts them into the sprites
light_sprites.py packs.

A lit junction arm's post faces the vehicles coming in by it, and its pedestrian head faces across the arm, toward the
walkers on the far kerb. The kerb a post stands on, and so the way its pedestrian head turns, follows the driving side,
so each side has its own picture. An arm vehicles only leave by, the far end of a one-way road, gets a post with the
pedestrian head alone, from a third picture. `INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run light_views.py draw
<sheet> <count>` sketches a sheet's four posts on magenta, saves the sketch as art/traffic_lights/<shipped>/<sheet>
_reference.png and sends it to Gemini with the shipped post's own picture for its look, saving <work>/gemini/
views_<sheet>_<n>.png. Copy the pick to <sheet>_picked.png beside the reference, then `uv run light_views.py cut`.
"""
import json
import os
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from junction_sprites import PAINT_ZOOM, ZOOMS, palette_rgb, scaled
from light_posts import ART, KEY, SCALE, SHIPPED, SIZE, SKETCH_LAMPS, Lamp, cropped, cut_zoom, find_lenses, lit, register

# The arms in DiagDirection order, and the way a head facing each arm's incoming vehicles points, toward them, in tile
# units: x runs down left on screen, y down right.
AXIS_FACINGS = {"ne": (-1.0, 0.0), "se": (0.0, 1.0), "sw": (1.0, 0.0), "nw": (0.0, -1.0)}
ARMS = tuple(AXIS_FACINGS)
# Screen pixels a tile unit moves sideways, so a turned head keeps the front view's width.
ISO = 0.5**0.5
# A diagonal piece arm's heads: n faces up the screen, s toward us. An e or w head would show its face edge on, so it
# turns this far toward the camera to keep its lamps readable.
SIDE_TILT = np.radians(30)
DIAGONAL_FACINGS = {
	"n": (-ISO, -ISO),
	"e": (-np.cos(np.pi / 4 + SIDE_TILT), np.sin(np.pi / 4 + SIDE_TILT)),
	"s": (ISO, ISO),
	"w": (np.sin(np.pi / 4 + SIDE_TILT), -np.cos(np.pi / 4 + SIDE_TILT)),
}
DIAGONAL_ARMS = tuple(DIAGONAL_FACINGS)
FACINGS = AXIS_FACINGS | DIAGONAL_FACINGS
POLE_RADIUS = 0.45
POLE_TOP = 9.0
# A walk post's pole ends just above its head, under a cap.
WALK_POLE_TOP = 7.8
CAP = (150, 152, 156)
# Each head as the front view draws it, the walk head a little lower so a turned vehicle head clears it: width, depth,
# bottom and top in normal zoom pixels above the foot.
VEHICLE_BOX = (2.8, 1.0, 8.2, 15.0)
WALK_BOX = (1.8, 1.0, 3.55, 7.15)
VEHICLE_LAMPS = (("red", 13.85, 0.85), ("amber", 11.6, 0.85), ("green", 9.35, 0.85))
WALK_LAMPS = (("red", 6.2, 0.6), ("green", 4.45, 0.6))
# The front view's black, a face a step lighter for each step toward the light from the upper left.
TOP_SHADE = (60, 60, 62)
LEFT_SHADE = (44, 44, 46)
RIGHT_SHADE = (30, 30, 32)
POLE_LIT = (126, 128, 132)
POLE_SHADE = (98, 100, 104)
FOOT_Y = 724
# Rows above the foot each view's sprite reaches at normal zoom, its top face included.
TOP = -17.0


def turned(arm: str, quarters: int) -> str:
	arms = ARMS if arm in ARMS else DIAGONAL_ARMS
	return arms[(arms.index(arm) + quarters) % 4]


@dataclass(frozen=True)
class View:
	"""One post as a sheet draws it: the way its vehicle head faces, None for a walk post, and its pedestrian head's."""

	vehicle: str | None
	walk: str


# Each sheet's posts left to right. On the right a post stands right of the vehicles coming in, so its pedestrian head
# faces across the arm a quarter turn clockwise from its vehicle head, and on the left anticlockwise. A walk post serves
# an arm on either side, so it comes once per way its head faces.
SHEETS = {
	"right": [View(arm, turned(arm, 1)) for arm in ARMS],
	"left": [View(arm, turned(arm, 3)) for arm in ARMS],
	"walk": [View(None, arm) for arm in ARMS],
	"diagonal_right": [View(arm, turned(arm, 1)) for arm in DIAGONAL_ARMS],
	"diagonal_left": [View(arm, turned(arm, 3)) for arm in DIAGONAL_ARMS],
	"diagonal_walk": [View(None, arm) for arm in DIAGONAL_ARMS],
}
# The cuts light_sprites.py ships, each its sheets in order: the stock arms', then a diagonal piece arm's.
CUTS = {"views": ("right", "left", "walk"), "diagonal_views": ("diagonal_right", "diagonal_left", "diagonal_walk")}


def foot(column: int) -> tuple[float, float]:
	return SIZE[0] * (2 * column + 1) / 8, float(FOOT_Y)


def project(x: float, y: float, height: float) -> tuple[float, float]:
	"""A point in tile units from the pole's foot, raised @p height pixels, in normal zoom pixels from the foot."""
	return (y - x) * ISO, (x + y) * ISO / 2 - height


def visible(facing: str) -> bool:
	"""Whether the camera, looking north from the south, sees the face of a head turned to @p facing."""
	fx, fy = FACINGS[facing]
	return fx + fy > 1e-6


def shade(normal: tuple[float, float]) -> tuple[int, int, int]:
	"""A side face's colour by the way it faces, from the lower left face's to the lower right's."""
	angle = np.arctan2(normal[1], normal[0])
	t = float(np.clip(angle / (np.pi / 2), 0.0, 1.0))
	return tuple(round(a + (b - a) * t) for a, b in zip(LEFT_SHADE, RIGHT_SHADE))


@dataclass(frozen=True)
class Head:
	"""A signal head as a box in tile units round its middle, turned to @p facing, with its lamps on the face that way."""

	facing: str
	middle: tuple[float, float]
	box: tuple[float, float, float, float]
	lamps: tuple[tuple[str, float, float], ...]
	walk: bool

	def axes(self) -> tuple[tuple[float, float], tuple[float, float]]:
		"""The unit way the face points and the unit way across it, in tile units."""
		fx, fy = FACINGS[self.facing]
		return (fx, fy), (-fy, fx)

	def corner(self, along: float, across: float, height: float) -> tuple[float, float]:
		(fx, fy), (ax, ay) = self.axes()
		width, depth = self.box[:2]
		cx, cy = self.middle
		x = cx + fx * along * depth / 2 + ax * across * width / 2
		y = cy + fy * along * depth / 2 + ay * across * width / 2
		return project(x, y, height)

	def faces(self) -> list[tuple[list[tuple[float, float]], tuple[int, int, int]]]:
		"""The top, then each side face turned toward the camera, shaded by the way it faces."""
		low, high = self.box[2:]
		(fx, fy), (ax, ay) = self.axes()
		result = [([self.corner(-1, -1, high), self.corner(1, -1, high), self.corner(1, 1, high), self.corner(-1, 1, high)], TOP_SHADE)]
		sides = ((1, 0, (fx, fy)), (-1, 0, (-fx, -fy)), (0, 1, (ax, ay)), (0, -1, (-ax, -ay)))
		# Lower left faces first, so a lower right face takes the edge they share, as the stock views have it.
		for along, across, normal in sorted(sides, key=lambda side: np.arctan2(side[2][1], side[2][0])):
			if normal[0] + normal[1] <= 1e-6:
				continue
			if along:
				ends = ((along, -1), (along, 1))
			else:
				ends = ((-1, across), (1, across))
			(a0, c0), (a1, c1) = ends
			polygon = [self.corner(a0, c0, low), self.corner(a1, c1, low), self.corner(a1, c1, high), self.corner(a0, c0, high)]
			result.append((polygon, shade(normal)))
		return result

	def lamp_outlines(self) -> list[tuple[str, list[tuple[float, float]]]]:
		"""Each lamp as the round lens on the head's face, seen at the camera's angle, or none from behind."""
		if not visible(self.facing):
			return []
		(fx, fy), across = self.axes()
		cx, cy = self.middle
		depth = self.box[1]
		# The face's middle.
		x, y = cx + fx * depth / 2, cy + fy * depth / 2
		outlines = []
		for colour, height, radius in self.lamps:
			points = []
			for t in np.linspace(0, 2 * np.pi, 48, endpoint=False):
				side = radius * np.cos(t)
				points.append(project(x + across[0] * side, y + across[1] * side, height + radius * np.sin(t)))
			outlines.append((colour, points))
		return outlines

	def squeeze(self) -> float:
		"""The lens's screen width over its height: how far the face turns from the camera."""
		_, (ax, ay) = self.axes()
		return abs(ay - ax) * ISO

	def screen_lamps(self) -> list[Lamp]:
		"""The lamps the camera sees, as the cut finds them: round lenses squeezed sideways by the face's turn."""
		result = []
		for (colour, points), (_, _, radius) in zip(self.lamp_outlines(), self.lamps):
			xs, ys = zip(*points)
			middle_x, middle_y = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
			result.append(Lamp(colour, middle_x, middle_y, radius, self.walk, squeeze=self.squeeze()))
		return result


def heads(view: View) -> list[Head]:
	"""A view's heads, far ones first: the walk head on the pole's side it faces, back to the pole, the vehicle head on top."""
	dx, dy = FACINGS[view.walk]
	offset = POLE_RADIUS + WALK_BOX[1] / 2
	result = [Head(view.walk, (dx * offset, dy * offset), WALK_BOX, WALK_LAMPS, True)]
	if view.vehicle is not None:
		result.append(Head(view.vehicle, (0.0, 0.0), VEHICLE_BOX, VEHICLE_LAMPS, False))
	return result


def view_lamps(view: View) -> list[Lamp]:
	return [lamp for head in heads(view) for lamp in head.screen_lamps()]


def sketch(sheet: str) -> Image.Image:
	image = Image.new("RGB", SIZE, KEY)
	draw = ImageDraw.Draw(image)
	for column, view in enumerate(SHEETS[sheet]):
		fx, fy = foot(column)

		def at(point: tuple[float, float]) -> tuple[float, float]:
			return fx + point[0] * SCALE, fy + point[1] * SCALE

		walk_head, *vehicle_head = heads(view)
		pole_top = POLE_TOP if view.vehicle is not None else WALK_POLE_TOP
		# The walk head behind the pole when it faces away, in front of it when it faces the camera.
		behind = not visible(walk_head.facing)
		order = [walk_head, None] if behind else [None, walk_head]
		for item in order:
			if item is None:
				draw.rectangle([at((-POLE_RADIUS, -pole_top)), at((0.0, 0.0))], fill=POLE_LIT)
				draw.rectangle([at((0.0, -pole_top)), at((POLE_RADIUS, 0.0))], fill=POLE_SHADE)
				if view.vehicle is None:
					draw.ellipse([at((-POLE_RADIUS, -pole_top - POLE_RADIUS / 2)), at((POLE_RADIUS, -pole_top + POLE_RADIUS / 2))], fill=CAP)
				continue
			draw_head(draw, item, at)
		for head in vehicle_head:
			draw_head(draw, head, at)
	return image


def draw_head(draw: ImageDraw.ImageDraw, head: Head, at) -> None:
	for polygon, colour in head.faces():
		draw.polygon([at(point) for point in polygon], fill=colour)
	for colour, outline in head.lamp_outlines():
		draw.polygon([at(point) for point in outline], fill=SKETCH_LAMPS[colour])


FACING_WORDS = {
	"ne": "away from us, up and to the right",
	"nw": "away from us, up and to the left",
	"se": "toward us, down and to the right",
	"sw": "toward us, down and to the left",
	"n": "straight away from us, up the picture",
	"s": "straight toward us, down the picture",
	"e": "to the right, turned only a little toward us",
	"w": "to the left, turned only a little toward us",
}
ORDINALS = ("first", "second", "third", "fourth")


def describe(sheet: str) -> str:
	lines = []
	for ordinal, view in zip(ORDINALS, SHEETS[sheet]):
		walk = f"its small pedestrian head faces {FACING_WORDS[view.walk]}"
		if view.vehicle is None:
			lines.append(f"The {ordinal} post has no main head at all, only a short pole that ends in a small cap just above the pedestrian head, and {walk}.")
		else:
			lines.append(f"The {ordinal} post's main head faces {FACING_WORDS[view.vehicle]}, and {walk}.")
	return "\n".join(lines)


PROMPT = """Redraw the first picture, a sketch, as clean pixel art for the transport game OpenTTD, in the look and muted colours of its OpenGFX graphics, keeping everything exactly where the sketch puts it and exactly as big.
It shows four European traffic light posts side by side, seen from above at the game's isometric view, the same post each time but turned a different way. The second picture shows this post straight from the front: draw that same post, its slim grey pole, its narrow black signal head with three round lenses on top and its smaller black pedestrian head with two lenses lower down, only turned as the sketch turns each one. Like the second picture, no head has visors or hoods over its lenses.
{views}
A head that faces away from us shows only its plain black back and one side, with no lenses. A head that faces toward us shows its lenses on the face the sketch puts them on, seen at an angle, so each round lens looks a little narrow, and its other side plain black.
Every lamp is switched off: draw each lens as dark, unlit glass with only a faint tint of its colour (red at the top, amber in the middle, green at the bottom of the main head; on the small pedestrian head a red lens over a green one), a small dull reflection at most, no glow and no light. Keep each lens exactly where the sketch puts it.
Light comes from the upper left, so a head's top is lightest and its face toward the lower right darkest. Use flat colours with crisp edges, no anti-aliasing into the background, no shadow on the ground, no ground at all, no text. Keep the background the same flat magenta (#FF00FF) everywhere outside the four posts. Draw nothing else."""


def draw_candidates(sheet: str, count: int) -> None:
	# Here, not at the top, so light_sprites.py builds the grf without httpx.
	sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
	import gemini_api

	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	folder = ART / SHIPPED
	picture = sketch(sheet)
	picture.save(folder / f"{sheet}_reference.png")
	front = Image.open(folder / "gemini_picked.png").convert("RGB")
	prompt = PROMPT.format(views=describe(sheet))
	stem = f"views_{sheet}"
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{stem}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, [picture, front], out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


# The lamps each state of a post lights, in ArmLamp order: green, amber, red, then red with the walk lamp.
POST_STATES = (("green", False), ("amber", False), ("red", False), ("red", True))
# A walk post's: the don't walk lamp, then the walk lamp.
WALK_STATES = (("red", False), ("red", True))
# A sprite at each zoom: image, xoffs, yoffs.
Zoomed = dict[int, tuple[Image.Image, int, int]]


def sheet_sprites(sheet: str) -> list[Zoomed]:
	"""A sheet's posts left to right, each in every state it shows, cut from the pick as light_posts.py cuts the front view."""
	folder = ART / SHIPPED
	picture = np.asarray(Image.open(folder / f"{sheet}_picked.png").convert("RGB").resize(SIZE, Image.Resampling.LANCZOS)).astype(float)
	reference = np.asarray(Image.open(folder / f"{sheet}_reference.png").convert("RGB")).astype(float)
	result = []
	for column, view in enumerate(SHEETS[sheet]):
		lamps = view_lamps(view)
		columns = slice(SIZE[0] * column // 4, SIZE[0] * (column + 1) // 4)
		placed = register(picture, reference, columns)
		lenses = find_lenses(picture, lamps, placed)
		cuts = {zoom: cut_zoom(picture, lamps, TOP, zoom, placed, lenses) for zoom in set(PAINT_ZOOM.values())}
		for vehicle, walk in POST_STATES if view.vehicle is not None else WALK_STATES:
			zoomed: Zoomed = {}
			for zoom in ZOOMS:
				cut = cuts[PAINT_ZOOM[zoom]]
				factor = zoom // PAINT_ZOOM[zoom]
				indices = scaled(lit(cut, lamps, PAINT_ZOOM[zoom], vehicle, walk), factor)
				zoomed[zoom] = cropped(indices, cut.left * factor, cut.top * factor)
			result.append(zoomed)
	return result


def view_sprites(stem: str) -> list[Zoomed]:
	"""A cut's post sprites in slot order: its right sheet's then its left's, each arm's states, then its walk posts'."""
	return [sprite for sheet in CUTS[stem] for sprite in sheet_sprites(sheet)]


def cut_all() -> None:
	"""Cuts each cut with picks for all its sheets."""
	for stem, sheets in CUTS.items():
		if all((ART / SHIPPED / f"{sheet}_picked.png").exists() for sheet in sheets):
			cut(stem)


def cut(stem: str) -> None:
	"""Writes a cut's sprites as one sheet a zoom, <stem>.json giving each sprite's place and offsets, and a preview."""
	folder = ART / SHIPPED
	palette = [value for colour in palette_rgb() for value in colour]
	sprites = view_sprites(stem)
	layout: dict[str, dict[str, list[int]]] = {}
	gap = 4
	for zoom in ZOOMS:
		width = sum(sprite[zoom][0].width for sprite in sprites) + gap * (len(sprites) + 1)
		height = max(sprite[zoom][0].height for sprite in sprites) + 2 * gap
		sheet = Image.new("P", (width, height), 0)
		sheet.putpalette(palette)
		x = gap
		for n, sprite in enumerate(sprites):
			image, xoffs, yoffs = sprite[zoom]
			sheet.paste(image, (x, gap))
			layout.setdefault(str(n), {})[str(zoom)] = [x, gap, image.width, image.height, xoffs, yoffs]
			x += image.width + gap
		sheet.save(folder / (f"{stem}.png" if zoom == 1 else f"{stem}_{zoom}x.png"))
	(folder / f"{stem}.json").write_text(json.dumps(layout, indent=1) + "\n")
	preview(sprites, palette, folder / f"{stem}_preview.png")
	print(f"{len(sprites)} {stem} sprites cut")


def preview(sprites: list[Zoomed], palette: list[int], out: Path) -> None:
	"""Each sprite at 2x, drawn 4 times size on grass by its offsets, so posts stand on one line: a row each sheet."""
	cell, foot_row, zoom, size = 24, 36, 2, 4
	rows = [sprites[:16], sprites[16:32], sprites[32:]]
	canvas = Image.new("RGB", (cell * 16 * size, (foot_row + 4) * len(rows) * size), (96, 128, 72))
	for r, row in enumerate(rows):
		for n, sprite in enumerate(row):
			image, xoffs, yoffs = sprite[zoom]
			image = image.copy()
			image.putpalette(palette)
			x = (n * cell + cell // 2 + xoffs) * size
			y = (r * (foot_row + 4) + foot_row + yoffs) * size
			big = image.resize((image.width * size, image.height * size), Image.Resampling.NEAREST)
			canvas.paste(big.convert("RGB"), (x, y), big.point(lambda i: 255 if i else 0, "1"))
	canvas.save(out)


def main() -> None:
	if len(sys.argv) == 4 and sys.argv[1] == "draw":
		draw_candidates(sys.argv[2], int(sys.argv[3]))
	elif len(sys.argv) == 2 and sys.argv[1] == "cut":
		cut_all()
	else:
		raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
