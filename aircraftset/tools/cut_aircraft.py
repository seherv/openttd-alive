# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Cuts the aircraft's art from World Airliners Set into art/aircraft: `uv run cut_aircraft.py <WAS checkout>`.

The checkout is github.com/RvP93/WorldAirlinersSet at 17836bf, the set's devzone source moved to GitHub, whose src/gfx PNGs need
no pipeline. Each plane gets a row of 8 views for each flight state its pnml's sprite layout template defines, cut from its
first livery, the greyscale one WAS sells in company colours. The 747 has none, so it is cut from an airline livery
(`LIVERY_747`). `painted` turns the colours a plane's `Look` names into company colours by brightness, which repaints the 747's
airline colours and the ATRs' fixed red stripe. b747_liveries.png shows the 747 in each livery so painted. WAS's boxes run short
of their art or into the white page between its cells. Each box is fitted to the art of its cell (`fitted`), and the offsets
move with it so the art stays where WAS drew it. A view whose art jumps between flight states takes the placement the other
states agree on (`aligned`). Each plane's purchase picture is the box its pnml's purchase_sprite names, and its range is the one
WAS gives at its default "normal" ranges parameter. The ATRs' turboprop sounds come along. WAS is GPL v3, so its licence goes
beside the cut.
"""
import json
import math
import re
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "art" / "aircraft"
SHEET = OUT / "aircraft_sprites.png"
COLLAGE = OUT / "b747_liveries.png"
STATES = ("Flight", "Grounded", "Climbing", "Touchdown", "Landing")
GAP = 2
SOUNDS = ("av_turbogo.wav", "av_landturbo.wav")
CREDITS = """Cut by aircraftset/tools/cut_aircraft.py, GPL v3 (LICENSE.txt).

Aircraft from World Airliners Set (WAS), github.com/RvP93/WorldAirlinersSet at 17836bf, the source of WAS 0.1 on BaNaNaS
carried on. Most original graphics by PikkaBird. Graphics artists: Beardie, EXTSpotter, Faddypainter, Frank, RvP93, Dimme,
Simozzz, Trainboy2004, Firzafp. Graphics contributions: Mega, seandasheep, DrMilzbrand, Vlad, quetuouk, Eoin, Buckethead,
Giles, Giovanne, Toni_SI. Coders: Beardie, DJNekkid, Frank, Yorick, Faddypainter, RvP93, Aras, Audigex. The turboprop sounds
av_turbogo.wav and av_landturbo.wav are WAS's.
"""



@dataclass(frozen=True)
class Look:
	"""The WAS sheet a plane is cut from, and the palette indices on it that become its company's first and second colours."""

	sheet: str
	first: frozenset[int] = frozenset()
	second: frozenset[int] = frozenset()


GREYSCALE = Look("(0)Greyscale")
# The ATRs' fixed red stripe, 181 and the red ramp round it, which WAS's greyscale sheet draws where its others paint company
# colours.
ATR_STRIPE = Look("(0)Greyscale", frozenset(range(179, 185)))
# Each airline livery WAS draws the 747 in, with its stripe and tail colours as company colours: the first the livery's main
# colour, the second its other.
LIVERIES_747 = {
	"AirChina": Look("AirChina", frozenset({144, 145, 146}), frozenset({179, 180, 182, 183})),
	"AirFrance": Look("AirFrance", frozenset({145}), frozenset({182})),
	"CathayPacific": Look("CathayPacific", frozenset({154, 155, 156}), frozenset({164, 167, 168})),
	"EVACargo": Look("EVACargo", frozenset({206}), frozenset({76, 185, 186, 194})),
	"Kalitta": Look("Kalitta", frozenset({180, 181, 182, 183}), frozenset({64, 65, 66})),
	"Martinair": Look("Martinair", frozenset({46, 182, 183}), frozenset({144, 145})),
	"UPS": Look("UPS", frozenset({1, 3, 4}), frozenset({67, 185, 186, 188, 191, 194})),
}
LIVERY_747 = "UPS"  # tail and belly take the first colour whole, and no airline titles are left
# Each pick (DESIGN.md Vehicle set) by its pnml under src/gfx, the Embraer 190 WAS's standard one, and its look.
PLANES = {
	"atr42": ("ATR/ATR42/42-300/42-300.pnml", ATR_STRIPE),
	"e190": ("Embraer/E190/E190STD/E190STD.pnml", GREYSCALE),
	"a320": ("Airbus/A320/A320-200/A320-200.pnml", GREYSCALE),
	"a330": ("Airbus/A330/A330-300/A330-300.pnml", GREYSCALE),
	"atr42f": ("ATR/ATR42/42-300F/42-300F.pnml", ATR_STRIPE),
	"b747bcf": ("Boeing/B747/B747-400F(BCF)/B747-400BCF.pnml", LIVERIES_747[LIVERY_747]),
}
FIRST_RAMP = range(198, 206)  # the shades a company's first colour recolours, darkest first
SECOND_RAMP = range(80, 88)  # and its second, on a plane with the 2cc flag
# The shades each company colour paints the first ramp in, from OpenGFX's recolour sprites 775 to 790.
COMPANY_RAMPS = {
	"dark_blue": (198, 199, 200, 201, 202, 203, 204, 205),
	"pale_green": (96, 97, 98, 99, 100, 101, 102, 103),
	"pink": (42, 43, 44, 45, 46, 47, 48, 49),
	"yellow": (62, 63, 64, 65, 66, 67, 68, 69),
	"red": (179, 180, 181, 182, 183, 164, 165, 166),
	"light_blue": (154, 155, 156, 157, 158, 159, 160, 161),
	"green": (82, 83, 84, 85, 206, 207, 208, 209),
	"dark_green": (88, 89, 90, 91, 92, 93, 94, 95),
	"blue": (146, 147, 148, 149, 150, 151, 152, 153),
	"cream": (114, 115, 116, 117, 118, 119, 120, 121),
	"mauve": (128, 129, 130, 131, 132, 133, 134, 135),
	"purple": (136, 137, 138, 139, 140, 141, 142, 143),
	"orange": (64, 192, 193, 194, 195, 196, 197, 39),
	"brown": (32, 33, 34, 35, 36, 37, 38, 39),
	"grey": (4, 5, 6, 7, 8, 9, 10, 11),
	"white": (8, 9, 10, 11, 12, 13, 14, 15),
}
COLLAGE_COLOURS = (("dark_blue", "orange"), ("dark_green", "cream"))
COLLAGE_VIEWS = (("grounded", 2), ("grounded", 6), ("grounded", 1), ("grounded", 3), ("grounded", 5))
TRANSPARENT = 0
PAGE = {15, 255}  # WAS's white page between its cells. A sheet mostly uses one of the two, and the art uses both
# A view's art JUMP pixels or more off the reference state's is moved onto it. Smaller shifts are WAS's own, a gear or an
# attitude drawn a little off.
JUMP = 4
# Two views whose art overlaps this much once aligned are one drawing and align by overlap. Others align by the centre of their art.
SAME_ART = 0.8
SEARCH = 6  # pixels round the centres' difference that the overlap search tries
# The flight row draws state 18 and the grounded row every state but 15, 18, 21 and 22, so both show in flight. Of the two,
# the one fewer other states jump from is the reference.
REFERENCES = ("flight", "grounded")
BOX = r"\[\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\s*,\s*ANIM\s*\]"


def template(text: str) -> dict[str, list[list[int]]]:
	"""Each flight state's 8 views from the pnml's sprite layout template, as x, y, width, height and offsets."""
	out = {}
	for state in STATES:
		block = re.search(rf"spriteset \(name##_{state}, IMAGEFILE\)(.*?)\}}", text, re.S)
		assert block, state
		views = [[int(value) for value in match] for match in re.findall(BOX, block[1])]
		assert len(views) == 8, (state, views)
		out[state.lower()] = views
	return out


def fitted(image: Image.Image, view: list[int]) -> list[int]:
	"""The view's box fitted to the art of its cell, the offsets moved by what the box's corner moves.

	The cell is the box grown or shrunk to the page round it: the box drops an edge line that is page and takes in a line
	past an edge that is not, until neither happens. A line of page holds no transparent pixel and at least half page, since
	some art pokes a pixel or two into the page. The art is what of the cell is not transparent.
	"""
	x, y, w, h, xrel, yrel = view
	pixels = image.load()
	width, height = image.size
	left, top, right, bottom = x, y, x + w - 1, y + h - 1

	def page(cells: list[tuple[int, int]]) -> bool:
		indices = [pixels[cell] for cell in cells]
		return TRANSPARENT not in indices and sum(index in PAGE for index in indices) * 2 >= len(indices)

	def column(cx: int) -> bool:
		return page([(cx, cy) for cy in range(top, bottom + 1)])

	def row(cy: int) -> bool:
		return page([(cx, cy) for cx in range(left, right + 1)])

	while True:
		assert left <= right and top <= bottom, f"box {view} is all page"
		if column(left):
			left += 1
		elif column(right):
			right -= 1
		elif row(top):
			top += 1
		elif row(bottom):
			bottom -= 1
		elif left > 0 and not column(left - 1):
			left -= 1
		elif right < width - 1 and not column(right + 1):
			right += 1
		elif top > 0 and not row(top - 1):
			top -= 1
		elif bottom < height - 1 and not row(bottom + 1):
			bottom += 1
		else:
			break
	art = [(cx, cy) for cx in range(left, right + 1) for cy in range(top, bottom + 1) if pixels[cx, cy] != TRANSPARENT]
	assert art, f"box {view} holds no art"
	art_left, art_top = min(cx for cx, _ in art), min(cy for _, cy in art)
	art_right, art_bottom = max(cx for cx, _ in art), max(cy for _, cy in art)
	return [art_left, art_top, art_right - art_left + 1, art_bottom - art_top + 1, xrel + art_left - x, yrel + art_top - y]


def drawn(image: Image.Image, view: list[int]) -> set[tuple[int, int]]:
	"""The view's opaque pixels where the game draws them, relative to the plane."""
	x, y, w, h, xrel, yrel = view
	pixels = image.load()
	return {(xrel + i, yrel + j) for i in range(w) for j in range(h) if pixels[x + i, y + j] != TRANSPARENT}


def centre(view: list[int]) -> tuple[float, float]:
	_, _, w, h, xrel, yrel = view
	return xrel + (w - 1) / 2, yrel + (h - 1) / 2


def shift_onto(image: Image.Image, view: list[int], reference: list[int]) -> tuple[int, int]:
	"""The offset change that lays the view's art on the reference's: by their best overlap when they are one drawing, else
	by the centres of their art, since WAS centres its art on the plane."""
	(cx, cy), (rx, ry) = centre(view), centre(reference)
	by_centre = (math.floor(rx - cx + 0.5), math.floor(ry - cy + 0.5))
	art, target = drawn(image, view), drawn(image, reference)
	best, best_overlap = by_centre, -1.0
	for dx in range(by_centre[0] - SEARCH, by_centre[0] + SEARCH + 1):
		for dy in range(by_centre[1] - SEARCH, by_centre[1] + SEARCH + 1):
			shared = sum(1 for px, py in art if (px + dx, py + dy) in target)
			overlap = shared / (len(art) + len(target) - shared)
			nearer = abs(dx) + abs(dy) < abs(best[0]) + abs(best[1])
			if overlap > best_overlap + 1e-9 or (overlap > best_overlap - 1e-9 and nearer):
				best, best_overlap = (dx, dy), overlap
	return best if best_overlap >= SAME_ART else by_centre


def aligned(image: Image.Image, states: dict[str, list[list[int]]]) -> dict[str, list[list[int]]]:
	"""The states with each view's jumps taken out. The engine draws a plane's altitude itself, so a view's art must stay put
	as the plane changes state."""
	out = {state: [list(view) for view in views] for state, views in states.items()}
	for n in range(8):
		jumps = {}
		for reference in REFERENCES:
			shifts = {state: shift_onto(image, views[n], states[reference][n]) for state, views in states.items() if state != reference}
			jumps[reference] = {state: shift for state, shift in shifts.items() if max(map(abs, shift)) >= JUMP}
		reference = min(REFERENCES, key=lambda name: len(jumps[name]))
		for state, (dx, dy) in jumps[reference].items():
			out[state][n][4] += dx
			out[state][n][5] += dy
	return out


def brightness(rgb: list[int]) -> float:
	return 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]


def painted(image: Image.Image, others: list[Image.Image], look: Look) -> Image.Image:
	"""The sheet with the look's colours in company colours, where the plane's liveries differ, so lights and windows every
	livery shares keep their colours.

	Each colour group's shades keep their order by brightness, one ramp step apart. The group's commonest shade goes on the
	step of the nearest shade of the company colour the group is closest to, so a company of that colour gets the livery back.
	"""
	palette = image.getpalette()[:768]

	def colour(index: int) -> list[int]:
		return palette[3 * index:3 * index + 3]

	def distance(index: int, other: int) -> int:
		return sum((a - b) ** 2 for a, b in zip(colour(index), colour(other)))

	pixels = image.load()
	sheets = [other.load() for other in others]
	width, height = image.size
	paint = [(x, y) for x in range(width) for y in range(height) if any(sheet[x, y] != pixels[x, y] for sheet in sheets)]
	out = image.copy()
	out_pixels = out.load()
	for indices, ramp in ((look.first, FIRST_RAMP), (look.second, SECOND_RAMP)):
		used: dict[int, int] = {}
		for cell in paint:
			if pixels[cell] in indices:
				used[pixels[cell]] = used.get(pixels[cell], 0) + 1
		if not used:
			continue
		assert len(used) <= len(ramp), f"{look.sheet} paints more shades than a company colour has"
		nearest = min(COMPANY_RAMPS.values(), key=lambda shades: sum(count * min(distance(index, shade) for shade in shades)
			for index, count in used.items()))
		main = max(used, key=lambda index: used[index])
		order = sorted(used, key=lambda index: brightness(colour(index)))
		step = min(range(8), key=lambda n: abs(brightness(colour(main)) - brightness(colour(nearest[n]))))
		lowest = max(0, min(8 - len(order), step - order.index(main)))
		shade = {index: ramp[lowest + n] for n, index in enumerate(order)}
		for cell in paint:
			if pixels[cell] in shade:
				out_pixels[cell] = shade[pixels[cell]]
	return out


def company_coloured(image: Image.Image, first: str, second: str) -> Image.Image:
	"""The sheet as a company of these two colours sees it."""
	table = list(range(256))
	for n in range(8):
		table[FIRST_RAMP[n]] = COMPANY_RAMPS[first][n]
		table[SECOND_RAMP[n]] = COMPANY_RAMPS[second][n]
	out = image.point(table)
	out.putpalette(image.getpalette())
	return out


def look_sheets(folder: Path, look: Look) -> Image.Image:
	"""The look's sheet, painted against the other liveries WAS draws the plane in."""
	image = Image.open(folder / f"{look.sheet}.png")
	assert image.mode == "P" and tuple(image.getpalette()[3:6]) == (16, 16, 16), f"{folder} is not in the DOS palette"
	if not look.first and not look.second:
		return image
	# A livery drawn on another layout, as the ATR 42-300F's DHL sheet is, cannot tell paint from shared detail.
	others = [other for other in (Image.open(path) for path in sorted(folder.glob("*.png")) if path.stem != look.sheet)
		if other.size == image.size]
	assert others, folder
	return painted(image, others, look)


def collage(folder: Path, text: str) -> None:
	"""The 747 in each airline livery, painted, in two pairs of company colours, the pick marked."""
	views = template(text)
	cell, label_width, gap = (76, 48), 128, 24
	columns = len(COLLAGE_VIEWS) * len(COLLAGE_COLOURS)
	sheet = Image.new("RGB", (label_width + cell[0] * columns + gap, 24 + cell[1] * len(LIVERIES_747)), (118, 126, 110))
	draw = ImageDraw.Draw(sheet)
	for n, (first, second) in enumerate(COLLAGE_COLOURS):
		draw.text((label_width + n * (cell[0] * len(COLLAGE_VIEWS) + gap), 6), f"{first} / {second}", fill=(20, 20, 20))
	for row, (name, look) in enumerate(LIVERIES_747.items()):
		top = 24 + row * cell[1]
		draw.text((6, top + cell[1] // 2 - 6), name + ("  (pick)" if name == LIVERY_747 else ""), fill=(20, 20, 20))
		image = look_sheets(folder, look)
		for n, (first, second) in enumerate(COLLAGE_COLOURS):
			coloured = company_coloured(image, first, second).convert("RGB")
			for column, (state, view) in enumerate(COLLAGE_VIEWS):
				x, y, w, h, _, _ = fitted(image, views[state][view])
				indices = image.crop((x, y, x + w, y + h)).tobytes()
				mask = Image.frombytes("L", (w, h), bytes(0 if index == TRANSPARENT else 255 for index in indices))
				left = label_width + n * gap + (n * len(COLLAGE_VIEWS) + column) * cell[0]
				sheet.paste(coloured.crop((x, y, x + w, y + h)), (left + (cell[0] - w) // 2, top + (cell[1] - h) // 2), mask)
	sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(COLLAGE, optimize=True)


def plane_range(text: str) -> int:
	"""The plane's range in tiles at WAS's default ranges parameter, 1, "normal"."""
	block = re.search(r"if \(Ranges == 1\)\s*\{(.*?)\n\}", text, re.S)
	assert block, "no normal ranges block"
	return int(re.search(r"range:\s*(\d+);", block[1])[1])


def main() -> None:
	if len(sys.argv) != 2:
		raise SystemExit("usage: uv run cut_aircraft.py <WorldAirlinersSet checkout>")
	was = Path(sys.argv[1]).resolve()
	cuts = []
	for key, (pnml, look) in PLANES.items():
		path = was / "src" / "gfx" / pnml
		text = path.read_text()
		purchase = [int(v) for v in re.search(r"^purchase_sprite\(\w+,\s*([-\d,\s]+)\)", text, re.M)[1].split(",")]
		image = look_sheets(path.parent, look)
		if key == "b747bcf":
			collage(path.parent, text)
		states = {state: [fitted(image, view) for view in views] for state, views in template(text).items()}
		cuts.append((key, image, aligned(image, states), fitted(image, purchase), plane_range(text)))
	dos_palette = cuts[0][1].getpalette()[:768]
	rows = [(key, image, state, views) for key, image, states, purchase, _ in cuts
		for state, views in [*states.items(), ("purchase", [purchase])]]
	width = max(sum(view[2] + GAP for view in views) for _, _, _, views in rows) + GAP
	height = GAP + sum(max(view[3] for view in views) + GAP for _, _, _, views in rows)
	sheet = Image.new("P", (width, height), 0)
	sprites: dict[str, dict] = {key: {"range": tiles, "states": {}} for key, _, _, _, tiles in cuts}
	y = GAP
	for key, image, state, views in rows:
		assert image.getpalette()[:768] == dos_palette
		x = GAP
		row = []
		for vx, vy, w, h, xrel, yrel in views:
			sheet.paste(image.crop((vx, vy, vx + w, vy + h)), (x, y))
			row.append([x, y, w, h, xrel, yrel])
			x += w + GAP
		plane = sprites[key]
		if state == "purchase":
			plane["purchase"] = row[0]
		else:
			plane["states"][state] = row
		y += max(view[3] for view in views) + GAP
	sheet.putpalette(dos_palette)
	OUT.mkdir(parents=True, exist_ok=True)
	sheet.save(SHEET, transparency=0)
	(OUT / "sprites.json").write_text(json.dumps(sprites, indent=1) + "\n")
	preview = sheet.convert("RGB")
	preview.resize((preview.width * 3, preview.height * 3), Image.NEAREST).save(OUT / "preview_3x.png")
	for sound in SOUNDS:
		shutil.copyfile(was / "src" / "sound" / sound, OUT / sound)
	licence = (was / "docs" / "license.txt").read_text()
	assert "GNU GENERAL PUBLIC LICENSE" in licence and "Version 3" in licence
	(OUT / "LICENSE.txt").write_text(licence)
	(OUT / "CREDITS.txt").write_text(CREDITS)
	print(f"wrote {SHEET.relative_to(ROOT)}: {len(cuts)} planes, {len(rows)} rows")


if __name__ == "__main__":
	main()
