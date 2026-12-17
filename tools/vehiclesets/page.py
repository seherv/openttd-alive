# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Builds the vehicle set scouting page from what scout.py kept: every candidate's picture and stats, grouped by mode
and job, marked against the money table's vehicles.

Run `uv run page.py <work dir>` after `scout.py run`, `shots` and `years` for every set in scout.py's SET_LIST. The
page goes to <work dir>/vehicle_scouting.html, pictures inlined.
"""
import base64
import html
import io
import json
import math
import sys
from collections import Counter, defaultdict
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

from PIL import Image

import figures
import sprites
from scout import SCOUT_YEAR, SET_LIST, VehicleSet, last_logged_year
from scout import SETS as SET_BY_KEY
from shortlists import (FRIDGE_ENGINE, FRIDGE_NOTE, FRIDGE_TRAINS, GEMINI, MODE_SHORTLISTS, SHORTLIST, SHORTLIST_SUMMARY, Drawn,
	ModeJob, ModeShortlist, Option)

HERE = Path(__file__).parent


MODES = [("rail", "Trains"), ("road", "Road vehicles"), ("tram", "Trams"), ("ship", "Ships"), ("air", "Aircraft")]
KINDS = ["box", "fridge box", "tanker", "fridge tanker", "hopper", "flatbed", "livestock"]
# One letter a kind, in a fixed slot each, so the refit column stays one line and lines up down a table.
KIND_LETTERS = {"box": "B", "fridge box": "R", "tanker": "T", "fridge tanker": "M", "hopper": "H", "flatbed": "F", "livestock": "L"}
# The industry set's cargos and the other climates' base cargos, by the kind of vehicle that carries them.
KIND_OF_CARGO = {
	"GOOD": "box", "BRED": "box", "CLTH": "box", "FURN": "box", "TEXT": "box", "WOOL": "box", "FICR": "box", "PAPR": "box",
	"MEAT": "fridge box", "DAIR": "fridge box", "EGGS": "fridge box", "BUGS": "fridge box", "FISH": "fridge box",
	"VEG_": "fridge box", "MEDS": "fridge box", "FOOD": "fridge box", "FRUT": "fridge box",
	"OIL_": "tanker", "PETR": "tanker", "CHEM": "tanker", "RUBR": "tanker", "PLAS": "tanker", "WATR": "tanker",
	"MILK": "fridge tanker",
	"COAL": "hopper", "IORE": "hopper", "SAND": "hopper", "GRAI": "hopper", "BEAN": "hopper", "SLOP": "hopper", "MAIZ": "hopper",
	"CORE": "hopper", "WHEA": "hopper",
	"WOOD": "flatbed", "STEL": "flatbed", "GLAS": "flatbed",
	"LVST": "livestock",
}
# A name tells a kind better than a default cargo: 2cc's flat wagons start on goods, its boxcars on livestock.
NAME_KINDS = [
	("other", ("armoured",)),
	("fridge tanker", ("milk tank", "edibles tank")),
	("fridge box", ("refrigerat", "reefer", "fridge", "insulated", "chiller", "ice box", "food van", "food truck")),
	("tanker", ("tank",)),
	("livestock", ("livestock", "cattle", "sheep")),
	("flatbed", ("flat", "logging", "log tug", "timber", "lumber", "centerbeam", "car transporter", "foundry hauler")),
	("hopper", ("hopper", "silo", "gondola", "open wagon", "dump", "tipper", "ore ", "bulk")),
	("box", ("box", "van", "container", "covered", "courier", "goods", "parcel")),
]
FOOD_CARGOS = {"BRED", "MEAT", "DAIR", "EGGS", "BUGS", "FISH", "VEG_", "MILK", "FOOD"}
FOOD_KINDS = {"box", "fridge box", "fridge tanker", "general"}  # road vehicles that can stand for the food van
# The industry set counts these in 100 kg or 100 L units (DESIGN.md Demand model, Units).
TENTHS = {"BEAN", "BUGS", "MILK", "EGGS", "VEG_", "FISH", "BRED", "DAIR", "MEAT", "PETR", "CLTH", "FURN", "MEDS", "GOOD", "LVST", "GRAI", "SLOP"}
LITRES = {"MILK", "PETR", "OIL_", "CHEM", "RUBR", "WATR"}
BAGS = {"MAIL", "GOLD", "DIAM", "VALU"}
CRATES = {"GOOD", "CLTH", "FURN", "MEDS"}
# Seat bands per mode, the upper bound of each band but the last.
SEAT_BANDS = {"road": (24, 35, 60), "tram": (24, 35, 60), "ship": (50, 150, 400), "air": (50, 150, 300)}
GENERAL_KINDS = 4  # a vehicle that refits to this many kinds with no kind in its name carries general freight
# The money table's vehicles (DESIGN.md Money): bus seats, the smallest food vehicle and the wagon, as ranges.
BUS_SEATS = (25, 35)
FOOD_VAN = (2.0, 5.0)  # tonnes, or thousands of litres
WAGON = (20.0, 30.0)
ZOOM = 2  # the page's default, a viewer can switch to 3
PIXELS_PER_SIXTEENTH = 4  # a road vehicle's side view at 1x, so a half tile one draws 32 pixels


@dataclass
class Vehicle:
	set_key: str
	mode: str
	engine: int
	name: str
	year: int
	first: int  # first year it could be bought with models expiring, else its design year
	until: int | None  # last year it could be bought, None while still sold in the scouting year
	never_sold: bool  # never buildable in a game with models expiring
	price: int
	running: int  # a calendar year at day length 28, as the money table counts
	speed: int
	power: int
	weight: int
	cargo: str
	capacity: int
	wagon: bool
	parts: int
	length: int  # sixteenths of a tile
	track: str
	refits: dict[str, int]
	plane: int  # the script API's plane type, -1 for other modes
	max_distance: int  # an aircraft's range squared in tiles, 0 for unlimited
	group: str = ""
	kind: str = ""
	kinds: list[str] = field(default_factory=list)
	fit: str = ""  # fits, near or empty
	fit_note: str = ""
	picture: Image.Image | None = None
	picture_top: int = 0
	shown_with: str = ""  # the wagon a locomotive's picture adds

	@property
	def info(self) -> VehicleSet:
		return SET_BY_KEY[self.set_key]


def build_amount(label: str, units: int) -> tuple[float, str]:
	"""What units of a cargo hold in the build with the industry set."""
	if label == "PASS":
		return units, "seats"
	if label in BAGS:
		return units, "bags"
	tenth = label in TENTHS
	if label in LITRES:
		return units * (100 if tenth else 1000), "L"
	if label == "WOOL":
		return units / 2, "t"
	return (units / 10 if tenth else units), "t"


def design_amount(label: str, units: int) -> tuple[float, str]:
	"""What units of a cargo hold in the base game's units, which a vehicle set sizes its vehicles in."""
	if label == "PASS":
		return units, "seats"
	if label in BAGS:
		return units, "bags"
	if label in LITRES:
		return units * 1000, "L"
	if label in CRATES:
		return units, "crates"
	if label == "LVST":
		return units, "head"
	return units, "t"


def in_build(v: Vehicle, label: str, units: int) -> tuple[float, str]:
	"""What the vehicle holds of a cargo in its game: the build's, or the other climates' base game without the industry set's cargos."""
	return design_amount(label, units) if v.info.climate_extra else build_amount(label, units)


def design_load(v: Vehicle) -> tuple[float, str]:
	"""The vehicle's size as its set means it. A set's own number is its load of its default cargo in base game units,
	whatever the multipliers make of it and of the cargos it refits to. The build scales the base game's own vehicles."""
	return build_amount(v.cargo, v.capacity) if v.info.original else design_amount(v.cargo, v.capacity)


def shrinks_here(v: Vehicle) -> bool:
	"""Whether another set's vehicle holds a tenth of its design load in our build, since the industry set counts its
	default cargo in 100 kg or 100 L units."""
	return not v.info.original and not v.info.climate_extra and v.cargo in TENTHS


def format_amount(value: float, unit: str) -> str:
	if unit == "t":
		return f"{value:,.1f}".removesuffix(".0") + " t"
	return f"{value:,.0f} {unit}"


def tonnes(value: float, unit: str) -> float | None:
	"""A freight load in tonnes, or thousands of litres, for the table's ranges. A set's crate or head counts as a
	tonne, since sets size vans by the number and the build gives the base game's 25 head Livestock Van 25 t."""
	if unit in ("t", "crates", "head"):
		return value
	if unit == "L":
		return value / 1000
	return None


def log_fields(path: Path, tag: str) -> list[list[str]]:
	marker = f"VEHSCOUT {tag}|"
	return [line.split("VEHSCOUT ", 1)[1].split("|") for line in path.read_text(errors="replace").splitlines() if marker in line]


def purchase_figures(path: Path) -> dict[int, tuple[int, int, int]]:
	"""Cost, running a money year and speed by engine, as `peeps_money engines` prints them. Names may hold commas, so
	the fields count from the last intro field."""
	found: dict[int, tuple[int, int, int]] = {}
	for line in path.read_text(errors="replace").splitlines():
		if not line.startswith("engine,"):
			continue
		parts = line.split(",")
		intro = max(index for index, field in enumerate(parts) if field.startswith("intro "))
		cost = int(parts[intro + 1].removeprefix("cost "))
		running = int(parts[intro + 3].split()[0])
		speed = int(parts[intro + 5].split()[1])
		found[int(parts[1])] = (cost, running, speed)
	return found


def availability(path: Path) -> dict[int, tuple[int, int | None]]:
	"""First and last year each engine could be bought, the last None while it still could in the scouting year. An
	engine missing from the log was never sold with models expiring."""
	last = last_logged_year(path.read_text(errors="replace"))
	if last is None or last < SCOUT_YEAR - 1:
		raise SystemExit(f"{path} logs years up to {last}, short of {SCOUT_YEAR - 1}, so rerun scout.py years")
	sold: dict[int, tuple[int, int | None]] = {}
	for f in log_fields(path, "avail"):
		year, engine, what = int(f[1]), int(f[2]), f[3]
		first = sold[engine][0] if engine in sold else year
		sold[engine] = (first, None if what == "on" else year)
	return sold


def load_set(work: Path, info: VehicleSet) -> list[Vehicle]:
	"""Every vehicle the scout AI built in the set's game, with its picture cut from its depot's screenshot."""
	run_dir = work / info.key
	log = run_dir / "run.log"
	if not log.is_file():
		raise SystemExit(f"no {log}, run scout.py run, years and shots for {info.key}")
	tram_types = {int(f[1]) for f in log_fields(log, "roadtype") if f[2] == "tram"}
	rail_names = {int(f[1]): f[2].removesuffix(" construction") for f in log_fields(log, "railtype")}
	road_names = {int(f[1]): f[3] for f in log_fields(log, "roadtype")}
	figures = purchase_figures(run_dir / "engines.txt")
	years_log = work / f"{info.key}_years/run.log"
	sold = availability(years_log)
	vehicles: list[Vehicle] = []
	shots: dict[tuple[str, int], list[tuple[int, int, Vehicle]]] = defaultdict(list)
	listed: list[tuple[int, Vehicle]] = []  # road vehicles by unit number, the list's order
	for f in log_fields(log, "engine"):
		if f[21] != "built":
			continue
		road_type = int(f[17])
		mode = ["rail", "road", "ship", "air"][int(f[2])]
		if mode == "road" and road_type in tram_types:
			mode = "tram"
		engine = int(f[1])
		refits: dict[str, int] = {}
		for item in filter(None, f[29].split(",")):
			label, capacity = item.split(":")
			refits[label] = int(capacity)
		cost, running, speed = figures[engine]
		track = rail_names.get(int(f[16]), "") if mode == "rail" else road_names.get(road_type, "") if mode in ("road", "tram") else ""
		vehicle = Vehicle(
			set_key=info.key, mode=mode, engine=engine, name=f[3].strip(), year=int(f[4]), first=sold.get(engine, (int(f[4]), None))[0],
			until=sold.get(engine, (0, None))[1], never_sold=engine not in sold,
			price=cost, running=running, speed=speed, power=int(f[9]), weight=int(f[10]), cargo=f[12],
			capacity=int(f[28]), wagon=f[14] == "1", parts=int(f[27]), length=int(f[26]), track=track, refits=refits,
			plane=int(f[18]), max_distance=int(f[19]))
		vehicles.append(vehicle)
		if mode in ("road", "tram"):
			listed.append((int(f[30]), vehicle))
		else:
			shots[(f[22], int(f[23]))].append((int(f[30]), int(f[25]), vehicle))
	listed.sort(key=lambda member: member[0])
	if listed:
		first_page = Image.open(run_dir / "shots/road_list_0.png")
		last_page = Image.open(run_dir / "shots/road_list_1.png")
		for (_, vehicle), cut in zip(listed, sprites.cut_list(first_page, last_page, len(listed))):
			vehicle.picture = cut.image
			vehicle.picture_top = cut.top
	for _, vehicle in listed:
		expected = vehicle.length * PIXELS_PER_SIXTEENTH
		if vehicle.picture is not None and vehicle.picture.width < expected * 3 // 4:
			print(f"warning: {info.key} {vehicle.name} is {vehicle.picture.width} px wide, its length draws about {expected}")
	for (group, number), members in shots.items():
		shot = Image.open(run_dir / "shots" / f"{group}_{number}.png")
		cuts = sprites.cut_depot(shot, group.split("_")[0], len(members))
		for cut, (_, _, vehicle) in zip(cuts, sorted(members, key=depot_order)):
			vehicle.picture = cut.image
			vehicle.picture_top = cut.top
	return vehicles


def depot_order(member: tuple[int, int, Vehicle]) -> tuple[int, int]:
	"""Where a depot window draws a vehicle: primaries by unit number, then free wagons, which have none, newest
	first, as a loaded game lists them."""
	unit, vehicle_id, _ = member
	return (0, unit) if unit >= 0 else (1, -vehicle_id)


def candidates(info: VehicleSet, loaded: dict[str, list[Vehicle]]) -> list[Vehicle]:
	"""The set's own vehicles in the modes it covers: base game ones it keeps unchanged and those of the set it loads
	beside stay out."""
	vanilla_keys = {(v.mode, v.name, v.year, v.speed, v.cargo) for v in loaded["vanilla"]}
	vanilla_names = {(v.mode, v.name) for v in loaded["vanilla"]}
	beside = {v.engine: v.name for v in loaded[info.beside]} if info.beside else {}
	kept: list[Vehicle] = []
	for v in loaded[info.key]:
		if v.engine in beside:
			if beside[v.engine] != v.name:
				raise SystemExit(f"engine {v.engine} is {v.name} in the {info.key} run, {beside[v.engine]} in {info.beside}'s: rerun both")
			continue
		if v.mode not in info.modes:
			continue
		if info.climate_extra and (v.mode, v.name) in vanilla_names:
			continue
		if not info.original and not info.climate_extra and not info.redraws_vanilla and (v.mode, v.name, v.year, v.speed, v.cargo) in vanilla_keys:
			continue
		kept.append(v)
	return kept


def primary_kind(v: Vehicle) -> str:
	name = v.name.lower() + " "
	for kind, words in NAME_KINDS:
		if any(word in name for word in words):
			return kind
	if len(v.kinds) >= GENERAL_KINDS:
		return "general"
	if v.cargo in KIND_OF_CARGO:
		return KIND_OF_CARGO[v.cargo]
	return v.kinds[0] if v.kinds else "other"


def seat_group(mode: str, seats: int) -> str:
	bands = SEAT_BANDS[mode]
	low = 1
	for high in bands:
		if seats <= high:
			return f"Passengers, {low} to {high}" if low > 1 else f"Passengers, up to {high}"
		low = high + 1
	return f"Passengers, over {bands[-1]}"


def classify(v: Vehicle) -> None:
	v.kinds = sorted({KIND_OF_CARGO[label] for label, units in v.refits.items() if label in KIND_OF_CARGO and units > 0}, key=KINDS.index)
	no_load = v.cargo == "none" or v.capacity <= 0
	if v.mode == "rail" and not v.wagon and no_load:
		v.group = "Locomotives"
	elif no_load:
		v.group = "Other"
	elif v.mode == "rail" and not v.wagon and v.refits.get("PASS", 0) > 0:
		# OpenGFX+'s Dash defaults to goods in the build's cargo table, yet it is drawn and sold as a passenger unit.
		v.group = "Passenger units"
		v.cargo, v.capacity = "PASS", v.refits["PASS"]
	elif v.cargo == "PASS":
		v.group = "Coaches" if v.mode == "rail" else seat_group(v.mode, v.capacity)
	elif v.cargo == "MAIL" and not v.kinds:
		v.group = "Mail"
	else:
		v.kind = primary_kind(v)
		v.group = {"general": "General freight", "other": "Other"}.get(v.kind, v.kind.capitalize())


def group_order(mode: str) -> list[str]:
	if mode == "rail":
		first = ["Locomotives", "Passenger units", "Coaches"]
	else:
		bands = SEAT_BANDS[mode]
		first = [seat_group(mode, b) for b in bands] + [seat_group(mode, bands[-1] + 1)]
	return first + ["Mail"] + [k.capitalize() for k in KINDS] + ["General freight", "Other"]


def biggest_load(v: Vehicle, labels: set[str], design: bool = False) -> tuple[str, float, str] | None:
	"""The vehicle's biggest load among the cargos given, in tonnes or thousands of litres, in the build or as its set
	means it."""
	best = None
	for label, units in v.refits.items():
		if label not in labels or units <= 0:
			continue
		amount = design_refit(v, label, units) if design else in_build(v, label, units)
		load = tonnes(*amount)
		if load is not None and (best is None or load > best[1]):
			best = (label, load, f"{format_amount(*amount)} {label}")
	return best


def design_refit(v: Vehicle, label: str, units: int) -> tuple[float, str]:
	"""A refit's load as the vehicle's set means it. A set that sizes refits by cargo weight hands the 100 kg cargos
	ten times the units, so where those run 5 times or more above its other freight refits they count in 100 kg units."""
	plain = [count for other, count in v.refits.items() if other not in TENTHS and other in KIND_OF_CARGO and count > 0]
	if label in TENTHS and plain and units >= 5 * max(plain):
		return build_amount(label, units)
	return design_amount(label, units)


def kind_cargos(kind: str) -> set[str]:
	return {label for label, k in KIND_OF_CARGO.items() if k == kind}


def role_of(v: Vehicle) -> str | None:
	"""Which money table vehicle this one could stand for."""
	if v.mode in ("road", "tram") and v.cargo == "PASS":
		return "bus"
	if v.mode in ("road", "tram") and v.kind in FOOD_KINDS:
		return "food van"
	if v.mode == "rail" and v.wagon and v.kind in KINDS:
		return f"wagon {v.kind}"
	return None


def table_load(v: Vehicle, role: str) -> tuple[str, float, str] | None:
	"""The size the money table's ranges test: seats, a base game vehicle's food or kind load in the build, or another
	set's design load."""
	if role == "bus":
		return "PASS", v.capacity, f"{v.capacity} seats"
	cargos = FOOD_CARGOS if role == "food van" else kind_cargos(v.kind)
	if v.info.original:
		return biggest_load(v, cargos)
	if role == "food van" and not set(v.refits) & FOOD_CARGOS:
		return None
	load = tonnes(*design_load(v))
	if load is None:
		# A courier van or cargo tram counts its default mail in bags, so its freight refits give its size.
		return biggest_load(v, cargos, design=True)
	return v.cargo, load, f"{format_amount(*design_load(v))} {v.cargo}"


def distance(value: float, low: float, high: float) -> float:
	if low <= value <= high:
		return 0
	return (low - value) / low if value < low else (value - high) / high


RANGES = {"bus": BUS_SEATS, "food van": FOOD_VAN}


def mark_fits(vehicles: list[Vehicle]) -> None:
	"""Marks each vehicle the size of one the money table prices, and in each set and mode with none, the nearest."""
	nearest: dict[tuple[str, str, str], tuple[float, Vehicle]] = {}
	fitted: set[tuple[str, str, str]] = set()
	for v in vehicles:
		role = role_of(v)
		if role is None:
			continue
		load = table_load(v, role)
		if load is None:
			continue
		low, high = RANGES.get(role, WAGON)
		gap = distance(load[1], low, high)
		key = (v.set_key, v.mode, role)
		if gap == 0:
			v.fit, v.fit_note = "fits", f"Fits the money table's {table_name(role)}"
			fitted.add(key)
		elif key not in nearest or gap < nearest[key][0]:
			nearest[key] = (gap, v)
	for key, (gap, v) in nearest.items():
		if key not in fitted:
			v.fit, v.fit_note = "near", f"The set's nearest to the money table's {table_name(key[2])}"


def table_name(role: str) -> str:
	if role == "bus":
		return f"bus, {BUS_SEATS[0]} to {BUS_SEATS[1]} seats"
	if role == "food van":
		return f"food van, {FOOD_VAN[0]:g} to {FOOD_VAN[1]:g} t or 2,000 to 5,000 L of food"
	return f"{role.removeprefix('wagon ')} wagon, {WAGON[0]:g} to {WAGON[1]:g} t"


def attach_wagons(vehicles: list[Vehicle], floors: dict[str, int]) -> None:
	"""Shows each locomotive with a box wagon, or else a hopper, of its set and track, or else plain railway, from the
	nearest year."""
	wagons: defaultdict[tuple[str, str, str], list[Vehicle]] = defaultdict(list)
	for v in vehicles:
		if v.mode == "rail" and v.wagon and v.kind in ("box", "hopper") and v.picture is not None:
			wagons[(v.set_key, v.track, v.kind)].append(v)
	for v in vehicles:
		if v.group != "Locomotives" or v.picture is None:
			continue
		# Electric engines haul the wagons of plain railway.
		keys = [(v.set_key, track, kind) for track in (v.track, "Railway") for kind in ("box", "hopper")]
		pool = next((wagons[key] for key in keys if key in wagons), None)
		if not pool:
			continue
		wagon = min(pool, key=lambda w: (abs(w.year - v.year), w.engine))
		v.picture = consist(v, [wagon], floors)
		v.shown_with = wagon.name


def rail_floors(loaded: dict[str, list[Vehicle]]) -> dict[str, int]:
	"""The row each set's engines stand on in its depot shots. Runs differ in cell height, so a train built from two
	runs' pictures lines them up on these."""
	floors: dict[str, int] = {}
	for key, members in loaded.items():
		bottoms = Counter(v.picture_top + v.picture.height for v in members if v.mode == "rail" and not v.wagon and v.picture is not None)
		if bottoms:
			floors[key] = bottoms.most_common(1)[0][0]
	return floors


def consist(engine: Vehicle, wagons: list[Vehicle], floors: dict[str, int]) -> Image.Image:
	"""An engine and wagons a pixel apart, as the page joins parts. Each picture keeps its height in its own run's cell,
	moved by the gap between its run's floor and the engine's."""
	parts: list[tuple[Image.Image, int]] = []
	for v in [engine, *wagons]:
		assert v.picture is not None
		parts.append((v.picture, v.picture_top + floors[engine.set_key] - floors[v.set_key]))
	top = min(y for _, y in parts)
	bottom = max(y + picture.height for picture, y in parts)
	train = Image.new("RGBA", (sum(picture.width for picture, _ in parts) + len(parts) - 1, bottom - top))
	x = 0
	for picture, y in parts:
		train.alpha_composite(picture, (x, y - top))
		x += picture.width + 1
	return train


def data_uri(picture: Image.Image) -> str:
	buffer = io.BytesIO()
	picture.save(buffer, "PNG", optimize=True)
	return "data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode()


def money(value: int) -> str:
	return f"£{value:,}"


def years_text(v: Vehicle) -> str:
	if v.never_sold:
		return f'<span title="Never buildable in a game with models expiring">{v.year}, never sold</span>'
	return f"{v.first} on" if v.until is None else f"{v.first} to {v.until}"


def esc(text: str) -> str:
	return html.escape(text, quote=True)


def refit_title(v: Vehicle) -> str:
	if not v.refits:
		return "Carries nothing"
	items = [f"{label} {format_amount(*in_build(v, label, units))}" for label, units in sorted(v.refits.items())]
	return "In our build it takes " + ", ".join(items)


def length_text(v: Vehicle) -> str:
	if v.mode not in ("rail", "road", "tram"):
		return ""
	return f"{v.length / 16:.2f}".rstrip("0").rstrip(".")


@dataclass(frozen=True)
class Column:
	key: str
	header: str
	title: str
	width: float  # em
	numeric: bool = False
	land_only: bool = False  # always empty for ships and aircraft


COLUMNS = [
	Column("pic", "Picture", "", 0),
	Column("name", "Name", "", 21),
	Column("set", "Set", "Set the vehicle comes from", 5),
	Column("years", "Years", "First and last year it could be bought with vehicles expiring", 7.5, True),
	Column("speed", "km/h", "Top speed as the purchase list shows it", 4, True),
	Column("power", "Power", "Power of an engine", 6, True, True),
	Column("weight", "Weight", "Empty weight", 5, True, True),
	Column("load", "Load", "Load in its default cargo, in the units the set sized it in. Hover for what it takes of each cargo in our build", 13, True),
	Column("kinds", "Refits to", "Kinds of freight it refits to: B box, R fridge box, T tanker, M fridge tanker, H hopper, F flatbed, L livestock", 10),
	Column("tiles", "Tiles", "Length in tiles: a standard wagon or bus is half a tile", 4, True, True),
	Column("price", "Price", "Price in our build, from the set's cost factor", 7, True),
	Column("running", "Running", "Running cost a year in our build", 6.5, True),
	Column("table", "Table", "The size of a vehicle the money table prices, or the set's nearest to one", 5.5, False, True),
]
# Cell padding the column widths leave out, in em.
COLUMN_PADDING = 2.5


def mode_columns(mode: str) -> list[Column]:
	return [c for c in COLUMNS if mode in ("rail", "road", "tram") or not c.land_only]


def list_head(columns: list[Column]) -> str:
	cells = []
	for c in columns:
		attributes = ' class="pic"' if c.key == "pic" else f' style="width:{c.width}em"'
		if c.numeric:
			attributes += ' class="num"'
		if c.title:
			attributes += f' title="{esc(c.title)}"'
		cells.append(f"<th{attributes}>{esc(c.header)}</th>")
	return f'<tr>{"".join(cells)}</tr>'


def row(v: Vehicle, columns: list[Column]) -> str:
	picture = ""
	if v.picture is not None and v.picture.width > 1:
		alt = f"{v.name} with a {v.shown_with}" if v.shown_with else v.name
		picture = picture_tag(v.picture, alt)
	has_load = v.capacity > 0 and v.cargo != "none"
	load = format_amount(*design_load(v)) if has_load else ""
	label = f"<small>{esc(v.cargo)}</small>" if has_load and v.cargo not in ("PASS", "MAIL") else ""
	tenth = '<small class="tenth">tenth here</small>' if has_load and shrinks_here(v) else ""
	kinds = "".join(f'<span class="kind" title="{esc(k)}">{KIND_LETTERS[k]}</span>' if k in v.kinds else '<span class="slot"></span>' for k in KINDS)
	fit = ""
	if v.fit:
		fit = f'<span class="fit {v.fit}" title="{esc(v.fit_note)}">{"fits" if v.fit == "fits" else "nearest"}</span>'
	power = f"{v.power:,} hp" if v.power > 0 and not v.wagon else ""
	weight = f"{v.weight:,} t" if v.weight >= 0 else ""
	parts = f'<span class="parts" title="Vehicles in the consist">{v.parts}</span>' if v.mode == "rail" and v.parts > 1 else ""
	shown = f' title="Shown with the {esc(v.shown_with)}"' if v.shown_with else ""
	search = esc(f"{v.name} {v.info.key} {v.info.title} {v.cargo} {' '.join(v.kinds)} {v.track}".lower())
	running = money(v.running) if v.running > 0 else ""
	refits = esc(refit_title(v))
	cells = {
		"pic": f'<td class="pic"{shown}><div class="well">{picture}</div></td>',
		"name": f'<td class="name"><span>{esc(v.name)}</span>{parts}<small>{esc(v.track)}</small></td>',
		"set": f'<td class="set">{esc(v.info.key)}</td>',
		"years": f'<td class="num">{years_text(v)}</td>',
		"speed": f'<td class="num">{v.speed:,}</td>',
		"power": f'<td class="num">{power}</td>',
		"weight": f'<td class="num">{weight}</td>',
		"load": f'<td class="num load" title="{refits}">{load}{label}{tenth}</td>',
		"kinds": f'<td class="kinds" title="{refits}">{kinds}</td>',
		"tiles": f'<td class="num">{length_text(v)}</td>',
		"price": f'<td class="num">{money(v.price)}</td>',
		"running": f'<td class="num">{running}</td>',
		"table": f'<td>{fit}</td>',
	}
	return f'<tr data-set="{v.set_key}" data-fit="{v.fit}" data-search="{search}">{"".join(cells[c.key] for c in columns)}</tr>'


def sort_key(v: Vehicle) -> tuple[int, int, str]:
	return [s.key for s in SET_LIST].index(v.set_key), v.first, v.name


def mode_sets(mode: str) -> list[VehicleSet]:
	return [s for s in SET_LIST if mode in s.modes]


def slug(text: str) -> str:
	return "".join(c if c.isalnum() else "-" for c in text.lower()).strip("-")


def gap_matrix(mode: str, groups: dict[str, list[Vehicle]]) -> str:
	"""Counts by job and set, so a job a set lacks shows at a glance. The other climates list only the models
	temperate lacks, so what they leave out is no gap, and a climate with nothing in the mode gets no column. A set run
	beside another leaves the powered models to it."""
	shown = {v.set_key for members in groups.values() for v in members}
	sets = [s for s in mode_sets(mode) if not s.climate_extra or s.key in shown]
	head = "".join(f'<th class="num" title="{esc(s.title)}{", only the models temperate lacks" if s.climate_extra else ""}">{esc(s.key)}</th>' for s in sets)
	rows = []
	for group in group_order(mode):
		members = groups.get(group, [])
		if not members:
			continue
		cells = []
		for s in sets:
			own = [v for v in members if v.set_key == s.key]
			if not own:
				left_out = s.climate_extra or (s.beside and all(not v.wagon for v in members))
				cells.append('<td class="num"></td>' if left_out else '<td class="num gap">none</td>')
				continue
			fits = sum(1 for v in own if v.fit == "fits")
			extra = f' <span class="fitcount" title="The size of a money table vehicle">{fits} fit</span>' if fits else ""
			cells.append(f'<td class="num">{len(own)}{extra}</td>')
		rows.append(f'<tr><th><a href="#{mode}-{slug(group)}">{esc(group)}</a></th>{"".join(cells)}</tr>')
	return f'<div class="scroll"><table class="matrix"><tr><th>Job</th>{head}</tr>{"".join(rows)}</table></div>'


def table_vehicles(mode: str, vehicles: list[Vehicle]) -> str:
	"""For each vehicle the money table prices, each set's vehicles of its size, or its nearest."""
	if mode in ("road", "tram"):
		vehicle = "bus" if mode == "road" else "tram"
		roles = [("bus", f"30 seat {vehicle}, £20,000, running £7,000 a year"), ("food van", f"5 t food {'van' if mode == 'road' else 'tram'}, £20,000, running £7,000 a year")]
	elif mode == "rail":
		roles = [(f"wagon {k}", f"25 t {k} wagon, £30,000") for k in KINDS]
	else:
		return ""
	sets = [s for s in mode_sets(mode) if not s.climate_extra]
	head = "".join(f'<th title="{esc(s.title)}">{esc(s.key)}</th>' for s in sets)
	rows = []
	for role, label in roles:
		cells = []
		for s in sets:
			own = [v for v in vehicles if v.set_key == s.key and v.fit and role_of(v) == role]
			fits = sorted((v for v in own if v.fit == "fits"), key=lambda v: v.year)
			near = [v for v in own if v.fit == "near"]
			if fits:
				names = ", ".join(esc(v.name) for v in fits[:3]) + (f" and {len(fits) - 3} more" if len(fits) > 3 else "")
				cells.append(f'<td><span class="fit fits">{len(fits)}</span> {names}</td>')
			elif near:
				v = near[0]
				load = table_load(v, role)
				size = load[2] if load else ""
				cells.append(f'<td><span class="fit near">nearest</span> {esc(v.name)}, {esc(size)}</td>')
			else:
				cells.append('<td class="gap">none</td>')
		rows.append(f'<tr><th>{esc(label)}</th>{"".join(cells)}</tr>')
	return f'<div class="scroll"><table class="matrix targets"><tr><th>Money table vehicle</th>{head}</tr>{"".join(rows)}</table></div>'


def find(vehicles: list[Vehicle], set_key: str, name: str, year: int = 0) -> Vehicle:
	found = [v for v in vehicles if v.set_key == set_key and v.name == name and year in (0, v.year)]
	if len(found) != 1:
		raise SystemExit(f"{len(found)} vehicles of {set_key} match {name!r}, the shortlist needs one")
	return found[0]


def picture_tag(picture: Image.Image, alt: str) -> str:
	return (f'<img src="{data_uri(picture)}" width="{picture.width * ZOOM}" height="{picture.height * ZOOM}" '
		f'style="--w:{picture.width};--h:{picture.height}" alt="{esc(alt)}">')


def well(picture: Image.Image | None, alt: str) -> str:
	if picture is None:
		return '<div class="well undrawn">not drawn yet</div>'
	return f'<div class="well">{picture_tag(picture, alt)}</div>'


def picks_table(rows: list[tuple[Image.Image | None, str, str]], head: str) -> str:
	"""A table of candidates, each a picture or none yet, its cells and a caption for the picture, with one picture column
	width."""
	widest = max((picture.width for picture, _, _ in rows if picture is not None), default=32)
	body = "".join(f'<tr><td class="pic">{well(picture, alt)}</td>{cells}</tr>' for picture, cells, alt in rows)
	return f'<div class="scroll"><table class="picks" style="--pic:{widest}"><thead>{head}</thead><tbody>{body}</tbody></table></div>'


def shortlist_section(vehicles: list[Vehicle], floors: dict[str, int]) -> str:
	"""The locomotive and unit shortlist by job, and the fridge and livestock wagons behind a 2cc engine, each
	pictured as a short train."""
	head = ('<tr><th class="pic">Train</th><th>Name</th><th class="num">km/h</th><th class="num">Power</th>'
		'<th class="num" title="Design year, which only dates the art, since our set sells every model from the first day">Art</th><th>Why</th></tr>')
	parts = ['<section class="shortlist" id="rail-shortlist"><h3>Shortlist</h3>', f'<p class="lede">{esc(SHORTLIST_SUMMARY)}</p>']
	for job in SHORTLIST:
		rows: list[tuple[Image.Image, str, str]] = []
		for c in job.candidates:
			engine = find(vehicles, "2cc", c.name)
			wagons = [find(vehicles, "2cc", c.behind)] * c.count if c.behind else []
			mark = ' <span class="fit fits">pick</span>' if c.name == job.pick else ""
			cells = (f'<td class="name"><span>{esc(engine.name)}</span>{mark}<small>{esc(engine.track)}</small></td>'
				f'<td class="num">{engine.speed:,}</td><td class="num">{engine.power:,} hp</td><td class="num">{engine.year}</td>'
				f'<td class="why">{esc(c.why)}</td>')
			alt = f"{engine.name} with {c.count} {c.behind}" if c.behind else engine.name
			rows.append((consist(engine, wagons, floors), cells, alt))
		pick = "Pick" if job.pick else "No pick"
		parts.append(f'<div class="job"><h4>{esc(job.title)}</h4><p class="muted">{esc(job.need)}</p>{picks_table(rows, head)}'
			f'<p><b>{pick}</b>: {esc(job.verdict)}</p></div>')
	engine = find(vehicles, "2cc", FRIDGE_ENGINE)
	fridge_head = '<tr><th class="pic">Train</th><th>Wagon</th><th class="num">Design load</th><th>Note</th></tr>'
	rows = []
	for set_key, name, year, note in FRIDGE_TRAINS:
		wagon = find(vehicles, set_key, name, year)
		cells = (f'<td class="name"><span>{esc(wagon.name)}</span><small>{esc(wagon.info.key)}</small></td>'
			f'<td class="num">{format_amount(*design_load(wagon))} <small>{esc(wagon.cargo)}</small></td><td class="why">{esc(note)}</td>')
		rows.append((consist(engine, [wagon] * 3, floors), cells, f"{engine.name} with 3 {wagon.name} of {wagon.info.key}"))
	parts.append('<div class="job" id="rail-fridge"><h4>Fridge and livestock wagons</h4>'
		f'<p class="muted">{esc(FRIDGE_NOTE)}</p>{picks_table(rows, fridge_head)}</div></section>')
	return "".join(parts)


ART = HERE.parent.parent / "art"
GEMINI_VIEW = 6  # W, the view the vehicle list draws
LIST_PART_PX = 32  # ROADVEHINFO_DEFAULT_VEHICLE_WIDTH, a full length part's step in the vehicle list
AIRPORTS = {0: "Heliport or any airport", 1: "Any airport", 3: "City airport or bigger"}
YEAR_TITLE = "Design year in its set, which only dates the art, since our set sells every model from the first day"
LOAD_TITLE = "The load its own set draws it for, or for a Gemini vehicle the load our set gives it. Our set gives each job the load its title names"
AIRPORT_TITLE = ("World Airliners marks each plane small or big. A big plane risks a crash on a small or commuter airport's"
	" short runway. One of helicopter type also lands at heliports")
RANGE_TITLE = "World Airliners' range in tiles. Our set sets its own"


def gemini_sprite(parts: tuple[Drawn, ...]) -> Image.Image:
	"""A drawn vehicle's list view, each part placed as DrawRoadVehImage places articulated parts. The sheets keep the
	game's DOS palette, whose own company colour entries are the dark blue the scouting company shows, so its pictures
	match the shots."""
	placed: list[tuple[Image.Image, int, int]] = []
	px = 0
	for part in parts:
		folder = ART / part.folder
		sheet = Image.open(folder / f"{Path(part.folder).name}_sprites.png")
		views = json.loads((folder / "sprites.json").read_text())
		x, y, width, height, x_offset, y_offset = views[part.name][GEMINI_VIEW]
		view = sheet.crop((x, y, x + width, y + height))
		view.info["transparency"] = 0
		placed.append((view.convert("RGBA"), px + LIST_PART_PX // 2 + x_offset, y_offset))
		px += LIST_PART_PX * part.eighths // 8
	left = min(x for _, x, _ in placed)
	top = min(y for _, _, y in placed)
	right = max(x + view.width for view, x, _ in placed)
	bottom = max(y + view.height for view, _, y in placed)
	picture = Image.new("RGBA", (right - left, bottom - top))
	for view, x, y in placed:
		picture.alpha_composite(view, (x - left, y - top))
	return picture


def front_car(picture: Image.Image) -> Image.Image:
	"""A two-car tram's front car, the left half of its picture, since the list draws a vehicle facing left."""
	return picture.crop((0, 0, (picture.width + 1) // 2, picture.height))


def option_vehicle(option: Option, vehicles: list[Vehicle]) -> Vehicle | None:
	return None if option.set_key == GEMINI else find(vehicles, option.set_key, option.name)


def option_picture(option: Option, vehicle: Vehicle | None) -> Image.Image | None:
	if vehicle is None:
		return gemini_sprite(option.art) if option.art else None
	if vehicle.picture is None or vehicle.picture.width <= 1:
		raise SystemExit(f"{vehicle.name} of {vehicle.set_key} has no picture for the shortlist")
	if option.one_car and vehicle.length != 16:
		raise SystemExit(f"{vehicle.name} of {vehicle.set_key} is no two-car tram to sell one car of")
	return front_car(vehicle.picture) if option.one_car else vehicle.picture


def option_source(option: Option, vehicle: Vehicle | None) -> str:
	if vehicle is None:
		return "Gemini, drawn" if option.art else "Gemini, to draw"
	return f"{vehicle.info.key}, one car" if option.one_car else vehicle.info.key


def option_load(option: Option, vehicle: Vehicle | None) -> str:
	"""The design load of the cargo the job names, as HTML. A one-car option shows the whole two-car tram's load."""
	if vehicle is None:
		return esc(option.size)
	cargo = option.cargo or vehicle.cargo
	if cargo not in vehicle.refits:
		raise SystemExit(f"{vehicle.name} of {vehicle.set_key} does not refit to {cargo}")
	amount = design_load(vehicle) if cargo == vehicle.cargo else design_refit(vehicle, cargo, vehicle.refits[cargo])
	label = f"<small>{esc(cargo)}</small>" if cargo not in ("PASS", "MAIL") else ""
	both = '<small class="both">both cars</small>' if option.one_car else ""
	return f"{format_amount(*amount)}{label}{both}"


def option_cells(mode: str, option: Option, vehicle: Vehicle | None, picked: bool) -> str:
	mark = ' <span class="fit fits">pick</span>' if picked else ""
	cells = [
		f'<td class="name"><span>{esc(option.name)}</span>{mark}<small>{esc(option_source(option, vehicle))}</small></td>',
		f'<td class="num">{"new" if vehicle is None else vehicle.year}</td>',
		f'<td class="num load">{option_load(option, vehicle)}</td>',
	]
	if mode in ("road", "tram"):
		eighths = sum(part.eighths for part in option.art) if vehicle is None else vehicle.length / (2 if option.one_car else 1)
		tiles = f"{eighths / 16:.2f}".rstrip("0").rstrip(".") if eighths else ""
		cells.append(f'<td class="num">{tiles}</td>')
	if mode == "air" and vehicle is None:
		cells.append("<td></td><td></td>")
	if mode == "air" and vehicle is not None:
		reach = math.isqrt(vehicle.max_distance)
		cells.append(f'<td>{AIRPORTS[vehicle.plane]}</td><td class="num">{f"{reach:,}" if reach else "unlimited"}</td>')
	cells.append(f'<td class="why">{esc(option.why)}</td>')
	return "".join(cells)


def option_head(mode: str) -> str:
	cells = ['<th class="pic">Picture</th><th>Name</th>', f'<th class="num" title="{esc(YEAR_TITLE)}">Year</th>',
		f'<th class="num" title="{esc(LOAD_TITLE)}">Design load</th>']
	if mode in ("road", "tram"):
		cells.append('<th class="num" title="Length in tiles: a bus is about half a tile">Tiles</th>')
	if mode == "air":
		cells.append(f'<th title="{esc(AIRPORT_TITLE)}">Airport</th><th class="num" title="{esc(RANGE_TITLE)}">Range</th>')
	cells.append("<th>Why</th>")
	return f'<tr>{"".join(cells)}</tr>'


def roster_table(shortlist: ModeShortlist, vehicles: list[Vehicle]) -> str:
	"""The mode's picks in one table: job, pick, art source and design load."""
	rows = []
	for job in shortlist.jobs:
		pick = job.pick
		if pick is None:
			rows.append(f'<tr><td>{esc(job.title)}</td><td class="muted">none</td><td></td><td></td></tr>')
			continue
		vehicle = option_vehicle(pick, vehicles)
		art = option_source(pick, vehicle).split(",")[0] if vehicle is None else vehicle.info.title
		rows.append(f'<tr><td>{esc(job.title)}</td><td>{esc(pick.title)}</td><td>{esc(art)}</td>'
			f'<td class="num load">{option_load(pick, vehicle)}</td></tr>')
	head = f'<tr><th>Job</th><th>Pick</th><th>Art</th><th class="num" title="{esc(LOAD_TITLE)}">Design load</th></tr>'
	return (f'<div class="job" id="{shortlist.mode}-roster"><h4>Picks</h4><div class="scroll"><table class="roster">'
		f'<thead>{head}</thead><tbody>{"".join(rows)}</tbody></table></div></div>')


def job_block(mode: str, job: ModeJob, vehicles: list[Vehicle]) -> str:
	rows: list[tuple[Image.Image | None, str, str]] = []
	for option in job.options:
		vehicle = option_vehicle(option, vehicles)
		rows.append((option_picture(option, vehicle), option_cells(mode, option, vehicle, option is job.pick), option.title))
	verdict = "No pick" if job.pick is None else "Pick"
	return (f'<div class="job"><h4>{esc(job.title)}</h4><p class="muted">{esc(job.need)}</p>{picks_table(rows, option_head(mode))}'
		f'<p><b>{verdict}</b>: {esc(job.verdict)}</p></div>')


def mode_shortlist_section(shortlist: ModeShortlist, vehicles: list[Vehicle]) -> str:
	"""A road, tram, ship or aircraft shortlist by job, then its picks as one table."""
	jobs = "".join(job_block(shortlist.mode, job, vehicles) for job in shortlist.jobs)
	return (f'<section class="shortlist" id="{shortlist.mode}-shortlist"><h3>Shortlist</h3><p class="lede">{esc(shortlist.lede)}</p>'
		f'{jobs}{roster_table(shortlist, vehicles)}</section>')


def mode_section(mode: str, title: str, vehicles: list[Vehicle], lead: str = "") -> str:
	members = [v for v in vehicles if v.mode == mode]
	groups: dict[str, list[Vehicle]] = defaultdict(list)
	for v in members:
		groups[v.group].append(v)
	# One picture column width per mode, so the columns of its job tables line up.
	widest = max((v.picture.width for v in members if v.picture is not None), default=32)
	columns = mode_columns(mode)
	head = list_head(columns)
	text_width = sum(c.width for c in columns) + COLUMN_PADDING
	parts = [f'<section class="mode" id="{mode}" style="--pic:{widest}"><h2>{esc(title)} <span class="count">{len(members)}</span></h2>',
		lead, '<div class="summary">', table_vehicles(mode, members), gap_matrix(mode, groups), '</div>']
	for group in group_order(mode):
		rows = sorted(groups.get(group, []), key=sort_key)
		if not rows:
			continue
		parts.append(f'<section class="group" id="{mode}-{slug(group)}"><h3>{esc(group)} <span class="count">{len(rows)}</span></h3>')
		body = "".join(row(v, columns) for v in rows)
		parts.append(f'<div class="scroll"><table class="list" style="--cols:{text_width}"><thead>{head}</thead><tbody>{body}</tbody></table></div></section>')
	parts.append('</section>')
	return "".join(parts)


FIGURE_HEADS = (
	("Job", "", False),
	("Pick", "", False),
	("Load", "What our set would give it, as the game shows it. A locomotive's is its design train's. Below, the art's design load or"
		" the recorded one where ours differs, or what the load means", True),
	("km/h", "Proposed top speed and where it comes from: real (the real model's or its class's), ladder (ours, one speed for vehicles sharing a"
		" track) or the art set's own. Below, the other figure where it differs a lot", True),
	("Round trip", "Hours of the 24 hour peep day a full round trip takes over 30 tiles, planes 150, a wagon or coach behind the Gravita", True),
	("Price", "From its real class's price, at its mode's money level. Hover a price for its real figures", True),
	("Running", "A calendar year of driving at day length 28. A vehicle pays it only for the hours it drives", True),
	("Life", "Its real class's working life in years, which the set gives it. Wear doubles its running at half of it", True),
	("Its day", "One standard-save job, every resident counted as past the founding size, the vehicle waiting in its depot between trips."
		" A locomotive's counts its design train", False),
	("One load", "What one full load is to its source and where it unloads", False),
)


def figure_cells(row: figures.Row) -> str:
	f = row.figure
	unit = figures.CARGOS[f.cargo].unit
	what = "" if f.both_ways else f"<small>{esc(figures.CARGOS[f.cargo].name)}</small>"
	train = f"<small>{f.cars} {'coaches' if f.both_ways else 'wagons'}</small>" if f.cars else ""
	design = f'<small class="alt">{esc(f.load_alt)}</small>' if f.load_alt else ""
	speed_alt = f'<small class="alt">{esc(f.speed_alt)}</small>' if f.speed_alt else ""
	fit = "".join(f"<span>{esc(line)}</span>" for line in row.fit)
	return (f'<td>{esc(f.job_title)}</td><td class="name"><span>{esc(f.name)}</span></td>'
		f'<td class="num load">{figures.amount(f.load, unit)}{what}{train}{design}</td>'
		f'<td class="num load">{f.speed}<small>{esc(f.speed_from)}</small>{speed_alt}</td>'
		f'<td class="num">{row.trip_hours:.1f} h</td>'
		f'<td class="num" title="{esc(row.basis)}">{money(figures.rounded(row.price))}</td><td class="num">{money(figures.rounded(row.running))}</td>'
		f'<td class="num">{row.life:.0f}</td><td class="fitlines"><span>{esc(row.work)}</span></td><td class="fitlines">{fit}</td>')


def head_cell(name: str, tip: str, num: bool) -> str:
	align = ' class="num"' if num else ""
	title = f' title="{esc(tip)}"' if tip else ""
	return f"<th{align}{title}>{esc(name)}</th>"


def figures_table(mode: str, title: str, rows: list[figures.Row] | None = None, anchor: str = "") -> str:
	head = "".join(head_cell(*cell) for cell in FIGURE_HEADS)
	body = "".join(f"<tr>{figure_cells(row)}</tr>" for row in (figures.rows(mode) if rows is None else rows))
	return (f'<div class="job" id="figures-{anchor or mode}"><h4>{esc(title)}</h4><div class="scroll"><table class="figures">'
		f'<thead><tr>{head}</tr></thead><tbody>{body}</tbody></table></div></div>')


def plain_table(anchor: str, title: str, columns: tuple[tuple[str, bool], ...], rows: Sequence[tuple[str, ...]]) -> str:
	"""A small table of text cells, the columns given as name and whether it holds figures."""
	head = "".join(head_cell(name, "", num) for name, num in columns)
	body = "".join("<tr>" + "".join(f'<td{" class=\"num\"" if num else ""}>{esc(cell)}</td>'
		for cell, (_, num) in zip(row, columns)) + "</tr>" for row in rows)
	return (f'<div class="job" id="figures-{anchor}"><h4>{esc(title)}</h4><div class="scroll"><table class="figures">'
		f'<thead><tr>{head}</tr></thead><tbody>{body}</tbody></table></div></div>')


def trailers_table() -> str:
	columns = (("Trailer", False), ("Real price", True), ("Tare", True), ("Load", True), ("Life", True), ("Semi's price", True),
		("Semi's running", True), ("Source", False))
	rows = []
	for f in figures.SEMIS:
		t = f.trailer
		assert t
		cost = figures.priced("road", f)
		load = figures.amount(f.load, figures.CARGOS[f.cargo].unit)
		rows.append((t.kind, f"£{figures.rounded(t.real.price):,}", f"{t.tare:g} t", load, f"{t.real.life.years:.0f}",
			money(figures.rounded(cost.price)), money(figures.rounded(cost.running)), t.source))
	return plain_table("trailers", "Semi trailers, each behind the same tractor", columns, rows)


def rounds_list() -> str:
	items = "".join(f"<li>{esc(figures.round_line(r))}</li>" for r in figures.SEMI_ROUNDS)
	return f'<div class="job" id="figures-rounds"><h4>A semi\'s round of three towns</h4><ul class="defaults">{items}</ul></div>'


def lives_table() -> str:
	columns = (("Class", False), ("Years", True), ("Source", False))
	rows = [(label, f"{life.years:g}", life.source) for label, life in figures.LIVES]
	return plain_table("lives", "Working lives", columns, rows)


def used_table() -> str:
	columns = (("Vehicle", False), ("New", True), ("Second-hand, by age", False), ("Source", False))
	rows = [(u.what, f"{u.currency}{u.new:,}", figures.used_ages(u), u.source) for u in figures.USED]
	return plain_table("used", "Second-hand against new", columns, rows)


def towns_table() -> str:
	columns = (("Town and job", False), ("Vehicle", False), ("Trips a day", True), ("Hours", True), ("Income a year", True),
		("Running paid", True), ("Price", True))
	head = "".join(head_cell(name, "", num) for name, num in columns)
	body = []
	for work, cost, day in figures.town_rows():
		body.append(f'<tr><td>{esc(work.job.what)}</td><td>{esc(work.vehicle.job_title)}</td><td class="num">{day.trips:.2f}</td>'
			f'<td class="num">{day.hours:.1f}</td><td class="num">{money(figures.rounded(day.income))}</td>'
			f'<td class="num">{money(figures.rounded(day.running))}</td><td class="num">{money(figures.rounded(cost.price))}</td></tr>')
	return (f'<div class="job" id="figures-towns"><h4>Town days</h4><div class="scroll"><table class="figures">'
		f'<thead><tr>{head}</tr></thead><tbody>{"".join(body)}</tbody></table></div></div>')


def order_rows(order: tuple[figures.Moved, ...], against: float, unit: str) -> str:
	return "".join(f'<tr><td>{esc(m.label)}</td><td class="num">{figures.pennies(m.cost)}</td>'
		f'<td class="num">{m.cost / against:.2f} {unit}</td></tr>' for m in order)


def order_table() -> str:
	head = "".join(head_cell(name, "", num) for name, num in (("Vehicle", False), ("Cost", True), ("Against", True)))
	tonnes = order_rows(figures.TONNE_ORDER, figures.SEMI_COST, "semis")
	seats = order_rows(figures.SEAT_ORDER, figures.BUS_COST, "big buses")
	return (f'<div class="job" id="figures-order"><h4>What moving a tonne or a rider costs</h4><div class="scroll"><table class="figures">'
		f'<thead><tr>{head}</tr></thead><tbody>{tonnes}<tr><td colspan="3"></td></tr>{seats}</tbody></table></div></div>')


def question_item(q: figures.Question) -> str:
	options = "".join(f"<li>{esc(option)}</li>" for option in q.options)
	pick = f'<p><b>My pick</b>: {esc(q.pick)}</p>' if q.pick else '<p class="muted">Left open.</p>'
	return f'<li><h4>{esc(q.title)}</h4><p>{esc(q.ask)}</p><ol class="options" type="A">{options}</ol>{pick}</li>'


def trip_fact() -> str:
	parts = [f"{title}: {esc(figures.TRIPS[mode].timed)}." for mode, title in (("road", "Road and trams"), ("rail", "Trains"), ("air", "Aircraft"),
		("ship", "Ships"))]
	return " ".join(parts) + f" City airports: {figures.CITY_AIRPORT_STOPS:,} ticks of stops."


FIGURES_LEDE = (
	"A draft of every pick's load, speed, price and running cost, for discussion. Nothing is built yet. Loads follow real"
	f" vehicle classes: a 1 t parcel van, 3 t light trucks, semis of {min(f.tonnes for f in figures.SEMIS):.0f} to"
	f" {max(f.tonnes for f in figures.SEMIS):.0f} t by trailer, 25 t wagons. Price, running and"
	" working life follow a vehicle's real class and size, never its cargo's pay, in real proportions within each mode. A light truck sets the money level at"
	f" {figures.money(figures.LIGHT_PRICE)}, its price at the earlier draft's {figures.SHIFT_HOURS} hour working day. Each"
	" mode's level puts its usual vehicle at the real ratio of what moving a tonne or a rider costs, planes a tenth over the"
	" van. A vehicle pays running only while it drives."
	" Round trips were timed in our build at day length 28 (ships guessed, trams at the bus's timing), a full load taking 5"
	" loading slices each way. Each vehicle's day is one job of the standard save's towns, Sontfield (259 residents),"
	" Plardston (2,546) and Pradingtown (3,794), every resident counted, though a town buys food and wares only for its"
	" residents past its founding size. Semis on a town's food, goods or fuel drop at a stop on its edge, and light trucks"
	" take the loads in. A load's fit is at a stop that reaches all of a town's stores of that kind. A stop that reaches one"
	" of them finds part of the room. The cost of moving a tonne counts a full trip of the mode's length, 150 tiles for"
	" planes, with its price spread over the working days of its real life."
)


def figures_section() -> str:
	mode_tables = "".join(figures_table(mode, title) for mode, title in MODES)
	tram_sets = figures_table("tram", "Freight tram sets, one driver", figures.tram_set_rows(), "tram-sets")
	tables = towns_table() + rounds_list() + order_table() + mode_tables + tram_sets + trailers_table() + lives_table() + used_table()
	questions_items = "".join(question_item(q) for q in figures.QUESTIONS)
	questions = f'<ol class="questions">{questions_items}</ol>' if questions_items else '<p class="muted">Nothing is open.</p>'
	defaults = "".join(f"<li>{esc(d)}</li>" for d in figures.DEFAULTS)
	facts = (f'<dl class="facts"><dt>Trips</dt><dd>{trip_fact()} A loading slice takes 40 ticks on rail, 20 by road and air, 10 by sea.</dd>'
		'<dt>Pay</dt><dd>Over 30 tiles: £2 a passenger, £3 a bag, £20 a tonne or 1,000 L of food, farm produce, milk and fuel, £10 of coal,'
		' ore, oil, wood and steel, £4 a crate of goods, £6 of medicine.</dd>'
		'<dt>Use</dt><dd>A head a day: 1.15 kg of food (bread 250 g, dairy 300 g, protein 200 g, vegetables 400 g), 1 L of fuel, 100 g of'
		' household goods, 4 kg of coal burned. A resident housed takes 1 t of steel, 4 t of wood and 100 kg of glass.</dd>'
		'<dt>Room</dt><dd>A store holds 7 days of its town\'s use and reopens at half, so a load meets 3.5 days. A power station holds 8 days'
		' of its towns\' burn, a factory at least 200 t.</dd></dl>')
	return (f'<section class="mode" id="figures"><h2>Figures <span class="count">draft</span></h2><p class="lede">{esc(FIGURES_LEDE)}</p>'
		f'{facts}{tables}<div class="job" id="figures-open"><h4>Open</h4>{questions}'
		f'<p><b>Defaults unless the user objects</b></p><ul class="defaults">{defaults}</ul></div></section>')


def set_rows(vehicles: list[Vehicle]) -> str:
	rows = []
	for s in SET_LIST:
		counts: defaultdict[str, int] = defaultdict(int)
		for v in vehicles:
			if v.set_key == s.key:
				counts[v.mode] += 1
		by_mode = "".join(f'<span class="modecount">{counts[m]} {t.lower()}</span>' for m, t in MODES if counts[m])
		rows.append(f'<tr><td><label class="chip"><input type="checkbox" id="set-{s.key}" data-set="{s.key}" checked> {esc(s.key)}</label></td>'
			f'<td>{esc(s.title)}</td><td>{esc(s.licence)}</td><td>{by_mode}</td></tr>')
	return "".join(rows)


def main() -> None:
	if len(sys.argv) != 2:
		raise SystemExit(__doc__)
	work = Path(sys.argv[1]).resolve()
	loaded = {s.key: load_set(work, s) for s in SET_LIST}
	vehicles = [v for s in SET_LIST for v in candidates(s, loaded)]
	for v in vehicles:
		classify(v)
	mark_fits(vehicles)
	floors = rail_floors(loaded)
	# Before attach_wagons, which joins a wagon to each locomotive's picture.
	shortlists = {"rail": shortlist_section(vehicles, floors)}
	shortlists |= {mode: mode_shortlist_section(shortlist, vehicles) for mode, shortlist in MODE_SHORTLISTS.items()}
	attach_wagons(vehicles, floors)
	nav_modes = "".join(f'<a href="#{m}">{esc(t)} <span class="count">{sum(1 for v in vehicles if v.mode == m)}</span></a>' for m, t in MODES)
	nav = f'<a href="#figures">Figures</a>{nav_modes}'
	sections = figures_section() + "".join(mode_section(m, t, vehicles, shortlists[m]) for m, t in MODES)
	page = (HERE / "template.html").read_text()
	page = page.replace("{{NAV}}", nav).replace("{{SETS}}", set_rows(vehicles)).replace("{{SECTIONS}}", sections)
	page = page.replace("{{COUNT}}", f"{len(vehicles):,}").replace("{{YEAR}}", str(SCOUT_YEAR))
	out = work / "vehicle_scouting.html"
	out.write_text(page)
	counts = {s.key: sum(1 for v in vehicles if v.set_key == s.key) for s in SET_LIST}
	print(json.dumps(counts), f"{out.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
	main()
