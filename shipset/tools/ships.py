# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Writes the ship set's src/ships.pnml and lang/english.lng (DESIGN.md Vehicle set).

Loads, speeds, prices, running costs and working lives come from tools/vehiclesets/figures.py, sprites and offsets from
art/ships/sprites.json (cut by cut_ships.py), canal speed, smoke and sounds from Squid Ate FISH, cargo units and refits from
the road vehicle set's generator, which reads them from the industry set, and base prices from jgrpp's pricebase.h. `make` in
shipset/ runs it when any of them changes.
"""
import json
import math
import sys
from dataclasses import dataclass, replace
from pathlib import Path

HERE = Path(__file__).resolve().parent
SET = HERE.parent
ROOT = SET.parent
sys.path[:0] = [str(ROOT / "tools" / "vehiclesets"), str(ROOT / "tools" / "industrysets"), str(ROOT / "vehicleset" / "tools")]

import figures  # noqa: E402
import road_vehicles as road  # noqa: E402

ART = ROOT / "art" / "ships"
SHEET = "ships_sprites.png"  # FISH's cuts, and a ship drawn for this set names its own sheet in sprites.json
PNML = SET / "src" / "ships.pnml"
LANG = SET / "lang" / "english.lng"

# The set's own base cost shifts, so a factor steps a ship's price by £387 and its running by about £34 a year.
SHIFTS = {"BuildVehicleShip": -1, "RunningShip": -3}
NML_PRICES = {"BuildVehicleShip": "PR_BUILD_VEHICLE_SHIP", "RunningShip": "PR_RUNNING_SHIP"}
RUNNING_YEAR = figures.YEAR_TICKS / (road.DAYS_IN_YEAR * road.DAY_TICKS)
MAX_FACTOR_PROPERTY = 255
MAX_CALLBACK = 0x7FFF
MAX_LOADING_SPEED = 255  # the engine takes a byte, so the big bulk carrier loads in 6 slices
# EngineMiscFlag::NoDefaultCargoMultiplier, which NML 0.9.0 has no name for. The engine then asks the capacity callback for
# every cargo and steps loading by each cargo's multiplier, so a x10 cargo loads 10 units a step.
NO_DEFAULT_MULTIPLIER = 5


def price_step(base: str) -> float:
	"""A factor's step in pounds: the price at medium costs, or the running a year the purchase list shows at day length 28."""
	step = road.base_price(base) / 256 * 2.0 ** SHIFTS[base]
	return step * RUNNING_YEAR if base.startswith("Running") else step


def in_game(base: str, factor: int) -> float:
	"""What the game charges for a factor, pounds a year of 365 days for running. AIEngine reports it rounded down."""
	return road.base_price(base) * factor / 2.0 ** (8 - SHIFTS[base])


@dataclass(frozen=True)
class Hull:
	"""What a ship takes from its FISH model: its art, refits by body, whether it keeps full speed on canals, and its smoke."""

	art: str
	refits: tuple[str, ...]
	inland: bool
	effect: str
	spawn_model: str = "EFFECT_SPAWN_MODEL_STEAM"


# FISH's src/ships files: canal speed 0.7 for a ship not inland_capable, its effects and effect_spawn_model. Each body
# refits as the road vehicle with that body does (DESIGN.md Vehicle set, Slice 1), the mail boat as the parcel van.
HULLS = {
	"Sunk Rock Ferry": Hull("sunk_rock_ferry", ("PASS",), True, "EFFECT_SPRITE_DIESEL, 2, 0, 16"),
	"Pegwell Super 4 Hovercraft": Hull("pegwell_super_4_hovercraft", ("PASS",), False, ""),
	"Harbour Point Utility Vessel": Hull("harbour_point_utility_vessel", ("MAIL", "MEDS"), True, "EFFECT_SPRITE_DIESEL, 0, 0, 8",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Meteor Freighter": Hull("meteor_freighter", road.BOX, True, "EFFECT_SPRITE_DIESEL, 4, 0, 18"),
	"Cape Spear Trawler": Hull("cape_spear_trawler", road.REEFER, True, "EFFECT_SPRITE_DIESEL, 0, 0, 16"),
	"Eddystone Tanker": Hull("eddystone_tanker", road.TANK, True, "EFFECT_SPRITE_DIESEL, 8, 0, 18"),
	"Yokohama Tanker": Hull("yokohama_tanker", road.TANK, False, "EFFECT_SPRITE_AIRCRAFT_BREAKDOWN_SMOKE, 16, 0, 27"),
	"Provence Edibles Tanker": Hull("provence_edibles_tanker", ("MILK",), True, "EFFECT_SPRITE_DIESEL, 8, 0, 18"),
	"Whitgift Freight Barge": Hull("whitgift_freight_barge", road.TIPPER, True, "EFFECT_SPRITE_DIESEL, 6, 0, 8",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Maspalomas Freighter": Hull("maspalomas_freighter", road.TIPPER, False, "EFFECT_SPRITE_AIRCRAFT_BREAKDOWN_SMOKE, 16, 0, 29"),
	"Marstein Freighter": Hull("marstein_freighter", road.FLAT, True, "EFFECT_SPRITE_DIESEL, 8, 0, 18"),
	"Shark Island Livestock Ship": Hull("shark_island_livestock_ship", ("LVST",), False, "EFFECT_SPRITE_STEAM, -2, 0, 28"),
	"Zeeland Hopper Dredger": Hull("dredger", ("SAND",), False, "EFFECT_SPRITE_DIESEL, 0, 0, 16"),
	"Esbjerg Crew Transfer Vessel": Hull("crew_boat", ("PASS",), False, "EFFECT_SPRITE_DIESEL, 0, 0, 8", "EFFECT_SPAWN_MODEL_DIESEL"),
	"Hoek Pilot Boat": Hull("pilot_boat", ("PASS",), True, "EFFECT_SPRITE_DIESEL, 0, 0, 8", "EFFECT_SPAWN_MODEL_DIESEL"),
	"Gorinchem Harbour Tug": Hull("tug", ("PASS",), True, "EFFECT_SPRITE_DIESEL, 0, 0, 10", "EFFECT_SPAWN_MODEL_DIESEL"),
	"Hitra Fish Farm Workboat": Hull("workboat", ("PASS",), True, "EFFECT_SPRITE_DIESEL, 0, 0, 8", "EFFECT_SPAWN_MODEL_DIESEL"),
	"Heilbronn Europa Barge": Hull("europa_barge", (*road.TIPPER, "STEL", "WOOD"), True, "EFFECT_SPRITE_DIESEL, 6, 0, 13",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Duisburg Large Motor Barge": Hull("big_barge", (*road.TIPPER, "STEL", "WOOD"), True, "EFFECT_SPRITE_DIESEL, 6, 0, 13",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Pernis Tank Barge": Hull("tank_barge", road.TANK, True, "EFFECT_SPRITE_DIESEL, 12, 0, 19", "EFFECT_SPAWN_MODEL_DIESEL"),
	"Nijmegen Container Barge": Hull("container_barge", road.BOX, True, "EFFECT_SPRITE_DIESEL, 6, 0, 13",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Ruhrort Push Convoy, 2 Lighters": Hull("push_convoy_2", road.TIPPER, True, "EFFECT_SPRITE_DIESEL, -14, 0, 16",
		"EFFECT_SPAWN_MODEL_DIESEL"),
	"Ruhrort Push Convoy, 4 Lighters": Hull("push_convoy_4", road.TIPPER, True, "EFFECT_SPRITE_DIESEL, -14, 0, 16",
		"EFFECT_SPAWN_MODEL_DIESEL"),
}
CANAL_SPEED = 0.7  # FISH's for most ships that are not inland capable

# Tiles of quay each hull takes, from its drawn length (DESIGN.md Ports, Quays). The engine reads the
# peeps_ship_length/<tiles> badge, and a ship with none takes 1.
LENGTHS = {
	"Sunk Rock Ferry": 1, "Harbour Point Utility Vessel": 1, "Whitgift Freight Barge": 1, "Meteor Freighter": 1,
	"Cape Spear Trawler": 1, "Pegwell Super 4 Hovercraft": 2, "Eddystone Tanker": 2, "Provence Edibles Tanker": 2,
	"Marstein Freighter": 2, "Shark Island Livestock Ship": 2, "Yokohama Tanker": 3, "Maspalomas Freighter": 3,
	"Zeeland Hopper Dredger": 1, "Esbjerg Crew Transfer Vessel": 1, "Hoek Pilot Boat": 1, "Gorinchem Harbour Tug": 1,
	"Hitra Fish Farm Workboat": 1, "Heilbronn Europa Barge": 2, "Duisburg Large Motor Barge": 3, "Pernis Tank Barge": 2,
	"Nijmegen Container Barge": 3, "Ruhrort Push Convoy, 2 Lighters": 3, "Ruhrort Push Convoy, 4 Lighters": 3,
}

# Drafts in decimetres, loaded then empty (docs/design/water-depth.md Defaults). The engine reads the
# peeps_ship_draft/loaded/<dm> and peeps_ship_draft/empty/<dm> badges, and a ship with none, the hovercraft, sails anywhere.
DRAFTS = {
	"Sunk Rock Ferry": (25, 25), "Harbour Point Utility Vessel": (25, 25), "Whitgift Freight Barge": (35, 15),
	"Meteor Freighter": (65, 40), "Cape Spear Trawler": (65, 50), "Eddystone Tanker": (80, 45),
	"Provence Edibles Tanker": (75, 40), "Marstein Freighter": (70, 40), "Shark Island Livestock Ship": (65, 45),
	"Zeeland Hopper Dredger": (65, 35), "Yokohama Tanker": (140, 70), "Maspalomas Freighter": (130, 60),
	"Esbjerg Crew Transfer Vessel": (20, 20), "Hoek Pilot Boat": (20, 20), "Gorinchem Harbour Tug": (45, 45),
	"Hitra Fish Farm Workboat": (20, 20), "Heilbronn Europa Barge": (25, 12), "Duisburg Large Motor Barge": (35, 15),
	"Pernis Tank Barge": (35, 15), "Nijmegen Container Barge": (36, 16),
	"Ruhrort Push Convoy, 2 Lighters": (35, 18), "Ruhrort Push Convoy, 4 Lighters": (35, 18),
}

# Holds of a push convoy, a lighter each, which the engine builds as parts from the peeps_ship_holds/<n> badge
# (docs/ship-holds-code.md). Each hold refits and loads on its own, so its capacity is the figure's load over the holds.
HOLDS = {"Ruhrort Push Convoy, 2 Lighters": 2, "Ruhrort Push Convoy, 4 Lighters": 4}
# EngineMiscFlag::SpriteStack, which NML 0.9.0 has no name for: a convoy draws its hull, then each hold's load on top.
SPRITE_STACK = 7


@dataclass
class Ship:
	"""A purchase entry: the figure it is built from, its hull and what it carries of each refit."""

	key: str
	name: str
	figure: figures.Figure
	hull: Hull
	capacities: dict[str, int]  # game units by refit label, the default first
	sold: bool = True

	@property
	def badges(self) -> list[str]:
		"""The figure's badges plus the length the engine moors the ship by and the drafts it sails by."""
		badges = figures.figure_badges("ship", self.figure) + [f"peeps_ship_length/{LENGTHS[self.name]}"]
		if self.holds > 1:
			badges.append(f"peeps_ship_holds/{self.holds}")
		if self.name not in DRAFTS:
			return badges
		loaded, empty = DRAFTS[self.name]
		return badges + [f"peeps_ship_draft/loaded/{loaded}", f"peeps_ship_draft/empty/{empty}"]

	@property
	def holds(self) -> int:
		return HOLDS.get(self.name, 1)

	@property
	def cargo(self) -> str:
		return next(iter(self.capacities))

	@property
	def priced(self) -> figures.Priced:
		return figures.priced("ship", self.figure)

	@property
	def cost_factor(self) -> int:
		return road.factor(self.priced.price, price_step("BuildVehicleShip"), self.name, MAX_CALLBACK)

	@property
	def running(self) -> float:
		"""A year of running less the fuel the game charges by distance."""
		return figures.set_running("ship", self.figure)

	@property
	def running_factor(self) -> int:
		return road.factor(self.running, price_step("RunningShip"), self.name, MAX_CALLBACK)


def capacity(figure: figures.Figure, label: str) -> int:
	"""What a ship carries of a cargo: its figure's mass, a tank no more than its litres, a passenger ship its seats."""
	if label == "PASS":
		return road.game_units(figure)
	litres = figure.load if road.CARGOS[figure.cargo].litres else 0
	return road.light_capacity(label, figure.tonnes * 1000, litres)


def roster() -> list[Ship]:
	"""The ships sold, which the line checks buy (craft_line.py)."""
	out = []
	for figure in figures.SHIP:
		hull = HULLS[figure.name]
		labels = road.default_first(hull.refits, figure.cargo)
		hold = replace(figure, load=figure.load / HOLDS.get(figure.name, 1))
		caps = road.checked(hold, {label: capacity(hold, label) for label in labels})
		out.append(Ship(hull.art, figure.name, figure, hull, caps))
	return out


# A 27 m aluminium catamaran like the Damen FCS 2710, about €3.5m new, crew and fuel at 25 knots (estimates).
CREW_BOAT_REAL = figures.Real(3_500_000, 300, figures.FAST_CRAFT_LIFE)


def crew_boat() -> Ship:
	"""The boat the game sails crews out to offshore platforms in, never sold (DESIGN.md Sea staff boats, Crew boats). jgrpp
	builds it by this set's GRF ID and the item's ID, and runs it free, fuel too, so it carries no burn."""
	figure = replace(figures.FERRY, job_title="Crew boat", name="Esbjerg Crew Transfer Vessel", load=12, speed=46,
		speed_from="real", real=CREW_BOAT_REAL, burn=None)
	hull = HULLS[figure.name]
	caps = road.checked(figure, {"PASS": capacity(figure, "PASS")})
	return Ship(hull.art, figure.name, figure, hull, caps, sold=False)


# A 17 m self-righting pilot boat as the Dutch and German pilot stations run, about €2.5m new, at 25 knots (estimates).
PILOT_BOAT_REAL = figures.Real(2_500_000, 150, figures.FAST_CRAFT_LIFE)
# A 28 m azimuth stern drive harbour tug like the Damen ASD Tug 2811, about €8m new, at 13 knots (estimates).
TUG_REAL = figures.Real(8_000_000, 400, figures.FAST_CRAFT_LIFE)


def pilot_boat() -> Ship:
	"""The boat the game sails a pilot out to a big ship at anchor in, never sold (docs/design/ports.md Build plan step 4).
	jgrpp builds it by this set's GRF ID and the item's ID and runs it free, so it carries no burn."""
	figure = replace(figures.FERRY, job_title="Pilot boat", name="Hoek Pilot Boat", load=2, speed=46, speed_from="real",
		real=PILOT_BOAT_REAL, burn=None)
	hull = HULLS[figure.name]
	caps = road.checked(figure, {"PASS": capacity(figure, "PASS")})
	return Ship(hull.art, figure.name, figure, hull, caps, sold=False)


def tug() -> Ship:
	"""The tug the game sends in pairs to push a big ship to its berth and turn it there, never sold (docs/design/ports.md
	Build plan step 4). Its seats are its crew of 2, and jgrpp runs it free."""
	figure = replace(figures.FERRY, job_title="Harbour tug", name="Gorinchem Harbour Tug", load=2, speed=24, speed_from="real",
		real=TUG_REAL, burn=None)
	hull = HULLS[figure.name]
	caps = road.checked(figure, {"PASS": capacity(figure, "PASS")})
	return Ship(hull.art, figure.name, figure, hull, caps, sold=False)


# A 15 m aluminium fish farm workboat with a deck crane as Norwegian yards build them, about €2m new, at 10 knots (estimates).
WORKBOAT_REAL = figures.Real(2_000_000, 120, figures.FAST_CRAFT_LIFE)


def workboat() -> Ship:
	"""The boat a fish farm takes its crew out to its pens in each morning and back at night, never sold (docs/design/
	sea-industries.md). jgrpp builds it by this set's GRF ID and the item's ID, owned by the farm, and runs it free."""
	figure = replace(figures.FERRY, job_title="Fish farm workboat", name="Hitra Fish Farm Workboat", load=12, speed=19,
		speed_from="real", real=WORKBOAT_REAL, burn=None)
	hull = HULLS[figure.name]
	caps = road.checked(figure, {"PASS": capacity(figure, "PASS")})
	return Ship(hull.art, figure.name, figure, hull, caps, sold=False)


def items() -> list[Ship]:
	return roster() + [crew_boat(), pilot_boat(), tug(), workboat()]


# Item IDs, kept for saves. They start past the base game's 11 ships, which the set disables.
IDS = {key: 16 + n for n, key in enumerate(HULLS[name].art for name in HULLS)}


def views() -> dict[str, dict]:
	return json.loads((ART / "sprites.json").read_text())


def spriteset(name: str, sheet: str, rows: list[list[int]]) -> str:
	body = "\n".join(f"\t[{x}, {y}, {w}, {h}, {xrel}, {yrel}, ANIM]" for x, y, w, h, xrel, yrel in rows)
	return f'spriteset({name}, "../art/ships/{sheet}") {{\n{body}\n}}\n'


def graphics(ship: Ship, art: dict) -> str:
	"""FISH's groups: a still ship shows its loading states by how full it is, a moving one its wake."""
	key = ship.key
	states = art["states"]
	sheet = art.get("sheet", SHEET)
	out = [spriteset(f"{key}_{state}", sheet, rows) for state, rows in states.items()]
	out.append(spriteset(f"{key}_purchase", sheet, [art["purchase"]]))
	loading = [state for state in states if state.startswith("loading_")] or ["still_empty", "still_full"]
	out.append(f"spritegroup {key}_moving {{\n\tloaded: [{key}_moving_empty, {key}_moving_full];\n\tloading: [{key}_moving_full];\n}}\n")
	loading_sets = ", ".join(f"{key}_{state}" for state in loading)
	out.append(f"spritegroup {key}_still {{\n\tloaded: [{key}_still_empty, {key}_still_full];\n\tloading: [{loading_sets}];\n}}\n")
	out.append(f"switch(FEAT_SHIPS, SELF, {key}_look, current_speed) {{\n\t0: {key}_still;\n\t{key}_moving;\n}}\n")
	effect = f"[STORE_TEMP(create_effect({ship.hull.effect}), 0x100)]" if ship.hull.effect else "0"
	count = 1 if ship.hull.effect else 0
	out.append(f"switch(FEAT_SHIPS, SELF, {key}_effect, {effect}) {{\n\treturn {count};\n}}\n")
	return "".join(out)


def convoy_graphics(ship: Ship, art: dict) -> str:
	"""A push convoy's stacked layers: the hull with empty lighters, then each hold's load in its lighter, drawn while that
	hold is at least half full. The front reads each hold through var 0x61, with register 0x10F the hold's offset from it."""
	key = ship.key
	sheet = art["sheet"]
	out = [spriteset(f"{key}_hull", sheet, art["hull"]), spriteset(f"{key}_purchase", sheet, [art["purchase"]])]
	layers = [f"\t0: {key}_hull_layer;\n"]
	out.append(f"switch(FEAT_SHIPS, SELF, {key}_hull_layer, [STORE_TEMP({NEXT_LAYER}, 0x100)]) {{\n\t{key}_hull;\n}}\n")
	for hold in range(1, ship.holds + 1):
		looks = art["loads"][str(hold)]
		cases = []
		for label, rows in looks.items():
			out.append(spriteset(f"{key}_load{hold}_{label}", sheet, rows))
			cases.append(f"\t{label}: {key}_load{hold}_{label};\n")
		offset = f"STORE_TEMP({hold - 1}, 0x10F)"
		out.append(f"switch(FEAT_SHIPS, SELF, {key}_hold{hold}_cargo, [{offset}, var[0x61, 0, 0xFF, 0x47]]) {{\n{''.join(cases)}"
			"\treturn CB_FAILED;\n}\n")
		more = NEXT_LAYER if hold < ship.holds else 0
		half_full = "var[0x61, 0, 0xFFFF, 0xBC] * 2 >= max(1, var[0x61, 0, 0xFFFF, 0xBA])"
		out.append(f"switch(FEAT_SHIPS, SELF, {key}_hold{hold}, [{offset}, STORE_TEMP({more}, 0x100), {half_full}]) {{\n"
			f"\t1: {key}_hold{hold}_cargo;\n\treturn CB_FAILED;\n}}\n")
		layers.append(f"\t{hold}: {key}_hold{hold};\n")
	out.append(f"switch(FEAT_SHIPS, SELF, {key}_look, (extra_callback_info1 >> 8) & 0xFF) {{\n{''.join(layers)}"
		"\treturn CB_FAILED;\n}\n")
	effect = f"[STORE_TEMP(create_effect({ship.hull.effect}), 0x100)]"
	out.append(f"switch(FEAT_SHIPS, SELF, {key}_effect, {effect}) {{\n\treturn 1;\n}}\n")
	return "".join(out)


# Register 0x100 bit 31 asks the engine for the next stacked layer.
NEXT_LAYER = -0x80000000


def per_cargo_switch(ship: Ship, what: str, value) -> str:
	cases = "".join(f"\t{label}: return {value(units, label)};\n" for label, units in list(ship.capacities.items())[1:])
	return (f"switch(FEAT_SHIPS, SELF, {ship.key}_{what}, cargo_type_in_veh) {{\n{cases}"
		f"\treturn {value(ship.capacities[ship.cargo], ship.cargo)};\n}}\n")


def loading_speed(units: int, label: str) -> int:
	"""Loading steps of the cargo's multiplier, so a full load takes figures.LOAD_SLICES slices."""
	return min(math.ceil(units / figures.LOAD_SLICES / road.CARGOS[label].multiplier), MAX_LOADING_SPEED)


def needs_loading_switch(ship: Ship) -> bool:
	return len({loading_speed(units, label) for label, units in ship.capacities.items()}) > 1


def item(ship: Ship) -> str:
	figure = ship.figure
	refittable = len(ship.capacities) > 1
	lines = [
		f"name: string(STR_{ship.key.upper()});",
		f"climates_available: {'ALL_CLIMATES' if ship.sold else 'NO_CLIMATE'};",
		"introduction_date: date(0, 1, 1);",
		"model_life: VEHICLE_NEVER_EXPIRES;",
		f"vehicle_life: {round(figure.real.life.years)};",
		"reliability_decay: 0;",
		"sprite_id: SPRITE_ID_NEW_SHIP;",
		f"speed: {figure.speed} km/h;",
		"ocean_speed_fraction: 1;",
		f"canal_speed_fraction: {1 if ship.hull.inland else CANAL_SPEED};",
		f"cost_factor: {min(ship.cost_factor, MAX_FACTOR_PROPERTY)};",
		f"running_cost_factor: {min(ship.running_factor, MAX_FACTOR_PROPERTY)};",
		"refit_cost: 0;",
		f"is_refittable: {1 if refittable else 0};",
		"refittable_cargo_classes: bitmask();",
		"non_refittable_cargo_classes: bitmask();",
		f"cargo_allow_refit: [{', '.join(ship.capacities)}];",
		f"default_cargo_type: {ship.cargo};",
		f"cargo_capacity: {ship.capacities[ship.cargo]};",
		f"loading_speed: {loading_speed(ship.capacities[ship.cargo], ship.cargo)};",
		f"cargo_age_period: {road.CARGO_AGE_PERIOD};",
		f"misc_flags: bitmask(SHIP_FLAG_2CC, {NO_DEFAULT_MULTIPLIER}{f', {SPRITE_STACK}' if ship.holds > 1 else ''});",
		f"sound_effect: {'SOUND_DEPARTURE_FERRY' if ship.cargo == 'PASS' else 'SOUND_DEPARTURE_CARGO_SHIP'};",
		f"effect_spawn_model: {ship.hull.spawn_model};",
	]
	lines.append(f"badges: [{', '.join(f'"{label}"' for label in ship.badges)}];")
	graphics_lines = [f"default: {ship.key}_look;", f"purchase: {ship.key}_purchase;", f"create_effect: {ship.key}_effect;",
		f"cargo_capacity: {ship.key}_capacity;"]
	if ship.cost_factor > MAX_FACTOR_PROPERTY:
		graphics_lines.append(f"cost_factor: return {ship.cost_factor};")
	if ship.running_factor > MAX_FACTOR_PROPERTY:
		graphics_lines.append(f"running_cost_factor: return {ship.running_factor};")
	if needs_loading_switch(ship):
		graphics_lines.append(f"loading_speed: {ship.key}_loading;")
	body = "".join(f"\t\t{line}\n" for line in lines)
	return (f"item(FEAT_SHIPS, {ship.key}, {IDS[ship.key]}) {{\n\tproperty {{\n{body}\t}}\n"
		"\tgraphics {\n" + "".join(f"\t\t{line}\n" for line in graphics_lines) + "\t}\n}\n")


def pnml(ships: list[Ship]) -> str:
	labels = list(dict.fromkeys(label for ship in ships for label in ship.capacities))
	shifts = "".join(f"\t{NML_PRICES[base]}: {shift};\n" for base, shift in SHIFTS.items())
	out = [
		"// Generated by tools/ships.py from tools/vehiclesets/figures.py and the cut art. Rerun it, never edit this file.",
		f"cargotable {{ {', '.join(labels)} }}\n",
		f"badgetable {{ {', '.join(dict.fromkeys(f'"{label}"' for ship in ships for label in ship.badges))} }}\n",
		"// Hides every base game ship, IDs 0 to 10, in every climate.",
		"disable_item(FEAT_SHIPS);\n",
		"// Shifts that only this set's ships see, since a set's base cost changes stay with the features it defines.",
		f"basecost {{\n{shifts}}}\n",
	]
	art = views()
	for ship in ships:
		out.append(convoy_graphics(ship, art[ship.key]) if ship.holds > 1 else graphics(ship, art[ship.key]))
		out.append(per_cargo_switch(ship, "capacity", lambda units, label: units))
		if needs_loading_switch(ship):
			out.append(per_cargo_switch(ship, "loading", loading_speed))
		out.append(item(ship))
	return "\n".join(out)


def lang(ships: list[Ship]) -> str:
	sold = sum(ship.sold for ship in ships)
	lines = [
		"##grflangid 0x01",
		"# Generated by tools/ships.py. Rerun it, never edit this file.",
		"STR_GRF_NAME                :openttd-alive ships",
		f"STR_GRF_DESC                :Ships for the openttd-alive people mod, loaded beside the openttd-alive industries: {sold}"
		" ships, each sold from the first day of any game and never retired, the crew boat the game sails to offshore"
		" platforms, the pilot boat and tugs that bring big ships into port, and the workboat a fish farm sails its crew out to its pens in.{}Art from Squid Ate FISH and Unsinkable Sam by andythenorth and SHARK by EmperorJake, the dredger, crew boat, pilot boat, tug, workboat and container barge drawn for this set. GPL v2.",
	]
	lines += [f"STR_{ship.key.upper():<28}:{ship.name}" for ship in ships]
	return "\n".join(lines) + "\n"


def main() -> None:
	ships = items()
	assert {ship.key for ship in ships} == set(IDS), "IDS must name every item"
	assert set(LENGTHS) == set(HULLS), "LENGTHS must name every hull"
	assert set(HOLDS) <= set(HULLS), "HOLDS names a hull that is not sold"
	PNML.parent.mkdir(exist_ok=True)
	LANG.parent.mkdir(exist_ok=True)
	PNML.write_text(pnml(ships))
	LANG.write_text(lang(ships))
	for ship in ships:
		price = in_game("BuildVehicleShip", ship.cost_factor)
		running = in_game("RunningShip", ship.running_factor) * RUNNING_YEAR
		loads = ", ".join(f"{label} {units}" for label, units in ship.capacities.items())
		print(f"{ship.name:30} £{price:>8,.0f} (figures £{ship.priced.price:,.0f})  running £{running:>7,.0f}"
			f" (figures £{ship.priced.running:,.0f}{figures.fuel_note('ship', ship.figure)})  {loads}")


if __name__ == "__main__":
	main()
