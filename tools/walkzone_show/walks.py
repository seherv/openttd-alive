"""Checks how peeps walk to and from the scene's stops by their walk zones, through `peeps_walkzone walk`.

Usage: python3 walks.py <scene dir> <binary> <work dir>
The scene dir is a walkzone_show/run.sh work dir. The script loads its end save headless in a fresh work dir, lights the
T junction south of the bus stop, by the bridge, and a month later prints the walk lines it checks:
- the mixed station reads a tile just south of its bus part from that part, not from its platform 3 tiles further,
- each tile across the railway on the rows between the crossing and the bridge that the bus stop's zone reaches, a house
  or a road as the town grew, is reached the long way, round by one of them,
- a walk from the tile south of the lit junction to the bus stop presses that light both ways, and one east of the stop none,
- a tile across the railway within the straight walk that the zone misses exists, so a peep let off there does not walk on.
Exits 1 when a check fails.
"""

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

CFG = """[gui]
autosave_interval = 0
[newgrf]
peeps_industries.grf =
peeps_houses.grf =
peeps_roads.grf =
peeps_road_vehicles.grf =
"""
# fresh_dir's mark (testlib.sh): only a dir holding it is emptied.
MARKER = ".peeps_test_dir"
# Tiles west of the railway the house and outside-zone searches scan, from the railway's column and the centre row.
WEST_COLUMNS = range(-8, 0)
ROWS = range(-8, 9)


def scene(run_log: Path) -> dict[str, list[int]]:
    found = {}
    for line in run_log.read_text().splitlines():
        match = re.search(r"WALKSHOW (bus|rail|mixed) (.*)", line)
        if match:
            found[match.group(1)] = [int(word) for word in re.findall(r"-?\d+", match.group(2))]
    return found


def walk_lines(scene_dir: Path, binary: Path, work: Path, commands: list[str], light: tuple[int, int]) -> dict[tuple[int, int, int], str]:
    """Runs the save with the light built and @p commands logged a month on, and returns each walk line by station, x and y."""
    if work.exists() and any(work.iterdir()) and not (work / MARKER).exists():
        raise SystemExit(f"refusing to empty {work}: not a test run dir")
    shutil.rmtree(work, ignore_errors=True)
    (work / "scripts").mkdir(parents=True)
    (work / MARKER).touch()
    for shared in ("newgrf", "ai"):
        (work / shared).symlink_to(scene_dir / shared)
    (work / "test.cfg").write_text(CFG)
    x, y = light
    # The scene AI's company, the first, owns the road. The walks run a month later, once the zones round the new light have flooded again.
    (work / "scripts/game_start.scr").write_text(f"script lights.txt\npeeps_lights 1 {x} {y}\nscript\nschedule on-next-calendar-month scripts/m1.scr\n")
    (work / "scripts/m1.scr").write_text("script walks.txt\n" + "\n".join(commands) + "\nscript\nquit\n")
    env = os.environ | {"PEEPS_TEST": "1"}
    args = [str(binary), "-x", "-c", str(work / "test.cfg"), "-g", str(scene_dir / "save/walkshow.sav"), "-v", "null:until_exit", "-s", "null", "-m", "null"]
    with open(work / "run.log", "w") as log:
        subprocess.run(args, cwd=work, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=300, check=False)
    lights = [line for line in (work / "lights.txt").read_text().splitlines() if line.startswith("lights,")]
    print("light:", " ".join(lights) or "no lights line")
    lines = {}
    for line in (work / "walks.txt").read_text().splitlines():
        if line.startswith("walkwalk,"):
            fields = line.split(",")
            lines[(int(fields[1]), int(fields[2]), int(fields[3]))] = line
    return lines


def halves_of(line: str) -> int | None:
    match = re.search(r"halves (\d+)", line)
    return int(match.group(1)) if match else None


def main() -> None:
    scene_dir = Path(sys.argv[1]).resolve()
    binary = Path(sys.argv[2]).resolve()
    work = Path(sys.argv[3]).resolve()
    found = scene(scene_dir / "run.log")
    r, north, south, _cx, cy = found["rail"]
    bus, bus_x, bus_y = found["bus"]
    mixed, mixed_bus_x, mixed_bus_y, mixed_rail_x, mixed_rail_y, joined = found["mixed"]
    # The bridge road's T junction: the crossing road's is too close to the level crossing for lights.
    junction = (bus_x, south)

    mixed_place = (mixed_bus_x, mixed_bus_y + 2)
    lit_place = (bus_x, south + 1)
    unlit_place = (bus_x + 1, cy)
    west = [(r + dx, cy + dy) for dx in WEST_COLUMNS for dy in ROWS]
    commands = [f"peeps_walkzone walk {mixed} {mixed_place[0]} {mixed_place[1]}"]
    commands += [f"peeps_walkzone walk {bus} {x} {y}" for x, y in [lit_place, unlit_place, *west]]
    lines = walk_lines(scene_dir, binary, work, commands, junction)

    failures = []

    def check(ok: bool, what: str, line: str) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {what}: {line}")
        if not ok:
            failures.append(what)

    mixed_line = lines[(mixed, *mixed_place)]
    mixed_halves = halves_of(mixed_line)
    # Two tiles of open land from the bus part are 3 half tiles, against 9 from the platform's south end.
    check(joined == 1 and mixed_halves is not None and mixed_halves <= 4, "mixed station reads its bus part", mixed_line)

    reached = []
    for x, y in west:
        line = lines[(bus, x, y)]
        halves = halves_of(line)
        # On the rows from the crossing's to the bridge's, a straight walk crosses the railway at one of them.
        if halves is None or not north < y < south:
            continue
        straight = 2 * (abs(x - bus_x) + abs(y - bus_y)) - 1
        reached.append((halves - straight, x, y, line))
    reached.sort(reverse=True)
    detours_summary = f"{len(reached)} tiles across the railway walk the long way, longest detour {reached[0][0] if reached else 0} halves"
    check(bool(reached) and all(detour >= 2 for detour, *_ in reached), detours_summary, reached[0][3] if reached else "no tile in the zone")

    lit_line = lines[(bus, *lit_place)]
    mark = f"{junction[0]}:{junction[1]}@"
    to_part, _, from_part = lit_line.partition("presses from")
    check(mark in to_part.split("presses to", 1)[-1] and mark in from_part, "walk over the lit junction presses it both ways", lit_line)
    unlit_line = lines[(bus, *unlit_place)]
    check(unlit_line.endswith("presses to,presses from"), "walk east of the stop presses nothing", unlit_line)

    outside = [lines[(bus, x, y)] for x, y in west if "zone none" in lines[(bus, x, y)] and "walks yes" in lines[(bus, x, y)]]
    check(bool(outside), f"{len(outside)} tiles across the railway within the straight walk lie outside the zone, so no walk on", outside[0] if outside else "none found")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
