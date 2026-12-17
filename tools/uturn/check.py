# /// script
# requires-python = ">=3.12"
# ///
"""Judges a TurnTest run: where each scenario's vehicles turned, its trip times and stuck vehicles.

Usage: uv run check.py <work dir> [before work dir]. With a second run, from a build before turns at stops, it prints
both runs' median trip ticks side by side and judges only the first.
"""

import re
import statistics
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

# Where a scenario's vehicles can turn: its stops and waypoints in their orders, the tiles past a tram stop a tram
# swings through, a dead end and a depot. None means turns are not judged, only that nothing gets stuck.
ALLOWED_TURNS: dict[str, set[str] | None] = {
	"turn": {"A", "B"},
	"straight": set(),
	"full": {"A", "B"},
	"artic": {"A", "B"},
	"queue": {"A", "B"},
	"oneway": set(),
	"waypoint": {"W", "B"},
	"bay": {"A", "B"},
	"skip": None,
	"tram": {"past_A", "past_B"},
	"tramcurve": {"leg_end", "past_B"},
	"longstop": {"A1", "A2", "B1", "B2"},
}
# Scenarios that must turn at each of these.
REQUIRED_TURNS = {
	"turn": {"A", "B"},
	"artic": {"A", "B"},
	"queue": {"A", "B"},
	"waypoint": {"W", "B"},
	"tram": {"past_A", "past_B"},
	"tramcurve": {"leg_end"},
	"longstop": {"A2", "B1"},
}
# A turning bus waits behind the stopped one until the blocked counter lets it through.
STUCK_ALLOWED = {"full"}
LINE = re.compile(r"TURNTEST (\w+) (.*)$")


@dataclass
class Run:
	turns: dict[str, Counter[str]] = field(default_factory=lambda: defaultdict(Counter))
	trips: dict[str, dict[str, list[int]]] = field(default_factory=lambda: defaultdict(lambda: defaultdict(list)))
	stuck: list[str] = field(default_factory=list)
	fails: list[str] = field(default_factory=list)
	counters: str = ""


def read_run(work: Path) -> Run:
	run = Run()
	for line in (work / "run.log").read_text(errors="replace").splitlines():
		match = LINE.search(line)
		if match is None:
			continue
		kind, rest = match.groups()
		words = rest.split()
		if kind == "rev":
			run.turns[words[0]][words[2]] += 1
		elif kind == "trip":
			run.trips[words[0]][f"{words[2]}>{words[3]}"].append(int(words[4]))
		elif kind == "stuck":
			run.stuck.append(rest)
		elif kind == "fail":
			run.fails.append(rest)
	logs = sorted(work.glob("m*.txt"), key=lambda p: int(p.stem[1:]))
	for log in logs:
		for line in log.read_text(errors="replace").splitlines():
			if line.startswith("uturns,"):
				run.counters = line
	return run


def median(values: list[int]) -> str:
	return f"{statistics.median(values):.0f}" if values else "-"


def main() -> int:
	work = Path(sys.argv[1])
	before = read_run(Path(sys.argv[2])) if len(sys.argv) > 2 else None
	run = read_run(work)
	problems: list[str] = [f"build failed: {fail}" for fail in run.fails]

	for scenario, allowed in ALLOWED_TURNS.items():
		turns = run.turns.get(scenario, Counter())
		where = " ".join(f"{tile}:{count}" for tile, count in sorted(turns.items())) or "none"
		trips = run.trips.get(scenario, {})
		pairs = sorted(set(trips) | (set(before.trips.get(scenario, {})) if before else set()))
		times = []
		for pair in pairs:
			if before is not None:
				times.append(f"{pair} {median(before.trips[scenario][pair])}>{median(trips.get(pair, []))}")
			else:
				times.append(f"{pair} {median(trips.get(pair, []))} ({len(trips.get(pair, []))})")
		print(f"{scenario:10} turns {where:40} trips {'  '.join(times)}")
		if allowed is not None:
			for tile in turns:
				if tile not in allowed and not tile.startswith("depot"):
					problems.append(f"{scenario}: turned at {tile}")
		for tile in REQUIRED_TURNS.get(scenario, set()) - set(turns):
			problems.append(f"{scenario}: never turned at {tile}")
		if not trips and scenario != "skip":
			problems.append(f"{scenario}: no trip finished")
	for stuck in run.stuck:
		if stuck.split()[0] not in STUCK_ALLOWED:
			problems.append(f"stuck: {stuck}")
	print(run.counters or "no peeps_uturns line")
	if not run.counters:
		problems.append("no month log, the game stopped early")

	for problem in problems:
		print(f"FAIL {problem}")
	if not problems:
		print("ok")
	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main())
