# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Checks the mod's road vehicle set in game: `PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run vehicle_game.py <work dir> [proof dir]`.

Loads vehicleset/build/peeps_road_vehicles.grf (run `make` in vehicleset/ first) and plays a flat 512 by 256 map headless while the VehShow AI
levels land away from the town and builds the layout this script plans: a pose grid with a slot of road for each drawn part of each
vehicle facing each of its 8 ways, a strip of each axis where a semi, a light truck, the parcel van and the buses line up behind a
drive-through stop, a third strip where trams of 1 to 4 cars line up, and an L of road for each semi that turns. Trams pose in the
grid on plain road, since tram track's overhead wires draw over them. The AI logs each vehicle's capacity and refit capacities, checked against
the set's generator. The save then loads with the GUI on SHOT_DISPLAY (default :77, an X server started first), where the start script
poses every vehicle (peeps_vehpose), drives each turning semi until its tractor starts the turn (peeps_vehturn) and shoots each part of
the layout at normal zoom (peeps_vehshot), noting where each part draws. Every posed part must draw its sheet's sprite there, pixel for
pixel. The set ships 1x sprites, which the game only repeats at 2x and 4x, so normal zoom shows all there is to see.
Every art folder in SHEETS gets ingame_views.png in the proof dir (default art/): each map view of its rows as the game drew it, doubled,
framed red where pixels differ. road_sizes/ there gets ingame_lineup.png (the line-ups) and ingame_corners.png (semis starting a left
and a right turn), both doubled. Takes about a minute. Exits 1 when a view, a picture, a capacity or a sold vehicle is missing or
wrong, and removes a missing picture's old copy.
"""
import functools
import os
import shutil
import subprocess
import sys
import time
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "vehicleset" / "tools"))

import road_vehicles  # noqa: E402

ART = ROOT / "art"
GRF = ROOT / "vehicleset" / "build" / "peeps_road_vehicles.grf"
MARKER = ".peeps_test_dir"
DIRECTIONS = road_vehicles.DIRECTIONS
TURN_VIEWS = {"N", "E", "S", "W"}
VEHICLES = road_vehicles.roster()
# Every part by its item ID, which the shot notes name it by.
PARTS = {road_vehicles.IDS[part.key]: part for vehicle in VEHICLES for part in vehicle.parts}
# Tiles between pose slots, so no sprite reaches the next slot's.
POSE_PITCH = 3
# The road under a pose slot, as axis steps: straight along a view that drives the axis, a crossing under a turn view.
SLOT_ROADS = {
	"NE": [(1, 0)], "SW": [(1, 0)], "SE": [(0, 1)], "NW": [(0, 1)],
	"N": [(1, 0), (0, 1)], "E": [(1, 0), (0, 1)], "S": [(1, 0), (0, 1)], "W": [(1, 0), (0, 1)],
}
# The first tile row of the band under the pose grid, which holds the turns, the strips and the pose depot.
BAND = 26
# Each turning semi's L: tiles of road from its depot to the corner, and from the corner to the far depot.
TURN_RUN = 4
TURN_BOX = 8
TURNS = [("left", "Curtainsider semi"), ("right", "Curtainsider semi"), ("left", "Milk tank semi"), ("right", "Milk tank semi")]
# What lines up on each strip, front first, with its axis step: the first waits at the stop and the rest queue behind it. Buses
# come last on a road strip, since they cannot call at its truck stop and would drive past a semi in its lay-by.
LINEUPS = {
	"X": (1, 0, ["Curtainsider semi", "Box truck", "Parcel van", "Coach", "Big bus"], False),
	"Y": (0, 1, ["Milk tank semi", "Grocery truck", "Parcel van", "Big bus", "Coach"], False),
	"T": (1, 0, ["Grocery tram, 4 cars", "Tanker tram, 1 car", "Passenger tram, 4 cars", "Passenger tram", "Mail tram"], True),
}
# A strip's far depot and truck stop, in tiles from its near depot.
STRIP = 10
TRUCK_STOP = 8
TRAM_KINDS = ["grocery", "box", "tanker", "milk", "hopper", "flatbed", "livestock"]
# The rows of each art folder's views picture by part. The big bus comes first, so every other vehicle stands beside it.
SHEETS = {
	"semi_boxes": ["big_bus", "curtainsider_semi", "curtainsider_semi_trailer", "reefer_semi_trailer", "multi_temperature_reefer_semi_trailer"],
	"semi_bulk": ["big_bus", "fuel_tank_semi_trailer", "milk_tank_semi_trailer", "tipper_semi_trailer", "flatbed_semi_trailer"],
	road_vehicles.BIG_BUS_ART.folder: ["big_bus"],
	road_vehicles.COACH_ART.folder: ["big_bus", "coach"],
	road_vehicles.E_BUS_ART.folder: ["big_bus", "electric_bus"],
	"light_vans": ["big_bus", "parcel_van"],
	"light_tanks": ["big_bus", "fuel_tanker", "milk_tanker"],
	"light_boxes": ["big_bus", "grocery_truck", "box_truck"],
	"light_stock": ["big_bus", "livestock_truck", "tipper"],
	"light_open": ["big_bus", "flatbed"],
	"trams": ["big_bus", "passenger_tram", "passenger_tram_car", "mail_tram", *(f"{kind}_tram_{suffix}" for kind in TRAM_KINDS for suffix in ("1", "car"))],
}
LABELS = {
	"big_bus": "big bus", "coach": "coach", "electric_bus": "electric bus", "parcel_van": "parcel van", "grocery_truck": "grocery truck", "box_truck": "box truck", "fuel_tanker": "fuel tanker",
	"milk_tanker": "milk tanker", "livestock_truck": "livestock", "tipper": "tipper", "flatbed": "flatbed", "curtainsider_semi": "tractor",
	"curtainsider_semi_trailer": "curtainsider", "reefer_semi_trailer": "reefer", "multi_temperature_reefer_semi_trailer": "multi-temp reefer",
	"fuel_tank_semi_trailer": "fuel tank", "milk_tank_semi_trailer": "milk tank", "tipper_semi_trailer": "tipper trailer",
	"flatbed_semi_trailer": "flatbed trailer", "passenger_tram": "passenger tram", "passenger_tram_car": "its second car",
	"mail_tram": "mail tram",
} | {f"{kind}_tram_1": f"{kind} tram" for kind in TRAM_KINDS} | {f"{kind}_tram_car": f"{kind} 2nd car" for kind in TRAM_KINDS}
# Company colour red, as recolour sprite 779 maps the company ramp 198 to 205. The AI picks red for both colours, so a two
# colour part's second ramp, 80 to 87, maps to red too.
RED = [179, 180, 181, 182, 183, 164, 165, 166]
SECOND_RAMP = range(80, 88)
# Screen pixels round each view in the views picture, and round a line-up's or a turn's vehicles in theirs. Both pictures double them.
CELL = (80, 50)
PAD = 12
LABEL_W = 116
# Seconds the GUI game gets to load, pose and write every shot.
SHOT_WAIT = 120

CONFIG = """[game_creation]
map_x = 9
map_y = 8
starting_year = 1955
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
# Every tick, so the AI's sleeps count game ticks.
competitor_speed = 4
max_loan = 500000000
terrain_type = 0
# Custom, the custom_sea_level share.
quantity_sea_lakes = 4
[construction]
extra_tree_placement = 0
terraform_per_64k_frames = 1073741824
terraform_frame_burst = 32768
clear_per_64k_frames = 1073741824
clear_frame_burst = 32768
[economy]
day_length_factor = 1
[vehicle]
# A queued road vehicle never drives through the one in front, however long it waits.
roadveh_cant_quantum_tunnel = true
[gui]
autosave = off
autosave_interval = 0
[newgrf]
54540301-itl_houses-2.3.tar/itl_houses-2.3/itl_houses.grf =
peeps_industries.grf =
peeps_road_vehicles.grf =
"""
QUIET_NEWS = "[news_display]\n" + "".join(f"{kind} = off\n" for kind in (
	"arrival_player", "arrival_other", "accident", "company_info", "open", "close", "economy", "production_player",
	"production_other", "production_nobody", "advice", "new_vehicles", "acceptance", "subsidies", "general", "people",
	"accident_other", "cargo_flow",
))
# No station or town names, whose labels would cover the line-ups.
QUIET_LABELS = "[misc]\ndisplay_opt = FULL_ANIMATION|FULL_DETAIL\n"

Tile = tuple[int, int]
Box = tuple[int, int, int, int]


@dataclass(frozen=True)
class Pose:
	"""A vehicle bought to pose: its name, the way it faces and each part's tile, a hidden part on the tile of the drawn part before it.
	A tram comes from the tram pose depot."""

	name: str
	direction: str
	tiles: list[Tile]
	tram: bool


@dataclass(frozen=True)
class Strip:
	axis: str
	depot: Tile
	stop: Tile
	far: Tile
	names: list[str]
	tram: bool


@dataclass(frozen=True)
class Turn:
	way: str
	name: str
	depot: Tile
	far: Tile


@dataclass
class Layout:
	"""What VehShow builds and buys, each tile counted from the area's north corner, and the tile rectangle of each shot. Tram
	track, depots and stops are built apart from the road ones."""

	size: Tile
	roads: list[tuple[Tile, Tile]]
	depots: list[tuple[Tile, Tile]]
	stops: list[tuple[Tile, Tile]]
	tram_roads: list[tuple[Tile, Tile]]
	tram_depots: list[tuple[Tile, Tile]]
	tram_stops: list[tuple[Tile, Tile]]
	pose_depot: Tile
	tram_pose_depot: Tile
	poses: list[Pose]
	strips: list[Strip]
	turns: list[Turn]
	shots: dict[str, tuple[Tile, Tile]]


def plan() -> Layout:
	"""The pose grid, a row a drawn part along x and a column a direction along y, then the band of turns, strips and pose depot."""
	built: dict[bool, tuple[list[tuple[Tile, Tile]], list[tuple[Tile, Tile]], list[tuple[Tile, Tile]]]] = {False: ([], [], []), True: ([], [], [])}
	poses = []
	row = 0
	for vehicle in VEHICLES:
		drawn = [n for n, part in enumerate(vehicle.parts) if part.art]
		tram = vehicle.parts[0].tram
		for column, direction in enumerate(DIRECTIONS):
			slots = {n: (1 + POSE_PITCH * (row + k), 1 + POSE_PITCH * column) for k, n in enumerate(drawn)}
			tiles: list[Tile] = []
			for n in range(len(vehicle.parts)):
				tiles.append(slots[n] if n in slots else tiles[-1])
			poses.append(Pose(vehicle.name, direction, tiles, tram))
			# Trams pose on plain road too, since tram track's overhead wires draw over them.
			built[False][0].extend(((x - dx, y - dy), (x + dx, y + dy)) for x, y in slots.values() for dx, dy in SLOT_ROADS[direction])
		row += len(drawn)
	roads, depots, stops = built[False]
	grid = (POSE_PITCH * row, POSE_PITCH * len(DIRECTIONS))

	turns = []
	for k, (way, name) in enumerate(TURNS):
		x0, y0 = TURN_BOX * k, BAND + TURN_RUN + 1
		corner = (x0 + 1 + TURN_RUN, y0)
		# Driving down x, a left turn heads down y.
		side = 1 if way == "left" else -1
		arm = (corner[0], y0 + side * TURN_RUN)
		far = (corner[0], y0 + side * (TURN_RUN + 1))
		roads += [((x0 + 2, y0), corner), (corner, arm)]
		depots += [((x0 + 1, y0), (x0 + 2, y0)), (far, arm)]
		turns.append(Turn(way, name, (x0 + 1, y0), far))

	strips = []
	x = TURN_BOX * len(TURNS) + 2
	for axis, (dx, dy, names, tram) in LINEUPS.items():
		start = (x, BAND + 2) if dx else (x + 2, BAND)
		at = [(start[0] + dx * n, start[1] + dy * n) for n in range(STRIP + 1)]
		strips.append(Strip(axis, at[0], at[TRUCK_STOP], at[STRIP], names, tram))
		strip_roads, strip_depots, strip_stops = built[tram]
		strip_roads.append((at[1], at[STRIP - 1]))
		strip_depots += [(at[0], at[1]), (at[STRIP], at[STRIP - 1])]
		strip_stops.append((at[TRUCK_STOP], at[TRUCK_STOP + 1]))
		x += STRIP + 4 if dx else 6
	pose_depot = (x + 2, BAND + 4)
	depots.append((pose_depot, (pose_depot[0] + 1, pose_depot[1])))
	tram_pose_depot = (x + 2, BAND + 6)
	built[True][1].append((tram_pose_depot, (tram_pose_depot[0] + 1, tram_pose_depot[1])))

	shots = {
		"poses": ((0, 0), (grid[0] - 1, grid[1] - 1)),
		"turns": ((0, BAND), (TURN_BOX * len(TURNS) - 1, BAND + 2 * TURN_RUN + 2)),
	}
	shots |= {f"lineup_{strip.axis.lower()}": (strip.depot, strip.far) for strip in strips}
	# A tile to spare on the far edges, whose south corners levelling leaves sloped.
	size = (max(grid[0], pose_depot[0] + 2) + 1, BAND + max(2 * TURN_RUN + 3, STRIP + 1) + 1)
	names = {vehicle.name for vehicle in VEHICLES}
	assert all(name in names for strip in strips for name in strip.names), "a line-up names a vehicle the set lacks"
	assert all(turn.name in names for turn in turns), "a turn names a vehicle the set lacks"
	return Layout(size, roads, depots, stops, *built[True], pose_depot, tram_pose_depot, poses, strips, turns, shots)


def nut_tile(tile: Tile) -> str:
	return f"[{tile[0]}, {tile[1]}]"


def nut_list(items: list[str]) -> str:
	return "[\n" + "".join(f"\t{item},\n" for item in items) + "]"


def quoted(names: list[str]) -> str:
	return ", ".join(f'"{name}"' for name in names)


def layout_nut(layout: Layout) -> str:
	"""The layout as VehShow's layout.nut."""
	pairs = lambda pairs: nut_list([f"[{nut_tile(a)}, {nut_tile(b)}]" for a, b in pairs])  # noqa: E731
	strips = [f'["{s.axis}", {nut_tile(s.depot)}, {nut_tile(s.stop)}, {nut_tile(s.far)}, [{quoted(s.names)}]]' for s in layout.strips]
	turns = [f'["{t.way}", "{t.name}", {nut_tile(t.depot)}, {nut_tile(t.far)}]' for t in layout.turns]
	return (
		"// Written by vehicle_game.py.\n"
		f"AREA <- {nut_tile(layout.size)};\n"
		f"ROADS <- {pairs(layout.roads)};\n"
		f"DEPOTS <- {pairs(layout.depots)};\n"
		f"STOPS <- {pairs(layout.stops)};\n"
		f"TRAM_ROADS <- {pairs(layout.tram_roads)};\n"
		f"TRAM_DEPOTS <- {pairs(layout.tram_depots)};\n"
		f"TRAM_STOPS <- {pairs(layout.tram_stops)};\n"
		f"POSE_DEPOT <- {nut_tile(layout.pose_depot)};\n"
		f"TRAM_POSE_DEPOT <- {nut_tile(layout.tram_pose_depot)};\n"
		f"POSES <- {nut_list([f'["{pose.name}", {str(pose.tram).lower()}]' for pose in layout.poses])};\n"
		f"LINEUPS <- {nut_list(strips)};\n"
		f"TURNS <- {nut_list(turns)};\n"
	)


def expected_capacities(vehicle: road_vehicles.Vehicle) -> tuple[dict[str, int], dict[str, int]]:
	"""What a new vehicle carries in each part's default cargo, and what a refit to each cargo gives, summed over the
	parts that carry it, both in game units."""
	now: Counter[str] = Counter()
	refits: Counter[str] = Counter()
	for part in vehicle.parts:
		if not part.capacities:
			continue
		now[part.cargo] += part.capacities[part.cargo]
		refits.update(part.capacities)
	return dict(now), dict(refits)


def capacity_errors(lines: list[str]) -> list[str]:
	"""Each vehicle whose logged capacities differ from the generator's, from VehShow's
	"capacity|<name>|now|<LABEL> <units>|..." and "capacity|<name>|refit|..." lines."""
	logged: dict[tuple[str, str], dict[str, int]] = {}
	for line in lines:
		if not line.startswith("capacity|"):
			continue
		_, name, kind, *pairs = line.split("|")
		logged[name, kind] = {label: int(units) for label, units in (pair.split() for pair in pairs if pair)}
	errors = []
	for vehicle in VEHICLES:
		now, refits = expected_capacities(vehicle)
		for kind, want in (("now", now), ("refit", refits)):
			got = logged.get((vehicle.name, kind))
			if got != want:
				errors.append(f"{vehicle.name} {kind} {got} not {want}")
	return errors


def sold_errors(lines: list[str]) -> list[str]:
	"""Each vehicle outside the roster the AI could buy, and each roster vehicle it could not, from VehShow's "sold|<name>" lines.
	The set hides every base game road vehicle."""
	sold = Counter(line.split("|", 1)[1] for line in lines if line.startswith("sold|"))
	roster = Counter(vehicle.name for vehicle in VEHICLES)
	return [f"sold {name}" for name in sold - roster] + [f"not sold {name}" for name in roster - sold]


@dataclass
class Played:
	"""What the AI's log says: the area's north tile, the vehicle bought for each pose and turn by its place in the layout, each
	line-up's vehicles and whether it stood still, what failed, and the capacities and sold vehicles that differ from the set's generator."""

	corner: Tile
	poses: dict[int, int]
	turns: dict[int, int]
	lineups: dict[str, list[int]]
	stopped: set[str]
	failed: list[str]
	wrong: list[str]


def play(work: Path, binary: Path, layout: Layout) -> Played:
	"""Three months of the test map while VehShow builds the layout, saved as save/vehicles.sav."""
	run = work / "run"
	for sub in ("scripts", "newgrf", "ai", "save"):
		(run / sub).mkdir(parents=True)
	(run / "newgrf" / "peeps_industries.grf").write_bytes((ROOT / "industryset" / "build" / "peeps_industries.grf").read_bytes())
	(run / "newgrf" / GRF.name).write_bytes(GRF.read_bytes())
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		(run / "ai" / compat.name).write_bytes(compat.read_bytes())
	shutil.copytree(HERE / "vehicle_game" / "VehShow", run / "ai" / "VehShow")
	(run / "ai" / "VehShow" / "layout.nut").write_text(layout_nut(layout))
	(run / "x.cfg").write_text(CONFIG)
	# The map has no homes in reach, so no driver would ever board the line-ups.
	(run / "scripts" / "game_start.scr").write_text("peeps_drivers waive\nstart_ai VehShow\nschedule on-next-calendar-month scripts/m1.scr\n")
	# The line-ups take about a month to stand still.
	(run / "scripts" / "m1.scr").write_text("schedule on-next-calendar-month scripts/m2.scr\n")
	(run / "scripts" / "m2.scr").write_text("schedule on-next-calendar-month scripts/m3.scr\n")
	(run / "scripts" / "m3.scr").write_text("save vehicles\nquit\n")
	command = [str(binary), "-x", "-c", str(run / "x.cfg"), "-g", "-G", "7", "-v", "null:until_exit", "-s", "null", "-m", "null", "-d", "script=4"]
	env = {**os.environ, "PEEPS_TEST": "1"}
	with (run / "play.log").open("w") as log:
		subprocess.run(command, cwd=run, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900, check=True)
	lines = [line.split("VEHSHOW ", 1)[1] for line in (run / "play.log").read_text(errors="replace").splitlines() if "VEHSHOW " in line]
	rows = [line.split() for line in lines]
	played = Played((-1, -1), {}, {}, {axis: [] for axis in LINEUPS}, set(), [], capacity_errors(lines) + sold_errors(lines))
	for row in rows:
		match row:
			case ["area", x, y]:
				played.corner = (int(x), int(y))
			case ["pose", n, vehicle]:
				played.poses[int(n)] = int(vehicle)
			case ["turn", n, vehicle]:
				played.turns[int(n)] = int(vehicle)
			case ["lineup", axis, "vehicle", vehicle]:
				played.lineups[axis].append(int(vehicle))
			case ["lineup", axis, "stopped"]:
				played.stopped.add(axis)
			case ["failed", *_]:
				played.failed.append(" ".join(row))
	if ["ready"] not in rows:
		played.failed.append("the AI never finished")
	return played


@dataclass(frozen=True)
class Note:
	"""A part as a shot's notes place it: its vehicle, its place in the vehicle, its item, its way and its sprite origin in the picture."""

	vehicle: int
	n: int
	item: int
	direction: str
	origin: tuple[int, int]


def shoot(work: Path, binary: Path, display: str, layout: Layout, played: Played) -> dict[str, list[Note]]:
	"""Loads the save with the GUI, poses every vehicle, drives each turn and shoots each part of the layout into run/screenshot/.

	Returns:
		Each shot's notes by its name, the shots that never came left out.
	"""
	run = work / "run"
	cx, cy = played.corner
	lines = ["pause"]
	for n, pose in enumerate(layout.poses):
		if n in played.poses:
			tiles = " ".join(f"{cx + x} {cy + y}" for x, y in pose.tiles)
			lines.append(f"peeps_vehpose {played.poses[n]} {pose.direction} {tiles}")
	lines += [f"peeps_vehturn {played.turns[n]} {turn.way}" for n, turn in enumerate(layout.turns) if n in played.turns]
	for name, ((x0, y0), (x1, y1)) in layout.shots.items():
		lines.append(f"peeps_vehshot normal {cx + x0} {cy + y0} {cx + x1} {cy + y1} {name}")
	(run / "scripts" / "game_start.scr").write_text("\n".join(lines) + "\n")
	(run / "gui.cfg").write_text(CONFIG + QUIET_NEWS + QUIET_LABELS)
	command = [
		str(binary), "-x", "-c", str(run / "gui.cfg"), "-g", str(run / "save" / "vehicles.sav"), "-v", "sdl", "-b", "8bpp-optimized",
		"-s", "null", "-m", "null", "-r", "1280x800",
	]
	env = {**os.environ, "DISPLAY": display, "PEEPS_TEST": "1"}
	notes_paths = {name: run / "screenshot" / f"{name}.txt" for name in layout.shots}
	with (run / "gui.log").open("w") as log:
		game = subprocess.Popen(command, cwd=run, env=env, stdout=log, stderr=subprocess.STDOUT)
	try:
		deadline = time.monotonic() + SHOT_WAIT
		while time.monotonic() < deadline and game.poll() is None:
			if all(path.exists() and path.read_text().endswith("end\n") for path in notes_paths.values()):
				break
			time.sleep(0.5)
	finally:
		# The SDL driver answers SIGTERM with the quit prompt, so only SIGKILL ends it.
		game.kill()
		game.wait(timeout=60)
	shots: dict[str, list[Note]] = {}
	for name, path in notes_paths.items():
		if not path.exists() or not path.read_text().endswith("end\n"):
			continue
		rows = [line.split() for line in path.read_text().splitlines()]
		shots[name] = [
			Note(int(row[1]), int(row[2]), int(row[3]), row[4], (int(row[5]), int(row[6]))) for row in rows if row[0] == "part"
		]
	return shots


@functools.cache
def sheet(art: road_vehicles.Art) -> np.ndarray:
	picture = Image.open(art.sheet_file)
	assert picture.mode == "P", f"{art.folder}'s sheet is not paletted"
	return np.asarray(picture)


@functools.cache
def views(item: int) -> list[list[int]]:
	return road_vehicles.map_views(PARTS[item])


def box(note: Note) -> Box | None:
	"""Where a part's sprite lies in its shot, as left, top, width and height, or None for a part that draws nothing."""
	if PARTS[note.item].art is None:
		return None
	_, _, w, h, xrel, yrel = views(note.item)[DIRECTIONS.index(note.direction)]
	return note.origin[0] + xrel, note.origin[1] + yrel, w, h


def pixels_off(shot: np.ndarray, note: Note) -> int:
	"""How many of a part's sprite pixels its shot draws in another colour, all of them when the sprite runs off the picture."""
	part = PARTS[note.item]
	assert part.art
	x, y, w, h, _, _ = views(note.item)[DIRECTIONS.index(note.direction)]
	sprite = sheet(part.art)[y:y + h, x:x + w]
	remap = np.arange(256, dtype=np.uint8)
	remap[road_vehicles.COMPANY_RAMP.start:road_vehicles.COMPANY_RAMP.stop] = list(road_vehicles.GREY_RAMP) if part.grey else RED
	if part.tram:
		remap[SECOND_RAMP.start:SECOND_RAMP.stop] = RED
	solid = sprite != 0
	# A blank cut would match any ground.
	if not solid.any():
		return w * h
	left, top, _, _ = box(note) or (0, 0, 0, 0)
	if left < 0 or top < 0 or left + w > shot.shape[1] or top + h > shot.shape[0]:
		return int(solid.sum())
	drawn = shot[top:top + h, left:left + w]
	return int((drawn[solid] != remap[sprite][solid]).sum())


def union(boxes: list[Box]) -> Box:
	left = min(b[0] for b in boxes)
	top = min(b[1] for b in boxes)
	right = max(b[0] + b[2] for b in boxes)
	bottom = max(b[1] + b[3] for b in boxes)
	return left, top, right - left, bottom - top


def doubled(picture: Image.Image, area: Box) -> Image.Image:
	left, top, width, height = area
	return picture.crop((left, top, left + width, top + height)).resize((width * 2, height * 2), Image.NEAREST)


def around(boxes: list[Box]) -> Box:
	left, top, width, height = union(boxes)
	return left - PAD, top - PAD, width + 2 * PAD, height + 2 * PAD


def labelled(pieces: list[tuple[str, Image.Image]]) -> Image.Image:
	"""Pictures side by side, each under its label and centred in a column at least as wide as the label."""
	draw = ImageDraw.Draw(Image.new("RGB", (1, 1)))
	columns = [max(piece.width, int(draw.textlength(label)) + 12) for label, piece in pieces]
	height = max(piece.height for _, piece in pieces)
	sheet = Image.new("RGB", (sum(columns), 18 + height), (60, 62, 64))
	draw = ImageDraw.Draw(sheet)
	left = 0
	for (label, piece), column in zip(pieces, columns):
		draw.text((left + 6, 3), label, fill=(220, 220, 214))
		sheet.paste(piece, (left + (column - piece.width) // 2, 18))
		left += column
	return sheet


def views_picture(rows: list[str], posed: dict[tuple[str, str], Note], off: dict[tuple[str, str], int], shot: Image.Image) -> Image.Image:
	"""Each map view of the parts as the pose shot shows it, a row a part, doubled, framed red where pixels differ, a gap where none."""
	width, height = CELL[0] * 2, CELL[1] * 2
	picture = Image.new("RGB", (LABEL_W + width * len(DIRECTIONS), 20 + height * len(rows)), (60, 62, 64))
	draw = ImageDraw.Draw(picture)
	for d, direction in enumerate(DIRECTIONS):
		draw.text((LABEL_W + d * width + width // 2 - 6, 4), direction, fill=(220, 220, 214))
	for r, key in enumerate(rows):
		draw.text((6, 20 + r * height + height // 2 - 6), LABELS[key], fill=(220, 220, 214))
		for d, direction in enumerate(DIRECTIONS):
			note = posed.get((key, direction))
			place = box(note) if note else None
			if place is None:
				continue
			middle = (place[0] + place[2] // 2, place[1] + place[3] // 2)
			cell = (middle[0] - CELL[0] // 2, middle[1] - CELL[1] // 2, CELL[0], CELL[1])
			corner = (LABEL_W + d * width, 20 + r * height)
			picture.paste(doubled(shot, cell), corner)
			if off.get((key, direction)):
				draw.rectangle((corner[0], corner[1], corner[0] + width - 1, corner[1] + height - 1), outline=(230, 40, 30), width=2)
	return picture


def main() -> None:
	if len(sys.argv) not in (2, 3) or "PEEPS_BINARY" not in os.environ:
		raise SystemExit("usage: PEEPS_BINARY=<frozen build> SHOT_DISPLAY=<display> uv run vehicle_game.py <work dir> [proof dir]")
	work = Path(sys.argv[1]).resolve()
	proof_dir = Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else ART
	if work.exists() and any(work.iterdir()) and not (work / MARKER).exists():
		raise SystemExit(f"refusing to empty {work}: not a test run dir")
	shutil.rmtree(work, ignore_errors=True)
	work.mkdir(parents=True)
	(work / MARKER).touch()
	binary = Path(os.environ["PEEPS_BINARY"]).resolve()
	display = os.environ.get("SHOT_DISPLAY", ":77")

	layout = plan()
	played = play(work, binary, layout)
	print(f"capacities or sold vehicles wrong ({len(played.wrong)}):", "; ".join(played.wrong) or "none")
	missing = list(played.failed)
	shots = shoot(work, binary, display, layout, played) if played.corner != (-1, -1) else {}
	missing += [f"shot {name}" for name in layout.shots if name not in shots]
	pictures = {name: Image.open(work / "run" / "screenshot" / f"{name}.png") for name in shots}
	if any(picture.mode != "P" for picture in pictures.values()):
		raise SystemExit("the shots are not paletted, so the game ran without the 8bpp blitter")

	# Each posed part by its key and way, and the pixels it draws off its sheet. A part shared by vehicles shows its first one.
	posed: dict[tuple[str, str], Note] = {}
	off: dict[tuple[str, str], int] = {}
	by_vehicle: dict[int, list[Note]] = {}
	for note in shots.get("poses", []):
		by_vehicle.setdefault(note.vehicle, []).append(note)
	pose_shot = np.asarray(pictures["poses"]) if "poses" in pictures else None
	for n, pose in enumerate(layout.poses):
		notes = by_vehicle.get(played.poses.get(n, -1), [])
		vehicle = next(vehicle for vehicle in VEHICLES if vehicle.name == pose.name)
		for k, part in enumerate(vehicle.parts):
			if part.art is None:
				continue
			note = next((note for note in notes if note.n == k), None)
			if note is None or note.item != road_vehicles.IDS[part.key] or note.direction != pose.direction or pose_shot is None:
				missing.append(f"{part.key} {pose.direction}")
				continue
			off[part.key, pose.direction] = off.get((part.key, pose.direction), 0) + pixels_off(pose_shot, note)
			posed.setdefault((part.key, pose.direction), note)
	wrong_views = [f"{key} {direction}: {count}" for (key, direction), count in off.items() if count]
	print(f"views checked {len(off)}, pixels off in {len(wrong_views)}:", "; ".join(wrong_views) or "none")

	outputs: dict[Path, Image.Image | None] = {}
	pose_rgb = pictures["poses"].convert("RGB") if "poses" in pictures else None
	for folder, rows in SHEETS.items():
		art = proof_dir / folder
		art.mkdir(parents=True, exist_ok=True)
		outputs[art / "ingame_views.png"] = views_picture(rows, posed, off, pose_rgb) if pose_rgb else None

	sizes = proof_dir / "road_sizes"
	sizes.mkdir(parents=True, exist_ok=True)
	lineups = []
	for strip in layout.strips:
		name = f"lineup_{strip.axis.lower()}"
		vehicles = played.lineups[strip.axis]
		boxes = [b for note in shots.get(name, []) if note.vehicle in vehicles and (b := box(note))]
		fronts = {note.vehicle for note in shots.get(name, []) if note.vehicle in vehicles}
		if strip.axis not in played.stopped:
			missing.append(f"line-up {strip.axis} still moving")
		if len(fronts) < len(strip.names):
			missing.append(f"line-up {strip.axis} has {len(fronts)} of {len(strip.names)} vehicles")
			continue
		lineups.append(("trams" if strip.tram else f"{strip.axis} axis", doubled(pictures[name].convert("RGB"), around(boxes))))
	outputs[sizes / "ingame_lineup.png"] = labelled(lineups) if len(lineups) == len(layout.strips) else None

	corners = []
	for n, turn in enumerate(layout.turns):
		notes = [note for note in shots.get("turns", []) if note.vehicle == played.turns.get(n)]
		drawn = [note for note in notes if PARTS[note.item].art]
		# peeps_vehturn stops the semi as its tractor leans into the turn, while the trailer still runs straight.
		if len(drawn) < 2 or drawn[0].direction not in TURN_VIEWS or drawn[-1].direction in TURN_VIEWS:
			missing.append(f"{turn.name} turning {turn.way}")
			continue
		step = (DIRECTIONS.index(drawn[0].direction) - DIRECTIONS.index(drawn[-1].direction)) % 8
		if step != (1 if turn.way == "right" else 7):
			missing.append(f"{turn.name} turning {turn.way}")
			continue
		boxes = [b for note in drawn if (b := box(note))]
		corners.append((f"{turn.name.lower()} turning {turn.way}", doubled(pictures["turns"].convert("RGB"), around(boxes))))
	outputs[sizes / "ingame_corners.png"] = labelled(corners) if len(corners) == len(layout.turns) else None

	for path, picture in outputs.items():
		if picture is None:
			path.unlink(missing_ok=True)
			missing.append(str(path.relative_to(proof_dir)))
			continue
		picture.save(path)
	print(f"missing ({len(missing)}):", ", ".join(missing[:40]) or "none", "..." if len(missing) > 40 else "")
	if missing or played.wrong or wrong_views:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
