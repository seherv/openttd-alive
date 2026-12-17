"""The ramp tool's drive scene: buses that can only reach their stops by the ramps the tool built.

Each strip is a motorway pair under three interchanges, all laid the way one row of docs/ui/ramp-tool.md Blueprint
says, along X or Y. No road joins two interchanges, so a bus calling at each in turn drives an entry and an exit on
both carriageways, and at the middle one both of each. Stdlib only, as rows.py.
"""

import argparse
import re
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

from rows import PASSING, TOWN_ALONGSIDE, Axis, Place, Turn, laid, road, tile

STRIP = 26
STRIP_FIRST = 14
Y_FROM = 240
CROSSINGS = (40, 110, 180)
MOTORWAY = (6, 206)
# From a ramp's join to the road that bridges the motorway.
REACH = 17
STOP_ROW = 11
TURNS_FIRST = [(0, False), (0, True), (1, False), (1, True)]


@dataclass(frozen=True)
class DriveCase:
    """A row's roads and the drag that makes its ramp, in the frame rows.py uses. With no drag the crossing's corners are clicked."""

    name: str
    setup: list[str]
    drag: tuple[tuple[int, int], tuple[int, int]] | None
    ctrl: bool = False


CASES = [
    DriveCase("1", PASSING, ((0, 0), (0, 1))),
    DriveCase("4", [road(-8, 4, REACH, 4)], ((0, 0), (6, 4))),
    DriveCase("5", [road(6, 3, 6, 10), road(6, 10, REACH, 10)], ((0, 0), (6, 7))),
    DriveCase("6", [road(0, 1, 0, 8), road(0, 8, REACH, 8)], ((0, 0), (0, 1))),
    DriveCase("7", [], ((9, 0), (REACH, 1))),
    DriveCase("13", PASSING, ((0, 0), (0, 1)), ctrl=True),
    DriveCase("20", [], None),
    DriveCase("28", [*TOWN_ALONGSIDE, road(14, 4, REACH, 4)], ((0, 0), (6, 4))),
]


@dataclass(frozen=True)
class Strip:
    case: DriveCase
    axis: Axis
    across: int

    @property
    def name(self) -> str:
        return f"{self.case.name}{self.axis}"

    def along(self, along: int) -> int:
        return along if self.axis == "x" else along + Y_FROM

    def crossing(self, crossing: int, row: int) -> tuple[int, int]:
        """The tile @row rows off the first carriageway on the road that bridges the motorway at @crossing."""
        return Place(Turn(self.axis, 0, entry=False), self.along(crossing), self.across).at(0, row)

    def ramps(self) -> list[Place]:
        """Where the ramps join. The end interchanges have none on their outer sides, since the motorway stops there."""
        places = []
        for crossing in CROSSINGS:
            for carriageway, entry in TURNS_FIRST:
                downstream = (carriageway == 0) != entry
                inward = crossing != CROSSINGS[0] if downstream else crossing != CROSSINGS[-1]
                if not inward:
                    continue
                joined = self.along(crossing - REACH if downstream else crossing + REACH)
                places.append(Place(Turn(self.axis, carriageway, entry), joined, self.across))
        return places

    def lines(self) -> list[str]:
        first, last = (self.along(end) for end in MOTORWAY)
        toward, back = Place(Turn(self.axis, 0, entry=False), 0, self.across), Place(Turn(self.axis, 1, entry=False), 0, self.across)
        lines = [f'echo "strip,{self.name}"']
        lines.append(f"peeps_motorway {tile(toward, first, 0)} {tile(toward, last, 0)}")
        lines.append(f"peeps_motorway {tile(back, -last, 0)} {tile(back, -first, 0)}")
        for crossing in CROSSINGS:
            (x0, y0), (x1, y1) = self.crossing(crossing, STOP_ROW + 2), self.crossing(crossing, -STOP_ROW)
            lines.append(f"peeps_motorway try road {x0} {y0} {x1} {y1}")
        for place in self.ramps():
            lines += [laid(command, place) for command in self.case.setup]
            if self.case.drag is None:
                continue
            first_tile, last_tile = reversed(self.case.drag) if place.turn.entry else self.case.drag
            lines.append(f"peeps_ramp drag {tile(place, *first_tile)} {tile(place, *last_tile)}{' ctrl' if self.case.ctrl else ''}")
        if self.case.drag is None:
            lines += ["peeps_ramp crossing {} {}".format(*self.crossing(crossing, 0)) for crossing in CROSSINGS]
        return lines

    def squirrel(self) -> str:
        stops = [f"[{list(self.crossing(crossing, STOP_ROW))}, {list(self.crossing(crossing, STOP_ROW + 1))}]" for crossing in CROSSINGS]
        depot = f"[{list(self.crossing(CROSSINGS[0] - 1, STOP_ROW + 2))}, {list(self.crossing(CROSSINGS[0], STOP_ROW + 2))}]"
        return f'{{name = "{self.name}", depot = {depot}, stops = [{", ".join(stops)}]}}'


def strips() -> list[Strip]:
    axes: tuple[Axis, Axis] = ("x", "y")
    return [Strip(case, axis, STRIP_FIRST + STRIP * i) for axis in axes for i, case in enumerate(CASES)]


def write(work: Path) -> None:
    lines = ["script m1.txt", *(line for strip in strips() for line in strip.lines()), "peeps_check", "script", ""]
    (work / "scripts/m1.scr").write_text("\n".join(lines))
    scene = ",\n\t".join(strip.squirrel() for strip in strips())
    (work / "ai/RampDrive/scene.nut").write_text(f"STRIPS <- [\n\t{scene}\n];\n")


def check(work: Path) -> int:
    failed = 0
    name = ""
    for line in (work / "m1.txt").read_text(errors="replace").splitlines():
        if line.startswith("strip,"):
            name = line.removeprefix("strip,")
        elif line.startswith(("ramp,", "motorway,")) and ("refused" in line or ",bad" in line):
            failed += 1
            print(f"drive: FAIL {name} {line}")
    log = (work / "run.log").read_text(errors="replace")
    for message in re.findall(r"DRIVE ((?:fail|stuck) .*)", log):
        failed += 1
        print(f"drive: FAIL {message}")
    calls = Counter((strip, stop) for strip, stop in re.findall(r"DRIVE call (\S+) \d+ (\d)", log))
    for strip in strips():
        seen = [calls[(strip.name, str(stop))] for stop in range(len(CROSSINGS))]
        # Two calls at each end take a bus over every ramp, the second one after a whole round.
        if seen[0] < 4 or seen[-1] < 4:
            failed += 1
            print(f"drive: FAIL {strip.name} buses called {seen} times at its interchanges")
    print(f"drive: {len(strips())} strips, {sum(calls.values())} calls, {failed} failures")
    return min(failed, 1)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("step", choices=["write", "check"])
    parser.add_argument("work", type=Path, help="the run's folder")
    args = parser.parse_args()
    if args.step == "check":
        return check(args.work)
    write(args.work)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
