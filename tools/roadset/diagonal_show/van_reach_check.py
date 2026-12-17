"""Checks van_reach.sh's month logs: each van skips the stops it cannot reach, halts at those it can and ends its round.

Usage: van_reach_check.py <m1.txt> <m2.txt> <X> <Y>, the scene's left column and top row.
"""

import re
import sys
from pathlib import Path

Tile = tuple[int, int]


def main() -> int:
	m1, m2 = Path(sys.argv[1]), Path(sys.argv[2])
	x, y = int(sys.argv[3]), int(sys.argv[4])
	u, o, r, n, b = x + 10, x + 30, x + 42, x + 52, x + 62
	# Each case by its van's first stop: the stops it must halt at, the stops it must skip, and how its round ends.
	cases: dict[str, dict[Tile, tuple[set[Tile], set[Tile], set[str]]]] = {
		"m1.txt": {
			(u, y + 3): ({(u, y + 3)}, {(u + 3, y + 5)}, {"depot"}),
			(o + 3, y + 8): ({(o + 3, y + 8)}, set(), {"nopath"}),
			(r, y + 6): (set(), {(r, y + 6)}, {"depot"}),
			(n + 2, y + 2): (set(), {(n + 2, y + 2), (n + 2, y + 5)}, {"depot"}),
			(b, y + 9): ({(b, y + 9)}, set(), {"depot"}),
		},
		"m2.txt": {
			(r, y + 6): ({(r, y + 6)}, set(), {"depot"}),
			(250, y - 15): (set(), {(250, y - 15)}, {"vanished"}),
			(243, 207): (set(), {(243, 207)}, {"depot"}),
		},
	}
	failures: list[str] = []
	for log in (m1, m2):
		# A vehicle index comes back for the next van once one is deleted, so each van's life is its own record.
		lives: list[dict] = []
		current: dict[int, dict] = {}

		def life(van: int) -> dict:
			if van not in current:
				current[van] = {"stops": {}, "halted": set(), "skipped": set(), "end": None}
				lives.append(current[van])
			return current[van]

		for line in log.read_text().splitlines():
			if m := re.fullmatch(r"vanstop,(\d+),(\d+),\d+,(\d+),(\d+),.*", line):
				life(int(m[1]))["stops"][int(m[2])] = (int(m[3]), int(m[4]))
			if m := re.fullmatch(r"vanround,\d+,out,(\d+),.*", line):
				current.pop(int(m[1]), None)
				life(int(m[1]))["stops"][1] = (243, 207)
			m = re.fullmatch(r"vantrace,\d+,(\d+),([\w ]+),stop (\d+),at .*", line)
			if not m:
				continue
			van, what, stop = int(m[1]), m[2], int(m[3])
			record = life(van)
			tile = record["stops"].get(stop)
			if what == "halt" and tile:
				record["halted"].add(tile)
			if what == "stuck":
				failures.append(f"{log.name}: van {van} drove until it gave up: {line}")
			if what == "nopath" and tile:
				record["skipped"].add(tile)
			if what in ("depot", "vanished", "stuck"):
				record["end"] = record["end"] or what
			# A van with no road to its end retires ("nopath") and is deleted on its next tick.
			if what == "deleted":
				record["end"] = record["end"] or record.get("last")
			record["last"] = what
			if what in ("deleted", "vanished"):
				current.pop(van, None)
		seen: set[Tile] = set()
		for record in lives:
			first = record["stops"].get(1)
			if first not in cases[log.name]:
				continue
			seen.add(first)
			halts, skips, end = cases[log.name][first]
			if not halts <= record["halted"]:
				failures.append(f"{log.name}: van from {first} never halted at {sorted(halts - record['halted'])}")
			if record["halted"] & skips:
				failures.append(f"{log.name}: van from {first} halted at a stop it cannot reach {sorted(record['halted'] & skips)}")
			if not skips <= record["skipped"]:
				failures.append(f"{log.name}: van from {first} never skipped {sorted(skips - record['skipped'])}")
			if record["end"] not in end:
				failures.append(f"{log.name}: van from {first} ended by {record['end']}, expected {sorted(end)}")
		for first in cases[log.name].keys() - seen:
			failures.append(f"{log.name}: no van from {first}")
	text = m2.read_text()
	for check in ("Peep ledger ok", "Peep homes ok"):
		if check not in text:
			failures.append(f"m2.txt: no '{check}'")
	if not re.search(r"^vanrounds,.*,walked on [1-9]", text, re.MULTILINE):
		failures.append("m2.txt: the town round's driver never walked on")
	for failure in failures:
		print(failure)
	print(f"van_reach: {len(failures)} failures")
	return 1 if failures else 0


if __name__ == "__main__":
	sys.exit(main())
