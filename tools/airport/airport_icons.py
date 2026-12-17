# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The airport toolbar's six icons: code-drawn layouts redrawn on Seedream, restyled on Gemini and read back at 20
pixels (docs/sets-airport-icons.md Toolbar icons).

  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run airport_icons.py draw <count> <work dir>
  uv run airport_icons.py guide
  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run airport_icons.py refine <count> <work dir>
  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run airport_icons.py restyle <count> <work dir> [<restyle png> \
    [<icon>=<restyle png> ...]]
  INDSETS_WORK=<dir> uv run airport_icons.py check <out dir> <restyle png> [<icon>=<restyle png> ...]
  uv run airport_icons.py cut
  INDSETS_WORK=<dir> uv run airport_icons.py preview <png>

`draw` writes icon sheets in the base game's toolbar style to <work dir>/icons/sheet_<n>.png, where the hangar's
pick comes from. `guide` lays the five layouts of airport_icon_layouts.py and the hangar shrunk to 20 pixels on a grid
of 32 pixel blocks, art/airport/icons/guide.png. `refine` has Seedream redraw the guide as pixel art on that grid, to
<work dir>/icons/redraw_<n>.png. `restyle` reads the redraw back, tones and textures it like the stock icons into
<work dir>/icons/restyle_guide.png, and has Gemini redraw that in the stock icons' style, to
<work dir>/icons/restyle_<n>.png. Given restyle picks, as `check` takes them, it redraws their mix instead, to pull
icons from several restyles into one look. `check` lays a set of restyle picks out for the blind legibility and style
passes. Picks are copied into art/airport/icons/ by hand: the hangar's sheet, the redraw as redraw.png, and the
restyles RESTYLES names, once their set passed both. `cut` reads the picks back, one game pixel per block, to
art/airport/icons/icons.png, which `icons()` hands airport_grf.py. `preview` shows them on toolbar buttons beside the
stock ones and prints how close their tone and texture come.
"""
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from airport_art import ART, COMPANY, GLASS, Sprite, palette

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS / "industrysets"))

import gemini_api  # noqa: E402
import gemini_cut  # noqa: E402
from airport_icon_layouts import LAYOUTS, SIZE  # noqa: E402

ICONS = ("runway", "taxiway", "terminal", "stand", "hangar", "fuel_farm")
FOLDER = ART / "icons"
# The hangar's pick, a sheet in FOLDER and its place on it, row by row from the top left. The rest are LAYOUTS.
HANGAR = ("sheet_a.png", 4)
REDRAW = FOLDER / "redraw.png"
# Each icon's restyle pick in FOLDER. Every restyle draws the same guide from the same prompt, so picks mix.
RESTYLES = {"runway": "restyle_a.png", "taxiway": "restyle_a.png", "terminal": "restyle_c.png",
	"stand": "restyle_a.png", "hangar": "restyle_b.png", "fuel_farm": "restyle_a.png"}
ICON_SHEET = FOLDER / "icons.png"
# The guide in game pixels and each icon's top left corner on it.
GRID = (45, 80)
SLOTS = {"runway": (1, 4), "taxiway": (1, 30), "terminal": (1, 56), "stand": (23, 4), "hangar": (23, 30),
	"fuel_farm": (23, 56)}
BLOCK = 32
BLUE = (0, 0, 255)
BUTTON = (104, 124, 76)
# The toolbar button at the user's 175 per cent. Its icon stays 20 pixels, since sprites keep normal zoom until the
# interface scale reaches 200.
GAME_BUTTON = 37
# OpenGFX sprite numbers of stock toolbar icons. Seedream draws in their style, and the preview shows ours beside them.
STOCK = {"703": "bomb", "714": "remove", "1252": "rail", "1294": "rail_depot", "2430": "tunnel", "1310": "road",
	"1295": "road_depot", "749": "bus", "750": "truck", "746": "dock", "748": "ship_depot", "693": "buoy",
	"742": "trees", "4086": "transmitter"}
STOCK_SCALE = 16
PLAIN = [n for n in range(1, 215) if not (80 <= n < 88 or 198 <= n < 206)]
# The art's glass ramp reads mint at icon size, so the read back takes this teal one.
ICON_GLASS = list(range(155, 162))
# A box shrink averages the drawing's shades away, so the guide steps lightness and colour back up.
GUIDE_CONTRAST = 1.2
GUIDE_CHROMA = 1.25
# The drawing's soft rim, this share of a game pixel wide, counts little in the shrink.
RIM = 0.4
# Pixels darker than this are outline, unless company coloured. The tone, texture and figures leave the outline out.
OUTLINE_LIGHTNESS = 15.0
# Share of an icon's pixels that step a shade along their ramp. The flat redraw needs TEXTURE to reach the stock
# icons' flicker in the guide. The restyle comes back gritty and takes only DITHER as its grain pass.
TEXTURE = 0.5
DITHER = 0.15
# Lab hues of the magenta that marks company parts. Gemini shades it from plum (327) to lilac (316), and the background
# blue (306) and blue-grey asphalt (285 to 300) sit below the band.
COMPANY_HUES = (312.0, 345.0)
COMPANY_CHROMA = 20.0
# A drawn pixel with fewer drawn pixels than SPECK within SPECK_REACH of it is a stray speck, left out of the crop.
SPECK = 100
SPECK_REACH = 20

SHEET_PROMPT = """The picture shows toolbar icons from a 1990s isometric transport game, enlarged so each pixel is a \
square block. Draw six new toolbar icons for building an airport in exactly that pixel art style and that same \
isometric view from above as the rail, road and depot icons: a one pixel near-black outline round the object's own \
silhouette, light from the upper left with three or four flat shades per surface. No frame, no square tile, no sky and \
no scene behind: each icon is one object standing alone on the blue. Each object is as tall as it is wide, built up \
high so it fills a square the way the depot and bulldozer icons do, never a thin flat strip. Arrange them in a 3 by 2 \
grid on a flat pure blue (#0000FF) background, well apart. Every airline coloured part is magenta (#FF00FF) in light \
and shade. Windows are teal. No text, letters or numbers.
1. Runway: a small diamond of dark asphalt runway with white marks at the bottom, a big white airliner with a magenta \
tail climbing steeply above it, filling the upper half.
2. Taxiway: a diamond of grey taxiway with a yellow centre line on green grass, two tall blue edge lights on posts and \
a yellow taxi sign board on legs standing on it.
3. Terminal: a tall terminal block of two storeys, a big teal glass front, a white roof with a magenta band, a jet \
bridge reaching out at its foot.
4. Stand: a diamond of light grey concrete with yellow lines, a big white airliner with a magenta tail parked on it, \
its tail standing high.
5. Hangar: a tall hangar with a high grey arched roof, magenta walls, a wide open dark door.
6. Fuel farm: three tall round white fuel tanks with magenta bands on a small sand diamond."""

REFINE_PROMPT = """The first picture is a sheet of six toolbar icons for building an airport in a 1990s isometric \
transport game. Each icon is 20 by 20 game pixels and the sheet is enlarged so every game pixel is a 32 by 32 block. \
Redraw the sheet as crisp pixel art in the style of the icons in the second picture. Keep every icon exactly where it \
is and exactly as big, on the same block grid, every block one flat colour, a near-black outline one block wide round \
each icon and round each object inside it, and the same pure blue background. Each icon must read at a glance at 20 \
pixels by one bold shape, so keep shapes chunky and leave out small details: \
1 runway: a long low slab of grey asphalt, its two side faces showing, crossing the whole icon diagonally up to the \
right from the lower left corner, its top plain mid grey with a bold white centre line of dashes along it and white \
threshold bars at its near end and no other white on it. A small white airliner with a magenta tail, as small as the \
guide draws it, has just lifted off: it climbs nose up in the air above the runway's far end, a clear gap of \
background between it and the slab, \
2 taxiway: a wide grey asphalt taxiway slab bending in an L round the left corner, a bold yellow centre line \
following the bend, a dark edge under it. No grass and no plane, \
3 terminal: a long low terminal hall across the back of the icon, its long front facing the lower right all big \
panes of dark teal glass under a flat light roof with a magenta band, and a small white airliner with a magenta tail, \
as small as the guide draws it, parked nose to the lower left in front of the glass, seen from the same isometric \
angle, a clear gap between plane and hall, no tower, \
4 stand: a low block of light grey concrete, its two side faces showing, its top marked with a bold yellow box line \
round its edge and a yellow lead-in line, and a small white airliner with a magenta tail fin, as small as the guide \
draws it, parked in the middle of the box with its wheels on it, seen from the same isometric angle, the yellow box \
showing all round the plane, \
5 hangar: a hangar with a grey arched roof, magenta walls and a dark open door, \
6 fuel farm: two big squat round storage tanks, light grey with low domed lids and a magenta band, on a sand pad \
edged by a low earth wall. \
Light from the upper left with two or three flat shades a surface. Magenta is pure #FF00FF in light and shade. No \
text, letters or numbers."""

RESTYLE_PROMPT = """The first picture is a sheet of six toolbar icons for building an airport, each 20 by 20 game \
pixels, enlarged so every game pixel is a 32 by 32 block. The second picture shows the real toolbar icons of the 1990s \
isometric transport game they must sit beside, enlarged the same way. Redraw the first sheet so each icon looks drawn \
by the same artist for that same toolbar. Keep every icon exactly where it is and exactly as big, on the same block \
grid, every block one colour, on the same pure blue background. A thick near-black outline one block wide runs round \
each icon and each object inside it. Use the reference's warm, earthy palette: warm mid greys for asphalt and \
concrete, never brown, sandy browns for sand, colours as strong as the reference, never cold blue grey and never \
washed out. Shade every surface in three hard flat steps, a bright top, a mid left face and a dark right face, with \
light from the upper left. Chunky blocky forms with real materials (worn asphalt, concrete slabs, corrugated metal, \
painted steel, glass). Large surfaces get only a few scattered darker or lighter blocks, not noise everywhere. Leave \
out tiny windows, stripes and specks. Keep each icon as dark as in the first picture, never brighter. Not cartoon, \
not glossy, not smooth gradients, not vector art. Keep what each icon shows so it reads at a glance: 1 a long low \
runway slab crossing the icon with its two side faces showing, its whole top one plain mid grey a step lighter than \
the taxiway, with one row of bold white dashes along its middle and white threshold bars at its near end and no other \
white or light specks on it, and a small chunky airliner, as small as drawn, seen from the same isometric angle, \
climbing nose up in the air above its far end with a clear gap, 2 a wide asphalt taxiway slab \
bending in an L with a bold yellow centre line in a dull mustard yellow, 3 a long low terminal hall across the back \
whose long front facing the lower right is one band of deep teal glass under a plain flat light roof with a magenta \
band, no fences, grilles, stripes or tower, and a small chunky airliner, as small as drawn, parked in front of the \
glass with a clear gap, the hall much bigger than the plane, 4 a low concrete pad block with its side faces \
showing and a bold yellow box line and lead-in line on its top, a small chunky airliner with few panel marks parked \
in the middle of the box, the yellow showing all round it, 5 a hangar with an arched roof and an open door with \
magenta trim round it, 6 two big squat round fuel storage tanks of light grey painted steel with low domed lids, a \
dark rim where each lid meets the wall and a magenta band, standing on a sand pad, never sand coloured themselves and \
never crates or bales. The planes are white paint shaded with the same warm greys as the rest, lit on the left and a \
mid grey on the right, never tan, khaki or brown and never pale blue, and each has a magenta tail fin and \
magenta engines. Parts drawn in magenta stay pure #FF00FF in light and shade. No text."""

COLOURS = palette()


def work_folder() -> Path:
	if "INDSETS_WORK" not in os.environ:
		raise SystemExit("Set INDSETS_WORK to the industry art tools' scratch folder, which keeps the OpenGFX decode.")
	return Path(os.environ["INDSETS_WORK"])


def background(rgb: np.ndarray) -> np.ndarray:
	red, green, blue = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	return (blue > 150) & (red < 90) & (green < 90)


def magenta(lab: np.ndarray) -> np.ndarray:
	"""Company parts: the magenta family by Lab hue, from dark plum shade to pale lilac light."""
	chroma = np.hypot(lab[..., 1], lab[..., 2])
	hue = np.degrees(np.arctan2(lab[..., 2], lab[..., 1])) % 360
	return (chroma > COMPANY_CHROMA) & (hue > COMPANY_HUES[0]) & (hue < COMPANY_HUES[1])


def body_of(cell: np.ndarray) -> np.ndarray:
	"""The drawn pixels of @p cell but its near black outline."""
	lightness = gemini_cut.to_lab(COLOURS[cell].astype(float))[..., 0]
	return (cell > 0) & ((lightness > OUTLINE_LIGHTNESS) | np.isin(cell, COMPANY))


def by_lightness(lab: np.ndarray, ramp: list[int]) -> np.ndarray:
	"""The slot of @p ramp nearest each colour's lightness."""
	ramp_lightness = gemini_cut.to_lab(COLOURS[ramp].astype(float))[:, 0]
	return np.array(ramp, np.uint8)[np.abs(lab[:, 0][:, None] - ramp_lightness[None, :]).argmin(1)]


def indexed(rgb: np.ndarray, drawn: np.ndarray, glass: list[int], lab: np.ndarray | None = None) -> np.ndarray:
	"""Palette slots: magenta to the company ramp and teal to @p glass by lightness, the rest to the nearest plain
	slot, 0 where nothing is drawn. @p lab, when given, is the colour before @p rgb was clipped to the screen's."""
	out = np.zeros(rgb.shape[:2], np.uint8)
	if lab is None:
		lab = gemini_cut.to_lab(rgb)
	company = magenta(lab) & drawn
	chroma = np.hypot(lab[..., 1], lab[..., 2])
	hue = np.degrees(np.arctan2(lab[..., 2], lab[..., 1])) % 360
	glazed = drawn & ~company & (chroma > 15) & (hue > 170) & (hue < 230)
	rest = drawn & ~company & ~glazed
	out[company] = by_lightness(lab[company], list(COMPANY))
	out[glazed] = by_lightness(lab[glazed], glass)
	out[rest] = gemini_cut.nearest(rgb[rest], COLOURS, [n for n in PLAIN if n not in glass])
	return out


def stock_icons() -> dict[str, np.ndarray]:
	"""The stock icons in STOCK's order, which the reference keeps."""
	sprites = gemini_cut.opengfx_sprites(work_folder(), STOCK)
	return {name: sprites[name] for name in STOCK.values()}


def on_button(cell: np.ndarray, size: int = 22) -> Image.Image:
	"""@p cell centred on a toolbar button @p size pixels wide, 22 at the base game's 100 per cent."""
	rgb = np.where((cell == 0)[..., None], np.array(BUTTON, np.uint8), COLOURS[cell].astype(np.uint8))
	button = Image.new("RGB", (size, size), BUTTON)
	height, width = cell.shape
	button.paste(Image.fromarray(rgb), ((size - width) // 2, (size - height) // 2))
	return button


def reference() -> Image.Image:
	"""The stock icons on their buttons, each pixel a block, in two rows."""
	pictures = [on_button(cell) for cell in stock_icons().values()]
	columns = (len(pictures) + 1) // 2
	cell = 22 * STOCK_SCALE
	sheet = Image.new("RGB", (columns * cell, 2 * cell), BUTTON)
	for n, picture in enumerate(pictures):
		place = ((n % columns) * cell, (n // columns) * cell)
		sheet.paste(picture.resize((cell, cell), Image.Resampling.NEAREST), place)
	return sheet


def body(drawn: np.ndarray) -> np.ndarray:
	"""@p drawn without its stray specks, counted by SPECK."""
	side = 2 * SPECK_REACH + 1
	padded = np.pad(drawn.astype(np.int64), ((SPECK_REACH + 1, SPECK_REACH), (SPECK_REACH + 1, SPECK_REACH)))
	total = padded.cumsum(0).cumsum(1)
	near = total[side:, side:] - total[:-side, side:] - total[side:, :-side] + total[:-side, :-side]
	return drawn & (near >= SPECK)


def drawn_icon(sheet: Path, place: int) -> np.ndarray:
	"""One icon of a drawn sheet, cropped to its drawn pixels within its sixth of the sheet."""
	rgb = np.asarray(Image.open(sheet).convert("RGB"))
	height, width = rgb.shape[:2]
	row, column = divmod(place, 3)
	part = rgb[row * height // 2:(row + 1) * height // 2, column * width // 3:(column + 1) * width // 3]
	ys, xs = np.nonzero(body(~background(part)))
	if not ys.size:
		raise SystemExit(f"{sheet.name} has nothing drawn in place {place}.")
	return part[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def shrunk(icon: np.ndarray) -> np.ndarray:
	"""@p icon shrunk in linear light to fit 18 pixels, which leaves room for the outline, as palette slots."""
	height, width = icon.shape[:2]
	scale = (SIZE - 2) / max(height, width)
	size = (max(1, round(width * scale)), max(1, round(height * scale)))
	drawn = ~background(icon)
	rim = gemini_cut.grow(~drawn, max(2, round(RIM / scale)))
	weight = np.where(rim, 0.05, 1.0) * drawn
	linear = (icon.astype(np.float64) / 255) ** 2.2 * weight[..., None]

	def boxed(channel: np.ndarray) -> np.ndarray:
		return np.asarray(Image.fromarray(channel.astype(np.float32), "F").resize(size, Image.Resampling.BOX))

	channels = np.stack([boxed(linear[..., c]) for c in range(3)], -1)
	mean = channels / np.maximum(boxed(weight), 1e-6)[..., None]
	lab = gemini_cut.to_lab(np.clip(mean, 0, 1) ** (1 / 2.2) * 255)
	lab[..., 0] = np.clip(55 + (lab[..., 0] - 55) * GUIDE_CONTRAST, 0, 100)
	lab[..., 1:] *= GUIDE_CHROMA
	rgb = np.clip(gemini_cut.from_lab(lab), 0, 255)
	return indexed(rgb, boxed(drawn.astype(np.float64)) > 0.5, GLASS, lab)


def outlined(cell: np.ndarray) -> np.ndarray:
	"""@p cell centred in the icon square, a dark pixel on every clear pixel beside it."""
	square = np.zeros((SIZE, SIZE), np.uint8)
	height, width = cell.shape
	top, left = (SIZE - height) // 2, (SIZE - width) // 2
	square[top:top + height, left:left + width] = cell
	drawn = square > 0
	dark = gemini_cut.nearest(np.array([[16.0, 16.0, 16.0]]), COLOURS, PLAIN)[0]
	square[gemini_cut.grow(drawn, 1) & ~drawn] = dark
	return square


def on_blue(canvas: np.ndarray, path: Path) -> None:
	"""@p canvas enlarged BLOCK times on blue, company parts in magenta, to @p path."""
	rgb = COLOURS[canvas].astype(np.uint8)
	rgb[canvas == 0] = BLUE
	company = np.isin(canvas, COMPANY)
	# Each company slot gets its own magenta shade, so the texture between them still shows.
	shade = 0.25 + 0.75 * (canvas[company] - COMPANY[0])[:, None] / (len(COMPANY) - 1)
	rgb[company] = (np.array([255, 0, 255]) * shade).astype(np.uint8)
	big = (GRID[1] * BLOCK, GRID[0] * BLOCK)
	path.parent.mkdir(parents=True, exist_ok=True)
	Image.fromarray(rgb).resize(big, Image.Resampling.NEAREST).save(path)


def guide() -> None:
	"""The layouts and the hangar pick shrunk to icon size, on blue, to art/airport/icons/guide.png."""
	canvas = np.zeros(GRID, np.uint8)
	for name in ICONS:
		layout = LAYOUTS.get(name)
		canvas[place_of(name)] = layout() if layout else outlined(shrunk(drawn_icon(FOLDER / HANGAR[0], HANGAR[1])))
	on_blue(canvas, FOLDER / "guide.png")


def next_free(folder: Path, stem: str) -> int:
	n = 1
	while (folder / f"{stem}_{n}.png").exists():
		n += 1
	return n


def draw(prompt: str, images: list[Image.Image], stem: str, count: int, work: Path, model: str) -> None:
	"""@p count pictures in <work>/icons/<stem>_<n>.png, costs logged to <work>/gemini_ledger.jsonl."""
	out = work / "icons"
	out.mkdir(parents=True, exist_ok=True)
	first = next_free(out, stem)
	for n in range(first, first + count):
		try:
			picture = out / f"{stem}_{n}.png"
			gemini_api.redraw(prompt, images, picture, work / "gemini_ledger.jsonl", "16:9", model=model)
		except gemini_api.NoPicture as error:
			print(error)


def game_pixels(redraw: Path) -> np.ndarray:
	"""One game pixel per block of a redraw of the guide, as float RGB."""
	grid_x, grid_y = gemini_cut.fit_grid(redraw, GRID)
	return gemini_cut.downsample(redraw, grid_x, grid_y, GRID)


def textured(cell: np.ndarray, share: float, seed: int) -> np.ndarray:
	"""@p cell with a pixel texture like the stock icons'. A @p share of the pixels steps one shade along its own ramp.
	The base game grain spares edges, which leaves a 20 pixel icon flat, so this one spares only the outline."""
	body = body_of(cell)
	plain = [n for n in PLAIN if n not in ICON_GLASS]
	ramps = ((list(COMPANY), gemini_cut.ramp_steps(list(COMPANY))), (ICON_GLASS, gemini_cut.ramp_steps(ICON_GLASS)),
		(plain, gemini_cut.shade_steps(COLOURS, plain)))
	rng = np.random.default_rng(seed)
	out = cell.copy()
	for ramp, (darker, lighter) in ramps:
		swap = body & np.isin(cell, ramp) & (rng.random(cell.shape) < share)
		coin = rng.random(cell.shape) < 0.5
		first = np.where(coin, darker[cell], lighter[cell])
		second = np.where(coin, lighter[cell], darker[cell])
		# A ramp's end has a step one way only, so the share holds there too.
		toward = np.where(first != 0, first, second)
		chosen = swap & (toward != 0)
		out[chosen] = toward[chosen]
	return out


def tone(cells: list[np.ndarray]) -> tuple[float, float]:
	"""Mean and spread of the body lightness over all of @p cells together."""
	bodies = [gemini_cut.to_lab(COLOURS[cell].astype(float))[..., 0][body_of(cell)] for cell in cells]
	lightness = np.concatenate(bodies)
	return float(lightness.mean()), float(lightness.std())


def toned(cells: list[np.ndarray], target: tuple[float, float]) -> list[np.ndarray]:
	"""@p cells with their body lightness moved to @p target's mean and spread by one shared shift and scale, so a white
	tank stays lighter than asphalt. The outline stays."""
	mean, spread = tone(cells)
	# A flat set would blow its grain up into stripes.
	scale = target[1] / max(spread, 1.0)
	out = []
	for cell in cells:
		lab = gemini_cut.to_lab(COLOURS[cell].astype(float))
		body = body_of(cell)
		moved_lightness = np.clip(target[0] + (lab[..., 0] - mean) * scale, OUTLINE_LIGHTNESS + 4, 95)
		lab[..., 0] = np.where(body, moved_lightness, lab[..., 0])
		rgb = np.clip(gemini_cut.from_lab(lab), 0, 255)
		company = np.isin(cell, COMPANY) & body
		glass = np.isin(cell, ICON_GLASS) & body
		rest = body & ~company & ~glass
		moved = cell.copy()
		moved[company] = by_lightness(lab[company], list(COMPANY))
		moved[glass] = by_lightness(lab[glass], ICON_GLASS)
		moved[rest] = gemini_cut.nearest(rgb[rest], COLOURS, [n for n in PLAIN if n not in ICON_GLASS])
		out.append(moved)
	return out


def place_of(name: str) -> tuple[slice, slice]:
	top, left = SLOTS[name]
	return np.s_[top:top + SIZE, left:left + SIZE]


def redraw_icons() -> list[np.ndarray]:
	"""The redraw read back, one icon per ICONS name. Each keeps the guide's shape, so blue drawn inside an icon never
	reads as the background."""
	read = game_pixels(REDRAW)
	guide_rgb = np.asarray(Image.open(FOLDER / "guide.png").convert("RGB"))
	shape = ~(guide_rgb[BLOCK // 2::BLOCK, BLOCK // 2::BLOCK] == BLUE).all(-1)
	return [indexed(read[place_of(name)], shape[place_of(name)], ICON_GLASS) for name in ICONS]


def restyle_guide(cells: list[np.ndarray], share: float, path: Path) -> None:
	"""@p cells toned to the stock icons' lightness and a @p share of their pixels textured like them, on blue, to
	@p path."""
	canvas = np.zeros(GRID, np.uint8)
	target = tone(list(stock_icons().values()))
	for n, (name, cell) in enumerate(zip(ICONS, toned(cells, target))):
		canvas[place_of(name)] = textured(cell, share, n)
	on_blue(canvas, path)


def outside(pixels: np.ndarray) -> np.ndarray:
	"""The bluish pixels of @p pixels joined side by side to its border. Blue the outline encloses stays drawn, and a
	diagonal outline step never lets the outside in."""
	bluish = background(pixels)
	reached = np.zeros_like(bluish)
	reached[[0, -1], :] = bluish[[0, -1], :]
	reached[:, [0, -1]] |= bluish[:, [0, -1]]
	while True:
		grown = reached.copy()
		grown[1:] |= reached[:-1]
		grown[:-1] |= reached[1:]
		grown[:, 1:] |= reached[:, :-1]
		grown[:, :-1] |= reached[:, 1:]
		grown &= bluish
		if (grown == reached).all():
			return reached
		reached = grown


def unfringed(pixels: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""@p pixels and their drawn mask without Gemini's soft edge, pixels blended from the outline and the blue. One
	beside the icon's body stands in for its outline, one outside the outline is background."""
	drawn = ~outside(pixels)
	red, green, blue = pixels[..., 0], pixels[..., 1], pixels[..., 2]
	blend = drawn & gemini_cut.grow(~drawn, 1) & (red < 30) & (green < 40) & (blue > green + 20)
	lightness = gemini_cut.to_lab(pixels)[..., 0]
	near_body = gemini_cut.grow(drawn & ~blend & (lightness > OUTLINE_LIGHTNESS), 1)
	out = pixels.copy()
	out[blend & near_body] = (16.0, 16.0, 16.0)
	return out, drawn & ~(blend & ~near_body)


def read_back(pictures: dict[str, Path], seed: int | None = None) -> list[np.ndarray]:
	"""Each icon read back from its restyle in @p pictures, one game pixel per block with a light grain. The grain is
	seeded by the icon's place in ICONS, or by @p seed for all."""
	reads = {picture: game_pixels(picture) for picture in set(pictures.values())}
	cells = []
	for n, name in enumerate(ICONS):
		pixels, drawn = unfringed(reads[pictures[name]][place_of(name)])
		cells.append(textured(indexed(pixels, drawn, ICON_GLASS), DITHER, n if seed is None else seed))
	return cells


def picks(base: str, overrides: list[str]) -> dict[str, Path]:
	"""Each icon's restyle: @p base, or the picture an `<icon>=<png>` in @p overrides names for it."""
	pictures = {name: Path(base) for name in ICONS}
	for pick in overrides:
		name, _, picture = pick.partition("=")
		if name not in ICONS or not picture:
			raise SystemExit(f"{pick} is not <icon>=<png> with an icon from {', '.join(ICONS)}.")
		pictures[name] = Path(picture)
	return pictures


def cut() -> None:
	"""The restyle picks read back to art/airport/icons/icons.png, the six icons in a row."""
	pictures = {name: FOLDER / file for name, file in RESTYLES.items()}
	sheet = Image.fromarray(np.concatenate(read_back(pictures), 1), "P")
	sheet.putpalette(COLOURS.astype(np.uint8).flatten().tolist())
	sheet.save(ICON_SHEET)


def icons() -> dict[str, Sprite]:
	"""Each icon of art/airport/icons/icons.png as a 20 by 20 palette sprite named `icon_<piece>`."""
	row = np.asarray(Image.open(ICON_SHEET))
	return {f"icon_{name}": (row[:, n * SIZE:(n + 1) * SIZE].copy(), 0, 0) for n, name in enumerate(ICONS)}


def look(cells: list[np.ndarray]) -> str:
	"""Mean body lightness, its spread, chroma and flicker over @p cells, the numbers docs/sets-airport-icons.md
	Toolbar icons holds the icons to. Flicker is the share of side by side body pixel pairs within one surface (a
	lightness step under 25) whose lightness differs by more than 3."""
	figures = []
	for cell in cells:
		lab = gemini_cut.to_lab(COLOURS[cell].astype(float))
		body = body_of(cell)
		pairs = body[:, 1:] & body[:, :-1]
		step = np.abs(np.diff(lab[..., 0], axis=1))[pairs]
		chroma = np.hypot(lab[..., 1], lab[..., 2])[body].mean()
		figures.append((lab[..., 0][body].mean(), lab[..., 0][body].std(), chroma, (step[step < 25] > 3).mean()))
	lightness, spread, chroma, flicker = np.mean(figures, 0)
	return f"lightness {lightness:.0f}, spread {spread:.0f}, chroma {chroma:.0f}, flicker {flicker:.2f}"


def preview(path: Path) -> None:
	"""The icons and six stock ones on toolbar buttons, enlarged 6 times, then at game size and at double size. Prints
	how close the icons' tone and texture come to all the stock ones'."""
	ours = [on_button(cell) for cell, _, _ in icons().values()]
	stock = stock_icons()
	print(f"ours  {look([cell for cell, _, _ in icons().values()])}")
	print(f"stock {look(list(stock.values()))}")
	theirs = [on_button(stock[name]) for name in ("bomb", "remove", "rail_depot", "road_depot", "rail", "dock")]
	big, gap = 22 * 6, 12
	columns = max(len(ours), len(theirs))
	sheet = Image.new("RGB", (columns * big + gap + columns * 22 + gap + columns * 44, 2 * big), (40, 44, 52))
	for row, buttons in enumerate((ours, theirs)):
		for column, button in enumerate(buttons):
			middle = row * big + big // 2
			sheet.paste(button.resize((big, big), Image.Resampling.NEAREST), (column * big, row * big))
			sheet.paste(button, (columns * big + gap + column * 22, middle - 11))
			doubled = button.resize((44, 44), Image.Resampling.NEAREST)
			sheet.paste(doubled, (columns * big + 2 * gap + columns * 22 + column * 44, middle - 22))
	sheet.save(path)


def check(pictures: dict[str, Path], out: Path) -> None:
	"""The sheets for the two blind passes every set of restyle picks goes through before anyone sees it
	(docs/sets-airport-icons.md Toolbar icons), written by `lineup`."""
	lineup(dict(zip(ICONS, read_back(pictures))), out)


def lineup(cells: dict[str, np.ndarray], out: Path) -> None:
	"""<out>/legibility.png shows @p cells shuffled and numbered as the game draws them at the user's 175 per cent,
	<out>/style.png under the stock icons. Prints which number is which."""
	names = list(cells)
	out.mkdir(parents=True, exist_ok=True)
	font = ImageFont.load_default(16)
	order = np.random.default_rng().permutation(len(names))
	legibility = Image.new("RGB", (16 + len(names) * 64, 84), (40, 44, 52))
	pen = ImageDraw.Draw(legibility)
	for place, n in enumerate(order):
		legibility.paste(on_button(cells[names[n]], GAME_BUTTON), (16 + place * 64, 30))
		pen.text((30 + place * 64, 4), str(place + 1), fill=(220, 220, 220), font=font)
	legibility.save(out / "legibility.png")
	print("  ".join(f"{place + 1} {names[n]}" for place, n in enumerate(order)))
	stock = [on_button(cell) for cell in stock_icons().values()]
	rows = [stock[:7], stock[7:], [on_button(cell) for cell in cells.values()]]
	big = 22 * 4
	style = Image.new("RGB", (max(7, len(names)) * big, 3 * big + 24), (40, 44, 52))
	for row, buttons in enumerate(rows):
		top = row * big + (24 if row == 2 else 0)
		for column, button in enumerate(buttons):
			style.paste(button.resize((big, big), Image.Resampling.NEAREST), (column * big, top))
	style.save(out / "style.png")


def main() -> None:
	match sys.argv[1:]:
		case ["draw", count, work] if count.isdigit():
			draw(SHEET_PROMPT, [reference()], "sheet", int(count), Path(work), gemini_api.SEEDREAM)
		case ["guide"]:
			guide()
		case ["refine", count, work] if count.isdigit():
			images = [Image.open(FOLDER / "guide.png"), reference()]
			draw(REFINE_PROMPT, images, "redraw", int(count), Path(work), gemini_api.SEEDREAM)
		case ["restyle", count, work, *mix] if count.isdigit():
			guide_path = Path(work) / "icons" / "restyle_guide.png"
			# Restyles read back carry their grain already.
			cells, share = (read_back(picks(mix[0], mix[1:])), 0.0) if mix else (redraw_icons(), TEXTURE)
			restyle_guide(cells, share, guide_path)
			images = [Image.open(guide_path), reference()]
			draw(RESTYLE_PROMPT, images, "restyle", int(count), Path(work), gemini_api.GEMINI)
		case ["check", out, base, *overrides]:
			check(picks(base, overrides), Path(out))
		case ["cut"]:
			cut()
		case ["preview", out]:
			preview(Path(out))
		case _:
			raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
