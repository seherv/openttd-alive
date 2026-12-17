# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The sand bank's art: `uv run sand_bank.py guide|draw|cut|preview <work dir> [args]`.

A 2x2 shoal under sea water, drawn as ground overlays over the game's animated water, plus a south cardinal buoy.
`guide` sketches the bank in game geometry, `draw <n>` sends it to Seedream, `cut <picture>` reads the bank's colour
and cover from the picture and dithers it into four 64x31 overlays, `preview` composes them on OpenGFX water.
"""
import os
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

import gemini_api
from gemini_cut import diamond, nearest, save, to_lab, visible_grain

REPO = Path(__file__).resolve().parent.parent.parent
ART = REPO / "art" / "sand_bank"
SHEET = ART / "sand_bank_sprites.png"
PNML = REPO / "industryset" / "src" / "sand_bank_sprites.pnml"
DOS_PALETTE_SHEET = REPO / "art" / "bugfarm" / "bugfarm_sprites.png"
STYLE = REPO / "art" / "ports" / "style_ref.png"

# The 2x2 bank at 1x: tile (0,0)'s top tip at canvas x 64, game x running down-left and y down-right on screen.
CANVAS_W, CANVAS_H = 128, 63
GUIDE_SCALE = 16
GUIDE_SIZE = (2560, 1440)
MAGENTA = (255, 0, 255)
WATER_RGB = np.array([40, 76, 120], float)
SAND_RGB = (200, 170, 112)
CREST_RGB = (240, 214, 160)
# Warm tans, ochres and peaches only, so the shoal never reads gray and never borrows an animated or company colour.
SAND_SLOTS = [36, 37, 38, 39, 57, 58, 59, 63, 64, 109, 110, 111, 197]
# Yellow and black for the south cardinal mark, a dark gray for its shadow side, white for the wash at its foot.
BUOY_SLOTS = [1, 2, 3, 4, 5, 6, 13, 14, 15, 64, 65, 66, 67, 189, 190, 191, 192, 193]
TILES = [(0, 0), (1, 0), (0, 1), (1, 1)]
# The buoy stands at tile (1,1)'s local (13, 11) in sixteenths, on the bank's south edge.
BUOY_TILE_POINT = (13 / 16, 11 / 16)
# The picture's bank is read this much larger, so it reaches near the 2x2's edges and a dredger at its dock lies by it.
BANK_ZOOM = 1.3
BUOY_W, BUOY_H = 7, 13


def tile_left_top(tile: tuple[int, int]) -> tuple[int, int]:
	"""Where a tile's 64x31 cell sits on the canvas."""
	x, y = tile
	return 32 + (y - x) * 32, (x + y) * 16


def game_coords() -> tuple[np.ndarray, np.ndarray]:
	"""Each canvas pixel's game position in tiles from the bank's north corner."""
	py, px = np.mgrid[0:CANVAS_H, 0:CANVAS_W].astype(float)
	screen_x = (px + 0.5 - 64) / 32
	screen_y = (py + 0.5) / 16
	return (screen_y - screen_x) / 2, (screen_y + screen_x) / 2


def bank_mask() -> np.ndarray:
	"""The four tile diamonds, which partition the canvas exactly."""
	mask = np.zeros((CANVAS_H, CANVAS_W), bool)
	for tile in TILES:
		left, top = tile_left_top(tile)
		mask[top:top + 31, left:left + 64] |= diamond()
	return mask


def bank_field() -> np.ndarray:
	"""The guide's bank: a tilted lobed oval round the middle corner, 1 on the crest, 0 a quarter tile in from the edge."""
	gx, gy = game_coords()
	along = (gy - 1.0) * 0.94 + (gx - 1.0) * 0.34
	across = (gx - 1.0) * 0.94 - (gy - 1.0) * 0.34
	wobble = 0.12 * np.sin(gy * 7.1 + 0.6) + 0.08 * np.sin(gx * 9.3 + gy * 3.0)
	main = 1 - (along / 0.8) ** 2 - (across / (0.5 + 0.12 * along)) ** 2 + wobble
	lobe = 1 - ((gx - 1.3) / 0.3) ** 2 - ((gy - 0.6) / 0.26) ** 2
	return np.clip(np.maximum(main, lobe * 0.8), 0, 1)


def buoy_point() -> tuple[int, int]:
	"""The buoy's foot on the canvas."""
	u, v = BUOY_TILE_POINT
	left, top = tile_left_top((1, 1))
	return round(left + 32 + (v - u) * 32), round(top + (u + v) * 16)


def guide(work: Path) -> Path:
	field = bank_field()
	rgb = np.zeros((CANVAS_H, CANVAS_W, 3), np.uint8)
	rgb[:] = MAGENTA
	mask = bank_mask()
	rgb[mask] = WATER_RGB.astype(np.uint8)
	rgb[mask & (field > 0.05)] = SAND_RGB
	rgb[mask & (field > 0.7)] = CREST_RGB
	big = Image.fromarray(rgb).resize((CANVAS_W * GUIDE_SCALE, CANVAS_H * GUIDE_SCALE), Image.NEAREST)
	canvas = Image.new("RGB", GUIDE_SIZE, MAGENTA)
	offset = ((GUIDE_SIZE[0] - big.width) // 2, (GUIDE_SIZE[1] - big.height) // 2)
	canvas.paste(big, offset)
	foot_x, foot_y = buoy_point()
	bx = offset[0] + foot_x * GUIDE_SCALE
	by = offset[1] + foot_y * GUIDE_SCALE
	half = BUOY_W * GUIDE_SCALE // 2 - 24
	body_top = by - (BUOY_H - 3) * GUIDE_SCALE
	middle = (by + body_top) // 2
	pixels = np.asarray(canvas).copy()
	pixels[body_top:middle, bx - half:bx + half] = (250, 210, 0)
	pixels[middle:by, bx - half:bx + half] = (20, 20, 20)
	pixels[body_top - 3 * GUIDE_SCALE:body_top, bx - 8:bx + 8] = (20, 20, 20)
	out = work / "sand_bank_guide.png"
	Image.fromarray(pixels).save(out)
	return out


PROMPT = (
	"Redraw the first picture, an isometric guide of two by two OpenTTD tiles of open sea (magenta is empty background), "
	"as finished pixel art in the style of the second picture, a real OpenTTD screenshot: 2:1 isometric, top-down light, "
	"dithered shading, slight grain. Keep the outline of the tile diamond, the shape, size and position of the sand bank "
	"and the buoy exactly as in the guide. Keep the magenta background flat magenta and the open sea a flat dark blue with "
	"no waves. The tan shape is a shallow sandy shoal seen through clear shallow water: warm golden sand with soft "
	"sand ripples and darker wet patches, fading softly into the blue at its edges, and a pale dry sand crest in the "
	"middle just above the water. The small upright post on the bank's south edge is a south cardinal marker buoy: yellow "
	"top half, black bottom half, a black double cone topmark, with a little white foam at its foot. No boats, no "
	"people, no text, no land, no grid lines."
)


def draw(work: Path, count: int) -> None:
	style_full = Image.open(STYLE).convert("RGB")
	style = style_full.crop((560, 0, 960, 540))
	reference = Image.open(work / "sand_bank_guide.png")
	ledger = work / "gemini_ledger.jsonl"
	for n in range(count):
		out = work / f"sand_bank_{n}.png"
		gemini_api.redraw(PROMPT, [reference, style], out, ledger, "16:9", model=gemini_api.SEEDREAM)


def dos_palette() -> np.ndarray:
	colours = Image.open(DOS_PALETTE_SHEET).getpalette()[:768]
	return np.array(colours, float).reshape(256, 3)


def picture_at_1x(picture: Path) -> np.ndarray:
	"""The picture's 2x2 diamond read back to the 1x canvas, fitted to the bounding box of everything not magenta."""
	rgb = np.asarray(Image.open(picture).convert("RGB")).astype(float)
	magenta = (rgb[..., 0] > 180) & (rgb[..., 1] < 90) & (rgb[..., 2] > 180)
	rows = np.where((~magenta).sum(1) > 6)[0]
	cols = np.where((~magenta).sum(0) > 6)[0]
	box = (cols[0], rows[0], cols[-1] + 1, rows[-1] + 1)
	print(f"diamond box in the picture {box}, guide {(256, 216, 256 + 2048, 216 + 1008)}")
	middle_x, middle_y = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
	half_w, half_h = (box[2] - box[0]) / 2 / BANK_ZOOM, (box[3] - box[1]) / 2 / BANK_ZOOM
	box_zoomed = (round(middle_x - half_w), round(middle_y - half_h), round(middle_x + half_w), round(middle_y + half_h))
	crop = Image.open(picture).convert("RGB").crop(box_zoomed)
	return np.asarray(crop.resize((CANVAS_W, CANVAS_H), Image.BOX)).astype(float)


def sandness(rgb: np.ndarray) -> np.ndarray:
	"""How far each colour sits from the open water toward sand, 0 to 1, by its warmth over the water's."""
	warmth = (rgb[..., 0] - rgb[..., 2]) - (WATER_RGB[0] - WATER_RGB[2])
	return np.clip(warmth / 110, 0, 1)


BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16


def edge_taper() -> np.ndarray:
	"""1 inside, 0 within a sixth of a tile of the bank's outer edge, so no pixel meets plain water hard."""
	gx, gy = game_coords()
	inset = np.minimum.reduce([gx, 2 - gx, gy, 2 - gy])
	return np.clip((inset - 1 / 6) / 0.25, 0, 1)


def blur(values: np.ndarray, steps: int = 2) -> np.ndarray:
	"""A 3x3 box blur run steps times, edges held."""
	out = values.astype(float)
	for _ in range(steps):
		padded = np.pad(out, [(1, 1), (1, 1)] + [(0, 0)] * (out.ndim - 2), mode="edge")
		out = sum(padded[dy:dy + out.shape[0], dx:dx + out.shape[1]] for dy in range(3) for dx in range(3)) / 9
	return out


# Submerged sand covers this share of its pixels, so the animated water shimmers through it. The cover rises to
# whole between these picture lightnesses, the dry crest.
SUBMERGED_COVER = 0.62
CREST_LIGHTNESS = (74.0, 90.0)
# Even the crest lets a little water through, so it reads awash rather than an island.
CREST_COVER = 0.92


def cut_overlay(picture: Path, palette: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The bank's indices on the canvas and the buoy cell."""
	rgb = picture_at_1x(picture)
	mask = bank_mask()
	sand = sandness(rgb)
	low, high = CREST_LIGHTNESS
	crest_share = np.clip((to_lab(rgb)[..., 0] - low) / (high - low), 0, 1)
	spread = np.minimum(blur(sand), sand + 0.25)
	cover = (SUBMERGED_COVER + (CREST_COVER - SUBMERGED_COVER) * crest_share * sand) * spread * edge_taper()
	rng = np.random.default_rng(zlib.crc32(b"sand_bank"))
	bayer = np.tile(BAYER, (CANVAS_H // 4 + 1, CANVAS_W // 4 + 1))[:CANVAS_H, :CANVAS_W]
	threshold = bayer * 0.6 + rng.random(cover.shape) * 0.4
	drawn = mask & (cover > threshold) & (cover > 0.08)
	# A fringe pixel takes the colour of the sand near it, so it picks a sand slot, not a gray.
	weight = blur(sand)[..., None] + 1e-6
	fringe_rgb = blur(rgb * sand[..., None]) / weight
	sand_rgb = np.where(sand[..., None] > 0.5, rgb, fringe_rgb)
	indices = np.zeros(mask.shape, np.uint8)
	indices[drawn] = nearest(sand_rgb[drawn], palette, SAND_SLOTS)
	indices = visible_grain(indices, palette, SAND_SLOTS, seed=zlib.crc32(b"sand_bank_grain"))
	buoy = cut_buoy(rgb, palette)
	foot_x, foot_y = buoy_point()
	# The bank stays clear under the buoy's foot, where its foam goes.
	indices[foot_y - 1:foot_y + 1, foot_x - 2:foot_x + 3] = 0
	return indices, buoy


def cut_buoy(rgb: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""The buoy cell round the guide's buoy, foot on its bottom row: the picture's body columns below the topmark, and
	its dark topmark pixels above."""
	foot_x, foot_y = buoy_point()
	left = foot_x - BUOY_W // 2
	region = rgb[foot_y - BUOY_H + 1:foot_y + 1, left:left + BUOY_W]
	dark = region.sum(-1) < 200
	yellow = (region[..., 0] > 200) & (region[..., 1] > 165) & (region[..., 2] < 70)
	water = region[..., 2] > region[..., 0] + 25
	rows = np.arange(BUOY_H)[:, None]
	# The guide's body fills cell rows 2 to 11 and its topmark pole rows 0 and 1.
	body_rows = (rows >= 2) & (rows <= BUOY_H - 2)
	body_columns = ((dark | yellow) & body_rows).sum(0) >= 4
	keep = (body_rows & body_columns[None, :] & ~water) | ((rows < 2) & dark)
	cell = np.zeros(region.shape[:2], np.uint8)
	cell[keep] = nearest(region[keep], palette, BUOY_SLOTS)
	# The downsample can lose the pole's lower pixel to the sand behind it, which leaves the topmark floating.
	pole = np.where(cell[0] != 0)[0]
	if pole.size and not cell[1, pole[0]]:
		cell[1, pole[0]] = 1
	return cell


def cut(work: Path, picture: Path) -> None:
	palette = dos_palette()
	indices, buoy = cut_overlay(picture, palette)
	write_sheet(indices, buoy, palette)


def write_sheet(indices: np.ndarray, buoy: np.ndarray, palette: np.ndarray) -> None:
	"""Five cells in a FIRS style row, 10 px apart, on a sheet in the DOS palette."""
	sheet = np.zeros((10 + 31 + 10, 10 + 5 * 70), np.uint8)
	lines = ["// Generated by tools/industrysets/sand_bank.py, rerun it instead of editing."]
	path = "../art/sand_bank/sand_bank_sprites.png"
	for n, tile in enumerate(TILES):
		left, top = tile_left_top(tile)
		cell = np.where(diamond(), indices[top:top + 31, left:left + 64], 0)
		sheet[10:41, 10 + n * 70:74 + n * 70] = cell
		name = f"sand_bank_s{tile[0]}{tile[1]}"
		lines.append(f'spriteset({name}, "{path}") {{ [{10 + n * 70}, 10, 64, 31, -31, 0] }}')
	foot_x, foot_y = buoy_point()
	tip_x, tip_y = tile_left_top((1, 1))
	# Offsets from the north corner, where a building box at 0,0,0 puts the origin, 31 px right of the cell's left.
	offset_x = foot_x - BUOY_W // 2 - (tip_x + 31)
	offset_y = foot_y - BUOY_H + 1 - tip_y
	buoy_left = 10 + 4 * 70
	sheet[10:10 + BUOY_H, buoy_left:buoy_left + BUOY_W] = buoy
	lines.append(f'spriteset(sand_bank_buoy, "{path}") {{ [{buoy_left}, 10, {BUOY_W}, {BUOY_H}, {offset_x}, {offset_y}] }}')
	ART.mkdir(parents=True, exist_ok=True)
	image = Image.fromarray(sheet, "P")
	image.putpalette(palette.astype(np.uint8).flatten().tolist())
	image.save(SHEET)
	PNML.write_text("\n".join(lines) + "\n")
	print(f"wrote {SHEET} and {PNML}")


def preview(work: Path) -> None:
	"""The bank on a ring of OpenGFX water, at 1x and 2x, from the sheet as written."""
	palette = dos_palette()
	water = np.asarray(Image.open(work / "water.png"))
	sheet = np.asarray(Image.open(SHEET))
	ring = 4
	width, height = 64 * ring + 64, 32 * ring + 40
	canvas = np.zeros((height, width), np.uint8)
	canvas[:] = 1
	tile_mask = diamond()

	def paste(cell: np.ndarray, left: int, top: int) -> None:
		target = canvas[top:top + cell.shape[0], left:left + cell.shape[1]]
		target[cell != 0] = cell[cell != 0]

	def tile_origin(x: int, y: int) -> tuple[int, int]:
		return width // 2 - 32 + (y - x) * 32, 8 + (x + y) * 16

	for x in range(ring):
		for y in range(ring):
			left, top = tile_origin(x, y)
			paste(np.where(tile_mask, water, 0), left, top)
	for n, (x, y) in enumerate(TILES):
		left, top = tile_origin(x + 1, y + 1)
		paste(sheet[10:41, 10 + n * 70:74 + n * 70], left, top)
	foot_x, foot_y = buoy_point()
	tip_left, tip_top = tile_origin(2, 2)
	bank_tip_x, bank_tip_y = tile_left_top((1, 1))
	buoy = sheet[10:10 + BUOY_H, 290:290 + BUOY_W]
	paste(buoy, tip_left + foot_x - BUOY_W // 2 - bank_tip_x, tip_top + foot_y - BUOY_H + 1 - bank_tip_y)
	save(canvas, palette, work / "preview_1x.png")
	save(canvas, palette, work / "preview_2x.png", scale=2)
	save(canvas, palette, work / "preview_4x.png", scale=4)


def main() -> None:
	command, work = sys.argv[1], Path(sys.argv[2])
	work.mkdir(parents=True, exist_ok=True)
	if command == "guide":
		print(guide(work))
	elif command == "draw":
		os.environ.setdefault("OPENROUTER_KEY_FILE", str(Path.home() / ".openrouter_key"))
		draw(work, int(sys.argv[3]))
	elif command == "cut":
		cut(work, Path(sys.argv[3]))
	elif command == "preview":
		preview(work)
	else:
		raise SystemExit(__doc__)


if __name__ == "__main__":
	main()
