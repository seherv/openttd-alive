"""Judge the private car blueprint row by row from the logs `rows.sh` left.

Reads the car trace, the `carcase` lines and the counts of each run, and prints a line a row. Ends with 1 when a row
fails.

  python3 tools/cars/rows.py <work dir>
"""

import re
import sys
from collections import defaultdict
from collections.abc import Callable, Iterable
from dataclasses import dataclass
from pathlib import Path

WORK, SHOP, GOODS, CLINIC, MEAL = 0, 4, 5, 6, 7
LONGEST_PLAN_TICKS = 1800
KERB_TILES = 4
# The save version that added cars.
CARS_VERSION = 8


@dataclass(frozen=True)
class CarEvent:
    tick: int
    peep: int
    what: str
    kerb: str
    to: str
    place: str
    homeward: bool
    purpose: int
    tags: frozenset[str]
    drive: int
    bay: str | None
    kept_bay: str | None
    spot: str | None
    on_lot: bool


@dataclass(frozen=True)
class Mishap:
    tick: int
    peep: int | None
    detail: str


EVENT = re.compile(
    r"car,(\d+),(\d+),([^,]+),vehicle -?\d+,kerb ([^,]+),to ([^,]+),place ([^,]+),(out|homeward),"
    r"purpose (\d+),([^,]+),drive (\d+),bay ([^,]+),kept ([^,]+),spot (.*)"
)
MISHAP = re.compile(r"carcase,(\d+),([kt]?[0-9a-d]+),(-|\d+),(.*)")


class Run:
    def __init__(self, folder: Path) -> None:
        self.lines = (folder / "trace.txt").read_text(encoding="utf8").splitlines()
        self.events: list[CarEvent] = []
        self.mishaps: dict[str, list[Mishap]] = defaultdict(list)
        for line in self.lines:
            if event := EVENT.fullmatch(line):
                tick, peep, what, kerb, to, place, way, purpose, tags, drive, bay, kept_bay, spot = event.groups()
                self.events.append(
                    CarEvent(
                        tick=int(tick),
                        peep=int(peep),
                        what=what,
                        kerb=kerb,
                        to=to,
                        place=place,
                        homeward=way == "homeward",
                        purpose=int(purpose),
                        tags=frozenset(tags.split()),
                        drive=int(drive),
                        bay=None if bay == "-" else bay,
                        kept_bay=None if kept_bay == "-" else kept_bay,
                        spot=None if spot == "-" else spot.rsplit(" ", 1)[0],
                        on_lot=spot.endswith(" lot"),
                    )
                )
            elif mishap := MISHAP.fullmatch(line):
                tick, row, peep, detail = mishap.groups()
                if detail != "no car fits":
                    self.mishaps[row].append(Mishap(int(tick), None if peep == "-" else int(peep), detail))
        self.by_peep: dict[int, list[CarEvent]] = defaultdict(list)
        for car_event in self.events:
            self.by_peep[car_event.peep].append(car_event)

    def count(self, label: str) -> int:
        """The last figure printed after `label`, 0 when no line has it."""
        found = [int(m[1]) for line in self.lines if (m := re.search(rf"(?:^|,){re.escape(label)} (\d+)", line))]
        return found[-1] if found else 0

    def most(self, label: str) -> int:
        return max((int(m[1]) for line in self.lines if (m := re.search(rf",{re.escape(label)} (\d+)", line))), default=0)

    def trips(self) -> Iterable[list[CarEvent]]:
        """Each car's events from its first set off to its owner's home, the unfinished last ones left out."""
        for events in self.by_peep.values():
            trip: list[CarEvent] = []
            for event in events:
                trip.append(event)
                if event.what == "put away":
                    yield trip
                    trip = []

    def after(self, mishap: Mishap) -> list[str]:
        """What happened to the car of `mishap` from then on until its owner was home."""
        if mishap.peep is None:
            return []
        names: list[str] = []
        for event in self.by_peep[mishap.peep]:
            if event.tick < mishap.tick:
                continue
            names.append(f"{event.what} {'home' if event.homeward else 'out'}" if event.what == "set off" else event.what)
            if event.what == "put away":
                break
        return names

    def off(self) -> list[str]:
        """The check lines that found a fault, and one for a run that ended before its check."""
        faults = [line for line in self.lines if re.search(r"'s car: |assert|[Ee]rror", line)]
        if not any(line.startswith("Peep ledger") for line in self.lines):
            faults.append("no check at the end of the run")
        for line in self.lines:
            if re.match(r"(Peep ledger|Peep homes)", line) and " ok:" not in line:
                faults.append(line)
        return faults


Verdict = tuple[bool | None, str]


def tile(coordinates: str) -> tuple[int, int]:
    x, y = coordinates.split()
    return int(x), int(y)


def near_kerb(kerb: str, other: str) -> bool:
    return all(abs(a - b) <= 2 * KERB_TILES for a, b in zip(tile(kerb), tile(other)))


def judge(month: Run, load: Run, old_set: Run | None, save_version: int) -> list[tuple[str, str, Verdict]]:
    trips = list(month.trips())
    set_offs = [event for event in month.events if event.what == "set off"]

    def there_and_back(fits: Callable[[CarEvent], bool]) -> Verdict:
        done = 0
        for trip in trips:
            names = [event.what for event in trip]
            out = [event for event in trip if event.what == "set off" and not event.homeward]
            if out and fits(out[0]) and names.count("parked") >= 1 and "lift" not in names:
                done += 1
        return done > 0, f"{done} went and came home"

    def mishap(row: str, *expected: str) -> Verdict:
        """Every owner got home, and at least one this way. The others met another row's case too, such as no road home."""
        ways = [month.after(mishap) for mishap in month.mishaps[row]]
        if not ways:
            return False, "no car fitted"
        as_expected = 0
        for names in ways:
            if names[-1:] != ["put away"]:
                return False, f"never got home: {', '.join(names)}"
            rest = iter(names)
            as_expected += all(any(name == want for name in rest) for want in expected)
        if as_expected == 0:
            return False, "; ".join(", ".join(names) for names in ways)
        return True, f"{as_expected} of {len(ways)} went {', '.join(expected)}"

    def counted(label: str, what: str) -> Verdict:
        return month.count(label) > 0, f"{month.count(label)} {what}"

    stores = 0
    walked_home = 0
    for trip in trips:
        out = [event for event in trip if event.what == "parked" and not event.homeward]
        errand = out and out[0].purpose in (GOODS, CLINIC, MEAL)
        stores += bool(errand and len({event.place for event in out}) > 1)
        walked_home += trip[-2].what == "parked" and not trip[-2].homeward if len(trip) > 1 else False

    moved = {mishap.peep for row in ("31", "31b") for mishap in month.mishaps[row]}
    from_home = 0
    from_elsewhere = 0
    home_kerbs: dict[int, str] = {}
    for trip in trips:
        drives = [event for event in trip if event.what == "set off"]
        if not drives or drives[0].homeward or not drives[-1].homeward or drives[0].peep in moved:
            continue
        # A home can move during play while its owner is out, so the one the trip before ended at counts too.
        home_before = home_kerbs.get(drives[0].peep)
        home_kerbs[drives[0].peep] = drives[-1].to
        near = near_kerb(drives[0].kerb, drives[-1].to)
        if not near and home_before is None:
            continue
        near = near or near_kerb(drives[0].kerb, home_before)
        from_home += near
        from_elsewhere += not near

    longest_out = max((event.drive for event in set_offs if not event.homeward), default=0)

    kerbs_at: dict[str, set[str]] = defaultdict(set)
    for event in set_offs:
        if not event.homeward:
            kerbs_at[event.place].add(event.to)
    most_kerbs = max((len(kerbs) for kerbs in kerbs_at.values()), default=0)

    far = [int(m[1]) for line in month.lines if (m := re.search(r"(\d+) with no walk to work", line))]
    far_before, far_after = sum(far[: len(far) // 2]), sum(far[len(far) // 2 :])
    plans = {(e.peep, e.kerb, e.to): e.drive for e in set_offs}
    pulled = [(e.drive, plans.get((e.peep, e.kerb, e.to), 0)) for e in month.events if e.what == "out"]
    longer = [drive - plan for drive, plan in pulled if plan and drive > plan]

    gave_up_home = 0
    gave_up_out = 0
    for events in month.by_peep.values():
        for event, later in zip(events, events[1:]):
            if event.what != "gave up":
                continue
            gave_up_home += later.what == "put away"
            gave_up_out += later.what == "lift"
    waits = month.count("gave up")

    mixed = re.search(r"waiting (\d+),driving (\d+),parked (\d+)", "\n".join(load.lines))
    first_seen = {peep: events[0].what for peep, events in load.by_peep.items()}
    resumed = [peep for peep, what in first_seen.items() if what != "set off"]
    finished = [peep for peep in resumed if any(event.what == "put away" for event in load.by_peep[peep])]

    lunch_ok, lunch_way = mishap("13", "set off home", "put away")
    lunch: Verdict = (lunch_ok and month.most("parked over lunch") > 0, f"{lunch_way}, {month.most('parked over lunch')} out at once")
    silver = next(iter(month.mishaps["35"]), None)
    silver_ok = silver is not None and re.search(r"silver (\d+) of \d+, 0 with a grey company, \1 after", silver.detail) is not None

    old_rows: Verdict = (None, "no set from before the cars given")
    old_lost: Verdict = old_rows
    if old_set is not None:
        out_of_set = [e for e in old_set.events if e.what == "out"]
        lifts = [e for e in old_set.events if e.what == "lift"]
        old_rows = (not out_of_set and not old_set.off(), f"{len(out_of_set)} pulled out, {len(old_set.off())} faults")
        old_lost = (bool(lifts), f"{len(lifts)} lifts home")

    older: Verdict = (None, f"the standing save is of version {save_version}, which has cars")
    if save_version < CARS_VERSION:
        older = (not month.off(), f"version {save_version}, {len(month.off())} faults after a month")

    return [
        ("1", "commute, no line", there_and_back(lambda e: e.purpose == WORK)),
        ("2", "a good line wins", counted("ride won", "rode instead")),
        ("2b", "1 in 5 drives anyway", counted("always", "ways")),
        ("3", "a slow line loses", counted("beat the ride", "ways")),
        ("4", "night worker", there_and_back(lambda e: e.purpose == WORK and "night" in e.tags and "roster" not in e.tags)),
        ("5", "roster worker", there_and_back(lambda e: e.purpose == WORK and "roster" in e.tags)),
        ("6", "far job taken", (far_after > far_before, f"{far_before} worked out of walk, then {far_after}")),
        ("7", "outing drawn at a stop", there_and_back(lambda e: e.purpose != WORK and "stop" in e.tags)),
        ("8", "outing with no stop near", there_and_back(lambda e: e.purpose in (1, 2) and "stop" not in e.tags)),
        ("9", "family day visit", counted("family", "drives")),
        ("10", "groceries", there_and_back(lambda e: e.purpose == SHOP)),
        ("11", "goods, clinic or meal", there_and_back(lambda e: e.purpose in (GOODS, CLINIC, MEAL))),
        ("11b", "a second store by car", (stores > 0, f"{stores} errands with two parkings")),
        (
            "11c",
            "a car only from home",
            (from_home > 0 and from_elsewhere == 0, f"{from_home} trips began at home, {from_elsewhere} elsewhere"),
        ),
        ("12", "walks home, car put away", (walked_home > 0, f"{walked_home} walked")),
        ("13", "lunch with the car parked", lunch),
        ("14", "own kerb each", (most_kerbs > 1, f"up to {most_kerbs} kerbs at one building")),
        ("15", "no kerb", counted("no kerb", "ways refused")),
        ("16", "one kerb for both ends", (all(e.kerb != e.to for e in set_offs), f"none in {len(set_offs)} drives")),
        (
            "17",
            "no road or too long",
            (
                month.count("no road") > 0 and longest_out <= LONGEST_PLAN_TICKS,
                f"{month.count('no road')} refused, longest plan {longest_out} ticks",
            ),
        ),
        ("18", "the quicker lane", (bool(pulled), f"{len(longer)} of {len(pulled)} lanes slower than planned, by {max(longer, default=0)} at most")),
        ("19", "queue at the kerb", counted("tries with a queue", "tries waited")),
        ("20", "a full town", counted("a full town", "tries waited")),
        ("21", "vehicle pool full", (None, "needs a million vehicles, same branch as row 20")),
        (
            "22",
            "lights, crossings, stops",
            (
                0 < month.count("over the plan") * 10 < month.count("arrived"),
                f"{month.count('arrived')} arrived, {month.count('over the plan')} later than planned, {month.count('lost')} lost with the mishaps' own",
            ),
        ),
        ("23", "waits an hour at home", (gave_up_home > 0, f"{gave_up_home} of {waits} stayed home")),
        ("24", "waits an hour at the place", (gave_up_out > 0, f"{gave_up_out} of {waits} got a lift")),
        ("25", "road cut", mishap("25", "lift", "put away")),
        ("26", "four hours on the road", mishap("26", "stuck", "lift", "put away")),
        ("27", "car deleted", mishap("27", "deleted", "lift", "put away")),
        ("27b", "set gone on load", old_lost),
        ("27c", "tile flooded", mishap("27c", "flooded", "lift", "put away")),
        ("28", "no way home", mishap("28", "lift", "put away")),
        ("28b", "parked kerb gone", mishap("28b", "set off home", "put away")),
        ("29", "job ends on the way", mishap("29", "parked", "set off home", "put away")),
        ("30", "home gone", mishap("30", "put away")),
        ("31", "home moved, drives out", mishap("31", "parked", "set off home", "put away")),
        ("31b", "home moved, drives home", mishap("31b", "parked", "put away")),
        ("32", "hired as a driver while out", mishap("32", "set off home", "put away")),
        (
            "33",
            "save and load",
            (
                bool(finished) and not load.off(),
                f"loaded with {' '.join(mixed.groups()) if mixed else '?'} waiting, driving, parked. {len(finished)} of {len(resumed)} got home, "
                f"{len(load.off())} faults",
            ),
        ),
        ("34", "set without cars", old_rows),
        ("35", "a grey company", (silver_ok, silver.detail if silver else "did not run")),
        ("36", "older save", older),
    ]


def main() -> int:
    root = Path(sys.argv[1])
    old_set = Run(root / "oldset") if (root / "oldset" / "trace.txt").exists() else None
    rows = judge(Run(root / "month"), Run(root / "load"), old_set, int((root / "save_version.txt").read_text()))
    words = {True: "ok", False: "FAIL", None: "skip"}
    for row, case, (passed, detail) in rows:
        print(f"{row:>4}  {words[passed]:<4}  {case:<28}  {detail}")
    failed = [row for row, _, (passed, _) in rows if passed is False]
    held = sum(passed is True for _, _, (passed, _) in rows)
    print(f"{held} rows hold, {len(rows) - held - len(failed)} skipped, {len(failed)} fail{': ' + ' '.join(failed) if failed else ''}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
