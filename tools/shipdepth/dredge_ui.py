"""Drives the dredging tool through the GUI on the dredge scene's month 4 save and shoots what it shows.

Usage: SHOT_DISPLAY=:91 uv run --with pillow python -I dredge_ui.py <scene dir> <binary> <out dir> [calibrate]
The scene dir is a `run.sh <dir> 12 dredge` work dir. As the ShipDepth company, with the depth view up, it drags a lane
over the 9 m quay's 7 m ring, shoots the depth list as lane.png, picks the 9 m row and shoots the dug lane as done.png.
Then it opens the list and closes it with Escape and with a click elsewhere, and drags land and water mixed, one tile,
a dock with water round it, the dock alone and the whole map at 8x out, shooting each. Last, with the company down to
a little money, it shoots the greyed rows as broke.png and clicks one. Each step logs `peeps_dredge info` and the
depths it touched to <step>_before.txt and <step>_after.txt in the out dir. With `calibrate` it only drags the lane and
shoots the screen.
Start the X server first, at 1920x1200.
"""

import os
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/roadset/bay_show"))
from shots import SCREEN, Game

NEWS = ["arrival_player", "arrival_other", "accident", "accident_other", "company_info", "open", "close", "economy",
	"production_player", "production_other", "production_nobody", "advice", "new_vehicles", "acceptance", "cargo_flow",
	"councils", "general", "people"]
CFG = "[gui]\nautosave_interval = 0\n[news_display]\n" + "".join(f"{key} = off\n" for key in NEWS)

# The view centre and a tile's screen width at normal zoom.
CENTRE = (124, 74)
TILE_WIDTH = 64
# The dredging button of the waterways toolbar, from a calibrate shot.
DREDGE_BUTTON = (1387, 70)
# Each drag's start and end tile, as the tool sees them. The lane is in the 7 m ring west of the 9 m quay, on a column
# that shows soundings. The dock drag covers the 9 m quay's dock and the water round it, the quay drag the dock alone.
DRAGS = {
	"lane": ((123, 70), (123, 77)),
	"escape": ((124, 70), (124, 75)),
	"elsewhere": ((125, 70), (125, 75)),
	"mixed": ((136, 80), (146, 80)),
	"one": ((124, 72), (124, 72)),
	"dock": ((138, 68), (142, 72)),
	"quay": ((140, 70), (140, 70)),
	"broke": ((122, 70), (122, 77)),
}
# The whole 256 map at 8x out, where a tile is 8 pixels wide, corner to corner round its middle.
MAP_CENTRE = (128, 128)
MAP_TILE_WIDTH = 8
MAP_DRAG = ((1, 1), (254, 254))
# The rows below the cursor, from a calibrate shot: the first depth row's middle and the row pitch.
FIRST_ROW = 63
ROW_PITCH = 15
# The lane's rows start at 8 m, then 9 m. The ShipDepth company's big tanker marks 13.5 m.
LANE_ROW = 1
BROKE_MONEY = 30000
CROP = (960, 600)


def screen_spot(tile: tuple[int, int], centre: tuple[int, int] = CENTRE, tile_width: int = TILE_WIDTH) -> tuple[int, int]:
	"""The screen pixel of a sea level tile's middle, with the view centred on a tile at a tile width."""
	x, y = tile
	cx, cy = centre
	across = (y - cy - (x - cx)) * tile_width // 2
	down = (x - cx + y - cy) * tile_width // 4
	return SCREEN[0] // 2 + across, SCREEN[1] // 2 + down


def click(game: Game, spot: tuple[int, int], settle: float = 0.4) -> None:
	game.xdotool("mousemove", str(spot[0]), str(spot[1]))
	time.sleep(0.2)
	game.xdotool("click", "1")
	time.sleep(settle)


def drag(game: Game, first: tuple[int, int], last: tuple[int, int]) -> None:
	"""Drags the tool in hand from one screen pixel to another, leaving the pointer where the list opens."""
	game.xdotool("mousemove", str(first[0]), str(first[1]))
	time.sleep(0.2)
	game.xdotool("mousedown", "1")
	time.sleep(0.2)
	for step in range(1, 6):
		x = first[0] + (last[0] - first[0]) * step // 5
		y = first[1] + (last[1] - first[1]) * step // 5
		game.xdotool("mousemove", str(x), str(y))
		time.sleep(0.1)
	game.xdotool("mouseup", "1")
	time.sleep(0.6)


def row_spot(release: tuple[int, int], row: int) -> tuple[int, int]:
	"""A depth row's middle in a list opened at @p release."""
	return release[0] + 20, release[1] + FIRST_ROW + row * ROW_PITCH


def crop_round(image, spot: tuple[int, int]):
	"""A 960x600 crop holding @p spot a little left of and above its middle, so a list below it shows whole."""
	left = min(max(spot[0] - CROP[0] // 3, 0), SCREEN[0] - CROP[0])
	top = min(max(spot[1] - CROP[1] // 3, 0), SCREEN[1] - CROP[1])
	return image.crop((left, top, left + CROP[0], top + CROP[1]))


def log(game: Game, out: Path, name: str, area: tuple[tuple[int, int], tuple[int, int]]) -> None:
	(x1, y1), (x2, y2) = area
	(out / f"{name}.txt").write_text(game.console("peeps_dredge info", f"peeps_dredge depth {x1} {y1} {x2} {y2}"))


def prepare(work: Path, binary: Path, scene_dir: Path) -> None:
	if work.exists():
		shutil.rmtree(work)
	(work / "scripts").mkdir(parents=True)
	(work / "newgrf").mkdir()
	# The scene's own copy, so a ship set rebuilt since loads no stand-in with a warning over the view.
	shutil.copy(scene_dir / "newgrf/peeps_ships.grf", work / "newgrf")
	shutil.copytree(HERE / "ShipDepth", work / "ai/ShipDepth")
	shutil.copytree(ROOT / "tools/roadset/diagonal_show/BendsIdle", work / "ai/BendsIdle")
	for compat in (binary.parent / "ai").glob("compat_*.nut"):
		shutil.copy(compat, work / "ai")
	(work / "x.cfg").write_text(CFG)
	(work / "scripts/game_start.scr").write_text("peeps_drivers waive\nsetting locale.currency EUR\n")


def open_list(game: Game, out: Path, name: str) -> tuple[int, int]:
	"""Logs a drag's area, drags it and shoots what opened as <name>.png, returning where the list opened."""
	area = DRAGS[name]
	log(game, out, f"{name}_before", area)
	release = screen_spot(area[1])
	drag(game, screen_spot(area[0]), release)
	crop_round(game.grab(), release).save(out / f"{name}.png")
	return release


def main() -> None:
	scene_dir = Path(sys.argv[1]).resolve()
	binary = Path(sys.argv[2]).resolve()
	out = Path(sys.argv[3]).resolve()
	calibrate = sys.argv[4:] == ["calibrate"]
	display = os.environ.get("SHOT_DISPLAY", ":91")
	out.mkdir(parents=True, exist_ok=True)
	work = out / "game"
	prepare(work, binary, scene_dir)
	game = Game(work, binary, scene_dir / "save/dredge_mid.sav", display)
	try:
		time.sleep(12)
		game.xdotool("mousemove", "5", str(SCREEN[1] - 5))
		game.console("join 1", "zoomto 2", f"scrollto instant {CENTRE[0]} {CENTRE[1]}")
		game.xdotool("key", "shift+F9")
		time.sleep(0.6)
		click(game, DREDGE_BUTTON)
		release = open_list(game, out, "lane")
		if calibrate:
			game.grab().save(out / "calibrate.png")
			return
		click(game, row_spot(release, LANE_ROW), settle=0.3)
		crop_round(game.grab(), release).save(out / "done.png")
		time.sleep(2)
		log(game, out, "lane_after", DRAGS["lane"])

		open_list(game, out, "escape")
		game.xdotool("key", "Escape")
		time.sleep(0.4)
		game.grab().save(out / "escape_closed.png")
		log(game, out, "escape_after", DRAGS["escape"])
		click(game, DREDGE_BUTTON)

		release = open_list(game, out, "elsewhere")
		click(game, (release[0] - 300, release[1] - 200))
		game.grab().save(out / "elsewhere_closed.png")
		log(game, out, "elsewhere_after", DRAGS["elsewhere"])

		for name in ["mixed", "one", "dock", "quay"]:
			open_list(game, out, name)
			if name == "quay":
				# The refusal shows at the tile's spot, up and left of the dock building, past the crop.
				game.grab().save(out / "quay_full.png")
			game.xdotool("key", "Escape")
			time.sleep(0.4)
			log(game, out, f"{name}_after", DRAGS[name])
			click(game, DREDGE_BUTTON)

		game.console("zoomto 5", f"scrollto instant {MAP_CENTRE[0]} {MAP_CENTRE[1]}")
		log(game, out, "map_before", ((0, 0), (0, 0)))
		map_release = screen_spot(MAP_DRAG[1], MAP_CENTRE, MAP_TILE_WIDTH)
		drag(game, screen_spot(MAP_DRAG[0], MAP_CENTRE, MAP_TILE_WIDTH), map_release)
		game.grab().save(out / "map.png")
		game.xdotool("key", "Escape")
		time.sleep(0.4)
		log(game, out, "map_after", ((0, 0), (0, 0)))
		game.console("zoomto 2", f"scrollto instant {CENTRE[0]} {CENTRE[1]}")
		click(game, DREDGE_BUTTON)

		game.console("setting difficulty.infinite_money false", f"peeps_wear money 1 {BROKE_MONEY}")
		release = open_list(game, out, "broke")
		click(game, row_spot(release, 6))
		log(game, out, "broke_after", DRAGS["broke"])
	finally:
		game.stop()
	shutil.rmtree(work)


if __name__ == "__main__":
	main()
