# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Has Gemini draw the zebra crossing's blue sign on its post, and cuts it into the sprites light_sprites.py packs.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run zebra_sign.py draw <count>` sketches both signs on magenta at
SCALE times a normal zoom pixel, the sign for an X road and for a Y road, saves the sketch as art/zebra_sign/reference.png
and sends it to Gemini, saving <work>/gemini/zebra_sign_<n>.png. Copy the pick to art/zebra_sign/gemini_picked.png.
`uv run zebra_sign.py cut` cuts the pick into sprites.png, sprites_2x.png, sprites_4x.png, sprites.json (each
sign's place in each sheet and its offsets) and preview.png, every sprite's foot at its post's foot.
"""
from pathlib import Path

from PIL import Image, ImageDraw

from sign_art import KEY, SignSheet, draw_post, main, panel_polygon

import gemini_api  # noqa: E402, sign_art puts tools/industrysets on the path

ROOT = Path(__file__).resolve().parents[2]
# A sign in normal zoom pixels from its post's foot: the post's height and the panel's half width along the road
# crossing it and its bottom and top heights.
POST_TOP = 13.0
PANEL_HALF = 1.75
PANEL_FROM, PANEL_TO = 9.0, 13.5
# DOS palette slots the cut may use: the blue ramp for the panel, greys and whites for the post, symbol and rim.
SHEET = SignSheet(
	name="zebra_sign", art=ROOT / "art/zebra_sign", size=(1376, 768), scale=24, feet={"x": (440, 620), "y": (936, 620)},
	post_top=POST_TOP, box_left=-3, box_width=8, box_top=POST_TOP + 2, slots=(*range(1, 16), *range(144, 154)),
)

PROMPT = """Redraw this sketch as clean pixel art for the transport game OpenTTD, keeping everything exactly where the sketch puts it and exactly as big.
It shows two European pedestrian crossing signs (the blue square sign with a white triangle and a black walking figure on a zebra crossing), each on a thin grey metal post, seen from above at the game's isometric angle. The left sign faces one way and the right one the other, so each square panel is drawn as the slanted parallelogram the sketch shows.
Keep the panel a strong blue with a thin white rim, the white triangle filling most of it and a small dark walking figure inside the triangle. Keep the post one thin grey pole with a slight highlight.
Use flat colours and crisp pixel edges, no anti-aliasing into the background, no shadow on the ground, no ground at all. Keep the background the same flat magenta (#FF00FF) everywhere outside the two signs. Draw nothing else."""


def sketch() -> Image.Image:
	image = Image.new("RGB", SHEET.size, KEY)
	draw = ImageDraw.Draw(image)
	for axis in SHEET.feet:
		draw_post(SHEET, draw, axis)

		def quad(a0: float, a1: float, h0: float, h1: float) -> list[tuple[float, float]]:
			return panel_polygon(SHEET, axis, [(a0, h0), (a1, h0), (a1, h1), (a0, h1)])

		draw.polygon(quad(-PANEL_HALF, PANEL_HALF, PANEL_FROM, PANEL_TO), fill=(250, 250, 250))
		draw.polygon(quad(-PANEL_HALF + 0.25, PANEL_HALF - 0.25, PANEL_FROM + 0.25, PANEL_TO - 0.25), fill=(0, 72, 184))
		middle = (PANEL_FROM + PANEL_TO) / 2
		triangle = [(-1.2, PANEL_FROM + 0.6), (1.2, PANEL_FROM + 0.6), (0.0, PANEL_TO - 0.6)]
		draw.polygon(panel_polygon(SHEET, axis, triangle), fill=(250, 250, 250))
		figure = [(-0.25, middle - 1.0), (0.25, middle - 1.0), (0.25, middle + 0.8), (-0.25, middle + 0.8)]
		draw.polygon(panel_polygon(SHEET, axis, figure), fill=(20, 20, 20))
	return image


if __name__ == "__main__":
	main(SHEET, sketch, PROMPT, gemini_api.GEMINI, __doc__)
