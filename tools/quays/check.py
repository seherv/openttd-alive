"""Checks a quay scene run (run.sh) from the engine's berth log and the AI's ship lines.

Exits 1 on a failed build or command, a cache check line, a ship that never moored, two stretches held over one
tile, a ship moored off its stretch's middle or lane or not lying along it, a claim on the wrong water (the canal barge
on Q's sea quay or a sea ship on Q's canal quay), a berth wait over MAX_WAIT_TICKS, no 3-tile ship waiting at Q while a
2-tile ship takes its 2 free tiles, no yield, and no moment with ships on both sides of the pier. The south shore's
cases fail on a long ship that never takes the shorter stretch, a nomoor or basin tanker that takes a stretch or does
not stay loading at its quay with no water to moor on (the basin station's runs lie on a canal basin), a rival
tanker pushed out by the dock built beside it or not ending on its whole stretch, a ship at anchor on a docking
tile, a ship at anchor where the pier goes up that never weighs anchor, and the slope piers not refused and built in
turn (piers.txt). The terminal stations fail on a tanker before its tank farm that does not load about twice as fast
as the one beside it, a bulk ship whose slices do not slow from full to half speed when its silos go mid-load (only
cranes stay behind it), a ferry at the pier's end not served by the terminal at its root, and a piece built where
terms.txt expects a refusal. M is a 6-tile quay with a tank farm behind its middle 2 tiles. There it fails on a tanker
that does not moor along the farm or loads below full speed, and on a bulk ship that finds no room beside it.
"""

import argparse
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

TILE = 16
MOOR_GAP = 5
MAX_WAIT_TICKS = 40 * 74
STATION_Q = 0
STATION_PIER = 1
SEA_QUAY_Y = 20
CANAL_QUAY_Y = 9
# DiagDirection: NE = -x, SE = +y, SW = +x, NW = -y.
SIDE_STEP = {0: (-1, 0), 1: (0, 1), 2: (1, 0), 3: (0, -1)}
# Directions a ship lies in along a stretch whose piece is on a side of that axis: NE/SW sides run along y.
ALONG_DIRS = {0: {3, 7}, 2: {3, 7}, 1: {1, 5}, 3: {1, 5}}

BERTH = re.compile(r"\[berth\] (\w+) ship (\d+) station (\d+) tick (\d+)(.*)")
SHIP = re.compile(r"QUAYS ship (\w+) (\d+) (.+)$")
QUAY_SHIP = re.compile(r"quayship,(\d+),.*anchored (\d),loading (\d),docking (\d),stay (\d+)")
QUAY_RESULT = re.compile(r"quay,pier,(ok|error)")
STAY_MIN_TICKS = 100
# Routes whose stations have no water to moor on that their ships reach, so their tankers load on a docking tile.
NO_MOOR_ROUTES = {"nomoor", "basin"}
# The rival tanker's stretch, held through the rival dock's build.
RIVAL_STRETCH = "70_59,2"
# The slope piers, each refused, then built on the same tiles.
PIER_RESULTS = ["error", "ok", "error", "ok"]
STATION_TANKS = 11
STATION_BULK = 12
STATION_FERRY = 13
TERMINAL_STATIONS = {STATION_TANKS, STATION_BULK, STATION_FERRY}
MIDDLE_STATION = re.compile(r"QUAYS middle station (\d+)")
# The water tiles before M's tank farm.
MIDDLE_FARM = {(56, 20), (57, 20)}
# Full against half speed: the tanker before the tank farm takes its load in about half the other's time.
SPEED_RATIO = (1.6, 2.5)
# Pieces with no quay or pier root to serve, then a drag behind two stations' quays, each refused for its reason.
TERMINAL_RESULTS = [("error", "a terminal piece needs land")] * 4 + [("error", "a drag of terminal pieces must stay")]
TERMINAL_RESULT = re.compile(r"quay,cranes,(ok|error),?(a terminal piece needs land|a drag of terminal pieces must stay)?")
FAULT = re.compile(r"Assertion failed.*|Crash reason.*|QUAYS fail .*|.*Usage: .*|quay,\w+,error,.*|airport,\w+,error,.*|\[desync:0\].*")


@dataclass
class Stretch:
    station: int
    tile: tuple[int, int]
    length: int
    side: int

    def tiles(self) -> set[tuple[int, int]]:
        dx, dy = (0, 1) if SIDE_STEP[self.side][0] != 0 else (1, 0)
        return {(self.tile[0] + dx * i, self.tile[1] + dy * i) for i in range(max(self.length, 1))}


@dataclass
class Run:
    faults: list[str] = field(default_factory=list)
    names: dict[int, str] = field(default_factory=dict)
    routes: dict[int, str] = field(default_factory=dict)
    overhang: bool = False
    rival_dock: bool = False
    weighed: set[int] = field(default_factory=set)
    held: dict[int, Stretch] = field(default_factory=dict)
    at_dock: set[int] = field(default_factory=set)
    waiting: dict[int, tuple[int, int, int]] = field(default_factory=dict)  # ship: tick, length, station
    moors: dict[int, int] = field(default_factory=dict)
    waits: list[int] = field(default_factory=list)
    yields: int = 0
    long_waited_short_took: bool = False
    pier_both_sides: bool = False
    # ship: each visit's slices as (tick, factor), and the tick it freed its stretch, or 0 while it loads
    visits: dict[int, list[tuple[list[tuple[int, int]], int]]] = field(default_factory=dict)
    # M's station, its tanker's first claim there, and whether the bulk ship claimed there while the tanker held it
    middle_station: int = -1
    middle_tanker: Stretch | None = None
    middle_room: bool = False


def tile_of(text: str) -> tuple[int, int]:
    x, y = text.split("_")
    return int(x), int(y)


def check_moor(run: Run, ship: int, rest: list[str]) -> None:
    stretch = run.held.get(ship)
    if stretch is None:
        run.faults.append(f"ship {ship} moored with no stretch")
        return
    x, y, direction = int(rest[rest.index("at") + 1]), int(rest[rest.index("at") + 2]), int(rest[rest.index("dir") + 1])
    first = stretch.tile
    step_x, step_y = SIDE_STEP[stretch.side]
    if step_x == 0:
        along_ok = x == (2 * first[0] + stretch.length) * TILE // 2
        lane = first[1] * TILE + (TILE - MOOR_GAP if step_y > 0 else MOOR_GAP - 1)
        lane_ok = y == lane
    else:
        along_ok = y == (2 * first[1] + stretch.length) * TILE // 2
        lane = first[0] * TILE + (TILE - MOOR_GAP if step_x > 0 else MOOR_GAP - 1)
        lane_ok = x == lane
    if not along_ok or not lane_ok:
        run.faults.append(f"ship {ship} moored at {x},{y} off its stretch {stretch}")
    if direction not in ALONG_DIRS[stretch.side]:
        run.faults.append(f"ship {ship} moored facing {direction}, across its stretch {stretch}")
    run.moors[ship] = run.moors.get(ship, 0) + 1


def claim(run: Run, ship: int, station: int, tick: int, rest: list[str]) -> None:
    length = int(rest[rest.index("len") + 1])
    side = int(rest[rest.index("side") + 1])
    ship_length = int(rest[rest.index("shiplen") + 1])
    run.waiting.pop(ship, None)
    if length == 0:
        run.held.pop(ship, None)
        run.at_dock.add(ship)
        return
    run.at_dock.discard(ship)
    stretch = Stretch(station, tile_of(rest[rest.index("berth") + 1].replace(",", "_")), length, side)
    if length < ship_length and run.routes.get(ship) == "long":
        run.overhang = True
    elif length != ship_length:
        run.faults.append(f"ship {ship} of {ship_length} tiles claimed {length}")
    for other, held in run.held.items():
        if other != ship and held.station == station and held.tiles() & stretch.tiles():
            run.faults.append(f"tick {tick}: ship {ship} claimed {stretch} over ship {other}'s {held}")
    name = run.names.get(ship, "")
    if station == STATION_Q:
        on_canal = stretch.tile[1] == CANAL_QUAY_Y
        if on_canal != (name == "Whitgift Freight Barge") or stretch.tile[1] not in (CANAL_QUAY_Y, SEA_QUAY_Y):
            run.faults.append(f"ship {ship} ({name}) claimed {stretch} on the wrong water")
        if length == 2 and any(at == STATION_Q and long == 3 for _, long, at in run.waiting.values()):
            run.long_waited_short_took = True
    if station == run.middle_station and run.routes.get(ship) == "middle":
        if name == "Eddystone Tanker" and run.middle_tanker is None:
            run.middle_tanker = stretch
        if name == "Maspalomas Freighter" and run.middle_tanker is not None:
            run.middle_room |= any(run.held.get(other) == run.middle_tanker for other, route in run.routes.items() if route == "middle")
    run.held[ship] = stretch
    if station == STATION_PIER:
        sides = {s.side for s in run.held.values() if s.station == STATION_PIER}
        run.pier_both_sides |= {0, 2} <= sides


def check_ship_lines(run: Run, work: Path) -> None:
    """Each month's ship list: never one at anchor on a docking tile, and the no-moor tankers loading from month 3."""
    for path in sorted(work.glob("m*.txt")):
        month = int(path.stem[1:])
        for line in path.read_text(errors="replace").splitlines():
            if not (ship_line := QUAY_SHIP.search(line)):
                continue
            ship, anchored, loading, docking, stay = (int(group) for group in ship_line.groups())
            if anchored and docking:
                run.faults.append(f"month {month}: ship {ship} at anchor on a docking tile")
            # A ship that leaves and arrives again each tick shows as loading, with its order begun that tick.
            route = run.routes.get(ship)
            if month >= 3 and route in NO_MOOR_ROUTES and (not loading or stay < STAY_MIN_TICKS):
                run.faults.append(f"month {month}: {route} ship {ship} not loading at its quay (stay {stay} ticks)")
    months = sorted(work.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
    last = months[-1].read_text(errors="replace") if months else ""
    for ship in (ship for ship, route in run.routes.items() if route == "rival"):
        if not re.search(rf"quayship,{ship},.*berth {RIVAL_STRETCH},.*loading 1", last):
            run.faults.append(f"rival ship {ship} does not end loading on its whole stretch {RIVAL_STRETCH}")
    anchor = work / "anchor.txt"
    lines = anchor.read_text(errors="replace").splitlines() if anchor.is_file() else []
    anchored = [int(ship_line.group(1)) for line in lines if (ship_line := QUAY_SHIP.search(line)) and ship_line.group(2) == "1" and ship_line.group(4) == "1"]
    if not anchored:
        run.faults.append("no ship at anchor on the new pier's water: the anchor case is not set up")
    for ship in anchored:
        if ship not in run.weighed:
            run.faults.append(f"ship {ship} at anchor on the new pier's water never weighed anchor")
    piers = work / "piers.txt"
    results = QUAY_RESULT.findall(piers.read_text(errors="replace")) if piers.is_file() else []
    if results != PIER_RESULTS:
        run.faults.append(f"slope piers gave {results}, not {PIER_RESULTS}")


def slice_at(run: Run, ship: int, station: int, tick: int, factor: int) -> None:
    if station not in TERMINAL_STATIONS | {run.middle_station}:
        return
    visits = run.visits.setdefault(ship, [])
    if not visits or visits[-1][1]:
        visits.append(([], 0))
    visits[-1][0].append((tick, factor))


def check_middle(run: Run) -> None:
    """M's tanker takes an end of the full-speed run before the farm, so the gap keeps room for the bulk ship."""
    stretch = run.middle_tanker
    if stretch is None or not stretch.tiles() & MIDDLE_FARM:
        run.faults.append(f"M's tanker claimed {stretch}, not a stretch along its tank farm")
    tankers = [ship for ship, route in run.routes.items() if route == "middle" and run.names.get(ship) == "Eddystone Tanker"]
    first_visits = [run.visits[ship][0] for ship in tankers if run.visits.get(ship)]
    factors = [factor for slices, _ in first_visits for _, factor in slices]
    if not factors or set(factors) != {1}:
        run.faults.append(f"M's tanker loaded with factors {sorted(set(factors))}, not at full speed")
    if not run.middle_room:
        run.faults.append("M's bulk ship found no room beside the tanker")
    print(f"M: tanker at {stretch}, {len(factors)} slices, bulk ship moored beside it {run.middle_room}")


def check_terminals(run: Run, work: Path) -> None:
    """The terminal stations' load speeds from their slices, and the refused pieces of terms.txt."""
    durations: dict[int, list[int]] = {1: [], 2: []}
    bulk_slowed = False
    ferry_slices = 0
    for ship, visits in run.visits.items():
        route = run.routes.get(ship)
        for slices, left in visits:
            factors = [factor for _, factor in slices]
            if route == "tanks" and left and len(set(factors)) == 1:
                durations[factors[0]].append(left - slices[0][0])
            if route == "bulk" and 1 in factors:
                after = factors[factors.index(1):]
                slowed = after.index(2) if 2 in after else len(after)
                bulk_slowed |= 2 in after and 1 not in after[slowed:]
            if route == "ferry":
                ferry_slices += len(factors)
                if 2 in factors:
                    run.faults.append(f"ferry {ship} loaded at half speed at the pier its root's terminal serves")
    if not durations[1] or not durations[2]:
        run.faults.append(f"tankers loaded at full speed {len(durations[1])} times and at half speed {len(durations[2])}, not both")
    else:
        full = sum(durations[1]) / len(durations[1])
        half = sum(durations[2]) / len(durations[2])
        print(f"tanker loads: full speed {full:.0f} ticks, half speed {half:.0f} ticks")
        if not SPEED_RATIO[0] <= half / full <= SPEED_RATIO[1]:
            run.faults.append(f"half speed takes {half / full:.2f} times full speed's time, not {SPEED_RATIO}")
    if not bulk_slowed:
        run.faults.append("the bulk ship did not slow from full to half speed when its silos went mid-load")
    if not ferry_slices:
        run.faults.append("the ferry never loaded at the pier")
    check_middle(run)
    terms = work / "terms.txt"
    results = TERMINAL_RESULT.findall(terms.read_text(errors="replace")) if terms.is_file() else []
    if results != TERMINAL_RESULTS:
        run.faults.append(f"refused terminal pieces gave {results}, not {TERMINAL_RESULTS}")


def read_run(work: Path) -> Run:
    run = Run()
    lines = (work / "run.log").read_text(errors="replace").splitlines()
    for path in sorted(work.glob("*.txt")):
        if path.name not in ("piers.txt", "terms.txt"):
            lines += path.read_text(errors="replace").splitlines()
    last_tick = 0
    for line in lines:
        if fault := FAULT.search(line):
            run.faults.append(fault.group(0))
        if ship_line := SHIP.search(line):
            run.names[int(ship_line.group(2))] = ship_line.group(3).strip()
            run.routes[int(ship_line.group(2))] = ship_line.group(1)
            continue
        if middle := MIDDLE_STATION.search(line):
            run.middle_station = int(middle.group(1))
        if "QUAYS rival dock" in line:
            run.rival_dock = True
        berth = BERTH.search(line)
        if not berth:
            continue
        event, ship, station, tick = berth.group(1), int(berth.group(2)), int(berth.group(3)), int(berth.group(4))
        rest = berth.group(5).split()
        last_tick = max(last_tick, tick)
        if event in ("claim", "moor") and run.routes.get(ship) in NO_MOOR_ROUTES:
            run.faults.append(f"tick {tick}: {run.routes[ship]} ship {ship} took a stretch it cannot moor on")
        if event == "claim":
            joined = int(rest[rest.index("joined") + 1])
            # The busy quay's six tankers full-load in turn, so its waits run long by design.
            if run.routes.get(ship) != "busy":
                if ship in run.waiting:
                    run.waits.append(tick - run.waiting[ship][0])
                elif joined and tick - joined > 0:
                    run.waits.append(tick - joined)
            claim(run, ship, station, tick, rest)
        elif event == "wait":
            run.waiting[ship] = (tick, int(rest[rest.index("shiplen") + 1]), station)
        elif event == "slice":
            if ship in run.at_dock:
                run.faults.append(f"tick {tick}: ship {ship} at a classic dock's berth loaded by terminal speed")
            slice_at(run, ship, station, tick, int(rest[rest.index("factor") + 1]))
        elif event in ("free", "leave"):
            visits = run.visits.get(ship)
            if station in TERMINAL_STATIONS | {run.middle_station} and visits and not visits[-1][1]:
                visits[-1] = (visits[-1][0], tick)
            if event == "free" and run.routes.get(ship) == "rival":
                run.faults.append(f"tick {tick}: rival ship {ship} lost its stretch while it loads")
            run.held.pop(ship, None)
            run.at_dock.discard(ship)
            run.waiting.pop(ship, None)
        elif event == "yield":
            run.yields += 1
        elif event == "weigh":
            run.weighed.add(ship)
        elif event == "moor":
            check_moor(run, ship, rest)
    for ship, (since, _, _) in run.waiting.items():
        if last_tick - since > MAX_WAIT_TICKS and run.routes.get(ship) != "busy":
            run.faults.append(f"ship {ship} still waits since tick {since}")
    return run


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path, help="the run to check")
    args = parser.parse_args()
    run = read_run(args.work)
    check_ship_lines(run, args.work)
    check_terminals(run, args.work)
    if not (args.work / "save" / "quays.sav").is_file():
        run.faults.append("no end save: the game stopped early")
    for ship, name in sorted(run.names.items()):
        moors = run.moors.get(ship, 0)
        print(f"ship {ship:3} {name:30} moored {moors}")
        # The nomoor and basin tankers load on a docking tile with no stretch, so they never glide in.
        if moors == 0 and run.routes.get(ship) not in NO_MOOR_ROUTES:
            run.faults.append(f"ship {ship} ({name}) moored {moors} times")
    if run.waits:
        print(f"berth waits {len(run.waits)}, longest {max(run.waits)} ticks")
        if max(run.waits) > MAX_WAIT_TICKS:
            run.faults.append(f"a berth wait of {max(run.waits)} ticks")
    print(f"yields {run.yields}")
    if not run.yields:
        run.faults.append("no yield")
    if not run.long_waited_short_took:
        run.faults.append("no 2-tile ship took Q's free tiles while a 3-tile ship waited")
    if not run.pier_both_sides:
        run.faults.append("never ships on both sides of the pier")
    if not run.overhang:
        run.faults.append("the long ship never took the shorter stretch")
    if not run.rival_dock:
        run.faults.append("no rival dock built beside the rival tanker")
    for fault in run.faults:
        print(fault)
    sys.exit(1 if run.faults else 0)


if __name__ == "__main__":
    main()
