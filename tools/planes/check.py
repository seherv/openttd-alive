"""Checks a modular airport scene run (run.sh) from its month logs, watch logs and reload log.

Exits 1 with one line per fault: a failed build, an error or usage line, a plane whose landings do not rise in a
month or that is not running, a plane count off, a station 0 runway that is not one diagonal runway, a hold check
with stale, missing or shared pieces, a wind turn that does not move every runway's roll or planes that aim against
it, a hangar visit that never comes, a runway removal under a rolling plane that is not refused, a crashed plane that
stays, and an end save that does not load to the same holds and plane count.
"""

import argparse
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

PLANES = 5
DIAGONAL_STATION = 0
DIAGONAL_RUNWAY = "8left@62_60"
# Station 0's diagonal runway has its only exit at its north end, so its planes land rolling north in any wind.
STRAIGHT_STATION = 1
TURN_MONTH = 3
CRASH_MONTH = 5

PLANE = re.compile(r"^plane,(\d+),unit \d+,owner \d+,(\w+),leg \d+,state \d+,([\w ]+),tile .*,order (\w+)[ \d]*,target (\d+),.*landings (\d+),.*aim (none|\d+_\d+ \w+),")
COUNT = re.compile(r"^planes,company \d+,count (\d+)")
HOLDS = re.compile(r"^holds,(\d+),usable (\d),hangar \d+,held \d+,stale (\d+),missing (\d+),shared (\d+)")
WIND = re.compile(r"^wind,from (\w+),")
RUNWAY = re.compile(r"^runway,(\d+),(\S+),tiles \d+,roll (\w+),")
RESULT = re.compile(r"^airport,(\w+),(ok|error),?(.*)")
CRASHED = re.compile(r"^airport,crash,plane (\d+)")
FAULT = re.compile(r"Assertion failed.*|Crash reason.*|.*Usage: .*|paxline: .*|.*no such command.*", re.IGNORECASE)


@dataclass
class Plane:
    phase: str
    status: str
    order: str
    target: int
    landings: int
    aim: str


@dataclass
class Log:
    """One console log's lines, read into what the checks compare."""

    lines: list[str]
    planes: dict[int, Plane] = field(default_factory=dict)
    count: int = 0
    holds: list[str] = field(default_factory=list)
    wind: str = ""
    runways: dict[int, list[tuple[str, str]]] = field(default_factory=dict)
    results: list[tuple[str, str, str]] = field(default_factory=list)


def read_log(path: Path) -> Log:
    lines = path.read_text(errors="replace").splitlines() if path.is_file() else []
    log = Log(lines)
    for line in lines:
        if plane := PLANE.match(line):
            ident, phase, status, order, target, landings, aim = plane.groups()
            log.planes[int(ident)] = Plane(phase, status, order, int(target), int(landings), aim)
        elif count := COUNT.match(line):
            log.count += int(count.group(1))
        elif line.startswith("holds,"):
            log.holds.append(line)
        elif wind := WIND.match(line):
            log.wind = wind.group(1)
        elif runway := RUNWAY.match(line):
            log.runways.setdefault(int(runway.group(1)), []).append((runway.group(2), runway.group(3)))
        elif result := RESULT.match(line):
            action, outcome, text = result.groups()
            log.results.append((action, outcome, text))
    return log


def check_holds(faults: list[str], name: str, log: Log) -> None:
    """Case 3: every airport's hold check is clean wherever it was logged."""
    if not log.holds:
        faults.append(f"{name}: no holds lines")
    for line in log.holds:
        holds = HOLDS.match(line)
        if holds is None:
            faults.append(f"{name}: unreadable holds line {line}")
            continue
        _, usable, stale, missing, shared = (int(group) for group in holds.groups())
        if usable != 1 or stale or missing or shared:
            faults.append(f"{name}: {line}")


def check_setup(faults: list[str], setup: Log) -> None:
    """The scene's build: the line, the swap to a diagonal runway at station 0, and the first wind."""
    if not any(line.startswith("paxline,company 1,0,58x58,1,58x138") for line in setup.lines):
        faults.append("setup: peeps_paxline did not build its airports at 58,58 and 58,138")
    built = [(action, outcome) for action, outcome, _ in setup.results]
    if built != [("build", "ok"), ("build", "ok"), ("remove", "ok")]:
        faults.append(f"setup: the runway swap gave {setup.results}")
    runways = setup.runways.get(DIAGONAL_STATION, [])
    if [text for text, _ in runways] != [DIAGONAL_RUNWAY]:
        faults.append(f"setup: station {DIAGONAL_STATION} has runways {runways}, not one diagonal runway")


def check_months(faults: list[str], months: list[Log], crashed: int | None) -> None:
    """Cases 1, 2 and 4: landings rise every month on both airports, every plane runs, the wind turn moves every
    runway's roll and the planes aim with it."""
    for index, log in enumerate(months, start=1):
        name = f"m{index}"
        check_holds(faults, name, log)
        expected = PLANES - 1 if crashed is not None and index > CRASH_MONTH else PLANES
        if log.count != expected or len(log.planes) != expected:
            faults.append(f"{name}: {len(log.planes)} planes, count {log.count}, not {expected}")
        for ident, plane in log.planes.items():
            if plane.status != "running":
                faults.append(f"{name}: plane {ident} is {plane.status}")
        if crashed is not None and index > CRASH_MONTH and crashed in log.planes:
            faults.append(f"{name}: crashed plane {crashed} is still listed")
        before = months[index - 2] if index > 1 else None
        for ident, plane in log.planes.items():
            landed_before = before.planes[ident].landings if before and ident in before.planes else 0
            # Each plane calls at both stations in turn, so 2 landings a month put one on station 0's diagonal runway.
            if plane.landings - landed_before < 2:
                faults.append(f"{name}: plane {ident} landed {plane.landings - landed_before} times this month")
        rolls = {station: runways[0][1] for station, runways in log.runways.items() if runways}
        for ident, plane in log.planes.items():
            if plane.phase not in ("fly", "approach") or plane.aim == "none" or plane.target != STRAIGHT_STATION:
                continue
            if plane.aim.split()[1] != rolls[plane.target]:
                faults.append(f"{name}: plane {ident} aims {plane.aim} at station {plane.target}, whose runway rolls {rolls[plane.target]}")
    if len(months) <= TURN_MONTH:
        faults.append(f"only {len(months)} month logs, the wind turns after month {TURN_MONTH}")
        return
    before_turn, after_turn = months[TURN_MONTH - 1], months[TURN_MONTH]
    if before_turn.wind != "sw" or after_turn.wind != "ne":
        faults.append(f"wind from {before_turn.wind} in m{TURN_MONTH} and {after_turn.wind} after the turn, not sw then ne")
    for station, runways in before_turn.runways.items():
        rolled = after_turn.runways.get(station, [])
        for (text, roll), (_, new_roll) in zip(runways, rolled):
            if roll == new_roll:
                faults.append(f"runway {text} at station {station} rolls {roll} before and after the turn")
    print(f"wind turn: {sorted(before_turn.runways.items())} to {sorted(after_turn.runways.items())}")


def check_hangar(faults: list[str], work: Path) -> None:
    """Case 5, first half: the plane sent to its hangar while it taxis gets there, with holds clean."""
    depot = read_log(work / "depot.txt")
    hangar = read_log(work / "hangar.txt")
    if ("depot", "ok") not in [(action, outcome) for action, outcome, _ in depot.results]:
        faults.append(f"depot.txt: the depot order gave {depot.results}")
    sent = [ident for ident, plane in depot.planes.items() if plane.order == "depot"]
    in_hangar = [ident for ident, plane in hangar.planes.items() if plane.phase == "hangar"]
    if not sent or not set(sent) & set(in_hangar):
        faults.append(f"the plane sent to its hangar ({sent}) never got there ({in_hangar})")
    check_holds(faults, "hangar.txt", hangar)
    check_holds(faults, "hangar_after.txt", read_log(work / "hangar_after.txt"))
    print(f"hangar: sent {sent}, in the hangar {in_hangar}")


def check_refusal(faults: list[str], work: Path) -> None:
    """Case 5, second half: a runway under a plane rolling out cannot go, and the airport keeps it."""
    refuse = read_log(work / "refuse.txt")
    removals = [(outcome, text) for action, outcome, text in refuse.results if action == "remove"]
    if len(removals) != 1 or removals[0][0] != "error" or "in the way" not in removals[0][1].lower():
        faults.append(f"refuse.txt: removing the runway under a rolling plane gave {removals}")
    check_holds(faults, "refuse.txt", refuse)
    after = read_log(work / "refuse_after.txt")
    check_holds(faults, "refuse_after.txt", after)
    if not any(f"runways 1 {DIAGONAL_RUNWAY}" in line for line in after.lines):
        faults.append(f"refuse_after.txt: station {DIAGONAL_STATION} lost its runway {DIAGONAL_RUNWAY}")
    print(f"refusal: {removals}")


def check_crash(faults: list[str], work: Path) -> int | None:
    """Case 6: the plane crashed on its rollout goes, its holds go with it, the others fly on (check_months)."""
    crash = read_log(work / "crash.txt")
    crashed = [int(line.group(1)) for text in crash.lines if (line := CRASHED.match(text))]
    if len(crashed) != 1:
        faults.append(f"crash.txt: crashed {crashed}, not one plane")
        return None
    check_holds(faults, "crash.txt", crash)
    after = read_log(work / "crash_after.txt")
    check_holds(faults, "crash_after.txt", after)
    if crashed[0] in after.planes:
        faults.append(f"crash_after.txt: crashed plane {crashed[0]} is still there")
    print(f"crash: plane {crashed[0]}")
    return crashed[0]


def check_reload(faults: list[str], work: Path, last: Log) -> None:
    """Case 7: the end save loads to the end month's holds and plane count."""
    reload = read_log(work / "reload.txt")
    if reload.holds != last.holds:
        faults.append(f"reload: holds {reload.holds} against the end month's {last.holds}")
    if reload.count != last.count:
        faults.append(f"reload: {reload.count} planes against the end month's {last.count}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path, help="the run to check")
    parser.add_argument("--months", type=int, required=True)
    parser.add_argument("--exit", type=int, default=0, help="the game's exit status")
    parser.add_argument("--reload-exit", type=int, default=0, help="the reloading game's exit status")
    args = parser.parse_args()
    work: Path = args.work
    faults: list[str] = []
    if args.exit != 0:
        faults.append(f"game exit {args.exit}")
    if args.reload_exit != 0:
        faults.append(f"reload exit {args.reload_exit}")
    for name in ("run.log", "reload.log"):
        path = work / name
        text = path.read_text(errors="replace") if path.is_file() else ""
        faults += [f"{name}: {match.group(0)}" for match in FAULT.finditer(text)]
    if not (work / "save" / "planes.sav").is_file():
        faults.append("no end save: the game stopped early")
    for path in sorted(work.glob("*.txt")):
        if path.name == "refuse.txt":
            continue
        faults += [f"{path.name}: {line}" for line in path.read_text(errors="replace").splitlines() if RESULT.match(line) and ",error," in line]
    check_setup(faults, read_log(work / "setup.txt"))
    check_hangar(faults, work)
    check_refusal(faults, work)
    crashed = check_crash(faults, work)
    months = [read_log(work / f"m{month}.txt") for month in range(1, args.months + 1)]
    check_months(faults, months, crashed)
    check_reload(faults, work, months[-1])
    landings = ", ".join(f"{ident} {plane.landings}" for ident, plane in sorted(months[-1].planes.items()))
    print(f"landings at the end: {landings}")
    for fault in faults:
        print(fault)
    print(f"{'FAIL' if faults else 'ok'} planes: {args.months} months, {len(faults)} faults")
    sys.exit(1 if faults else 0)


if __name__ == "__main__":
    main()
