# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Plays each candidate vehicle set in our build and keeps what the vehicle set scouting page needs.

`uv run scout.py run <work dir> <set>...` builds one of every engine of a set in depots with the VehScout AI, headless,
and keeps its log, the purchase figures `peeps_money engines` prints and the save. `uv run scout.py shots <work dir>
<set>...` loads that save with the GUI on Xvfb (SCOUT_DISPLAY, default :81, 2560x4000, started beforehand), and keeps a
screenshot of each depot window and of the road vehicle list. `uv run scout.py years <work dir> <set>...` plays the set
from before its first model to the scouting year with models expiring, and logs the years each one could be bought.

`PEEPS_BINARY` names the game to run, a frozen copy so a rebuild cannot swap it. The industry set comes from
industryset/build, so build it first. Third-party sets come from the content download dir, never copied into the
personal newgrf dir. A set missing there comes from the dir `SCOUT_TARS` names, which `uv run scout.py fetch <new dir>
<set>...` fills from BaNaNaS with the game's own content client.
"""
import os
import queue
import shutil
import subprocess
import sys
import tarfile
import threading
import time
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path

from PIL import Image

import sprites

HERE = Path(__file__).parent
ROOT = HERE.parent.parent
CONTENT = Path.home() / ".local/share/openttd/content_download/newgrf"
OUR_GRFS = [ROOT / "industryset/build/peeps_industries.grf"]
MONTHS = 8
SCOUT_YEAR = 2100
DAY_TICKS = 74
DISPLAY = os.environ.get("SCOUT_DISPLAY", ":81")
SCREEN = (2560, 4000)
# A big ship or plane draws past its cell into its neighbours', so each gets a depot of its own.
PER_DEPOT = {"rail": 120, "road": 300, "ship": 1, "air": 1}
TOOL_TIMEOUT = 30


@dataclass(frozen=True)
class VehicleSet:
	key: str
	title: str
	licence: str
	modes: tuple[str, ...]  # the page's modes, of rail, road, tram, ship and air
	climate: str = "temperate"
	grfs: list[str] = field(default_factory=list)  # tar and path inside it as a cfg names them, lowercased as the game does
	ours: bool = True  # the industry set, for its cargos and units. The other climates run vanilla
	redraws_vanilla: bool = False  # its engines may keep base game names, but the art is its own
	climate_extra: bool = False  # another climate's base game vehicles, shown only where temperate has none of the name
	# A set whose GRFs load first in this run, so its engines take the same IDs as in its own run and the page leaves them out.
	beside: str = ""
	original: bool = False  # base game vehicles, which the build scales to the cargo units

	def kinds(self) -> list[str]:
		"""The AI's vehicle kinds the page's modes need, trams being road vehicles."""
		return sorted({"road" if mode == "tram" else mode for mode in self.modes})


BASE_MODES = ("rail", "road", "ship", "air")
SET_LIST = [
	VehicleSet("vanilla", "Base game, temperate", "GPL v2 (OpenGFX art)", BASE_MODES, original=True),
	VehicleSet("ogfx", "OpenGFX+ Trains 0.3.0, Road Vehicles 0.4.1", "GPL v2", ("rail", "road", "tram"), redraws_vanilla=True,
		grfs=["4f472b31-OpenGFX_Trains-0.3.0.tar/OpenGFX_Trains-0.3.0/ogfx-trains.grf", "4f472b32-OpenGFX_Road_Vehicles-0.4.1.tar/OpenGFX_Road_Vehicles-0.4.1/ogfx-rv.grf"]),
	VehicleSet("2cc", "2cc Trains In NML 3.1", "GPL v2", ("rail",), grfs=["544d0101-2cc_TrainsInNML-3.1.tar/2cc_TrainsInNML-3.1/2ccts.grf"]),
	# Its wagons need another set's engines, since it turns the base game's off and a rail type comes only with an engine.
	VehicleSet("2ccwin", "2cc Wagons in NML 1", "GPL v2", ("rail",), beside="2cc",
		grfs=["4e4d0324-2cc_Wagons_in_NML_2ccWIN-1.tar/2cc_Wagons_in_NML_2ccWIN-1/2ccwin.grf"]),
	VehicleSet("roadhog", "Road Hog 1.4.1", "GPL v2", ("road", "tram"), grfs=["9787eafe-Road_Hog_Buses_Trucks_Trams-1.4.1.tar/Road_Hog-1.4.1/road-hog.grf"]),
	VehicleSet("egrvts", "eGRVTS 2.1 r237", "CC BY-NC-SA 3.0", ("road", "tram"), grfs=["41560103-eGRVTS_v2.1-r237.tar/eGRVTS_v2.1-r237/eGRVTS2_1.grf"]),
	VehicleSet("fish", "FISH 0.9.2", "GPL v2", ("ship",), grfs=["414e0101-FISH_1_Ships-0.9.2.tar/FISH_ship_set-0.9.2/fish.grf"]),
	VehicleSet("squid", "Squid Ate FISH 2.0.3", "GPL v2", ("ship",),
		grfs=["414e0201-Squid_Ate_FISH_FISH_2_Ships-2.0.3.tar/FISH_2-2.0.3/fish.grf"]),
	VehicleSet("shark", "SHARK 1.0", "GPL v2", ("ship",), grfs=["4a44bbb1-SHARK_Ship_Set-1.0.tar/SHARK-1.0/shark.grf"]),
	VehicleSet("was", "World Airliners Set 0.1", "GPL v3", ("air",), grfs=["57a50001-WAS_World_Airliners_Set-0.1.tar/WAS_World_Airliners_Set-0.1/was.grf"]),
	VehicleSet("arctic", "Base game, sub-arctic", "GPL v2 (OpenGFX art)", BASE_MODES, climate="arctic", ours=False, climate_extra=True),
	VehicleSet("tropic", "Base game, sub-tropical", "GPL v2 (OpenGFX art)", BASE_MODES, climate="tropic", ours=False, climate_extra=True),
]
SETS = {s.key: s for s in SET_LIST}


def run_grfs(vehicle_set: VehicleSet) -> list[str]:
	"""The GRFs a run of the set loads, its beside set's first."""
	beside = SETS[vehicle_set.beside].grfs if vehicle_set.beside else []
	return [*beside, *vehicle_set.grfs]


GRF_V2 = b"\x00\x00GRF\x82\x0d\x0a\x1a\x0a"
type Chunk = tuple[str, bytes, bytes | list[Chunk]]


def pseudo_sprites(data: bytes) -> Iterator[bytes]:
	"""The pseudo sprites at the start of a GRF, up to its first real sprite in a version 1 container."""
	if data.startswith(GRF_V2):
		pos = len(GRF_V2) + 5
		while (size := int.from_bytes(data[pos:pos + 4], "little")) != 0:
			kind = data[pos + 4]
			if kind == 0xFF:
				yield data[pos + 5:pos + 5 + size]
			pos += 5 + size
		return
	pos = 0
	while (size := int.from_bytes(data[pos:pos + 2], "little")) != 0 and data[pos + 2] == 0xFF:
		yield data[pos + 3:pos + 3 + size]
		pos += 3 + size


def chunks(data: bytes, pos: int) -> tuple[list[Chunk], int]:
	"""An action 14 chunk list from pos: (type, id, payload) with C chunks nested, and the end position."""
	found: list[Chunk] = []
	while data[pos] != 0:
		kind = chr(data[pos])
		chunk_id = data[pos + 1:pos + 5]
		pos += 5
		if kind == "C":
			inner, pos = chunks(data, pos)
			found.append((kind, chunk_id, inner))
		elif kind == "B":
			size = int.from_bytes(data[pos:pos + 2], "little")
			found.append((kind, chunk_id, data[pos + 2:pos + 2 + size]))
			pos += 2 + size
		else:
			end = data.index(0, pos + 1)
			pos = end + 1
	return found, pos + 1


def default_parameters(grf: bytes) -> list[int]:
	"""The parameter values a GRF's action 14 gives as defaults, which the NewGRF window sets but a cfg line without
	parameters leaves at 0, so 2cc's regions and CET's houses switch off."""
	values: dict[int, int] = {}
	for sprite in pseudo_sprites(grf):
		if not sprite or sprite[0] != 0x14:
			continue
		found, _ = chunks(sprite, 1)
		for kind, chunk_id, info in found:
			if kind != "C" or chunk_id != b"INFO" or not isinstance(info, list):
				continue
			for kind, chunk_id, para in info:
				if kind != "C" or chunk_id != b"PARA" or not isinstance(para, list):
					continue
				for kind, chunk_id, setting in para:
					if not isinstance(setting, list):
						continue
					fields = {cid: payload for k, cid, payload in setting if k == "B" and isinstance(payload, bytes)}
					number = int.from_bytes(chunk_id, "little")
					mask_field = fields.get(b"MASK", b"")
					if mask_field:
						number = mask_field[0]
					# As OpenTTD reads MASK: the parameter, then optionally the first bit, then optionally the width.
					first_bit = min(mask_field[1], 31) if len(mask_field) >= 2 else 0
					bits = min(mask_field[2] if len(mask_field) >= 3 else 32, 32 - first_bit)
					default = int.from_bytes(fields.get(b"DFLT", b"\0\0\0\0"), "little")
					mask = ((1 << bits) - 1) << first_bit
					values[number] = (values.get(number, 0) & ~mask) | ((default << first_bit) & mask)
		break
	return [values.get(k, 0) for k in range(max(values) + 1)] if values else []


def grf_bytes(path: str, run_dir: Path) -> bytes:
	"""A cfg path's GRF, from a tar in the run dir's newgrf dir or the content download dir."""
	wanted, inner = path.split("/", 1)
	for folder in (run_dir / "newgrf", CONTENT):
		for tar_path in folder.glob("*.tar"):
			if tar_path.name.lower() != wanted.lower():
				continue
			with tarfile.open(tar_path) as tar:
				member = next((m for m in tar.getmembers() if m.name.lower() == inner.lower()), None)
				grf = tar.extractfile(member) if member is not None else None
				if grf is None:
					raise SystemExit(f"no {inner} in {tar_path}")
				return grf.read()
	raise SystemExit(f"no tar for {path}")


def tar_name(path: str) -> str:
	return path.split("/", 1)[0]


def installed(tar: str) -> bool:
	"""Whether the content download dir holds the tar, matched without case as the game matches cfg paths."""
	return any(found.name.lower() == tar.lower() for found in CONTENT.glob("*.tar"))


def fetched_tar(tar: str) -> Path:
	"""The tar in the dir SCOUT_TARS names, matched without case like installed()."""
	tars = environment_path("SCOUT_TARS")
	for path in tars.glob("*.tar"):
		if path.name.lower() == tar.lower():
			return path
	raise SystemExit(f"no {tar} in {tars}, run scout.py fetch for its set")


def environment_path(variable: str) -> Path:
	if variable not in os.environ:
		raise SystemExit(f"set {variable}, see the docstring")
	return Path(os.environ[variable]).resolve()


def binary() -> Path:
	path = environment_path("PEEPS_BINARY")
	if not path.is_file():
		raise SystemExit(f"no game at {path}")
	return path


def config(vehicle_set: VehicleSet, run_dir: Path, start_year: int = SCOUT_YEAR) -> str:
	lines = [f"{g.name} =" for g in OUR_GRFS] if vehicle_set.ours else []
	for path in run_grfs(vehicle_set):
		parameters = " ".join(str(v) for v in default_parameters(grf_bytes(path, run_dir)))
		lines.append(f"{path.lower()} = {parameters}".rstrip())
	newgrf = "\n".join(lines)
	return f"""[game_creation]
map_x = 8
map_y = 8
landscape = {vehicle_set.climate}
starting_year = {start_year}
[difficulty]
number_towns = 0
industry_density = 0
max_no_competitors = 0
competitor_speed = 4
construction_cost = 1
vehicle_costs = 1
terrain_type = 0
town_council_tolerance = 3
quantity_sea_lakes = 4
infinite_money = true
[economy]
day_length_factor = 1
inflation = false
[vehicle]
never_expire_vehicles = {"true" if start_year == SCOUT_YEAR else "false"}
max_trains = 5000
max_roadveh = 5000
max_aircraft = 5000
max_ships = 5000
[station]
never_expire_airports = true
[gui]
autosave_interval = 0
[newgrf]
{newgrf}
"""


def plan(vehicle_set: VehicleSet, years: bool) -> str:
	counts = ", ".join(f"{kind} = {count}" for kind, count in PER_DEPOT.items())
	kinds = ", ".join(f'"{kind}"' for kind in vehicle_set.kinds())
	return f"PLAN_PER_DEPOT <- {{{counts}}};\nPLAN_KINDS <- [{kinds}];\nPLAN_YEARS <- {'true' if years else 'false'};\n"


def prepare(vehicle_set: VehicleSet, run_dir: Path, years: bool) -> None:
	"""A fresh run dir with the set's GRFs, the scout AI and its plan."""
	if run_dir.exists():
		shutil.rmtree(run_dir)
	(run_dir / "scripts").mkdir(parents=True)
	(run_dir / "newgrf").mkdir()
	(run_dir / "ai").mkdir()
	if vehicle_set.ours:
		for grf in OUR_GRFS:
			if not grf.is_file():
				raise SystemExit(f"no {grf}, build the industry set first")
			shutil.copy(grf, run_dir / "newgrf")
	for path in run_grfs(vehicle_set):
		tar = tar_name(path)
		if not installed(tar):
			shutil.copy(fetched_tar(tar), run_dir / "newgrf")
	for compat in (binary().parent / "ai").glob("compat_*.nut"):
		shutil.copy(compat, run_dir / "ai")
	shutil.copytree(HERE / "VehScout", run_dir / "ai/VehScout")
	(run_dir / "ai/VehScout/plan.nut").write_text(plan(vehicle_set, years))


def run(work: Path, vehicle_set: VehicleSet) -> None:
	"""Builds every engine of the set headless and keeps the log, the purchase figures and save/scout.sav."""
	game = binary()
	run_dir = work / vehicle_set.key
	prepare(vehicle_set, run_dir, years=False)
	(run_dir / "x.cfg").write_text(config(vehicle_set, run_dir))
	(run_dir / "scripts/game_start.scr").write_text("script engines.txt\npeeps_money engines\nscript\nstart_ai VehScout\nschedule on-next-calendar-month scripts/m1.scr\n")
	for month in range(1, MONTHS + 1):
		last = month == MONTHS
		lines = ["save scout", "quit" if last else f"schedule on-next-calendar-month scripts/m{month + 1}.scr"]
		(run_dir / f"scripts/m{month}.scr").write_text("\n".join(lines) + "\n")
	command = [str(game), "-x", "-c", str(run_dir / "x.cfg"), "-v", "null:until_exit", "-s", "null", "-m", "null", "-g", "-G", "7", "-d", "script=4"]
	environment = {**os.environ, "PEEPS_TEST": "1"}
	started = time.monotonic()
	with open(run_dir / "run.log", "w") as log:
		subprocess.run(command, cwd=run_dir, stdout=log, stderr=subprocess.STDOUT, env=environment, timeout=1800, check=True)
	text = (run_dir / "run.log").read_text(errors="replace")
	done = [line for line in text.splitlines() if "VEHSCOUT done" in line]
	if not done:
		raise SystemExit(f"{vehicle_set.key}: the AI did not finish within {MONTHS} months, see {run_dir / 'run.log'}")
	tried = done[0].split("VEHSCOUT done|")[1]
	lines = [line for line in text.splitlines() if "VEHSCOUT engine|" in line]
	failed = [line.split("VEHSCOUT ")[1] for line in lines if "|built|" not in line]
	if failed:
		raise SystemExit(f"{vehicle_set.key}: {len(failed)} of {tried} engines were not built, the first: {failed[0]}")
	print(f"{vehicle_set.key}: {len(lines)} engines in {time.monotonic() - started:.0f} s")


def first_year(work: Path, vehicle_set: VehicleSet) -> int:
	"""The year before the set's first model, from the build run's log."""
	text = (work / vehicle_set.key / "run.log").read_text(errors="replace")
	years = [int(line.split("VEHSCOUT ")[1].split("|")[4]) for line in text.splitlines() if "VEHSCOUT engine|" in line]
	return min(years) - 1


def years(work: Path, vehicle_set: VehicleSet) -> None:
	"""Plays the set headless from before its first model to the scouting year, logging what each year could buy."""
	game = binary()
	start = first_year(work, vehicle_set)
	run_dir = work / f"{vehicle_set.key}_years"
	prepare(vehicle_set, run_dir, years=True)
	(run_dir / "x.cfg").write_text(config(vehicle_set, run_dir, start))
	(run_dir / "scripts/game_start.scr").write_text("start_ai VehScout\n")
	ticks = (SCOUT_YEAR - start) * 366 * DAY_TICKS
	command = [str(game), "-x", "-c", str(run_dir / "x.cfg"), "-v", f"null:ticks={ticks}", "-s", "null", "-m", "null", "-g", "-G", "7", "-d", "script=4"]
	environment = {**os.environ, "PEEPS_TEST": "1"}
	started = time.monotonic()
	with open(run_dir / "run.log", "w") as log:
		subprocess.run(command, cwd=run_dir, stdout=log, stderr=subprocess.STDOUT, env=environment, timeout=3600, check=True)
	text = (run_dir / "run.log").read_text(errors="replace")
	events = sum(1 for line in text.splitlines() if "VEHSCOUT avail|" in line)
	last = last_logged_year(text)
	if last is None or last < SCOUT_YEAR - 1:
		raise SystemExit(f"{vehicle_set.key}: the years run logged up to {last}, short of {SCOUT_YEAR - 1}, see {run_dir / 'run.log'}")
	print(f"{vehicle_set.key}: {events} availability changes from {start} in {time.monotonic() - started:.0f} s")


def last_logged_year(text: str) -> int | None:
	"""The last year a years run's AI logged, None for a log from before it logged them."""
	years = [line.split("VEHSCOUT years|")[1] for line in text.splitlines() if "VEHSCOUT years|" in line]
	numbers = [int(year) for year in years if year.strip().isdigit()]
	return numbers[-1] if numbers else None


WINDOWS = "".join(f"[{name}]\npref_sticky = false\npref_width = {SCREEN[0] - 40}\npref_height = {SCREEN[1] - 40}\n"
	for name in ("depot_train", "depot_roadveh", "depot_ship", "depot_aircraft", "list_groups_roadveh"))
# Wheel clicks that scroll any road vehicle list to its end, one row a click.
LIST_SCROLL = 1000


def depots(run_dir: Path) -> list[tuple[str, int, int]]:
	"""Each depot the AI built, as group, number in the group and tile."""
	found = []
	for line in (run_dir / "run.log").read_text(errors="replace").splitlines():
		if "VEHSCOUT depot|" not in line:
			continue
		_, group, number, tile, _ = line.split("VEHSCOUT ")[1].split("|")
		found.append((group, int(number), int(tile)))
	return found


def xdotool(*args: str) -> None:
	subprocess.run(["xdotool", *args], env={**os.environ, "DISPLAY": DISPLAY}, check=True, timeout=TOOL_TIMEOUT)


def console(line: str) -> None:
	xdotool("key", "grave")
	time.sleep(0.2)
	xdotool("type", "--delay", "4", line)
	xdotool("key", "Return")
	time.sleep(0.2)
	xdotool("key", "grave")
	time.sleep(0.2)


def grab(path: Path) -> None:
	subprocess.run(["import", "-window", "root", str(path)], env={**os.environ, "DISPLAY": DISPLAY}, check=True, timeout=TOOL_TIMEOUT)
	size = subprocess.run(["identify", "-format", "%w %h", str(path)], capture_output=True, text=True, check=True, timeout=TOOL_TIMEOUT).stdout
	if tuple(int(n) for n in size.split()) != SCREEN:
		raise SystemExit(f"{DISPLAY} is {size}, the cuts need {SCREEN[0]}x{SCREEN[1]}")


def check_depot_shot(path: Path, group: str, previous: bytes | None) -> bytes:
	"""Fails unless the shot shows a depot matrix whose first cell differs from the group's previous shot, so a lost
	click or key stops the run at the shot it spoiled. Returns that cell."""
	image = Image.open(path).convert("RGB")
	try:
		grid = sprites.find_grid(image, group.split("_")[0])
	except (StopIteration, IndexError, ValueError) as error:
		raise SystemExit(f"{path} shows no depot window: {error!r}") from error
	if max(grid.panel) - min(grid.panel) > 8 or not 10 <= grid.cell_height <= 80:
		raise SystemExit(f"{path} shows no depot window, it reads {grid}")
	first_cell = image.crop(sprites.cell_box(grid, 0)).tobytes()
	if first_cell == previous:
		raise SystemExit(f"{path} still shows the previous depot window")
	return first_cell


def check_list_shot(path: Path) -> None:
	"""Fails unless the shot shows the road vehicle list's rows."""
	try:
		rows = sprites.find_list_rows(Image.open(path).convert("RGB"))
	except (StopIteration, IndexError, ValueError) as error:
		raise SystemExit(f"{path} shows no vehicle list: {error!r}") from error
	if rows.visible < 2 or not 10 <= rows.pitch <= 80:
		raise SystemExit(f"{path} shows no vehicle list, it reads {rows}")


def park_cursor() -> None:
	"""Off every window, so neither the cursor nor a tooltip covers a vehicle."""
	xdotool("mousemove", str(SCREEN[0] - 2), str(SCREEN[1] - 2))


def shots(work: Path, vehicle_set: VehicleSet) -> None:
	"""Keeps a screenshot of each rail, ship and aircraft depot window in shots/<group>_<number>.png, and of the road
	vehicle list at its start and end in shots/road_list_0.png and road_list_1.png.

	A road depot cell is as wide as the widest front part, so it cuts off articulated road vehicles, while the list
	draws each one whole."""
	game = binary()
	run_dir = work / vehicle_set.key
	out = run_dir / "shots"
	if out.exists():
		shutil.rmtree(out)
	out.mkdir()
	(run_dir / "x.cfg").write_text(config(vehicle_set, run_dir) + "[misc]\ngui_scale = 100\n")
	(run_dir / "windows.cfg").write_text(WINDOWS)
	# Paused, so nothing moves while the windows are open.
	(run_dir / "scripts/game_start.scr").write_text("pause\n")
	command = [str(game), "-c", str(run_dir / "x.cfg"), "-g", str(run_dir / "save/scout.sav"), "-v", "sdl", "-s", "null", "-m", "null", "-r", f"{SCREEN[0]}x{SCREEN[1]}"]
	environment = {**os.environ, "PEEPS_TEST": "1", "DISPLAY": DISPLAY}
	with open(run_dir / "gui.log", "w") as log:
		process = subprocess.Popen(command, cwd=run_dir, stdout=log, stderr=subprocess.STDOUT, env=environment)
	first_cells: dict[str, bytes] = {}
	try:
		time.sleep(float(os.environ.get("SCOUT_LOAD_SECONDS", "10")))
		for group, number, tile in depots(run_dir):
			if group.startswith("road_"):
				continue
			console(f"scrollto instant {tile}")
			xdotool("mousemove", str(SCREEN[0] // 2), str(SCREEN[1] // 2))
			xdotool("click", "1")
			park_cursor()
			time.sleep(0.8)
			grab(out / f"{group}_{number}.png")
			first_cells[group] = check_depot_shot(out / f"{group}_{number}.png", group, first_cells.get(group))
			xdotool("key", "Delete")
			time.sleep(0.2)
		if any(group.startswith("road_") for group, _, _ in depots(run_dir)):
			# The save has no local company, and the list shows the local company's vehicles.
			console("join 1")
			xdotool("key", "shift+F2")
			park_cursor()
			time.sleep(0.8)
			grab(out / "road_list_0.png")
			check_list_shot(out / "road_list_0.png")
			xdotool("mousemove", str(SCREEN[0] // 2), str(SCREEN[1] // 2))
			xdotool("click", "--repeat", str(LIST_SCROLL), "--delay", "1", "5")
			park_cursor()
			time.sleep(0.8)
			grab(out / "road_list_1.png")
			check_list_shot(out / "road_list_1.png")
	finally:
		# The SDL driver answers SIGTERM with the quit prompt, so only SIGKILL ends it.
		process.kill()
		process.wait()
	print(f"{vehicle_set.key}: {len(list(out.glob('*.png')))} shots")


# A local dedicated server's port, apart from the standing tests' servers on the default one.
FETCH_PORT = 39791
DOWNLOADED = "Completed download of "
FETCH_CONFIG = f"""[game_creation]
map_x = 6
map_y = 6
[difficulty]
number_towns = 0
industry_density = 0
max_no_competitors = 0
[network]
server_port = {FETCH_PORT}
server_game_type = local
use_relay_service = never
"""


class ServerConsole:
	"""A dedicated server's console, which reads lines on stdin and prints to stdout."""

	def __init__(self, command: list[str], cwd: Path, environment: dict[str, str], log: Path) -> None:
		# Some package names are not UTF-8, and a decode error would end the pump and stall the game on a full pipe.
		self.process = subprocess.Popen(command, cwd=cwd, env=environment, text=True, errors="replace",
			stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
		self.lines: queue.Queue[str] = queue.Queue()
		self.log = open(log, "w")
		threading.Thread(target=self.pump, daemon=True).start()

	def pump(self) -> None:
		assert self.process.stdout is not None
		for line in self.process.stdout:
			self.lines.put(line.rstrip("\n"))

	def send(self, line: str, seconds: float = 1) -> list[str]:
		"""One console line and what the console prints for that long after it, at least the time the game takes to read
		it. The server polls stdin's file descriptor, then reads one line through a buffered stream, so lines sent
		together leave all but the first in the buffer unread."""
		assert self.process.stdin is not None
		self.process.stdin.write(line + "\n")
		self.process.stdin.flush()
		return self.read(seconds)

	def read(self, seconds: float, until: str | None = None) -> list[str]:
		"""What the console prints for that long, or up to the first line holding until."""
		end = time.monotonic() + seconds
		got: list[str] = []
		while time.monotonic() < end:
			try:
				line = self.lines.get(timeout=0.2)
			except queue.Empty:
				continue
			got.append(line)
			# The content state lists every package, so only the other lines go to the log.
			if not line.split(",")[0].isdigit():
				self.log.write(line + "\n")
			if until is not None and until in line:
				break
		self.log.flush()
		return got

	def close(self) -> None:
		self.process.kill()
		self.process.wait()
		self.log.close()


def fetch(out: Path, sets: list[VehicleSet]) -> None:
	"""Downloads the sets' tars the content download dir lacks into out, a new dir, from BaNaNaS by the unique ID that
	starts each tar's name. HOME and the XDG dirs point into a game dir there, so nothing reaches the real personal dir."""
	missing = sorted({tar_name(path) for s in sets for path in run_grfs(s) if not installed(tar_name(path))})
	if not missing:
		print("every tar is in the content download dir")
		return
	if out.exists():
		raise SystemExit(f"{out} exists, give a new dir")
	game_dir = out / "game"
	home = game_dir / "home"
	home.mkdir(parents=True)
	(game_dir / "x.cfg").write_text(FETCH_CONFIG)
	environment = {**os.environ, "HOME": str(home), "XDG_DATA_HOME": str(home / "data"), "XDG_CONFIG_HOME": str(home / "config")}
	command = [str(binary()), "-D", f"127.0.0.1:{FETCH_PORT}", "-c", str(game_dir / "x.cfg"), "-s", "null", "-m", "null", "-g", "-d", "net=3"]
	server = ServerConsole(command, game_dir, environment, out / "fetch.log")
	try:
		if not any("Map generated" in line for line in server.read(30, until="Map generated")):
			raise SystemExit(f"the server did not start, see {out / 'fetch.log'}")
		server.send("content update newgrf")
		# The list arrives over many seconds, so the state is read again until it names every tar's unique ID.
		wanted: dict[str, str | None] = {}
		ids: dict[str, str] = {}
		end = time.monotonic() + 120
		while time.monotonic() < end and (not wanted or None in wanted.values()):
			server.read(5)
			for line in server.send("content state", 3):
				fields = [f.strip() for f in line.split(",")]
				# A name can hold commas, so the unique ID counts from the end.
				if len(fields) >= 6 and fields[0].isdigit():
					ids[fields[-2].lower()] = fields[0]
			wanted = {tar: ids.get(tar.split("-")[0].lower()) for tar in missing}
		lacking = [tar for tar, content_id in wanted.items() if content_id is None]
		if lacking:
			raise SystemExit(f"BaNaNaS lists no {', '.join(lacking)}, see {out / 'fetch.log'}")
		for content_id in wanted.values():
			server.send(f"content select {content_id}")
		# Selecting a package also selects its dependencies, so only the wanted IDs count.
		waiting = {content_id for content_id in wanted.values() if content_id is not None}
		lines = server.send("content download")
		end = time.monotonic() + 600
		while True:
			waiting -= {line.strip().removeprefix(DOWNLOADED).rstrip(".") for line in lines if line.startswith(DOWNLOADED)}
			if not waiting or time.monotonic() > end:
				break
			lines = server.read(5)
		if waiting:
			raise SystemExit(f"{len(waiting)} of {len(wanted)} downloads unfinished, see {out / 'fetch.log'}")
	finally:
		server.close()
	downloaded = {p.name.lower(): p for p in (game_dir / "content_download/newgrf").glob("*.tar")}
	for tar in missing:
		got = downloaded.get(tar.lower())
		if got is None:
			raise SystemExit(f"BaNaNaS sent {', '.join(downloaded)}, not {tar}, so a newer version: update SET_LIST")
		got.rename(out / tar)
	shutil.rmtree(game_dir)
	print(f"fetched {', '.join(missing)} into {out}, pass it as SCOUT_TARS")


def main() -> None:
	commands = {"run": run, "shots": shots, "years": years}
	if len(sys.argv) < 4 or sys.argv[1] not in [*commands, "fetch"]:
		raise SystemExit(__doc__)
	work = Path(sys.argv[2]).resolve()
	sets = [SETS[key] for key in sys.argv[3:]]
	if sys.argv[1] == "fetch":
		fetch(work, sets)
		return
	for vehicle_set in sets:
		commands[sys.argv[1]](work, vehicle_set)


if __name__ == "__main__":
	main()
