"""Checks vans.sh's month logs: pick-ups and boarding beside homes on pieces, halts at a piece's middle, turns only on
two-way road, rounds on time.

Usage: vans_check.py <m1.txt> <m2.txt> <A> <B> <C> <D> <Y> <F>, the block columns and top row vans.sh laid them at.
"""

import re
import sys
from collections import defaultdict
from pathlib import Path

Tile = tuple[int, int]


def upper_run(x0: int, y0: int, steps: int) -> list[Tile]:
	"""The tiles of an upper drag from (x0, y0) toward the south-west down the screen, `steps` stairs long."""
	return [tile for k in range(steps + 1) for tile in ((x0 - k, y0 + k), (x0 - k - 1, y0 + k))]


def lower_run(x0: int, y0: int, steps: int) -> list[Tile]:
	"""The tiles of a lower drag from (x0, y0), its other carriageway."""
	tiles = [tile for k in range(steps) for tile in ((x0 - k, y0 + k), (x0 - k, y0 + k + 1))]
	return tiles + [(x0 - steps, y0 + steps)]


def main() -> int:
	m1, m2 = Path(sys.argv[1]), Path(sys.argv[2])
	a, b, c, d, y, f = (int(arg) for arg in sys.argv[3:9])
	town = set(upper_run(244, 206, 1))
	lone = set(upper_run(a, y + 6, 3)) | set(upper_run(b, y + 6, 1)) | town | {(f, y + 6)}
	pair = set(upper_run(c, y + 6, 2)) | set(lower_run(c, y + 6, 2))
	one_way = set(upper_run(d, y + 6, 3))
	pieces = lone | pair | one_way
	failures: list[str] = []
	halts = turns = 0
	boarded: set[Tile] = set()
	arrivals: list[str] = []
	for log in (m1, m2):
		lines = log.read_text().splitlines()
		stops: dict[int, list[tuple[int, Tile]]] = defaultdict(list)
		for line in lines:
			if m := re.fullmatch(r"vanstop,(\d+),\d+,(\d+),(\d+),(\d+),.*", line):
				stops[int(m[1])].append((int(m[2]), (int(m[3]), int(m[4]))))
		halted: dict[int, set[Tile]] = defaultdict(set)
		last_halt: dict[int, Tile] = {}
		in_depot: set[int] = set()
		ended: set[int] = set()
		for line in lines:
			if line.startswith("vanpickup,"):
				fields = line.split(",")
				if "none" in fields or fields[5] != "beside yes" or (int(fields[3][3:]), int(fields[4])) not in pieces:
					failures.append(f"{log.name}: pick-up not on a piece beside home: {line}")
			if m := re.fullmatch(r"vantrace,\d+,(\d+),(\w+),stop \d+,at (\d+),(\d+),state (\d+),frame (\d+),halt frame (-?\d+)", line):
				van, what, tile = int(m[1]), m[2], (int(m[3]), int(m[4]))
				state, frame, halt_frame = int(m[5]), int(m[6]), int(m[7])
				if what == "depot":
					in_depot.add(van)
				if what == "nopath" or (what == "deleted" and van not in in_depot):
					failures.append(f"{log.name}: {line}")
				if what in ("vanished", "deleted"):
					ended.add(van)
				if what != "halt":
					continue
				halted[van].add(tile)
				last_halt[van] = tile
				halts += 1
				if frame != halt_frame or (tile in pieces and halt_frame <= 0):
					failures.append(f"{log.name}: halt off the middle: {line}")
				if tile in pieces and state & 7 in (0, 1):
					failures.append(f"{log.name}: straight trackdir on a piece: {line}")
			if m := re.fullmatch(r"vanboard,\d+,(\d+),peep \d+,.*", line):
				if int(m[1]) not in last_halt:
					failures.append(f"{log.name}: boarded before any halt: {line}")
					continue
				boarded.add(last_halt[int(m[1])])
			if m := re.fullmatch(r"vanarrive,.*,early (-?\d+) min,riders (\d+)", line):
				arrivals.append(line)
				if int(m[1]) < 0 or int(m[2]) == 0:
					failures.append(f"{log.name}: late or empty arrival: {line}")
			if m := re.fullmatch(r"vanturn,\d+,(\d+),at (\d+),(\d+)", line):
				tile = (int(m[2]), int(m[3]))
				if tile in pair or tile in one_way:
					failures.append(f"{log.name}: turned on a pair or one-way run: {line}")
				if tile in lone:
					turns += 1
		for van, van_stops in stops.items():
			if van not in ended:
				failures.append(f"{log.name}: van {van} never ended its round")
			for kind, tile in van_stops:
				if kind == 0 and tile not in halted[van]:
					failures.append(f"{log.name}: van {van} never halted at its pick-up {tile}")
		if not stops:
			failures.append(f"{log.name}: no vans")
	text = m2.read_text()
	for check in ("Peep ledger ok", "Peep homes ok"):
		if check not in text:
			failures.append(f"m2.txt: no '{check}'")
	if not boarded & town:
		failures.append("no driver boarded on the town's run")
	drivers = re.findall(r"^vandriver,\d+,home (\d+),(\d+),", text, re.MULTILINE)
	if drivers != [("243", "208")]:
		failures.append(f"town round drivers live at {drivers}, expected 243,208: the town layout or the driver choice changed")
	if not arrivals:
		failures.append("no round arrived")
	if turns == 0:
		failures.append("no van turned on a lone run")
	for failure in failures:
		print(failure)
	print(f"vans: {halts} halts, {turns} turns on lone runs, boarded on {sorted(boarded & pieces)}, {len(failures)} failures")
	for arrival in arrivals:
		print(arrival)
	return 1 if failures else 0


if __name__ == "__main__":
	sys.exit(main())
