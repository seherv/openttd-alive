# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Writes the train set's src/trains.pnml and lang/english.lng (DESIGN.md Vehicle set).

Loads, speeds, prices, running costs and working lives come from tools/vehiclesets/figures.py, sprites and offsets from
art/trains/sprites.json (cut by cut_trains.py), power, empty weight, tractive effort and length from the source sets, cargo
units and refits from the road vehicle set's generator, which reads them from the industry set, and base prices from jgrpp's
pricebase.h. `make` in trainset/ runs it when any of them changes.
"""
import json
import math
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
SET = HERE.parent
ROOT = SET.parent
sys.path[:0] = [str(ROOT / "tools" / "vehiclesets"), str(ROOT / "tools" / "industrysets"), str(ROOT / "vehicleset" / "tools")]

import figures  # noqa: E402
import road_vehicles as road  # noqa: E402

ART = ROOT / "art" / "trains"
SHEET = "../art/trains/trains_sprites.png"
PNML = SET / "src" / "trains.pnml"
LANG = SET / "lang" / "english.lng"

# Each base price's shift applies to this set alone (a GRF's base cost change stays local to the features it defines), so a byte
# of factor steps finely enough. A step of a locomotive's price is £2,679, of a wagon's £170, of a locomotive's running about
# £230 a year and of a wagon's £16. Wagons run on the steam base, which no engine in this set uses, so their running shifts apart.
SHIFTS = {"BuildVehicleTrain": -3, "BuildVehicleWagon": 0, "RunningTrainDiesel": -3, "RunningTrainElectric": -3, "RunningTrainSteam": -7}
NML_PRICES = {"BuildVehicleTrain": "PR_BUILD_VEHICLE_TRAIN", "BuildVehicleWagon": "PR_BUILD_VEHICLE_WAGON",
	"RunningTrainDiesel": "PR_RUNNING_TRAIN_DIESEL", "RunningTrainElectric": "PR_RUNNING_TRAIN_ELECTRIC",
	"RunningTrainSteam": "PR_RUNNING_TRAIN_STEAM"}
RUNNING_BASES = {"RunningTrainDiesel": "RUNNING_COST_DIESEL", "RunningTrainElectric": "RUNNING_COST_ELECTRIC",
	"RunningTrainSteam": "RUNNING_COST_STEAM"}
RUNNING_YEAR = figures.YEAR_TICKS / (road.DAYS_IN_YEAR * road.DAY_TICKS)
MAX_FACTOR_PROPERTY = 255
PLAIN_RAIL_COST = 8  # plain rail's build and upkeep multiplier in the game's rail table, where electrified rail's is 12
MAX_CALLBACK = 0x7FFF
MAX_CAPACITY_PROPERTY = 255
MAX_LOADING_SPEED = 255  # the engine takes a byte, as from the callback
# EngineMiscFlag::NoDefaultCargoMultiplier, which NML 0.9.0 has no name for. The engine then asks the capacity callback for
# every cargo and steps loading by each cargo's multiplier, so a x10 cargo loads 10 units a step.
NO_DEFAULT_MULTIPLIER = 5
WAGON_KG = figures.WAGON_T * 1000
TANK_L = 25_000  # a tank wagon's litres (DESIGN.md Vehicle set, Draft figures)
MAIL_BODY = ("MAIL", "MEDS")  # the refits of the road set's parcel van and mail tram


def price_step(base: str) -> float:
	"""A factor's step in pounds: the price at medium costs, or the running a year the purchase list shows at day length 28."""
	step = road.base_price(base) / 256 * 2.0 ** SHIFTS[base]
	return step * RUNNING_YEAR if base.startswith("Running") else step


def in_game(base: str, factor: int) -> float:
	"""What the game charges for a factor, pounds a year of 365 days for running. AIEngine reports it rounded down."""
	return road.base_price(base) * factor / 2.0 ** (8 - SHIFTS[base])


@dataclass(frozen=True)
class Fixed:
	"""A train sold as one articulated vehicle of its cars: front cab, middle cars, rear cab. A middle car takes the look at its
	place in middle_looks, and the last look repeats."""

	cars: int
	seats: tuple[int, int, int]  # front cab, each middle car, rear cab
	cab_length: int
	middle_looks: tuple[str, ...]

	@property
	def middles(self) -> int:
		return self.cars - 2

	@property
	def total_seats(self) -> int:
		front, middle, rear = self.seats
		return front + self.middles * middle + rear


@dataclass(frozen=True)
class Engine:
	"""A source set's locomotive or multiple unit: its art and physics, its traction and whether it is a two-car unit or a
	fixed train."""

	art: str
	power_hp: int
	weight_t: float  # a unit's one car, a fixed train's whole
	tractive_effort: float
	electric: bool
	unit: bool = False
	fixed: Fixed | None = None
	maglev: bool = False
	sold_from: int = 0  # the year from whose 1 January every company can buy it, 0 for any game's first day
	sold: bool = True  # False for a retired train, kept so games that bought it keep running it

	@property
	def own_kind(self) -> bool:
		"""Whether it couples only to another of its own, as a real multiple unit does."""
		return self.unit or self.fixed is not None


@dataclass(frozen=True)
class Wagon:
	"""A wagon or coach: its refits, the look each cargo draws (its default cargo's first), the source's empty weight and length."""

	refits: tuple[str, ...]
	looks: dict[str, str]
	weight_t: float
	length: int = 8
	litres: float = 0
	twocc: bool = True


# 2cc's weight and tractive effort (src/<kind>/<name>_property.pnml). 2cc's power too, except where the real one differs (user,
# 2026-10-22): the Taurus's 6,400 kW where 2cc gives 11,266 hp, the Lint's two 315 kW engines where 2cc gives one, and the
# Flirt's 1,000 kW, half a 4-car RABe 523's 2,000 kW for its two end cars, so it keeps the real train's power for its weight.
# A unit's power is the whole unit's, which the engine halves between its two cars. Its weight is one car's.
ENGINES = {
	"DB 261 'Gravita 10BB' (Diesel)": Engine("gravita", 1350, 80, 0.32, False),
	"BR 67 (Diesel)": Engine("br67", 3200, 88, 0.2, False, sold=False),
	"SBB RABe 523 'Flirt' (EMU)": Engine("flirt", 1340, 31, 0.65, True, True, sold=False),
	"Arriva Lint 41 (DMU)": Engine("lint", 845, 31, 0.39, False, True),
	"DB 182 ES64U 'Taurus' (Electric)": Engine("taurus", 8600, 86, 0.35, True),
	# Half the 8-car DB 403 (user, 2026-11-12), so two sets couple into a train of the real length: half its real 8,000 kW and
	# empty 409 t (2cc 1,400 hp and 8 cars of 51 t), and half its real 300 kN starting tractive effort. The engine counts all
	# 204.5 t on the front cab, the only powered car, so the coefficient gives 150 kN over the whole weight. Each car seats as
	# the real 8 cars' 441 (Wikipedia) spread alike, so two sets seat 434, since each has two cabs.
	"DB 403 'ICE3' (EMU)": Engine("ice3", 5_364, 204.5, 0.075, True,
		fixed=Fixed(4, (52, 56, 53), 7, ("ice3_middle_panto", "ice3_middle"))),
	# Shanghai's 5 sections, empty 256.7 t, 464 seats: 56 in the first class end, 110 in each middle, 78 in the other end
	# (de.wikipedia). It has no motor, the track drives it, and its power is set so it reaches 431 km/h in about 3.5 minutes and
	# 13 km, as the real one does in 3.5 minutes and 12.5 km (de.wikipedia), 300 km/h in 2 min 15 s (en.wikipedia).
	"Shanghai Transrapid (Maglev)": Engine("transrapid", 5_500, 257, 0.3, True,
		fixed=Fixed(5, (56, 110, 78), 8, ("transrapid_middle",)), maglev=True),
	# JR Central's 16-car L0: 24 seats in each end car, 68 in each middle car, 1,000 in all (ja.wikipedia), a middle car about
	# 25 t (ja.wikipedia), so 400 t. Its power is set so it reaches 500 km/h in about 2.5 minutes and 11 km, as the real one
	# does in 2 to 3 minutes (Tetsudo Hobidas ride report, 2023). Sold from 2030 (DESIGN.md Vehicle set).
	"L0": Engine("l0", 14_000, 400, 0.3, True, fixed=Fixed(16, (24, 68, 24), 8, ("l0_middle",)), maglev=True, sold_from=2030),
}
# Each body refits as the road vehicle with that body does, every cargo of its kind (DESIGN.md Vehicle set, Slice 1). The looks
# follow 2cc's own: oil and fuel in the black tanker, coal, ore and sand each in its hopper's load, grain and beans in the sand
# hopper with its load recoloured (cut_trains.py).
WAGONS = {
	"Box wagon": Wagon(road.BOX, {"GOOD": "box"}, 27),
	"Fridge box wagon": Wagon(road.REEFER, {"VEG_": "fridge_box"}, 27),
	"Tanker wagon": Wagon(road.TANK, {"OIL_": "tanker_oil", "PETR": "tanker_oil", "CHEM": "tanker", "RUBR": "tanker"}, 22, 7, TANK_L),
	"Fridge tanker wagon": Wagon(("MILK",), {"MILK": "fridge_tanker"}, 24, litres=TANK_L),
	"Hopper wagon": Wagon(road.TIPPER, {"COAL": "hopper_coal", "IORE": "hopper_ore", "SAND": "hopper_sand", "GRAI": "hopper_grain",
		"BEAN": "hopper_beans", "SLOP": "hopper_slop"}, 26),
	"Flatbed wagon": Wagon(road.FLAT, {"STEL": "flatbed_steel", "WOOD": "flatbed_wood", "GLAS": "flatbed_crates"}, 23),
	"Livestock wagon": Wagon(("LVST",), {"LVST": "livestock"}, 20, twocc=False),
	"Coach": Wagon(("PASS",), {"PASS": "coach"}, 47),
	"Mail coach": Wagon(MAIL_BODY, {"MAIL": "mail_coach"}, 46),
}


@dataclass(frozen=True)
class Car:
	"""One vehicle the game makes of a purchase, a unit's head or a fixed train's car: its length and what it carries."""

	length: int
	capacities: dict[str, int]


@dataclass
class Train:
	"""A purchase entry: the figure it is built from, and what it carries a car (a unit's each of its two cars)."""

	key: str
	name: str
	figure: figures.Figure
	capacities: dict[str, int]  # game units by refit label, the default first
	engine: Engine | None = None
	wagon: Wagon | None = None

	@property
	def cargo(self) -> str:
		return next(iter(self.capacities))

	@property
	def price_base(self) -> str:
		return "BuildVehicleWagon" if self.wagon else "BuildVehicleTrain"

	@property
	def running_base(self) -> str:
		if self.wagon:
			return "RunningTrainSteam"
		assert self.engine
		return "RunningTrainElectric" if self.engine.electric else "RunningTrainDiesel"

	@property
	def priced(self) -> figures.Priced:
		return figures.priced("rail", self.figure)

	@property
	def cost_factor(self) -> int:
		return road.factor(self.priced.price, price_step(self.price_base), self.name, MAX_CALLBACK)

	@property
	def running_factor(self) -> int:
		step = price_step(self.running_base)
		if self.engine and self.engine.unit:
			# The engine charges each car half the factor, rounded down, so a unit's is even.
			return 2 * road.factor(self.running / 2, step, self.name, MAX_CALLBACK // 2)
		return road.factor(self.running, step, self.name, MAX_CALLBACK)

	@property
	def running(self) -> float:
		"""A year of running less the fuel the game charges by distance."""
		return figures.set_running("rail", self.figure)

	@property
	def length(self) -> int:
		if self.wagon:
			return self.wagon.length
		assert self.engine
		return self.engine.fixed.cab_length if self.engine.fixed else 8

	@property
	def cars(self) -> list[Car]:
		"""Each vehicle a purchase makes, front first."""
		assert self.engine or self.wagon
		if self.wagon or not (self.engine.unit or self.engine.fixed):
			return [Car(self.length, self.capacities)]
		if self.engine.unit:
			return [Car(self.length, self.capacities)] * 2
		fixed = self.engine.fixed
		front, middle, rear = ({self.cargo: seats} for seats in fixed.seats)
		return [Car(fixed.cab_length, front), *[Car(8, middle)] * fixed.middles, Car(fixed.cab_length, rear)]

	@property
	def weight_t(self) -> float:
		assert self.engine or self.wagon
		return self.wagon.weight_t if self.wagon else self.engine.weight_t


def wagon_capacity(wagon: Wagon, label: str) -> int:
	"""What a wagon carries of a cargo: 25 t, a tank no more than its litres, a coach its seats."""
	if label == "PASS":
		return figures.COACH_SEATS
	return road.light_capacity(label, WAGON_KG, wagon.litres)


def roster() -> list[Train]:
	out = []
	for figure in (*figures.RAIL, *figures.RETIRED_RAIL):
		if figure.name in ENGINES:
			engine = ENGINES[figure.name]
			caps = {}
			if engine.unit:
				units = road.game_units(figure)
				assert units % 2 == 0, figure.name
				caps = {figure.cargo: units // 2}
			if engine.fixed:
				assert engine.fixed.total_seats == road.game_units(figure), figure.name
				caps = {figure.cargo: engine.fixed.seats[0]}
			out.append(Train(engine.art, figure.name, figure, caps, engine=engine))
			continue
		wagon = WAGONS[figure.job_title]
		labels = road.default_first(wagon.refits, figure.cargo)
		assert labels[0] == next(iter(wagon.looks)) and set(wagon.looks) <= set(labels), figure.job_title
		caps = road.checked(figure, {label: wagon_capacity(wagon, label) for label in labels})
		out.append(Train(road.slug(figure.job_title), figure.job_title, figure, caps, wagon=wagon))
	return out


# Item IDs, kept for saves. They start past the base game's 116 trains, which the set disables. 117 and 120 were the BR 66 and
# TRAXX (user, 2026-10-22), removed before any game bought them. Never reuse them.
IDS = {
	"gravita": 116, "br67": 118, "lint": 119, "taurus": 121, "flirt": 122, "ice3": 123, "transrapid": 124, "l0": 125,
	"box_wagon": 130, "fridge_box_wagon": 131, "tanker_wagon": 132, "fridge_tanker_wagon": 133, "hopper_wagon": 134,
	"flatbed_wagon": 135, "livestock_wagon": 136, "coach": 137, "mail_coach": 138,
}
# A fixed train's middle car and rear cab items, sold only as parts of it.
PART_IDS = {"ice3": (140, 141), "transrapid": (142, 143), "l0": (144, 145)}


def views() -> dict[str, list[list[list[int]]]]:
	"""Each look's rows from the cut, one per loading state, empty first."""
	return json.loads((ART / "sprites.json").read_text())


DIR_E = 2  # a sheet row's views run N, NE, E, SE, S, SW, W, NW


def spriteset(name: str, rows: list[list[int]]) -> str:
	body = "\n".join(f"\t[{x}, {y}, {w}, {h}, {xrel}, {yrel}]" for x, y, w, h, xrel, yrel in rows)
	return f'spriteset({name}, "{SHEET}") {{\n{body}\n}}\n'


def look_graphics(look: str, states: list[list[list[int]]]) -> str:
	"""A look's spritesets, and with several loading states a group that picks one by how full the wagon is."""
	if len(states) == 1:
		return spriteset(f"{look}_set", states[0])
	sets = [spriteset(f"{look}_{n}_set", rows) for n, rows in enumerate(states)]
	names = ", ".join(f"{look}_{n}_set" for n in range(len(states)))
	return "".join(sets) + f"spritegroup {look}_set {{\n\tloading: [{names}];\n\tloaded: [{names}];\n}}\n"


def looks_switch(train: Train) -> str:
	"""The wagon's look by the cargo it carries, its default cargo's look for any other."""
	assert train.wagon
	looks = train.wagon.looks
	default = looks[train.cargo]
	cases = "".join(f"\t{label}: {look}_set;\n" for label, look in looks.items() if look != default)
	if not cases:
		return ""
	return f"switch(FEAT_TRAINS, SELF, {train.key}_look, cargo_type_in_veh) {{\n{cases}\t{default}_set;\n}}\n"


def unit_switches(train: Train, art_rows: dict[str, list[list[list[int]]]]) -> str:
	"""A unit's second car draws its back views and makes no smoke or sparks, as 2cc's do. The engine gives the second car's
	sprites the number 0xFE. A unit couples only to another of its own, never to wagons."""
	assert train.engine
	art = train.engine.art
	effect = "VISUAL_EFFECT_ELECTRIC" if train.engine.electric else "VISUAL_EFFECT_DIESEL"
	# The purchase list has no car to read 0xC8 from, and draws the first car facing W and the second facing E.
	purchase = [*art_rows[f"{art}_front"][0]]
	purchase[DIR_E] = art_rows[f"{art}_back"][0][DIR_E]
	return (spriteset(f"{art}_purchase_set", purchase)
		+ f"switch(FEAT_TRAINS, SELF, {art}_heads, var[0xC8, 0, 0xFF]) {{\n\t0xFE..0xFF: {art}_back_set;\n\t{art}_front_set;\n}}\n"
		+ attach_switch(train)
		+ f"switch(FEAT_TRAINS, SELF, {art}_effect, var[0xC8, 0, 0xFF]) {{\n"
		"\t0xFE..0xFF: return visual_effect_and_powered(VISUAL_EFFECT_DISABLE, 0, DISABLE_WAGON_POWER);\n"
		f"\treturn visual_effect_and_powered({effect}, -3, DISABLE_WAGON_POWER);\n}}\n")


def track_type(train: Train) -> str:
	"""Every engine but a maglev runs on electrified track, so the game offers no plain rail, which only wagons use (user,
	2026-11-12). A retired diesel keeps plain rail, the track it was sold for, so it still runs where it was bought."""
	if not train.engine:
		return "RAIL"
	if train.engine.maglev:
		return "MGLV"
	return "ELRL" if train.engine.sold or train.engine.electric else "RAIL"


def engine_class(train: Train) -> str:
	if train.engine and train.engine.maglev:
		return "ENGINE_CLASS_MAGLEV"
	return "ENGINE_CLASS_ELECTRIC" if train.engine and train.engine.electric else "ENGINE_CLASS_DIESEL"


def locomotive_attach(trains: list[Train]) -> str:
	"""A locomotive takes no unit or fixed train behind it. The engine asks only the front vehicle, so a unit's own switch
	alone lets a locomotive lead it."""
	cases = "".join(f"\t{IDS[train.key]}: return CB_RESULT_ATTACH_DISALLOW;\n" for train in trains if train.engine and train.engine.own_kind)
	return f"switch(FEAT_TRAINS, SELF, locomotive_attach, vehicle_type_id) {{\n{cases}\treturn CB_RESULT_ATTACH_ALLOW;\n}}\n"


def attach_switch(train: Train) -> str:
	"""A unit or fixed train couples only to another of its own, never to wagons."""
	assert train.engine
	return (f"switch(FEAT_TRAINS, SELF, {train.engine.art}_attach, vehicle_type_id) {{\n"
		f"\t{IDS[train.key]}: return CB_RESULT_ATTACH_ALLOW;\n\treturn CB_RESULT_ATTACH_DISALLOW;\n}}\n")


def part_item(train: Train, name: str, item_id: int, car: Car, graphics: str) -> str:
	"""A fixed train's middle car or rear cab: never sold alone, no power, price or running of its own, its train's speed. The
	front cab's weight is the whole train's, which the engine spreads over the cars."""
	seats = car.capacities[train.cargo]
	lines = [
		f"name: string(STR_{train.key.upper()});",
		"climates_available: NO_CLIMATE;",
		"introduction_date: date(0, 1, 1);",
		"model_life: VEHICLE_NEVER_EXPIRES;",
		f"vehicle_life: {round(train.figure.real.life.years)};",
		"reliability_decay: 0;",
		"sprite_id: SPRITE_ID_NEW_TRAIN;",
		f"track_type: {track_type(train)};",
		f"engine_class: {engine_class(train)};",
		f"running_cost_base: {RUNNING_BASES[train.running_base]};",
		"cost_factor: 0;",
		"running_cost_factor: 0;",
		f"speed: {train.figure.speed} km/h;",
		"power: 0 hp;",
		"weight: 0 ton;",
		f"length: {car.length};",
		"misc_flags: bitmask(TRAIN_FLAG_2CC, TRAIN_FLAG_MU);",
		"refittable_cargo_classes: bitmask();",
		"non_refittable_cargo_classes: bitmask();",
		f"cargo_age_period: {road.CARGO_AGE_PERIOD};",
		f"cargo_allow_refit: [{train.cargo}];",
		f"default_cargo_type: {train.cargo};",
		f"cargo_capacity: {seats};",
		f"loading_speed: {road.loading_speed(seats)};",
		"visual_effect_and_powered: visual_effect_and_powered(VISUAL_EFFECT_DISABLE, 0, DISABLE_WAGON_POWER);",
	]
	body = "".join(f"\t\t{line}\n" for line in lines)
	return f"item(FEAT_TRAINS, {name}, {item_id}) {{\n\tproperty {{\n{body}\t}}\n\tgraphics {{\n\t\tdefault: {graphics};\n\t}}\n}}\n"


def fixed_switches(train: Train, art_rows: dict[str, list[list[list[int]]]]) -> str:
	"""A fixed train's purchase picture, its middle and rear items, and the callback that makes them its parts. The rear cab is
	reversed, so the engine draws its back views as it draws a unit's second car."""
	assert train.engine and train.engine.fixed
	fixed, art = train.engine.fixed, train.engine.art
	middle_id, rear_id = PART_IDS[train.key]
	cars = train.cars
	looks = fixed.middle_looks
	out = [spriteset(f"{art}_purchase_set", art_rows[f"{art}_purchase"][0])]
	middle_graphics = f"{looks[0]}_set"
	if len(looks) > 1:
		cases = "".join(f"\t{place}: {look}_set;\n" for place, look in enumerate(looks[:-1], start=1))
		out.append(f"switch(FEAT_TRAINS, SELF, {art}_middle_look, position_in_articulated_veh) {{\n{cases}\t{looks[-1]}_set;\n}}\n")
		middle_graphics = f"{art}_middle_look"
	out.append(part_item(train, f"{art}_middle", middle_id, cars[1], middle_graphics))
	out.append(part_item(train, f"{art}_rear", rear_id, cars[-1], f"{art}_back_set"))
	out.append(f"switch(FEAT_TRAINS, SELF, {art}_parts, extra_callback_info1) {{\n\t1..{fixed.middles}: return {middle_id};\n"
		f"\t{fixed.cars - 1}: return {rear_id} | CB_RESULT_REVERSED_VEHICLE;\n\treturn CB_RESULT_NO_MORE_ARTICULATED_PARTS;\n}}\n")
	out.append(attach_switch(train))
	return "".join(out)


def needs_capacity_callback(train: Train) -> bool:
	if not train.capacities:
		return False
	units = train.capacities[train.cargo]
	if units > MAX_CAPACITY_PROPERTY:
		return True
	return any(road.ratio_capacity(units, train.cargo, label) != caps for label, caps in train.capacities.items())


def per_cargo_switch(train: Train, what: str, value) -> str:
	cases = "".join(f"\t{label}: return {value(train, units, label)};\n" for label, units in list(train.capacities.items())[1:])
	return (f"switch(FEAT_TRAINS, SELF, {train.key}_{what}, cargo_type_in_veh) {{\n{cases}"
		f"\treturn {value(train, train.capacities[train.cargo], train.cargo)};\n}}\n")


def steps_by_multiplier(train: Train) -> bool:
	"""Whether a load in figures.LOAD_SLICES slices needs more than a byte a slice, as the mail coach's 2,000 bags do. Such an
	item loads in steps of each cargo's multiplier."""
	return any(road.loading_speed(units) > MAX_LOADING_SPEED for units in train.capacities.values())


def loading_speed(train: Train, units: int, label: str) -> int:
	"""Units a loading slice moves, so a full load takes figures.LOAD_SLICES slices, in multiplier steps where it must."""
	if steps_by_multiplier(train):
		return math.ceil(units / figures.LOAD_SLICES / road.CARGOS[label].multiplier)
	return road.loading_speed(units)


def needs_loading_switch(train: Train) -> bool:
	return len({loading_speed(train, units, label) for label, units in train.capacities.items()}) > 1


def introduction(train: Train) -> str:
	"""The engine sells an item to every company a year after its introduction, at the month start. Without an exclusive
	preview, an item introduced 1 January the year before is sold from 1 January of its year in any game, since the engine
	draws no later introduction date for it (DESIGN.md)."""
	if train.engine and train.engine.sold_from:
		return f"date({train.engine.sold_from - 1}, 1, 1)"
	return "date(0, 1, 1)"


def item(train: Train) -> str:
	figure = train.figure
	engine, wagon = train.engine, train.wagon
	electric = bool(engine and engine.electric)
	flags = []
	if not wagon or wagon.twocc:
		flags.append("TRAIN_FLAG_2CC")
	if engine and engine.own_kind:
		flags.append("TRAIN_FLAG_MU")
	if steps_by_multiplier(train):
		flags.append(str(NO_DEFAULT_MULTIPLIER))
	lines = [
		f"name: string(STR_{train.key.upper()});",
		f"climates_available: {'NO_CLIMATE' if engine and not engine.sold else 'ALL_CLIMATES'};",
		f"introduction_date: {introduction(train)};",
		"model_life: VEHICLE_NEVER_EXPIRES;",
		f"vehicle_life: {round(figure.real.life.years)};",
		"reliability_decay: 0;",
		"sprite_id: SPRITE_ID_NEW_TRAIN;",
		f"track_type: {track_type(train)};",
		f"engine_class: {engine_class(train)};",
		f"running_cost_base: {RUNNING_BASES[train.running_base]};",
		f"cost_factor: {min(train.cost_factor, MAX_FACTOR_PROPERTY)};",
		f"running_cost_factor: {min(train.running_factor, MAX_FACTOR_PROPERTY)};",
		f"speed: {figure.speed} km/h;",
		f"power: {engine.power_hp if engine else 0} hp;",
		f"weight: {train.weight_t} ton;",
		f"length: {train.length};",
		f"misc_flags: bitmask({', '.join(flags)});",
		"refittable_cargo_classes: bitmask();",
		"non_refittable_cargo_classes: bitmask();",
		f"cargo_age_period: {road.CARGO_AGE_PERIOD};",
	]
	if engine:
		lines += [f"tractive_effort_coefficient: {engine.tractive_effort};", f"dual_headed: {1 if engine.unit else 0};"]
	if figure.burn:
		lines.append(figures.item_badges("rail", figure))
	if engine and engine.sold_from:
		lines.append("extra_flags: bitmask(VEHICLE_FLAG_DISABLE_EXCLUSIVE_PREVIEW);")
	if train.capacities:
		lines += [
			f"cargo_allow_refit: [{', '.join(train.capacities)}];",
			f"default_cargo_type: {train.cargo};",
			f"cargo_capacity: {min(train.capacities[train.cargo], MAX_CAPACITY_PROPERTY)};",
			f"loading_speed: {loading_speed(train, train.capacities[train.cargo], train.cargo)};",
		]
	else:
		# An engine without a valid default cargo is disabled at load, even one that carries nothing.
		lines += ["cargo_allow_refit: [];", "default_cargo_type: PASS;", "cargo_capacity: 0;"]
	if wagon or engine.maglev:
		lines.append("visual_effect_and_powered: visual_effect_and_powered(VISUAL_EFFECT_DISABLE, 0, DISABLE_WAGON_POWER);")
	elif not engine.unit:
		effect = "visual_effect_and_powered(VISUAL_EFFECT_ELECTRIC, -3" if electric else "visual_effect_and_powered(VISUAL_EFFECT_DIESEL, 0"
		lines.append(f"visual_effect_and_powered: {effect}, DISABLE_WAGON_POWER);")
	graphics = []
	if train.cost_factor > MAX_FACTOR_PROPERTY:
		graphics.append(f"cost_factor: return {train.cost_factor};")
	if train.running_factor > MAX_FACTOR_PROPERTY:
		graphics.append(f"running_cost_factor: return {train.running_factor};")
	if needs_capacity_callback(train):
		graphics.append(f"cargo_capacity: {train.key}_capacity;")
	if needs_loading_switch(train):
		graphics.append(f"loading_speed: {train.key}_loading;")
	if engine and engine.unit:
		graphics.append(f"visual_effect_and_powered: {engine.art}_effect;")
		graphics.append(f"can_attach_wagon: {engine.art}_attach;")
		graphics.append(f"purchase: {engine.art}_purchase_set;")
		graphics.append(f"default: {engine.art}_heads;")
	elif engine and engine.fixed:
		graphics.append(f"articulated_part: {engine.art}_parts;")
		graphics.append(f"can_attach_wagon: {engine.art}_attach;")
		graphics.append(f"purchase: {engine.art}_purchase_set;")
		graphics.append(f"default: {engine.art}_front_set;")
	elif engine:
		graphics.append("can_attach_wagon: locomotive_attach;")
		graphics.append(f"default: {engine.art}_set;")
	else:
		assert wagon
		graphics.append(f"default: {train.key}_look;" if looks_switch(train) else f"default: {wagon.looks[train.cargo]}_set;")
	body = "".join(f"\t\t{line}\n" for line in lines)
	return (f"item(FEAT_TRAINS, {train.key}, {IDS[train.key]}) {{\n\tproperty {{\n{body}\t}}\n"
		"\tgraphics {\n" + "".join(f"\t\t{line}\n" for line in graphics) + "\t}\n}\n")


def pnml(trains: list[Train]) -> str:
	labels = list(dict.fromkeys(label for train in trains for label in train.capacities))
	shifts = "".join(f"\t{NML_PRICES[base]}: {shift};\n" for base, shift in SHIFTS.items())
	out = [
		"// Generated by tools/trains.py from tools/vehiclesets/figures.py and the cut art. Rerun it, never edit this file.",
		f"cargotable {{ {', '.join(labels)} }}\n",
		"railtypetable { RAIL, ELRL, MGLV }\n",
		figures.badge_table("rail", [train.figure for train in trains]),
		"// Electrified track is the one rail sold, so it takes plain rail's cost and the money table's rail prices hold.",
		f'item(FEAT_RAILTYPES, electrified_rail) {{\n\tproperty {{\n\t\tlabel: "ELRL";\n\t\tconstruction_cost: {PLAIN_RAIL_COST};\n'
		f"\t\tmaintenance_cost: {PLAIN_RAIL_COST};\n\t}}\n}}\n",
		"// Hides every base game train and wagon, IDs 0 to 115, in every climate.",
		"disable_item(FEAT_TRAINS);\n",
		"// Shifts that only this set's trains see, since a set's base cost changes stay with the features it defines.",
		f"basecost {{\n{shifts}}}\n",
	]
	out.append(locomotive_attach(trains))
	art = views()
	written = set()
	for train in trains:
		if train.engine and train.engine.fixed:
			names = [f"{train.engine.art}_front", f"{train.engine.art}_back", *train.engine.fixed.middle_looks]
		elif train.engine:
			names = [f"{train.engine.art}_front", f"{train.engine.art}_back"] if train.engine.unit else [train.engine.art]
		else:
			assert train.wagon
			names = list(dict.fromkeys(train.wagon.looks.values()))
		for look in names:
			if look not in written:
				written.add(look)
				out.append(look_graphics(look, art[look]))
	for train in trains:
		if train.engine and train.engine.unit:
			out.append(unit_switches(train, art))
		if train.engine and train.engine.fixed:
			out.append(fixed_switches(train, art))
		if train.wagon:
			out.append(looks_switch(train))
		if needs_capacity_callback(train):
			out.append(per_cargo_switch(train, "capacity", lambda _train, units, _label: units))
		if needs_loading_switch(train):
			out.append(per_cargo_switch(train, "loading", loading_speed))
		out.append(item(train))
	return "\n".join(part for part in out if part)


def lang(trains: list[Train]) -> str:
	lines = [
		"##grflangid 0x01",
		"# Generated by tools/trains.py. Rerun it, never edit this file.",
		"STR_GRF_NAME                :openttd-alive trains",
		"STR_GRF_DESC                :Trains for the openttd-alive people mod, loaded beside the openttd-alive industries: two"
		" locomotives, a multiple unit, the ICE 3 in 4-car sets, the Shanghai Transrapid, seven wagons, a coach and a mail coach, each sold from the first day of"
		" any game and never retired, and the L0 maglev, sold from 2030. The BR 67 and Flirt stay, unsold, for games that bought them."
		"{}Art from 2cc Trains In NML by the 2cc Trains In NML team, the livestock wagon from OpenGFX+ Trains. GPL v2.",
	]
	lines += [f"STR_{train.key.upper():<28}:{train.name}" for train in trains]
	return "\n".join(lines) + "\n"


def main() -> None:
	trains = roster()
	assert {train.key for train in trains} == set(IDS), "IDS must name every item"
	assert {train.key for train in trains if train.engine and train.engine.fixed} == set(PART_IDS), "PART_IDS must name every fixed train"
	PNML.parent.mkdir(exist_ok=True)
	LANG.parent.mkdir(exist_ok=True)
	PNML.write_text(pnml(trains))
	LANG.write_text(lang(trains))
	for train in trains:
		price = in_game(train.price_base, train.cost_factor)
		running = in_game(train.running_base, train.running_factor) * RUNNING_YEAR
		loads = ", ".join(f"{label} {units}" for label, units in train.capacities.items())
		print(f"{train.name:36} £{price:>8,.0f} (figures £{train.priced.price:,.0f})  running £{running:>7,.0f}"
			f" (figures £{train.priced.running:,.0f}{figures.fuel_note('rail', train.figure)})  {loads}")


if __name__ == "__main__":
	main()
