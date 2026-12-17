# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Runs every vehicle of the mod's road vehicle set on a line: `PEEPS_BINARY=<frozen build> uv run vehicle_line.py <work dir> [months]`.

Loads vehicleset/build/peeps_road_vehicles.grf (run `make` in vehicleset/ first) on vehicle_game.py's flat map, headless, where
the VehLine AI gives each vehicle a straight road or tram line of its own with a stop at each end. The vehicle full loads at its
first stop, which each month script supplies with every cargo it carries new (peeps_supply), and unloads at the far stop. Checks
that each vehicle filled to the generator's capacity and emptied at its far stop, and that its price, running cost, weight, speed
and working life are the generator's, which follow figures.py. Takes seconds. Exits 1 on any miss.
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

import vehicle_game
from vehicle_game import GRF, MARKER, ROOT

import road_vehicles  # noqa: E402  vehicle_game put vehicleset/tools on the path

import figures  # noqa: E402

VEHICLES = road_vehicles.roster()
LENGTH = 20
MONTHS = 4
# Supplied each month, in loads: peeps_supply scales by the stop's rating, about two thirds at first.
SUPPLY_LOADS = 2
# A year of running costs in the purchase list, which counts a calendar year at day length 28 (figures.YEAR_TICKS), over the
# engine's year of 365 days of 74 ticks.
RUNNING_YEAR = figures.YEAR_TICKS / (road_vehicles.DAYS_IN_YEAR * road_vehicles.DAY_TICKS)
CONFIG = vehicle_game.CONFIG.replace("[difficulty]\n", "[difficulty]\nvehicle_costs = 1\nconstruction_cost = 1\nvehicle_breakdowns = 0\n")


def lines_nut() -> str:
	lines = [f'["{vehicle.name}", [{", ".join(f'"{label}"' for label in road_vehicles.loads_by_cargo(vehicle))}]]' for vehicle in VEHICLES]
	return f"// Written by vehicle_line.py.\nLENGTH <- {LENGTH};\nLINES <- [\n" + "".join(f"\t{line},\n" for line in lines) + "];\n"


def month_script(month: int) -> str:
	out = ["script supply.txt"] if month == 1 else []
	for n, vehicle in enumerate(VEHICLES):
		for label, units in road_vehicles.loads_by_cargo(vehicle).items():
			out.append(f"peeps_supply station L{n}A {label} {SUPPLY_LOADS * units}")
	out.append(f"schedule on-next-calendar-month scripts/m{month + 1}.scr" if month < MONTHS else "quit")
	return "\n".join(out) + "\n"


def expected_engine(vehicle: road_vehicles.Vehicle) -> dict[str, int]:
	"""The purchase list's figures the generator gives a vehicle, in the AI's units: pounds, a year of running, whole tonnes, hp,
	km/h and years."""
	running = road_vehicles.factor(figures.set_running(vehicle.mode, vehicle.figure), road_vehicles.RUNNING_STEP, vehicle.name)
	return {
		"price": road_vehicles.base_price("BuildVehicleRoad") * road_vehicles.cost_factor(vehicle) >> 8,
		"running": road_vehicles.base_price("RunningRoadveh") * running >> 8,
		"weight": round(road_vehicles.empty_weight(vehicle) * 4) // 4,
		"power": vehicle.power_hp,
		"speed": vehicle.figure.speed,
		"life": round(vehicle.figure.real.life.years),
	}


def check(lines: list[str]) -> list[str]:
	"""What differs from the generator or never happened, from VehLine's capacity, engine, full and emptied lines."""
	errors = [line for line in lines if line.startswith("failed")]
	logged: dict[tuple[str, str], list[str]] = {}
	for line in lines:
		if "|" not in line:
			continue
		kind, name, *rest = line.split("|")
		logged.setdefault((kind, name), []).append("|".join(rest))
	for n, vehicle in enumerate(VEHICLES):
		want = road_vehicles.loads_by_cargo(vehicle)
		loads = "|".join(f"{label} {units}" for label, units in want.items())
		if logged.get(("capacity", vehicle.name)) != [loads]:
			errors.append(f"{vehicle.name} carries {logged.get(('capacity', vehicle.name))} not {loads}")
		fills = [entry.split("|", 1)[1] for entry in logged.get(("full", vehicle.name), [])]
		if not fills or any(fill != loads for fill in fills):
			errors.append(f"{vehicle.name} filled {fills} not {loads}")
		emptied = [entry.split("|")[1] for entry in logged.get(("emptied", vehicle.name), [])]
		if len(emptied) < len(fills) - 1 or any(where != f"L{n}B" for where in emptied):
			errors.append(f"{vehicle.name} emptied at {emptied}, not L{n}B")
		engine = logged.get(("engine", vehicle.name), [""])[0]
		got = {key: int(value) for key, value in (pair.split() for pair in engine.split("|") if pair)}
		want_engine = expected_engine(vehicle)
		if got != want_engine:
			errors.append(f"{vehicle.name} engine {got} not {want_engine}")
		priced = figures.priced(vehicle.mode, vehicle.figure)
		price_off = abs(got.get("price", 0) - priced.price) / priced.price
		# Running is the figures' less the fuel the game charges, so a small one can miss it by more than a percent: half
		# a factor step, and the AI's whole pounds.
		running_got = got.get("running", 0) * RUNNING_YEAR
		running_want = figures.set_running(vehicle.mode, vehicle.figure)
		if price_off > 0.012 or abs(running_got - running_want) > road_vehicles.RUNNING_STEP / 2 + RUNNING_YEAR:
			errors.append(f"{vehicle.name} price {price_off:.1%} off figures.py, or running {running_got:.0f} more than half a step off"
				f" its {running_want:.0f}")
	return errors


def main() -> None:
	if len(sys.argv) not in (2, 3) or "PEEPS_BINARY" not in os.environ:
		raise SystemExit("usage: PEEPS_BINARY=<frozen build> uv run vehicle_line.py <work dir> [months]")
	global MONTHS
	MONTHS = int(sys.argv[2]) if len(sys.argv) == 3 else MONTHS
	work = Path(sys.argv[1]).resolve()
	if work.exists() and any(work.iterdir()) and not (work / MARKER).exists():
		raise SystemExit(f"refusing to empty {work}: not a test run dir")
	shutil.rmtree(work, ignore_errors=True)
	run = work / "run"
	for sub in ("scripts", "newgrf", "ai"):
		(run / sub).mkdir(parents=True)
	(work / MARKER).touch()
	binary = Path(os.environ["PEEPS_BINARY"]).resolve()
	(run / "newgrf" / "peeps_industries.grf").write_bytes((ROOT / "industryset" / "build" / "peeps_industries.grf").read_bytes())
	(run / "newgrf" / GRF.name).write_bytes(GRF.read_bytes())
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		(run / "ai" / compat.name).write_bytes(compat.read_bytes())
	shutil.copytree(vehicle_game.HERE / "vehicle_game" / "VehLine", run / "ai" / "VehLine")
	(run / "ai" / "VehLine" / "lines.nut").write_text(lines_nut())
	(run / "x.cfg").write_text(CONFIG)
	(run / "scripts" / "game_start.scr").write_text("peeps_drivers waive\nstart_ai VehLine\nschedule on-next-calendar-month scripts/m1.scr\n")
	for month in range(1, MONTHS + 1):
		(run / "scripts" / f"m{month}.scr").write_text(month_script(month))
	command = [str(binary), "-x", "-c", str(run / "x.cfg"), "-g", "-G", "7", "-v", "null:until_exit", "-s", "null", "-m", "null", "-d", "script=4"]
	env = {**os.environ, "PEEPS_TEST": "1"}
	with (run / "play.log").open("w") as log:
		subprocess.run(command, cwd=run, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900, check=True)
	lines = [line.split("VEHLINE ", 1)[1] for line in (run / "play.log").read_text(errors="replace").splitlines() if "VEHLINE " in line]
	for vehicle in VEHICLES:
		fills = [line.split("|")[2] for line in lines if line.startswith(f"full|{vehicle.name}|")]
		print(f"{vehicle.name:32} filled {len(fills)} times, emptied {sum(line.startswith(f'emptied|{vehicle.name}|') for line in lines)}")
	errors = check(lines)
	print(f"wrong ({len(errors)}):", "; ".join(errors) or "none")
	if errors:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
