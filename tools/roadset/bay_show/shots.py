"""Screenshots of the BayShow scenes at normal, 2x and 4x zoom, for the lay-by contact sheets.

Usage: SHOT_DISPLAY=:84 uv run --with pillow shots.py <scene dir> <binary> <out dir> [steps]...
The scene dir is a bay_show/run.sh work dir, whose save it loads and whose run.log names each scene's tile. The game
loads paused, then for each step count in turn steps that many ticks, logs peeps_bays to bays_<n>.txt in the out dir and
shoots every scene at each zoom as <scene>_<zoom>_<n>.png. The steps are deterministic, so every build given the same
counts shows the buses at the same places. SHOT_ZOOMS limits the zooms, as in "4x 2x". Start the X server first, at
1920x1200 or more.
"""

import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SCREEN = (1920, 1200)
# Console zoom levels, nearest first, and a tile's screen width at each.
ZOOMS = {"4x": (0, 256), "2x": (1, 128), "normal": (2, 64)}
# Each crop spans this many tiles' screen width across and half that down.
CROP_TILES = 5
CONSOLE_GROUND = (16, 16, 16)
DEFAULT_STEPS = [0, 40, 40, 40, 40, 40]
CFG = """[misc]
display_opt = SHOW_TOWN_NAMES|FULL_ANIMATION|FULL_DETAIL
[gui]
autosave_interval = 0
[news_display]
open = off
close = off
"""


def scenes(run_log: Path) -> dict[str, tuple[int, int, str, int]]:
    """Each scene's first stop tile, axis and length, from the BayShow lines of the run log."""
    found = {}
    for line in run_log.read_text().splitlines():
        match = re.search(r"BAYSHOW scene (\w+) (\d+),(\d+) axis (\w) tiles (\d+)", line)
        if match:
            name, x, y, axis, length = match.groups()
            found[name] = (int(x), int(y), axis, int(length))
    return found


def centre(scene: tuple[int, int, str, int]) -> tuple[int, int]:
    """The tile to centre a scene on: its stop's middle tile, rounded toward the first."""
    x, y, axis, length = scene
    half = (length - 1) // 2
    return (x + half, y) if axis == "x" else (x, y + half)


class Game:
    """The game on an X display, driven through its console with xdotool."""

    def __init__(self, work: Path, binary: Path, save: Path, display: str):
        self.work = work
        self.display = display
        self.token = 0
        env = dict(os.environ, DISPLAY=display, PEEPS_TEST="1")
        log = (work / "gui.log").open("w")
        command = [str(binary), "-c", str(work / "x.cfg"), "-g", str(save), "-v", "sdl", "-s", "null", "-m", "null", "-r", f"{SCREEN[0]}x{SCREEN[1]}"]
        self.process = subprocess.Popen(command, cwd=work, env=env, stdout=log, stderr=subprocess.STDOUT)

    def xdotool(self, *args: str) -> None:
        subprocess.run(["xdotool", *args], env=dict(os.environ, DISPLAY=self.display), check=True, timeout=60)

    def grab(self) -> Image.Image:
        full = self.work / "shot.png"
        subprocess.run(["import", "-display", self.display, "-window", "root", str(full)], check=True, timeout=60)
        with Image.open(full) as image:
            return image.convert("RGB")

    def console_open(self) -> bool:
        """Whether the console covers the top of the screen, from its dark ground on the right, where its lines never reach."""
        image = self.grab()
        return all(image.getpixel(spot) == CONSOLE_GROUND for spot in [(SCREEN[0] - 60, 100), (SCREEN[0] - 60, 300)])

    def toggle_console(self, want_open: bool) -> None:
        for _ in range(5):
            if self.console_open() == want_open:
                return
            self.xdotool("key", "grave")
            time.sleep(0.3)
        shutil.copy(self.work / "shot.png", self.work.parent / "console_stuck.png")
        raise RuntimeError(f"console stays {'closed' if want_open else 'open'}, screen in console_stuck.png")

    def console(self, *lines: str, settle: float = 0.6) -> str:
        """Runs console lines and returns their output. xdotool drops keys now and then, so it checks the log and retries."""
        self.token += 1
        token = f"pose{self.token}"
        log = self.work / "console.txt"
        for _ in range(3):
            log.unlink(missing_ok=True)
            self.toggle_console(True)
            for line in [f"script {log}", *lines, f"echo {token}", "script"]:
                self.xdotool("type", "--delay", "12", line)
                self.xdotool("key", "Return")
            self.toggle_console(False)
            time.sleep(settle)
            text = log.read_text(errors="replace") if log.exists() else ""
            if token in text and "ERROR" not in text:
                return text
            if any(line.startswith("step") for line in lines) and text:
                raise RuntimeError(f"a step may have run twice: {text}")
        raise RuntimeError(f"console lines failed: {lines}")

    def shoot(self, path: Path, tile_width: int) -> None:
        image = self.grab()
        width = tile_width * CROP_TILES
        height = width // 2
        left = SCREEN[0] // 2 - width // 2
        top = SCREEN[1] // 2 - height // 2
        image.crop((left, top, left + width, top + height)).save(path)

    def stop(self) -> None:
        # The SDL driver answers SIGTERM with the quit prompt, so only SIGKILL ends it.
        self.process.kill()
        self.process.wait(timeout=30)


def prepare(work: Path) -> None:
    if work.exists():
        shutil.rmtree(work)
    (work / "scripts").mkdir(parents=True)
    (work / "newgrf").mkdir()
    for grf in ["industryset/build/peeps_industries.grf", "vehicleset/build/peeps_road_vehicles.grf", "roadset/build/peeps_roads.grf"]:
        shutil.copy(ROOT / grf, work / "newgrf")
    shutil.copytree(HERE / "BayShow", work / "ai/BayShow")
    (work / "x.cfg").write_text(CFG)
    (work / "scripts/game_start.scr").write_text("peeps_drivers waive\npause\n")


def main() -> None:
    scene_dir = Path(sys.argv[1]).resolve()
    binary = Path(sys.argv[2]).resolve()
    out = Path(sys.argv[3]).resolve()
    steps = [int(step) for step in sys.argv[4:]] or DEFAULT_STEPS
    display = os.environ.get("SHOT_DISPLAY", ":84")
    zooms = os.environ.get("SHOT_ZOOMS", " ".join(ZOOMS)).split()
    places = scenes(scene_dir / "run.log")
    out.mkdir(parents=True, exist_ok=True)
    work = out / "game"
    prepare(work)
    for compat in (binary.parent / "ai").glob("compat_*.nut"):
        shutil.copy(compat, work / "ai")
    game = Game(work, binary, scene_dir / "save/bayshow.sav", display)
    try:
        time.sleep(12)
        # Closes the warning a save gives when a set was rebuilt since the scene was made, which covers the stops.
        game.xdotool("key", "Delete")
        game.xdotool("mousemove", "5", str(SCREEN[1] - 5))
        for n, step in enumerate(steps):
            if step:
                game.console(f"step {step}", settle=step * 0.03 + 0.5)
            (out / f"bays_{n}.txt").write_text(game.console("peeps_bays"))
            for zoom, (level, tile_width) in ZOOMS.items():
                if zoom not in zooms:
                    continue
                for name, scene in places.items():
                    x, y = centre(scene)
                    game.console(f"zoomto {level}", f"scrollto instant {x} {y}", settle=0.4)
                    game.shoot(out / f"{name}_{zoom}_{n}.png", tile_width)
    finally:
        game.stop()
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
