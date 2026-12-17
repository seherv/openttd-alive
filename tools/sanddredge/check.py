"""Checks a sand dredging run (run.sh): each sand bank's jobs, turnout and output, and the glass works' sand.

The bank the dredger works reaches full turnout and output, with its jobs one dredger's crew. The bank with no dredger
stays at the contractor floor with no turnout. No bank hires a commuter, the glass works makes glass from the sand, and
the end save loads with the same crews. Exits 1 on any miss.
"""

import argparse
from pathlib import Path
import re
import sys

from fishcrews.check import FLOOR, HOMES, OUTPUT_ONE, month_crews

BANK = re.compile(r"SANDDREDGE industry (none|one) (\d+) \S+")
MARKET = re.compile(r"SANDDREDGE market \S+ station \d+ sand (\d+)")
DREDGER = re.compile(r"SANDDREDGE dredger one \d+ capacity (\d+)")
GLASS = re.compile(r"SANDDREDGE glass month (\d+) made (\d+)")
FAULT = re.compile(r"SANDDREDGE fail .*")
# A Zeeland Hopper Dredger's crew: 2 plus 2 for its 2,000 t.
JOBS = 4
CAPACITY = 2_000
# The month files from which the dredger worked its bank for a whole month.
SETTLED_FROM = 3


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", type=Path, help="the work dir run.sh played in")
    args = parser.parse_args()
    log = (args.run / "run.log").read_text(errors="replace")
    faults = [match[0] for match in FAULT.finditer(log)]
    if "SANDDREDGE built" not in log:
        faults.append("the AI never finished building")
    banks = {match[1]: int(match[2]) for match in BANK.finditer(log)}
    market = MARKET.search(log)
    if market is None or int(market[1]) < 8:
        faults.append("the dredger's drop dock takes no sand")
    dredger = DREDGER.search(log)
    if dredger is None or int(dredger[1]) != CAPACITY:
        faults.append(f"the dredger carries {dredger[1] if dredger else 'nothing'}, not {CAPACITY} t")
    months = sorted(args.run.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
    if set(banks) != {"none", "one"} or not months:
        faults.append(f"banks {banks}, {len(months)} months logged")
        print("\n".join(faults))
        return 1
    for path in months:
        month = int(path.stem[1:])
        crews = month_crews(path)
        homes = HOMES.search(path.read_text(errors="replace"))
        if homes is None or int(homes[1]):
            faults.append(f"m{month}: peeps_check failed or found crews off")
        for name, industry in banks.items():
            crew = crews.get(industry)
            if crew is None:
                faults.append(f"m{month}: no crew line for bank {name}")
                continue
            print(f"m{month} {name:4}  turnout {crew.turnout}/{crew.jobs}  contractors {crew.contractors}  output {crew.output}  "
                  f"produced {crew.produced}")
            if crew.held:
                faults.append(f"m{month}: bank {name} holds {crew.held} commuters")
            if crew.jobs != JOBS:
                faults.append(f"m{month}: bank {name} has {crew.jobs} jobs, not {JOBS}")
            if month < SETTLED_FROM:
                continue
            if name == "none" and (crew.turnout or crew.output != FLOOR):
                faults.append(f"m{month}: bank none turnout {crew.turnout}, output {crew.output}, not 0 and the floor {FLOOR}")
            if name == "one" and (crew.turnout != crew.jobs or crew.output != OUTPUT_ONE):
                faults.append(f"m{month}: bank one turnout {crew.turnout}, output {crew.output}, not full")
    glass = [int(match[2]) for match in GLASS.finditer(log)]
    print(f"glass made by month: {glass}")
    if not any(glass):
        faults.append("the glass works never made glass, so no sand reached it")
    reload = args.run / "reload.txt"
    if not reload.exists():
        faults.append("the end save never loaded again (reload.txt)")
    else:
        homes = HOMES.search(reload.read_text(errors="replace"))
        if homes is None or int(homes[1]):
            faults.append("reload: peeps_check failed or found crews off")
        if month_crews(reload) != month_crews(months[-1]):
            faults.append(f"reload: the crews differ from {months[-1].name}, logged as it saved")
    if faults:
        print("\n".join(faults))
        return 1
    print("sanddredge: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
