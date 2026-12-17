# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Cuts the ships' art from Squid Ate FISH 2.0.3 and SHARK into art/ships:
`uv run cut_ships.py <FISH checkout> <SHARK checkout>`.

The checkouts are github.com/andythenorth/fish at tag 2.0.3 (7cc741b) and github.com/EmperorJake/SHARK at 3560b06, whose
src/graphics PNGs need no pipeline. SHARK draws on FISH's templates. Each ship's rows are its loading and moving states,
each 8 views at the boxes of the template that ship uses and the offsets its src/ships file gives, so the set draws them
where its source does. Its purchase picture is the box the source's buy menu cuts from the W view. A sheet in the Windows
palette goes through OpenTTD's Windows to DOS map, as nmlc maps it. Both sets are GPL v2 or later, so their licences go
beside the cut.
"""
import ast
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "trainset" / "tools"))

import cut_trains  # noqa: E402
OUT = ROOT / "art" / "ships"
SHEET = OUT / "ships_sprites.png"
VIEW_X = (20, 60, 186, 328, 454, 494, 620, 762)
ROW_PITCH = 92
CREDITS = """Cut by shipset/tools/cut_ships.py. GPL v2 (LICENSE.txt, LICENSE_SHARK.txt), FISH and SHARK also under any later version.

Ships from Squid Ate FISH (FISH 2) 2.0.3, github.com/andythenorth/fish at 7cc741b (tag 2.0.3). Graphics and code:
andythenorth, translations through eints.

The Heilbronn Europa Barge, Duisburg Large Motor Barge and Pernis Tank Barge from SHARK, github.com/EmperorJake/SHARK at
3560b06, its Lutschine, Schipbeek and Volgoneft 540. Graphics: EmperorJake, on andythenorth's FISH.

Drawn for this set from generated pictures, each cut by its script in tools/industrysets: the Zeeland Hopper Dredger
(dredger.py), Esbjerg Crew Transfer Vessel (crewboat.py), Hoek Pilot Boat (pilotboat.py), Gorinchem Harbour Tug
(tug.py), Hitra Fish Farm Workboat (workboat.py) and Nijmegen Container Barge (container_barge.py).

The Ruhrort Push Convoys from Unsinkable Sam, github.com/andythenorth/unsinkable-sam at a37a999, GPL v2, its pusher
and push barge hulls, with a load drawn for each lighter. Graphics: andythenorth. Cut by shipset/tools/cut_convoys.py.
"""


def boxes(axis_height: int, end_width: int) -> list[tuple[int, int, int]]:
	"""A FISH template's x, width and height of each view: N and S tall, the diagonal views axis_height, E and W 48 high."""
	sizes = [(end_width, 89), (113, axis_height), (138, 48), (113, axis_height)] * 2
	return [(x, w, h) for x, (w, h) in zip(VIEW_X, sizes)]


# Each template's row y by state, empty first (FISH's src/templates).
SHIP_ROWS = {"still_empty": 10, "moving_empty": 110, "still_full": 510, "moving_full": 610}
CARGO_ROWS = {"still_empty": 10, "moving_empty": 110, "loading_0": 210, "loading_1": 310, "loading_2": 410, "loading_3": 510,
	"still_full": 610, "moving_full": 710}
TANKER_ROWS = {"still_empty": 10, "moving_empty": 110, "still_full": 210, "moving_full": 310}
TEMPLATES = {"ship": (SHIP_ROWS, 66), "general_cargo_vessel": (CARGO_ROWS, 71), "tanker": (TANKER_ROWS, 66)}

@dataclass(frozen=True)
class Pick:
	"""A ship the set takes: its template, its sprite sheet, its source set and its id there when not our key."""

	template: str
	sheet: int
	source: str = "fish"
	source_id: str = ""


# Each pick (DESIGN.md Vehicle set, docs/design/river-barges.md Art sources). The Harbour Point uses sheet 3, the modern
# launch FISH sells from 1930 on. The SHARK barges take the liveries with green and tan hatch covers.
SHIPS = {
	"sunk_rock_ferry": Pick("ship", 0),
	"pegwell_super_4_hovercraft": Pick("ship", 0),
	"harbour_point_utility_vessel": Pick("ship", 3),
	"meteor_freighter": Pick("general_cargo_vessel", 0),
	"cape_spear_trawler": Pick("ship", 0),
	"eddystone_tanker": Pick("tanker", 0),
	"yokohama_tanker": Pick("tanker", 0),
	"provence_edibles_tanker": Pick("tanker", 0),
	"whitgift_freight_barge": Pick("general_cargo_vessel", 0),
	"maspalomas_freighter": Pick("general_cargo_vessel", 0),
	"marstein_freighter": Pick("general_cargo_vessel", 0),
	"shark_island_livestock_ship": Pick("ship", 0),
	"europa_barge": Pick("general_cargo_vessel", 2, "shark", "lutschine_freight_barge"),
	"big_barge": Pick("general_cargo_vessel", 1, "shark", "schipbeek_freight_barge"),
	"tank_barge": Pick("tanker", 0, "shark", "volgoneft_five_forty_tanker_barge"),
}


def ship_source(checkout: Path, key: str) -> dict:
	"""The keyword arguments a FISH or SHARK src/ships file passes its ship, the literal ones."""
	text = (checkout / "src" / "ships" / f"{key}.py").read_text()
	call = next(node for node in ast.walk(ast.parse(text)) if isinstance(node, ast.Call) and node.keywords)
	out = {}
	for keyword in call.keywords:
		try:
			out[keyword.arg] = ast.literal_eval(keyword.value)
		except ValueError:
			continue
	return out


def main() -> None:
	if len(sys.argv) != 3:
		raise SystemExit("usage: uv run cut_ships.py <FISH 2.0.3 checkout> <SHARK 3560b06 checkout>")
	checkouts = {"fish": Path(sys.argv[1]).resolve(), "shark": Path(sys.argv[2]).resolve()}
	rows = []
	for key, pick in SHIPS.items():
		checkout = checkouts[pick.source]
		source_id = pick.source_id or key
		source = ship_source(checkout, source_id)
		states, axis_height = TEMPLATES[pick.template]
		# FISH's ship template draws the N and S views 36 wide for a ship that leaves its legacy template.
		end_width = 36 if pick.template == "ship" and source.get("use_legacy_template") is False else 28
		sheet_path = checkout / "src" / "graphics" / f"{source_id}_{pick.sheet}.png"
		rows.append((key, sheet_path, states, boxes(axis_height, end_width), source))
	palettes = [Image.open(path).getpalette()[:768] for _, path, _, _, _ in rows]
	dos_palette = next(palette for palette in palettes if tuple(palette[3:6]) != cut_trains.WIN_MARK)
	height = 10 + ROW_PITCH * sum(len(states) + 1 for _, _, states, _, _ in rows)
	sheet_image = Image.new("P", (VIEW_X[-1] + 114, height), 0)
	sprites: dict[str, dict] = {}
	y = 10
	for key, path, states, views, source in rows:
		image = cut_trains.dos_pixels(Image.open(path), dos_palette)
		offsets = source["offsets"]
		cut: dict[str, list[list[int]]] = {}
		for state, y0 in states.items():
			row = []
			for (x, w, h), (xrel, yrel) in zip(views, offsets):
				sheet_image.paste(image.crop((x, y0, x + w, y0 + h)), (x, y))
				row.append([x, y, w, h, xrel, yrel])
			cut[state] = row
			y += ROW_PITCH
		bx, by = source["buy_menu_bb_xy"]
		width = int(source["buy_menu_width"])
		sheet_image.paste(image.crop((bx, by, bx + width, by + 22)), (VIEW_X[0], y))
		sprites[key] = {"states": cut, "purchase": [VIEW_X[0], y, width, 22, -int(width / 2), -10]}
		y += ROW_PITCH
	sheet_image.putpalette(dos_palette)
	OUT.mkdir(parents=True, exist_ok=True)
	sheet_image.save(SHEET, transparency=0)
	# Ships drawn for this set name their own sheet and are not FISH's to recut.
	sprites_old = json.loads((OUT / "sprites.json").read_text()) if (OUT / "sprites.json").exists() else {}
	drawn = {key: art for key, art in sprites_old.items() if "sheet" in art}
	(OUT / "sprites.json").write_text(json.dumps(sprites | drawn, indent=1) + "\n")
	for name, checkout in (("LICENSE.txt", checkouts["fish"] / "src" / "docs_templates" / "license.pt"),
		("LICENSE_SHARK.txt", checkouts["shark"] / "docs" / "license.txt")):
		licence = checkout.read_text()
		assert re.search(r"GNU GENERAL PUBLIC LICENSE\s+Version 2", licence)
		(OUT / name).write_text(licence)
	(OUT / "CREDITS.txt").write_text(CREDITS)
	print(f"wrote {SHEET.relative_to(ROOT)}: {len(rows)} ships")


if __name__ == "__main__":
	main()
