"""Checks a shipdepth run (run.sh): which way each ship sailed over the carved depths and which got lost.

Prints one line a ship and FAIL lines, and exits 1 on any failure. Run as `python3 check.py <work dir>`.
"""

import argparse
import re
import sys
from pathlib import Path

BANK = (76, 84, 18, 60)
SHOAL = (36, 50, 116, 155)
# Ships that must sail the depth they need, and ships that must end lost.
SAILS = {"bank_ferry", "bank_deep", "shoal_ferry", "load_deep", "cap_deep", "cap_depot", "cap_refit", "cap_cond", "cap_pass",
         "cap_buoy", "cap_edit", "cap_milk", "cap_over", "cap_kept", "lock_ferry"}
LOST = {"shoal_deep", "buoy_deep", "canal_deep", "lost_deep", "lock_deep"}
# The deepest load cap each ship shows in a month, in metres: the water on the way out of its quay, none where nothing
# caps it. A stop with no loading clears it, so a ship that has sailed on and unloaded shows none.
CAPS = {"load_deep": "5.0", "cap_deep": "7.0", "cap_depot": "7.0", "cap_refit": "7.0", "cap_cond": "7.0", "cap_pass": "7.0",
        "cap_buoy": "6.0", "cap_edit": "7.0", "cap_milk": "7.0", "cap_over": "7.0", "cap_kept": "7.0", "lost_deep": "0.0"}
# Capped ships must sail this far west of their quay, the depot ship to its depot at x 104. All but cap_over and
# cap_kept, which fill before their cap comes, leave part full. cap_edit unloads all at the 9 m quay, then waits for its
# next full load at the depot at x 104.
SAIL_WEST = {"load_deep": 110, "cap_deep": 100, "cap_depot": 110, "cap_refit": 100, "cap_cond": 100, "cap_pass": 100,
             "cap_buoy": 100, "cap_edit": 105, "cap_milk": 100, "cap_over": 100, "cap_kept": 100}
# The 9 m quay's water, which the ships from the 20 m quay must reach with a load capped to its 7 m ring.
CAP_QUAY = (135, 141, 62, 84)
# Ships put over their cap at a stop by an order edit, which must leave the excess waiting there.
OVER = {"cap_over", "cap_kept"}
# The 6 m pocket around the buoy (run.sh).
POCKET = (100, 112, 100, 112)
# The lock's upper end and the canal lie east of the sea's shore at x 140.
CANAL_X = 142


def inside(rect: tuple[int, int, int, int], x: int, y: int) -> bool:
    return rect[0] <= x <= rect[1] and rect[2] <= y <= rect[3]


def over_fails(log: str, name: str) -> list[str]:
    """A ship put over its cap at a stop must leave the wood past it there, which then waits at that stop."""
    over = re.search(rf"SHIPDEPTH over {name} \d+ load (\d+) waiting (\d+)", log)
    left = re.search(rf"SHIPDEPTH left {name} \d+ load (\d+) waiting (\d+)", log)
    if over is None or left is None:
        return [f"{name} never had the 9 m quay put in nearly full and left"]
    load_over, waiting_over = int(over[1]), int(over[2])
    load_left, waiting_left = int(left[1]), int(left[2])
    print(f"{name}: {load_over} aboard and {waiting_over} waiting at the edit, {load_left} and {waiting_left} as it left")
    if load_left >= load_over:
        return [f"{name} left with {load_left}, not less than the {load_over} it had at the edit"]
    # The station rating may trim a little of what waits.
    if waiting_left - waiting_over < (load_over - load_left) * 9 // 10:
        return [f"{name} left {load_over - load_left} but its stop gained only {waiting_left - waiting_over}"]
    return []


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    log = (args.work / "run.log").read_text(errors="replace")
    units: dict[str, str] = {}
    tiles: dict[str, list[tuple[int, int]]] = {}
    for match in re.finditer(r"SHIPDEPTH ship (\w+) \d+ unit (\d+)", log):
        units[match[2]] = match[1]
        tiles.setdefault(match[1], [])
    for match in re.finditer(r"SHIPDEPTH at (\w+) \d+ (\d+),(\d+)", log):
        tiles.setdefault(match[1], []).append((int(match[2]), int(match[3])))
    months = sorted(args.work.glob("m*.txt"), key=lambda p: int(p.stem[1:]))
    last = months[-1].read_text(errors="replace") if months else ""
    lost: dict[str, str] = {}
    caps: dict[str, str] = {}
    for match in re.finditer(r"shipdepth,ship,(\d+),.*,lost (yes|no),", last):
        if match[1] in units:
            lost[units[match[1]]] = match[2]
    for month in months:
        for match in re.finditer(r"shipdepth,ship,(\d+),[^,]*,[^,]*,cap ([\d.]+) m,", month.read_text(errors="replace")):
            if match[1] in units and float(match[2]) >= float(caps.get(units[match[1]], "0")):
                caps[units[match[1]]] = match[2]
    loads: dict[str, list[tuple[int, int]]] = {}
    labels: dict[str, set[str]] = {}
    for match in re.finditer(r"SHIPDEPTH load (\w+) \d+ (\d+)/(\d+) (\w+)", log):
        loads.setdefault(match[1], []).append((int(match[2]), int(match[3])))
        labels.setdefault(match[1], set()).add(match[4])
    fails = [line for line in log.splitlines() if "SHIPDEPTH fail" in line]
    for month in months:
        fails += [f"{month.name}: {line}" for line in month.read_text(errors="replace").splitlines() if "mismatch" in line.lower()]
    for name in sorted(tiles):
        path = tiles[name]
        on_bank = sum(1 for x, y in path if inside(BANK, x, y))
        far_x = max((x for x, _ in path), default=0)
        west_x = min((x for x, _ in path), default=0)
        most = max((load for load, _ in loads.get(name, [])), default=0)
        capacity = max((cap for _, cap in loads.get(name, [])), default=0)
        print(f"{name}: {len(path)} tiles, {on_bank} on the bank, x {west_x} to {far_x}, most aboard {most}/{capacity}, "
            f"cap {caps.get(name, '?')} m, lost {lost.get(name, '?')}")
        if name in CAPS and caps.get(name) != CAPS[name]:
            fails.append(f"{name} capped at {caps.get(name)} m at most, not {CAPS[name]} m")
        if name in SAIL_WEST and name not in OVER and not 0 < most < capacity:
            fails.append(f"{name} loaded {most} of {capacity}, not part full")
        if name in SAIL_WEST and west_x > SAIL_WEST[name]:
            fails.append(f"{name} never sailed west of x {SAIL_WEST[name]}")
        if name == "cap_refit" and "STEL" not in labels.get(name, set()):
            fails.append("cap_refit never carried steel after its refit")
        if name in {"cap_pass", "cap_edit", "cap_milk", *OVER} and not any(inside(CAP_QUAY, x, y) for x, y in path):
            fails.append(f"{name} never reached the 9 m quay")
        if name == "cap_buoy" and not any(inside(POCKET, x, y) for x, y in path):
            fails.append("cap_buoy never sailed into the buoy's pocket")
        if name == "cap_edit" and "SHIPDEPTH edit cap_edit" not in log:
            fails.append("cap_edit never had its order put in while loading")
        if name in OVER:
            fails += over_fails(log, name)
        if name == "lock_ferry" and far_x < CANAL_X:
            fails.append("lock_ferry never climbed the lock")
        if name == "lock_deep" and far_x >= CANAL_X:
            fails.append("lock_deep sailed up into the 4 m canal")
        if name == "bank_ferry" and on_bank == 0:
            fails.append("bank_ferry never crossed the bank")
        if name == "bank_deep" and on_bank > 0:
            fails.append("bank_deep sailed onto the bank")
        if name == "bank_deep" and far_x < 130:
            fails.append("bank_deep never reached the east dock")
        if name in SAILS and lost.get(name) != "no":
            fails.append(f"{name} is lost")
        if name in LOST and lost.get(name) != "yes":
            fails.append(f"{name} is not lost")
        if name in {"shoal_deep", "buoy_deep", "canal_deep", "cap_cond"} and any(inside(SHOAL, x, y) or inside(BANK, x, y) for x, y in path):
            fails.append(f"{name} sailed into water too shallow for it")
    for fail in fails:
        print(f"FAIL {fail}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
