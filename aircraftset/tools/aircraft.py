# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Writes the aircraft set's src/aircraft.pnml and lang/english.lng (DESIGN.md Vehicle set).

Loads, speeds, prices, running costs, working lives and which planes need a city airport come from
tools/vehiclesets/figures.py, sprites, offsets and ranges from art/aircraft/sprites.json (cut by cut_aircraft.py from World
Airliners Set), acceleration and sounds from World Airliners Set, cargo units and refits from the road vehicle set's
generator, which reads them from the industry set, and base prices from jgrpp's pricebase.h. `make` in aircraftset/ runs it when any of them changes.
"""
import json
import math
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
SET = HERE.parent
ROOT = SET.parent
sys.path[:0] = [str(ROOT / "tools" / "vehiclesets"), str(ROOT / "tools" / "industrysets"), str(ROOT / "vehicleset" / "tools")]

import figures  # noqa: E402
import road_vehicles as road  # noqa: E402

ART = ROOT / "art" / "aircraft"
SHEET = "../art/aircraft/aircraft_sprites.png"
PNML = SET / "src" / "aircraft.pnml"
LANG = SET / "lang" / "english.lng"

# The set's own base cost shifts, so a factor steps a plane's price by £2,083 and its running by about £230 a year.
SHIFTS = {"BuildVehicleAircraft": -2, "RunningAircraft": -1}
NML_PRICES = {"BuildVehicleAircraft": "PR_BUILD_VEHICLE_AIRCRAFT", "RunningAircraft": "PR_RUNNING_AIRCRAFT"}
RUNNING_YEAR = figures.YEAR_TICKS / (road.DAYS_IN_YEAR * road.DAY_TICKS)
MAX_FACTOR_PROPERTY = 255
MAX_CAPACITY_PROPERTY = 255
MAX_CALLBACK = 0x7FFF
MAX_LOADING_SPEED = 255
# EngineMiscFlag::NoDefaultCargoMultiplier, which NML 0.9.0 has no name for. Without it the engine scales a plane's capacity
# against passengers' multiplier. With it the engine asks the capacity callback for every cargo and steps loading by each
# cargo's multiplier.
NO_DEFAULT_MULTIPLIER = 5
ACCELERATION = 27  # WAS's for every plane
# WAS's pictures by the aircraft's movement state in TTDPatch's numbering (var 0xE2, MapAircraftMovementState): climbing after
# take-off, cruising, descending and braking on the runway. Every other state, the holding pattern too, draws the ground row.
FLIGHT_STATES = {15: "climbing", 18: "flight", 21: "landing", 22: "touchdown"}
GROUND_STATE = "grounded"
# WAS's running cost by flight phase (plane_RC), percent of the plane's factor by var 0xE2 state: leaving the runway, the in and
# out ways and waiting to take off, take-off and climb, the holding pattern (16, the game never reports 17, 19 or 20), cruising
# (18), landing. Every other state, at or taxiing to a terminal or the hangar, runs at PARKED_PERCENT. The purchase list shows
# the full factor.
HOLDING_PERCENT = 91
RUNNING_PHASES = {range(8, 13): 50, range(13, 16): 100, range(16, 18): HOLDING_PERCENT, range(18, 19): 88,
	range(19, 21): HOLDING_PERCENT, range(21, 23): 95}
PARKED_PERCENT = 37
# A freighter carries anything processed (user, 2026-10-22): every cargo a box body or a reefer takes, mail, the tank and
# flatbed cargos but fuel, oil and wood, and livestock. Never bulk, fuel, oil or wood. Capacity is by mass for every cargo.
FREIGHT = (*road.BOX, *road.REEFER, "MAIL", "CHEM", "RUBR", "MILK", "GLAS", "STEL", "LVST")
NEVER_FLOWN = {"PETR", "OIL_", "WOOD", *road.TIPPER}
# The mail an airliner carries in its hold beside its passengers, in tonnes: WAS's mail capacity, 5, 11, 18 and 34 of its
# 250 kg bags (DESIGN.md Vehicle set, Slice 5).
HOLD_T = {"ATR 42-300": 1.25, "Embraer 190": 2.75, "Airbus A320-200": 4.5, "Airbus A330-300": 8.5}
HOLD_CARGO = "MAIL"


def price_step(base: str) -> float:
	"""A factor's step in pounds: the price at medium costs, or the running a year the purchase list shows at day length 28."""
	step = road.base_price(base) / 256 * 2.0 ** SHIFTS[base]
	return step * RUNNING_YEAR if base.startswith("Running") else step


def in_game(base: str, factor: int) -> float:
	"""What the game charges for a factor, pounds a year of 365 days for running. AIEngine reports it rounded down."""
	return road.base_price(base) * factor / 2.0 ** (8 - SHIFTS[base])


@dataclass(frozen=True)
class Airframe:
	"""What a plane takes from its WAS model: its art, its take-off sound and whether it carries freight."""

	art: str
	sound: str
	freighter: bool = False


# WAS's sounds: the ATRs' own turboprop recordings, the jets the base game's take-off.
TURBOPROP = "turboprop"
AIRFRAMES = {
	"ATR 42-300": Airframe("atr42", TURBOPROP),
	"Embraer 190": Airframe("e190", "SOUND_TAKEOFF_JET"),
	"Airbus A320-200": Airframe("a320", "SOUND_TAKEOFF_JET"),
	"Airbus A330-300": Airframe("a330", "SOUND_TAKEOFF_JET_BIG"),
	"ATR 42-300F": Airframe("atr42f", TURBOPROP, True),
	"Boeing 747-400 BCF": Airframe("b747bcf", "SOUND_TAKEOFF_JET_BIG", True),
}


@dataclass
class Plane:
	"""A purchase entry: the figure it is built from, its airframe and what it carries of each refit."""

	key: str
	name: str
	figure: figures.Figure
	airframe: Airframe
	capacities: dict[str, int]  # game units by refit label, the default first
	hold: dict[str, int]  # what an airliner carries beside its passengers, game units by label

	@property
	def cargo(self) -> str:
		return next(iter(self.capacities))

	@property
	def mail(self) -> int:
		return self.hold.get(HOLD_CARGO, 0)

	@property
	def priced(self) -> figures.Priced:
		return figures.priced("air", self.figure)

	@property
	def cost_factor(self) -> int:
		return road.factor(self.priced.price, price_step("BuildVehicleAircraft"), self.name, MAX_CALLBACK)

	@property
	def running(self) -> float:
		"""A year of running less the fuel the game charges by distance."""
		return figures.set_running("air", self.figure)

	@property
	def running_factor(self) -> int:
		return road.factor(self.running, price_step("RunningAircraft"), self.name, MAX_CALLBACK)


def roster() -> list[Plane]:
	out = []
	for figure in figures.AIR:
		airframe = AIRFRAMES[figure.name]
		hold = {}
		if airframe.freighter:
			labels = road.default_first(FREIGHT, figure.cargo)
			assert not NEVER_FLOWN & set(labels), figure.name
			caps = {label: road.light_capacity(label, figure.tonnes * 1000, 0) for label in labels}
		else:
			caps = {figure.cargo: road.game_units(figure)}
			hold = {HOLD_CARGO: road.light_capacity(HOLD_CARGO, HOLD_T[figure.name] * 1000, 0)}
		out.append(Plane(airframe.art, figure.name, figure, airframe, road.checked(figure, caps), hold))
	return out


# Item IDs, kept for saves. They start past the base game's 41 aircraft, which the set disables.
IDS = {key: 48 + n for n, key in enumerate(AIRFRAMES[name].art for name in AIRFRAMES)}


def views() -> dict[str, dict]:
	return json.loads((ART / "sprites.json").read_text())


def spriteset(name: str, rows: list[list[int]]) -> str:
	body = "\n".join(f"\t[{x}, {y}, {w}, {h}, {xrel}, {yrel}, ANIM]" for x, y, w, h, xrel, yrel in rows)
	return f'spriteset({name}, "{SHEET}") {{\n{body}\n}}\n'


def phase_factor(factor: int, percent: int) -> int:
	return factor * percent // 100


def phase_factors(factor: int) -> set[int]:
	"""Every running cost factor a plane of this full factor charges in some flight phase."""
	return {phase_factor(factor, percent) for percent in (*RUNNING_PHASES.values(), PARKED_PERCENT)}


def running_switch(plane: Plane) -> str:
	cases = "".join(f"\t{states.start}..{states.stop - 1}: return {phase_factor(plane.running_factor, percent)};\n"
		for states, percent in RUNNING_PHASES.items())
	parked = phase_factor(plane.running_factor, PARKED_PERCENT)
	return f"switch(FEAT_AIRCRAFT, SELF, {plane.key}_running, var[0xE2, 0, 0xFF]) {{\n{cases}\treturn {parked};\n}}\n"


def flight_state_switch(key: str) -> str:
	cases = "".join(f"\t{state}: {key}_{name};\n" for state, name in FLIGHT_STATES.items())
	return f"switch(FEAT_AIRCRAFT, SELF, {key}_set, var[0xE2, 0, 0xFF]) {{\n{cases}\t{key}_{GROUND_STATE};\n}}\n"


def loading_speed(units: int, label: str) -> int:
	"""Loading steps of the cargo's multiplier, so a full load takes figures.LOAD_SLICES slices."""
	return min(math.ceil(units / figures.LOAD_SLICES / road.CARGOS[label].multiplier), MAX_LOADING_SPEED)


def hold_loading_speed(units: int) -> int:
	"""Bags a slice for an airliner's hold, which the engine loads raw, never stepped by the cargo's multiplier."""
	return min(math.ceil(units / figures.LOAD_SLICES), MAX_LOADING_SPEED)


def per_cargo_switch(plane: Plane, what: str, value: Callable[[int, str], int],
		hold_value: Callable[[int], int] | None = None) -> str:
	"""A switch on the cargo in hand, defaulting to the plane's main cargo. It covers the hold's cargo too when @p hold_value
	is given."""
	cases = "".join(f"\t{label}: return {value(units, label)};\n" for label, units in list(plane.capacities.items())[1:])
	if hold_value:
		cases += "".join(f"\t{label}: return {hold_value(units)};\n" for label, units in plane.hold.items())
	return (f"switch(FEAT_AIRCRAFT, SELF, {plane.key}_{what}, cargo_type_in_veh) {{\n{cases}"
		f"\treturn {value(plane.capacities[plane.cargo], plane.cargo)};\n}}\n")


def needs_loading_switch(plane: Plane) -> bool:
	# Without the switch the engine loads a hold at a quarter of the main cargo's speed, over 100 slices.
	return bool(plane.hold) or len({loading_speed(units, label) for label, units in plane.capacities.items()}) > 1


def turboprop_sounds() -> str:
	"""WAS's turboprop recordings at take-off and touchdown, the base game's sounds otherwise."""
	return ("switch(FEAT_AIRCRAFT, SELF, turboprop_sound, extra_callback_info1) {\n"
		'\tSOUND_EVENT_START: sound("../art/aircraft/av_turbogo.wav");\n'
		'\tSOUND_EVENT_TOUCHDOWN: sound("../art/aircraft/av_landturbo.wav");\n'
		"\treturn CB_FAILED;\n}\n")


def item(plane: Plane) -> str:
	figure = plane.figure
	turboprop = plane.airframe.sound == TURBOPROP
	lines = [
		f"name: string(STR_{plane.key.upper()});",
		"climates_available: ALL_CLIMATES;",
		"introduction_date: date(0, 1, 1);",
		"model_life: VEHICLE_NEVER_EXPIRES;",
		f"vehicle_life: {round(figure.real.life.years)};",
		"reliability_decay: 0;",
		"sprite_id: SPRITE_ID_NEW_AIRCRAFT;",
		f"aircraft_type: {'AIRCRAFT_TYPE_LARGE' if figure.city_airport else 'AIRCRAFT_TYPE_SMALL'};",
		f"speed: {figure.speed} km/h;",
		f"acceleration: {ACCELERATION};",
		f"range: {views()[plane.key]['range']};",
		f"cost_factor: {min(plane.cost_factor, MAX_FACTOR_PROPERTY)};",
		f"running_cost_factor: {min(plane.running_factor, MAX_FACTOR_PROPERTY)};",
		"refit_cost: 0;",
		"refittable_cargo_classes: bitmask();",
		"non_refittable_cargo_classes: bitmask();",
		f"cargo_allow_refit: [{', '.join(plane.capacities)}];",
		f"passenger_capacity: {plane.capacities[plane.cargo]};",
		f"mail_capacity: {min(plane.mail, MAX_CAPACITY_PROPERTY)};",
		f"loading_speed: {loading_speed(plane.capacities[plane.cargo], plane.cargo)};",
		f"cargo_age_period: {road.CARGO_AGE_PERIOD};",
		f"misc_flags: bitmask(AIRCRAFT_FLAG_2CC, {NO_DEFAULT_MULTIPLIER});",
		f"sound_effect: {'SOUND_TAKEOFF_PROPELLER' if turboprop else plane.airframe.sound};",
	]
	if figure.burn:
		lines.append(figures.item_badges("air", figure))
	graphics_lines = [f"default: {plane.key}_set;", f"purchase: {plane.key}_purchase;", f"passenger_capacity: {plane.key}_capacity;"]
	if turboprop:
		graphics_lines.append("sound_effect: turboprop_sound;")
	if plane.cost_factor > MAX_FACTOR_PROPERTY:
		graphics_lines.append(f"cost_factor: return {plane.cost_factor};")
	# Callback 36 takes a factor past the byte property, and the purchase list has no flight phase.
	graphics_lines += [f"running_cost_factor: {plane.key}_running;", f"purchase_running_cost_factor: return {plane.running_factor};"]
	if needs_loading_switch(plane):
		graphics_lines.append(f"loading_speed: {plane.key}_loading;")
	if plane.mail > MAX_CAPACITY_PROPERTY:
		# The engine reads the hold raw, in bags, whatever the multiplier flag, through callback 36 past the byte property.
		graphics_lines += [f"mail_capacity: return {plane.mail};", f"purchase_mail_capacity: return {plane.mail};"]
	body = "".join(f"\t\t{line}\n" for line in lines)
	return (f"item(FEAT_AIRCRAFT, {plane.key}, {IDS[plane.key]}) {{\n\tproperty {{\n{body}\t}}\n"
		"\tgraphics {\n" + "".join(f"\t\t{line}\n" for line in graphics_lines) + "\t}\n}\n")


def pnml(planes: list[Plane]) -> str:
	# A plane has no default cargo property, so a freighter carries the first of its refits in this table: goods first.
	defaults = [plane.cargo for plane in planes if plane.airframe.freighter]
	assert len(set(defaults)) <= 1, "freighters sharing refits share the first of them, so one default cargo"
	labels = list(dict.fromkeys([*defaults, *(label for plane in planes for label in (*plane.capacities, *plane.hold))]))
	shifts = "".join(f"\t{NML_PRICES[base]}: {shift};\n" for base, shift in SHIFTS.items())
	out = [
		"// Generated by tools/aircraft.py from tools/vehiclesets/figures.py and the cut art. Rerun it, never edit this file.",
		f"cargotable {{ {', '.join(labels)} }}\n",
		figures.badge_table("air", [plane.figure for plane in planes]),
		"// Hides every base game aircraft, IDs 0 to 40, in every climate.",
		"disable_item(FEAT_AIRCRAFT);\n",
		"// Shifts that only this set's aircraft see, since a set's base cost changes stay with the features it defines.",
		f"basecost {{\n{shifts}}}\n",
		turboprop_sounds(),
	]
	art = views()
	for plane in planes:
		look = art[plane.key]
		assert set(look["states"]) == {*FLIGHT_STATES.values(), GROUND_STATE}, plane.key
		for name, rows in look["states"].items():
			out.append(spriteset(f"{plane.key}_{name}", rows))
		out.append(flight_state_switch(plane.key))
		out.append(spriteset(f"{plane.key}_purchase", [look["purchase"]]))
		out.append(per_cargo_switch(plane, "capacity", lambda units, label: units))
		out.append(running_switch(plane))
		if needs_loading_switch(plane):
			out.append(per_cargo_switch(plane, "loading", loading_speed, hold_loading_speed))
		out.append(item(plane))
	return "\n".join(out)


def lang(planes: list[Plane]) -> str:
	lines = [
		"##grflangid 0x01",
		"# Generated by tools/aircraft.py. Rerun it, never edit this file.",
		"STR_GRF_NAME                :openttd-alive aircraft",
		f"STR_GRF_DESC                :Aircraft for the openttd-alive people mod, loaded beside the openttd-alive industries: {len(planes)}"
		" airliners and freighters, each sold from the first day of any game and never retired.{}Art and sounds from World"
		" Airliners Set by the WAS team, most original graphics by PikkaBird. GPL v3.",
	]
	lines += [f"STR_{plane.key.upper():<28}:{plane.name}" for plane in planes]
	return "\n".join(lines) + "\n"


def main() -> None:
	planes = roster()
	assert {plane.key for plane in planes} == set(IDS), "IDS must name every item"
	PNML.parent.mkdir(exist_ok=True)
	LANG.parent.mkdir(exist_ok=True)
	PNML.write_text(pnml(planes))
	LANG.write_text(lang(planes))
	for plane in planes:
		price = in_game("BuildVehicleAircraft", plane.cost_factor)
		running = in_game("RunningAircraft", plane.running_factor) * RUNNING_YEAR
		loads = ", ".join(f"{label} {units}" for label, units in plane.capacities.items())
		loads += "".join(f", hold {label} {units}" for label, units in plane.hold.items())
		print(f"{plane.name:20} £{price:>10,.0f} (figures £{plane.priced.price:,.0f})  running £{running:>8,.0f}"
			f" (figures £{plane.priced.running:,.0f}{figures.fuel_note('air', plane.figure)})  {loads}")


if __name__ == "__main__":
	main()
