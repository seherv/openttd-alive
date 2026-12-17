# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The Road N-S and Road E-W toolbar icons, drawn on Seedream in two rounds, restyled on Gemini and read back at game
size (docs/roads-diagonal-drawing.md).

  OPENROUTER_KEY_FILE=<file> uv run diagonal_icons.py draw <count> <work dir>
  uv run diagonal_icons.py guide
  OPENROUTER_KEY_FILE=<file> uv run diagonal_icons.py refine <count> <work dir>
  OPENROUTER_KEY_FILE=<file> uv run diagonal_icons.py restyle <count> <work dir>
  uv run diagonal_icons.py cut
  uv run diagonal_icons.py preview <png>

`draw` writes sheets of both icons in the stock toolbar style to <work dir>/icons/sheet_<n>.png. `guide` shrinks the
pick, FOLDER/sheet.png, to each icon's box and lays both on a grid of BLOCK pixel blocks, FOLDER/guide.png. `refine`
has Seedream redraw the guide as pixel art on that grid, to <work dir>/icons/redraw_<n>.png. `restyle` has Gemini redraw
the pick of those, FOLDER/redraw.png, in the stock icons' gritty style, to <work dir>/icons/restyle_<n>.png. Picks are
copied into FOLDER by hand. `cut` reads FOLDER/restyle.png back, one game pixel per block, to FOLDER/icons.png, which
`icons()` hands half_piece_sprites.py. `preview` shows them on toolbar buttons beside the stock rail and road ones.
Costs log to <work dir>/gemini_ledger.jsonl.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from junction_sprites import PALETTE_SOURCE, ogfx_sprites

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/industrysets"))

import gemini_cut  # noqa: E402

FOLDER = ROOT / "art/road_diagonal/icons"
ICONS = ("ns", "ew")
# Each icon's box in game pixels, rows by columns: the rail N-S icon is 15 by 8 and the E-W one 7 by 20, a road is wider.
SIZES = {"ns": (19, 11), "ew": (9, 20)}
# The guide in game pixels and each icon's top left corner on it.
GRID = (22, 40)
SLOTS = {"ns": (2, 4), "ew": (7, 18)}
BLOCK = 32
BLUE = (0, 0, 255)
BUTTON = (104, 124, 76)
# OpenGFX's rail N-S and E-W icons, its road X and Y icons, and the road and rail depots, as the style reference.
STOCK = (1251, 1253, 1309, 1310, 1295, 1294)
STOCK_SCALE = 16
# The palette's neutral greys: asphalt, kerb, paint and outline. Anything else is the blue bleeding in.
GREYS = [*range(1, 16)]
# A drawn pixel with fewer drawn pixels than SPECK within SPECK_REACH of it is a stray speck, left out of the crop.
SPECK = 100
SPECK_REACH = 20
GUIDE_CONTRAST = 1.15
GRAIN = 0.2

SHEET_PROMPT = """The picture shows toolbar icons from a 1990s isometric transport game, enlarged so each pixel is a \
square block: the rail icons for track running north-south (straight up the screen) and east-west (straight across \
it), the two road icons and the depots. Draw two new toolbar icons for building a road diagonally across the isometric \
grid, in exactly that pixel art style, side by side and well apart on a flat pure blue (#0000FF) background. Left: a \
short straight stretch of asphalt road running straight up the picture, bottom to top, standing upright like the \
north-south rail icon, about twice as tall as it is wide, its top and bottom ends cut slanted the way the road icon's \
ends are cut. Right: the same road lying straight across the picture, left to right, like the east-west rail icon, \
about twice as wide as it is tall, its ends cut slanted the same way. Worn mid grey asphalt with a darker kerb along \
both sides, light from the upper left in three or four shades, a dashed white centre line along the road, a one pixel \
near-black outline round each road. No grass, no frame, no tile, no vehicles, no text."""

REFINE_PROMPT = """The first picture holds two toolbar icons for building a road, each drawn in game pixels and \
enlarged so every game pixel is a 32 by 32 block: on the left a road running straight up the picture, on the right the \
same road running straight across it. Redraw it as clean, crisp pixel art in the style of the icons in the second \
picture, the base game's toolbar icons. Keep both icons exactly where they are and exactly as big, on the same block \
grid, every block one colour, the same near-black outline one block wide, and the same pure blue background. Worn mid \
grey asphalt as grey as the road icons' and never black, a darker kerb along both long sides, a dashed white centre \
line down the middle of each road, light from the upper left. No text, letters or numbers."""

RESTYLE_PROMPT = """The first picture holds two toolbar icons for building a road, in game pixels enlarged so every \
game pixel is a 32 by 32 block: a road running straight up the picture and the same road running straight across it. \
The second picture shows the real toolbar icons of the 1990s isometric transport game they must sit beside, enlarged \
the same way. Redraw the first picture so both icons look like they came from that same game's toolbar: the same \
gritty, dithered pixel texture where nearly every block differs a little from its neighbours, the same muted, slightly \
dark greys of worn asphalt, small cracks and wear, a darker kerb along both long sides, a dashed white centre line, \
light from the upper left and a thin near-black outline one block wide. Not cartoon, not flat colour fills, not glossy, \
not vector art. Keep both icons exactly where they are and exactly as big, on the same block grid, every block one \
colour, on the same pure blue background. No text."""


def colours() -> np.ndarray:
	return np.array(Image.open(PALETTE_SOURCE).getpalette()[:768]).reshape(-1, 3)


def background(rgb: np.ndarray) -> np.ndarray:
	red, green, blue = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	return (blue > 150) & (red < 90) & (green < 90)


def on_button(cell: np.ndarray) -> Image.Image:
	"""@p cell centred on a 22 pixel toolbar button."""
	rgb = np.where((cell == 0)[..., None], np.array(BUTTON, np.uint8), colours()[cell].astype(np.uint8))
	button = Image.new("RGB", (22, 22), BUTTON)
	height, width = cell.shape
	button.paste(Image.fromarray(rgb), ((22 - width) // 2, (22 - height) // 2))
	return button


def stock_icons() -> list[np.ndarray]:
	sprites = ogfx_sprites()
	return [np.array(sprites[number][0]) for number in STOCK]


def reference() -> Image.Image:
	"""The stock icons on their buttons, each pixel a block, in one row."""
	cell = 22 * STOCK_SCALE
	sheet = Image.new("RGB", (len(STOCK) * cell, cell), BUTTON)
	for n, icon in enumerate(stock_icons()):
		sheet.paste(on_button(icon).resize((cell, cell), Image.Resampling.NEAREST), (n * cell, 0))
	return sheet


def body(drawn: np.ndarray) -> np.ndarray:
	"""@p drawn without its stray specks, counted by SPECK."""
	side = 2 * SPECK_REACH + 1
	padded = np.pad(drawn.astype(np.int64), ((SPECK_REACH + 1, SPECK_REACH), (SPECK_REACH + 1, SPECK_REACH)))
	total = padded.cumsum(0).cumsum(1)
	near = total[side:, side:] - total[:-side, side:] - total[side:, :-side] + total[:-side, :-side]
	return drawn & (near >= SPECK)


def drawn_icon(sheet: Path, place: int) -> np.ndarray:
	"""Icon @p place, 0 left and 1 right, of a drawn sheet, cropped to its drawn pixels."""
	rgb = np.asarray(Image.open(sheet).convert("RGB"))
	width = rgb.shape[1]
	part = rgb[:, place * width // 2:(place + 1) * width // 2]
	ys, xs = np.nonzero(body(~background(part)))
	if not ys.size:
		raise SystemExit(f"{sheet.name} has nothing drawn in place {place}.")
	return part[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def shrunk(icon: np.ndarray, size: tuple[int, int]) -> np.ndarray:
	"""@p icon shrunk in linear light to @p size less a pixel each side for the outline, as palette slots."""
	inner = (size[1] - 2, size[0] - 2)
	drawn = ~background(icon)
	linear = (icon.astype(np.float64) / 255) ** 2.2 * drawn[..., None]

	def boxed(channel: np.ndarray) -> np.ndarray:
		return np.asarray(Image.fromarray(channel.astype(np.float32), "F").resize(inner, Image.Resampling.BOX))

	weight = boxed(drawn.astype(np.float64))
	mean = np.stack([boxed(linear[..., c]) for c in range(3)], -1) / np.maximum(weight, 1e-6)[..., None]
	lab = gemini_cut.to_lab(np.clip(mean, 0, 1) ** (1 / 2.2) * 255)
	lab[..., 0] = np.clip(50 + (lab[..., 0] - 50) * GUIDE_CONTRAST, 0, 100)
	rgb = np.clip(gemini_cut.from_lab(lab), 0, 255)
	out = np.zeros(inner[::-1], np.uint8)
	inside = weight > 0.5
	out[inside] = gemini_cut.nearest(rgb[inside], colours(), GREYS)
	return out


def outlined(cell: np.ndarray) -> np.ndarray:
	"""@p cell with a pixel of margin, a dark pixel on every clear pixel beside it."""
	square = np.pad(cell, 1)
	drawn = square > 0
	dark = gemini_cut.nearest(np.array([[16.0, 16.0, 16.0]]), colours(), GREYS)[0]
	square[gemini_cut.grow(drawn, 1) & ~drawn] = dark
	return square


def place_of(name: str) -> tuple[slice, slice]:
	top, left = SLOTS[name]
	height, width = SIZES[name]
	return np.s_[top:top + height, left:left + width]


def enlarged(canvas: np.ndarray) -> Image.Image:
	rgb = np.where((canvas == 0)[..., None], np.array(BLUE, np.uint8), colours()[canvas].astype(np.uint8))
	return Image.fromarray(rgb).resize((GRID[1] * BLOCK, GRID[0] * BLOCK), Image.Resampling.NEAREST)


def guide() -> None:
	"""The pick's two icons shrunk to their boxes and enlarged BLOCK times on blue, to FOLDER/guide.png."""
	canvas = np.zeros(GRID, np.uint8)
	for place, name in enumerate(ICONS):
		canvas[place_of(name)] = outlined(shrunk(drawn_icon(FOLDER / "sheet.png", place), SIZES[name]))
	enlarged(canvas).save(FOLDER / "guide.png")


def next_free(folder: Path, stem: str) -> int:
	n = 1
	while (folder / f"{stem}_{n}.png").exists():
		n += 1
	return n


def draw(prompt: str, images: list[Image.Image], stem: str, count: int, work: Path, gemini: bool, aspect: str = "16:9") -> None:
	"""@p count pictures in <work>/icons/<stem>_<n>.png on Seedream, or on Gemini when @p gemini, costs logged to
	<work>/gemini_ledger.jsonl."""
	# Here, so building the grf through light_sprites.py needs no httpx.
	import gemini_api

	model = gemini_api.GEMINI if gemini else gemini_api.SEEDREAM
	out = work / "icons"
	out.mkdir(parents=True, exist_ok=True)
	first = next_free(out, stem)
	for n in range(first, first + count):
		try:
			gemini_api.redraw(prompt, images, out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", aspect, model=model)
		except gemini_api.NoPicture as error:
			print(error)


def cut() -> None:
	"""FOLDER/restyle.png read back, one game pixel per block, to FOLDER/icons.png, the icons side by side at their
	sizes. Each keeps the guide's shape, so a stray block outside it never joins the icon."""
	grid_x, grid_y = gemini_cut.fit_grid(FOLDER / "restyle.png", GRID)
	read = gemini_cut.downsample(FOLDER / "restyle.png", grid_x, grid_y, GRID)
	guide_rgb = np.asarray(Image.open(FOLDER / "guide.png").convert("RGB"))
	shape = ~(guide_rgb[BLOCK // 2::BLOCK, BLOCK // 2::BLOCK] == BLUE).all(-1)
	palette = colours()
	height = max(size[0] for size in SIZES.values())
	row = np.zeros((height, sum(size[1] for size in SIZES.values())), np.uint8)
	left = 0
	for n, name in enumerate(ICONS):
		rgb, drawn = read[place_of(name)], shape[place_of(name)]
		flat = np.zeros(drawn.shape, np.uint8)
		flat[drawn] = gemini_cut.nearest(rgb[drawn], palette, GREYS)
		cell = gemini_cut.grain(flat, palette, GREYS, share=GRAIN, seed=n)
		row[:cell.shape[0], left:left + cell.shape[1]] = cell
		left += cell.shape[1]
	sheet = Image.fromarray(row, "P")
	sheet.putpalette(palette.astype(np.uint8).flatten().tolist())
	sheet.save(FOLDER / "icons.png")


def icons() -> dict[str, np.ndarray]:
	"""Each icon of FOLDER/icons.png by ICONS name, as palette slots cropped to its size."""
	row = np.asarray(Image.open(FOLDER / "icons.png"))
	result: dict[str, np.ndarray] = {}
	left = 0
	for name in ICONS:
		height, width = SIZES[name]
		result[name] = row[:height, left:left + width].copy()
		left += width
	return result


def preview(path: Path) -> None:
	"""The two icons, then the stock rail N-S, rail E-W and road icons, on toolbar buttons at 6 times, 1 and 2 times size."""
	buttons = [on_button(cell) for cell in [*icons().values(), *stock_icons()[:4]]]
	big, gap = 22 * 6, 12
	sheet = Image.new("RGB", (len(buttons) * big, big + gap + 22 + gap + 44), (40, 44, 52))
	for column, button in enumerate(buttons):
		sheet.paste(button.resize((big, big), Image.Resampling.NEAREST), (column * big, 0))
		sheet.paste(button, (column * big + (big - 22) // 2, big + gap))
		sheet.paste(button.resize((44, 44), Image.Resampling.NEAREST), (column * big + (big - 44) // 2, big + 2 * gap + 22))
	sheet.save(path)


if __name__ == "__main__":
	match sys.argv[1:]:
		case ["draw", count, work] if count.isdigit():
			draw(SHEET_PROMPT, [reference()], "sheet", int(count), Path(work), False)
		case ["guide"]:
			guide()
		case ["refine", count, work] if count.isdigit():
			draw(REFINE_PROMPT, [Image.open(FOLDER / "guide.png"), reference()], "redraw", int(count), Path(work),
				False)
		case ["restyle", count, work] if count.isdigit():
			draw(RESTYLE_PROMPT, [Image.open(FOLDER / "redraw.png"), reference()], "restyle", int(count), Path(work),
				True)
		case ["cut"]:
			cut()
		case ["preview", out]:
			preview(Path(out))
		case _:
			raise SystemExit(__doc__)
