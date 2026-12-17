# /// script
# dependencies = ["pillow"]
# ///
"""Measures how far each road vehicle set's drawn front reaches ahead of the vehicle's point, per heading, from the
opaque pixels of its 1x sheet. The vehicle set writes each front's reach into its item as a `peeps_reach` badge
(`reach_badge`), which the game's lit arms hold by. Run alone, it prints the longest per heading pair: the
FrontReach table in road_light.cpp that a model with no badge holds by.

Run `uv run tools/roadset/front_reach.py` and add a new set's fronts to FRONTS (art folder, sprites.json
key, drawn length from LENGTHS in tools/industrysets/vehicles.py, 8 by default).
"""
import json
import math
from pathlib import Path

from PIL import Image

ART = Path(__file__).resolve().parents[2] / "art"
NAMES = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
FRONTS = [
	("big_bus/modern", "big_bus", 8),
	("coach/panoramic", "coach", 8),
	("electric_bus/battery", "electric_bus", 8),
	("light_boxes", "food_truck", 6),
	("light_boxes", "box_truck", 6),
	("light_tanks", "fuel_truck", 6),
	("light_tanks", "milk_truck", 6),
	("light_stock", "stock_truck", 6),
	("light_stock", "tipper_truck", 6),
	("light_open", "flat_truck", 6),
	("light_vans", "parcel_van", 4),
	("semi_boxes", "tractor", 4),
	("trams", "passenger_tram", 8),
]
# Screen offset of the sprite origin from the vehicle point for an 8 long part (RoadVehicle::UpdateDeltaXY).
ORIGIN_MAP = {"N": (-1, -1), "E": (-1, -1), "S": (-1, -1), "W": (-1, -1), "NE": (-2, -1), "SW": (-2, -1), "NW": (-1, -2), "SE": (-1, -2)}
# A shortened part's N, E, S, W views draw back by half its shortening, which the sheet cut undid (vehicle_sprites.py).
HALF_SHORTEN_SIGN = {"N": (1, 1), "E": (1, -1), "S": (-1, -1), "W": (-1, 1)}
PAIRS = [("piece N", ("N",)), ("piece S", ("S",)), ("piece E or W", ("E", "W")), ("axis NE or NW", ("NE", "NW")), ("axis SE or SW", ("SE", "SW"))]


def extents(sheet: Image.Image, box: list[int], name: str, half_shorten: int) -> tuple[float, float, float, float]:
	"""Screen box of the opaque pixels of one view, relative to the vehicle point."""
	x, y, w, h, xofs, yofs = box
	sx, sy = HALF_SHORTEN_SIGN.get(name, (0, 0))
	dx = ORIGIN_MAP[name][0] + sx * half_shorten
	dy = ORIGIN_MAP[name][1] + sy * half_shorten
	ox, oy = 2 * (dy - dx), dx + dy
	xs: list[float] = []
	ys: list[float] = []
	for row in range(h):
		for col in range(w):
			px = sheet.getpixel((x + col, y + row))
			if (px[3] > 0) if isinstance(px, tuple) and len(px) == 4 else px != 0:
				xs.append(col + xofs + ox)
				ys.append(row + yofs + oy)
	return min(xs), max(xs) + 1, min(ys), max(ys) + 1


def front_up_height(ext: dict[str, tuple[float, float, float, float]]) -> float:
	"""Pixels the body stands above the ground at the front of an up-screen view. An axis view spans its length and
	width at 2 pixels across to 1 down, and its height only down, so its height is what its depth leaves over its
	width's half. The lower of NE and NW keeps the N reach on the long side."""
	return min((ext[name][3] - ext[name][2]) - (ext[name][1] - ext[name][0]) / 2 for name in ("NE", "NW"))


def reaches(folder: str, vehicle: str, length: int) -> dict[str, float]:
	"""Map units each heading's drawn ground front reaches ahead of the point. An axis body sits a unit to the side of it.
	A front facing N is drawn under its roof, so its ground front lies the body's drawn height below the sprite top."""
	boxes = json.loads((ART / folder / "sprites.json").read_text())[vehicle]
	sheet_path = ART / folder / f"{Path(folder).name}_sprites.png"
	sheet = Image.open(sheet_path)
	if sheet.mode == "P" and "transparency" in sheet.info:
		sheet = sheet.convert("RGBA")
	ext = {name: extents(sheet, boxes[i], name, (8 - length) // 2) for i, name in enumerate(NAMES)}
	return {
		"N": (-ext["N"][2] - front_up_height(ext)) / math.sqrt(2),
		"S": ext["S"][3] / math.sqrt(2),
		"E": ext["E"][1] / (2 * math.sqrt(2)),
		"W": -ext["W"][0] / (2 * math.sqrt(2)),
		"NE": ext["NE"][1] / 2 - 1,
		"SE": ext["SE"][1] / 2 - 1,
		"SW": -ext["SW"][0] / 2 - 1,
		"NW": -ext["NW"][0] / 2 - 1,
	}


MAX_REACH = 1312


def reach_badge(folder: str, vehicle: str, length: int) -> str:
	"""The badge `peeps_reach/<N>/<NE>/.../<NW>`: hundredths of a unit each heading's drawn front reaches, rounded up,
	in the game's Direction order."""
	reach = reaches(folder, vehicle, length)
	hundredths = [math.ceil(reach[name] * 100 - 1e-9) for name in NAMES]
	# A joint arm's line, bar 9 plus reach plus 0.5, must stay on its held stretch of a piece tile and the one before, 22.62.
	if max(hundredths) > MAX_REACH:
		raise SystemExit(f"{folder}/{vehicle}: front reach {max(hundredths)} past {MAX_REACH}, a lit arm could not hold it")
	return "peeps_reach/" + "/".join(str(figure) for figure in hundredths)


def main() -> None:
	measured = {f"{folder} {vehicle}": reaches(folder, vehicle, length) for folder, vehicle, length in FRONTS}
	for key, reach in measured.items():
		print(f"{key:34}", *[f"{name} {reach[name]:5.2f}" for name in NAMES])
	for label, pair in PAIRS:
		key_longest, reach_longest = max(measured.items(), key=lambda item: max(item[1][name] for name in pair))
		units = max(reach_longest[name] for name in pair)
		print(f"{label:14} {math.ceil(units * 100 - 1e-9)} hundredths, {key_longest}")


if __name__ == "__main__":
	main()
