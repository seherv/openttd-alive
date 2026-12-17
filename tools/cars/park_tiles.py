"""The building rows of the car park blueprint (docs/design/car-parks-blueprint.md, rows 1 to 13 and 46) as console lines, and
the check of what the game answered. `lines` prints the script park_tiles.sh runs, `check <log>` judges its log, `shots`
prints the picture lines. Stdlib only.
"""

import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

Spot = tuple[int, int]

ORIGIN = 16
BLOCK = 14
BLOCKS_A_ROW = 13
SIDES: dict[str, Spot] = {"ne": (-1, 0), "se": (0, 1), "sw": (1, 0), "nw": (0, -1)}


@dataclass(frozen=True)
class Park:
    """A car park tile as `peeps_parking tiles` prints it. Tiles of a case with the same station letter share a station."""

    side: str
    mouths: tuple[Spot, ...]
    station: str = "a"
    look: str = "village"
    kind: str = "lot"
    part: int = 0


@dataclass(frozen=True)
class Step:
    line: str
    want: str | None = None
    tiles: dict[Spot, Park | None] | None = None


@dataclass
class Case:
    name: str
    number: int
    steps: list[Step] = field(default_factory=list)

    @property
    def origin(self) -> Spot:
        return ORIGIN + BLOCK * (self.number % BLOCKS_A_ROW), ORIGIN + BLOCK * (self.number // BLOCKS_A_ROW)

    def at(self, spot: Spot) -> Spot:
        return self.origin[0] + spot[0], self.origin[1] + spot[1]

    def put(self, *spots: Spot) -> str:
        return " ".join(f"{x} {y}" for x, y in map(self.at, spots))

    def road(self, start: Spot, end: Spot, what: str = "road") -> None:
        self.steps.append(Step(f"peeps_motorway try {what} {self.put(start, end)}", ",ok"))

    def land(self, act: str, spot: Spot, corners: str) -> None:
        for corner in corners:
            self.steps.append(Step(f"peeps_diagroad {act} {self.put(spot)} {corner}", ",ok"))

    def lot(self, start: Spot, end: Spot | None = None, join: str = "", want: str = "parking,lot,ok", company: int = 1) -> None:
        self.steps.append(Step(f"peeps_parking {company} lot {self.put(start, end or start)} {join}".rstrip(), want))

    def house(self, north: Spot, join: str = "", want: str = "parking,house,ok") -> None:
        self.steps.append(Step(f"peeps_parking 1 house {self.put(north)} {join}".rstrip(), want))

    def remove(self, start: Spot, end: Spot | None = None, want: str = "parking,remove,ok") -> None:
        self.steps.append(Step(f"peeps_parking 1 remove {self.put(start, end or start)}", want))

    def clear(self, spot: Spot, want: str = "clear,ok") -> None:
        self.steps.append(Step(f"peeps_clear 1 {self.put(spot)}", want))

    def run(self, line: str, want: str | None = None) -> None:
        self.steps.append(Step(line, want))

    def expect(self, tiles: dict[Spot, Park | None]) -> None:
        self.steps.append(Step("peeps_parking tiles", None, tiles))


CASES: list[Case] = []


def case(name: str) -> Case:
    made = Case(name, len(CASES))
    CASES.append(made)
    return made


def side_road(c: Case, side: str, near: Spot, length: int = 2) -> None:
    """A straight road beside @p near on its @p side, @p length tiles on both ways."""
    dx, dy = SIDES[side]
    x, y = near[0] + dx, near[1] + dy
    along = (0, length) if dx else (length, 0)
    c.road((x - along[0], y - along[1]), (x + along[0], y + along[1]))


def beside(spot: Spot, side: str) -> Spot:
    return spot[0] + SIDES[side][0], spot[1] + SIDES[side][1]


def build_cases() -> None:
    for side in SIDES:
        c = case(f"1 {side}")
        side_road(c, side, (5, 5))
        c.lot((5, 5))
        c.expect({(5, 5): Park(side, (beside((5, 5), side),))})

    c = case("2 most road")
    c.road((1, 6), (10, 6))
    c.road((3, 1), (3, 6))
    c.lot((4, 5), (6, 5))
    c.expect({(x, 5): Park("se", tuple((m, 6) for m in near)) for x, near in {4: (4, 5, 6), 5: (5, 4, 6), 6: (6, 5, 4)}.items()})

    for name, start, end, side in (("ne", (5, 4), (6, 5), "ne"), ("sw", (6, 5), (5, 4), "sw")):
        c = case(f"2 drag begins {name}")
        c.road((4, 1), (4, 9))
        c.road((7, 1), (7, 9))
        c.lot(start, end)
        road_x = 4 if side == "ne" else 7
        c.expect({(5 if side == "ne" else 6, 4): Park(side, ((road_x, 4), (road_x, 5)))})

    needs = "a car park needs a straight road"
    c = case("3 no road")
    c.lot((5, 5), want=needs)
    c.house((7, 7), want=needs)
    c.expect({(5, 5): None})
    c = case("3 motorway")
    c.run(f"peeps_motorway {c.put((1, 6), (10, 6))}", ",ok")
    c.lot((5, 5), want=needs)
    c = case("3 junction")
    c.road((1, 6), (10, 6))
    c.road((5, 6), (5, 10))
    c.lot((5, 5), want=needs)
    c = case("3 bend")
    c.road((1, 6), (5, 6))
    c.road((5, 6), (5, 10))
    c.lot((5, 5), want=needs)
    c = case("3 bridge head")
    c.road((1, 6), (3, 6))
    c.run(f"peeps_motorway try roadbridge {c.put((4, 6), (8, 6))}", ",ok")
    c.lot((4, 5), want=needs)
    c.lot((8, 5), want=needs)

    c = case("4 junction before the middle")
    c.road((1, 4), (10, 4))
    c.road((5, 1), (5, 4))
    c.lot((4, 5), (6, 5))
    c.expect({(4, 5): Park("nw", ((4, 4), (6, 4))), (5, 5): Park("nw", ((4, 4), (6, 4))), (6, 5): Park("nw", ((6, 4), (4, 4)))})

    c = case("5 extended")
    c.road((1, 4), (10, 4))
    c.lot((4, 5))
    c.lot((4, 6), (4, 7))
    c.lot((5, 5), (5, 6))
    c.lot((3, 5), (5, 7))
    c.lot((3, 5), (5, 7), want="already built")
    front = {3: (3, 4), 4: (4, 4), 5: (5, 4)}
    c.expect({(x, y): Park("nw", (front[x],)) for x in front for y in (5, 6, 7)})

    c = case("6 another station")
    c.road((1, 4), (10, 4))
    c.lot((4, 5))
    c.lot((5, 5), join="adjacent")
    c.lot((6, 5), company=2)
    c.expect({(4, 5): Park("nw", ((4, 4),), "a"), (5, 5): Park("nw", ((5, 4),), "b"), (6, 5): Park("nw", ((6, 4),), "c")})
    c = case("6 faces another way")
    c.road((1, 4), (10, 4))
    c.road((1, 8), (10, 8))
    c.lot((4, 5))
    c.lot((5, 6), (5, 7))
    c.lot((4, 6))
    c.expect({(4, 5): Park("nw", ((4, 4),))} | {spot: Park("se", ((5, 8),)) for spot in ((5, 6), (5, 7), (4, 6))})

    c = case("7 slope down from the road")
    c.road((4, 1), (4, 9))
    c.land("lower", (5, 5), "ws")
    c.lot((5, 5))
    c.expect({(5, 5): Park("ne", ((4, 5),))})
    c = case("7 slope up from the road")
    c.road((4, 1), (4, 9))
    c.land("raise", (5, 5), "ws")
    c.lot((5, 5), want=needs)

    c = case("8 house")
    c.road((1, 4), (10, 4))
    c.lot((3, 5))
    c.house((4, 5))
    c.lot((6, 5))
    c.expect(
        {(3, 5): Park("nw", ((3, 4),)), (6, 5): Park("nw", ((6, 4),))}
        | {(4 + part % 2, 5 + part // 2): Park("nw", near, kind="house", part=part) for part, near in enumerate((((4, 4), (5, 4)), ((5, 4), (4, 4)), ((4, 4), (5, 4)), ((5, 4), (4, 4))))}
    )
    c = case("8 house, one mouth")
    c.road((1, 4), (10, 4))
    c.road((5, 1), (5, 4))
    c.house((4, 5))
    c.expect({(4 + part % 2, 5 + part // 2): Park("nw", ((4, 4),), kind="house", part=part) for part in range(4)})

    c = case("9 low bridge")
    c.road((1, 4), (10, 4))
    c.run(f"peeps_motorway try roadbridge {c.put((2, 5), (8, 5))}", ",ok")
    c.lot((5, 5), want="too low for car park")
    c.house((5, 5), want="must demolish bridge first")
    c.expect({(5, 5): None})
    c = case("9 high bridge")
    c.road((1, 4), (10, 4))
    c.land("raise", (1, 6), "nesw")
    c.land("raise", (9, 6), "nesw")
    c.lot((4, 5), (4, 6))
    c.run(f"peeps_motorway try roadbridge {c.put((1, 6), (9, 6))}", ",ok")
    c.lot((5, 5), (5, 6))
    c.expect({(x, y): Park("nw", ((x, 4), (9 - x, 4))) for x in (4, 5) for y in (5, 6)})
    for name, refused in (("lot", "too low for car park"), ("house", "must demolish car park first")):
        c = case(f"9 low bridge over a {name}")
        c.road((1, 4), (10, 4))
        (c.lot if name == "lot" else c.house)((5, 5))
        c.run(f"peeps_motorway try roadbridge {c.put((2, 5), (8, 5))}", refused)

    c = case("10 joins a bus stop")
    c.road((1, 4), (10, 4))
    c.run(f"peeps_motorway try bay {c.put((4, 5), (4, 4))}", ",ok")
    c.lot((5, 5))
    c.lot((8, 5), join="new")
    c.expect({(5, 5): Park("nw", ((5, 4),), "a"), (8, 5): Park("nw", ((8, 4),), "b")})

    c = case("11 removed")
    c.road((1, 4), (10, 4))
    c.lot((3, 5), (4, 6))
    c.house((5, 5))
    c.house((8, 5), join="new")
    c.run(f"peeps_motorway try road {c.put((4, 6), (4, 5))}", "must demolish car park first")
    c.clear((4, 6))
    c.clear((6, 6))
    c.remove((9, 6))
    c.remove((1, 8), (9, 9), want="parking,remove,error")
    c.expect({(3, 5): Park("nw", ((3, 4), (4, 4))), (4, 6): None} | {(x, y): None for x in (5, 6, 8, 9) for y in (5, 6)})

    c = case("12 front removed")
    c.road((1, 4), (10, 4))
    c.lot((4, 5), (5, 6))
    c.remove((4, 5))
    c.expect({(4, 6): Park("nw", ((5, 4),)), (5, 6): Park("nw", ((5, 4),))})
    c.remove((5, 5))
    c.expect({(4, 6): Park("nw", ()), (5, 6): Park("nw", ())})
    c.lot((4, 5))
    c.expect({(4, 6): Park("nw", ((4, 4),)), (5, 6): Park("nw", ((4, 4),))})

    c = case("13 road changes")
    c.road((1, 4), (10, 4))
    c.lot((4, 5), (5, 5))
    c.road((4, 1), (4, 4))
    c.expect({(4, 5): Park("nw", ((5, 4),)), (5, 5): Park("nw", ((5, 4),))})
    c.run(f"peeps_motorway try roadremove {c.put((1, 4), (10, 4))}", ",ok")
    c.expect({(4, 5): Park("nw", ()), (5, 5): Park("nw", ())})

    for look in ("village", "town"):
        for side in SIDES:
            c = case(f"46 {look} {side}")
            c.road((3, 2), (3, 11))
            c.road((3, 11), (10, 11))
            c.road((10, 11), (10, 2))
            c.road((10, 2), (3, 2))
            if look == "town":
                c.run(f"peeps_motorway try pave {c.put((2, 1), (11, 12))}")
            lot = {"ne": ((4, 4), (5, 6)), "sw": ((9, 4), (8, 6)), "nw": ((5, 3), (7, 4)), "se": ((5, 10), (7, 9))}[side]
            house = {"ne": (4, 8), "sw": (8, 8), "nw": (8, 3), "se": (8, 9)}[side]
            c.lot(*lot)
            c.house(house)
            mouth = beside(lot[0], side)
            c.expect({lot[0]: Park(side, (mouth,), look=look)})

    c = case("11 company gone")
    c.road((1, 4), (10, 4))
    c.lot((4, 5), company=2)
    c.expect({(4, 5): Park("nw", ((4, 4),))})
    c.run("peeps_airport bankrupt 2", ",ok")
    c.expect({(4, 5): None})


def script_lines() -> list[str]:
    lines: list[str] = []
    for c in CASES:
        for i, step in enumerate(c.steps):
            lines += [f'echo "STEP {c.number} {i}"', step.line]
    return lines


TILE = re.compile(r"parktile,(\d+)_(\d+),station (\d+),owner \d+,(\w+),(\w+),(\w+),part (\d),z \d+,mouths (.*)")


def tile_faults(c: Case, step: Step, found: list[str]) -> list[str]:
    stations: dict[str, str] = {}
    by_spot = {(int(m[1]), int(m[2])): m for line in found if (m := TILE.search(line))}
    faults: list[str] = []
    for spot, park in (step.tiles or {}).items():
        match = by_spot.get(c.at(spot))
        if park is None or match is None:
            if (park is None) != (match is None):
                faults.append(f"{spot}: {'a car park' if match else 'no car park'}")
            continue
        mouths = tuple((int(x) - c.origin[0], int(y) - c.origin[1]) for x, y in re.findall(r"(\d+)_(\d+)", match[8]))
        seen = Park(match[4], mouths if park.mouths == mouths else mouths[: max(len(park.mouths), 1)], park.station, match[6], match[5], int(match[7]))
        if seen != park:
            faults.append(f"{spot}: wanted {park}, got {seen}")
        if stations.setdefault(park.station, match[3]) != match[3]:
            faults.append(f"{spot}: station {match[3]}, not {stations[park.station]}")
    if len(set(stations.values())) != len(stations):
        faults.append(f"stations {stations} are not apart")
    return faults


def check(log: Path) -> int:
    answers: dict[tuple[int, int], list[str]] = {}
    at: tuple[int, int] | None = None
    for line in log.read_text(errors="replace").splitlines():
        if marker := re.search(r"STEP (\d+) (\d+)", line):
            at = int(marker[1]), int(marker[2])
            answers[at] = []
        elif at is not None:
            answers[at].append(line)
    bad = 0
    for c in CASES:
        faults: list[str] = []
        for i, step in enumerate(c.steps):
            found = answers.get((c.number, i))
            if found is None:
                faults.append(f"{step.line}: never ran")
            elif step.tiles is not None:
                faults += tile_faults(c, step, found)
            elif step.want is not None and not any(step.want in line for line in found):
                faults.append(f"{step.line}: wanted '{step.want}', got {found}")
        print(f"{'FAIL' if faults else 'ok  '} row {c.name} at {c.origin}")
        for fault in faults:
            print(f"       {fault}")
        bad += bool(faults)
    print(f"{len(CASES) - bad} of {len(CASES)} cases pass")
    return 1 if bad else 0


def shot_lines(zoom: str) -> list[str]:
    """One picture a case of row 46, and one of each case about walls and bridges."""
    lines: list[str] = []
    for c in CASES:
        if c.name.split()[0] in {"46", "6", "7", "8", "9", "5"}:
            lines.append(f"peeps_vehshot {zoom} {c.put((2, 1), (11, 12))} {c.name.replace(' ', '_').replace(',', '')}")
    return lines


def main() -> int:
    build_cases()
    match sys.argv[1:]:
        case ["lines"]:
            print("\n".join(script_lines()))
        case ["shots", zoom]:
            print("\n".join(shot_lines(zoom)))
        case ["check", log]:
            return check(Path(log))
        case _:
            print(__doc__)
            return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
