"""Checks a tug scene run (run.sh) from the engine's escort and berth log and the AI's ship lines.

Exits 1 on a fault line, a big ship at E that is not held for its pilot, boarded and brought in to moor, a small ship at
E given an escort, a boat of an escort ended long before the run's end that never went home, two escorts at one station
at once, a turns ship that never took its turn or moored before the full-loading one beside it, a canal ship given an
escort or never moored, a pocket port ship never brought in by a pilot from the town's staff (staffed.log), the hull of
a ship of 2 tiles or more over land, a quay or a moored ship while towed, gliding to moor or leaving, a boat beside its
ship or on its way home inside a moored hull, a big ship held from above a crawl, a break route whose break does not end
its escort or leaves its boats out, escorts or boats left once the company is deleted, and a reload that does not list
the saved escorts or, with no staff, brings no big ship in alone.
"""

import argparse
import re
import sys
from collections import defaultdict
from dataclasses import dataclass, field
from itertools import pairwise
from pathlib import Path

ESCORT_START = re.compile(
    r"\[escort\] start ship (\d+) station (\d+) tick (\d+) depot \S+ pilot (-?\d+) boats (\d+) (\d+) (\d+)"
)
HULL = re.compile(
    r"\[escort\] hull over ship (\d+) (tile \S+|moored \d+) tick (\d+) at (\d+) (\d+) dir (\d)"
)
IN_HULL = re.compile(r"\[escort\] boat (\d+) in hull ship (\d+) tick (\d+) at (\d+) (\d+)")
STOP = re.compile(r"\[escort\] stop ship (\d+) speed (\d+) tick (\d+)")
# The speed a ship holds as it brakes for the anchorage (SHIP_BRAKE_CRAWL in ship_cmd.cpp), and a tick's braking past it.
CRAWL = 16 + 2
ESCORT_BOARD = re.compile(r"\[escort\] board ship (\d+) station (\d+) tick (\d+)")
ESCORT_END = re.compile(
    r"\[escort\] end ship (\d+) station (\d+) tick (\d+) ([\w ]+?)(,alone)?$"
)
ESCORT_ALONE = re.compile(
    r"\[escort\] alone ship (\d+) station (\d+) tick (\d+) depot (\d) staff (\d)"
)
BOAT_GONE = re.compile(r"\[escort\] boat (\d+) gone,([\w ]+)")
MOOR = re.compile(r"\[berth\] moor ship (\d+) station (\d+) tick (\d+)")
SHIP = re.compile(r"TUGS ship (\w+) (\d+) (.+)$")
STATION = re.compile(r"TUGS station (\w+) (\d+)")
BREAK = re.compile(r"TUGS (break|unbreak) (\w+) (\d+)")
LISTED = re.compile(r"escorts (\d+) boats (\d+)$")
FAULT = re.compile(
    r"Assertion failed.*|Crash reason.*|TUGS fail .*|.*Usage: .*|quay,\w+,error,.*|airport,\w+,error,.*|.*cache mismatch.*|\[desync:0\].*"
)
TICK = re.compile(r"tick (\d+)")
# An escort ended this close to the run's end can still have boats on their way home.
HOME_TICKS = 3000
BIG_SHIP = "Maspalomas Freighter"
SMALL_SHIP = "Sunk Rock Ferry"


@dataclass
class Escort:
    ship: int
    station: int
    start: int
    boats: list[int]
    pilot: int = -1
    board: int | None = None
    end: int | None = None
    why: str = ""


@dataclass
class Run:
    lines: list[str]
    ships: dict[str, list[tuple[int, str]]] = field(
        default_factory=lambda: defaultdict(list)
    )
    stations: dict[str, int] = field(default_factory=dict)
    escorts: list[Escort] = field(default_factory=list)
    alone: list[tuple[int, int, int, int]] = field(default_factory=list)
    gone: dict[int, str] = field(default_factory=dict)
    moors: list[tuple[int, int, int]] = field(default_factory=list)
    breaks: dict[tuple[str, str], int] = field(default_factory=dict)
    last_tick: int = 0


def parse(lines: list[str]) -> Run:
    run = Run(lines)
    open_escorts: dict[int, Escort] = {}
    for line in lines:
        if tick := TICK.search(line):
            run.last_tick = max(run.last_tick, int(tick.group(1)))
        if m := SHIP.search(line):
            run.ships[m.group(1)].append((int(m.group(2)), m.group(3)))
        elif m := STATION.search(line):
            run.stations[m.group(1)] = int(m.group(2))
        elif m := BREAK.search(line):
            run.breaks[(m.group(1), m.group(2))] = run.last_tick
        elif m := ESCORT_START.search(line):
            escort = Escort(
                int(m.group(1)),
                int(m.group(2)),
                int(m.group(3)),
                [int(m.group(i)) for i in (5, 6, 7)],
                int(m.group(4)),
            )
            run.escorts.append(escort)
            open_escorts[escort.ship] = escort
        elif m := ESCORT_BOARD.search(line):
            if (escort := open_escorts.get(int(m.group(1)))) is not None:
                escort.board = int(m.group(3))
        elif m := ESCORT_END.search(line):
            if (escort := open_escorts.pop(int(m.group(1)), None)) is not None:
                escort.end = int(m.group(3))
                escort.why = m.group(4)
        elif m := ESCORT_ALONE.search(line):
            run.alone.append(
                (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)))
            )
        elif m := BOAT_GONE.search(line):
            run.gone[int(m.group(1))] = m.group(2)
        elif m := MOOR.search(line):
            run.moors.append((int(m.group(1)), int(m.group(2)), int(m.group(3))))
    return run


def ship_of(run: Run, route: str, name: str) -> int | None:
    return next((v for v, ship in run.ships[route] if ship == name), None)


def check(
    run: Run, reload_lines: list[str], end_lines: list[str], reloaded_lines: list[str]
) -> list[str]:
    errors = [f"fault: {m.group(0)}" for line in run.lines if (m := FAULT.search(line))]
    errors += [
        f"reload fault: {m.group(0)}"
        for line in reload_lines
        if (m := FAULT.search(line))
    ]
    if not run.escorts:
        return [*errors, "no escort ever started"]

    station_e = run.stations.get("escort")
    big = ship_of(run, "escort", BIG_SHIP)
    small = ship_of(run, "escort", SMALL_SHIP)
    brought = [
        e
        for e in run.escorts
        if e.ship == big
        and e.station == station_e
        and e.board is not None
        and e.why == "moored"
    ]
    if not brought:
        errors.append(
            f"escort: big ship {big} never held, boarded and moored at E {station_e}"
        )
    for escort in brought:
        board, end = escort.board or 0, escort.end or 0
        if not any(
            v == big and s == station_e and board <= t <= end for v, s, t in run.moors
        ):
            errors.append(f"escort: big ship {big} escort ended without a moor at E")
    if any(e.ship == small for e in run.escorts):
        errors.append(f"escort: small ship {small} got an escort")
    if not any(v == small and s == station_e for v, s, _ in run.moors):
        errors.append(f"escort: small ship {small} never moored at E")

    for escort in run.escorts:
        if escort.end is None or escort.end > run.last_tick - HOME_TICKS:
            continue
        for boat in escort.boats:
            if boat not in run.gone:
                errors.append(
                    f"boats: boat {boat} of ship {escort.ship}'s escort ended at {escort.end} never went home"
                )

    by_station: dict[int, list[Escort]] = defaultdict(list)
    for escort in run.escorts:
        by_station[escort.station].append(escort)
    for station, escorts in by_station.items():
        escorts.sort(key=lambda e: e.start)
        for before, after in pairwise(escorts):
            if before.end is None or after.start < before.end:
                errors.append(
                    f"turns: station {station} ran ship {before.ship}'s and ship {after.ship}'s escorts at once"
                )
    turns = {v for v, _ in run.ships["turns"]}
    taken = {e.ship for e in run.escorts if e.ship in turns and e.why == "moored"}
    if taken != turns:
        errors.append(f"turns: ships {sorted(turns - taken)} never brought in at T")
    errors += check_beside(run)
    errors += check_hulls(run)

    canal = ship_of(run, "nodepot", BIG_SHIP)
    if any(e.ship == canal for e in run.escorts):
        errors.append(f"nodepot: canal ship {canal} got an escort")
    if not any(v == canal and depot == 0 for v, _, _, depot in run.alone):
        errors.append(f"nodepot: canal ship {canal} not logged alone with no depot")
    if not any(v == canal for v, _, _ in run.moors):
        errors.append(f"nodepot: canal ship {canal} never moored")

    errors += check_breaks(run)

    listed = [m for line in end_lines if (m := LISTED.search(line))]
    if len(listed) != 2 or listed[-1].groups() != ("0", "0"):
        errors.append(
            f"bankrupt: left {listed[-1].groups() if listed else 'no listing'} after the company went"
        )
    reloaded = [m for line in reloaded_lines if (m := LISTED.search(line))]
    if len(reloaded) != 2:
        errors.append("reload: no listing at the load and a month on")
    # The test's escort count is not saved, so the loaded ports have no staff and their big ships come in alone.
    if not any(
        (m := ESCORT_ALONE.search(line)) and m.group(5) == "0" for line in reload_lines
    ):
        errors.append("reload: no big ship came in alone at a port with no staff")
    return errors


def check_beside(run: Run) -> list[str]:
    """T's second big ship moors beside the first, which full-loads at T for good."""
    ships = [v for v, _ in run.ships["turns"]]
    if len(ships) != 2:
        return [f"beside: {len(ships)} ships on the turns route"]
    first = [t for v, _, t in run.moors if v == ships[0]]
    second = [t for v, _, t in run.moors if v == ships[1]]
    if not first or not second or second[0] < first[0]:
        return [
            f"beside: ship {ships[1]} never moored beside full-loading ship {ships[0]} at T"
        ]
    return []


def check_staffed(run: Run, staffed: Run) -> list[str]:
    """The pocket ports' big ships come in with pilots from the town's staff, in turn, once the staff are in."""
    station = run.stations.get("staffed")
    ships = {v for v, _ in run.ships["staffed"]}
    piloted = {
        e.ship
        for e in staffed.escorts
        if e.station == station
        and e.ship in ships
        and e.pilot >= 0
        and e.board is not None
        and e.why == "moored"
    }
    if piloted != ships:
        return [
            f"staffed: ships {sorted(ships - piloted)} never piloted in by the town's staff at P {station}"
        ]
    return []


def check_hulls(run: Run) -> list[str]:
    errors = []
    seen: set[int] = set()
    for line in run.lines:
        if (m := HULL.search(line)) and int(m.group(1)) not in seen:
            seen.add(int(m.group(1)))
            errors.append(
                f"hull: ship {m.group(1)} over {m.group(2)} at tick {m.group(3)}, {m.group(4)} {m.group(5)} dir {m.group(6)}"
            )
    boats: set[int] = set()
    for line in run.lines:
        if (m := IN_HULL.search(line)) and int(m.group(1)) not in boats:
            boats.add(int(m.group(1)))
            errors.append(
                f"hull: boat {m.group(1)} inside moored ship {m.group(2)} at tick {m.group(3)}, {m.group(4)} {m.group(5)}"
            )
    fast = [
        m for line in run.lines if (m := STOP.search(line)) and int(m.group(2)) > CRAWL
    ]
    if fast:
        errors.append(
            f"stop: {len(fast)} holds from above a crawl, first ship {fast[0].group(1)} at speed {fast[0].group(2)}"
        )
    return errors


def check_breaks(run: Run) -> list[str]:
    errors = []
    for kind in ("depot", "orders", "berth", "station"):
        ship = ship_of(run, kind, BIG_SHIP)
        at = run.breaks.get(("break", kind))
        if at is None:
            errors.append(f"break {kind}: never broken")
            continue
        station = run.stations.get(kind)
        broken = next(
            (
                e
                for e in run.escorts
                if e.ship == ship
                and e.station == station
                and e.start <= at
                and (e.end is None or e.end >= at)
            ),
            None,
        )
        if broken is None:
            errors.append(
                f"break {kind}: ship {ship} had no escort running at the break, tick {at}"
            )
            continue
        if broken.end is None:
            errors.append(f"break {kind}: ship {ship}'s escort never ended")
            continue
        if broken.end <= run.last_tick - HOME_TICKS:
            errors += [
                f"break {kind}: boat {b} never went home"
                for b in broken.boats
                if b not in run.gone
            ]
        if kind == "depot":
            if not any(run.gone.get(b) == "no depot" for b in broken.boats):
                errors.append(
                    f"break depot: no boat of ship {ship} retired for its lost depot"
                )
            if broken.why != "moored":
                errors.append(
                    f"break depot: ship {ship}'s escort ended {broken.why}, not moored"
                )
        elif broken.why != "call over":
            errors.append(
                f"break {kind}: ship {ship}'s escort ended {broken.why}, not call over"
            )
        if kind == "berth":
            back = run.breaks.get(("unbreak", kind))
            if back is None or not any(
                v == ship and s == station and t > back for v, s, t in run.moors
            ):
                errors.append(
                    f"break berth: ship {ship} never moored at its quay once the buoy went"
                )
    return errors


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    lines = (args.work / "run.log").read_text(errors="replace").splitlines()

    def read(name: str) -> list[str]:
        path = args.work / name
        return path.read_text(errors="replace").splitlines() if path.exists() else []

    run = parse(lines)
    errors = check(
        run,
        read("reload.log"),
        read("end.txt"),
        read("reload.txt") + read("reload2.txt"),
    )
    staffed = parse(read("staffed.log"))
    errors += check_staffed(run, staffed)
    errors += [f"staffed run {error}" for error in check_hulls(staffed)]
    print(
        f"tugs: escorts {len(run.escorts)} alone {len(run.alone)} boats home {len(run.gone)} moors {len(run.moors)}"
    )
    for error in errors:
        print(f"tugs: {error}")
    print("tugs: ok" if not errors else f"tugs: {len(errors)} errors")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
