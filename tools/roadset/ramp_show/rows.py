"""The ramp tool's cases (docs/ui/ramp-tool.md Blueprint), as a console script for a flat scene and a check of its log.

Each case is written once in a frame where the motorway tile pressed is d = 0, r = 0, the slip runs on toward +d and r
counts rows away from the motorway. It is then laid as an exit along X and an entry along Y, or in all 8 turns. Stdlib
only, so the test runs it with plain python3.
"""

import argparse
import itertools
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Literal

Axis = Literal["x", "y"]
Strip = Literal["pair", "lone", "wide"]
BLOCK = 36
STRIP = 22
# The town's pocket is 216 to 243 on both axes, so nothing is laid there.
X_STRIPS = [14 + STRIP * i for i in range(9)]
X_BLOCKS = [22 + BLOCK * i for i in range(8)]
X_MOTORWAY = (3, 296)
Y_STRIPS = [*(14 + STRIP * i for i in range(7)), 262, 284]
Y_BLOCKS = [240 + BLOCK * i for i in range(7)]
Y_MOTORWAY = (221, 476)
# One carriageway alone, and two with a wide median between, both along Y.
LONE_STRIP = 168
WIDE_STRIP = 196
WIDE_MEDIAN = 4


@dataclass(frozen=True)
class Turn:
    axis: Axis
    carriageway: int
    entry: bool


@dataclass(frozen=True)
class Place:
    """A turn laid at one spot of the scene."""

    turn: Turn
    along: int
    across: int

    def at(self, d: int, r: int) -> tuple[int, int]:
        toward = 1 if (self.turn.carriageway == 0) != self.turn.entry else -1
        along = self.along + d * toward
        if self.turn.axis == "x":
            return along, self.across - r if self.turn.carriageway == 0 else self.across + 1 + r
        return self.across + 1 + r if self.turn.carriageway == 0 else self.across - r, along


@dataclass(frozen=True)
class Corners:
    """How many corners of a crossing get a ramp, with the states of the others."""

    built: int
    others: tuple[str, ...] = ()


@dataclass(frozen=True)
class Case:
    """One row: what stands there, what is dragged, and what must come of it.

    setup holds console commands with {d,r} for a tile, and {d,r>d,r} for two in the order the ramp's traffic runs, which
    an entry turns around. want is the kind of ramp with the d of its join and of its cut, or parts of the answer's text.
    A case with no drag points at a crossing, for every corner or for the one at the tile. A plain drag is the road tool's own.
    """

    name: str
    setup: list[str]
    drag: tuple[tuple[int, int], tuple[int, int]] | None
    want: tuple[str, int, int | None] | str | re.Pattern[str] | Corners
    reason: str = ""
    ctrl: bool = False
    plain: Literal["road", "oneway"] | None = None
    both_sides: bool = False
    all_turns: bool = False
    strip: Strip = "pair"
    point: tuple[int, int] | None = None
    after: list[str] = field(default_factory=list)


def road(d0: int, r0: int, d1: int, r1: int) -> str:
    return f"peeps_motorway try road {{{d0},{r0}}} {{{d1},{r1}}}"


def canal(d0: int, r0: int, d1: int, r1: int) -> str:
    return f"peeps_motorway try canal {{{d0},{r0}}} {{{d1},{r1}}}"


def oneway(d0: int, r0: int, d1: int, r1: int) -> str:
    """A standing road made one-way, from the first tile to the second on an exit."""
    return f"peeps_motorway try oneway {{{d0},{r0}>{d1},{r1}}}"


def ramp(d0: int, r0: int, d1: int, r1: int) -> str:
    """Another ramp dragged before the case's own, of its kind when the first tile is motorway, else of the other kind."""
    return f"peeps_ramp drag {{{d0},{r0}>{d1},{r1}}}"


def depot(d: int, r: int, d_road: int, r_road: int) -> list[str]:
    """A depot whose road runs out of it to a standing one. The road is laid over its tile first, since a depot adds no arm."""
    return [road(d_road, r_road, d, r), f"peeps_motorway try clear {{{d},{r}}}", f"peeps_motorway try roaddepot {{{d},{r}}} {{{d_road},{r_road}}}"]


# A road beside the motorway that runs past both ways into a junction, so a cut leaves both halves somewhere to go.
PASSING = [road(-14, 1, 14, 1), road(14, 1, 14, 5), road(11, 4, 17, 4), road(-14, 1, -14, 5), road(-17, 4, -11, 4)]
DEAD_END_AHEAD = [road(-14, 1, 8, 1), road(-14, 1, -14, 5), road(-17, 4, -11, 4)]
AHEAD_ONLY = [road(-9, 1, 14, 1), road(14, 1, 14, 5), road(11, 4, 17, 4)]
BRIDGE = [road(8, 8, 8, -9)]
TOWN_PASSING = [f"peeps_motorway try townroad {{{d},1}} {{{d + 1},1}}" for d in range(-14, 14)]
TOWN_ALONGSIDE = [f"peeps_motorway try townroad {{{d},4}} {{{d + 1},4}}" for d in range(-8, 14)]
TWO_BRIDGES = [*BRIDGE, road(9, 5, 9, -6), road(8, 5, 9, 5), road(8, -6, 9, -6), oneway(8, 4, 8, 2), oneway(8, -3, 8, -5)]

BRIDGE_DRAWN = re.compile(r"ramp,road,built,.*bridge sprites,[1-9]")

CASES = [
    Case("1 passing", PASSING, ((0, 0), (0, 1)), ("lane", 0, -1), all_turns=True),
    Case("1 passing ahead", PASSING, ((0, 0), (3, 1)), ("lane", 0, -1)),
    Case("1 lone road", [road(-8, 1, 8, 1)], ((0, 0), (0, 1)), ("lane", 0, -1)),
    Case("2 junction behind", [*PASSING, road(-1, 1, -1, 7)], ((0, 0), (0, 1)), ("lane", 0, -1)),
    Case("3 starts there", [road(0, 1, 12, 1)], ((0, 0), (0, 1)), ("lane", 0, None)),
    Case("3 starts 3 on", [road(3, 1, 12, 1)], ((0, 0), (3, 1)), ("lane", 0, None)),
    Case("3 starts 9 on", [road(9, 1, 14, 1)], ((0, 0), (10, 1)), ("lane", 0, None)),
    Case("4 alongside", [road(-8, 4, 14, 4)], ((0, 0), (6, 4)), ("lane", 0, None), all_turns=True),
    Case("5 pointing", [road(6, 3, 6, 10)], ((0, 0), (6, 7)), ("lane", 0, None)),
    Case("6 pointing at it", [road(0, 1, 0, 8)], ((0, 0), (0, 1)), ("lane", -4, None)),
    Case("7 bridge head", BRIDGE, ((0, 0), (8, 1)), ("lane", 0, None), both_sides=True, all_turns=True),
    Case("7 bridge span", BRIDGE, ((0, 0), (8, 0)), ("lane", 0, None), both_sides=True),
    Case("8 behind", [road(-6, 4, -6, 10)], ((0, 0), (-6, 6)), ("lane", -10, None)),
    Case("9 ramp near", [road(1, 0, 1, 5), road(-14, 5, 14, 5)], ((0, 0), (-1, 5)), ("lane", -5, None)),
    Case("9 ramp between", [road(1, 0, 1, 5), road(-14, 5, 14, 5)], ((0, 0), (8, 5)), ("square", 5, None), "straight motorway either side"),
    Case("9 stub near", [road(1, 0, 1, 1), road(-14, 5, 14, 5)], ((0, 0), (8, 5)), ("lane", 1, None)),
    Case("9 motorway ends", [road(-9, 4, -9, 8), "peeps_motorway {-5,0} {-4,0} remove"], ((0, 0), (-9, 6)), ("square", 0, None), "straight motorway either side"),
    Case("10 dead end ahead", DEAD_END_AHEAD, ((0, 0), (0, 1)), ("square", 0, None), "no way out"),
    Case("10 stop behind", [road(-9, 1, 8, 1), "peeps_motorway try stop {-6,1} {-5,1}"], ((0, 0), (0, 1)), ("lane", -10, None)),
    Case("10 depot behind", [road(-9, 1, 8, 1), *depot(-10, 1, -9, 1)], ((0, 0), (0, 1)), ("square", 0, None), "no way out"),
    Case("10 ramp behind", [*AHEAD_ONLY, ramp(-8, 0, -2, 1)], ((0, 0), (0, 1)), ("square", 0, None), "no way out"),
    Case("11 water", [canal(-17, 1, -1, 1), canal(1, 1, 17, 1), road(0, 1, 0, 8)], ((0, 0), (0, 1)), ("square", 0, None)),
    Case("12 town road", TOWN_PASSING, ((0, 0), (0, 1)), ("square", 0, None), "isn't yours"),
    Case("12 one way along", [*PASSING, oneway(-13, 1, 13, 1)], ((0, 0), (0, 1)), ("lane", 0, -1)),
    Case("13 ctrl", PASSING, ((0, 0), (0, 1)), ("square", 0, None), ctrl=True),
    Case("14 across the median", [road(-8, 4, 14, 4)], ((0, -1), (6, 4)), ("lane", 0, None)),
    Case("14 across a wide median", [road(-8, 4, 14, 4)], ((0, -1 - WIDE_MEDIAN), (6, 4)), ("lane", 0, None), strip="wide"),
    Case("15 lone", [road(-8, 4, 14, 4)], ((0, 0), (6, 4)), ("lane", 0, None), strip="lone"),
    Case("15 lone, far side", [road(-8, -4, 14, -4)], ((0, 0), (6, -4)), ("lane", 0, None), strip="lone"),
    Case("16 walled in", [canal(-17, 1, 17, 1), road(-8, 4, 14, 4)], ((0, 0), (6, 4)), "no free way"),
    Case("16 walled in, far", [canal(-17, 2, 17, 2), road(-14, 8, 14, 8)], ((0, 0), (14, 8)), "no free way"),
    Case("16 one way against", [*PASSING, oneway(13, 1, -13, 1)], ((0, 0), (0, 1)), "one-way"),
    Case("17 both motorway", [], ((0, 0), (6, 0)), "drag between"),
    Case("17 bare land", [], ((0, 0), (6, 5)), "drag between"),
    Case("20 four corners", BRIDGE, None, Corners(4), both_sides=True, all_turns=True),
    Case("20 pointed, before", BRIDGE, None, Corners(1), both_sides=True, point=(5, 2)),
    Case("20 pointed, past", BRIDGE, None, Corners(1), both_sides=True, point=(11, 1)),
    Case("20 pointed, far side", BRIDGE, None, Corners(1), both_sides=True, point=(5, -3)),
    Case("21 one built", [*BRIDGE, "peeps_ramp crossing {8,0} 0"], None, Corners(3, ("built",)), both_sides=True),
    Case("21 one blocked", [*BRIDGE, canal(-17, 1, 7, 2)], None, Corners(3, ("blocked",)), both_sides=True),
    Case("21 all built", [*BRIDGE, "peeps_ramp crossing {8,0}"], None, Corners(0, ("built",) * 4), both_sides=True),
    Case("22 lone", BRIDGE, None, Corners(2), strip="lone"),
    Case("23 no bridge", [], None, "point at a road bridge"),
    Case("24 side road", [*PASSING, road(2, 1, 2, 6)], ((0, 0), (0, 1)), ("lane", -2, -3)),
    Case("24 depot", [*PASSING, *depot(2, 2, 2, 1)], ((0, 0), (0, 1)), ("lane", -2, -3)),
    Case("25 bridge behind", [*PASSING, "peeps_motorway try roadbridgeforce {-5,1} {-1,1}"], ((0, 0), (0, 1)), ("lane", -9, -10)),
    Case("25 rails behind", [*PASSING, "peeps_motorway try rail {-1,1}"], ((0, 0), (0, 1)), ("lane", -5, -6)),
    Case("25 stop behind", [*PASSING, "peeps_motorway try stop {-1,1} {0,1}"], ((0, 0), (0, 1)), ("lane", -5, -6)),
    Case("26 road across", [road(-17, 2, 17, 2), road(0, 2, 0, 8)], ((0, 0), (0, 5)), ("lane", -4, None)),
    Case("27 square ramp", [*PASSING, "peeps_ramp drag {0,0>0,1} ctrl"], ((0, 0), (0, 1)), ("lane", 0, -1)),
    Case("28 town road", TOWN_ALONGSIDE, ((0, 0), (6, 4)), ("lane", 0, None)),
    Case("28 square, town road", TOWN_ALONGSIDE, ((0, 0), (0, 4)), ("square", 0, None), ctrl=True),
    Case("29 other kind there", [*BRIDGE, ramp(8, 2, 16, 0)], ((0, 0), (8, 2)), ("lane", 0, None), both_sides=True),
    Case("30 two bridges", TWO_BRIDGES, None, Corners(2, ("blocked",) * 2), both_sides=True),
    Case("31 wide median", [road(8, 8, 8, -8 - WIDE_MEDIAN)], None, Corners(4), strip="wide"),
    Case("32 no road past", [road(8, 1, 8, -9)], None, Corners(2, ("blocked",) * 2), both_sides=True),
    Case("33 road across", [], ((8, 8), (8, -9)), BRIDGE_DRAWN, both_sides=True, plain="road"),
    Case("33 one way", [], ((8, 8), (8, -9)), BRIDGE_DRAWN, both_sides=True, plain="oneway"),
    Case("33 between roads", [road(8, 8, 8, 3), road(8, -4, 8, -9)], ((8, 8), (8, -9)), BRIDGE_DRAWN, both_sides=True, plain="road"),
    Case("33 bridge there", BRIDGE, ((8, 12), (8, -9)), "ramp,road,built", both_sides=True, plain="road"),
    Case("33 water on one side", [canal(1, 2, 16, 2)], ((8, 8), (8, -9)), "ramp,road,built", both_sides=True, plain="road"),
    Case("19 no money", [*PASSING, "setting infinite_money false"], ((0, 0), (0, 1)), "not enough", after=["setting infinite_money true"]),
]

ALL_TURNS = [Turn(axis, carriageway, entry) for axis, carriageway, entry in itertools.product(("x", "y"), (0, 1), (False, True))]


def turns_of(case: Case, index: int) -> list[Turn]:
    if case.strip != "pair":
        return [Turn("y", 0, False), Turn("y", 0, True)]
    if case.all_turns:
        return ALL_TURNS
    return [Turn("x", index % 2, False), Turn("y", (index + 1) % 2, True)]


class Scene:
    """Hands out free spots, each a block of one side of a motorway pair, of both, or of a strip of its own."""

    def __init__(self) -> None:
        spots_x = [(along, across) for across in X_STRIPS for along in X_BLOCKS]
        spots_y = [(along, across) for across in Y_STRIPS for along in Y_BLOCKS]
        self.free = {(axis, side): list(spots) for axis, spots in (("x", spots_x), ("y", spots_y)) for side in (0, 1)}
        self.free_strips = {strip: [(along, across) for along in Y_BLOCKS] for strip, across in (("lone", LONE_STRIP), ("wide", WIDE_STRIP))}

    def take(self, turn: Turn, strip: Strip, both_sides: bool) -> Place:
        if strip != "pair":
            return Place(turn, *self.free_strips[strip].pop(0))
        own = self.free[(turn.axis, turn.carriageway)]
        other = self.free[(turn.axis, 1 - turn.carriageway)]
        spot = next(spot for spot in own if not both_sides or spot in other)
        own.remove(spot)
        if both_sides:
            other.remove(spot)
        return Place(turn, *spot)


def placed_cases() -> list[tuple[Case, Place]]:
    scene = Scene()
    placed = [(case, turn) for index, case in enumerate(CASES) for turn in turns_of(case, index)]
    placed.sort(key=lambda item: not item[0].both_sides)
    return [(case, scene.take(turn, case.strip, case.both_sides)) for case, turn in placed]


def tile(place: Place, d: int, r: int) -> str:
    x, y = place.at(d, r)
    return f"{x} {y}"


def laid(command: str, place: Place) -> str:
    def placed(match: re.Match[str]) -> str:
        ends = [tuple(int(part) for part in end.split(",")) for end in match[1].split(">")]
        if place.turn.entry:
            ends.reverse()
        return " ".join(tile(place, d, r) for d, r in ends)

    return re.sub(r"\{([-\d,>]+)\}", placed, command)


def label(case: Case, place: Place) -> str:
    turn = place.turn
    return f"{case.name} / {turn.axis}{'AB'[turn.carriageway]} {'entry' if turn.entry else 'exit'}"


def script() -> str:
    lines = ["script m1.txt"]
    first, last = X_MOTORWAY
    for across in X_STRIPS:
        lines += [f"peeps_motorway {first} {across} {last} {across}", f"peeps_motorway {last} {across + 1} {first} {across + 1}"]
    first, last = Y_MOTORWAY
    for across in [*Y_STRIPS, LONE_STRIP, WIDE_STRIP]:
        lines.append(f"peeps_motorway {across + 1} {first} {across + 1} {last}")
    for across in [*Y_STRIPS, WIDE_STRIP - WIDE_MEDIAN]:
        lines.append(f"peeps_motorway {across} {last} {across} {first}")
    for case, place in placed_cases():
        lines.append(f'echo "case,{label(case, place)},{tile(place, 0, 0)}"')
        lines += [laid(command, place) for command in case.setup]
        if case.drag is None:
            spot = tile(place, 8, 0) if case.point is None else f"{tile(place, *case.point)} here"
            lines.append(f"peeps_ramp crossing {spot}")
            continue
        first, last = reversed(case.drag) if place.turn.entry else case.drag
        if case.plain is not None:
            lines.append(f"peeps_ramp road {tile(place, *first)} {tile(place, *last)} {case.plain}")
            continue
        lines.append(f"peeps_ramp drag {tile(place, *first)} {tile(place, *last)}{' ctrl' if case.ctrl else ''}")
        lines += case.after
    lines += ["check_caches", "peeps_check"]
    return "\n".join([*lines, "script", ""])


def wanted(case: Case, place: Place) -> list[str]:
    """Parts the case's result line must hold."""
    if isinstance(case.want, re.Pattern):
        return []
    if isinstance(case.want, str):
        return [case.want]
    if isinstance(case.want, Corners):
        return ["ramp,crossing,built," if case.want.built else "ramp,crossing,refused"]
    kind, join, cut = case.want
    join_tile = tile(place, join, 0).replace(" ", "x")
    cut_tile = "none" if cut is None else tile(place, cut, 1).replace(" ", "x")
    way = "entry" if place.turn.entry else "exit"
    return [f"ramp,{way},{kind},join,{join_tile},", f",cut,{cut_tile},", case.reason]


def corners_missed(case: Case, place: Place, lines: list[str]) -> list[str]:
    """What the last crossing's corner lines lack, the pointed one's kind and side too."""
    assert isinstance(case.want, Corners)
    last = lines[max((i for i, line in enumerate(lines) if line.startswith("motorway,")), default=-1) + 1 :]
    corners = [line.split(",") for line in last if line.startswith("ramp,corner,")][-4:]
    states = sorted(corner[4] for corner in corners)
    states_wanted = sorted(["free"] * case.want.built + list(case.want.others))
    missed = [] if states == states_wanted else [f"corners {states_wanted}, not {states}"]
    if case.point is None or not corners:
        return missed
    before = case.point[0] < 8
    far_side = case.point[1] < 0
    kind = "exit" if before ^ place.turn.entry ^ far_side else "entry"
    if corners[0][3] != kind:
        missed.append(f"corner {kind}")
    return missed


def is_refused_build(case: Case, line: str) -> bool:
    """Whether @line is the refusal the case wants of a ramp its ghost shows, as with too little money."""
    return isinstance(case.want, str) and f"bad refused {case.want}" in line


def check(log: Path) -> int:
    results: dict[str, list[str]] = {}
    name = ""
    for line in log.read_text(errors="replace").splitlines():
        if line.startswith("case,"):
            name = line.removeprefix("case,").rpartition(",")[0]
            results[name] = []
        elif name and line.startswith(("ramp,", "motorway,")):
            results[name].append(line)
    failed = 0
    slowest = 0
    broken = [line for line in log.read_text(errors="replace").splitlines() if "mismatch" in line.lower()]
    for case, place in placed_cases():
        case_label = label(case, place)
        lines = results.get(case_label, [])
        answer = next((line for line in reversed(lines) if line.startswith("ramp,")), "nothing printed")
        refusals = [line for line in lines if line.startswith("motorway,") and ",refused," in line]
        for line in lines:
            if ",us," in line:
                slowest = max(slowest, int(line.split(",us,")[1].split(",")[0]))
        missing = [part for part in wanted(case, place) if part.lower() not in answer.lower()]
        if isinstance(case.want, re.Pattern) and not case.want.search(answer):
            missing.append(case.want.pattern)
        if isinstance(case.want, Corners):
            missing += corners_missed(case, place, lines)
        bad = [line for line in lines if line.startswith("ramp,") and "bad " in line and not is_refused_build(case, line)]
        if not missing and not bad and not refusals:
            continue
        failed += 1
        print(f"FAIL {case_label} at {tile(place, 0, 0)}")
        for line in dict.fromkeys([*refusals, *bad, answer]):
            print(f"    {line}")
        if missing:
            print(f"    wanted {missing}")
    for line in broken:
        print(f"FAIL cache: {line}")
    print(f"ramps: {len(results) - failed} of {len(results)} cases ok, slowest choice {slowest / 1000:.1f} ms")
    return 1 if failed or broken else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("step", choices=["script", "check"])
    parser.add_argument("path", type=Path, help="the script to write, or the log to check")
    args = parser.parse_args()
    if args.step == "check":
        return check(args.path)
    args.path.write_text(script())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
