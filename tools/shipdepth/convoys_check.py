"""Checks a convoys run (convoys.sh): each hold loads and unloads its own cargo, drafts follow the load, the convoys moor
only on 3-tile quays, a loaded convoy refits one hold in its depot and sells whole, autoreplace swaps every hold, the
test set's 1-hold and hovercraft badges, and the reload of the month 3 save.

Prints one line a check and FAIL lines, and exits 1 on any failure. Run as `python3 convoys_check.py <work dir>`.
"""

import argparse
import math
import re
import sys
from fractions import Fraction
from pathlib import Path

# Unit numbers by build order (main.nut CONVOY_ROUTES).
UNITS = {"convoy_2": 1, "convoy_4": 2, "convoy_depot": 3, "convoy_swap": 4, "hovercraft": 5, "europa_one": 6}
# The holds each one has when built, as the test set gives them (convoy_set.py).
HOLDS = {"convoy_2": 2, "convoy_4": 4, "convoy_depot": 2, "convoy_swap": 2, "hovercraft": 3, "europa_one": 1}
CONVOYS = ("convoy_2", "convoy_4", "convoy_depot", "convoy_swap")
# A convoy's drafts in decimetres (shipset DRAFTS), the water under its keel and the step needs round up to.
DRAFT_EMPTY, DRAFT_LOADED, KEEL, STEP = 18, 35, 5, 5
CONVOY_LENGTH = 3
MOUTH_STATION = 0

SHIP = re.compile(r"shipdepth,ship,(\d+),draft [^,]*,need ([\d.]+) m,cap [^,]*,load (\d+)/(\d+),.*,holds((?: \S+ \d+/\d+)+)")


def ships(text: str) -> list[tuple[int, float, int, int, list[tuple[str, int, int]]]]:
    """Every ship line of a listing: unit, need, load, capacity and each hold's label, cargo and room."""
    found = []
    for m in SHIP.finditer(text):
        holds = [(label, int(a), int(b)) for label, a, b in re.findall(r"(\S+) (\d+)/(\d+)", m[5])]
        found.append((int(m[1]), float(m[2]), int(m[3]), int(m[4]), holds))
    return found


def need_of(holds: list[tuple[str, int, int]]) -> float:
    """The water in metres a convoy needs for its holds' cargo. Every lighter holds the same tonnes, in whole units or
    tenths, so the load is the mean of each hold's fill, not the sum of its units."""
    fill = sum((Fraction(stored, room) for _, stored, room in holds), Fraction(0)) / len(holds)
    draft = DRAFT_EMPTY + (DRAFT_LOADED - DRAFT_EMPTY) * fill
    return math.ceil((draft + KEEL) / STEP) * STEP / 10


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    work = args.work
    log = (work / "run.log").read_text(errors="replace")
    months = sorted(work.glob("m*.txt"), key=lambda p: int(p.stem[1:]))
    text = {p.stem: p.read_text(errors="replace") for p in [*months, *work.glob("r*.txt"), *work.glob("quays.txt")]}
    fails = [line for line in log.splitlines() if "SHIPDEPTH fail" in line]
    fails += [f"{name}: {line}" for name, body in text.items() for line in body.splitlines() if "mismatch" in line.lower()]
    fails += [f"inconsistency report {p.name}" for p in work.glob("inconsistency-*.log")]
    if len(months) < 6:
        fails.append(f"only {len(months)} months logged")

    quays = text.get("quays", "")
    print(f"quays and refit: {re.findall(r'quay,quay,(\w+)', quays)} {re.findall(r'shipdepth,refit,0,hold 2,GRAI,(\w+)', quays)}")
    if quays.count("quay,quay,ok") != 4 or "shipdepth,refit,0,hold 2,GRAI,ok" not in quays:
        fails.append("the quays or convoy_2's grain refit failed")

    listings = [line for name, body in text.items() if name.startswith("m") for line in ships(body)]
    for name in CONVOYS[:2]:
        rows = [row for row in listings if row[0] == UNITS[name]]
        full = [row for row in rows if row[2] == row[3] > 0]
        empty = [row for row in rows if row[2] == 0]
        labels = {label for row in rows for label, _, _ in row[4]}
        print(f"{name}: holds {labels}, {len(full)} listings full, {len(empty)} empty")
        if not full or not all(stored == room for row in full for _, stored, room in row[4]):
            fails.append(f"{name} never listed every hold full")
        want = {"COAL", "GRAI"} if name == "convoy_2" else {"IORE"}
        if labels != want:
            fails.append(f"{name} holds {labels}, not {want}")
    mixed = []
    for unit, need, load, capacity, holds in listings:
        if unit not in (UNITS[n] for n in CONVOYS) or capacity == 0:
            continue
        if len({room for _, _, room in holds}) > 1 and 0 < load < capacity:
            mixed.append((need, holds))
        if need != need_of(holds):
            fails.append(f"unit {unit} needs {need} m with holds {holds}, not {need_of(holds)}")
    print(f"needs by hold mass, part full with mixed units: {mixed[:2]}")
    if not mixed:
        fails.append("no listing caught convoy_2 part full with coal and grain, so the need by mass went unchecked")
    for name in CONVOYS[:2]:
        loads = [int(a) for a in re.findall(rf"SHIPDEPTH load {name} \d+ (\d+)/\d+", log)]
        top = max(loads, default=0)
        unloaded = top > 0 and 0 in loads[loads.index(top):]
        print(f"{name}: most aboard {top}, unloaded after {unloaded}")
        if not unloaded:
            fails.append(f"{name} never unloaded at the inland quay")

    claims = re.findall(r"\[berth\] claim ship \d+ station (\d+) .* len (\d+) side \d+ shiplen (\d+)", log)
    convoy_claims = [(int(st), int(length)) for st, length, ship_len in claims if int(ship_len) == CONVOY_LENGTH]
    short = [c for c in convoy_claims if c[1] < CONVOY_LENGTH]
    print(f"convoy berth claims {len(convoy_claims)}, at the mouth {sum(1 for st, _ in convoy_claims if st == MOUTH_STATION)}, on short quays {len(short)}")
    if short or not any(st == MOUTH_STATION for st, _ in convoy_claims):
        fails.append(f"a convoy moored on a 2-tile quay or never at the mouth: {short}")

    depot = re.findall(r"SHIPDEPTH (depot|sold) convoy_depot \d+ (.*)", log)
    print(f"convoy_depot: {depot}")
    if [d[1] for d in depot] != ["sent with 368", "stopped with 368", "refitted with 184 COAL and 184 SAND room", "true"]:
        fails.append("convoy_depot did not go to its depot loaded, refit one hold keeping the other's coal, and sell")
    swap = re.search(r"SHIPDEPTH swap 8 now \d+ (.*) capacity (\d+)", log)
    print(f"convoy_swap: {swap[0] if swap else 'not replaced'}")
    if swap is None or swap[1] != "Ruhrort Push Convoy, 4 Lighters" or swap[2] != "736":
        fails.append("convoy_swap was not autoreplaced by a whole 4-lighter")
    parts = re.findall(r"shipdepth,parts,(\d+) ship vehicles,(\d+) holds", "".join(text.values()))
    print(f"ship vehicles and holds by listing: {sorted(set(parts))}")
    if not parts or any(a != b for a, b in parts):
        fails.append("a ship vehicle is left over or missing a hold")
    for name in ("hovercraft", "europa_one"):
        rows = [row for row in listings if row[0] == UNITS[name]]
        if not rows or any(len(row[4]) != HOLDS[name] for row in rows):
            fails.append(f"{name} has not {HOLDS[name]} holds")
    print(f"badges: hovercraft holds {[len(r[4]) for r in listings if r[0] == UNITS['hovercraft']][:1]}, europa_one {[len(r[4]) for r in listings if r[0] == UNITS['europa_one']][:1]}")

    saved = sorted(ships(text.get("m3", "")))
    loaded = sorted(ships(text.get("r0", "")))
    print(f"reload: {len(loaded)} ships, holds as saved {saved == loaded}, a month on {'r1' in text}")
    if not saved or saved != loaded or "r1" not in text:
        fails.append("the reload did not bring back every hold as saved, or stopped")

    for fail in fails:
        print(f"FAIL {fail}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
