# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Sends Gemini the paved town crossroads with a look's markings sketched on it, for junction_sprites.py to cut.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run junction_mockup.py <option> <count>` draws OpenGFX's X junction
at REFERENCE_SCALE times size on blue with the look's guides, saves it as art/road_junctions/<option>/reference.png,
sends it with the look's prompt and saves <work>/gemini/junction_<option>_<n>.png. A count of 0 writes only the
reference. Copy the pick to art/road_junctions/<option>/gemini_picked.png.
"""
import argparse
import os
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

from junction_sprites import (
	ARMS, ART, REFERENCE_AT, REFERENCE_SCALE, REFERENCE_SIZE, ROAD_FROM, ROAD_TO, Sprite, arm_area, clean_ground,
	middle_reach, ogfx_sprites, palette_rgb,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api  # noqa: E402

X_JUNCTION = 1315
BLUE = (0, 0, 255)
SKETCH_WHITE = (240, 240, 236)
SKETCH_YELLOW = (240, 190, 20)
# Each plateau's top, then its ramp faces: the bottom left one lit, the bottom right one in shade, the far ones between.
PLATEAU_SKETCHES = {
	"plateau_red": ((178, 64, 54), (214, 104, 88), (124, 40, 34), (150, 52, 44)),
	"plateau_setts": ((184, 182, 176), (214, 212, 206), (128, 126, 122), (156, 154, 150)),
}
RAMP_DEPTH = 0.7

# Tile units across the road. Bars repeat every 1.5 units, 3 pixel rows at normal zoom, so each bar there gets the same
# rows. Six bars span the road between the corner pavements.
ZEBRA_FROM, ZEBRA_BAR, ZEBRA_GAP, ZEBRA_COUNT = 3.8, 0.9, 0.6, 6
# Tile units from an arm's tile edge inward.
ZEBRA_DEPTH = (0.25, 2.75)
LINE = 0.45
CENTRE = 8.0
# Where each lane guide dash starts along its road, 0.9 units long.
LANE_DASHES = (3.8, 5.4, 9.7, 11.3)

Colour = tuple[int, int, int]
Quad = list[tuple[float, float]]
Shapes = list[tuple[Quad, Colour]]


def tile_to_image(x: float, y: float) -> tuple[float, float]:
	"""A ground point's place in a 64x31 ground sprite at offset (-31, 0), in pixels, the inverse of tile_points."""
	return 2 * (y - x) + 32, x + y - 0.5


def band(axis: str, along: tuple[float, float], across: tuple[float, float]) -> Quad:
	"""A rectangle of road between @p along and @p across, its long side on @p axis."""
	(a0, a1), (c0, c1) = along, across
	corners = [(a0, c0), (a1, c0), (a1, c1), (a0, c1)]
	return corners if axis == "x" else [(c, a) for a, c in corners]


def zebra() -> Shapes:
	shapes = []
	for axis, edge in ARMS.values():
		along = ZEBRA_DEPTH if edge == 0 else (edge - ZEBRA_DEPTH[1], edge - ZEBRA_DEPTH[0])
		for n in range(ZEBRA_COUNT):
			start = ZEBRA_FROM + n * (ZEBRA_BAR + ZEBRA_GAP)
			shapes.append((band(axis, along, (start, start + ZEBRA_BAR)), SKETCH_WHITE))
	return shapes


def box_outline(inset: float, width: float, colour: Colour) -> Shapes:
	low, high = ROAD_FROM + inset, ROAD_TO - inset
	return [
		(band("x", (low, high), (low, low + width)), colour),
		(band("x", (low, high), (high - width, high)), colour),
		(band("y", (low, high), (low, low + width)), colour),
		(band("y", (low, high), (high - width, high)), colour),
	]


def sketch_plain() -> Shapes:
	return []


def sketch_boxed_x() -> Shapes:
	"""A yellow box round the junction middle with corner to corner lines, which show as a cross in the game's view."""
	low, high, half = ROAD_FROM + 0.2, ROAD_TO - 0.2, LINE / 2
	diagonal_a = [(low + half, low - half), (high + half, high - half), (high - half, high + half), (low - half, low + half)]
	diagonal_b = [(low - half, high - half), (high - half, low - half), (high + half, low + half), (low + half, high + half)]
	return [*box_outline(0.2, LINE, SKETCH_YELLOW), (diagonal_a, SKETCH_YELLOW), (diagonal_b, SKETCH_YELLOW)]


def sketch_lane_box() -> Shapes:
	"""A white box round the junction middle with each road's centre line carried through it in short dashes.

	The dashes leave the very middle clear, where the two lines would cross into a blot.
	"""
	shapes = box_outline(0.2, LINE, SKETCH_WHITE)
	for axis in ("x", "y"):
		for start in LANE_DASHES:
			shapes.append((band(axis, (start, start + 0.9), (CENTRE - LINE / 2, CENTRE + LINE / 2)), SKETCH_WHITE))
	return shapes


def ramp(side: str) -> Quad:
	"""The ramp band inside the junction middle along one side: ne and sw run across x, nw and se across y."""
	axis, edge = ARMS[side]
	along = (ROAD_FROM, ROAD_FROM + RAMP_DEPTH) if edge == 0 else (ROAD_TO - RAMP_DEPTH, ROAD_TO)
	return band(axis, along, (ROAD_FROM, ROAD_TO))


def plateau(look: str) -> Shapes:
	"""The junction middle as a raised square in the look's top colour, each ramp face shaded as the light falls on it."""
	top, lit, shade, far = PLATEAU_SKETCHES[look]
	return [
		(band("x", (ROAD_FROM, ROAD_TO), (ROAD_FROM, ROAD_TO)), top),
		(ramp("ne"), far), (ramp("nw"), far), (ramp("sw"), lit), (ramp("se"), shade),
	]


def sketch_plateau_red() -> Shapes:
	return plateau("plateau_red")


def sketch_plateau_setts() -> Shapes:
	return plateau("plateau_setts")


@dataclass
class Look:
	sketch: Callable[[], Shapes]
	prompt: str


COMMON = (
	"This picture shows one flat crossroads tile from the video game OpenTTD, seen from above in the game's 2:1 "
	"isometric view, on a plain blue background. Grey asphalt roads meet between four light grey pavement corners. The "
	"road markings are sketched on it as guides. Redraw only the road markings, as crisp, clean, sharp edged road paint "
	"in the style of a tidy European town, exactly where the guides are, keeping their size, count, spacing and "
	"direction. {look} Keep everything else exactly as it is: the asphalt, the pavement corners, the tile's diamond "
	"shape, its size and place in the picture, and the plain flat blue background. Add nothing else: no cars, people, "
	"kerbs, shadows, text, borders, extra roads, extra tiles or extra lines, and no change of view angle. Draw the paint "
	"at full resolution with thin straight edges, not as chunky pixel blocks."
)
ZEBRA_PROMPT = (
	"Each of the four road arms has a white zebra crossing near the tile edge: six white bars side by side across the "
	"road, each bar running along the direction of traffic, with dark asphalt gaps between them a little narrower than "
	"the bars."
)

PLATEAU_PROMPT = (
	" The square middle of the junction is a raised traffic calming plateau, a flat top a hand's height above the road "
	"surfaced in {surface}, filling the sketched square edge to edge. A short ramp runs down on each of its four sides, "
	"where the sketch shades it: the ramp facing the bottom left catches the light and is lighter, the one facing the "
	"bottom right is in shade and darker, so the square clearly reads as raised. The zebra crossings stay on the grey "
	"asphalt outside the plateau."
)

LOOKS = {
	"plain": Look(sketch_plain, ZEBRA_PROMPT),
	"boxed_x": Look(
		sketch_boxed_x,
		ZEBRA_PROMPT + " The square middle of the junction is a yellow box junction: a thin solid yellow line all round "
		"it and two thin solid yellow lines from corner to corner, which show as a large plus sign in this view.",
	),
	"lane_box": Look(
		sketch_lane_box,
		ZEBRA_PROMPT + " The square middle of the junction has a thin solid white line all round it, and short white "
		"dashes carry each road's centre line straight through the middle as guide lines.",
	),
	"plateau_red": Look(
		sketch_plateau_red,
		ZEBRA_PROMPT + PLATEAU_PROMPT.format(surface="smooth red asphalt, a clean bright brick red like Dutch red asphalt "
		"cycle paths, even in colour with a fine asphalt grain and no bricks, joints or pattern"),
	),
	"plateau_setts": Look(
		sketch_plateau_setts,
		ZEBRA_PROMPT + PLATEAU_PROMPT.format(surface="pale grey granite setts, small square stones in straight rows with "
		"fine joints, close to the colour of the pavement corners, like a shared space town square"),
	),
}


def reference(look: Look, ground: Sprite) -> Image.Image:
	"""The X junction at REFERENCE_SCALE on blue: the cleaned OpenGFX ground smoothed up, the look's guides drawn sharp."""
	image, _, _ = clean_ground(ground, tuple(ARMS), arm_area(tuple(ARMS)) | middle_reach())
	palette = palette_rgb()
	rgb = Image.new("RGB", image.size)
	rgb.putdata([palette[i] for i in image.get_flattened_data()])
	size = (image.width * REFERENCE_SCALE, image.height * REFERENCE_SCALE)
	smooth = rgb.resize(size, Image.Resampling.BICUBIC).filter(ImageFilter.GaussianBlur(REFERENCE_SCALE / 3))
	# Four times over and down again, so the guides' diagonal edges come out smooth.
	over = 4
	sketch = smooth.resize((size[0] * over, size[1] * over), Image.Resampling.NEAREST)
	draw = ImageDraw.Draw(sketch)
	scale = REFERENCE_SCALE * over
	for quad, colour in [*look.sketch(), *zebra()]:
		draw.polygon([(px * scale, py * scale) for px, py in (tile_to_image(*corner) for corner in quad)], fill=colour)
	tile = sketch.resize(size, Image.Resampling.LANCZOS)
	mask = image.point(lambda i: 255 if i else 0, "L").resize(size, Image.Resampling.NEAREST)
	canvas = Image.new("RGB", REFERENCE_SIZE, BLUE)
	canvas.paste(tile, REFERENCE_AT, mask)
	return canvas


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("option", choices=sorted(LOOKS))
	parser.add_argument("count", type=int)
	args = parser.parse_args()
	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	picture = reference(LOOKS[args.option], ogfx_sprites()[X_JUNCTION])
	(ART / args.option).mkdir(parents=True, exist_ok=True)
	picture.save(ART / args.option / "reference.png")
	prompt = COMMON.format(look=LOOKS[args.option].prompt)
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"junction_{args.option}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + args.count):
		gemini_api.redraw(prompt, [picture], out / f"junction_{args.option}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


if __name__ == "__main__":
	main()
