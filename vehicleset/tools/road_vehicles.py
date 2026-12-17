# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Writes the road vehicle set's src/road_vehicles.pnml, lang/english.lng and build/purchase.png (DESIGN.md Vehicle set).

Loads, speeds, prices, running costs and working lives come from tools/vehiclesets/figures.py, lengths from the art's
vehicles.LENGTHS, sprites and offsets from each art folder's sprites.json, cargo units from the industry set's
cargos.pnml and base prices from jgrpp's pricebase.h. `make` in vehicleset/ runs it when any of them changes.
"""
import json
import math
import re
import sys
from dataclasses import dataclass, field, replace
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
SET = HERE.parent
ROOT = SET.parent
sys.path[:0] = [str(ROOT / "tools" / "vehiclesets"), str(ROOT / "tools" / "industrysets"), str(ROOT / "tools" / "roadset")]

import figures  # noqa: E402
from front_reach import reach_badge  # noqa: E402
from vehicles import LENGTHS, TRACTOR  # noqa: E402

ART = ROOT / "art"
PNML = SET / "src" / "road_vehicles.pnml"
LANG = SET / "lang" / "english.lng"
PURCHASE = SET / "build" / "purchase.png"
CARGO_PNML = ROOT / "industryset" / "src" / "cargos.pnml"
PRICEBASE = ROOT / "jgrpp" / "src" / "table" / "pricebase.h"

DIRECTIONS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
# Screen pixels a turn view moves forward per eighth of shortening. The engine draws a shortened part's turn views back by
# half its shortening (RoadVehicle::UpdateDeltaXY), and the cut moved them forward for the length the art was drawn at.
TURN_SHIFT = {"N": (0, -2), "E": (4, 0), "S": (0, 2), "W": (-4, 0)}
LIST_VIEW = 6  # W, the view the purchase and vehicle lists draw
LIST_PART_PX = 32  # ROADVEHINFO_DEFAULT_VEHICLE_WIDTH, a full length part's step in the vehicle list
COMPANY_RAMP = range(198, 206)
GREY_RAMP = range(4, 12)  # where recolour sprite 789, palette_1cc(COLOUR_GREY), maps the company ramp
DAYS_IN_YEAR = 365
DAY_TICKS = 74
CARGO_AGE_PERIOD = 185 * 28  # the base game's 185 ticks, 28 times slower (user, 2026-10-19)
LIGHT_KG = figures.LIGHT_T * 1000
# The capacity property is a byte, so a bigger load comes from the capacity callback alone.
MAX_CAPACITY_PROPERTY = 255


@dataclass(frozen=True)
class GameCargo:
	"""A cargo as the game counts it: what one unit weighs, and holds when liquid."""

	label: str
	kg: float
	litres: float = 0
	multiplier: int = 1


def game_cargos() -> dict[str, GameCargo]:
	"""Each label's unit from the industry set: a x10 cargo counts 100 kg, 100 L or a bag of mail, a x1 cargo a tonne,
	1,000 L or an item of its weight. Passengers count seats at the base game's x4 multiplier, which the industry set keeps."""
	text = CARGO_PNML.read_text()
	out = {"PASS": GameCargo("PASS", 0, 0, 4)}
	for label in ("COAL", "OIL_", "WOOD", "IORE", "STEL"):
		out[label] = GameCargo(label, 1000, 1000 if label == "OIL_" else 0)
	for label, body in re.findall(r"item\(FEAT_CARGOS, cargo_(\w{4}), \d+\) \{\n\tproperty \{\n(.*?)\n\t\}", text, re.S):
		multiplier = int(re.search(r"capacity_multiplier: (\d+)", body)[1])
		weight = re.search(r"weight: ([\d.]+)", body)
		out[label] = GameCargo(label, (float(weight[1]) if weight else 1) * 1000 / multiplier, 0, multiplier)
	for label, units, multiplier, weight in re.findall(r"^CARGO\((\w{4}), \d+, (TTD_STR_\w+), (\d+), ([\d.]+),", text, re.M):
		litres = 1000 / int(multiplier) if units == "TTD_STR_LITERS" else 0
		out[label] = GameCargo(label, float(weight) * 1000 / int(multiplier), litres, int(multiplier))
	assert out["MAIL"].kg == figures.MAIL_BAG_KG, out["MAIL"]
	return out


CARGOS = game_cargos()


def base_price(name: str) -> int:
	"""A base price at medium costs, from pricebase.h's line for it."""
	return int(re.search(rf"PriceBaseSpec\((\d+), [^\n]*// Price::{name}\n", PRICEBASE.read_text())[1])


# A factor's step in pounds: the price at medium costs, and the running a year of figures.YEAR_TICKS, which the purchase
# list shows at day length 28 with running costs counted per calendar year.
PRICE_STEP = base_price("BuildVehicleRoad") / 256
RUNNING_STEP = base_price("RunningRoadveh") / 256 * figures.YEAR_TICKS / (DAYS_IN_YEAR * DAY_TICKS)


def factor(pounds: float, step: float, what: str, most: int = 255) -> int:
	value = round(pounds / step)
	assert 0 < value <= most, f"{what} £{pounds:,.0f} needs factor {value}"
	return value


@dataclass(frozen=True)
class Art:
	"""A part's drawn views: its art folder, its row in sprites.json and the length the cut placed it for."""

	folder: str
	vehicle: str

	@property
	def drawn(self) -> int:
		return LENGTHS.get(self.vehicle, 8)

	def views(self) -> list[list[int]]:
		return json.loads((ART / self.folder / "sprites.json").read_text())[self.vehicle]

	@property
	def sheet_file(self) -> Path:
		"""The cut sheet, which an option folder such as big_bus/modern names after its last part."""
		return ART / self.folder / f"{Path(self.folder).name}_sprites.png"

	@property
	def sheet(self) -> str:
		return f"../art/{self.folder}/{self.sheet_file.name}"


@dataclass
class Part:
	"""One articulated part: its own item, length, cargos and capacity in each, the art it draws or none."""

	key: str
	length: int
	capacities: dict[str, int]  # game units by refit label, the default first
	art: Art | None = None
	tare_t: float = 0
	grey: bool = False
	tram: bool = False

	@property
	def cargo(self) -> str:
		return next(iter(self.capacities))


@dataclass
class Vehicle:
	"""A purchase entry: the figure it is built from and its parts, front first."""

	key: str
	name: str
	figure: figures.Figure
	parts: list[Part]
	power_hp: int
	sound: str
	purchase: list[Art] = field(default_factory=list)  # the list picture of a semi or a tram of several cars, front first
	mode: str = "road"  # the figures mode it is priced in
	sold: bool = True


# Refit cargos by body kind, the default first: what the shortlists' jobs name, widened to every cargo of that kind so
# each industry chain has a vehicle (a default unless the user objects, 2026-10-20).
BOX = ("GOOD", "CLTH", "FURN", "TEXT", "WOOL", "FICR", "PLAS")
TANK = ("PETR", "OIL_", "CHEM", "RUBR")
TIPPER = ("GRAI", "BEAN", "SLOP", "COAL", "IORE", "SAND")
FLAT = ("GLAS", "WOOD", "STEL")
FOODS = {"bread": ("BRED",), "dairy": ("DAIR",), "protein": ("MEAT", "EGGS", "BUGS", "FISH"), "vegetables": ("VEG_",)}
REEFER = ("VEG_", "BRED", "DAIR", "MEAT", "EGGS", "BUGS", "FISH", "MEDS")


def default_first(cargos: tuple[str, ...], default: str) -> tuple[str, ...]:
	return (default, *(c for c in cargos if c != default))


def game_units(figure: figures.Figure) -> int:
	"""The figure's load in game units of its cargo."""
	if figure.cargo == "FOOD":
		return round(figure.load * 10)
	cargo = CARGOS[figure.cargo]
	if figure.cargo == "PASS":
		return round(figure.load)
	if cargo.litres:
		return round(figure.load / cargo.litres)
	return round(figure.tonnes * 1000 / cargo.kg)


def light_capacity(label: str, kg: float, litres: float) -> int:
	"""What a rigid body carries of a cargo: its payload, a tank no more than its litres."""
	cargo = CARGOS[label]
	amount = kg / cargo.kg
	if cargo.litres and litres:
		amount = min(amount, litres / cargo.litres)
	return math.floor(amount + 1e-9)


def semi_capacity(label: str, trailer: figures.Trailer) -> int:
	"""What a trailer carries of a cargo at the semi's gross weight, stepped as figures.semi_load steps: whole tonnes, a
	tank's litres in 500s and no more than it holds."""
	cargo = CARGOS[label]
	payload_kg = (figures.SEMI_GROSS_T - figures.TRACTOR_TARE_T - trailer.tare) * 1000
	if cargo.litres and trailer.litres:
		litres = min(trailer.litres, payload_kg / cargo.kg * cargo.litres // 500 * 500)
		return math.floor(litres / cargo.litres + 1e-9)
	tonne_units = 1000 / cargo.kg
	return math.floor(payload_kg // 1000 * tonne_units + 1e-9)


def capacities(labels: tuple[str, ...], capacity) -> dict[str, int]:
	return {label: capacity(label) for label in labels}


def checked(figure: figures.Figure, caps: dict[str, int]) -> dict[str, int]:
	"""The capacities, once the default cargo's equals the figure's load."""
	default = next(iter(caps))
	assert default == figure.cargo and caps[default] == game_units(figure), (figure.name, caps, game_units(figure))
	return caps


# Empty weight of each class, estimates where figures.py has none: a 9-10.5 m midibus 9.5 t, an Enviro400 MMC 12 t, a
# Tourismo 13 t, a Transit Custom 1.8 t, a MAN TGL 4.5 t of its 7.5 t gross. Power is the class's top engine, so a loaded
# vehicle gets back to its motorway speed within about 6 tiles of a turn on the realistic model (user, 2026-10-29): a
# Citaro K 300 hp, a Volvo B8L 350 hp, a Setra TopClass 510 hp, a Transit Custom 170 hp, a MAN TGL 12.250 250 hp, a
# Volvo FH16 750 hp.
BUS_HP, BUS_T = 300, 9.5
DECKER_HP, DECKER_T = 350, 12
# A 12 m battery bus: 2 x 125 kW at its ZF AVE 130 axle, an eCitaro's 13.44 t empty (Daimler's eCitaro facts). The
# axle's 335 hp rounds to 340, since the game holds a road vehicle's power in 10 hp steps.
E_BUS_HP, E_BUS_T = 340, 13.44
COACH_HP, COACH_T = 510, 13
VAN_HP, VAN_T = 170, 1.8
LIGHT_HP, LIGHT_TARE_T = 250, 4.5
TRACTOR_HP = 750

LIGHT_ART = {
	"Grocery truck": Art("light_boxes", "food_truck"),
	"Box truck": Art("light_boxes", "box_truck"),
	"Fuel tanker": Art("light_tanks", "fuel_truck"),
	"Milk tanker": Art("light_tanks", "milk_truck"),
	"Livestock truck": Art("light_stock", "stock_truck"),
	"Tipper": Art("light_stock", "tipper_truck"),
	"Flatbed": Art("light_open", "flat_truck"),
}
LIGHT_REFITS = {"Box truck": BOX, "Fuel tanker": TANK, "Milk tanker": ("MILK",), "Livestock truck": ("LVST",), "Tipper": TIPPER,
	"Flatbed": FLAT}
LIGHT_LITRES = {"Fuel tanker": figures.FUEL_LIGHT_L, "Milk tanker": figures.MILK_LIGHT_L}
TRAILER_ART = {
	"curtainsider": Art("semi_boxes", "box_trailer"),
	"reefer": Art("semi_boxes", "reefer_trailer"),
	"multi-temperature reefer": Art("semi_boxes", "reefer_trailer"),  # real ones look alike (DESIGN.md Vehicle set, Known)
	"fuel tank": Art("semi_bulk", "tank_trailer"),
	"milk tank": Art("semi_bulk", "tank_trailer"),  # in plain steel grey
	"tipper": Art("semi_bulk", "tipper_trailer"),
	"flatbed": Art("semi_bulk", "flat_trailer"),
}
TRAILER_REFITS = {"curtainsider": BOX, "reefer": REEFER, "fuel tank": TANK, "milk tank": ("MILK",), "tipper": TIPPER, "flatbed": FLAT}
TRACTOR_ART = Art("semi_boxes", TRACTOR)
# The drawing agent's picks, the default unless the user objects (DESIGN.md Big bus and coach art options). Another option
# swaps in by its folder: big_bus/two_tone or glazed, coach/touring or white. The white coach's cut leaves 3 company
# colour pixels in its white body.
BIG_BUS_ART = Art("big_bus/modern", "big_bus")
COACH_ART = Art("coach/panoramic", "coach")
E_BUS_ART = Art("electric_bus/battery", "electric_bus")
# The set's own names, since figures.py names the Road Hog models they were scouted from.
BUSES = {figures.BIG_BUS: ("Big bus", BIG_BUS_ART, DECKER_HP, DECKER_T), figures.ELECTRIC_BUS: ("Electric bus", E_BUS_ART, E_BUS_HP, E_BUS_T),
	figures.ROAD_COACH: ("Coach", COACH_ART, COACH_HP, COACH_T)}


def slug(text: str) -> str:
	return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def food_parts(key: str, figure: figures.Figure, length: int, art: Art, tare_t: float, hidden: str = "", tram: bool = False) -> list[Part]:
	"""The four foods in parts by use a head: the drawn part carries bread, three hidden parts of one eighth each the rest.
	Hidden parts are keyed from @p hidden, else from @p key, so every car of a tram set shares them."""
	split = figures.grocery_split(round(figure.load * 10))
	assert sum(split.values()) == game_units(figure)
	parts = []
	for n, (food, units) in enumerate(split.items()):
		caps = {label: units for label in FOODS[food]}
		if n == 0:
			parts.append(Part(key, length - (len(split) - 1), caps, art, tare_t, tram=tram))
		else:
			parts.append(Part(f"{hidden or key}_{food}", 1, caps, tram=tram))
	return parts


def light_vehicle(figure: figures.Figure) -> Vehicle:
	art = LIGHT_ART[figure.name]
	key = slug(figure.name)
	if figure.cargo == "FOOD":
		parts = food_parts(key, figure, art.drawn, art, LIGHT_TARE_T)
	else:
		labels = default_first(LIGHT_REFITS[figure.name], figure.cargo)
		litres = LIGHT_LITRES.get(figure.name, 0)
		caps = checked(figure, capacities(labels, lambda label: light_capacity(label, LIGHT_KG, litres)))
		parts = [Part(key, art.drawn, caps, art, LIGHT_TARE_T)]
	return Vehicle(key, figure.name, figure, parts, LIGHT_HP, "SOUND_DEPARTURE_MODERN_BUS")


def semi_vehicle(figure: figures.Figure) -> Vehicle:
	trailer = figure.trailer
	assert trailer
	art = TRAILER_ART[trailer.kind]
	name = f"{trailer.kind[0].upper()}{trailer.kind[1:]} semi"
	key = slug(name)
	tractor = Part(key, TRACTOR_ART.drawn, {}, TRACTOR_ART, figures.TRACTOR_TARE_T)
	if figure.cargo == "FOOD":
		trailer_parts = food_parts(f"{key}_trailer", figure, art.drawn, art, trailer.tare)
	else:
		labels = default_first(TRAILER_REFITS[trailer.kind], figure.cargo)
		caps = checked(figure, capacities(labels, lambda label: semi_capacity(label, trailer)))
		trailer_parts = [Part(f"{key}_trailer", art.drawn, caps, art, trailer.tare, grey=trailer.kind == "milk tank")]
	return Vehicle(key, name, figure, [tractor, *trailer_parts], TRACTOR_HP, "SOUND_DEPARTURE_MODERN_BUS", [TRACTOR_ART, art])


# Road Hog rings a bell on its passenger trams and sparks on the rest.
PASSENGER_TRAM_SOUND, TRAM_SOUND = "SOUND_LEVEL_CROSSING", "SOUND_POWER_STATION"  # NML 0.9.0's name for the spark
# Road Hog's power and empty weight: the Twinhills' two cars, the Singing River, and a freight car as half the Colbiggan's two.
PASSENGER_TRAM_HP, PASSENGER_TRAM_CAR_T = 1200, 18.9
MAIL_TRAM_HP, MAIL_TRAM_T = 600, 21.6
FREIGHT_CAR_HP, FREIGHT_CAR_T = 360, 19.8
TRAM_ART = {
	"Passenger tram": Art("trams", "passenger_tram"),
	"Mail tram": Art("trams", "mail_tram"),
	"Grocery tram": Art("trams", "grocery_tram"),
	"Box tram": Art("trams", "box_tram"),
	"Tanker tram": Art("trams", "tanker_tram"),
	"Milk tram": Art("trams", "milk_tram"),
	"Hopper tram": Art("trams", "hopper_tram"),
	"Flatbed tram": Art("trams", "flatbed_tram"),
	"Livestock tram": Art("trams", "livestock_tram"),
}
# A freight car carries its light truck's load and refits as its light truck does.
TRAM_REFITS = {"Box tram": BOX, "Tanker tram": TANK, "Milk tram": ("MILK",), "Hopper tram": TIPPER, "Flatbed tram": FLAT,
	"Livestock tram": ("LVST",)}
TRAM_LITRES = {"Tanker tram": figures.FUEL_LIGHT_L, "Milk tram": figures.MILK_LIGHT_L}
TRAM_SET_SIZES = range(1, 5)


def tram_kind(figure: figures.Figure) -> str:
	return figure.job_title.split(",")[0]


def freight_car(car: figures.Figure, key: str) -> list[Part]:
	"""One freight car's parts: a grocery car's drawn part and its three hidden ones, else one drawn part."""
	kind = tram_kind(car)
	art = TRAM_ART[kind]
	if car.cargo == "FOOD":
		return food_parts(key, car, art.drawn, art, FREIGHT_CAR_T, hidden=slug(kind), tram=True)
	labels = default_first(TRAM_REFITS[kind], car.cargo)
	litres = TRAM_LITRES.get(kind, 0)
	caps = checked(car, capacities(labels, lambda label: light_capacity(label, LIGHT_KG, litres)))
	return [Part(key, art.drawn, caps, art, FREIGHT_CAR_T, tram=True)]


def tram_set_vehicle(car: figures.Figure, cars: int) -> Vehicle:
	"""A freight tram of @p cars behind one driver, sold as its own purchase entry: a front car, then cars all sharing one item."""
	kind = tram_kind(car)
	key = f"{slug(kind)}_{cars}"
	parts = freight_car(car, key)
	for _ in range(cars - 1):
		parts += freight_car(car, f"{slug(kind)}_car")
	figure = figures.tram_set(car, cars)
	assert sum(part.capacities[part.cargo] for part in parts) == game_units(figure), (key, parts)
	name = f"{kind}, {cars} car{'s' if cars > 1 else ''}"
	purchase = [TRAM_ART[kind]] * cars if cars > 1 else []
	return Vehicle(key, name, figure, parts, FREIGHT_CAR_HP * cars, TRAM_SOUND, purchase, "tram")


def passenger_tram_vehicle(figure: figures.Figure, key: str, name: str, cars: int) -> Vehicle:
	"""Twinhills cars behind one driver: a front item of its own, then cars all sharing the 2-car tram's second car."""
	art = TRAM_ART["Passenger tram"]
	seats = game_units(figure) // cars
	parts = [Part(part_key, art.drawn, {"PASS": seats}, art, PASSENGER_TRAM_CAR_T, tram=True)
		for part_key in [key] + ["passenger_tram_car"] * (cars - 1)]
	assert seats * cars == game_units(figure), (key, seats)
	return Vehicle(key, name, figure, parts, PASSENGER_TRAM_HP * cars // 2, PASSENGER_TRAM_SOUND, [art] * cars, "tram")


def tram_roster() -> list[Vehicle]:
	out = [
		passenger_tram_vehicle(figures.PASSENGER_TRAM_FIGURE, "passenger_tram", "Passenger tram", 2),
		passenger_tram_vehicle(figures.PASSENGER_TRAM_PAIR, "passenger_tram_4", figures.PASSENGER_TRAM_PAIR.job_title, 4),
	]
	mail = next(f for f in figures.TRAM if f.cargo == "MAIL")
	art = TRAM_ART["Mail tram"]
	caps = checked(mail, {"MAIL": game_units(mail), "MEDS": light_capacity("MEDS", figures.TRAM_T * 1000, 0)})
	out.append(Vehicle("mail_tram", "Mail tram", mail, [Part("mail_tram", art.drawn, caps, art, MAIL_TRAM_T, tram=True)], MAIL_TRAM_HP,
		TRAM_SOUND, mode="tram"))
	out += [tram_set_vehicle(car, cars) for car in figures.FREIGHT_TRAMS for cars in TRAM_SET_SIZES]
	return out


def roster() -> list[Vehicle]:
	out = []
	for figure in figures.ROAD:
		if figure in BUSES:
			name, art, hp, tare_t = BUSES[figure]
			key = slug(name)
			caps = checked(figure, {"PASS": game_units(figure)})
			out.append(Vehicle(key, name, figure, [Part(key, art.drawn, caps, art, tare_t)], hp, "SOUND_DEPARTURE_MODERN_BUS"))
		elif figure is figures.PARCEL_VAN:
			art = Art("light_vans", "parcel_van")
			caps = checked(figure, {"MAIL": game_units(figure), "MEDS": light_capacity("MEDS", figures.VAN_T * 1000, 0)})
			out.append(Vehicle("parcel_van", figure.name, figure, [Part("parcel_van", art.drawn, caps, art, VAN_T)], VAN_HP,
				"SOUND_DEPARTURE_MODERN_BUS"))
		elif figure.trailer:
			out.append(semi_vehicle(figure))
		else:
			out.append(light_vehicle(figure))
	return out + tram_roster()


def retired() -> list[Vehicle]:
	"""Items no longer sold, kept so the saves that run them load: the city bus, whose job the big bus does (DESIGN.md
	Vehicle set)."""
	figure = figures.CITY_BUS
	caps = checked(figure, {"PASS": game_units(figure)})
	part = Part("city_bus", 8, caps, Art("vehicle_test", "bus"), BUS_T)
	return [Vehicle("city_bus", figure.name, figure, [part], BUS_HP, "SOUND_DEPARTURE_MODERN_BUS", sold=False)]


# The game's own crew van, never sold (DESIGN.md Drivers and company vans). The parcel van's art stands in until its own cut
# is done, which changes only this line.
CREW_VAN_ART = Art("light_vans", "parcel_van")


def crew_van() -> Vehicle:
	"""The van the game drives drivers to work in, which jgrpp builds by this set's GRF ID and the item's ID. It carries no
	cargo, since its riders are peeps, never packets."""
	# The game runs its vans free, fuel too, so it carries no burn.
	figure = replace(figures.PARCEL_VAN, burn=None)
	part = Part("crew_van", CREW_VAN_ART.drawn, {"PASS": 0}, CREW_VAN_ART, VAN_T)
	return Vehicle("crew_van", "Crew minibus", figure, [part], VAN_HP, "SOUND_DEPARTURE_MODERN_BUS", sold=False)


@dataclass(frozen=True)
class PrivateCar:
	"""A resident's car the game drives on its own (docs/design/private-cars.md)."""

	key: str
	name: str
	folder: str
	power_hp: int
	weight_t: float


# The game picks a car by its item ID, so the order is the one IDS gives them (PRIVATE_CAR_ITEMS in jgrpp's peep_car.cpp).
PRIVATE_CARS = (
	PrivateCar("city_car", "Small city car", "town", 70, 1.0),
	PrivateCar("hatchback", "Hatchback", "family", 110, 1.3),
	PrivateCar("saloon", "Saloon", "town", 150, 1.5),
	PrivateCar("estate", "Estate car", "family", 150, 1.5),
	PrivateCar("suv", "SUV", "family", 150, 1.6),
)


def private_car(car: PrivateCar) -> Vehicle:
	"""A car the game drives for the peep who owns it, found by this set's GRF ID and the item's ID. It carries no cargo
	and no burn, since no company pays for it."""
	figure = replace(figures.PARCEL_VAN, burn=None)
	art = Art(f"private_cars/{car.folder}", car.key)
	part = Part(car.key, art.drawn, {"PASS": 0}, art, car.weight_t)
	return Vehicle(car.key, car.name, figure, [part], car.power_hp, "SOUND_DEPARTURE_MODERN_BUS", sold=False)


# The buy list's classic sort, by purpose: city buses, the coach, trucks from small to large, then passenger, mail and
# freight trams. Light trucks, semis and freight trams share one cargo order.
LIST_ORDER = (
	"big_bus", "electric_bus",
	"coach",
	"parcel_van", "box_truck", "grocery_truck", "fuel_tanker", "milk_tanker", "livestock_truck", "tipper", "flatbed",
	"curtainsider_semi", "reefer_semi", "multi_temperature_reefer_semi", "fuel_tank_semi", "milk_tank_semi", "tipper_semi",
	"flatbed_semi",
	"passenger_tram", "passenger_tram_4", "mail_tram",
	*(f"{kind}_tram_{cars}" for kind in ("box", "grocery", "tanker", "milk", "livestock", "hopper", "flatbed")
		for cars in TRAM_SET_SIZES),
)


# Item IDs, kept for saves: a purchase entry and its parts keep theirs whatever the roster order.
IDS = {
	"city_bus": 0, "parcel_van": 1, "grocery_truck": 2, "box_truck": 3, "fuel_tanker": 4, "milk_tanker": 5, "livestock_truck": 6,
	"tipper": 7, "flatbed": 8, "curtainsider_semi": 9, "reefer_semi": 10, "multi_temperature_reefer_semi": 11, "fuel_tank_semi": 12,
	"milk_tank_semi": 13, "tipper_semi": 14, "flatbed_semi": 15, "big_bus": 16, "coach": 17, "crew_van": 18, "electric_bus": 19,
	"grocery_truck_dairy": 100, "grocery_truck_protein": 101, "grocery_truck_vegetables": 102,
	"curtainsider_semi_trailer": 110, "reefer_semi_trailer": 111, "multi_temperature_reefer_semi_trailer": 112,
	"multi_temperature_reefer_semi_trailer_dairy": 113, "multi_temperature_reefer_semi_trailer_protein": 114,
	"multi_temperature_reefer_semi_trailer_vegetables": 115, "fuel_tank_semi_trailer": 116, "milk_tank_semi_trailer": 117,
	"tipper_semi_trailer": 118, "flatbed_semi_trailer": 119,
	"passenger_tram": 20, "mail_tram": 21,
	"grocery_tram_1": 22, "grocery_tram_2": 23, "grocery_tram_3": 24, "grocery_tram_4": 25,
	"box_tram_1": 26, "box_tram_2": 27, "box_tram_3": 28, "box_tram_4": 29,
	"tanker_tram_1": 30, "tanker_tram_2": 31, "tanker_tram_3": 32, "tanker_tram_4": 33,
	"milk_tram_1": 34, "milk_tram_2": 35, "milk_tram_3": 36, "milk_tram_4": 37,
	"hopper_tram_1": 38, "hopper_tram_2": 39, "hopper_tram_3": 40, "hopper_tram_4": 41,
	"flatbed_tram_1": 42, "flatbed_tram_2": 43, "flatbed_tram_3": 44, "flatbed_tram_4": 45,
	"livestock_tram_1": 46, "livestock_tram_2": 47, "livestock_tram_3": 48, "livestock_tram_4": 49,
	"passenger_tram_4": 50,
	"city_car": 51, "hatchback": 52, "saloon": 53, "estate": 54, "suv": 55,
	"passenger_tram_car": 120, "grocery_tram_car": 121, "grocery_tram_dairy": 122, "grocery_tram_protein": 123,
	"grocery_tram_vegetables": 124, "box_tram_car": 125, "tanker_tram_car": 126, "milk_tram_car": 127, "hopper_tram_car": 128,
	"flatbed_tram_car": 129, "livestock_tram_car": 130,
}


def ratio_capacity(units: int, default: str, label: str) -> int:
	"""The capacity the engine gives a refit without the capacity callback, scaling by the cargos' multipliers."""
	scaled = units * CARGOS[label].multiplier
	return (scaled + CARGOS[default].multiplier // 2) // CARGOS[default].multiplier


def needs_callback(part: Part) -> bool:
	"""Whether a refit's mass or volume differs from what the multipliers alone would give, as a 1 t van's mail bags."""
	if not part.capacities:
		return False
	units = part.capacities[part.cargo]
	if units > MAX_CAPACITY_PROPERTY:
		return True
	return any(ratio_capacity(units, part.cargo, label) != caps for label, caps in part.capacities.items())


def turn_shifted(art: Art, units: int) -> list[list[int]]:
	"""The art's views with its turn views moved forward by that many eighths, back for a negative count."""
	views = []
	for direction, (x, y, w, h, xrel, yrel) in zip(DIRECTIONS, art.views()):
		dx, dy = TURN_SHIFT.get(direction, (0, 0))
		views.append([x, y, w, h, xrel + units * dx, yrel + units * dy])
	return views


def world_views(art: Art, length: int) -> list[list[int]]:
	"""The art's views on the map for a part shorter than drawn, its turn views moved forward by the extra half shortening."""
	return turn_shifted(art, (8 - length) // 2 - (8 - art.drawn) // 2)


def map_views(part: Part) -> list[list[int]]:
	"""The views the part draws on the map."""
	assert part.art
	return part.art.views() if part.length == part.art.drawn else world_views(part.art, part.length)


def gui_views(art: Art) -> list[list[int]]:
	"""The art's views in windows, which draw a part with no turn view shift, so the cut's own forward move comes off.
	A part's front then sits where its slot in the list starts, as on a straight road."""
	return turn_shifted(art, -((8 - art.drawn) // 2))


def spriteset(name: str, sheet: str, views: list[list[int]]) -> str:
	rows = "\n".join(f"\t[{x}, {y}, {w}, {h}, {xrel}, {yrel}]" for x, y, w, h, xrel, yrel in views)
	return f'spriteset({name}, "{sheet}") {{\n{rows}\n}}\n'


def list_picture(arts: list[Art], greys: list[bool]) -> tuple[Image.Image, int, int]:
	"""A semi's or a tram set's list view, its parts placed as DrawRoadVehImage places them, a grey part's company colours greyed.

	Returns:
		The picture and its x and y offset."""
	placed = []
	px = 0
	for art, grey in zip(arts, greys):
		x, y, w, h, xrel, yrel = gui_views(art)[LIST_VIEW]
		pixels = Image.open(art.sheet_file).crop((x, y, x + w, y + h)).tobytes()
		if grey:
			pixels = pixels.translate(bytes(GREY_RAMP[i - COMPANY_RAMP.start] if i in COMPANY_RAMP else i for i in range(256)))
		placed.append((Image.frombytes("P", (w, h), pixels), px + xrel, yrel))
		px += LIST_PART_PX * art.drawn // 8
	left = min(x for _, x, _ in placed)
	top = min(y for _, _, y in placed)
	right = max(x + view.width for view, x, _ in placed)
	bottom = max(y + view.height for view, _, y in placed)
	picture = Image.new("P", (right - left, bottom - top), 0)
	for view, x, y in placed:
		mask = Image.frombytes("L", view.size, bytes(255 if index else 0 for index in view.tobytes()))
		picture.paste(view, (x - left, y - top), mask)
	return picture, left, top


# The purchase list's image column reaches at most 98 pixels right of a picture's origin (InitBlocksizeForVehicles), so a
# longer picture starts further left, which widens the column on that side instead.
LIST_EXTEND_PX = 98


def purchase_sheet(vehicles: list[Vehicle]) -> dict[str, list[int]]:
	"""Each list picture of a semi or a tram of several cars side by side in one sheet, with its place there. Only a semi's
	trailer can be grey."""
	pictures = {v.key: list_picture(v.purchase, [False] * (len(v.purchase) - 1) + [v.parts[-1].grey]) for v in vehicles if v.purchase}
	width = sum(picture.width + 10 for picture, _, _ in pictures.values()) + 10
	height = max(picture.height for picture, _, _ in pictures.values()) + 20
	sheet = Image.new("P", (width, height), 0)
	palette = Image.open(TRACTOR_ART.sheet_file).getpalette()
	sheet.putpalette(palette)
	places = {}
	x = 10
	for key, (picture, xrel, yrel) in pictures.items():
		sheet.paste(picture, (x, 10))
		assert picture.width <= 2 * LIST_EXTEND_PX, f"{key}'s list picture is wider than the column can reach"
		xrel_fitted = min(xrel, LIST_EXTEND_PX - picture.width)
		places[key] = [x, 10, picture.width, picture.height, xrel_fitted, yrel]
		x += picture.width + 10
	PURCHASE.parent.mkdir(exist_ok=True)
	sheet.save(PURCHASE, transparency=0)
	return places


# Properties are bytes, so a dearer or heavier vehicle's front returns its value from a callback, which carries 15 bits.
MAX_FACTOR_PROPERTY = 255
MAX_CALLBACK = 0x7FFF
MAX_WEIGHT_PROPERTY_T = 63.75  # a byte of quarter tonnes


def cost_factor(vehicle: Vehicle) -> int:
	"""The price factor: a tram costs up to £249,000 where a byte's factors reach £42,500."""
	priced = figures.priced(vehicle.mode, vehicle.figure)
	return factor(priced.price, PRICE_STEP, vehicle.name, MAX_CALLBACK)


def empty_weight(vehicle: Vehicle) -> float:
	"""The whole vehicle's empty weight, which the front carries since the engine weighs no articulated part."""
	return sum(p.tare_t for p in vehicle.parts)


def front_badges(vehicle: Vehicle) -> list[str]:
	"""The badges the game reads from @p vehicle's front item: the figure's, and its drawn front reach, which lit arms
	hold it by (tools/roadset/front_reach.py)."""
	art = vehicle.parts[0].art
	reach = [reach_badge(art.folder, art.vehicle, art.drawn)] if art else []
	return figures.figure_badges(vehicle.mode, vehicle.figure) + reach


def item(vehicle: Vehicle, part: Part, front: bool) -> str:
	"""An item's properties and graphics. The front carries the whole vehicle's empty weight, since the purchase list
	shows only the front's."""
	figure = vehicle.figure
	lines = [f"\t\tname: string(STR_{vehicle.key.upper()});"]
	lines.append(f"\t\tclimates_available: {'ALL_CLIMATES' if front and vehicle.sold else 'NO_CLIMATE'};")
	lines += [
		"\t\tintroduction_date: date(0, 1, 1);",
		"\t\tmodel_life: VEHICLE_NEVER_EXPIRES;",
		f"\t\tvehicle_life: {round(figure.real.life.years)};",
		"\t\treliability_decay: 0;",
		"\t\trefittable_cargo_classes: bitmask();",
		"\t\tnon_refittable_cargo_classes: bitmask();",
		f"\t\tcargo_allow_refit: [{', '.join(part.capacities)}];",
		f"\t\tdefault_cargo_type: {part.cargo if part.capacities else vehicle.parts[1].cargo};",
		f"\t\tcargo_capacity: {min(part.capacities[part.cargo], MAX_CAPACITY_PROPERTY) if part.capacities else 0};",
		f"\t\tloading_speed: {loading_speed(part.capacities[part.cargo]) if part.capacities else 0};",
		f"\t\tcargo_age_period: {CARGO_AGE_PERIOD};",
		f"\t\tlength: {part.length};",
		f"\t\tweight: {min(empty_weight(vehicle), MAX_WEIGHT_PROPERTY_T) if front else 0} ton;",
		"\t\trunning_cost_base: RUNNING_COST_ROADVEH;",
		"\t\tvisual_effect: VISUAL_EFFECT_DISABLE;",
		"\t\tsprite_id: SPRITE_ID_NEW_ROADVEH;",
	]
	if part.tram:
		lines.append("\t\tmisc_flags: bitmask(ROADVEH_FLAG_TRAM, ROADVEH_FLAG_2CC);")
	if front:
		running = figures.set_running(vehicle.mode, figure)
		lines += [
			f"\t\tcost_factor: {min(cost_factor(vehicle), MAX_FACTOR_PROPERTY)};",
			f"\t\trunning_cost_factor: {factor(running, RUNNING_STEP, vehicle.name)};",
			f"\t\tspeed: {figure.speed} km/h;",
			f"\t\tpower: {vehicle.power_hp} hp;",
			f"\t\tsound_effect: {vehicle.sound};",
		]
		labels = ", ".join(f'"{label}"' for label in front_badges(vehicle))
		if labels:
			lines.append(f"\t\tbadges: [{labels}];")
	else:
		lines += ["\t\tcost_factor: 0;", "\t\trunning_cost_factor: 0;", f"\t\tspeed: {figure.speed} km/h;"]
	graphics = []
	if front and len(vehicle.parts) > 1:
		graphics.append(f"\t\tarticulated_part: {vehicle.key}_parts;")
	if front and cost_factor(vehicle) > MAX_FACTOR_PROPERTY:
		graphics.append(f"\t\tcost_factor: return {cost_factor(vehicle)};")
	if front and empty_weight(vehicle) > MAX_WEIGHT_PROPERTY_T:
		graphics.append(f"\t\tweight: return {round(empty_weight(vehicle) * 4)};  // quarter tonnes")
	if needs_callback(part):
		graphics.append(f"\t\tcargo_capacity: {part.key}_capacity;")
	if needs_loading_switch(part):
		graphics.append(f"\t\tloading_speed: {part.key}_loading;")
	if part.grey:
		graphics.append("\t\tcolour_mapping: palette_1cc(COLOUR_GREY);")
	if front and vehicle.purchase:
		graphics.append(f"\t\tpurchase: {vehicle.key}_purchase;")
	graphics.append(f"\t\tdefault: {sprites_name(part) + '_draw' if part.art else sprites_name(part)};")
	body = "\n".join(lines)
	return (f"item(FEAT_ROADVEHS, {part.key}, {IDS[part.key]}) {{\n\tproperty {{\n{body}\n\t}}\n"
		f"\tgraphics {{\n" + "\n".join(graphics) + "\n\t}\n}\n")


def sprites_name(part: Part) -> str:
	if part.art is None:
		return "hidden_set"
	if part.length == part.art.drawn:
		return f"{part.art.vehicle}_set"
	return f"{part.art.vehicle}_{part.length}_set"


def draw_switch(part: Part) -> str:
	"""Map sprites on the map, the window sprites everywhere else: the low byte of extra_callback_info1 is the engine's
	image type there, 0 on the map."""
	assert part.art
	name = sprites_name(part)
	return (f"switch(FEAT_ROADVEHS, SELF, {name}_draw, extra_callback_info1 & 0xFF) {{\n\t0: {name};\n"
		f"\t{part.art.vehicle}_gui_set;\n}}\n")


def loading_speed(units: int) -> int:
	"""Units a loading slice moves, so a full load takes figures.LOAD_SLICES slices."""
	return math.ceil(units / figures.LOAD_SLICES)


def needs_loading_switch(part: Part) -> bool:
	return len({loading_speed(units) for units in part.capacities.values()}) > 1


def loading_switch(part: Part) -> str:
	cases = "".join(f"\t{label}: return {loading_speed(units)};\n" for label, units in list(part.capacities.items())[1:])
	return (f"switch(FEAT_ROADVEHS, SELF, {part.key}_loading, cargo_type_in_veh) {{\n{cases}"
		f"\treturn {loading_speed(part.capacities[part.cargo])};\n}}\n")


def capacity_switch(part: Part) -> str:
	cases = "".join(f"\t{label}: return {units};\n" for label, units in list(part.capacities.items())[1:])
	return (f"switch(FEAT_ROADVEHS, SELF, {part.key}_capacity, cargo_type_in_veh) {{\n{cases}"
		f"\treturn {part.capacities[part.cargo]};\n}}\n")


def parts_switch(vehicle: Vehicle) -> str:
	cases = "".join(f"\t{n}: return {part.key};\n" for n, part in enumerate(vehicle.parts[1:], 1))
	return (f"switch(FEAT_ROADVEHS, SELF, {vehicle.key}_parts, extra_callback_info1) {{\n{cases}"
		"\treturn CB_RESULT_NO_MORE_ARTICULATED_PARTS;\n}\n")


def badge_table(vehicles: list[Vehicle]) -> str:
	"""The set's badgetable, which nmlc needs before an item names one. The badges stay unnamed, so the game shows no
	badge filter for them."""
	labels = list(dict.fromkeys(f'"{label}"' for vehicle in vehicles for label in front_badges(vehicle)))
	return f"badgetable {{ {', '.join(labels)} }}\n"


def pnml(vehicles: list[Vehicle], purchase: dict[str, list[int]]) -> str:
	labels = list(dict.fromkeys(label for v in vehicles for part in v.parts for label in part.capacities))
	out = [
		"// Generated by tools/road_vehicles.py from tools/vehiclesets/figures.py and the cut art. Rerun it, never edit this file.",
		f"cargotable {{ {', '.join(labels)} }}\n",
		badge_table(vehicles),
		"// Hides every base game road vehicle, IDs 0 to 87. It comes before our items, since those from 0 up must set their climates after it.",
		"disable_item(FEAT_ROADVEHS);\n",
		"// Hidden parts carry a food each and draw nothing, from a clear pixel of a sheet.",
		spriteset("hidden_set", TRACTOR_ART.sheet, [[0, 0, 1, 1, 0, 0]] * 8),
	]
	written = set()
	for vehicle in vehicles:
		for part in vehicle.parts:
			name = sprites_name(part)
			if part.art is None or name in written:
				continue
			written.add(name)
			gui = f"{part.art.vehicle}_gui_set"
			if gui not in written:
				written.add(gui)
				out.append(spriteset(gui, part.art.sheet, gui_views(part.art)))
			out.append(spriteset(name, part.art.sheet, map_views(part)))
			out.append(draw_switch(part))
	for key, place in purchase.items():
		out.append(spriteset(f"{key}_purchase", "build/purchase.png", [place]))
	# A tram set's cars after the front, and their hidden parts, are items every set of that kind shares, written once.
	seen: dict[str, Part] = {}
	fronts = {vehicle.parts[0].key for vehicle in vehicles}
	for vehicle in vehicles:
		assert vehicle.parts[0].key not in seen, f"{vehicle.key}'s front is another vehicle's item"
		for part in vehicle.parts[1:]:
			assert part.key not in fronts, f"{vehicle.key}'s part {part.key} is a front"
			assert seen.get(part.key, part) == part, f"{vehicle.key}'s part {part.key} differs from the item it shares"
		shared = list({part.key: part for part in vehicle.parts if part.key not in seen}.values())
		seen.update((part.key, part) for part in shared)
		for part in shared:
			if needs_callback(part):
				out.append(capacity_switch(part))
			if needs_loading_switch(part):
				out.append(loading_switch(part))
		for part in shared[1:]:
			out.append(item(vehicle, part, False))
		if len(vehicle.parts) > 1:
			out.append(parts_switch(vehicle))
		out.append(item(vehicle, vehicle.parts[0], True))
	assert sorted(LIST_ORDER) == sorted(v.parts[0].key for v in vehicles if v.sold), "LIST_ORDER must name every sold front once"
	out.append(f"sort(FEAT_ROADVEHS, [{', '.join(LIST_ORDER)}]);\n")
	return "\n".join(out)


def lang(vehicles: list[Vehicle]) -> str:
	lines = [
		"##grflangid 0x01",
		"# Generated by tools/road_vehicles.py. Rerun it, never edit this file.",
		"STR_GRF_NAME                :openttd-alive road vehicles",
		"STR_GRF_DESC                :Road vehicles for the openttd-alive people mod, loaded beside the openttd-alive industries:"
		" a big bus, a coach, a parcel van, seven light trucks, seven semis, a passenger tram of 2 or 4 cars, a mail tram and seven freight trams"
		" sold in sets of 1 to 4 cars, each sold from the first day of any game and never retired.{}Art drawn for this set,"
		" the trams' from Road Hog by andythenorth and others. GPL v2.",
	]
	lines += [f"STR_{v.key.upper():<28}:{v.name}" for v in vehicles]
	return "\n".join(lines) + "\n"


def loads_by_cargo(vehicle: Vehicle) -> dict[str, int]:
	"""What a new vehicle carries in each default cargo, summed over its parts."""
	loads: dict[str, int] = {}
	for part in vehicle.parts:
		if part.capacities:
			loads[part.cargo] = loads.get(part.cargo, 0) + part.capacities[part.cargo]
	return loads


def main() -> None:
	vehicles = retired() + roster() + [crew_van()] + [private_car(car) for car in PRIVATE_CARS]
	assert {part.key for v in vehicles for part in v.parts} == set(IDS), "IDS must name every item"
	purchase = purchase_sheet(vehicles)
	PNML.write_text(pnml(vehicles, purchase))
	LANG.write_text(lang(vehicles))
	for vehicle in vehicles:
		priced = figures.priced(vehicle.mode, vehicle.figure)
		cost = cost_factor(vehicle)
		running = factor(figures.set_running(vehicle.mode, vehicle.figure), RUNNING_STEP, vehicle.name)
		loads = ", ".join(f"{label} {units}" for label, units in loads_by_cargo(vehicle).items())
		print(f"{vehicle.name:32} £{cost * PRICE_STEP:>8,.0f} (figures £{priced.price:,.0f})  running £{running * RUNNING_STEP:>7,.0f}"
			f" (figures £{priced.running:,.0f}{figures.fuel_note(vehicle.mode, vehicle.figure)})  {sum(p.length for p in vehicle.parts)}/8  {loads}")


if __name__ == "__main__":
	main()
