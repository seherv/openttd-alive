"""Checks a fishing crews run (run.sh): each ground's jobs, turnout, output and catch, month by month.

The ground with no trawler stays at the contractor floor, a quarter of its output, with no turnout from the ferry that
calls at its dock. The ground with one trawler and the one with two reach full turnout and output, and catch more
than the first. Once the AI stops the one trawler, its ground falls back to the floor, and its share of the grocery's
need falls under half the other's. No ground hires a commuter, and no ground makes its dock take passengers. Exits 1
on any miss.
"""

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import sys

GROUND = re.compile(r"FISHCREWS industry (none|one|two) (\d+) \S+")
MARKET = re.compile(r"FISHCREWS market \S+ station \d+ fish (\d+)")
DOCK = re.compile(r"FISHCREWS dock (\S+) \S+ station \d+ passengers (\d+) stations near ground (\d+)")
STOP = re.compile(r"FISHCREWS stop (\S+) \d+ (\d+)")
FAULT = re.compile(r"FISHCREWS fail .*")
CREW = re.compile(
    r"crew,(\d+),[^,]*,jobs (\d+),held (\d+) \(local \d+\),today \d+,turnout (\d+),local \d+,contractors (\d+),"
    r"output (\d+),.*produced last month (\d+),"
)
DATE = re.compile(r"Date: (\d+)-(\d+)-(\d+)")
# peeps_check, whose crews off count workplaces whose jobs differ from their crews'.
HOMES = re.compile(r"Peep homes ok: .* (\d+) crews off")
OUTPUT_ONE = 256
FLOOR = OUTPUT_ONE // 4
# A Cape Spear Trawler's crew: 2 plus 1 for its 200 t.
JOBS = 3
# The month files from which a running trawler has worked its ground for a whole month.
SETTLED_FROM = 2


@dataclass
class Crew:
    jobs: int
    held: int
    turnout: int
    contractors: int
    output: int
    produced: int


def month_crews(path: Path) -> dict[int, Crew]:
    crews = {}
    for match in CREW.finditer(path.read_text(errors="replace")):
        crews[int(match[1])] = Crew(*(int(match[k]) for k in range(2, 8)))
    return crews


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", type=Path, help="the work dir run.sh played in")
    args = parser.parse_args()
    log = (args.run / "run.log").read_text(errors="replace")
    faults = [match[0] for match in FAULT.finditer(log)]
    if "FISHCREWS built" not in log:
        faults.append("the AI never finished building")
    grounds = {match[1]: int(match[2]) for match in GROUND.finditer(log)}
    for match in DOCK.finditer(log):
        print(f"dock {match[1]}: passengers {match[2]}, stations near its ground {match[3]}")
        if int(match[2]) >= 8:
            faults.append(f"the dock of ground {match[1]} takes passengers")
        if int(match[3]) == 0:
            faults.append(f"ground {match[1]} has no station near")
    market = MARKET.search(log)
    if market is None or int(market[1]) < 8:
        faults.append("the trawlers' drop dock takes no fish")
    stop = STOP.search(log)
    if stop is None:
        faults.append("the AI never stopped a trawler")
    months = sorted(args.run.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
    if set(grounds) != {"none", "one", "two"} or not months:
        faults.append(f"grounds {grounds}, {len(months)} months logged")
        print("\n".join(faults))
        return 1
    # The first month logged after the stop, then one more for contractors to come back.
    stopped_from = None
    rows = []
    for path in months:
        month = int(path.stem[1:])
        crews = month_crews(path)
        text = path.read_text(errors="replace")
        date = DATE.search(text)
        homes = HOMES.search(text)
        if homes is None or int(homes[1]):
            faults.append(f"m{month}: peeps_check failed or found crews off")
        if stop is not None and stopped_from is None and date is not None and int(date[2]) > int(stop[2]):
            stopped_from = month
        for name, industry in grounds.items():
            crew = crews.get(industry)
            if crew is None:
                faults.append(f"m{month}: no crew line for ground {name}")
                continue
            rows.append((month, name, crew))
            if crew.held:
                faults.append(f"m{month}: ground {name} holds {crew.held} commuters")
            if crew.jobs != JOBS:
                faults.append(f"m{month}: ground {name} has {crew.jobs} jobs, not {JOBS}")
            if crew.turnout > crew.jobs:
                faults.append(f"m{month}: ground {name} turnout {crew.turnout} past its {crew.jobs} jobs")
    for month, name, crew in rows:
        print(f"m{month} {name:4}  turnout {crew.turnout}/{crew.jobs}  contractors {crew.contractors}  output {crew.output}  "
              f"produced {crew.produced}")
        if month < SETTLED_FROM:
            continue
        working = name == "two" or (name == "one" and (stopped_from is None or month < stopped_from))
        if name == "none" and (crew.turnout or crew.output != FLOOR):
            faults.append(f"m{month}: ground none turnout {crew.turnout}, output {crew.output}, not 0 and the floor {FLOOR}")
        if working and (crew.turnout != crew.jobs or crew.output != OUTPUT_ONE):
            faults.append(f"m{month}: ground {name} turnout {crew.turnout}, output {crew.output}, not full")
        if name == "one" and stopped_from is not None and month > stopped_from and (crew.turnout or crew.output != FLOOR):
            faults.append(f"m{month}: ground one after its trawler stopped: turnout {crew.turnout}, output {crew.output}, not 0 and the floor")
    by_month: dict[int, dict[str, Crew]] = {}
    for month, name, crew in rows:
        by_month.setdefault(month, {})[name] = crew
    # The one grocery's need caps the catch, and the grounds that reach its dock split it by what their crews can make.
    catch_month = SETTLED_FROM + 1
    last = max(by_month)
    if len(by_month.get(catch_month, {})) == 3:
        catch = by_month[catch_month]
        for name in ("one", "two"):
            if catch[name].produced <= catch["none"].produced:
                faults.append(f"m{catch_month}: ground {name} caught {catch[name].produced}, not over ground none's {catch['none'].produced}")
    else:
        faults.append(f"no crew lines in m{catch_month} to compare catches")
    if stopped_from is not None and last > stopped_from and len(by_month[last]) == 3:
        one, two = by_month[last]["one"].produced, by_month[last]["two"].produced
        if one * 2 >= two:
            faults.append(f"m{last}: ground one caught {one} with its trawler stopped, not under half ground two's {two}")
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
    print("fishcrews: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
