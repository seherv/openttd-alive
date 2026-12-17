"""Screenshots of the DeepBayShow scene at normal and 2x zoom, the base pictures deep_bay_mockup.py sends to Gemini.

Usage: SHOT_DISPLAY=:86 uv run --with pillow shots.py <scene dir> <binary> <out dir>
The scene dir is a deep_bay_show/run.sh work dir, whose save it loads paused and whose run.log names the scene's box.
Writes scene_normal.png and scene_2x.png, each the box and the vehicles standing in it, cropped to 16:9 for Gemini.
Start the X server first, at 1920x1200 or more.
"""

import os
import re
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent / "bay_show"))
from shots import CFG, SCREEN, Game

# Console zoom levels and a tile's screen width at each.
ZOOMS = {"2x": (1, 128), "normal": (2, 64)}
ASPECT = 16 / 9


def scene_box(run_log: Path) -> tuple[int, int, int, int]:
	"""The scene's corner tiles x0, y0, x1, y1, from the DeepBayShow scene line of the run log."""
	match = re.search(r"DEEPBAYSHOW scene (\d+),(\d+) to (\d+),(\d+)", run_log.read_text())
	if not match:
		raise SystemExit(f"no scene line in {run_log}")
	x0, y0, x1, y1 = (int(value) for value in match.groups())
	return x0, y0, x1, y1


def crop_box(box: tuple[int, int, int, int], centre: tuple[int, int], tile_width: int) -> tuple[int, int, int, int]:
	"""The screen rectangle that frames every tile of the box, with headroom for vehicles, widened to 16:9.

	The view is centred on the centre tile, and a tile's diamond sits (y - x) half widths across and (x + y) quarter
	widths down from it.
	"""
	x0, y0, x1, y1 = box
	cx, cy = centre
	corners = [(x, y) for x in (x0, x1) for y in (y0, y1)]
	across = [(y - cy - (x - cx)) * tile_width / 2 for x, y in corners]
	down = [(x - cx + y - cy) * tile_width / 4 for x, y in corners]
	left = min(across) - tile_width / 2
	right = max(across) + tile_width / 2
	top = min(down) - tile_width / 4 - tile_width * 0.6
	bottom = max(down) + tile_width / 4 + tile_width * 0.15
	width = right - left
	height = bottom - top
	if width / height < ASPECT:
		width = height * ASPECT
	else:
		height = width / ASPECT
	middle_x = SCREEN[0] / 2 + (left + right) / 2
	middle_y = SCREEN[1] / 2 + (top + bottom) / 2
	return round(middle_x - width / 2), round(middle_y - height / 2), round(middle_x + width / 2), round(middle_y + height / 2)


def prepare(work: Path) -> None:
	if work.exists():
		shutil.rmtree(work)
	(work / "scripts").mkdir(parents=True)
	(work / "newgrf").mkdir()
	for grf in ["industryset/build/peeps_industries.grf", "vehicleset/build/peeps_road_vehicles.grf", "roadset/build/peeps_roads.grf"]:
		shutil.copy(ROOT / grf, work / "newgrf")
	shutil.copytree(HERE / "DeepBayShow", work / "ai/DeepBayShow")
	(work / "x.cfg").write_text(CFG)
	(work / "scripts/game_start.scr").write_text("pause\n")


def main() -> None:
	scene_dir = Path(sys.argv[1]).resolve()
	binary = Path(sys.argv[2]).resolve()
	out = Path(sys.argv[3]).resolve()
	display = os.environ.get("SHOT_DISPLAY", ":86")
	box = scene_box(scene_dir / "run.log")
	centre = ((box[0] + box[2]) // 2, (box[1] + box[3]) // 2)
	out.mkdir(parents=True, exist_ok=True)
	work = out / "game"
	prepare(work)
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		shutil.copy(compat, work / "ai")
	game = Game(work, binary, scene_dir / "save/deepbay.sav", display)
	try:
		time.sleep(12)
		# Closes the warning a save gives when a set was rebuilt since the scene was made, which covers the stops.
		game.xdotool("key", "Delete")
		game.xdotool("mousemove", "5", str(SCREEN[1] - 5))
		for zoom, (level, tile_width) in ZOOMS.items():
			game.console(f"zoomto {level}", f"scrollto instant {centre[0]} {centre[1]}", settle=0.6)
			full = game.grab()
			shot = full.crop(crop_box(box, centre, tile_width))
			shot.save(out / f"scene_{zoom}.png")
	finally:
		game.stop()
	shutil.rmtree(work)


if __name__ == "__main__":
	main()
