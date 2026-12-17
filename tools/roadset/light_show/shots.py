"""Screenshots of the traffic light posts in the roadlights test scenes at normal, 2x and 4x zoom, for the contact sheets.

Usage: SHOT_DISPLAY=:84 uv run --with pillow shots.py <scene dir> <binary> <out dir> [poses.json]
The scene dir is a tools/roadlights/run.sh work dir, whose end save it loads paused and whose run.log names each
junction. Without a poses file it presses the cross, steps until the cross is in Keep with a vehicle inside and then in
its walk turn, and writes the steps it took to poses.json in the out dir. With one it replays those steps, which play
out alike with any light art, so every direction shows the same moment. Each pose is shot as <pose>_<zoom>.png. Start
the X server first, at 1920x1200 or more.
"""

import json
import os
import re
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from bay_show.shots import CFG, SCREEN, Game  # noqa: E402

# Console zoom levels, nearest first, a tile's screen width at each and how many tiles a crop spans across.
ZOOMS = {"4x": (0, 256, 2), "2x": (1, 128, 3), "normal": (2, 64, 4)}
# Each pose and the junctions it shows: a lit X and T at rest, the hillside T and the X with a one-way arm and a stub, the
# X in Keep and in its walk turn.
POSES = {"rest": ("cross", "tee", "hill", "oneway"), "keep": ("cross",), "walk": ("cross",)}
STEP = 4
# Ticks into the walk turn before the shot, so the vehicles that came up have stopped at the lights.
WALK_SETTLE = 24
REST, KEEP, WALK = 0, 1, 4


def junctions(run_log: Path) -> dict[str, tuple[int, int]]:
	found = {}
	for line in run_log.read_text().splitlines():
		match = re.search(r"LIGHTTEST junction (\w+) (\d+) (\d+)", line)
		if match:
			found[match.group(1)] = (int(match.group(2)), int(match.group(3)))
	return found


def phase(listing: str, tile: tuple[int, int]) -> int:
	match = re.search(rf"light,{tile[0]},{tile[1]},arms,\d+,phase,(\d+)", listing)
	if match is None:
		raise RuntimeError(f"no light at {tile}")
	return int(match.group(1))


class Shooter:
	"""Runs the steps of a shot plan on the game, recording them, and shoots each pose's junctions at every zoom."""

	def __init__(self, game: Game, places: dict[str, tuple[int, int]], out: Path):
		self.game = game
		self.places = places
		self.out = out
		self.actions: list[list[str | int]] = []

	def step(self, ticks: int) -> None:
		self.game.console(f"step {ticks}", settle=ticks * 0.03 + 0.5)
		self.actions.append(["step", ticks])

	def press(self, tile: tuple[int, int]) -> None:
		self.game.console(f"peeps_lights press {tile[0]} {tile[1]}")
		self.actions.append(["press", tile[0], tile[1]])

	def shoot(self, pose: str) -> None:
		for zoom, (level, tile_width, tiles) in ZOOMS.items():
			for name in POSES[pose]:
				x, y = self.places[name]
				self.game.console(f"zoomto {level}", f"scrollto instant {x} {y}", settle=0.4)
				image = self.game.grab()
				width = tile_width * tiles
				height = width // 2
				left, top = SCREEN[0] // 2 - width // 2, SCREEN[1] // 2 - height // 2 - tile_width // 8
				image.crop((left, top, left + width, top + height)).save(self.out / f"{pose}_{name}_{zoom}.png")
		self.actions.append(["shoot", pose])

	def lights(self) -> str:
		return self.game.console("peeps_lights list")

	def vehicles_on(self, tile: tuple[int, int]) -> int:
		return self.game.console(f"peeps_lights tile {tile[0]} {tile[1]}").count("lightveh,")


def discover(shooter: Shooter) -> None:
	cross = shooter.places["cross"]
	for _ in range(200):
		listing = shooter.lights()
		if all(phase(listing, shooter.places[name]) == REST for name in POSES["rest"]):
			break
		shooter.step(STEP)
	else:
		raise RuntimeError("the rest junctions never all rest")
	shooter.shoot("rest")
	shooter.press(cross)
	kept = False
	for _ in range(400):
		shooter.step(STEP)
		now = phase(shooter.lights(), cross)
		if not kept and now == KEEP and shooter.vehicles_on(cross) > 0:
			shooter.shoot("keep")
			kept = True
		if now == WALK:
			shooter.step(WALK_SETTLE)
			if not kept:
				raise RuntimeError("the cross reached its walk turn with no vehicle inside during Keep")
			shooter.shoot("walk")
			return
		if now == REST and kept:
			shooter.press(cross)
	raise RuntimeError("the cross never reached its walk turn")


def replay(shooter: Shooter, actions: list[list[str | int]]) -> None:
	for action in actions:
		if action[0] == "step":
			shooter.step(int(action[1]))
		elif action[0] == "press":
			shooter.press((int(action[1]), int(action[2])))
		else:
			shooter.shoot(str(action[1]))


def main() -> None:
	scene_dir = Path(sys.argv[1]).resolve()
	binary = Path(sys.argv[2]).resolve()
	out = Path(sys.argv[3]).resolve()
	plan = json.loads(Path(sys.argv[4]).read_text()) if len(sys.argv) > 4 else None
	display = os.environ.get("SHOT_DISPLAY", ":84")
	out.mkdir(parents=True, exist_ok=True)
	work = out / "game"
	if work.exists():
		shutil.rmtree(work)
	(work / "scripts").mkdir(parents=True)
	shutil.copytree(scene_dir / "newgrf", work / "newgrf")
	shutil.copytree(scene_dir / "ai", work / "ai")
	(work / "x.cfg").write_text(CFG)
	(work / "scripts/game_start.scr").write_text("peeps_drivers waive\npause\n")
	game = Game(work, binary, scene_dir / "save/lighttest.sav", display)
	shooter = Shooter(game, junctions(scene_dir / "run.log"), out)
	try:
		time.sleep(12)
		game.xdotool("mousemove", "5", str(SCREEN[1] - 5))
		if plan is None:
			discover(shooter)
			(out / "poses.json").write_text(json.dumps(shooter.actions) + "\n")
		else:
			replay(shooter, plan)
	finally:
		game.stop()
	shutil.rmtree(work)


if __name__ == "__main__":
	main()
