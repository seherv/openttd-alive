# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Checks the mod's train set in game: `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run train_line.py <work dir> [months] [proof dir]`.

Loads trainset/build/peeps_trains.grf (run `make` in trainset/ first) on a flat map, headless. The TrainLine AI buys every
item of the set alone in a depot and logs its purchase list figures and its capacity in each refit. It then gives each design
train a straight line of its own: a locomotive with its design wagons or coaches, each unit alone, the Gravita with one of
each freight wagon, the Taurus with its coaches and a mail coach, and the Taurus with a heavy freight reference's 12
wagons. Each train full loads at its first station and unloads at the far one. The month scripts supply the first station
with every cargo the train carries (peeps_supply). A copy of each train stays in the line's depot. The last month
supplies nothing, so the trains end waiting at their first station. The end save then loads with the GUI on SHOT_DISPLAY
(default :77, an X server started first). There xdotool opens the train purchase list and each line's depot, and the screen is
shot over each line by its depot. The proof dir (default art/trains) gets ingame_purchase.png, ingame_depots.png and ingame_lines.png, each doubled.
Exits 1 unless only the set's items are sold, each item's figures, capacities and refits are the generator's, its price and
running are within half a factor step of figures.py, each train pays its cars' running in play, each unit couples only to its
own kind, and each train filled to its capacity and emptied at its far station.

The speed runs check that every engine reaches its top speed loaded full under realistic acceleration, on its own line of
SPEED_GAP tiles of flat straight track: a locomotive with half, all and twice its design train, a unit alone and coupled to
another, and the heavy freight train. Each run logs the top speed its first loaded trip reached, and the ticks and tiles
from its start to the first tick at that speed. A run fails short of the speed of its slowest car, and a train whose cars are slower than its locomotive is
reported.

Two small games then check the L0's sale date with the TrainIntro AI, which tries to buy it each day. One starts in 2028,
where the engine sells it from exactly 1 January 2030. It logs whether a game at max_train_length 7 buys the 8-tile train,
and one at 8. The other starts in 2020, where the engine would draw a later introduction date for an engine with a preview,
and checks the L0 still sells from 1 January 2030.
"""
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "trainset" / "tools"))

import trains  # noqa: E402

import figures  # noqa: E402  trains put tools/vehiclesets on the path
from line_shots import QUIET_NEWS, logged, run_dir, shoot, shot_display, squirrel  # noqa: E402

GRF = ROOT / "trainset" / "build" / "peeps_trains.grf"
# A retired train stays in the set, unsold, so the line check leaves it out.
ROSTER = [train for train in trains.roster() if train.engine is None or train.engine.sold]
BY_NAME = {train.name: train for train in ROSTER}
MONTHS = 4
SUPPLY_LOADS = 2  # loads supplied each month, since peeps_supply scales by the station's rating
# The wagon or coach a design train's cargo rides in.
CARRIER = {"COAL": "Hopper wagon", "IORE": "Hopper wagon", "WOOD": "Flatbed wagon", "PASS": "Coach"}
MIXED = "Gravita, one of each freight wagon"
MAIL_MIXED = "Taurus, its coaches and a mail coach"
# The heavy freight jobs, whose real engines the set leaves out (figures.REFERENCE_TRAINS), each with the engine that takes it.
# Each runs as a line and as a speed run of its own name, since the AI logs a train's capacity by name.
HEAVY_LINES = {"Taurus, heavy freight": (figures.TAURUS, figures.ELECTRIC_HEAVY_REFERENCE)}
GAP = 12  # tiles of track between a line's stations, as in TrainLine
# Tiles between a speed run's stations. The longest run to top speed, a lone ICE 3, takes about 65.
SPEED_GAP = 240
# Seconds a tick lasts under realistic acceleration: the train's speed steps twice a tick by (force - resistance) / (1024 *
# tonnes) km/h, where a = F / m steps it by 3.6 F / (1000 m) km/h a second (ground_vehicle.cpp, TrainLocoHandler).
TICK_SECONDS = 2 * 1000 / (3.6 * 1024)
PURCHASE_GROW = (0, 260)  # pixels the purchase list grows down by, so every item shows
DEPOT_GROW = (400, 0)  # and a depot window right, so a 13 car train shows whole
CONFIG = """[game_creation]
map_x = 9
map_y = 9
starting_year = 2030
landscape = temperate
land_generator = 1
water_borders = 0
custom_sea_level = 1
variety = 0
tree_placer = 0
amount_of_rivers = 0
custom_town_number = 1
[difficulty]
number_towns = 4
industry_density = 0
max_no_competitors = 1
competitor_speed = 4
max_loan = 500000000
terrain_type = 0
quantity_sea_lakes = 4
vehicle_costs = 1
construction_cost = 1
vehicle_breakdowns = 0
[construction]
extra_tree_placement = 0
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
day_length_factor = 1
[vehicle]
train_acceleration_model = 1
max_train_length = 64
[station]
station_spread = 64
[gui]
autosave = off
autosave_interval = 0
[misc]
display_opt = FULL_ANIMATION|FULL_DETAIL
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
peeps_industries.grf =
peeps_trains.grf =
"""


def design_lines() -> list[tuple[str, str, list[str], list[str]]]:
	"""Each line's name, front, wagons and the labels it carries: each locomotive's design train, each unit, the mixed train,
	the mail train and the heavy freight train."""
	out = []
	for train in ROSTER:
		figure = train.figure
		if train.wagon:
			continue
		if train.engine and train.engine.own_kind:
			out.append((train.name, train.name, [], [figure.cargo]))
			continue
		carrier = BY_NAME[CARRIER[figure.cargo]]
		assert figure.cars * carrier.capacities[figure.cargo] == trains.road.game_units(figure), figure.name
		out.append((train.name, train.name, [carrier.name] * figure.cars, [figure.cargo]))
	freight = [train for train in ROSTER if train.wagon and not train.figure.both_ways]
	out.append((MIXED, figures.GRAVITA.name, [train.name for train in freight], [train.cargo for train in freight]))
	coaches = [figures.COACH.job_title] * figures.TAURUS.cars
	out.append((MAIL_MIXED, figures.TAURUS.name, [*coaches, figures.MAIL_COACH.job_title], ["PASS", "MAIL"]))
	for name, (engine, job) in HEAVY_LINES.items():
		carrier = BY_NAME[CARRIER[job.cargo]]
		assert job.cars * carrier.capacities[job.cargo] == trains.road.game_units(job), name
		out.append((name, engine.name, [carrier.name] * job.cars, [job.cargo]))
	return out


LINES = design_lines()


def speed_lines() -> list[tuple[str, str, list[str], list[str]]]:
	"""Each engine's speed runs: a locomotive with half, all and twice its design train, a unit alone and coupled to another,
	and the heavy freight train."""
	out = []
	for name, front, wagons, labels in LINES:
		if name in HEAVY_LINES:
			out.append((f"{name}, {len(wagons)} cars", front, wagons, labels))
			continue
		if name != front:
			continue
		if not wagons:
			out += [(f"{name}, 1 unit", front, [], labels), (f"{name}, 2 units", front, [front], labels)]
			continue
		for cars in (len(wagons) // 2, len(wagons), 2 * len(wagons)):
			out.append((f"{name}, {cars} cars", front, wagons[:1] * cars, labels))
	return out


SPEEDS = speed_lines()


def line_items(line: tuple[str, str, list[str], list[str]]) -> list[tuple[trains.Train, trains.Car]]:
	"""Each vehicle of a line's train with the item it was bought as. A unit's second car and a fixed train's cars count."""
	items = [BY_NAME[name] for name in [line[1], *line[2]]]
	return [(item, car) for item in items for car in item.cars]


def game_speed(kmh: int) -> int:
	"""A figure's speed in the game's units of 0.625 mph, which scripts read. nmlc stores the value the game shows nearest the
	figure in km/h, the higher on a tie (nml's adjust_value), so 431 km/h is stored as 429 and windows show 431."""
	def shown(units: int) -> int:
		return (10 * units * 103 >> 6) // 16  # OpenTTD's ConvertKmhishSpeedToDisplaySpeed for km/h

	units = round(kmh * 1.6 / 1.609344)
	while shown(units) > kmh:
		units -= 1
	lower = units
	while shown(units) < kmh:
		units += 1
	return lower if kmh - shown(lower) < shown(units) - kmh else units


def top_speed(line: tuple[str, str, list[str], list[str]]) -> int:
	"""A train's top speed, its slowest car's."""
	return min(item.figure.speed for item, _ in line_items(line))


def platform(line: tuple[str, str, list[str], list[str]]) -> int:
	"""The tiles a line's train fills. A full length car is half a tile."""
	return math.ceil(sum(car.length for _, car in line_items(line)) / 16)


def expected_loads(line: tuple[str, str, list[str], list[str]]) -> dict[str, int]:
	"""What a line's train carries of each label: a train of one label refitted to it, the mixed train each wagon's default."""
	if len(line[3]) == 1:
		label = line[3][0]
		return {label: sum(car.capacities.get(label, 0) for _, car in line_items(line))}
	loads: dict[str, int] = {}
	for _, car in line_items(line):
		if car.capacities:
			cargo = next(iter(car.capacities))
			loads[cargo] = loads.get(cargo, 0) + car.capacities[cargo]
	return {label: loads[label] for label in line[3]}


def lines_nut() -> str:
	roster = [[train.name, list(train.capacities)] for train in ROSTER]
	lines = [[*line, platform(line)] for line in LINES]
	speeds = [[*line, platform(line)] for line in SPEEDS]
	width = 2 * max(platform(line) for line in SPEEDS) + SPEED_GAP + 4
	units = [train.name for train in ROSTER if train.engine and train.engine.own_kind]
	wagons = [train.name for train in ROSTER if train.wagon]
	locomotives = [train.name for train in ROSTER if train.engine and not train.engine.own_kind]
	return ("// Written by train_line.py.\n"
		f"ROSTER <- [\n{''.join(f'\t{squirrel(entry)},\n' for entry in roster)}];\n"
		f"LINES <- [\n{''.join(f'\t{squirrel(line)},\n' for line in lines)}];\n"
		f"SPEEDS <- [\n{''.join(f'\t{squirrel(line)},\n' for line in speeds)}];\n"
		f"SPEED_GAP <- {SPEED_GAP};\nWIDTH <- {width};\nUNITS <- {squirrel(units)};\nWAGONS <- {squirrel(wagons)};\n"
		f"LOCOMOTIVES <- {squirrel(locomotives)};\n")


def month_script(month: int) -> str:
	out = []
	if month < MONTHS:
		for n, line in enumerate(LINES):
			for label, units in expected_loads(line).items():
				out.append(f"peeps_supply station L{n}A {label} {SUPPLY_LOADS * units}")
		for n, line in enumerate(SPEEDS):
			for label, units in expected_loads(line).items():
				out.append(f"peeps_supply station S{n}A {label} {SUPPLY_LOADS * units}")
	out.append(f"schedule on-next-calendar-month scripts/m{month + 1}.scr")
	return "\n".join(out) + "\n"


def expected_engine(train: trains.Train) -> dict[str, int]:
	"""The purchase list's figures the generator gives an item, in the AI's units: pounds rounded down, a year of 365 days of
	running, whole tonnes, hp, km/h and years. A unit's weight is both cars'. The API gives a wagon no power or life."""
	car_t = math.floor(train.weight_t + 0.5)  # nmlc rounds a half tonne up, as the ICE 3's 204.5 t
	weight = car_t * (2 if train.engine and train.engine.unit else 1)
	return {
		"price": math.floor(trains.in_game(train.price_base, train.cost_factor)),
		"running": math.floor(trains.in_game(train.running_base, train.running_factor)),
		"weight": weight,
		"power": train.engine.power_hp if train.engine else -1,
		"speed": train.figure.speed,
		"life": round(train.figure.real.life.years) if train.engine else 0,
		"wagon": 1 if train.wagon else 0,
	}


def check(lines: list[str]) -> list[str]:
	"""What differs from the generator or never happened, from TrainLine's sold, engine, refits, capacity, running, full and emptied lines."""
	errors = [line for line in lines if line.startswith("failed")]
	log = logged(lines)
	sold = sorted(line.split("|", 1)[1] for line in lines if line.startswith("sold|"))
	if sold != sorted(BY_NAME):
		errors.append(f"sold {sorted(set(sold) - set(BY_NAME))}, not sold {sorted(set(BY_NAME) - set(sold))}")
	for train in ROSTER:
		engine = log.get(("engine", train.name), [""])[0]
		got = {key: int(value) for key, value in (pair.split() for pair in engine.split("|") if pair)}
		want = expected_engine(train)
		if got.get("speed", 0) == game_speed(want["speed"]):
			got["speed"] = want["speed"]
		if got != want:
			errors.append(f"{train.name} engine {got} not {want}")
		# The AI's running is whole pounds a year of 365 days, so the game's own figure, which the generator gives, is weighed.
		# Each can miss its figure by half a factor step, a unit's running by a whole one, since its factor is even.
		priced = train.priced
		unit = 2 if train.engine and train.engine.unit else 1
		carried = {label: sum(car.capacities.get(label, 0) for car in train.cars) for label in train.capacities}
		price_step = trains.price_step(train.price_base)
		running_step = trains.in_game(train.running_base, 1) * trains.RUNNING_YEAR
		running = trains.in_game(train.running_base, train.running_factor) * trains.RUNNING_YEAR
		if abs(got.get("price", 0) - priced.price) > price_step / 2 + 1 or abs(running - train.running) > running_step * unit / 2:
			errors.append(f"{train.name} price {got.get('price')} or running {running:.0f} more than half a step off figures.py's"
				f" {priced.price:.0f} and {train.running:.0f}")
		if log.get(("wrongrefit", train.name), [""]) != [""]:
			errors.append(f"{train.name} refitted to {log.get(('wrongrefit', train.name))} outside its list")
		refit_all = log.get(("refitall", train.name), [""])[0]
		if sorted(refit_all.split()) != sorted(train.capacities):
			errors.append(f"{train.name} refits to {refit_all.split()} not {list(train.capacities)}")
		if train.capacities:
			want_refits = "|".join(f"{label} {units}" for label, units in carried.items())
			if log.get(("refits", train.name)) != [want_refits]:
				errors.append(f"{train.name} refits {log.get(('refits', train.name))} not {want_refits}")
	for train in ROSTER:
		if train.engine and train.engine.own_kind and log.get(("couples", train.name)) != ["wagon false|unit true"]:
			errors.append(f"{train.name} couples {log.get(('couples', train.name))}, not to its own kind alone")
		led = [entry for entry in log.get(("led", train.name), []) if entry.endswith(" true")]
		if led:
			errors.append(f"{train.name} runs behind {led}")
	for n, line in enumerate(LINES):
		name = line[0]
		loads = "|".join(f"{label} {units}" for label, units in expected_loads(line).items())
		if log.get(("capacity", name)) != [loads]:
			errors.append(f"{name} carries {log.get(('capacity', name))} not {loads}")
		fills = [entry.split("|", 1)[1] for entry in log.get(("full", name), [])]
		if not fills or any(fill != loads for fill in fills):
			errors.append(f"{name} filled {fills} not {loads}")
		# A train in play pays its items' purchase list running, up to a pound more for each car that pays, as the list rounds each
		# down. A unit's two cars pay, a fixed train's front cab alone.
		running_parts = sum(int(log.get(("engine", item.name), ["price 0|running 0"])[0].split("|")[1].split()[1])
			for item in [BY_NAME[line[1]], *(BY_NAME[wagon] for wagon in line[2])])
		running_play = log.get(("running", name), ["-1"])[0]
		paying = sum(2 if item.engine and item.engine.unit else 1 for item in [BY_NAME[line[1]], *(BY_NAME[wagon] for wagon in line[2])])
		if not 0 <= int(running_play) - running_parts <= paying:
			errors.append(f"{name} runs {running_play} a year in play, its cars {running_parts}")
		emptied = [entry.split("|")[1] for entry in log.get(("emptied", name), [])]
		if len(emptied) < len(fills) - 1 or not emptied or any(where != f"L{n}B" for where in emptied):
			errors.append(f"{name} emptied at {emptied}, not L{n}B")
	for line in SPEEDS:
		run = speed_run(log, line)
		if run is None:
			errors.append(f"{line[0]} logged no speed run")
			continue
		if run["top"] < game_speed(top_speed(line)):
			errors.append(f"{line[0]} reached {run['top']} km/h, not {top_speed(line)}")
		loads = "|".join(f"{label} {units}" for label, units in expected_loads(line).items())
		if run["load"] != loads:
			errors.append(f"{line[0]} ran with {run['load']}, not full at {loads}")
	return errors


def speed_run(log: dict[tuple[str, str], list[str]], line: tuple[str, str, list[str], list[str]]) -> dict | None:
	"""A speed run's top speed, ticks and tiles to it and its load, from TrainLine's speed line."""
	entry = log.get(("speed", line[0]))
	if not entry:
		return None
	fields = entry[0].split("|")
	run: dict = {key: int(value) for key, value in (field.split() for field in fields[:3])}
	run["load"] = "|".join(fields[3:])
	return run


def speed_table(lines: list[str]) -> None:
	"""Prints each speed run, and each train whose cars hold it under its locomotive's speed."""
	log = logged(lines)
	print(f"{'speed run':48} {'top':>4} {'of':>4} {'ticks':>6} {'s':>6} {'tiles':>6}")
	for line in SPEEDS:
		run = speed_run(log, line)
		if run is None:
			continue
		print(f"{line[0]:48} {run['top']:>4} {top_speed(line):>4} {run['ticks']:>6} {run['ticks'] * TICK_SECONDS:>6.0f} {run['tiles']:>6}")
		engine_speed = BY_NAME[line[1]].figure.speed
		if top_speed(line) < engine_speed:
			print(f"  held to {top_speed(line)} km/h by its cars, under the engine's {engine_speed}")


LATE = next(train for train in ROSTER if train.engine and train.engine.sold_from)
# An item sold from any game's first day on the late item's track, whose depot the intro AI builds.
INTRO_TRACK = next(train.name for train in ROSTER if train.engine and train.engine.maglev and not train.engine.sold_from)


def intro_run(work: Path, binary: Path, start_year: int, max_length: int, longer: int, months: int) -> list[str]:
	"""Plays a small map from 1 January of @p start_year, while the TrainIntro AI tries each day to buy LATE, and returns its
	log lines.

	Args:
		max_length: vehicle.max_train_length from the start.
		longer: the month after the start from which it is a tile more.
		months: the months the game runs.
	"""
	run = run_dir(work)
	install(run, binary, "TrainIntro", "intro.nut",
		f"LATE <- {squirrel(LATE.name)};\nTRACK <- {squirrel(INTRO_TRACK)};\n")
	config = (CONFIG.replace("map_x = 9", "map_x = 6").replace("map_y = 9", "map_y = 6")
		.replace("starting_year = 2030", f"starting_year = {start_year}")
		.replace("max_train_length = 64", f"max_train_length = {max_length}\nvehicle_intro_randomisation = true"))
	(run / "x.cfg").write_text(config + QUIET_NEWS)
	(run / "scripts" / "game_start.scr").write_text("start_ai TrainIntro\nschedule on-next-calendar-month scripts/m1.scr\n")
	for month in range(1, months):
		change = f"setting vehicle.max_train_length {max_length + 1}\n" if month == longer else ""
		(run / "scripts" / f"m{month}.scr").write_text(f"{change}schedule on-next-calendar-month scripts/m{month + 1}.scr\n")
	(run / "scripts" / f"m{months}.scr").write_text("quit\n")
	return play(run, binary, "TRAININTRO ")


def intro_check(work: Path, binary: Path) -> list[str]:
	"""Checks LATE's sale date in two games. In the game from 2028, too late for the engine to draw a later introduction,
	max_train_length starts at 7 tiles and turns 8 in February 2030. In the game from 2020, the engine keeps the date of an
	item with no preview. Prints what each logged and returns what is wrong."""
	sold_from = f"{LATE.engine.sold_from}-01-01"
	errors = []
	near = intro_run(work / "intro_near", binary, LATE.engine.sold_from - 2, 7, 25, 26)
	buys = [line.split("|")[1:] for line in near if line.startswith("buy|")]
	sold = [(date, length, outcome) for date, length, outcome in buys if outcome != "not sold"]
	early = [date for date, _, _ in sold if date < sold_from]
	if early or not sold or sold[0][0] != sold_from:
		errors.append(f"{LATE.name} in a game from {LATE.engine.sold_from - 2} sold from {sold[0][0] if sold else 'never'}, not {sold_from}")
	print(f"{LATE.name}, game from {LATE.engine.sold_from - 2}:", "; ".join(" ".join(buy) for buy in buys))
	if not any(length == "max 8" and outcome.startswith("bought") for _, length, outcome in sold):
		errors.append(f"{LATE.name} not bought at max_train_length 8")
	far = intro_run(work / "intro_far", binary, 2020, 64, 0, 121)
	drawn = next((line.split("|")[1] for line in far if line.startswith("intro|")), "never")
	first = next((line.split("|")[1] for line in far if line.startswith("buy|") and not line.endswith("not sold")), "never")
	print(f"{LATE.name}, game from 2020: introduced {drawn}, sold from {first}")
	if first != sold_from:
		errors.append(f"{LATE.name} in a game from 2020 sold from {first}")
	return errors


def install(run: Path, binary: Path, ai: str, nut: str, text: str) -> None:
	"""Copies the sets, the game's compat scripts and the AI with its written table into a run dir."""
	(run / "newgrf" / "peeps_industries.grf").write_bytes((ROOT / "industryset" / "build" / "peeps_industries.grf").read_bytes())
	(run / "newgrf" / GRF.name).write_bytes(GRF.read_bytes())
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		(run / "ai" / compat.name).write_bytes(compat.read_bytes())
	shutil.copytree(HERE / "vehicle_game" / ai, run / "ai" / ai)
	(run / "ai" / ai / nut).write_text(text)


def play(run: Path, binary: Path, tag: str) -> list[str]:
	"""Runs the game headless in a run dir until a script quits it, and returns the AI's lines tagged @p tag."""
	command = [str(binary), "-x", "-c", str(run / "x.cfg"), "-g", "-G", "7", "-v", "null:until_exit", "-s", "null", "-m", "null", "-d", "script=4"]
	env = {**os.environ, "PEEPS_TEST": "1"}
	with (run / "play.log").open("w") as log:
		subprocess.run(command, cwd=run, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900, check=True)
	return [line.split(tag, 1)[1] for line in (run / "play.log").read_text(errors="replace").splitlines() if tag in line]


def main() -> None:
	if len(sys.argv) not in (2, 3, 4) or "PEEPS_BINARY" not in os.environ:
		raise SystemExit("usage: PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run train_line.py <work dir> [months] [proof dir]")
	global MONTHS
	MONTHS = int(sys.argv[2]) if len(sys.argv) >= 3 else MONTHS
	proof = Path(sys.argv[3]).resolve() if len(sys.argv) == 4 else ROOT / "art" / "trains"
	display = shot_display()
	work = Path(sys.argv[1]).resolve()
	run = run_dir(work)
	binary = Path(os.environ["PEEPS_BINARY"]).resolve()
	install(run, binary, "TrainLine", "lines.nut", lines_nut())
	(run / "x.cfg").write_text(CONFIG + QUIET_NEWS)
	(run / "scripts" / "game_start.scr").write_text("peeps_drivers waive\nstart_ai TrainLine\nschedule on-next-calendar-month scripts/m1.scr\n")
	for month in range(1, MONTHS + 1):
		(run / "scripts" / f"m{month}.scr").write_text(month_script(month))
	(run / "scripts" / f"m{MONTHS + 1}.scr").write_text("save trainline\nquit\n")
	lines = play(run, binary, "TRAINLINE ")
	for line in LINES:
		fills = [entry for entry in lines if entry.startswith(f"full|{line[0]}|")]
		empties = [entry for entry in lines if entry.startswith(f"emptied|{line[0]}|")]
		print(f"{line[0]:36} filled {len(fills)} times, emptied {len(empties)}")
	speed_table(lines)
	errors = check(lines)
	depots = {}
	for entry in lines:
		if entry.startswith("line|"):
			parts = entry.split("|")
			x, y = parts[3].split()[1:]
			depots[parts[1]] = (int(x), int(y))
	if not (run / "save" / "trainline.sav").exists():
		errors.append("no end save")
	else:
		places = {name: (tile, tile) for name, tile in depots.items()}
		errors += shoot(run, binary, display, run / "save" / "trainline.sav", "rail", places, proof,
			PURCHASE_GROW, DEPOT_GROW)
	errors += intro_check(work, binary)
	print(f"wrong ({len(errors)}):", "; ".join(errors) or "none")
	if errors:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
