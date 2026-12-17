"""Ships drawn for the ship set, shared by `dredger.py`, `crewboat.py`, `tug.py` and `pilotboat.py`: guide, draw, cut.

A ship is drawn as boxes in the five views a mirror cannot make, on two rows (empty on top, loaded below), sent to
Seedream (or to Gemini to refine a Seedream picture) with FISH's ships as the style. The cut writes
art/ships/<key>_sprites.png and the <key> entry of art/ships/sprites.json in a FISH ship's boxes and offsets, each view
placed where that ship's sits, and moving with its wake.
"""
import json
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import gemini_api
import page
from gemini_cut import (dehalo, downsample, drop_isolated, from_lab, grain, grain_steps, grow, is_background, owners, save,
	smooth, to_lab, toned)
from vehicle_sprites import GREEN_SLOTS, SLOTS, quantise, static_slots
from vehicles import BLUE, COMPANY_GREEN, DRAWN, Part, View, bounds

ART = Path(__file__).resolve().parent.parent.parent / "art" / "ships"
SHEET = ART / "ships_sprites.png"
SPRITES = ART / "sprites.json"
TRAWLER = "cape_spear_trawler"
DIRECTIONS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
MIRRORED = {"SW": "SE", "W": "E", "NW": "NE"}
STATES = ["still_empty", "moving_empty", "still_full", "moving_full"]
VIEW_X = (20, 60, 186, 328, 454, 494, 620, 762)
ROW_PITCH = 92
REACH = 6
COMPANY_FIRST = 198
FIT_MARGIN = (6, 10)  # blocks around a guide view searched for its drawing, across and down
FIT_LEAST = 3

Sprite = np.ndarray
# Puts a loaded view's cargo pixels on the cargo's own colours: indices, the picture's colours, the cargo mask, the palette.
CargoColours = Callable[[np.ndarray, np.ndarray, np.ndarray, np.ndarray], None]


@dataclass(frozen=True)
class Layout:
	"""Where the guide puts its views: the scene's size, each view's middle column and each row's bottom, in game pixels."""

	size: tuple[int, int]
	column_middle: dict[str, int]
	row_bottom: dict[str, int]


LAYOUT = Layout((224, 126), {"N": 14, "NE": 54, "E": 112, "SE": 170, "S": 210}, {"empty": 56, "full": 112})


@dataclass(frozen=True)
class ShipArt:
	"""One drawn ship: its sprites.json key, its boxes by load, its prompts and the FISH ship it takes boxes and wake from.

	A ship without is_cargo draws the same on both rows, and its loaded states copy its empty ones.
	"""

	key: str
	parts: Callable[[bool], list[Part]]
	base: str
	style_ships: tuple[str, ...]
	prompt: str
	refine_prompt: str
	is_cargo: Callable[[Part], bool] | None = None
	cargo_colours: CargoColours | None = None
	fit_views: bool = False  # resample each view onto its guide box (fitted_scene)
	# Keeps only the base's wake this close to the hull, since a ship shorter than its base would trail specks of it.
	wake_reach: int | None = None
	layout: Layout = LAYOUT  # a wider one for a ship whose views would overlap in the default

	@property
	def out(self) -> Path:
		return ART / f"{self.key}_sprites.png"

	@property
	def work(self) -> Path:
		return page.WORK / self.key


class ShipView(View):
	"""A view at one scale in every direction, as FISH draws its ships, unlike the base set's stretched road vehicles."""

	def __init__(self, parts: list[Part], direction: str) -> None:
		super().__init__(parts, direction)
		self.scale = 1.0


Polygon = tuple[list[tuple[float, float]], tuple[int, int, int], Part]


def placed(art: ShipArt, row: str, direction: str) -> list[Polygon]:
	"""A view's polygons moved so its middle sits on its column and its bottom on its row."""
	painted = ShipView(art.parts(row == "full"), direction).painted()
	left, right, _, bottom = bounds([outline for outline, _, _ in painted])
	dx = round(art.layout.column_middle[direction] - (left + right) / 2)
	dy = round(art.layout.row_bottom[row] - bottom)
	return [([(x + dx, y + dy) for x, y in outline], colour, part) for outline, colour, part in painted]


def layer(art: ShipArt, row: str, direction: str, only: Callable[[Part], bool] | None = None) -> Image.Image:
	"""The view drawn in its colours, or with only, a mask of the parts it picks as front-most."""
	image = Image.new("RGBA" if only is None else "L", art.layout.size)
	draw = ImageDraw.Draw(image)
	for outline, colour, part in placed(art, row, direction):
		fill = (*colour, 255) if only is None else (255 if only(part) else 0)
		draw.polygon(outline, fill=fill)
	return image


def scene(art: ShipArt) -> Image.Image:
	image = Image.new("RGBA", art.layout.size, (*BLUE, 255))
	for row in art.layout.row_bottom:
		for direction in DRAWN:
			image.alpha_composite(layer(art, row, direction))
	return image.convert("RGB")


def ship_palette() -> np.ndarray:
	"""The DOS palette of the stock ship sheet, which every drawn ship's sheet shares."""
	colours = Image.open(SHEET).getpalette()
	assert colours is not None
	return np.array(colours[:768]).reshape(256, 3)


def sheet_views(name: str, state: str) -> list[np.ndarray]:
	"""A ship's eight views in one state from the stock ship sheet, each its full box."""
	sheet = np.asarray(Image.open(SHEET))
	entry = json.loads(SPRITES.read_text())[name]
	return [sheet[y:y + h, x:x + w] for x, y, w, h, _, _ in entry["states"][state]]


def style_picture(art: ShipArt) -> Image.Image:
	"""FISH ships in the five drawn views on blue, their company colour shown as the green the mockup paints."""
	palette = ship_palette().astype(np.uint8)
	colours = palette.copy()
	colours[0] = BLUE
	colours[COMPANY_FIRST:COMPANY_FIRST + 8] = COMPANY_GREEN
	# The second company colour, which FISH draws green, would teach that green is anything but the hull.
	colours[80:88] = palette[[4, 5, 6, 7, 8, 9, 10, 11]]
	rows = []
	for name in art.style_ships:
		cells = []
		for view in sheet_views(name, "still_empty")[:5]:
			ys, xs = np.nonzero(view)
			cells.append(view[ys.min() - 2:ys.max() + 3, xs.min() - 2:xs.max() + 3])
		height = max(cell.shape[0] for cell in cells)
		row = np.zeros((height, sum(cell.shape[1] + 6 for cell in cells)), np.uint8)
		x = 0
		for cell in cells:
			row[height - cell.shape[0]:, x:x + cell.shape[1]] = cell
			x += cell.shape[1] + 6
		rows.append(row)
	width = max(row.shape[1] for row in rows)
	stacked = np.concatenate([np.pad(row, ((0, 4), (0, width - row.shape[1]))) for row in rows])
	image = Image.fromarray(colours[stacked], "RGB")
	return image.resize((image.width * 8, image.height * 8), Image.Resampling.NEAREST)


def guide(art: ShipArt) -> None:
	art.work.mkdir(parents=True, exist_ok=True)
	mockup = scene(art)
	mockup.resize((art.layout.size[0] * 8, art.layout.size[1] * 8), Image.Resampling.NEAREST).save(art.work / "reference.png")
	style_picture(art).save(art.work / "style.png")
	print(f"wrote {art.work / 'reference.png'} and {art.work / 'style.png'}")


def draw(art: ShipArt, count: int, refine: Path | None) -> None:
	guide(art)
	reference = Image.open(art.work / "reference.png").convert("RGB")
	style = Image.open(art.work / "style.png").convert("RGB")
	model = gemini_api.GEMINI if refine else gemini_api.SEEDREAM
	images = [Image.open(refine).convert("RGB"), reference, style] if refine else [reference, style]
	prompt = art.refine_prompt if refine else art.prompt
	prefix = "gemini" if refine else "seedream"
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in art.work.glob(f"{prefix}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(prompt, images, art.work / f"{prefix}_{n}.png", page.WORK / "gemini_ledger.jsonl", "16:9", model=model)


def content_grid(art: ShipArt, picture: Path) -> tuple[tuple[float, float], tuple[float, float]]:
	"""The block grid from where the ships start and end, left to right and at the bottom, against the guide.

	fit_grid's edge search took Gemini's blocks for 3% wider than they are and read past the picture's right edge.
	"""
	guide_drawn = ~is_background(np.asarray(scene(art)).astype(float))
	drawn = ~is_background(np.asarray(Image.open(picture).convert("RGB")).astype(float))
	guide_columns = np.nonzero(guide_drawn.any(0))[0]
	columns = np.nonzero(drawn.any(0))[0]
	pitch = (columns.max() + 1 - columns.min()) / (guide_columns.max() + 1 - guide_columns.min())
	x0 = columns.min() - guide_columns.min() * pitch
	y0 = np.nonzero(drawn.any(1))[0].max() + 1 - (np.nonzero(guide_drawn.any(1))[0].max() + 1) * pitch
	return (x0 + pitch / 2 - 0.5, pitch), (y0 + pitch / 2 - 0.5, pitch)


def middle_run(filled: np.ndarray, middle: float) -> tuple[int, int]:
	"""The run of filled lines nearest middle, so a neighbouring view's edge inside the search never widens the box.

	Lines of a few drawn pixels count as filled, so a speck of noise never widens it either.
	"""
	lines = np.nonzero(filled)[0]
	if not len(lines):
		raise ValueError("nothing drawn")
	runs = np.split(lines, np.nonzero(np.diff(lines) > 1)[0] + 1)
	run = min(runs, key=lambda run: 0 if run[0] <= middle <= run[-1] else min(abs(run[0] - middle), abs(run[-1] - middle)))
	return int(run[0]), int(run[-1]) + 1


def fitted_scene(picture: Path, grid_x: tuple[float, float], grid_y: tuple[float, float], views: list[tuple[str, str]],
	layers: list[np.ndarray], size: tuple[int, int]) -> tuple[np.ndarray, list[np.ndarray]]:
	"""The picture at game size with each view scaled to its guide's width, since Seedream draws some ships bigger than the guide.

	A view keeps the height it was drawn with, standing on its guide's bottom, since Seedream draws superstructures taller.

	Args:
		picture: The drawn picture.
		grid_x: The whole picture's block grid across, from content_grid, which finds each view's drawing.
		grid_y: The same down.
		views: Each drawn view's row and direction.
		layers: Each view's guide mask.
		size: The scene's rows and columns.

	Returns:
		The scene as float RGB, blue outside the views, and each view's box, which stands in for its guide mask.
	"""
	drawn = ~is_background(np.asarray(Image.open(picture).convert("RGB")).astype(float))
	scene_fitted = np.zeros((*size, 3))
	scene_fitted[...] = BLUE
	boxes = []
	(x_first, pitch), (y_first, _) = grid_x, grid_y
	for (row, direction), mask in zip(views, layers):
		gx0, gy0, gx1, gy1 = bbox(mask)
		left = max(0, round(x_first + (gx0 - FIT_MARGIN[0]) * pitch))
		top = max(0, round(y_first + (gy0 - FIT_MARGIN[1]) * pitch))
		right = round(x_first + (gx1 + FIT_MARGIN[0]) * pitch)
		bottom = round(y_first + (gy1 + FIT_MARGIN[1]) * pitch)
		region = drawn[top:bottom, left:right]
		try:
			bx0, bx1 = middle_run(region.sum(0) >= FIT_LEAST, x_first + (gx0 + gx1) / 2 * pitch - left)
			# Only the view's own columns, since a neighbour inside the margin would join its rows to this view's.
			by0, by1 = middle_run(region[:, bx0:bx1].sum(1) >= FIT_LEAST, y_first + (gy0 + gy1) / 2 * pitch - top)
		except ValueError as error:
			raise ValueError(f"{row} {direction}: {error} near its guide") from error
		bx0, bx1, by0, by1 = bx0 + left, bx1 + left, by0 + top, by1 + top
		scale = (bx1 - bx0) / (gx1 - gx0)
		height = round((by1 - by0) / scale)
		top_fitted = gy1 - height
		box = np.zeros(size, bool)
		box[max(0, top_fitted):gy1, gx0:gx1] = True
		if top_fitted < 0 or any((box & other).any() for other in boxes):
			raise ValueError(f"{row} {direction}: drawn {height} rows tall, into another view")
		scene_fitted[top_fitted:gy1, gx0:gx1] = downsample(picture, (bx0 + scale / 2 - 0.5, scale), (by0 + scale / 2 - 0.5, scale),
			(height, gx1 - gx0))
		boxes.append(box)
		print(f"{row} {direction}: drawn {scale / pitch:.2f} the guide's length, {height} rows against its {gy1 - gy0}")
	return scene_fitted, boxes


def attached(mask: np.ndarray) -> np.ndarray:
	"""The mask's pixels joined to a solid body, dropping small loose specks that drop_isolated keeps since they touch each other."""
	height, width = mask.shape
	padded = np.pad(mask, 1)
	around = sum(padded[dy:dy + height, dx:dx + width].astype(int) for dy in (0, 1, 2) for dx in (0, 1, 2))
	out = mask & (around >= 6)
	while True:
		grown = grow(out, 1) & mask
		if (grown == out).all():
			return out
		out = grown


def cut_views(art: ShipArt, picture: Path, palette: np.ndarray) -> dict[tuple[str, str], Sprite]:
	"""Each drawn view of each row as palette indices, the full row's view taking the empty one's pixels outside its cargo."""
	size = (art.layout.size[1], art.layout.size[0])
	views = [(row, direction) for row in art.layout.row_bottom for direction in DRAWN]
	layers = [np.asarray(layer(art, *view))[..., 3] > 0 for view in views]
	grid_x, grid_y = content_grid(art, picture)
	print(f"grid x {grid_x[0]:.2f} + {grid_x[1]:.3f} n, y {grid_y[0]:.2f} + {grid_y[1]:.3f} n")
	owned = layers
	if art.fit_views:
		scene_raw, owned = fitted_scene(picture, grid_x, grid_y, views, layers, size)
	else:
		scene_raw = downsample(picture, grid_x, grid_y, size)
	background = is_background(scene_raw)
	clean = smooth(dehalo(scene_raw, background))
	clean_toned = np.clip(from_lab(toned(to_lab(clean))), 0, 255)
	masks = {(n, 0): mask for n, mask in enumerate(owned)}
	owner = owners(~background, masks)
	reachable = [slot for slot in static_slots(palette) if slot not in GREEN_SLOTS]
	steps = grain_steps(palette, reachable)
	empty = np.zeros(size, bool)
	cut: dict[tuple[str, str], np.ndarray] = {}
	frames: dict[tuple[str, str], tuple[int, int]] = {}
	for n, (row, direction) in enumerate(views):
		far = (owner == n) & ~grow(owned[n], REACH)
		if far.any():
			print(f"{row} {direction}: dropped {int(far.sum())} pixels over {REACH} from the view")
		mine = attached(drop_isolated((owner == n) & ~far))
		indices = quantise(clean, mine, palette, empty, empty, False, match_base_set=True)
		if row == "full" and art.is_cargo and art.cargo_colours:
			art.cargo_colours(indices, clean_toned, grow(np.asarray(layer(art, row, direction, art.is_cargo)) > 0, 2), palette)
		indices = grain(indices, palette, SLOTS, seed=n, steps=steps, narrow=True)
		ys, xs = np.nonzero(mine)
		ys_mock, xs_mock = np.nonzero(layers[n])
		shift = ((int(xs.min()) + int(xs.max())) // 2 - (int(xs_mock.min()) + int(xs_mock.max())) // 2, int(ys.max()) - int(ys_mock.max()))
		if shift != (0, 0):
			print(f"{row} {direction}: drawn {shift} pixels off the mockup")
		cut[row, direction] = indices
		frames[row, direction] = shift
	out: dict[tuple[str, str], Sprite] = {}
	row_gap = art.layout.row_bottom["full"] - art.layout.row_bottom["empty"]
	for direction in DRAWN:
		empty_view = cut["empty", direction]
		full_view = empty_view.copy()
		if art.is_cargo:
			(ex, ey), (fx, fy) = frames["empty", direction], frames["full", direction]
			cargo = np.asarray(layer(art, "full", direction, art.is_cargo)) > 0
			# The full row's cargo pixels, moved onto the empty row's drawing by the two rows' own drift.
			region = grow(np.roll(cargo, (ey - row_gap, ex), (0, 1)), 1)
			source = np.roll(cut["full", direction], (ey - fy - row_gap, ex - fx), (0, 1))
			take = region & (source != 0)
			full_view[take] = source[take]
		ys, xs = np.nonzero((empty_view != 0) | (full_view != 0))
		box = (slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1))
		out["empty", direction] = empty_view[box]
		out["full", direction] = full_view[box]
	for load in ("empty", "full"):
		for direction, source_direction in MIRRORED.items():
			out[load, direction] = out[load, source_direction][:, ::-1].copy()
	return out


def bbox(view: np.ndarray) -> tuple[int, int, int, int]:
	ys, xs = np.nonzero(view)
	return int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1


def assemble(art: ShipArt, sprites: dict[tuple[str, str], Sprite]) -> tuple[np.ndarray, dict]:
	"""The sheet and the sprites.json entry: each view in the base ship's box, its middle and bottom where the base's are."""
	base = json.loads(SPRITES.read_text())[art.base]
	still = sheet_views(art.base, "still_empty")
	sheet = np.zeros((10 + ROW_PITCH * 5, VIEW_X[-1] + 114), np.uint8)
	entry: dict[str, object] = {"states": {}}
	for r, state in enumerate(STATES):
		load = state.split("_")[1]
		moving = state.startswith("moving")
		base_still = sheet_views(art.base, f"still_{load}")
		base_moving = sheet_views(art.base, f"moving_{load}")
		y = 10 + ROW_PITCH * r
		row = []
		for d, direction in enumerate(DIRECTIONS):
			_, _, w, h, xrel, yrel = base["states"][state][d]
			box = np.zeros((h, w), np.uint8)
			sprite = sprites[load, direction]
			left, _, right, bottom = bbox(still[d])
			x0 = (left + right) // 2 - sprite.shape[1] // 2
			y0 = bottom - sprite.shape[0]
			if x0 < 0 or y0 < 0 or x0 + sprite.shape[1] > w:
				raise SystemExit(f"{state} {direction}: the sprite does not fit the base ship's box")
			target = box[y0:y0 + sprite.shape[0], x0:x0 + sprite.shape[1]]
			target[sprite != 0] = sprite[sprite != 0]
			if load == "full" and art.is_cargo:
				# Loaded, it sits a pixel deeper, its bottom row under the water, as FISH's ships do.
				box[1:] = box[:-1].copy()
				box[0] = 0
				box[bottom] = 0
			if moving:
				foam = (base_moving[d] != 0) & (base_still[d] == 0)
				wake = np.where(foam & (box == 0), base_moving[d], 0)
				middle = (left + right) // 2
				# Bow wave under a wider hull than the base's moves out past its side, or a tug seen bow on has none. Only in
				# the S view's lower half, since only there is sideways away from the hull, and higher foam is wake it hides.
				covered = foam & (box != 0) if direction == "S" else np.zeros_like(foam)
				drawn_rows = np.nonzero(box.any(1))[0]
				covered[:(drawn_rows.min() + drawn_rows.max()) // 2] = False
				# Innermost first on both sides, so each side keeps the same foam.
				for fy, fx in sorted(zip(*np.nonzero(covered)), key=lambda pixel: abs(int(pixel[1]) - middle)):
					step = 1 if fx >= middle else -1
					free = [x for x in (fx + step, fx + 2 * step) if 0 <= x < w and box[fy, x] == 0 and wake[fy, x] == 0]
					if free:
						wake[fy, free[0]] = base_moving[d][fy, fx]
				if art.wake_reach is not None:
					wake[~grow(box != 0, art.wake_reach)] = 0
				box[wake != 0] = wake[wake != 0]
			sheet[y:y + h, VIEW_X[d]:VIEW_X[d] + w] = box
			row.append([VIEW_X[d], y, w, h, xrel, yrel])
		entry["states"][state] = row
	# The buy menu shows the W view, as FISH's does, 22 rows ending at its bottom.
	west = sheet[10:10 + 48, VIEW_X[6]:VIEW_X[6] + 138]
	left, _, right, bottom = bbox(west)
	width = right - left
	y = 10 + ROW_PITCH * 4
	sheet[y:y + 22, VIEW_X[0]:VIEW_X[0] + width] = west[bottom - 22:bottom, left:right]
	entry["purchase"] = [VIEW_X[0], y, width, 22, -int(width / 2), -10]
	entry["sheet"] = art.out.name
	return sheet, entry


def preview(art: ShipArt, sheet: np.ndarray, entry: dict, palette: np.ndarray) -> None:
	"""The base ship's rows, the trawler's and the drawn ship's, tight on water, for a peek beside the stock ships."""
	stock_sheet = np.asarray(Image.open(SHEET))
	stock = json.loads(SPRITES.read_text())
	water = int(np.abs(palette.astype(int) - np.array([52, 84, 132])).sum(1)[1:198].argmin()) + 1
	sources = [(stock_sheet, stock[name]) for name in dict.fromkeys((art.base, TRAWLER))] + [(sheet, entry)]
	cells = []
	for source, places in sources:
		for state in ("still_empty", "moving_full"):
			cells.append([source[y:y + h, x:x + w][8:70, :] for x, y, w, h, _, _ in places["states"][state]])
	trimmed = [[view[:, bbox(view)[0]:bbox(view)[2]] for view in row] for row in cells]
	width = max(sum(part.shape[1] + 6 for part in row) for row in trimmed)
	canvas = np.full((len(cells) * 62, width), water, np.uint8)
	for r, row in enumerate(trimmed):
		x = 0
		for part in row:
			target = canvas[r * 62:r * 62 + part.shape[0], x:x + part.shape[1]]
			target[part != 0] = part[part != 0]
			x += part.shape[1] + 6
	used = np.nonzero((canvas != water).any(0))[0].max() + 4
	save(canvas[:, :used], palette, art.work / "preview.png")


def cut(art: ShipArt, picture: Path, end_picture: Path | None) -> None:
	"""Cuts the picture, its S views from end_picture when given, since Gemini can turn that view the wrong way round."""
	palette = ship_palette()
	sprites = cut_views(art, picture, palette)
	if end_picture:
		ends = cut_views(art, end_picture, palette)
		sprites |= {(load, "S"): ends[load, "S"] for load in ("empty", "full")}
	sheet, entry = assemble(art, sprites)
	save(sheet, palette, art.out)
	Image.open(art.out).save(art.out, transparency=0)
	data = json.loads(SPRITES.read_text())
	data[art.key] = entry
	SPRITES.write_text(json.dumps(data, indent=1) + "\n")
	for state, row in entry["states"].items():
		company = sum(int(((sheet[y:y + h, x:x + w] >= COMPANY_FIRST) & (sheet[y:y + h, x:x + w] < COMPANY_FIRST + 8)).sum()) for x, y, w, h, _, _ in row)
		drawn = sum(int((sheet[y:y + h, x:x + w] != 0).sum()) for x, y, w, h, _, _ in row)
		print(f"{state}: {company} of {drawn} pixels company colour")
	art.work.mkdir(parents=True, exist_ok=True)
	preview(art, sheet, entry, palette)
	print(f"wrote {art.out} and the {art.key} entry of {SPRITES}")


def main(art: ShipArt) -> None:
	"""The command line each ship's script runs: guide, draw or cut."""
	usage = f"usage: {Path(sys.argv[0]).name} guide | draw <count> [gemini <picture>] | cut <picture> [S picture]"
	command = sys.argv[1] if len(sys.argv) > 1 else ""
	if command == "guide":
		guide(art)
	elif command == "draw" and (len(sys.argv) == 3 or len(sys.argv) == 5 and sys.argv[3] == "gemini"):
		draw(art, int(sys.argv[2]), Path(sys.argv[4]) if len(sys.argv) == 5 else None)
	elif command == "cut" and len(sys.argv) in (3, 4):
		cut(art, Path(sys.argv[2]), Path(sys.argv[3]) if len(sys.argv) == 4 else None)
	else:
		raise SystemExit(usage)
