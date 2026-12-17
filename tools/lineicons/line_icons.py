# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The line window's icons, redrawn by Gemini from guides and built into line_icons.grf (docs/ui/line-window-look.md).

  uv run tools/lineicons/line_icons.py guide
  OPENROUTER_KEY_FILE=<file> uv run tools/lineicons/line_icons.py draw <sheet> <count> <work dir>
  uv run tools/lineicons/line_icons.py cut
  uv run tools/lineicons/line_icons.py grf <jgrpp dir>
  uv run tools/lineicons/line_icons.py preview <png>
  uv run tools/lineicons/line_icons.py check <png> <seed>

`guide` lays each of SHEETS on its grid, art/line_icons/guide_<sheet>.png. `draw` has Gemini redraw one in the stock
toolbar's style, to <work dir>/icons/<sheet>_<n>.png. The best picture is copied to art/line_icons/<sheet>.png by
hand. `cut` reads each icon but KEPT from there, one game pixel per block, to art/line_icons/<icon>.png. `grf` writes
<jgrpp>/media/baseset/line_icons/ and line_icons.grf, which jgrpp loads at SPR_LINE_ICONS_BASE in SPRITES' order.
`preview` shows every icon beside stock ones on the user's 37 pixel buttons, at 1 and 5 times size. `check` lays the
drawn ones out shuffled and numbered at game size for a blind read. Costs log to <work dir>/gemini_ledger.jsonl.
"""
import random
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import NamedTuple

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/roadset"))
sys.path.insert(0, str(ROOT / "tools/industrysets"))

import gemini_cut
from junction_sprites import PALETTE_SOURCE, ogfx_sprites

FOLDER = ROOT / "art/line_icons"
STOCK_CUTS = ROOT / "tools/mockups/icons"
BLUE = (0, 0, 255)
FACE = (131, 133, 131)
INK = (16, 16, 16)


class Sheet(NamedTuple):
	"""Icons drawn in one picture. Few to a picture, since Gemini leaves the block grid on small blocks and draws icons too
	big on a mostly empty one."""
	grid: tuple[int, int]  # Columns and rows of game pixels.
	aspect: str
	spots: dict[str, tuple[int, int, int, int]]  # Left, top, width and height of each icon on the grid.
	shows: str


SHEETS = {
	"freight": Sheet((48, 48), "1:1", {"load": (3, 3, 20, 20), "unload": (25, 3, 20, 20), "refit": (3, 25, 20, 20), "both_ways": (26, 26, 18, 19)},
		"""Top left, loading: a stack of wooden crates with a bold orange arrow pointing straight UP at its upper left corner.
Top right, unloading: the same stack of crates with a bold orange arrow pointing straight DOWN at its upper left corner.
Bottom left, refitting: the same stack of crates with a bold curved orange arrow turning back over it.
Bottom right: two bold orange arrows, the upper one pointing right, the lower one pointing left."""),
	"times": Sheet((40, 40), "1:1", {"clock": (3, 3, 17, 17), "clock_small": (24, 5, 13, 13), "non_stop_small": (25, 24, 11, 13)},
		"""Top left: a round wall clock, a steel blue metal rim, a pale cream face, two clear dark hands at four o'clock sharp and \
nothing else on the face.
Top right: the same clock smaller, its hands just as clear.
Bottom right: a small bold orange double chevron pointing right, like the fast forward sign on a tape player."""),
	"views": Sheet((48, 27), "16:9", {"view_bars": (3, 3, 20, 20), "view_timetable": (27, 3, 18, 20)},
		"""Left: a bar chart on a dark slate board with a thin near-black frame, four upright bars of different heights in strong \
light blue, each lit on its left and shaded on its right, standing on a pale base line. The third bar is the tallest. Two \
faint level lines cross the board behind the bars.
Right: a printed station timetable, a sheet of warm cream paper with a thin near-black frame and a strong blue header band \
across its top with one short pale bar in it. Under the band stand four rows, each a bold black block at the left and two or \
three small dark grey blocks after it. The blocks are plain squares, not letters."""),
}
DRAWN = [name for sheet in SHEETS.values() for name in sheet.spots]
# The user picked earlier drawings of these over the sheets' (2026-12-16), so `cut` leaves their files alone.
KEPT = ("clock", "clock_small", "clock_late", "view_bars")
GUIDE_WIDTH = 1376
# line_icons.grf's sprites in order, as table/sprites.h counts them.
SPRITES = (
	"clock", "clock_late", "clock_small", "pencil_white", "load", "unload", "refit", "both_ways", "non_stop_small", "load_small",
	"unload_small", "buy_train", "buy_road", "buy_ship", "buy_aircraft", "view_bars", "view_timetable",
)
# OpenGFX's toolbar vehicle list pictures, the refit crates and the order list's arrow.
VEHICLES = {"buy_train": 731, "buy_road": 732, "buy_ship": 733, "buy_aircraft": 734}
CRATES, UNDO = 692, 715
# Rows and columns of both_ways that hold its upper arrow, and the shaft columns the small arrows leave out.
UPPER_ARROW = (9, 17)
SHAFT_DROPPED = slice(2, 8)
# More stock toolbar icons, as the style reference: bulldozer, trees, dock, bus and lorry stations, a depot.
REFERENCE = (703, 742, 746, 749, 750, 1295, 692, 690, 715, 732)
REFERENCE_SCALE = 16
PLAIN = [n for n in range(1, 215) if not (80 <= n < 88 or 198 <= n < 206)]
GRAIN = 0.12
GAME_BUTTON = 37
# The game's own rename pencil, which it only draws in black.
PENCIL = ROOT / "tools/mockups/icons/pencil.png"
PALETTE_WHITE = 15
# Stock icons mixed into a blind read, so its scores have something to stand against.
CONTROLS = {"stock dynamite": 703, "stock trees": 742, "stock turn": 715}

ARROW_BOLD = [
	".......oo", ".......oAo", ".......oAAo", "ooooooooAAAo", "oAAAAAAAAAAAo", "oAAAAAAAAAAAAo", "oBBBBBBBBBBBo", "ooooooooBBBo",
	".......oBBo", ".......oBo", ".......oo",
]
ARROW_LONG = [
	"..........oo", "..........oAo", "oooooooooooAAo", "oAAAAAAAAAAAAAo", "oAAAAAAAAAAAAAAo", "oBBBBBBBBBBBBBo", "oooooooooooBBo",
	"..........oBo", "..........oo",
]

STYLE_PROMPT = """The first picture is a sheet of {count} small icons for the buttons of a transport game, in game pixels \
enlarged so every game pixel is a {block} by {block} block, on pure blue. The second picture shows the real toolbar icons of that \
1990s isometric transport game, enlarged the same way. Redraw the first sheet so each icon looks drawn by the same artist \
for that same toolbar. Keep every icon exactly where it is and exactly as big, on the same block grid, every block one \
colour, on the same pure blue (#0000FF) background. A thin near-black outline one block wide runs round each icon. Chunky, \
gritty pixel art with real materials, light from the upper left, colours as strong as the reference. Not cartoon, not \
glossy, no smooth gradients, not vector art, no text, letters or numbers. Keep what each icon shows so it reads at a \
glance:
{shows}"""


def colours() -> np.ndarray:
	return np.array(Image.open(PALETTE_SOURCE).getpalette()[:768]).reshape(-1, 3)


def stock(number: int) -> Image.Image:
	"""A base set sprite as RGBA, clear where its palette slot is 0."""
	cell = np.array(STOCK[number][0])
	alpha = np.where(cell > 0, 255, 0).astype(np.uint8)
	return Image.fromarray(np.dstack([colours()[cell].astype(np.uint8), alpha]))


def layered(size: tuple[int, int], parts: list[tuple[Image.Image, tuple[int, int]]]) -> Image.Image:
	result = Image.new("RGBA", size)
	for picture, spot in parts:
		result.alpha_composite(picture, spot)
	return result


def guide_clock(size: int, rim: int) -> Image.Image:
	"""A clock face at four o'clock in a steel rim."""
	icon = Image.new("RGBA", (size, size))
	draw = ImageDraw.Draw(icon)
	draw.ellipse((0, 0, size - 1, size - 1), fill=INK)
	draw.ellipse((1, 1, size - 2, size - 2), fill=(80, 100, 132))
	draw.ellipse((rim + 1, rim + 1, size - rim - 2, size - rim - 2), fill=(232, 232, 216))
	middle = size // 2
	reach = size // 2 - rim - 2
	draw.line((middle, middle, middle, middle - reach), fill=INK)
	draw.line((middle, middle, middle + reach, middle + reach // 2), fill=INK)
	return icon


def guide_chevrons() -> Image.Image:
	"""Two solid chevrons pointing right, outlined."""
	icon = Image.new("RGBA", (11, 13))
	draw = ImageDraw.Draw(icon)
	for left in (0, 5):
		draw.polygon([(left, 0), (left + 5, 6), (left, 12)], fill=(252, 152, 40), outline=INK)
	return icon


def guide_arrow(rows: list[str]) -> Image.Image:
	"""An arrow pointing right, from rows of o for its outline, A for its lit half and B for its shaded one."""
	inks = {"o": INK, "A": (252, 152, 0), "B": (204, 136, 8)}
	icon = Image.new("RGBA", (max(len(row) for row in rows), len(rows)))
	for y, row in enumerate(rows):
		for x, cell in enumerate(row):
			if cell in inks:
				icon.putpixel((x, y), (*inks[cell], 255))
	return icon


def view_bars() -> Image.Image:
	"""Bars on the dark board of the stock graph button, for the board drawn as bars."""
	icon = Image.new("RGBA", (20, 20))
	draw = ImageDraw.Draw(icon)
	draw.rectangle((0, 1, 19, 18), fill=(24, 28, 40), outline=INK)
	for line in (6, 11):
		draw.line((1, line, 18, line), fill=(60, 72, 96))
	for left, top in ((2, 9), (6, 12), (10, 3), (14, 7)):
		draw.rectangle((left, top, left + 1, 16), fill=(116, 176, 236))
		draw.line((left + 2, top, left + 2, 16), fill=(44, 88, 160))
	draw.line((1, 17, 18, 17), fill=(212, 212, 200))
	return icon


def view_timetable() -> Image.Image:
	"""A printed timetable: a blue head, the hours in bold at the left and the minutes after them."""
	icon = Image.new("RGBA", (18, 20))
	draw = ImageDraw.Draw(icon)
	draw.rectangle((0, 0, 17, 19), fill=(236, 236, 220), outline=INK)
	draw.rectangle((1, 1, 16, 4), fill=(56, 100, 184))
	draw.line((4, 3, 13, 3), fill=(236, 236, 220))
	draw.line((1, 18, 16, 18), fill=(172, 172, 156))
	for top, minutes in ((6, (7, 10, 13)), (9, (7, 13)), (12, (7, 10, 13)), (15, (10, 13))):
		draw.rectangle((2, top, 4, top + 1), fill=INK)
		for left in minutes:
			draw.rectangle((left, top, left + 1, top + 1), fill=(104, 104, 100))
	return icon


def guide_icons() -> dict[str, Image.Image]:
	crates = stock(CRATES).resize((17, 16), Image.Resampling.NEAREST)
	undo = stock(UNDO).resize((15, 13), Image.Resampling.NEAREST)
	arrow = guide_arrow(ARROW_BOLD)
	arrow_long = guide_arrow(ARROW_LONG)
	arrow_back = arrow_long.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
	return {
		"load": layered((20, 20), [(crates, (3, 4)), (arrow.transpose(Image.Transpose.ROTATE_90), (0, 0))]),
		"unload": layered((20, 20), [(crates, (3, 4)), (arrow.transpose(Image.Transpose.ROTATE_270), (0, 0))]),
		"refit": layered((20, 20), [(crates, (0, 4)), (undo, (5, 0))]),
		"clock": guide_clock(17, 2), "clock_small": guide_clock(13, 1),
		"both_ways": layered((18, 19), [(arrow_long, (2, 0)), (arrow_back, (0, 10))]),
		"non_stop_small": guide_chevrons(), "view_bars": view_bars(), "view_timetable": view_timetable(),
	}


def guide() -> None:
	icons = guide_icons()
	FOLDER.mkdir(parents=True, exist_ok=True)
	for name, sheet in SHEETS.items():
		canvas = Image.new("RGB", sheet.grid, BLUE)
		for icon, (left, top, _, _) in sheet.spots.items():
			canvas.paste(icons[icon], (left, top), icons[icon])
		block = GUIDE_WIDTH // sheet.grid[0]
		size = (sheet.grid[0] * block, sheet.grid[1] * block)
		canvas.resize(size, Image.Resampling.NEAREST).save(FOLDER / f"guide_{name}.png")


def reference() -> Image.Image:
	cell = 22 * REFERENCE_SCALE
	columns = len(REFERENCE) // 2
	sheet = Image.new("RGB", (columns * cell, 2 * cell), FACE)
	for n, number in enumerate(REFERENCE):
		button = on_button(stock(number), 22).resize((cell, cell), Image.Resampling.NEAREST)
		sheet.paste(button, (n % columns * cell, n // columns * cell))
	return sheet


def draw_sheet(name: str, count: int, work: Path) -> None:
	import gemini_api

	sheet = SHEETS[name]
	prompt = STYLE_PROMPT.format(count=len(sheet.spots), block=GUIDE_WIDTH // sheet.grid[0], shows=sheet.shows)
	images = [Image.open(FOLDER / f"guide_{name}.png"), reference()]
	first = 1 + sum(1 for _ in (work / "icons").glob(f"{name}_*.png"))
	for n in range(first, first + count):
		try:
			out = work / "icons" / f"{name}_{n}.png"
			gemini_api.redraw(prompt, images, out, work / "gemini_ledger.jsonl", sheet.aspect, model=gemini_api.GEMINI)
		except gemini_api.NoPicture as error:
			print(error)


def read_icon(name: str) -> tuple[np.ndarray, np.ndarray]:
	"""An icon's pixels from its sheet's picture as RGB, and which of them it covers: all but the blue joined to the edge of
	its cell, so the blue parts inside an outline stay."""
	sheet_name, sheet = next((sheet_name, sheet) for sheet_name, sheet in SHEETS.items() if name in sheet.spots)
	picture = FOLDER / f"{sheet_name}.png"
	with Image.open(picture) as opened:
		pitches = [size / count for size, count in zip(opened.size, sheet.grid)]
	grid_x, grid_y = ((pitch / 2 - 0.5, pitch) for pitch in pitches)
	left, top, width, height = sheet.spots[name]
	# One more pixel each way, so the background is joined round the icon.
	rgb = gemini_cut.downsample(picture, grid_x, grid_y, sheet.grid[::-1])[top - 1:top + height + 1, left - 1:left + width + 1]
	blue = (rgb[..., 2] > 60) & (rgb[..., 2] > 2.2 * np.maximum(rgb[..., 0], rgb[..., 1]))
	ground = np.zeros(blue.shape, bool)
	ground[[0, -1]], ground[:, [0, -1]] = True, True
	while (grown := ground | gemini_cut.grow(ground, 1) & blue).sum() > ground.sum():
		ground = grown
	inside = (slice(1, -1), slice(1, -1))
	return rgb[inside], ~ground[inside]


def save_icon(name: str, cell: np.ndarray, palette: np.ndarray) -> None:
	icon = Image.fromarray(cell.astype(np.uint8))
	icon.putpalette(palette.astype(np.uint8).flatten().tolist())
	icon.save(FOLDER / f"{name}.png")


def to_slots(icon: Image.Image, palette: np.ndarray) -> np.ndarray:
	pixels = np.array(icon)
	drawn = pixels[..., 3] > 127
	cell = np.zeros(drawn.shape, np.uint8)
	cell[drawn] = gemini_cut.nearest(pixels[drawn][:, :3], palette, PLAIN)
	return cell


def cut() -> None:
	"""One palette picture per icon but KEPT, the drawn ones from their sheet, the rest pieced from those and stock sprites."""
	palette = colours()
	for n, name in enumerate(DRAWN):
		if name in KEPT:
			continue
		rgb, drawn = read_icon(name)
		flat = np.zeros(drawn.shape, np.uint8)
		flat[drawn] = gemini_cut.nearest(rgb[drawn], palette, PLAIN)
		cell = gemini_cut.grain(flat, palette, PLAIN, share=GRAIN, seed=n)
		save_icon(name, cell, palette)
	plus = Image.open(STOCK_CUTS / "plus.png").convert("RGBA")
	for name, number in VEHICLES.items():
		vehicle = stock(number)
		save_icon(name, to_slots(layered((20, 20), [(vehicle, (0, 0)), (plus, (20 - plus.width, 20 - plus.height))]), palette), palette)
	upper = np.array(Image.open(FOLDER / "both_ways.png"))[:UPPER_ARROW[0], -UPPER_ARROW[1] + 1:]
	small = np.delete(upper, SHAFT_DROPPED, axis=1)
	save_icon("load_small", np.rot90(small, 1), palette)
	pencil = np.array(Image.open(PENCIL).convert("RGBA"))[..., 3] > 0
	save_icon("pencil_white", np.where(pencil, PALETTE_WHITE, 0).astype(np.uint8), palette)
	save_icon("unload_small", np.rot90(small, -1), palette)


def icon_picture(name: str) -> Image.Image:
	cell = np.array(Image.open(FOLDER / f"{name}.png"))
	alpha = np.where(cell > 0, 255, 0).astype(np.uint8)
	return Image.fromarray(np.dstack([colours()[cell].astype(np.uint8), alpha]))


def write_grf(jgrpp: Path) -> None:
	source_dir = jgrpp / "media/baseset/line_icons"
	source_dir.mkdir(parents=True, exist_ok=True)
	cells = [np.array(Image.open(FOLDER / f"{name}.png")) for name in SPRITES]
	gap = 4
	sheet = np.zeros((2 * gap + 20, gap + sum(cell.shape[1] + gap for cell in cells)), np.uint8)
	lines: list[str] = []
	x = gap
	for number, cell in enumerate(cells):
		height, width = cell.shape
		sheet[gap:gap + height, x:x + width] = cell
		lines.append(f"{number:5} sprites/line_icons.png 8bpp {x:4} {gap:4} {width:4} {height:4}    0    0 normal")
		x += width + gap
	picture = Image.fromarray(sheet)
	picture.putpalette(colours().astype(np.uint8).flatten().tolist())
	picture.save(source_dir / "line_icons.png")
	(source_dir / "line_icons.nfo").write_text(NFO_HEADER + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		grfcodec = ["grfcodec", "-e", "-g", "2", "line_icons.grf"]
		encoded = subprocess.run(grfcodec, cwd=work, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=60, check=False)
		if encoded.returncode != 0:
			raise SystemExit(f"grfcodec failed:\n{encoded.stdout}{encoded.stderr}")
		shutil.copy(work / "line_icons.grf", jgrpp / "media/baseset/line_icons.grf")
	print(f"{len(cells)} icons")


NFO_HEADER = """// Written by tools/lineicons/line_icons.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def on_button(icon: Image.Image, size: int) -> Image.Image:
	button = Image.new("RGB", (size, size), FACE)
	draw = ImageDraw.Draw(button)
	draw.line((0, size - 1, 0, 0, size - 1, 0), fill=(168, 168, 168))
	draw.line((size - 1, 0, size - 1, size - 1, 0, size - 1), fill=(98, 101, 98))
	button.paste(icon, ((size - icon.width) // 2, (size - icon.height) // 2), icon)
	return button


def preview(path: Path) -> None:
	"""Every icon, then the stock ones, on game size buttons with the same at 5 times below."""
	pictures = [icon_picture(name) for name in SPRITES] + [stock(number) for number in REFERENCE]
	columns = 9
	big = 22 * 5
	rows = (len(pictures) + columns - 1) // columns
	sheet = Image.new("RGB", (columns * big, rows * (big + GAME_BUTTON + 8)), FACE)
	for n, picture in enumerate(pictures):
		x, y = n % columns * big, n // columns * (big + GAME_BUTTON + 8)
		sheet.paste(on_button(picture, 22).resize((big, big), Image.Resampling.NEAREST), (x, y))
		sheet.paste(on_button(picture, GAME_BUTTON), (x + (big - GAME_BUTTON) // 2, y + big + 4))
	sheet.save(path)


def check(path: Path, seed: int) -> None:
	"""The drawn icons shuffled with CONTROLS from the stock game, numbered, at the size the game draws them."""
	names = [*DRAWN, *CONTROLS]
	random.Random(seed).shuffle(names)
	font = ImageFont.load_default(14)
	sheet = Image.new("RGB", (len(names) * 60, 64), (48, 52, 60))
	draw = ImageDraw.Draw(sheet)
	for n, name in enumerate(names):
		draw.text((n * 60 + 24, 2), str(n + 1), fill=(240, 240, 240), font=font)
		icon = stock(CONTROLS[name]) if name in CONTROLS else icon_picture(name)
		sheet.paste(on_button(icon, GAME_BUTTON), (n * 60 + 11, 22))
	sheet.save(path)
	print(names)


if __name__ == "__main__":
	STOCK = ogfx_sprites()
	match sys.argv[1:]:
		case ["guide"]:
			guide()
		case ["draw", sheet, count, work] if sheet in SHEETS and count.isdigit():
			draw_sheet(sheet, int(count), Path(work))
		case ["cut"]:
			cut()
		case ["grf", jgrpp]:
			write_grf(Path(jgrpp))
		case ["preview", out]:
			preview(Path(out))
		case ["check", out, seed] if seed.isdigit():
			check(Path(out), int(seed))
		case _:
			raise SystemExit(__doc__)
