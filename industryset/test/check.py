# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Judges a run.sh work dir and exits non-zero on any failure.

Checks each industry type's cargos against the economy. Also checks that a default truck and wagon carry every
cargo, that industries at sea have their ship station, that fishing grounds refuse a canal basin and can be funded
at sea, that the bugo farm takes grain and slop, not soybeans, and made bugos from the trucked grain, and that each
bugo farm in the giant screenshot draws the sheet's buildings. Writes contact.png with one crop per industry type
and bug_farm_<x>_<y>_4x.png crops. Run with `uv run check.py <work dir>`.
"""
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).parent
SHEET = HERE.parent.parent / "art" / "bugfarm" / "bugfarm_sprites.png"
# Sheet cell box and sprite offset per building, and the tile each stands on, as in src/bug_farm.pnml.
CELLS = {"shed": ((10, 60, 64, 51), (-31, -20)), "cages": ((80, 60, 64, 40), (-31, -9)), "crates": ((150, 60, 64, 31), (-31, 0))}
LAYOUT = {(0, 0): "shed", (0, 1): "shed", (1, 0): "cages", (1, 1): "crates"}
BLUE = 0
COMPANY = range(198, 206)
# A station sign over the funded farm hides a fifth of it, so one farm must clear this and the others can miss it.
MATCH_NEEDED = 0.98
OPEN_SEA_LEAST = 12  # An offshore platform stands 12 to 64 tiles from land.
# Type name: (accepts, produces), from DESIGN.md "Economy".
ECONOMY = {
	"Arable Farm": ("", "GRAI BEAN"),
	"Mixed Farm": ("", "LVST EGGS WOOL"),
	"Dairy Farm": ("", "MILK"),
	"Cotton Farm": ("", "FICR"),
	"Greenhouse": ("", "VEG_"),
	"Fishing Grounds": ("", "FISH"),
	"Fish Farm": ("GRAI SLOP", "FISH"),
	"Bugo Farm": ("GRAI SLOP", "BUGS"),
	"Bakery": ("GRAI", "BRED SLOP"),
	"Dairy": ("MILK BEAN", "DAIR SLOP"),
	"Abattoir": ("LVST", "MEAT"),
	"Oil Wells": ("", "OIL_"),
	"Offshore Platform": ("BRED DAIR MEAT VEG_ PETR", "OIL_"),
	"Oil Refinery": ("OIL_", "PETR CHEM"),
	"Coal Mine": ("", "COAL"),
	"Power Station": ("COAL", ""),
	"Forest": ("", "WOOD"),
	"Iron Ore Mine": ("", "IORE"),
	"Steel Mill": ("IORE COAL", "STEL"),
	"Sand Pit": ("", "SAND"),
	"Sand Bank": ("", "SAND"),
	"Glass Works": ("SAND", "GLAS"),
	"Textile Mill": ("FICR WOOL", "TEXT"),
	"Plastics Plant": ("CHEM", "PLAS RUBR"),
	"Clothing Factory": ("TEXT RUBR", "CLTH"),
	"Furniture Factory": ("WOOD STEL TEXT GLAS", "FURN"),
	"Household Goods Factory": ("STEL PLAS GLAS RUBR", "GOOD"),
	"Pharma Lab": ("CHEM GLAS PLAS TEXT", "MEDS"),
}


def pixel(x: int, y: int, height: int, map_x: int, north_height: int) -> tuple[int, int]:
	"""Screen position of a tile's north corner in a giant screenshot, from SetupScreenshotViewport with freeform edges."""
	return (y - x) * 32 + 32 * (map_x - 2), (x + y) * 16 - height * 8 - 32 + north_height * 8 + 150


def check_census(log: str) -> list[str]:
	failures = []
	types = {name: (set(accepts.split()), set(produces.split())) for name, accepts, produces in re.findall(r"INDTEST type (.+?) count \d+ accepts (.*?) ?produces (.*)", log)}
	for name, (accepts, produces) in ECONOMY.items():
		found = types.pop(name, None)
		if found is None:
			failures.append(f"type {name} missing")
		elif found != (set(accepts.split()), set(produces.split())):
			failures.append(f"type {name} takes {sorted(found[0])} makes {sorted(found[1])}")
	failures += [f"type {name} not in the economy" for name in types]
	carriers = re.findall(r"INDTEST carriers (\S+) road (\d+) wagons (\d+) water (\d+)", log)
	if not carriers:
		failures.append("no carrier census")
	for label, road, wagons, water in carriers:
		if int(road) == 0 or int(wagons) == 0:
			failures.append(f"{label} has {road} default road vehicles and {wagons} wagons")
	failures += [f"could not fund {name}" for name in re.findall(r"INDTEST could not fund (.+?):", log)]
	docks = re.findall(r"INDTEST month .* docks at sea (\d+) of (\d+)", log)
	if not docks or docks[-1][1] == "0":
		failures.append("no industry at sea to check for a ship station")
	elif docks[-1][0] != docks[-1][1]:
		failures.append(f"only {docks[-1][0]} of {docks[-1][1]} industries at sea have a ship station")
	sea = re.findall(r"INDTEST open sea (\d+) tiles from land", log)
	if not sea or int(sea[-1]) < OPEN_SEA_LEAST:
		failures.append(f"no open sea {OPEN_SEA_LEAST} tiles from land for offshore platforms, farthest {sea[-1] if sea else 'not logged'}")
	canal = re.findall(r"INDTEST canal basin at .* dug (true|false) fishing grounds refused (true|false) errors (.*)", log)
	if not canal:
		failures.append("no canal basin dug to fund fishing grounds in")
	elif canal[-1] != ("true", "true", "ERR_NEWGRF_SUPPLIED_ERROR "):
		dug, refused, errors = canal[-1]
		failures.append(f"canal basin dug {dug}, fishing grounds refused there {refused}, errors {errors}")
	if "INDTEST funded Fishing Grounds at sea" not in log:
		sea_errors = re.findall(r"INDTEST no Fishing Grounds funded at sea, errors (.*)", log)
		failures.append(f"no fishing grounds funded at sea, errors {sea_errors[-1] if sea_errors else 'none logged'}")
	accepts = re.findall(r"INDTEST bug farm \d+ accepts (\S+) (true|false)", log)
	if not accepts:
		failures.append("no bugo farm acceptance census")
	for label, taken in accepts:
		if (taken == "true") != (label in ("GRAI", "SLOP")):
			failures.append(f"a bugo farm {'takes' if taken == 'true' else 'refuses'} {label}")
	made = re.findall(r"INDTEST month .* bug farm made bugs (\d+) ", log)
	if not made or int(made[-1]) == 0:
		failures.append(f"the funded bugo farm made no bugos last month ({made[-1] if made else 'no months logged'})")
	return failures


def check_bug_farms(work: Path, log: str, shot: np.ndarray, palette: list[int], map_x: int, north_height: int) -> list[str]:
	farms = {(int(x), int(y), int(h)) for x, y, h in re.findall(r"INDTEST industry Bugo Farm at (\d+),(\d+) height (\d+)", log)}
	sheet = Image.open(SHEET)
	sprites = {}
	for name, ((left, top, width, height), offset) in CELLS.items():
		cell = sheet.crop((left, top, left + width, top + height))
		sprites[name] = (np.asarray(cell), offset)
	best = 0.0
	for x, y, height in sorted(farms):
		px, py = pixel(x, y, height, map_x, north_height)
		left, top = px - 70, py - 40
		expected = np.full((140, 200), BLUE, np.uint8)
		for (dx, dy), name in sorted(LAYOUT.items(), key=lambda t: sum(t[0])):
			cell, (ox, oy) = sprites[name]
			tx, ty = pixel(x + dx, y + dy, height, map_x, north_height)
			col, row = tx + ox - left, ty + oy - top
			region = expected[row:row + cell.shape[0], col:col + cell.shape[1]]
			region[cell != BLUE] = cell[cell != BLUE]
		crop = shot[top:top + 140, left:left + 200]
		drawn = (expected != BLUE) & ~np.isin(expected, COMPANY)
		match = (crop[drawn] == expected[drawn]).mean()
		best = max(best, match)
		print(f"bug farm {x},{y}: {match:.1%} of {drawn.sum()} building pixels match")
		image = Image.fromarray(crop, "P")
		image.putpalette(palette)
		image.resize((800, 560), Image.NEAREST).save(work / f"bug_farm_{x}_{y}_4x.png")
	if best < MATCH_NEEDED:
		return [f"no bug farm draws the sheet, best match {best:.1%} of {len(farms)} farms"]
	return []


def contact_sheet(work: Path, log: str, shot: np.ndarray, palette: list[int], map_x: int, north_height: int) -> None:
	"""One 2x crop per industry type, the first of its kind the log lists, labelled, five to a row."""
	first: dict[str, tuple[int, int, int]] = {}
	for name, x, y, height in re.findall(r"INDTEST industry (.+?) at (\d+),(\d+) height (\d+)", log):
		first.setdefault(name, (int(x), int(y), int(height)))
	width, height_px, columns = 360, 260, 5
	rows = (len(first) + columns - 1) // columns
	sheet = Image.new("RGB", (columns * width * 2, rows * (height_px * 2 + 20)), (40, 40, 48))
	draw = ImageDraw.Draw(sheet)
	for number, (name, (x, y, h)) in enumerate(sorted(first.items())):
		px, py = pixel(x, y, h, map_x, north_height)
		left, top = max(px - width // 2, 0), max(py - 80, 0)
		crop = Image.fromarray(shot[top:top + height_px, left:left + width], "P")
		crop.putpalette(palette)
		col, row = number % columns, number // columns
		at = (col * width * 2, row * (height_px * 2 + 20))
		sheet.paste(crop.convert("RGB").resize((width * 2, height_px * 2), Image.NEAREST), (at[0], at[1] + 20))
		draw.text((at[0] + 6, at[1] + 4), f"{name} {x},{y}", fill=(230, 230, 230))
	sheet.save(work / "contact.png")
	print(f"contact.png: {len(first)} types")


def main() -> None:
	work = Path(sys.argv[1])
	log = (work / "run.log").read_text()
	census = re.search(r"INDTEST north height (\d+) map (\d+)x", log)
	if census is None:
		sys.exit("run.log has no IndTest census, so the AI did not start")
	north_height, map_x = int(census.group(1)), int(census.group(2))
	shot_image = Image.open(work / "screenshot" / "end.png")
	shot = np.asarray(shot_image)
	palette = shot_image.getpalette()
	failures = check_census(log)
	failures += check_bug_farms(work, log, shot, palette, map_x, north_height)
	contact_sheet(work, log, shot, palette, map_x, north_height)
	for failure in failures:
		print(f"FAIL {failure}")
	sys.exit(1 if failures else 0)


if __name__ == "__main__":
	main()
