"""Checks a barges run (barges.sh): each barge refits to its cargos, sails up the 3.5 m inlet and loads as the depth lets it.

Prints one line a barge and FAIL lines, and exits 1 on any failure. Run as `python3 barges_check.py <work dir>`.
"""

import argparse
import re
import sys
from pathlib import Path

# The inlet up from the sea, at 3.5 m (barges.sh). Its dock stands at y 138.
INLET = (40, 45, 125, 150)
# Each barge's most aboard at the sea quay: capacity where its loaded draft fits 3.5 m of water, else its load at a 3.5 m
# need (ShipLoadAtNeed), the 0.5 m keel and its empty draft off, over the rise from empty to loaded (shipset DRAFTS).
LOADS = {"barge_europa": 128, "barge_big": 190 * 15 // 20, "barge_tank": 184 * 15 // 20, "barge_box": 1_550 * 14 // 20}
# The cargos each barge must refit to, from shipset/tools/ships.py HULLS.
REFITS = {
	"barge_europa": {"COAL", "IORE", "SAND", "GRAI", "BEAN", "SLOP", "STEL", "WOOD"},
	"barge_big": {"COAL", "IORE", "SAND", "GRAI", "BEAN", "SLOP", "STEL", "WOOD"},
	"barge_tank": {"OIL_", "PETR", "CHEM", "RUBR"},
	"barge_box": {"GOOD", "CLTH", "FURN", "TEXT", "WOOL", "FICR", "PLAS"},
}


def inside(rect: tuple[int, int, int, int], x: int, y: int) -> bool:
	return rect[0] <= x <= rect[1] and rect[2] <= y <= rect[3]


def main() -> int:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("work", type=Path)
	args = parser.parse_args()
	log = (args.work / "run.log").read_text(errors="replace")
	fails = [line for line in log.splitlines() if "SHIPDEPTH fail" in line]
	for month in sorted(args.work.glob("m*.txt")):
		fails += [f"{month.name}: {line}" for line in month.read_text(errors="replace").splitlines() if "mismatch" in line.lower()]
	for name, most_wanted in LOADS.items():
		refitted = {m[1] for m in re.finditer(rf"SHIPDEPTH refit {name} (\w+) \d+", log)}
		refused = [m[1] for m in re.finditer(rf"SHIPDEPTH refit {name} (\w+) fail", log)]
		loads = [int(m[1]) for m in re.finditer(rf"SHIPDEPTH load {name} \d+ (\d+)/\d+", log)]
		path = [(int(m[1]), int(m[2])) for m in re.finditer(rf"SHIPDEPTH at {name} \d+ (\d+),(\d+)", log)]
		up_inlet = sum(1 for x, y in path if inside(INLET, x, y))
		most = max(loads, default=0)
		print(f"{name}: refits {' '.join(sorted(refitted))}, most aboard {most} of {most_wanted} wanted, {up_inlet} tiles up the inlet")
		if missing := REFITS[name] - refitted:
			fails.append(f"{name} never refitted to {' '.join(sorted(missing))}")
		if refused:
			fails.append(f"{name} refused a refit to {' '.join(refused)}")
		if most != most_wanted:
			fails.append(f"{name} loaded {most} at most, not {most_wanted}")
		if up_inlet == 0:
			fails.append(f"{name} never sailed up the inlet")
	for fail in fails:
		print(f"FAIL {fail}")
	return 1 if fails else 0


if __name__ == "__main__":
	sys.exit(main())
