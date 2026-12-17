"""Screenshots of the walk zone scene: the coverage overlays and the build preview, each cropped round the screen centre.

Usage: SHOT_DISPLAY=:91 uv run --with pillow shots.py <scene dir> <binary> <out dir>
The scene dir is a walkzone_show/run.sh work dir. The script loads its end save paused, and its run.log names each
part's station and tile. The script shoots <out dir>/<name>.png for each shot in SHOTS order, then the breaking checks:
the preview beside the railway and at the canal's edge, a preview joining the bus stop, and the bus stop's overlay
after its level crossing and then its bridge are cleared. Each shot repeats after scrolling away and back, so a stale
overlay shows as a difference between the two. Start the X server first, at 1920x1200.
"""

import re
import shutil
import sys
import os
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "roadset"))
from bay_show.shots import SCREEN, Game  # noqa: E402

CFG = """[misc]
display_opt = SHOW_TOWN_NAMES|FULL_ANIMATION|FULL_DETAIL
[gui]
autosave_interval = 0
station_show_coverage = true
station_dragdrop = true
[news_display]
open = off
close = off
"""
# Normal zoom: a tile is 64 pixels wide, and a step along x moves it down-left, along y down-right.
ZOOM = 2
TILE_X = (-32, 16)
TILE_Y = (32, 16)
CROP = (1100, 640)
CENTRE = (SCREEN[0] // 2, SCREEN[1] // 2)


def scene(run_log: Path) -> dict[str, list[int]]:
    found = {}
    for line in run_log.read_text().splitlines():
        match = re.search(r"WALKSHOW (bus|railstation|truck|rail|canal|crossing|bridge|town) (.*)", line)
        if match:
            found[match.group(1)] = [int(word) for word in re.findall(r"-?\d+", match.group(2))]
    return found


class Shots:
    def __init__(self, game: Game, out: Path):
        self.game = game
        self.out = out

    def shoot(self, name: str, crop: tuple[int, int] = CROP) -> None:
        image = self.game.grab()
        if crop == SCREEN:
            image.save(self.out / f"{name}.png")
            return
        left = CENTRE[0] - crop[0] // 2
        top = CENTRE[1] - crop[1] // 2
        image.crop((left, top, left + crop[0], top + crop[1])).save(self.out / f"{name}.png")

    def look(self, x: int, y: int, zoom: int = ZOOM) -> None:
        self.game.console(f"zoomto {zoom}", f"scrollto instant {x} {y}", settle=0.5)

    def close_windows(self) -> None:
        self.game.xdotool("key", "Escape")
        self.game.xdotool("key", "shift+Delete")
        time.sleep(0.4)

    def mouse_at(self, dx: int, dy: int) -> None:
        """Moves the mouse to the tile dx, dy tiles from the one at the screen centre."""
        px = CENTRE[0] + dx * TILE_X[0] + dy * TILE_Y[0]
        py = CENTRE[1] + dx * TILE_X[1] + dy * TILE_Y[1]
        self.game.xdotool("mousemove", str(px), str(py))
        time.sleep(0.5)


def main() -> None:
    scene_dir = Path(sys.argv[1]).resolve()
    binary = Path(sys.argv[2]).resolve()
    out = Path(sys.argv[3]).resolve()
    display = os.environ.get("SHOT_DISPLAY", ":91")
    places = scene(scene_dir / "run.log")
    bus_id, bus_x, bus_y = places["bus"]
    rail_id, rail_x, rail_y = places["railstation"]
    truck_id, truck_x, truck_y = places["truck"]
    column = places["rail"][0]
    crossing_x, crossing_y = places["crossing"]
    bridge_x, bridge_y = places["bridge"]
    canal_x, canal_y, _ = places["canal"]
    town_id = places["town"][0]
    out.mkdir(parents=True, exist_ok=True)
    work = out / "game"
    if work.exists():
        shutil.rmtree(work)
    (work / "scripts").mkdir(parents=True)
    shutil.copytree(scene_dir / "newgrf", work / "newgrf")
    shutil.copytree(scene_dir / "ai", work / "ai")
    (work / "x.cfg").write_text(CFG)
    (work / "scripts/game_start.scr").write_text("pause\n")
    game = Game(work, binary, scene_dir / "save/walkshow.sav", display)
    shots = Shots(game, out)
    try:
        time.sleep(12)
        game.xdotool("mousemove", "5", str(SCREEN[1] - 5))

        game.console(f"peeps_stationwin {bus_id} catchment")
        shots.look(bus_x, bus_y)
        shots.shoot("bus_coverage")
        shots.close_windows()

        game.console(f"peeps_townwin town {town_id} catchment")
        # At 2x zoom (console level 1), since a house's blue or red outline hides under the building at normal zoom.
        shots.look(column - 3, bus_y + 1, 1)
        shots.shoot("town_coverage", (1500, 900))
        shots.close_windows()

        game.console(f"peeps_stationwin {truck_id} catchment")
        shots.look(truck_x, truck_y)
        shots.shoot("truck_coverage")
        shots.close_windows()

        game.console(f"peeps_stationwin {rail_id} catchment")
        shots.look(rail_x, rail_y)
        shots.shoot("rail_coverage", (1500, 900))
        shots.close_windows()

        # The bus stop preview in open land west of the side road, then beside the railway, at the canal's edge and
        # on the road tile beside the built stop, which joins it.
        shots.look(bus_x + 3, bus_y - 6)
        game.xdotool("key", "shift+F8")
        time.sleep(0.5)
        game.xdotool("key", "6")
        time.sleep(0.5)
        shots.mouse_at(0, 0)
        shots.shoot("preview_bus")
        shots.look(column + 1, bus_y - 1)
        shots.mouse_at(0, 0)
        shots.shoot("preview_bus_railway")
        shots.look(canal_x - 1, canal_y + 4)
        shots.mouse_at(0, 0)
        shots.shoot("preview_bus_canal")
        shots.look(bus_x, bus_y + 1)
        shots.mouse_at(0, 0)
        shots.shoot("preview_bus_join", SCREEN)
        # South of the bridge, where the catchment square reaches the town's houses over the railway and the zone does not.
        shots.look(column + 2, bus_y + 7)
        shots.mouse_at(0, 0)
        shots.shoot("preview_bus_south", SCREEN)
        shots.close_windows()

        # A rail station dragged 1 by 1, then out to 2 by 5, east of the railway.
        shots.look(column + 5, bus_y - 9)
        game.xdotool("key", "shift+F7")
        time.sleep(0.5)
        game.xdotool("key", "9")
        time.sleep(0.8)
        shots.mouse_at(0, 0)
        game.xdotool("mousedown", "1")
        time.sleep(0.4)
        shots.shoot("preview_rail_start", (1500, 900))
        shots.mouse_at(1, 4)
        shots.shoot("preview_rail_drag", (1500, 900))
        game.xdotool("key", "Escape")
        game.xdotool("mouseup", "1")
        shots.close_windows()

        # Clearing the level crossing, then the bridge, while the bus stop's overlay shows must redraw the overlay as it
        # floods again. Each shot must match the one taken after scrolling away and back, which redraws everything.
        game.console(f"peeps_stationwin {bus_id} catchment")
        for name, (x, y) in [("crossing", (crossing_x, crossing_y)), ("bridge", (bridge_x, bridge_y))]:
            shots.look(bus_x, bus_y)
            game.console(f"peeps_clear 1 {x} {y}", "unpause", settle=1.0)
            game.console("pause")
            shots.shoot(f"bus_coverage_{name}_cleared")
            shots.look(bus_x + 30, bus_y)
            shots.look(bus_x, bus_y)
            shots.shoot(f"bus_coverage_{name}_cleared_redrawn")
    finally:
        game.stop()
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
