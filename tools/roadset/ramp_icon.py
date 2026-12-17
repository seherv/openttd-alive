# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""The Ramp toolbar icon: a motorway running straight up the button, and a slip road that forks off it to the right. No
arrow, since readers took one for the one-way button beside it. Its shape is drawn here, its surface by Gemini (docs/ui/ramp-tool.md Icon).

  uv run ramp_icon.py guide
  OPENROUTER_KEY_FILE=<file> uv run ramp_icon.py restyle <count> <work dir>
  uv run ramp_icon.py cut
  uv run ramp_icon.py preview <png>

`guide` draws the shape on the game's pixel grid, each pixel a BLOCK pixel block on blue, to FOLDER/guide.png. `restyle`
has Gemini redraw it in the stock icons' gritty style, to <work dir>/icons/ramp_<n>.png. The pick is copied to
FOLDER/restyle.png by hand. `cut` reads that back, one game pixel per block, to FOLDER/icon.png, which `ramp_icon()`
hands motorway_grf.py. `preview` shows it on a toolbar button beside the road and stock icons.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from diagonal_icons import BLOCK, BLUE, GREYS, ROOT, colours, draw, icons, on_button, reference, stock_icons

sys.path.insert(0, str(ROOT / "tools/industrysets"))

import gemini_cut  # noqa: E402

FOLDER = ROOT / "art/motorway/icons"
SIDE = 20
# The guide in game pixels, the icon in its middle.
GRID = (24, 24)
MARGIN = 2
# Above the diagonal icons' share, at which a road this narrow looks smoother than the stock ones.
GRAIN_SHARE = 0.45
SHARPEN = 16

ASPHALT = (84, 84, 84)
VERGE = (56, 56, 56)
PAINT = (220, 220, 220)
PAINT_WORN = (150, 150, 150)
OUTLINE = (16, 16, 16)

RESTYLE_PROMPT = """The first picture holds one toolbar icon for building a motorway exit, in game pixels enlarged so \
every game pixel is a 32 by 32 block: a dark motorway running straight up the picture with a dashed white line down its \
middle, and a slip road that grows out of its right side and forks away to the upper right, with a white line of its \
own. The second \
picture shows the real toolbar icons of the 1990s isometric transport game it must sit beside, enlarged the same way. \
Redraw the first picture so the icon looks like it came from that same game's toolbar: the same gritty, dithered \
pixel texture where nearly every asphalt block differs a little from its neighbours, the same muted, slightly dark \
greys of worn asphalt, light from the upper left and a thin near-black outline one block wide. Keep the white paint \
clean and bright, and the blue notch between the two roads open. Not cartoon, not flat colour fills, not glossy, \
not vector art. Keep the icon exactly where it is and exactly as big, on the same block grid, every block one colour, \
on the same pure blue background. No text."""


def points(*corners: tuple[float, float]) -> list[tuple[float, float]]:
	return [(x * SHARPEN, y * SHARPEN) for x, y in corners]


def curve(start: tuple[float, float], bend: tuple[float, float], end: tuple[float, float]) -> list[tuple[float, float]]:
	steps = np.linspace(0, 1, 16)
	return [tuple((1 - t) ** 2 * a + 2 * (1 - t) * t * b + t * t * c for a, b, c in zip(start, bend, end)) for t in steps]


def covered(corners: list[tuple[float, float]], width: float | None = None) -> np.ndarray:
	"""The game pixels at least half covered by a polygon, or by a line of @p width."""
	canvas = Image.new("L", (SIDE * SHARPEN, SIDE * SHARPEN), 0)
	pen = ImageDraw.Draw(canvas)
	if width is None:
		pen.polygon(points(*corners), fill=255)
	else:
		pen.line(points(*corners), fill=255, width=round(width * SHARPEN), joint="curve")
	return np.asarray(canvas.resize((SIDE, SIDE), Image.Resampling.BOX)) >= 127


def shape() -> tuple[np.ndarray, np.ndarray]:
	"""The icon's colours and its drawn pixels, outline included."""
	slip = curve((8, 18), (9.6, 10), (16, 4.6))
	road = covered([(3, 2), (9.4, 2), (9.4, 18), (3, 18)]) | covered(slip, 4)
	worn = road & gemini_cut.grow(~road, 1)
	rgb = np.zeros((SIDE, SIDE, 3), np.uint8)
	rgb[road] = ASPHALT
	rgb[worn] = VERGE
	for top in (3, 8, 13):
		rgb[top:top + 3, 6] = PAINT, PAINT, PAINT_WORN
	for x, y in ((10, 11), (12, 9), (14, 7)):
		rgb[y, x] = PAINT
	drawn = road
	edge = gemini_cut.grow(drawn, 1) & ~drawn
	rgb[edge] = OUTLINE
	return rgb, drawn | edge


def guide() -> None:
	rgb, drawn = shape()
	canvas = np.full((*GRID, 3), BLUE, np.uint8)
	window = canvas[MARGIN:MARGIN + SIDE, MARGIN:MARGIN + SIDE]
	window[drawn] = rgb[drawn]
	FOLDER.mkdir(parents=True, exist_ok=True)
	Image.fromarray(canvas).resize((GRID[1] * BLOCK, GRID[0] * BLOCK), Image.Resampling.NEAREST).save(FOLDER / "guide.png")


def cut() -> None:
	"""FOLDER/restyle.png read back into the guide's shape, so a stray block outside it never joins the icon. The paint
	and the outline stay clean, since a grain on them blurs the fork."""
	grid_x, grid_y = gemini_cut.fit_grid(FOLDER / "restyle.png", GRID)
	read = gemini_cut.downsample(FOLDER / "restyle.png", grid_x, grid_y, GRID)[MARGIN:MARGIN + SIDE, MARGIN:MARGIN + SIDE]
	rgb, drawn = shape()
	palette = colours()
	flat = np.zeros((SIDE, SIDE), np.uint8)
	flat[drawn] = gemini_cut.nearest(read[drawn], palette, GREYS)
	grained = gemini_cut.grain(flat, palette, GREYS, share=GRAIN_SHARE, seed=0, narrow=True)
	asphalt = drawn & ((rgb == ASPHALT).all(-1) | (rgb == VERGE).all(-1))
	for colour in (PAINT, PAINT_WORN, OUTLINE):
		flat[drawn & (rgb == colour).all(-1)] = gemini_cut.nearest(np.array([colour], float), palette, GREYS)[0]
	flat[asphalt] = grained[asphalt]
	sheet = Image.fromarray(flat, "P")
	sheet.putpalette(palette.astype(np.uint8).flatten().tolist())
	sheet.save(FOLDER / "icon.png")


def ramp_icon() -> np.ndarray:
	"""FOLDER/icon.png as palette slots."""
	return np.asarray(Image.open(FOLDER / "icon.png")).copy()


def preview(path: Path) -> None:
	"""The icon, then the diagonal and stock road icons, on toolbar buttons at 8 times, 1 and 2 times size."""
	buttons = [on_button(cell) for cell in [ramp_icon(), *icons().values(), *stock_icons()[2:]]]
	big, gap = 22 * 8, 12
	sheet = Image.new("RGB", (len(buttons) * big, big + 2 * gap + 44), (40, 44, 52))
	for column, button in enumerate(buttons):
		sheet.paste(button.resize((big, big), Image.Resampling.NEAREST), (column * big, 0))
		sheet.paste(button, (column * big + 20, big + gap))
		sheet.paste(button.resize((44, 44), Image.Resampling.NEAREST), (column * big + 80, big + gap))
	sheet.save(path)


if __name__ == "__main__":
	match sys.argv[1:]:
		case ["guide"]:
			guide()
		case ["restyle", count, work] if count.isdigit():
			draw(RESTYLE_PROMPT, [Image.open(FOLDER / "guide.png"), reference()], "ramp", int(count), Path(work), True, "1:1")
		case ["cut"]:
			cut()
		case ["preview", out]:
			preview(Path(out))
		case _:
			raise SystemExit(__doc__)
