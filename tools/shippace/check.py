"""Prints each route's ticks a tile from a ship pace run's trips, and each as a percent of an earlier run's.

A trip runs from leaving a dock to stopping at the other, and includes the speed-up and the stop. Ticks a tile is the
median trip over the docks' Manhattan distance, since a ship that meets another now and then makes a rare slow trip.
Docks from is the median speed the tick before a ship stopped at its dock. Drops each ship's first trip, since it
can start from rest elsewhere. Berth waits run from a ship joining a station's wait to claiming a dock, from the
engine's log, and anchor stays from the AI seeing a ship stand still away from a dock to it moving on. Exits 1 on a
stuck ship, a failed build, a route with no trips, a ship with fewer than 2 trips, a queue route that never anchored,
a ship that never left anchor, a berth wait over MAX_WAIT_TICKS, a berth claimed out of turn, a berth claimed away
from its route's docks, a wait or a slow trip on a route that must never wait, and on a yield route that never
yielded, never unloaded its feeder or never filled after, or a yield anywhere else, and on a fed route that did not
leave full between its feeder's first two unloads.
"""

import argparse
from dataclasses import dataclass, field
import itertools
from pathlib import Path
import re
import statistics
import sys

ROUTE = re.compile(r"SHIPPACE route (\S+) A \S+ B \S+ depot \S+ manhattan (\d+)")
TRIP = re.compile(r"SHIPPACE trip (\S+) (\d+) (\S+) (\S+) (\d+) (\d+) (\d+)")
FAULT = re.compile(r"SHIPPACE (stuck|fail) .*")
ANCHOR = re.compile(r"SHIPPACE anchor (\S+) (\d+) (\d+) (\d+) (\S+)")
SHIP = re.compile(r"SHIPPACE ship (\S+) (\d+)")
WEIGH = re.compile(r"SHIPPACE weigh (\S+) (\d+) (\d+) (\d+)")
BERTH = re.compile(r"\[berth\] (wait|claim|leave) ship (\d+) station (\d+) tick (\d+)(?: joined (\d+))?(?: berth (\d+),(\d+))?")
YIELD = re.compile(r"\[berth\] yield ship (\d+) station (\d+) tick (\d+)")
DOCK = re.compile(r"SHIPPACE dock (\S+) \S+ (\d+),(\d+) \d+")
LOAD = re.compile(r"SHIPPACE load (\S+) (\d+) (\S+) (\d+) (\d+) accepts (\d)")
CAPACITY = re.compile(r"SHIPPACE ship \S+ (\d+) capacity (\d+)")
# Routes built to queue, which must wait at anchor.
QUEUE_ROUTES = ("busy", "lake")
# The lone sea ship at the station with a lake dock, which waiters on the lake must never hold back.
NO_WAIT_ROUTES = ("seaside",)
# A trip of a NO_WAIT_ROUTES ship over its usual tiles takes at most this times its fastest. Braking for an anchorage
# it would never use costs about a fifth.
NO_WAIT_SLACK = 1.1
# A full-load route that must yield its one dock to its feeder, and then fill from what the feeder unloaded. No other
# route yields, since fill2 has a second dock for its feeder.
YIELD_ROUTES = {"fill": "feed"}
# A full-load route fed only by its feeder's transfer order, and the end it fills at. The feeder brings passengers,
# which every dock takes, so the route fills only if the transfer puts them off instead of delivering them.
FEED_ROUTES = {"fill2": ("feed2", "B")}
# A ship waits for a berth no longer than this, in state ticks.
MAX_WAIT_TICKS = 3000
# The ferry routes SHIP_DRIVE_PERCENT is set from. The hovercraft and the twin docks stay out of the total.
FERRY_TOTAL = ("hop", "harbour", "open", "island")


@dataclass
class Route:
    manhattan: int
    ticks: list[int] = field(default_factory=list)
    steps: list[int] = field(default_factory=list)
    docking_speeds: list[int] = field(default_factory=list)
    anchor_stays: list[int] = field(default_factory=list)
    berth_waits: list[int] = field(default_factory=list)
    yields: int = 0

    def ticks_a_tile(self) -> float:
        return statistics.median(self.ticks) / self.manhattan


@dataclass
class Wait:
    ship: str
    joined: int
    claimed: int | None = None
    left: int | None = None
    berth: tuple[int, int] | None = None


def can_use(ship: str, berth: tuple[int, int] | None, route_of: dict[str, str],
            docks_of: dict[str, list[tuple[int, int]]]) -> bool:
    """Whether a ship's route stops at the dock of a berth, which lies on the water beside it. True with no dock logged."""
    docks = docks_of.get(route_of.get(ship, ""), [])
    if berth is None or not docks:
        return True
    return any(abs(berth[0] - dock_x) + abs(berth[1] - dock_y) <= 1 for dock_x, dock_y in docks)


def check_berths(route_of: dict[str, str], waits: dict[str, list[Wait]], claims: dict[str, list[Wait]],
                 routes: dict[str, Route], docks_of: dict[str, list[tuple[int, int]]]) -> list[str]:
    """Each berth wait's ticks on its route, and the faults: a wait over MAX_WAIT_TICKS, or a berth out of turn.

    The engine logs each ship joining a station's wait and each claim of a berth, with the tick the ship joined, so
    a ship that waited must not see a later one claim a berth it could use. A ship on another water, such as the sea
    ferry at the lake station, goes ahead. A wait ends at its claim, or where the ship left the line, sent to its
    depot say.
    """
    faults: list[str] = []
    last_tick = max((wait.claimed or wait.joined for station_waits in waits.values() for wait in station_waits), default=0)
    for station, station_waits in waits.items():
        for wait in station_waits:
            end = next((tick for tick in (wait.claimed, wait.left) if tick is not None), last_tick)
            if end - wait.joined > MAX_WAIT_TICKS:
                faults.append(f"ship {wait.ship} waited {end - wait.joined} ticks for a berth at station {station}")
            if wait.claimed is not None and wait.ship in route_of:
                routes[route_of[wait.ship]].berth_waits.append(wait.claimed - wait.joined)
        station_claims = claims.get(station, [])
        for index, after in enumerate(station_claims):
            before = next((before for before in reversed(station_claims[:index])
                           if (after.joined, int(after.ship)) < (before.joined, int(before.ship))
                           and can_use(after.ship, before.berth, route_of, docks_of)), None)
            if before is not None:
                faults.append(f"out of turn at station {station}: ship {after.ship} joined at {after.joined} claimed"
                              f" after ship {before.ship}, which joined at {before.joined}")
    return faults


def check_reach(route_of: dict[str, str], berths_of: dict[str, set[tuple[int, int]]],
                docks_of: dict[str, list[tuple[int, int]]]) -> list[str]:
    """A ship claims only a berth beside a dock its route stops at, so a lake ship never claims the sea dock of its station."""
    faults: list[str] = []
    for ship, berths in berths_of.items():
        route = route_of.get(ship)
        if route is None:
            continue
        for x, y in berths:
            if not can_use(ship, (x, y), route_of, docks_of):
                faults.append(f"ship {ship} on {route} claimed berth {x},{y}, not one of its route's docks")
    return faults


def check_yields(route_of: dict[str, str], waits: dict[str, list[Wait]], yields: list[tuple[str, int]],
                 loads: list[tuple[str, str, int, int]], capacity_of: dict[str, int]) -> list[str]:
    """Waits on NO_WAIT_ROUTES, and each YIELD_ROUTES ship yields, its feeder then unloads, and it then leaves full.

    Yields are (ship, log line) and loads the AI's (ship, end, load, log line) at each departure, ordered by log line,
    since the engine and the AI count ticks apart. A feeder unloads where it leaves its B end empty, and the full-load
    ship fills where it leaves its A end with its capacity.
    """
    faults: list[str] = []
    for station, station_waits in waits.items():
        for wait in station_waits:
            if route_of.get(wait.ship) in NO_WAIT_ROUTES and wait.claimed is not None and wait.claimed > wait.joined:
                faults.append(f"ship {wait.ship} on {route_of[wait.ship]} waited {wait.claimed - wait.joined} ticks at"
                              f" station {station}")
    faults += [f"ship {ship} on {route_of.get(ship)} yielded its berth, log line {line + 1}" for ship, line in yields
               if route_of.get(ship) not in YIELD_ROUTES]
    for route, feeder in YIELD_ROUTES.items():
        if route not in route_of.values():
            continue
        route_yields = [line for ship, line in yields if route_of.get(ship) == route]
        if not route_yields:
            faults.append(f"{route}: never yielded its berth")
            continue
        unloads = [line for ship, end, load, line in loads if route_of.get(ship) == feeder and end == "B" and load == 0]
        # Each yield lets the feeder in before the next one. The run can stop before the last yield's feeder unloads.
        for yielded, next_yield in itertools.pairwise(route_yields):
            if not any(yielded < line < next_yield for line in unloads):
                faults.append(f"{feeder}: never unloaded after {route} yielded, log line {yielded + 1}")
        unloaded = next((line for line in unloads if line > route_yields[0]), None)
        filled = unloaded is not None and any(
            route_of.get(ship) == route and end == "A" and load == capacity_of.get(ship) and line > unloaded
            for ship, end, load, line in loads)
        if unloaded is None:
            faults.append(f"{feeder}: never unloaded after {route} yielded")
        elif not filled:
            faults.append(f"{route}: never left full after {feeder} unloaded")
    return faults


def check_feeds(route_of: dict[str, str], loads: list[tuple[str, str, int, int]], capacity_of: dict[str, int],
                accepting: set[int]) -> list[str]:
    """Each FEED_ROUTES ship leaves its fill end full between its feeder's first two unloads, or after the first when
    the run ends before a second. Loads are as check_yields reads them, and accepting holds the log lines of departures
    from a station that takes the ship's cargo, without which a delivering transfer would pass too.
    """
    faults: list[str] = []
    for route, (feeder, end) in FEED_ROUTES.items():
        if route not in route_of.values():
            continue
        unloads = [line for ship, at, load, line in loads if route_of.get(ship) == feeder and at == "B" and load == 0]
        if not unloads:
            faults.append(f"{feeder}: never unloaded")
            continue
        if unloads[0] not in accepting:
            faults.append(f"{feeder}: its drop does not take its cargo, so a transfer there proves nothing")
        until = unloads[1] if len(unloads) > 1 else sys.maxsize
        filled = any(
            route_of.get(ship) == route and at == end and load == capacity_of.get(ship) and unloads[0] < line < until
            for ship, at, load, line in loads)
        if not filled:
            faults.append(f"{route}: never left full between {feeder}'s first two unloads")
    return faults


def read_run(work: Path) -> tuple[dict[str, Route], list[str]]:
    """Routes in the order the AI built them, and the faults it logged or its waits show."""
    routes: dict[str, Route] = {}
    faults: list[str] = []
    seen_ships: set[str] = set()
    route_of: dict[str, str] = {}
    waits: dict[str, list[Wait]] = {}
    claims: dict[str, list[Wait]] = {}
    open_wait: dict[str, Wait] = {}
    anchored_at: dict[str, int] = {}
    berths_of: dict[str, set[tuple[int, int]]] = {}
    docks_of: dict[str, list[tuple[int, int]]] = {}
    yields: list[tuple[str, int]] = []
    loads: list[tuple[str, str, int, int]] = []
    capacity_of: dict[str, int] = {}
    accepting: set[int] = set()
    last_weigh = 0
    trips_of: dict[str, int] = {}
    for number, line in enumerate((work / "run.log").read_text(errors="replace").splitlines()):
        if match := BERTH.search(line):
            ship, station, tick = match[2], match[3], int(match[4])
            if match[1] == "wait":
                open_wait[ship] = Wait(ship, tick)
                waits.setdefault(station, []).append(open_wait[ship])
            elif match[1] == "leave":
                if wait := open_wait.pop(ship, None):
                    wait.left = tick
            elif (wait := open_wait.pop(ship, None)) and wait.joined == int(match[5]):
                wait.claimed = tick
                claims.setdefault(station, []).append(wait)
                if match[6] is not None:
                    wait.berth = (int(match[6]), int(match[7]))
                    berths_of.setdefault(ship, set()).add(wait.berth)
        elif match := YIELD.search(line):
            yields.append((match[1], number))
        elif match := DOCK.search(line):
            docks_of.setdefault(match[1], []).append((int(match[2]), int(match[3])))
        elif match := LOAD.search(line):
            loads.append((match[2], match[3], int(match[4]), number))
            if match[6] == "1":
                accepting.add(number)
        elif match := ANCHOR.search(line):
            anchored_at[match[2]] = int(match[4])
        elif match := WEIGH.search(line):
            last_weigh = int(match[4])
            if (dropped := anchored_at.pop(match[2], None)) is not None:
                routes[route_of[match[2]]].anchor_stays.append(int(match[4]) - dropped)
        elif match := SHIP.search(line):
            route_of[match[2]] = match[1]
            trips_of[match[2]] = 0
            if capacity := CAPACITY.search(line):
                capacity_of[match[2]] = int(capacity[2])
        elif match := ROUTE.search(line):
            routes[match[1]] = Route(int(match[2]))
        elif match := TRIP.search(line):
            trips_of[match[2]] = trips_of.get(match[2], 0) + 1
            # A ship that yields its berth comes back to the same dock, a trip over no distance.
            if match[2] not in seen_ships or match[3] == match[4]:
                seen_ships.add(match[2])
                continue
            route = routes[match[1]]
            route.ticks.append(int(match[5]))
            route.steps.append(int(match[6]))
            route.docking_speeds.append(int(match[7]))
        elif match := FAULT.search(line):
            faults.append(match[0])
    faults += check_berths(route_of, waits, claims, routes, docks_of)
    faults += check_reach(route_of, berths_of, docks_of)
    faults += check_yields(route_of, waits, yields, loads, capacity_of)
    faults += check_feeds(route_of, loads, capacity_of, accepting)
    for ship, _ in yields:
        if ship in route_of:
            routes[route_of[ship]].yields += 1
    # A ship can lie at anchor when the run stops, but none from MAX_WAIT_TICKS before the last stay ended.
    faults += [f"ship {ship} never left anchor from tick {tick}" for ship, tick in anchored_at.items()
               if tick < last_weigh - MAX_WAIT_TICKS]
    faults += [f"ship {ship} on {route_of[ship]}: {trips} trips" for ship, trips in trips_of.items() if trips < 2]
    for name in NO_WAIT_ROUTES:
        if name not in routes or not routes[name].ticks:
            continue
        route = routes[name]
        fastest = min(route.ticks)
        usual_steps = statistics.median(route.steps)
        slow = [ticks for ticks, steps in zip(route.ticks, route.steps)
                if steps <= usual_steps and ticks > fastest * NO_WAIT_SLACK]
        if slow:
            faults.append(f"{name}: {len(slow)} trips over its usual tiles slower than {NO_WAIT_SLACK} times its"
                          f" fastest, up to {max(slow)} ticks")
    for name in QUEUE_ROUTES:
        if name in routes and not routes[name].anchor_stays:
            faults.append(f"{name}: no ship anchored")
    return routes, faults


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path, help="the run to report")
    parser.add_argument("before", type=Path, nargs="?", help="an earlier run to compare against")
    args = parser.parse_args()

    routes, faults = read_run(args.work)
    before_routes: dict[str, Route] = {}
    if args.before:
        before_routes, before_faults = read_run(args.before)
        faults += [f"before: {fault}" for fault in before_faults]
    for fault in faults:
        print(fault)

    failed = bool(faults)
    total_ticks = 0.0
    total_ticks_before = 0.0
    for name, route in routes.items():
        if not route.ticks:
            print(f"{name}: no trips")
            failed = True
            continue
        line = (f"{name:8} {route.manhattan:4} tiles  trips {len(route.ticks):3}  median {statistics.median(route.ticks):7.1f}"
                f" (min {min(route.ticks)} max {max(route.ticks)})  sails {statistics.median(route.steps):3.0f} tiles"
                f"  docks from {statistics.median(route.docking_speeds):3.0f} km/h  {route.ticks_a_tile():5.2f} a tile")
        waited = [ticks for ticks in route.berth_waits if ticks > 0]
        if waited:
            line += f"  berth waits {len(waited)} median {statistics.median(waited):.0f} max {max(waited)}"
        if route.anchor_stays:
            line += f"  anchored {len(route.anchor_stays)}"
        if route.yields:
            line += f"  yields {route.yields}"
        before = before_routes.get(name)
        if before and before.ticks:
            percent = 100 * statistics.median(route.ticks) / statistics.median(before.ticks)
            line += f"  before {before.ticks_a_tile():5.2f} a tile  {percent:5.1f}%"
            if name in FERRY_TOTAL:
                total_ticks += statistics.median(route.ticks)
                total_ticks_before += statistics.median(before.ticks)
        print(line)
    if total_ticks_before:
        ferry_percent = 100 * total_ticks / total_ticks_before
        print(f"ferry total ({', '.join(FERRY_TOTAL)}), one median trip each: {ferry_percent:.1f}% of before")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
