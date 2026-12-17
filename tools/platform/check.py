"""Checks an offshore platform run (run.sh): each platform's jobs, crew, contractors, food and field, month by month.

The near platform, in reach of the crew dock's depot, gets its crew by crew boat and runs at full turnout with no
contractors while bread comes. Its crew changes during each month, and its food falls as they eat and rises with each
delivery. Once the bread stops, its food runs out, the crew goes home and contractors work it at a quarter, and once
bread comes again the crew comes back. The far platform, out of any crew boat's reach, stays at the contractor floor.
Both fields' output falls with no fuel, and the near one's rises while the fuel run.sh fills in lasts. The end save
loads with the same crews, boats and stocks. Exits 1 on any miss.
"""

import argparse
from pathlib import Path
import re
import sys

from fishcrews.check import FLOOR, HOMES, OUTPUT_ONE, month_crews

PLATFORM = re.compile(r"PLATFORM industry (near|far) (\d+) \S+")
FOOD = re.compile(r"PLATFORM food month (\d+) near (-?\d+) far (-?\d+)")
FAULT = re.compile(r"PLATFORM fail .*")
# peeps_platform: who is aboard, who boarded and left by crew boat since the platform opened, the food, the boats out
# and the type's jobs figure.
ABOARD = re.compile(r"platform,(\d+),aboard (\d+),boarded (\d+),left (\d+),food (\d+),boats (\d+),figure (\d+),hungry (yes|no),field (\d+),drilled (yes|no)")
# A small southern North Sea platform's crew (CREW_FIGURES), kept at any production rate.
FIGURE = 24
# The month files from which a crew boat staffed the near platform for a whole month. The AI builds the crew dock and
# depot during month 2, and the contractors leave days after the crew is aboard, so month 3, logged in m4, is the first.
SETTLED_FROM = 4
# run.sh fills the near platform's fuel (industry 13 on the scene's map) in this month, 14 days of drilling, and no
# fuel comes otherwise.
FUEL_MONTH = 6
NEAR_ID = 13
# run.sh brings bread in months 1 and 2 and again from this month, so the near platform runs out between and its crew
# must be back by the last month.
BREAD_AGAIN = 8


def field_faults(fields: dict[str, dict[int, tuple[int, bool]]], last: int) -> list[str]:
    """Each platform's field output falls with no fuel and the near one's recovers once its fuel comes."""
    faults = []
    print(f"fields: {fields}")
    for name, by_month in fields.items():
        dry = [by_month[month] for month in range(2, FUEL_MONTH) if month in by_month]
        if len(dry) < 3 or any(drilled for _, drilled in dry) or any(b[0] >= a[0] for a, b in zip(dry, dry[1:])):
            faults.append(f"{name}: field never fell month on month with no fuel: {dry}")
    far = fields["far"]
    if 1 in far and last in far and far[last][0] >= far[1][0]:
        faults.append(f"far field {far[1][0]} at m1, {far[last][0]} at m{last}, never fell")
    near = fields["near"]
    before = near.get(FUEL_MONTH)
    risen = [month for month, (field, drilled) in near.items() if month > FUEL_MONTH and drilled and before and field > before[0]]
    if not risen:
        faults.append(f"near field never rose after its fuel came in m{FUEL_MONTH}: {near}")
    return faults


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", type=Path, help="the work dir run.sh played in")
    args = parser.parse_args()
    log = (args.run / "run.log").read_text(errors="replace")
    faults = [match[0] for match in FAULT.finditer(log)]
    if "PLATFORM built" not in log:
        faults.append("the AI never finished building")
    platforms = {match[1]: int(match[2]) for match in PLATFORM.finditer(log)}
    months = sorted(args.run.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
    if set(platforms) != {"near", "far"} or platforms["near"] != NEAR_ID or not months:
        faults.append(f"platforms {platforms}, {len(months)} months logged")
        print("\n".join(faults))
        return 1
    last = int(months[-1].stem[1:])
    changes: list[int] = [0, 0]
    hungry_from: int | None = None
    floor_seen = back = False
    fields: dict[str, dict[int, tuple[int, bool]]] = {"near": {}, "far": {}}
    for path in months:
        month = int(path.stem[1:])
        text = path.read_text(errors="replace")
        crews = month_crews(path)
        aboard = {int(match[1]): [int(match[k]) for k in range(2, 8)] + [match[8] == "yes", int(match[9]), match[10] == "yes"] for match in ABOARD.finditer(text)}
        homes = HOMES.search(text)
        if homes is None or int(homes[1]):
            faults.append(f"m{month}: peeps_check failed or found crews off")
        for name, industry in platforms.items():
            crew = crews.get(industry)
            if crew is None:
                faults.append(f"m{month}: no crew line for platform {name}")
                continue
            stay = aboard.get(industry)
            print(f"m{month} {name:4}  turnout {crew.turnout}/{crew.jobs}  contractors {crew.contractors}  output {crew.output}  "
                  f"aboard/boarded/left/food/boats/figure/hungry/field/drilled {stay}")
            if stay is not None:
                fields[name][month] = (stay[7], stay[8])
            if crew.jobs != FIGURE or stay is None or stay[5] != FIGURE:
                faults.append(f"m{month}: platform {name} has {crew.jobs} jobs, figure {stay and stay[5]}, not {FIGURE}")
            if month < SETTLED_FROM:
                continue
            if name == "far" and (crew.turnout or crew.output != FLOOR):
                faults.append(f"m{month}: far turnout {crew.turnout}, output {crew.output}, not 0 and the floor {FLOOR}")
            if name != "near" or stay is None:
                continue
            hungry = stay[6]
            if hungry_from is None and not hungry:
                if crew.turnout != crew.jobs or crew.contractors or crew.output != OUTPUT_ONE:
                    faults.append(f"m{month}: near turnout {crew.turnout}, contractors {crew.contractors}, not full")
                if stay[1] <= changes[0] or stay[2] <= changes[1]:
                    faults.append(f"m{month}: near crew never changed, boarded {stay[1]}, left {stay[2]} since it opened")
            changes = [stay[1], stay[2]]
            if hungry and hungry_from is None:
                hungry_from = month
            # A month with no food: the crew went home and contractors work it at a quarter.
            if hungry and month > hungry_from and (crew.turnout or stay[0] or crew.output != FLOOR):
                faults.append(f"m{month}: near ran out of food, yet turnout {crew.turnout}, {stay[0]} aboard, output {crew.output}")
            floor_seen |= hungry and not crew.turnout and not stay[0] and crew.output == FLOOR
            if hungry_from is not None and not hungry and stay[0] == FIGURE:
                back = True
    if hungry_from is None or hungry_from >= BREAD_AGAIN:
        faults.append(f"near never ran out of food between the bread runs (from m{hungry_from})")
    elif not floor_seen:
        faults.append(f"near ran out of food from m{hungry_from}, but no month shows its crew home and contractors at the floor")
    elif not back:
        faults.append("near crew never came back once bread came again")
    faults += field_faults(fields, last)
    food = [int(match[2]) for match in FOOD.finditer(log)]
    print(f"near food by month: {food}")
    rises = sum(1 for a, b in zip(food, food[1:]) if b > a)
    falls = sum(1 for a, b in zip(food, food[1:]) if b < a)
    if not rises or not falls:
        faults.append(f"near food rose {rises} and fell {falls} times, not both")
    reload = args.run / "reload.txt"
    if not reload.exists():
        faults.append("the end save never loaded again (reload.txt)")
    else:
        text = reload.read_text(errors="replace")
        homes = HOMES.search(text)
        if homes is None or int(homes[1]):
            faults.append("reload: peeps_check failed or found crews off")
        if month_crews(reload) != month_crews(months[-1]):
            faults.append(f"reload: the crews differ from {months[-1].name}, logged as it saved")
        if ABOARD.findall(text) != ABOARD.findall(months[-1].read_text(errors="replace")):
            faults.append(f"reload: the platforms' crews aboard differ from {months[-1].name}")
    if faults:
        print("\n".join(faults))
        return 1
    print("platform: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
