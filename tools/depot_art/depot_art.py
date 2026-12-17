# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""The depot fuel tank and the narrowed depots it stands beside (docs/ui/depot-window.md On the map): the tank's guide,
Gemini draws and cut, the stock depots cut narrower, and the grf jgrpp loads as depot_art.grf at SPR_DEPOT_ART_BASE
(docs/sets-depot.md).

  uv run tools/depot_art/depot_art.py guide
  OPENROUTER_KEY_FILE=~/.openrouter_key uv run tools/depot_art/depot_art.py draw <count> <work dir>
  uv run tools/depot_art/depot_art.py cut
  uv run tools/depot_art/depot_art.py narrow
  uv run tools/depot_art/depot_art.py grf [--jgrpp <dir>] [--out <dir>]

`draw` writes <work>/tank_<n>.png and books each picture's cost in <work>/gemini_ledger.jsonl. The pick is copied by
hand to art/depot_tank/picked.png. `cut` writes its sprites.png, sprites.json and preview_8x.png. `narrow` writes
art/depot_narrow/sprites.png, sprites.json and preview_3x.png from the OpenGFX base set.
"""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "airport"))
sys.path.insert(0, str(ROOT / "tools" / "industrysets"))

import depot_narrow  # noqa: E402
import gemini_api  # noqa: E402
import gemini_cut  # noqa: E402
from airport_pieces import Pen, Piece, Sheet, mix  # noqa: E402

PALETTE_SHEET = ROOT / "art" / "bugfarm" / "bugfarm_sprites.png"
SLOTS = gemini_cut.ART_SLOTS
# The tank's body, its seams, lid and shaded underside included, goes to the company colour ramp by brightness, so the
# engine's palette paints all of it. Greys darker than this are its saddles and outlines and stay grey. The pump stays grey.
BODY_DARKEST = 100
# The lightest grey the pump is drawn in (palette 10). Greys from here up are the body's white.
PUMP_LIGHTEST = 184
# The tank's footprint in world units, a tile being 16: across the wall it stands against and along it. Its sprite is
# 2 * (depth + length) pixels wide, and the engine's DepotTankPlace tables place this footprint.
TANK_DEPTH = 3
TANK_LENGTH = 7
GAP = 4

TANK = (214, 212, 204)
PUMP = (150, 152, 150)
SADDLE = (90, 90, 92)
FARM = ROOT / "art" / "airport" / "buildings" / "picked.png"
# The fuel farm alone in the airport buildings pick, so the depot tank takes its white steel and orange pipes.
FARM_CROP = (1400, 740, 2440, 1500)


@dataclass(frozen=True)
class Art:
	"""One Gemini picture and the sprites cut from it, in grf slot order."""

	name: str
	folder: Path
	sprites: tuple[str, ...]
	# Guide pixels per game pixel the cut keeps: the guide is drawn at game scale.
	guide_scale: int


TANK_ART = Art("tank", ROOT / "art" / "depot_tank", ("tank_x", "tank_y"), 8)
NARROW = ROOT / "art" / "depot_narrow"
# The grf's slots after the tank's two views: the narrowed depots by kind then DiagDirection, then the rail pads by Axis.
NARROW_SLOTS = (*(stock.name for stock in depot_narrow.BIG), "pad_x", "pad_y")
# Preview stand-ins for the engine's company recolour: red while the tank holds fuel, grey once empty.
PREVIEW_FULL = {198 + n: 179 + n for n in range(8)}
PREVIEW_EMPTY = {198 + n: 4 + n for n in range(8)}

TANK_PROMPT = """Isometric pixel art of a small above-ground fuel tank at a bus or train depot in continental Europe in 2020, drawn as sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep each piece where it is and the same size, and draw nothing outside them. The second attached image is the fuel farm drawn earlier for this game's airports: match its white weathered steel tanks, grey steel, orange pipework, pixel art style, shading and level of detail, so fuel looks the same everywhere. Draw only the pieces below, never that fuel farm.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur. Textured surfaces with slight dither and noise, never smooth flat areas.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Lightly weathered and in daily use: some grime and streaks, never brand new, never derelict.
- Flat pure blue background (#0000FF) everywhere outside the pieces, also under and between them: no grass, no ground, no pad, no base plate and no shadows on the blue. Each piece stands straight on the blue.
- No text, letters, numbers, logos, signs or hazard labels. No people, no vehicles.

Two separate pieces side by side, the same small depot fuel tank seen turned two ways, each alone with blue around it:
- One horizontal cylindrical steel fuel tank lying on two dark steel saddles, white like the fuel farm's tanks, round at both ends, with a small manhole and vent pipe on top and a short orange fill pipe.
- At one end a small grey fuel dispenser pump cabinet with a black hose, a bit shorter than the tank.
- Left piece: the tank lies from upper right to lower left. Right piece: the tank lies from upper left to lower right.

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at an eighth of this size, a few pixels across, so favour big clear shapes over fine detail."""

def palette() -> np.ndarray:
	colours = Image.open(PALETTE_SHEET).getpalette()
	if colours is None:
		raise SystemExit(f"{PALETTE_SHEET} has no palette")
	return np.array(colours[:768]).reshape(256, 3)


def horizontal(along_x: bool, tx: float, ty: float):
	"""Tank look b: a white tank on two saddles with a pump at its front end, lying along X or Y."""
	def draw(pen: Pen) -> None:
		if along_x:
			for sx in (1.4, 5.4):
				pen.box(tx + sx, tx + sx + 0.8, ty + 0.6, ty + 3.2, 0, 1.6, SADDLE, SADDLE)
			pen.box(tx + 0.6, tx + 7.0, ty + 0.4, ty + 3.4, 1.6, 4.8, TANK, mix(TANK, 1.04))
			pen.box(tx + 7.0, tx + 7.8, ty + 3.4, ty + 4.4, 0, 4.0, PUMP, mix(PUMP, 1.1))
		else:
			for sy in (1.4, 5.4):
				pen.box(tx + 0.6, tx + 3.2, ty + sy, ty + sy + 0.8, 0, 1.6, SADDLE, SADDLE)
			pen.box(tx + 0.4, tx + 3.4, ty + 0.6, ty + 7.0, 1.6, 4.8, TANK, mix(TANK, 1.04))
			pen.box(tx + 3.4, tx + 4.4, ty + 7.0, ty + 7.8, 0, 4.0, PUMP, mix(PUMP, 1.1))
	return draw


def tank_guide() -> Image.Image:
	pieces = [Piece("tank_x", (0, 0), "tank", horizontal(True, 0, 0), clipped=False), Piece("tank_y", (0, 1), "tank", horizontal(False, -4, 16), clipped=False)]
	return Sheet("tank", "a depot fuel tank", pieces, "", size=(80, 45)).scene()


def farm() -> Image.Image:
	return Image.open(FARM).convert("RGB").crop(FARM_CROP)


def draw(art: Art, count: int, work: Path) -> None:
	scene = tank_guide()
	reference = scene.resize((scene.width * art.guide_scale, scene.height * art.guide_scale), Image.Resampling.NEAREST)
	work.mkdir(parents=True, exist_ok=True)
	reference.save(work / f"{art.name}_reference.png")
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in work.glob(f"{art.name}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(TANK_PROMPT, [reference, farm()], work / f"{art.name}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


def background(rgb: np.ndarray) -> np.ndarray:
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	return gemini_cut.is_background(rgb) | (b - np.maximum(r, g) > 50)


def pieces(rgb: np.ndarray, count: int) -> list[tuple[slice, slice]]:
	"""The @p count biggest drawn blobs, left to right."""
	solid = ~background(rgb)
	labels, found = ndimage.label(solid)
	sizes = ndimage.sum(solid, labels, range(1, found + 1))
	biggest = np.argsort(sizes)[::-1][:count] + 1
	boxes = ndimage.find_objects(labels)
	chosen = [boxes[n - 1] for n in biggest]
	return sorted(chosen, key=lambda box: box[1].start)


def cut_piece(rgb: np.ndarray, box: tuple[slice, slice], width: int, colours: np.ndarray, seed: int) -> np.ndarray:
	"""One blob at @p width game pixels, quantised to the art slots and grained. Each game pixel is drawn where most of
	its cell is, in the median colour of the cell's drawn middle, since an average blurs Gemini's small details away."""
	crop_rgb = rgb[box]
	solid = ~background(crop_rgb)
	clean = gemini_cut.dehalo(crop_rgb, ~solid)
	pitch = crop_rgb.shape[1] / width
	height = max(1, round(crop_rgb.shape[0] / pitch))
	small = np.zeros((height, width, 3))
	keep = np.zeros((height, width), bool)
	middle = max(1, round(pitch / 4))
	for row in range(height):
		for column in range(width):
			top, left = round(row * pitch), round(column * pitch)
			cell = solid[top:round(top + pitch), left:round(left + pitch)]
			if cell.size == 0 or cell.mean() <= 0.5:
				continue
			cy, cx = round((row + 0.5) * pitch), round((column + 0.5) * pitch)
			window = (slice(max(cy - middle, 0), cy + middle + 1), slice(max(cx - middle, 0), cx + middle + 1))
			drawn = clean[window][solid[window]]
			if drawn.size == 0:
				drawn = clean[top:round(top + pitch), left:round(left + pitch)][cell]
			small[row, column] = np.median(drawn, 0)
			keep[row, column] = True
	flat = gemini_cut.quantise(small, keep, colours, SLOTS)
	return gemini_cut.grain(flat, colours, SLOTS, seed=seed)


def trim(cell: np.ndarray) -> np.ndarray:
	"""The cell cut to its drawn pixels, since the cut can leave an empty edge row or column that would shift the anchor."""
	rows = np.flatnonzero(cell.any(1))
	columns = np.flatnonzero(cell.any(0))
	return cell[rows[0]:rows[-1] + 1, columns[0]:columns[-1] + 1]


def offsets(name: str, cell: np.ndarray) -> tuple[int, int]:
	"""A tank's offsets from its footprint's north corner at ground."""
	height, width = cell.shape
	along_x = name == "tank_x"
	length_x = TANK_LENGTH if along_x else TANK_DEPTH
	length_y = TANK_DEPTH if along_x else TANK_LENGTH
	# The sprite's left edge on the footprint's west corner and its bottom row on the south corner, as a tile sprite's -31.
	return -2 * length_x + 1, length_x + length_y - height


def cut(art: Art) -> None:
	"""Cuts the folder's picked.png into the tank's two views at its footprint's width, its body on the company ramp."""
	rgb = np.asarray(Image.open(art.folder / "picked.png").convert("RGB")).astype(float)
	colours = palette()
	boxes = pieces(rgb, len(art.sprites))
	cells = []
	for n, box in enumerate(boxes):
		cell = paint_body(trim(cut_piece(rgb, box, 2 * (TANK_DEPTH + TANK_LENGTH), colours, n)), colours)
		cells.append((art.sprites[n], cell, *offsets(art.sprites[n], cell)))
	write_sheet(cells, art.folder, colours)
	gemini_cut.save(np.asarray(Image.open(art.folder / "sprites.png")), colours, art.folder / "preview_8x.png", 8)


# grfcodec 6.1 hangs on an nfo without its escape and format lines, so the header copies the one it writes.
NFO_HEADER = """// Written by tools/depot_art/depot_art.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def sheet_cells(folder: Path, names: tuple[str, ...]) -> list[tuple[str, np.ndarray, int, int]]:
	"""The named cells of a folder's sprites.png, each with its offsets from sprites.json."""
	sheet = np.asarray(Image.open(folder / "sprites.png"))
	layout = json.loads((folder / "sprites.json").read_text())
	cells = []
	for name in names:
		x, y, w, h, xoffs, yoffs = layout[name]
		cells.append((name, sheet[y:y + h, x:x + w], xoffs, yoffs))
	return cells


def write_sheet(cells: list[tuple[str, np.ndarray, int, int]], folder: Path, colours: np.ndarray) -> None:
	"""Packs @p cells in a row into the folder's sprites.png and sprites.json."""
	width = sum(cell.shape[1] for _, cell, _, _ in cells) + GAP * (len(cells) + 1)
	height = max(cell.shape[0] for _, cell, _, _ in cells) + 2 * GAP
	sheet = np.zeros((height, width), np.uint8)
	layout = {}
	x = GAP
	for name, cell, xoffs, yoffs in cells:
		sheet[GAP:GAP + cell.shape[0], x:x + cell.shape[1]] = cell
		layout[name] = [x, GAP, cell.shape[1], cell.shape[0], xoffs, yoffs]
		x += cell.shape[1] + GAP
	folder.mkdir(parents=True, exist_ok=True)
	gemini_cut.save(sheet, colours, folder / "sprites.png")
	(folder / "sprites.json").write_text(json.dumps(layout, indent="\t") + "\n")


def paint_body(cell: np.ndarray, colours: np.ndarray) -> np.ndarray:
	"""The cut tank with every grey of its body on the company ramp step of its brightness, since at 20 pixels a seam or
	rim left grey reads as a stray speck on a coloured tank. The pump is the mid greys joined to its blue-grey screen and
	keeps its colours."""
	rgb = colours[cell].astype(int)
	light = rgb.mean(-1)
	drawn = cell != 0
	greyish = drawn & (rgb.max(-1) - rgb.min(-1) <= 24) & (light >= BODY_DARKEST)
	screen = drawn & (rgb[..., 2] - rgb[..., :2].max(-1) >= 24)
	labels, _ = ndimage.label(screen | (greyish & (light < PUMP_LIGHTEST)))
	pump = np.isin(labels, np.unique(labels[screen]))
	step = np.clip(np.rint(201 + (light - PUMP_LIGHTEST) / 16), 198, 205).astype(np.uint8)
	return np.where(greyish & ~pump, step, cell).astype(np.uint8)


def recolour(cell: np.ndarray, mapping: dict[int, int]) -> np.ndarray:
	table = np.arange(256, dtype=np.uint8)
	table[list(mapping)] = list(mapping.values())
	return table[cell]


def paste(canvas: np.ndarray, cell: np.ndarray, x: int, y: int) -> None:
	solid = cell != 0
	canvas[y:y + cell.shape[0], x:x + cell.shape[1]][solid] = cell[solid]


def narrow_preview(sprites: depot_narrow.Sprites, narrowed: dict[str, tuple[np.ndarray, int, int]]) -> np.ndarray:
	"""Each narrowed depot on its ground with its far walls and the tank, full on the top row of each kind and empty
	below it, laid out like the game draws them."""
	tanks = {name: (cell, xoffs, yoffs) for name, cell, xoffs, yoffs in sheet_cells(TANK_ART.folder, TANK_ART.sprites)}
	kinds = ("road", "rail", "tram")
	cell_w, cell_h, top = 72, 92, 54
	canvas = np.full((cell_h * 2 * len(kinds), cell_w * 4), 0, np.uint8)
	for k, kind in enumerate(kinds):
		for full in (True, False):
			for direction, place in enumerate(depot_narrow.TANK_PLACES[kind]):
				name = f"{kind}_{('ne', 'se', 'sw', 'nw')[direction]}"
				origin_x = direction * cell_w + cell_w // 2
				origin_y = (2 * k + (0 if full else 1)) * cell_h + top
				ground = depot_narrow.GRASS if kind == "rail" else depot_narrow.CONCRETE
				cell, xoffs, yoffs = sprites.get("ogfx1_base", ground)
				paste(canvas, cell, origin_x + xoffs, origin_y + yoffs)
				along_x = direction in (0, 2)
				if kind == "rail":
					cell, xoffs, yoffs = narrowed["pad_x" if along_x else "pad_y"]
					paste(canvas, cell, origin_x + xoffs, origin_y + yoffs)
				big = next(stock for stock in depot_narrow.BIG if stock.name == name)
				pieces = []
				if name in depot_narrow.SMALL:
					small = depot_narrow.SMALL[name]
					cell, xoffs, yoffs = sprites.get(small.grf, small.sprite)
					pieces.append((small.moved(small.cut.far_shift), cell, xoffs, yoffs))
				pieces.append((big.moved(big.cut.near_shift), *narrowed[name]))
				cell, xoffs, yoffs = tanks["tank_x" if along_x else "tank_y"]
				pieces.append((place, recolour(cell, PREVIEW_FULL if full else PREVIEW_EMPTY), xoffs, yoffs))
				for box, cell, xoffs, yoffs in pieces:
					box_x, box_y = depot_narrow.project(*box)
					paste(canvas, cell, origin_x + int(box_x) + xoffs, origin_y + int(box_y) + yoffs)
	return canvas


def narrow() -> None:
	"""Cuts the stock depots narrower into art/depot_narrow, with a preview of every depot and its tank."""
	colours = palette()
	with depot_narrow.decoded() as sprites:
		narrowed = depot_narrow.build(sprites)
		write_sheet([(name, *narrowed[name]) for name in NARROW_SLOTS], NARROW, colours)
		gemini_cut.save(narrow_preview(sprites, narrowed), colours, NARROW / "preview_3x.png", 3)
	print(f"{len(NARROW_SLOTS)} sprites written to {NARROW}")


def grf(folder: Path, target: Path) -> None:
	"""The tank's two views then the narrowed depots and pads in slot order, one sheet and nfo at normal zoom, encoded
	as a container 2 grf."""
	items = [*sheet_cells(TANK_ART.folder, TANK_ART.sprites), *sheet_cells(NARROW, NARROW_SLOTS)]
	folder.mkdir(parents=True, exist_ok=True)
	width = sum(cell.shape[1] for _, cell, _, _ in items) + GAP * (len(items) + 1)
	height = max(cell.shape[0] for _, cell, _, _ in items) + 2 * GAP
	canvas = np.zeros((height, width), np.uint8)
	lines = []
	x = GAP
	for number, (name, cell, xoffs, yoffs) in enumerate(items):
		canvas[GAP:GAP + cell.shape[0], x:x + cell.shape[1]] = cell
		lines.append(f"{number:5} sprites/depot_art.png 8bpp {x:4} {GAP:4} {cell.shape[1]:4} {cell.shape[0]:4} {xoffs:4} {yoffs:4} normal")
		print(f"{number:3} {name:10} {cell.shape[1]:3}x{cell.shape[0]:<3} at ({xoffs}, {yoffs})")
		x += cell.shape[1] + GAP
	gemini_cut.save(canvas, palette(), folder / "depot_art.png")
	(folder / "depot_art.nfo").write_text(NFO_HEADER + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(folder, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "depot_art.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "depot_art.grf", target)
	print(f"{len(items)} sprites written to {target}")


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	commands = parser.add_subparsers(dest="command", required=True)
	commands.add_parser("guide", help="write the tank's mockup.png")
	draw_parser = commands.add_parser("draw", help="ask Gemini for new tank pictures")
	draw_parser.add_argument("count", type=int)
	draw_parser.add_argument("work", type=Path)
	commands.add_parser("cut", help="cut the tank's picked.png into sprites")
	commands.add_parser("narrow", help="cut the stock depots narrower")
	grf_parser = commands.add_parser("grf", help="write depot_art.grf")
	grf_parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout or worktree to write into")
	grf_parser.add_argument("--out", type=Path, help="write the sheet, nfo and grf into this folder instead")
	args = parser.parse_args()
	if args.command == "guide":
		tank_guide().save(TANK_ART.folder / "mockup.png")
	elif args.command == "draw":
		draw(TANK_ART, args.count, args.work)
	elif args.command == "cut":
		cut(TANK_ART)
	elif args.command == "narrow":
		narrow()
	elif args.out:
		grf(args.out, args.out / "depot_art.grf")
	else:
		baseset = args.jgrpp.resolve() / "media" / "baseset"
		if not baseset.is_dir():
			raise SystemExit(f"{baseset} is no jgrpp base set folder")
		grf(baseset / "depot_art", baseset / "depot_art.grf")


if __name__ == "__main__":
	main()
