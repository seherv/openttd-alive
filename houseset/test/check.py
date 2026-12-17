# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Judges a run.sh work dir and exits non-zero on any failure: `uv run check.py <work dir>`.

Takes each store from the game's own list (peeps_stores), so a store hidden behind another building still counts.
Every tile of a store standing at the last census must accept exactly its kind's cargos, plus at an eatery the foods
its eatery line lists. Nothing delivers in this test, so no shelf fills up and refuses its food. That line must show a
café's bread, dairy and one protein, or a restaurant's protein first and all seven foods across menu and kitchen
(DESIGN.md Restaurants as attractions). Every tile taking a store cargo must be a store's. Every other tile must take
only passengers and mail, as houses do. After the first monthly step, every town must have built at least the stores
census 0 says it is due. The engine builds them on the first tick.
The AI must found each of the 35 types in a town and be refused far from every town. A store seen whole in the giant
screenshot must match its own sprites, greyed when the game lists it grey. Each of the 35 must be seen whole, and a
grey one too. Towns start at most one store and one civic building a month. Writes stores.png with one crop per type
seen whole.
"""
import re
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

SET = Path(__file__).resolve().parent.parent
STORES = SET / "src" / "stores.pnml"
NAMES = SET / "lang" / "english.lng"
BLUE = 0
# The sheet around the cells.
WHITE = 255
COMPANY = range(198, 206)
# Trees, signs and the next building in front hide some pixels.
MATCH_NEEDED = 0.9
PROBES = ("BRED", "DAIR", "MEAT", "EGGS", "BUGS", "FISH", "VEG_", "PETR", "CLTH", "FURN", "GOOD", "MEDS", "WOOD", "STEL", "GLAS", "MAIL", "PASS")
FOOD = {label: 8 for label in ("BRED", "DAIR", "MEAT", "EGGS", "BUGS", "FISH", "VEG_")}
# Each accepts list in src/stores.pnml in eighths, plus the passengers the engine lets off at every industry tile.
KINDS = {
	"FOOD_ACCEPTS": FOOD | {"MAIL": 2, "PASS": 8},
	"VILLAGE_ACCEPTS": FOOD | {"PETR": 8, "MAIL": 2, "PASS": 8},
	"RESTAURANT_ACCEPTS": {"MAIL": 2, "PASS": 8},
	"FUEL_ACCEPTS": {"PETR": 8, "MAIL": 1, "PASS": 8},
	"GOODS_ACCEPTS": {"CLTH": 8, "FURN": 8, "GOOD": 8, "MAIL": 2, "PASS": 8},
	"SCHOOL_ACCEPTS": {"MAIL": 2, "PASS": 8},
	"CIVIC_ACCEPTS": {"MAIL": 2, "PASS": 8},
	"MEDICAL_ACCEPTS": {"MEDS": 8, "MAIL": 2, "PASS": 8},
	"MATERIALS_ACCEPTS": {"WOOD": 8, "STEL": 8, "GLAS": 8, "MAIL": 2, "PASS": 8},
}
ACCEPTS = {kind: tuple(cargos.get(label, 0) for label in PROBES) for kind, cargos in KINDS.items()}
# Factories take the building materials too, so only the other store cargos tell a store tile.
STORE_ONLY = [n for n, label in enumerate(PROBES) if label not in ("MAIL", "PASS", "WOOD", "STEL", "GLAS")]
HOUSE_CARGOS = [n for n, label in enumerate(PROBES) if label in ("MAIL", "PASS")]
PROTEINS = {"MEAT", "EGGS", "BUGS", "FISH"}
# The engine's food names in an eatery line.
FOOD_NAMES = {
	"bread": "BRED", "dairy": "DAIR", "meat": "MEAT", "eggs": "EGGS", "bugs": "BUGS", "fish": "FISH", "vegetables": "VEG_",
}
TOWN_STEP = 1000
# What the census logs for a tile no industry holds.
NO_INDUSTRY = 65535
# A town count for a kind a town holds one of, until its city look takes over.
ONE = sys.maxsize
# Per role: one town look per this many residents, the first city look at this many residents, then one more city look
# per this many more (DESIGN.md Town needs, Store counts, and Civic buildings and offices). A None town count means no
# type has a town look, a None first city look means no city look, and a None city count means one city look at most.
# Offices go by the town's jobs, which the census does not log, and a church by the churches already standing, so
# neither is here.
COUNTS: dict[str, tuple[int | None, int | None, int | None]] = {
	"grocery": (1500, 5000, 10000),
	"restaurant": (750, 3000, 5000),
	"gas_station": (3000, 5000, 10000),
	"general_store": (3000, 10000, 20000),
	"school": (2500, 5000, 10000),
	"hospital": (5000, 5000, 10000),
	"builders_yard": (3000, 5000, 10000),
	"university": (None, 10000, None),
	"town_hall": (ONE, 5000, None),
	"post_office": (3000, 5000, 20000),
	"library": (5000, 10000, None),
	"police": (3000, 10000, 20000),
	"fire_station": (5000, None, None),
}
# Village looks of civic kinds by the residents each first comes at, below the town step.
VILLAGE_CIVIC_FROM = {"town_hall": 250, "post_office": 500, "library": 500}
# The recolour sprite the engine draws a grey grocery with.
PALETTE_CRASH = 804

Tile = tuple[int, int]


@dataclass
class StoreType:
	kind: str
	roles: list[str]
	look: str
	# Each tile's sprite layout by game offset from the north tile.
	tiles: dict[Tile, str]


@dataclass
class Store:
	industry: int
	name: str
	north: Tile
	founder: str
	town: int
	grey: bool


@dataclass
class Census:
	month: int
	residents: dict[int, int]
	# Each logged tile's industry, height and probe acceptance.
	tiles: dict[Tile, tuple[int, int, tuple[int, ...]]]


@dataclass
class Eatery:
	menu: list[str]
	kitchen: list[str]


def eateries(text: str) -> dict[int, Eatery]:
	"""Each café's and restaurant's food labels by industry, from the eatery lines of a peeps_stores listing."""
	out: dict[int, Eatery] = {}
	for industry, menu, kitchen in re.findall(r"^eatery,(\d+),menu ([^,]*),kitchen ([^,]*),", text, re.M):
		menu_foods = [FOOD_NAMES[name] for name in menu.split("/") if name != "none"]
		kitchen_foods = [FOOD_NAMES[name] for name in kitchen.split("/") if name != "none"]
		out[int(industry)] = Eatery(menu_foods, kitchen_foods)
	return out


def menu_fault(store_type: StoreType, eatery: Eatery) -> str | None:
	"""Why an eatery's foods break its look's rule, or None if they keep it."""
	menu = set(eatery.menu)
	if len(eatery.menu) != 3 or len(menu) != 3:
		return f"menu {eatery.menu} is not three foods"
	if store_type.look == "town":
		if eatery.kitchen or not {"BRED", "DAIR"} <= menu or not menu & PROTEINS:
			return f"café menu {eatery.menu}, kitchen {eatery.kitchen} is not bread, dairy and a protein"
		return None
	if eatery.menu[0] not in PROTEINS:
		return f"restaurant menu {eatery.menu} does not start with a protein"
	if sorted(eatery.menu + eatery.kitchen) != sorted(FOOD):
		return f"restaurant menu {eatery.menu} and kitchen {eatery.kitchen} are not the seven foods"
	return None


def expected_accepts(store_type: StoreType, foods: set[str]) -> tuple[int, ...]:
	"""What a tile of store_type must accept: its kind's cargos, plus foods at 8/8, an eatery's own."""
	kind = ACCEPTS[store_type.kind]
	return tuple(8 if label in foods else kind[n] for n, label in enumerate(PROBES))


def store_types() -> dict[str, StoreType]:
	"""Each store type by its name in the game, from src/stores.pnml and its language file."""
	text = STORES.read_text()
	names = dict(re.findall(r"^STR_STORE_(\w+)\s+:(.+)$", NAMES.read_text(), re.M))
	defines = dict(re.findall(r"^#define (\w+) (.+)$", text, re.M))
	tile_kinds = {name: kind for name, kind in re.findall(r"^STORE_TILE\((\w+), \d+, \w+, \d, \d+, [\w()]+, (\w+)\)", text, re.M)}
	for name, kind in re.findall(r"^BIG_STORE_TILES\((\w+), \d+, \w+(?:, \d+){4}, (\w+)\)", text, re.M):
		tile_kinds |= {f"{name}_{n}": kind for n in range(4)}
	layouts = {name: body for name, body in re.findall(r"^tilelayout (\w+) \{(.*?)\}", text, re.M)}
	# A 2x2 layout comes from BIG_STORE_TILES, whose tilelayout the macro writes.
	square = {(0, 0): 0, (1, 0): 2, (0, 1): 1, (1, 1): 3}
	out = {}
	for type_name, layout, roles, look in re.findall(r"^STORE\((\w+), \d+, (\w+), \w+, \w+, (\w+), (\w+)", text, re.M):
		if layout in layouts:
			tiles = {(int(x), int(y)): tile[:-len("_tile")] for x, y, tile in re.findall(r"(\d+), (\d+): (\w+);", layouts[layout])}
		else:
			base = layout[:-len("_layout")]
			tiles = {offset: f"{base}_{n}" for offset, n in square.items()}
		kind = tile_kinds[next(iter(tiles.values()))]
		role_list = re.findall(r'"peeps_role/(\w+)"', defines[roles])
		look_name = re.search(r'"peeps_look/(\w+)"', defines[look]).group(1)
		out[names[type_name]] = StoreType(kind, role_list, look_name, tiles)
	return out


def cells() -> dict[str, list[np.ndarray]]:
	"""Every store tile's sprites by layout name, cut from its sheet with the cells and heights src/stores.pnml gives.
	A tile whose animation frame picks its cell, as the restaurant terrace, has one sprite per cell."""
	text = STORES.read_text()
	sheets = {name: SET / path for name, path in re.findall(r'^#define (\w+) "(\.\./art/[^"]+)"', text, re.M)}
	found = {name: [(sheet, int(n), int(h))] for name, sheet, n, h in re.findall(r"^STORE_TILE\((\w+), \d+, (\w+), (\d), (\d+),", text, re.M)}
	for name, sheet, *heights in re.findall(r"^BIG_STORE_TILES\((\w+), \d+, (\w+), (\d+), (\d+), (\d+), (\d+),", text, re.M):
		found |= {f"{name}_{n}": [(sheet, n, int(h))] for n, h in enumerate(heights)}
	for name, sheet, body in re.findall(r"^spriteset\((\w+)_set, (\w+)\) \{((?: STORE_CELL\(\d, \d+\))+) \}", text, re.M):
		found[name] = [(sheet, int(n), int(h)) for n, h in re.findall(r"STORE_CELL\((\d), (\d+)\)", body)]
	out = {}
	for name, entries in found.items():
		out[name] = []
		for sheet, n, height in entries:
			image = np.asarray(Image.open(sheets[sheet]))
			column = image[60:, 10 + 70 * n:74 + 70 * n]
			drawn = int(np.argmax((column == WHITE).all(1))) if (column == WHITE).all(1).any() else column.shape[0]
			if drawn != height:
				raise SystemExit(f"{name}: src/stores.pnml says cell {n} is {height} px tall, the sheet's is {drawn}")
			out[name].append(column[:height])
	return out


def pixel(x: int, y: int, height: int, map_x: int, north_height: int) -> tuple[int, int]:
	"""Screen position of a tile's north corner in a giant screenshot, from SetupScreenshotViewport with freeform edges."""
	return (y - x) * 32 + 32 * (map_x - 2), (x + y) * 16 - height * 8 - 32 + north_height * 8 + 150


def censuses(log: str) -> list[Census]:
	"""Every complete census in the log, oldest first."""
	out = []
	for month, body in re.findall(r"STORETEST census begin (\d+)\n(.*?)STORETEST census end \1", log, re.S):
		residents = {int(town): int(count) for town, count in re.findall(r"STORETEST town (\d+) residents (\d+)", body)}
		tiles = {}
		for x, y, industry, height, rest in re.findall(r"STORETEST tile (\d+),(\d+) ind (-?\d+) height (\d+)((?: \S+ \d+)+)", body):
			accepts = dict(re.findall(r"(\S+) (\d+)", rest))
			tiles[(int(x), int(y))] = (int(industry), int(height), tuple(int(accepts.get(label, 0)) for label in PROBES))
		out.append(Census(int(month), residents, tiles))
	return out


def store_list(text: str) -> list[Store]:
	"""The stores a peeps_stores all listing shows."""
	found = re.findall(r"^store,(\d+),type \d+,([^,]+),at (\d+)x(\d+),founder ([^,]+),town (\d+)(,grey)?$", text, re.M)
	return [Store(int(ind), name, (int(x), int(y)), founder, int(town), grey != "") for ind, name, x, y, founder, town, grey in found]


def due(residents: int) -> list[tuple[str, str, int]]:
	"""The stores a town of this many residents is due, as (role, look, count), mirroring the engine's TallyStores."""
	if residents < TOWN_STEP:
		return [("grocery", "village", 1)] + [(role, "village", 1) for role, start in VILLAGE_CIVIC_FROM.items() if residents >= start]
	out = []
	for role, (town_per, city_from, city_per) in COUNTS.items():
		town_look_ended = town_per == ONE and city_from is not None and residents >= city_from
		if town_per is not None and not town_look_ended:
			out.append((role, "town", max(residents // town_per, 1)))
		if city_from is not None and residents >= city_from:
			out.append((role, "city", 1 if city_per is None else 1 + (residents - city_from) // city_per))
	return out


def match(shot: np.ndarray, cell: np.ndarray, at: tuple[int, int], remap: np.ndarray | None) -> float:
	"""Share of the sprite's own pixels the screenshot shows with its top left at at, through remap when drawn grey."""
	left, top = at
	region = shot[top:top + cell.shape[0], left:left + cell.shape[1]]
	if region.shape != cell.shape:
		return 0.0
	if remap is None:
		drawn = (cell != BLUE) & ~np.isin(cell, COMPANY)
		return float((region[drawn] == cell[drawn]).mean())
	# Greying maps company colours too, and the blitter skips a pixel the map sends to 0.
	expected = remap[cell]
	drawn = (cell != BLUE) & (expected != 0)
	return float((region[drawn] == expected[drawn]).mean())


def main() -> None:
	work = Path(sys.argv[1])
	log = (work / "run.log").read_text()
	head = re.search(r"STORETEST north height (\d+) map (\d+)x", log)
	if head is None:
		sys.exit("run.log has no StoreTest census, so the AI did not start")
	north_height, map_x = int(head.group(1)), int(head.group(2))
	months = int((work / "run.txt").read_text())
	if "GRFInfo: Loaded GRFv8 set 4F414902" not in log:
		sys.exit("run.log does not show peeps_houses.grf (grfid 4F414902) loading")
	failures: list[str] = []
	types = store_types()
	if len(types) != 35:
		sys.exit(f"src/stores.pnml defines {len(types)} store types, not 35")
	runs = censuses(log)
	if len(runs) < 2 or runs[0].month != 0:
		sys.exit("run.log has no census from the first tick and month 1")
	first, last = runs[0], runs[-1]
	if last.month != months - 1:
		sys.exit(f"the last complete census is from month {last.month} of {months}, so the AI stopped early")

	founded = dict(re.findall(r"STORETEST found (.+?) (at \d+,\d+ town \d+|nowhere.*)$", log, re.M))
	for name in types:
		if not founded.get(name, "nowhere").startswith("at"):
			failures.append(f"the AI could not found a {name} in any town: {founded.get(name, 'not tried')}")
	# The store's own refusal has no script error code, so the AI reads ERR_UNKNOWN, while cash, slope and space have theirs.
	wild = re.search(r"STORETEST wild (.*)$", log, re.M)
	if wild is None or not wild.group(1).endswith(" refused: ERR_UNKNOWN"):
		failures.append(f"a store far from every town was not refused: {wild.group(1) if wild else 'not tried'}")

	end_text = (work / "end.txt").read_text()
	end = store_list(end_text)
	eatery_lines = eateries(end_text)
	by_industry = {store.industry: store for store in end}
	for store in end:
		if store.name not in types:
			failures.append(f"industry {store.industry} is listed as a store of unknown type {store.name}")
	end = [store for store in end if store.name in types]
	tiles = last.tiles
	store_tiles: dict[Tile, Store] = {}
	for store in end:
		store_type = types[store.name]
		foods: set[str] = set()
		if store_type.roles == ["restaurant"]:
			eatery = eatery_lines.get(store.industry)
			fault = "no eatery line" if eatery is None else menu_fault(store_type, eatery)
			if fault is not None:
				failures.append(f"{store.name} {store.industry} at {store.north}: {fault}")
			if eatery is not None:
				foods = set(eatery.menu + eatery.kitchen)
		menus: set[tuple[int, ...]] = set()
		for dx, dy in store_type.tiles:
			tile = (store.north[0] + dx, store.north[1] + dy)
			store_tiles[tile] = store
			industry, _, accepts = tiles.get(tile, (-1, 0, ()))
			if industry != store.industry:
				failures.append(f"{store.name} {store.industry} at {store.north}: census holds industry {industry} at {tile}")
			elif accepts != expected_accepts(store_type, foods):
				failures.append(f"{store.name} {store.industry} at {store.north}: tile {tile} accepts {accepts}")
			menus.add(accepts)
		if len(menus) > 1:
			failures.append(f"{store.name} {store.industry} at {store.north}: tiles disagree on the menu: {menus}")
	for tile, (industry, _, accepts) in sorted(tiles.items()):
		if tile in store_tiles:
			continue
		if any(accepts[n] for n in STORE_ONLY) and industry not in by_industry:
			failures.append(f"tile {tile} takes a store cargo but holds no store (industry {industry})")
		if industry == NO_INDUSTRY and any(accepts[n] for n in range(len(PROBES)) if n not in HOUSE_CARGOS):
			failures.append(f"tile {tile}, no industry, takes more than passengers and mail: {accepts}")

	# Census 0 comes a few ticks after the engine builds on the first tick, and a house finishing in between can push a
	# town past a step, so a town has one monthly step to build what census 0 says it is due. m1.scr runs before the
	# first step in its tick, so the list after it comes from m2.scr. The AI founds its own stores only later.
	step_1 = store_list((work / "m2.txt").read_text())
	by_step_1: dict[int, list[Store]] = defaultdict(list)
	for store in step_1:
		if store.name in types and store.founder == "town":
			by_step_1[store.town].append(store)
	at_end: dict[int, list[Store]] = defaultdict(list)
	for store in end:
		at_end[store.town].append(store)
	for town, residents in sorted(first.residents.items()):
		held_stores = by_step_1[town]
		print(f"town {town}: {residents} residents at the start, {len(held_stores)} town stores after a step, {len(at_end[town])} stores at the end")
		for role, look, count in due(residents):
			# Below the town step any store of the kind stands in for its village look, and a city hall for the town hall, as in the engine.
			any_look = look == "village"
			looks_held = {"town", "city"} if look == "town" and COUNTS[role][0] == ONE else {look}
			held = sum(1 for store in held_stores if role in types[store.name].roles and (any_look or types[store.name].look in looks_held))
			if held < count:
				failures.append(f"town {town} ({residents} residents at the start) built {held} {role} {look} looks in a step, due {count}")
		town_built = [store for store in at_end[town] if store.founder == "town"]
		# end.txt comes before the last month's step, so months - 2 steps follow the list after the first. Each founds
		# a store and a civic building at most.
		added = len(town_built) - len(held_stores)
		if added > 2 * (months - 2):
			failures.append(f"town {town} started {added} stores after the first step, more than the engine's two a month")

	shot_text = (work / "shot.txt").read_text()
	recolour = re.search(rf"^recolour,{PALETTE_CRASH},([0-9a-f]{{512}})$", shot_text, re.M)
	if recolour is None:
		sys.exit("shot.txt has no recolour map")
	grey_map = np.frombuffer(bytes.fromhex(recolour.group(1)), dtype=np.uint8)
	shot_stores = {store.industry: store for store in store_list(shot_text)}
	shot_image = Image.open(work / "screenshot" / "end.png")
	shot = np.asarray(shot_image)
	sprites = cells()

	def score(store: Store, grey: bool) -> float:
		"""The worst tile's match for the store's sprites, each tile's best over its cells, greyed or not, 0 if a tile was not logged."""
		worst = 1.0
		for (dx, dy), layout in types[store.name].tiles.items():
			tile = (store.north[0] + dx, store.north[1] + dy)
			if tile not in tiles:
				return 0.0
			px, py = pixel(*tile, tiles[tile][1], map_x, north_height)
			remap = grey_map if grey else None
			best = max(match(shot, cell, (px - 31, py + 31 - cell.shape[0]), remap) for cell in sprites[layout])
			worst = min(worst, best)
		return worst

	seen: dict[str, list[Store]] = defaultdict(list)
	seen_grey = 0
	for store in end:
		drawn = shot_stores.get(store.industry)
		if drawn is None:
			failures.append(f"{store.name} {store.industry} is missing from the screenshot run's list")
			continue
		if score(store, drawn.grey) >= MATCH_NEEDED:
			seen[store.name].append(store)
			seen_grey += drawn.grey
		elif score(store, not drawn.grey) >= MATCH_NEEDED:
			failures.append(f"{store.name} {store.industry} at {store.north} is drawn {'in colour' if drawn.grey else 'grey'}, listed {'grey' if drawn.grey else 'not grey'}")
	for name in types:
		standing = sum(1 for store in end if store.name == name)
		places = " ".join(f"{x},{y}" for x, y in (store.north for store in seen[name][:4]))
		print(f"{name}: {standing} standing, {len(seen[name])} seen whole {places}")
		if not seen[name]:
			failures.append(f"no {name} seen whole")
	if seen_grey == 0:
		failures.append("no grey store seen whole")
	print(f"{len(tiles)} tiles taking passengers, {len(end)} stores, {seen_grey} seen whole grey")

	crops = [(name, stores[0]) for name, stores in seen.items() if stores]
	if crops:
		columns, width, height = 4, 200, 150
		sheet = Image.new("RGB", (columns * width * 2, -(-len(crops) // columns) * (height * 2 + 20)), (40, 40, 48))
		draw = ImageDraw.Draw(sheet)
		for n, (name, store) in enumerate(crops):
			x, y = store.north
			px, py = pixel(x, y, tiles[(x, y)][1], map_x, north_height)
			left, top = px - width // 2, py - height // 2
			crop = Image.fromarray(shot[top:top + height, left:left + width], "P")
			crop.putpalette(shot_image.getpalette())
			at = ((n % columns) * width * 2, (n // columns) * (height * 2 + 20))
			sheet.paste(crop.convert("RGB").resize((width * 2, height * 2), Image.NEAREST), (at[0], at[1] + 20))
			draw.text((at[0] + 6, at[1] + 4), f"{name} {x},{y}", fill=(230, 230, 230))
		sheet.save(work / "stores.png")
	for failure in failures:
		print(f"FAIL {failure}")
	sys.exit(1 if failures else 0)


if __name__ == "__main__":
	main()
