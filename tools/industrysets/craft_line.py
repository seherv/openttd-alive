# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Checks the mod's ship or aircraft set in game: `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run craft_line.py
<ship|air> <work dir> [months] [proof dir]`.

Loads shipset/build/peeps_ships.grf or aircraftset/build/peeps_aircraft.grf (run `make` in the set first) on a flat map,
headless. The CraftLine AI gives each item a straight line of its own: a canal with a dock at each end for a ship, two commuter
airports for a small plane and two city airports for a large one. It buys every item alone in a depot and logs its purchase list
figures and its capacity in each refit. Each vehicle full loads its default cargo, and an airliner its hold's mail too, at its
first stop, which the month scripts supply (peeps_supply), and unloads at the far one. A ship check deepens every tile a month
before the first supply, since a 4 m canal stops the sea ships. Planes run extra lines: an airliner that finds only mail waiting and takes it
without full loading, and freighters refit to each cargo they gained beyond the box, reefer and mail ones. A copy of each
vehicle stays in the line's depot. The last month supplies nothing, so the vehicles end waiting at their first stop. The end
save then loads with the GUI on SHOT_DISPLAY (default :77, an X server started first), where xdotool opens the purchase list and
each line's depot or hangar and shoots each line. The proof dir (default art/ships or art/aircraft) gets ingame_purchase.png,
ingame_depots.png and ingame_lines.png, each doubled. Exits 1 unless only the set's items are sold, each item's figures,
capacities and refits are the generator's, its price and running are within half a factor step of figures.py, each ship pays its
purchase list running in play and each plane every flight phase's share of it, and each line's vehicle filled to its watched
loads and emptied at its far stop. Takes about three minutes.
"""
import importlib
import math
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from types import ModuleType

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path[:0] = [str(ROOT / "shipset" / "tools"), str(ROOT / "aircraftset" / "tools")]

from line_shots import QUIET_NEWS, logged, run_dir, shoot, shot_display, squirrel  # noqa: E402

MONTHS = 4
SUPPLY_LOADS = 2  # loads supplied each month, since peeps_supply scales by the station's rating
# Cargos the freighters gained beside the box, reefer and mail cargos (DESIGN.md Vehicle set, Slice 5): the ATR 42-300F
# carries each on a line of its own and the 747 one of them.
NEW_FREIGHT = ("CHEM", "RUBR", "MILK", "GLAS", "STEL", "LVST")
MAIL_ONLY = "ATR 42-300"  # the airliner that finds only mail at its first stop
# Full loading vehicles wait at their first stop for the same supply, so each fills within this many ticks of the first. A
# plane's hold left at the engine's quarter speed filled 2,000 ticks late.
FILL_SLACK = 200
DEEPEN_LOG = "deepen.log"  # the console output of a ship check's deepening
WEAR_SLACK = 0.01  # how far wear may raise a running cost over the check's months


@dataclass(frozen=True)
class Mode:
	"""A set the check runs: its generator, its build, its base prices and how its game and shots are set up."""

	tools: str  # the set's generator module, read from its tools/ only when its mode runs
	grf: Path
	proof: Path
	price_base: str
	running_base: str
	map_size: tuple[int, int]  # log2 of the map's sides
	speed_slack: int  # km/h a speed can read off its figure, from the speed property's unit
	purchase_grow: tuple[int, int]
	depot_grow: tuple[int, int]
	water_dm: int = 0  # set on every tile a month before the supply starts, since a 4 m canal stops a ship deeper than 3.5 m

	@property
	def generator(self) -> ModuleType:
		return importlib.import_module(self.tools)


MODES = {
	"ship": Mode("ships", ROOT / "shipset" / "build" / "peeps_ships.grf", ROOT / "art" / "ships", "BuildVehicleShip", "RunningShip",
		(8, 8), 1, (0, 260), (0, 0), water_dm=200),
	"air": Mode("aircraft", ROOT / "aircraftset" / "build" / "peeps_aircraft.grf", ROOT / "art" / "aircraft", "BuildVehicleAircraft",
		"RunningAircraft", (9, 9), 12, (0, 220), (0, 0)),
}


@dataclass(frozen=True)
class Line:
	"""A line the check runs: its item, the label its vehicle is refit to, whether it full loads at its first stop, the loads
	it is watched for and what each month supplies there."""

	item: object
	label: str
	full_load: bool
	loads: dict[str, int]
	supply: dict[str, int]


def hold(item) -> dict[str, int]:
	"""An airliner's mail hold beside its main cargo, by label."""
	return getattr(item, "hold", {})


def lines(mode: Mode) -> list[Line]:
	"""One line per item for its default cargo and hold, then a plane set's extra lines."""
	roster = mode.generator.roster()
	out = []
	for item in roster:
		loads = {item.cargo: item.capacities[item.cargo], **hold(item)}
		out.append(Line(item, item.cargo, True, loads, {label: SUPPLY_LOADS * units for label, units in loads.items()}))
	if mode.tools != "aircraft":
		return out
	named = {item.name: item for item in roster}
	airliner = named[MAIL_ONLY]
	out.append(Line(airliner, airliner.cargo, False, hold(airliner), {label: SUPPLY_LOADS * units for label, units in hold(airliner).items()}))
	refits = [(named["ATR 42-300F"], label) for label in NEW_FREIGHT] + [(named["Boeing 747-400 BCF"], "STEL")]
	for freighter, label in refits:
		units = freighter.capacities[label]
		out.append(Line(freighter, label, True, {label: units}, {label: SUPPLY_LOADS * units}))
	return out


CONFIG = """[game_creation]
map_x = {map_x}
map_y = {map_y}
starting_year = 2023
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
# A permissive council allows any number of airports in a town.
town_council_tolerance = 3
[vehicle]
plane_speed = 1
plane_crashes = 0
[construction]
extra_tree_placement = 0
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
day_length_factor = 1
[gui]
autosave = off
autosave_interval = 0
[misc]
display_opt = FULL_ANIMATION|FULL_DETAIL
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
peeps_industries.grf =
{grf} =
"""


def lines_nut(mode: Mode) -> str:
	roster = mode.generator.roster()
	entries = [[item.name, list(item.capacities)] for item in roster]
	rows = []
	for line in lines(mode):
		large = "true" if line.item.figure.city_airport else "false"
		full_load = "true" if line.full_load else "false"
		rows.append(f"[{squirrel(line.item.name)}, {squirrel(line.label)}, {large}, {full_load}, {squirrel(list(line.loads))},"
			f" {squirrel(list(line.loads.values()))}]")
	air = "true" if mode.tools == "aircraft" else "false"
	return ("// Written by craft_line.py.\n"
		f"AIR <- {air};\n"
		f"ROSTER <- [\n{''.join(f'\t{squirrel(entry)},\n' for entry in entries)}];\n"
		f"LINES <- [\n{''.join(f'\t{row},\n' for row in rows)}];\n")


def month_script(mode: Mode, month: int) -> str:
	out = []
	if month < MONTHS:
		for n, line in enumerate(lines(mode)):
			out += [f"peeps_supply station L{n}A {label} {amount}" for label, amount in line.supply.items()]
	out.append(f"schedule on-next-calendar-month scripts/m{month + 1}.scr")
	return "\n".join(out) + "\n"


def expected_engine(mode: Mode, item) -> dict[str, int]:
	"""The purchase list's figures the generator gives an item, in the AI's units: pounds rounded down, a year of 365 days of
	running, km/h, years and its default cargo's units."""
	generator = mode.generator
	return {
		"price": math.floor(generator.in_game(mode.price_base, item.cost_factor)),
		"running": math.floor(generator.in_game(mode.running_base, item.running_factor)),
		"speed": item.figure.speed,
		"life": round(item.figure.real.life.years),
		"capacity": item.capacities[item.cargo],
		"large": 1 if item.figure.city_airport else 0,
	}


def check(mode: Mode, log_lines: list[str]) -> list[str]:
	"""What differs from the generator or never happened. Reads CraftLine's sold, engine and refits lines per item, and its
	capacity, running, full and emptied lines per line."""
	generator = mode.generator
	roster = generator.roster()
	errors = [line for line in log_lines if line.startswith("failed")]
	log = logged(log_lines)
	sold = sorted(line.split("|", 1)[1] for line in log_lines if line.startswith("sold|"))
	if sold != sorted(item.name for item in roster):
		names = {item.name for item in roster}
		errors.append(f"sold {sorted(set(sold) - names)}, not sold {sorted(names - set(sold))}")
	for item in roster:
		engine = log.get(("engine", item.name), [""])[0]
		got = {key: int(value) for key, value in (pair.split() for pair in engine.split("|") if pair)}
		want = expected_engine(mode, item)
		# The game keeps speeds in its own units, rounded to the nearest, so a speed reads up to a unit off its figure.
		if abs(got.get("speed", 0) - want["speed"]) <= mode.speed_slack:
			got["speed"] = want["speed"]
		if got != want:
			errors.append(f"{item.name} engine {got} not {want}")
		priced = item.priced
		price_step = generator.price_step(mode.price_base)
		running_step = generator.in_game(mode.running_base, 1) * generator.RUNNING_YEAR
		running = generator.in_game(mode.running_base, item.running_factor) * generator.RUNNING_YEAR
		if abs(got.get("price", 0) - priced.price) > price_step / 2 + 1 or abs(running - item.running) > running_step / 2:
			errors.append(f"{item.name} price {got.get('price')} or running {running:.0f} more than half a step off figures.py's"
				f" {priced.price:.0f} and {item.running:.0f}")
		refit_all = log.get(("refitall", item.name), [""])[0]
		if sorted(refit_all.split()) != sorted(item.capacities):
			errors.append(f"{item.name} refits to {refit_all.split()} not {list(item.capacities)}")
		want_refits = "|".join(f"{label} {units}" for label, units in item.capacities.items())
		if log.get(("refits", item.name)) != [want_refits]:
			errors.append(f"{item.name} refits {log.get(('refits', item.name))} not {want_refits}")
	purchase_running = {item.name: expected_engine(mode, item)["running"] for item in roster}
	first_fills = {}
	for n, line in enumerate(lines(mode)):
		tag = f"L{n}"
		what = f"{tag} {line.item.name} ({line.label})"
		loads = "|".join(f"{label} {units}" for label, units in line.loads.items())
		if log.get(("capacity", tag)) != [f"{line.item.name}|{loads}"]:
			errors.append(f"{what} carries {log.get(('capacity', tag))} not {loads}")
		fills = [entry.split("|", 1)[1] for entry in log.get(("full", tag), [])]
		if not fills or any(fill != loads for fill in fills):
			errors.append(f"{what} filled {fills} not {loads}")
		if line.full_load and fills:
			first_fills[what] = int(log[("full", tag)][0].split("|", 1)[0])
		running_play = sorted(int(entry) for entry in log.get(("running", tag), []))
		running_want = {purchase_running[line.item.name]}
		running_optional = set()
		if hasattr(generator, "phase_factors"):
			# A plane's running follows its flight phase, the purchase list's figure only on take-off and climb.
			factor = line.item.running_factor
			running_want = {math.floor(generator.in_game(mode.running_base, phase)) for phase in generator.phase_factors(factor)}
			# A plane holds only while another uses the runway, so the holding pattern's figure may never show.
			holding = generator.phase_factor(factor, generator.HOLDING_PERCENT)
			running_optional = {math.floor(generator.in_game(mode.running_base, holding))}
		# Wear raises a vehicle's running cost a little as it works.
		worn = [cost for cost in running_play if not any(want <= cost <= want * (1 + WEAR_SLACK) for want in running_want)]
		unseen = [want for want in running_want - running_optional
			if not any(want <= cost <= want * (1 + WEAR_SLACK) for cost in running_play)]
		if worn or unseen:
			errors.append(f"{what} runs {running_play} a year in play, not {sorted(running_want)}")
		emptied = [entry.split("|")[1] for entry in log.get(("emptied", tag), [])]
		if len(emptied) < len(fills) - 1 or not emptied or any(where != f"L{n}B" for where in emptied):
			errors.append(f"{what} emptied at {emptied}, not L{n}B")
	earliest = min(first_fills.values(), default=0)
	errors += [f"{what} filled at tick {tick}, {tick - earliest} after the first line" for what, tick in first_fills.items()
		if tick - earliest > FILL_SLACK]
	return errors


def deepen_errors(run: Path, log_lines: list[str]) -> list[str]:
	"""Why the ships may have met 4 m canals: a depth set that changed no water, or lines still building into February."""
	errors = []
	deepen_log = run / DEEPEN_LOG
	deepened = re.search(r"shipdepth,set,(\d+) ", deepen_log.read_text()) if deepen_log.exists() else None
	if deepened is None or int(deepened[1]) == 0:
		errors.append("peeps_shipdepth deepened no water")
	ready = next((line for line in log_lines if line.startswith("ready|")), "ready|none")
	if ready != "ready|1":
		errors.append(f"lines built by month {ready.split('|')[1]}, after the deepening")
	return errors


def main() -> None:
	if len(sys.argv) not in (3, 4, 5) or sys.argv[1] not in MODES or "PEEPS_BINARY" not in os.environ:
		raise SystemExit("usage: PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run craft_line.py <ship|air> <work dir> [months] [proof dir]")
	global MONTHS
	mode = MODES[sys.argv[1]]
	MONTHS = int(sys.argv[3]) if len(sys.argv) >= 4 else MONTHS
	proof = Path(sys.argv[4]).resolve() if len(sys.argv) == 5 else mode.proof
	display = shot_display()
	run = run_dir(Path(sys.argv[2]).resolve())
	binary = Path(os.environ["PEEPS_BINARY"]).resolve()
	(run / "newgrf" / "peeps_industries.grf").write_bytes((ROOT / "industryset" / "build" / "peeps_industries.grf").read_bytes())
	(run / "newgrf" / mode.grf.name).write_bytes(mode.grf.read_bytes())
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		(run / "ai" / compat.name).write_bytes(compat.read_bytes())
	shutil.copytree(HERE / "vehicle_game" / "CraftLine", run / "ai" / "CraftLine")
	(run / "ai" / "CraftLine" / "lines.nut").write_text(lines_nut(mode))
	config = CONFIG.format(map_x=mode.map_size[0], map_y=mode.map_size[1], grf=mode.grf.name)
	(run / "x.cfg").write_text(config + QUIET_NEWS)
	first = "m1.scr"
	if mode.water_dm:
		first = "deepen.scr"
		edge_x, edge_y = ((1 << side) - 1 for side in mode.map_size)
		deepen = (f"script {DEEPEN_LOG}\npeeps_shipdepth set 0 0 {edge_x} {edge_y} {mode.water_dm}\nscript\n"
			"schedule on-next-calendar-month scripts/m1.scr\n")
		(run / "scripts" / first).write_text(deepen)
	(run / "scripts" / "game_start.scr").write_text(f"peeps_drivers waive\nstart_ai CraftLine\nschedule on-next-calendar-month scripts/{first}\n")
	for month in range(1, MONTHS + 1):
		(run / "scripts" / f"m{month}.scr").write_text(month_script(mode, month))
	(run / "scripts" / f"m{MONTHS + 1}.scr").write_text("save craftline\nquit\n")
	command = [str(binary), "-x", "-c", str(run / "x.cfg"), "-g", "-G", "7", "-v", "null:until_exit", "-s", "null", "-m", "null",
		"-d", "script=4"]
	with (run / "play.log").open("w") as log:
		subprocess.run(command, cwd=run, env={**os.environ, "PEEPS_TEST": "1"}, stdout=log, stderr=subprocess.STDOUT, timeout=900,
			check=True)
	log_lines = [line.split("CRAFTLINE ", 1)[1] for line in (run / "play.log").read_text(errors="replace").splitlines()
		if "CRAFTLINE " in line]
	for n, line in enumerate(lines(mode)):
		fills = [entry for entry in log_lines if entry.startswith(f"full|L{n}|")]
		empties = [entry for entry in log_lines if entry.startswith(f"emptied|L{n}|")]
		print(f"L{n:<3}{line.item.name:22}{line.label:6}filled {len(fills)} times, emptied {len(empties)}")
	errors = check(mode, log_lines)
	if mode.water_dm:
		errors += deepen_errors(run, log_lines)
	# Shots show each item's own line, the first one per item.
	shot_tags = {f"L{n}" for n in range(len(mode.generator.roster()))}
	places = {}
	for entry in log_lines:
		if entry.startswith("line|"):
			_, tag, name, depot_text, view_text = entry.split("|")
			if tag in shot_tags:
				places[name] = (tuple(int(v) for v in depot_text.split()[1:]), tuple(int(v) for v in view_text.split()[1:]))
	save = run / "save" / "craftline.sav"
	if not save.exists():
		errors.append("no end save")
	else:
		errors += shoot(run, binary, display, save, sys.argv[1], places, proof, mode.purchase_grow,
			mode.depot_grow)
	print(f"wrong ({len(errors)}):", "; ".join(errors) or "none")
	if errors:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
