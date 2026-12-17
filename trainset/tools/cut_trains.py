# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Cuts the trains' art from 2cc Trains In NML 3.1 and OpenGFX+ Trains 0.3.0 into art/trains:
`uv run cut_trains.py <2cc checkout> <OpenGFX+ Trains checkout>`.

The checkouts are github.com/Transportman/2ccts at tag 3.1 (e6e097f) and github.com/openttdcoop/ogfx-trains at tag 0.3.0
(7de023e), whose source PNGs need no pipeline. Each row is one livery and loading state of a vehicle, its 8 views at the source
set's own boxes and offsets, so the set draws them exactly where the source set does. 2cc draws no grain hopper, so the
grain, bean and slop hoppers are its sand hopper with the load alone recoloured (`RECOLOURED`). A source PNG in the Windows palette goes
through OpenTTD's Windows to DOS map, as nmlc maps it when a set mixes both palettes. Both sets are GPL v2 or later, so their
licence goes beside the cut.
"""
import json
import sys
import tarfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "art" / "trains"
SHEET = OUT / "trains_sprites.png"
ROW_PITCH = 30
SHEET_WIDTH = 180
RELEASES = Path.home() / ".local/share/openttd/content_download/newgrf"
CREDITS = """Cut by trainset/tools/cut_trains.py, GPL v2 or later (LICENSE.txt).

Engines, wagons and coaches from 2cc Trains In NML 3.1, github.com/Transportman/2ccts at e6e097f (tag 3.1). Copyright (C) 2014
2cc Trains In NML team. Graphics: Voyager One; from the original 2cc Trainset: Emperor Jake, Purno, Voyager One, DanMacK,
Colossal404, trainboy2004, uzurpator. Code: Transportman.

The livestock wagon from OpenGFX+ Trains 0.3.0, github.com/openttdcoop/ogfx-trains at 7de023e (tag 0.3.0). Temperate rail
wagons: DanMacK, Uzurpator, Zephyris, molace. Code: Ingo von Borstel (planetmaker), Terkhen.
"""

# 2cc's template_2cc_engines_general and template_2cc_wagons, which are the same: x, width, height and offsets of the 8 views.
VIEWS_2CC = [(0, 8, 24, -3, -12), (9, 22, 20, -14, -12), (32, 32, 16, -16, -12), (65, 22, 20, -6, -12),
	(88, 8, 24, -3, -12), (97, 22, 20, -14, -12), (120, 32, 16, -16, -12), (153, 22, 20, -6, -12)]
# OpenGFX+'s tmpl_railwagon, its four views drawn twice, as it repeats them for a symmetric wagon.
VIEWS_OGFX = [(0, 8, 24, -3, -12), (16, 22, 17, -14, -9), (48, 32, 12, -16, -8), (96, 22, 17, -6, -9)] * 2
# 2cc draws four liveries side by side and three loading states below each other.
LIVERY_X = {1: 1, 2: 179}
STATE_SIZE = (178, 24)  # one livery's loading state, its 8 views side by side
STATE_Y = (1, 32, 64)


def wagon(path: str, livery: int) -> list[tuple[str, int, int]]:
	"""A 2cc wagon's three loading states, empty first, in one livery."""
	return [(path, LIVERY_X[livery], y) for y in STATE_Y]


# Each art key's rows: a 2cc PNG under gfx/ and the row's corner. One livery each (a default unless the user objects): 2cc's main
# one, but the white fridge box and the silver fridge tanker (DESIGN.md Vehicle set, Wagons).
CUTS_2CC = {
	"gravita": [("Diesel/Germany_DB_261_Gravita_10BB.png", 1, 1)],
	"br67": [("Diesel/UK_BR_67.png", 1, 1)],
	"taurus": [("Electric/Germany_DB_182_ES64U_Taurus.png", 1, 1)],
	"lint_front": [("DMU/Denmark_Arriva_Lint_41.png", 1, 1)],
	"lint_back": [("DMU/Denmark_Arriva_Lint_41.png", 1, 32)],
	"flirt_front": [("EMU/Switzerland_SBB_RABe_523_Flirt.png", 1, 1)],
	"flirt_back": [("EMU/Switzerland_SBB_RABe_523_Flirt.png", 1, 32)],
	"ice3_front": [("EMU/Germany_DB_403_ICE_3.png", 1, 1)],
	"ice3_back": [("EMU/Germany_DB_403_ICE_3.png", 1, 32)],
	"ice3_middle": [("EMU/Germany_DB_403_ICE_3.png", 1, 64)],
	"ice3_middle_panto": [("EMU/Germany_DB_403_ICE_3.png", 179, 64)],
	"transrapid_front": [("Maglev/China_Transrapid.png", 1, 1)],
	"transrapid_back": [("Maglev/China_Transrapid.png", 1, 32)],
	"transrapid_middle": [("Maglev/China_Transrapid.png", 1, 64)],
	"l0_front": [("Maglev/Japan_MLX01_901.png", 1, 1)],
	"l0_back": [("Maglev/Japan_MLX01_901.png", 1, 32)],
	"l0_middle": [("Maglev/Japan_MLX01_901.png", 1, 64)],
	"box": wagon("Wagons/Gen5/Gen5_Boxcar_Type1_Standard.png", 1),
	"fridge_box": wagon("Wagons/Gen5/Gen5_Boxcar_Type2_Standard.png", 2),
	"tanker_oil": wagon("Wagons/Gen4/Gen4_Tanker_Oil.png", 1),
	"tanker": wagon("Wagons/Gen4/Gen4_Tanker_Standard.png", 1),
	"fridge_tanker": wagon("Wagons/Gen5/Gen5_Tanker_Standard.png", 2),
	"hopper_coal": wagon("Wagons/Gen5/Gen5_Hopper_Type1_Coal.png", 1),
	"hopper_ore": wagon("Wagons/Gen5/Gen5_Hopper_Type1_Ore.png", 1),
	"hopper_sand": wagon("Wagons/Gen5/Gen5_Hopper_Type1_Sand.png", 1),
	"flatbed_steel": wagon("Wagons/Gen5/Gen5_Flatcar_Steel.png", 1),
	"flatbed_wood": wagon("Wagons/Gen5/Gen5_Flatcar_Wood.png", 1),
	"flatbed_crates": wagon("Wagons/Gen5/Gen5_Flatcar_Crates.png", 1),
	"coach": [("Coaches/Gen5/High_Speed_Coach.png", 1, 1)],
	"mail_coach": [("Coaches/Gen5/High_Speed_Mail_Coach.png", 1, 1)],
}
# Looks made from another look's rows with its load recoloured. Each value is the source look, then the picture whose load
# colours it takes (a 2cc PNG and its livery) or a ramp of DOS palette indices. Grain takes 2cc's own grain load. Soybeans
# take the upper half of the palette's brown ramp, darker than sand and grain, and slop its olive ramp, so the four read
# apart at normal zoom.
RECOLOURED = {
	"hopper_grain": ("hopper_sand", ("Wagons/Gen5/Gen5_Gondola_Grain.png", 1)),
	"hopper_beans": ("hopper_sand", (108, 109, 110, 111)),
	"hopper_slop": ("hopper_sand", (26, 27, 28, 29, 30)),
}
# A fixed train's purchase picture: its cars' W views and its rear cab's E view side by side, as the engine draws a unit's two
# cars in the purchase list. Each shows its two cabs, since a longer picture cuts the names in the list.
PURCHASE_CARS = {"ice3_purchase": ("ice3_front", "ice3_back"),
	"transrapid_purchase": ("transrapid_front", "transrapid_back"), "l0_purchase": ("l0_front", "l0_back")}
VIEW_W, VIEW_E = 6, 2
OPAQUE = bytes([0, *[255] * 255])  # a mask of every index but 0, the transparent one
# OpenGFX+'s Livestock Van, the row its wagon_livestock.pnml draws.
CUT_OGFX = ("livestock", "src/gfx/temperate_railwagons.png", 0, 100)

# OpenTTD's _palmap_w2d (table/palette_convert.h): each Windows palette index's DOS index.
PALMAP_W2D = [
	*range(0, 32), 6, 7, *range(34, 40), 8, *range(41, 88), 4, *range(89, 106), 5, *range(107, 136), 3, *range(137, 215), 1,
	2, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, *range(227, 245), 9, 218, 219, 220, 221, 222, 223, 224, 225, 226, 255,
]
WIN_MARK = (238, 0, 238)  # index 1 of the Windows palette, a system colour the DOS palette has elsewhere


def dos_pixels(image: Image.Image, dos_palette: list[int]) -> Image.Image:
	"""The image's pixels as DOS palette indices."""
	assert image.mode == "P"
	palette = image.getpalette()
	if palette[:768] == dos_palette:
		return image
	assert tuple(palette[3:6]) == WIN_MARK, "neither the DOS nor the Windows palette"
	return Image.frombytes("P", image.size, image.tobytes().translate(bytes(PALMAP_W2D)))


def brightness(index: int, palette: list[int]) -> float:
	red, green, blue = palette[3 * index:3 * index + 3]
	return 0.299 * red + 0.587 * green + 0.114 * blue


def load_ramp(image: Image.Image, x: int, palette: list[int]) -> list[int]:
	"""The load indices of a 2cc wagon in the livery at @p x, darkest first. These are the indices its loaded states draw and
	its empty state never draws."""
	width, height = STATE_SIZE
	states = [set(image.crop((x, y, x + width, y + height)).tobytes()) for y in STATE_Y]
	return sorted(set.union(*states[1:]) - states[0], key=lambda index: brightness(index, palette))


def recolour_table(source: list[int], target: list[int], palette: list[int]) -> bytes:
	"""A translation that moves each source ramp index to the target index at the same place between each ramp's darkest and
	brightest, by brightness. Every other index stays."""
	low, high = brightness(source[0], palette), brightness(source[-1], palette)
	target_low, target_high = brightness(target[0], palette), brightness(target[-1], palette)
	table = list(range(256))
	for index in source:
		wanted = target_low + (brightness(index, palette) - low) / (high - low) * (target_high - target_low)
		table[index] = min(target, key=lambda candidate: abs(brightness(candidate, palette) - wanted))
	return bytes(table)


def main() -> None:
	if len(sys.argv) != 3:
		raise SystemExit("usage: uv run cut_trains.py <2cc Trains In NML 3.1 checkout> <OpenGFX+ Trains 0.3.0 checkout>")
	assert len(PALMAP_W2D) == 256
	twocc, ogfx = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
	dos_palette = Image.open(twocc / "gfx" / CUTS_2CC["gravita"][0][0]).getpalette()[:768]
	keep = bytes(range(256))
	rows = [(key, twocc / "gfx" / path, x, y, VIEWS_2CC, keep) for key, cuts in CUTS_2CC.items() for path, x, y in cuts]
	for key, (look, colours) in RECOLOURED.items():
		path, x, _ = CUTS_2CC[look][0]
		ramp = load_ramp(dos_pixels(Image.open(twocc / "gfx" / path), dos_palette), x, dos_palette)
		if isinstance(colours[0], str):
			target_path, target_livery = colours
			target_image = dos_pixels(Image.open(twocc / "gfx" / target_path), dos_palette)
			target = load_ramp(target_image, LIVERY_X[target_livery], dos_palette)
		else:
			target = list(colours)
		print(f"{key}: {look}'s load {ramp} onto {target}")
		table = recolour_table(ramp, target, dos_palette)
		rows += [(key, twocc / "gfx" / path, x, y, VIEWS_2CC, table) for path, x, y in CUTS_2CC[look]]
	key, path, x, y = CUT_OGFX
	rows.append((key, ogfx / path, x, y, VIEWS_OGFX, keep))
	sheet = Image.new("P", (SHEET_WIDTH, 10 + ROW_PITCH * (len(rows) + len(PURCHASE_CARS))), 0)
	sprites: dict[str, list[list[list[int]]]] = {}
	for n, (key, path, x0, y0, views, table) in enumerate(rows):
		source = dos_pixels(Image.open(path), dos_palette)
		source = Image.frombytes("P", source.size, source.tobytes().translate(table))
		y = 10 + ROW_PITCH * n
		row = []
		for dx, w, h, xrel, yrel in views:
			sheet.paste(source.crop((x0 + dx, y0, x0 + dx + w, y0 + h)), (1 + dx, y))
			row.append([1 + dx, y, w, h, xrel, yrel])
		sprites.setdefault(key, []).append(row)
	for n, (key, cars) in enumerate(PURCHASE_CARS.items(), start=len(rows)):
		y = 10 + ROW_PITCH * n
		car_views = [sprites[car][0][VIEW_W] for car in cars[:-1]] + [sprites[cars[-1]][0][VIEW_E]]
		xrel, yrel = car_views[0][4:6]
		assert all(view[5] == yrel for view in car_views), key
		left, right = 0, 0
		for place, (x, view_y, width, height, _, _) in enumerate(car_views):
			image = sheet.crop((x, view_y, x + width, view_y + height))
			mask = Image.frombytes("L", image.size, image.tobytes().translate(OPAQUE))
			bounds = mask.getbbox()
			assert bounds, key
			# The ends touch, as a unit's cars do on the map. The engine's own pitch leaves a gap behind a short cab.
			left = right - bounds[0] if place else 0
			sheet.paste(image, (1 + left, y), mask)
			right = left + bounds[2]
		height = max(view[3] for view in car_views)
		sprites[key] = [[[1, y, left + car_views[-1][2], height, xrel - left // 2, yrel]]]
	sheet.putpalette(dos_palette)
	OUT.mkdir(parents=True, exist_ok=True)
	sheet.save(SHEET, transparency=0)
	(OUT / "sprites.json").write_text(json.dumps(sprites, indent=1) + "\n")
	preview = sheet.convert("RGB")
	preview.resize((preview.width * 3, preview.height * 3), Image.NEAREST).save(OUT / "preview_3x.png")
	release = next(RELEASES.glob("*2cc_TrainsInNML-3.1.tar"))
	with tarfile.open(release) as tar:
		licence = tar.extractfile("2cc_TrainsInNML-3.1/license.txt")
		assert licence
		(OUT / "LICENSE.txt").write_bytes(licence.read())
	(OUT / "CREDITS.txt").write_text(CREDITS)
	print(f"wrote {SHEET.relative_to(ROOT)}: {len(rows)} rows, {len(sprites)} looks")


if __name__ == "__main__":
	main()
