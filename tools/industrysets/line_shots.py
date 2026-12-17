"""What the line checks of the train, ship and aircraft sets share (train_line.py, craft_line.py): the test run dir, the AI
log, and the GUI shots of an end save's purchase list, depot windows and lines, driven by xdotool on an X server.
"""
import os
import shutil
import signal
import subprocess
import time
from pathlib import Path

from PIL import Image, ImageChops

MARKER = ".peeps_test_dir"
SCREEN = (1280, 1024)
GUI_WAIT = 30  # seconds the GUI game gets to load the save
STATUS_BAR = 24
VIEW_HALF = (360, 140)  # the map shot's half size around its tile
QUIET_NEWS = "[news_display]\n" + "".join(f"{kind} = off\n" for kind in (
	"arrival_player", "arrival_other", "accident", "company_info", "open", "close", "economy", "production_player",
	"production_other", "production_nobody", "advice", "new_vehicles", "acceptance", "subsidies", "general", "people",
	"accident_other", "cargo_flow",
))


def squirrel(value) -> str:
	if isinstance(value, str):
		return '"' + value.replace('"', '\\"') + '"'
	if isinstance(value, (list, tuple)):
		return "[" + ", ".join(squirrel(item) for item in value) + "]"
	return str(value)


def run_dir(work: Path) -> Path:
	"""An emptied work dir with a run dir of scripts, newgrf, ai and save. Refuses a dir no test made."""
	if work.exists() and any(work.iterdir()) and not (work / MARKER).exists():
		raise SystemExit(f"refusing to empty {work}: not a test run dir")
	shutil.rmtree(work, ignore_errors=True)
	run = work / "run"
	for sub in ("scripts", "newgrf", "ai", "save"):
		(run / sub).mkdir(parents=True)
	(work / MARKER).touch()
	return run


def logged(lines: list[str]) -> dict[tuple[str, str], list[str]]:
	"""An AI's log lines by kind and name, each the rest of its line."""
	out: dict[tuple[str, str], list[str]] = {}
	for line in lines:
		if "|" not in line:
			continue
		kind, name, *rest = line.split("|")
		out.setdefault((kind, name), []).append("|".join(rest))
	return out


def shot_display() -> str:
	"""SHOT_DISPLAY, default :77, checked before the run. The shots click the screen's centre, and on a bigger screen the
	game window sits elsewhere."""
	display = os.environ.get("SHOT_DISPLAY", ":77")
	start = f"Xvfb {display} -screen 0 {SCREEN[0]}x{SCREEN[1]}x24"
	geometry = subprocess.run(["xdotool", "getdisplaygeometry"], env={**os.environ, "DISPLAY": display}, capture_output=True,
		text=True, timeout=30)
	if geometry.returncode != 0:
		raise SystemExit(f"no X server on {display}, start one first: {start}")
	size = tuple(int(value) for value in geometry.stdout.split())
	if size != SCREEN:
		raise SystemExit(f"{display} is {size[0]}x{size[1]}, the shots need {SCREEN[0]}x{SCREEN[1]}: {start}")
	return display


def xdotool(display: str, *args: str) -> None:
	subprocess.run(["xdotool", *args], env={**os.environ, "DISPLAY": display}, check=True, timeout=30)


def console(display: str, line: str) -> None:
	for args in (["key", "grave"], ["type", "--delay", "20", line], ["key", "Return"], ["key", "grave"]):
		xdotool(display, *args)
		time.sleep(0.3)
	time.sleep(1)


def grab(display: str, path: Path) -> Image.Image:
	subprocess.run(["import", "-window", "root", "-display", display, str(path)], check=True, timeout=30)
	return Image.open(path).convert("RGB")


def changed(before: Image.Image, after: Image.Image) -> tuple[int, int, int, int]:
	"""The box of the screen that changed, a window opened, or an empty box."""
	# The status bar's PAUSED blinks, so it stays out of the comparison.
	above_status = (0, 0, before.width, before.height - STATUS_BAR)
	return ImageChops.difference(before.crop(above_status), after.crop(above_status)).getbbox() or (0, 0, 0, 0)


def opened(display: str, before: Image.Image, path: Path, grow: tuple[int, int]) -> Image.Image | None:
	"""The window that opened since @p before, grown by dragging its resize corner, or None when none opened."""
	box = changed(before, grab(display, path))
	if box[2] - box[0] < 100:
		return None
	corner = (box[2] - 4, box[3] - 4)
	target = (min(corner[0] + grow[0], SCREEN[0] - 4), min(corner[1] + grow[1], SCREEN[1] - STATUS_BAR - 4))
	for args in (["mousemove", *map(str, corner)], ["mousedown", "1"], ["mousemove", *map(str, target)], ["mouseup", "1"],
			["mousemove", str(SCREEN[0] // 2), str(SCREEN[1] // 2)]):
		xdotool(display, *args)
		time.sleep(0.3)
	time.sleep(1)
	after = grab(display, path)
	# The window keeps its top left corner, so a tooltip above or left of it stays out.
	grown = changed(before, after)
	return after.crop((box[0], box[1], grown[2], grown[3]))


def stacked(pictures: list[Image.Image], path: Path) -> None:
	"""The pictures under each other, doubled."""
	width = max(picture.width for picture in pictures)
	sheet = Image.new("RGB", (width, sum(picture.height + 6 for picture in pictures)), (40, 40, 40))
	y = 0
	for picture in pictures:
		sheet.paste(picture, (0, y))
		y += picture.height + 6
	doubled = sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST)
	# The game draws in 8 bpp, so a palette image keeps every pixel at about a third of the size.
	if doubled.getcolors(256) is not None:
		doubled = doubled.quantize(colors=256, method=Image.Quantize.MEDIANCUT)
	doubled.save(path, optimize=True)


def shoot(run: Path, binary: Path, display: str, save: Path, buy_type: str, places: dict[str, tuple[tuple[int, int], tuple[int, int]]],
		proof: Path, purchase_grow: tuple[int, int], depot_grow: tuple[int, int]) -> list[str]:
	"""Loads @p save with the GUI, paused, opens the purchase list, then for each line shoots the map at its view tile and the
	window its depot tile opens on a click. Writes ingame_purchase.png, ingame_depots.png and ingame_lines.png into @p proof.

	Args:
		places: each line's depot tile and the tile its map shot centres on.
		purchase_grow: pixels the purchase list grows by, so every item shows.
		depot_grow: pixels each depot window grows by, so its vehicles show whole.

	Returns:
		What failed to open.
	"""
	(run / "scripts" / "game_start.scr").write_text("pause\n")
	shots = run / "shots"
	shots.mkdir()
	command = [str(binary), "-x", "-c", str(run / "x.cfg"), "-g", str(save), "-v", "sdl", "-b", "8bpp-optimized", "-s", "null",
		"-m", "null", "-r", f"{SCREEN[0]}x{SCREEN[1]}"]
	errors = []
	with (run / "gui.log").open("w") as log:
		game = subprocess.Popen(command, cwd=run, env={**os.environ, "DISPLAY": display, "PEEPS_TEST": "1"}, stdout=log,
			stderr=subprocess.STDOUT)
	centre = (str(SCREEN[0] // 2), str(SCREEN[1] // 2))
	purchase = None
	windows, views = [], []
	try:
		time.sleep(GUI_WAIT)
		xdotool(display, "mousemove", *centre)
		bare = grab(display, shots / "bare.png")
		# The list of no depot shows every model of the type.
		console(display, f"peeps_buywin {buy_type}")
		purchase = opened(display, bare, shots / "purchase.png", purchase_grow)
		if purchase is None:
			errors.append("no purchase list opened")
		xdotool(display, "key", "Delete")
		for name, ((dx, dy), (vx, vy)) in places.items():
			# A cursor over a station shows its tooltip, so it waits outside the map shot.
			xdotool(display, "mousemove", "20", centre[1])
			console(display, f"scrollto instant {vx} {vy}")
			view = grab(display, shots / f"line_{len(views)}.png")
			cx, cy = SCREEN[0] // 2, SCREEN[1] // 2
			views.append(view.crop((cx - VIEW_HALF[0], cy - VIEW_HALF[1], cx + VIEW_HALF[0], cy + VIEW_HALF[1])))
			if (dx, dy) != (vx, vy):
				console(display, f"scrollto instant {dx} {dy}")
			xdotool(display, "mousemove", *centre)
			time.sleep(1)
			view = grab(display, shots / f"depot_view_{len(views)}.png")
			xdotool(display, "click", "1")
			time.sleep(1.5)
			window = opened(display, view, shots / f"depot_{len(windows)}.png", depot_grow)
			if window is None:
				errors.append(f"{name}: no depot window opened")
				continue
			windows.append(window)
			xdotool(display, "key", "Delete")
			time.sleep(0.5)
	finally:
		game.send_signal(signal.SIGKILL)  # SDL games ignore SIGTERM
		game.wait(timeout=30)
	proof.mkdir(parents=True, exist_ok=True)
	if purchase:
		stacked([purchase], proof / "ingame_purchase.png")
	if windows:
		stacked(windows, proof / "ingame_depots.png")
	if views:
		stacked(views, proof / "ingame_lines.png")
	return errors
