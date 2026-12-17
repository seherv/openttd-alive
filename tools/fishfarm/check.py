"""Checks a fish farm run (run.sh): each farm's jobs, crew, contractors, workboat trips, feed and fish, month by month.

The reached farm's crew goes out to its pens by workboat in the morning and comes back to the shore base at night, so
it works at full turnout with no contractors, takes feed from the feed ship and makes fish each month that the fish
ship takes. Its workboat drops the crew at the pens, never at the water by the shore base. The cut farm, whose workboat
has no water at its shore base, runs on contractors at a quarter. The end save loads with the same crews and workboat
counts. Each month the crew out and back add up. In every run, --broken too, no company ship stops on the workboat's
landing, no crew waits at the pens for a standby vessel, and a workboat searches for the pens at most once a morning.
Exits 1 on any miss.
"""

import argparse
from pathlib import Path
import re
import sys

from fishcrews.check import FLOOR, HOMES, OUTPUT_ONE, month_crews

FARM = re.compile(r"FISHFARM industry (reached|cut) (\d+) \S+")
MONTH = re.compile(r"FISHFARM month (\d+) (reached|cut) fish made (\d+) taken (\d+) feed brought (\d+)")
FAULT = re.compile(r"FISHFARM fail .*")
DOCK = re.compile(r"FISHFARM dock reached (\d+),(\d+)")
# The workboat's debug line for each morning drop at the pens.
DROP_TILE = re.compile(r"workboat,\d+,dropped,farm (\d+),crew (\d+),tile (\d+),(\d+)")
# A drop this far from the pens' dock tile, in Manhattan tiles, is on the water by the shore base.
PENS_REACH = 2
# peeps_fishfarm: whether its workboat has a way, the crew it took out and brought back since the farm opened, the
# times of day of its last morning drop at the pens and last evening landing ashore, its workboats on the map, and the
# tiles its workboat lies on ashore and moors on at the pens.
WORKBOAT = re.compile(r"fishfarm,(\d+),reaches (yes|no),out (\d+),back (\d+),last out ([\d-]+):([\d-]+),last back ([\d-]+):([\d-]+),boats (\d+),"
                      r"landing (\w+),mooring (\w+)")
# The AI's line for each stop of a company ship at the reached farm's dock.
STOP = re.compile(r"FISHFARM stop (\w+) (\d+),(\d+)")
BLOCK = re.compile(r"FISHFARM break block (\d+,\d+)")
# A workboat whose crew is still out at 20:00, brought in by a standby vessel.
LATE = re.compile(r"workboat,\d+,late,farm (\d+)")
# A workboat's failed search for the pens with its morning crew aboard (leg 1), and the peep day it fell on.
MORNING_NOPATH = re.compile(r"workboat,\d+,nopath,farm (\d+),leg 1,day (\d+)")
# A Norwegian salmon site's crew out at the pens (CREW_FIGURES).
FIGURE = 6
# The AI funds the farms in month 1 and the hired crew settles within days, so month 2, logged in m3, is the first
# whole month at full turnout.
SETTLED_FROM = 3
# The workboat leaves the shore base at 06:45 and leaves the pens at 16:00, so its drop and landing fall in these
# minutes of the day.
DROP = range(6 * 60 + 45, 8 * 60)
LANDING = range(16 * 60, 17 * 60 + 15)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("run", type=Path, help="the work dir run.sh played in")
    parser.add_argument("--broken", action="store_true", help="a BREAK run: check only that the crew out and back add up")
    args = parser.parse_args()
    log = (args.run / "run.log").read_text(errors="replace")
    faults = [match[0] for match in FAULT.finditer(log)]
    if "FISHFARM built" not in log:
        faults.append("the AI never finished building")
    farms = {match[1]: int(match[2]) for match in FARM.finditer(log)}
    months = sorted(args.run.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
    if set(farms) != {"reached", "cut"} or not months:
        faults.append(f"farms {farms}, {len(months)} months logged")
        print("\n".join(faults))
        return 1
    trips = [0, 0]
    for path in months:
        month = int(path.stem[1:])
        text = path.read_text(errors="replace")
        crews = month_crews(path)
        boats = {int(match[1]): match for match in WORKBOAT.finditer(text)}
        homes = HOMES.search(text)
        if homes is None or int(homes[1]):
            faults.append(f"m{month}: peeps_check failed or found crews off")
        for name, industry in farms.items():
            crew = crews.get(industry)
            boat = boats.get(industry)
            if crew is None or boat is None:
                faults.append(f"m{month}: no crew or workboat line for farm {name}")
                continue
            # The month's log runs at midnight, when nobody is out at the pens.
            if boat[3] != boat[4]:
                faults.append(f"m{month}: farm {name} workboat took out {boat[3]} and brought back {boat[4]}")
            if args.broken:
                continue
            print(f"m{month} {name:7}  jobs {crew.jobs}  turnout {crew.turnout}  contractors {crew.contractors}  output {crew.output}  "
                  f"workboat {boat[0]}")
            if crew.jobs != FIGURE:
                faults.append(f"m{month}: farm {name} has {crew.jobs} jobs, not {FIGURE}")
            if month < SETTLED_FROM:
                continue
            if name == "cut":
                if boat[2] != "no" or int(boat[3]) or crew.turnout or crew.output != FLOOR:
                    faults.append(f"m{month}: cut farm reaches {boat[2]}, out {boat[3]}, turnout {crew.turnout}, output {crew.output}, "
                                  f"not contractors at the floor {FLOOR}")
                continue
            if crew.turnout != crew.jobs or crew.contractors or crew.output != OUTPUT_ONE:
                faults.append(f"m{month}: reached turnout {crew.turnout}, contractors {crew.contractors}, output {crew.output}, not full")
            out, back = int(boat[3]), int(boat[4])
            if boat[2] != "yes" or out <= trips[0] or back <= trips[1]:
                faults.append(f"m{month}: reached workboat reaches {boat[2]}, out {out}, back {back}, no new trips since {trips}")
            trips = [out, back]
            drop = int(boat[5]) * 60 + int(boat[6]) if boat[5].isdigit() else -1
            landing = int(boat[7]) * 60 + int(boat[8]) if boat[7].isdigit() else -1
            if drop not in DROP or landing not in LANDING:
                faults.append(f"m{month}: reached workboat last dropped the crew at {boat[5]}:{boat[6]} and landed them at {boat[7]}:{boat[8]}")
    faults += harbour_faults(log, months, farms["reached"])
    if not args.broken:
        faults += production_faults(log, farms["reached"])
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
        if WORKBOAT.findall(text) != WORKBOAT.findall(months[-1].read_text(errors="replace")):
            faults.append(f"reload: the workboats differ from {months[-1].name}")
    if faults:
        print("\n".join(faults))
        return 1
    print("fishfarm: ok")
    return 0


def harbour_faults(log: str, months: list[Path], reached: int) -> list[str]:
    """Company ships on the reached farm's landing, a workboat on a blocked mooring, crew left out at the pens, and
    morning searches repeated in a day."""
    faults = []
    landings = set()
    for month in months:
        for match in WORKBOAT.finditer(month.read_text(errors="replace")):
            if int(match[1]) == reached and match[10] != "none":
                landings.add(match[10].replace("x", ","))
    stops = [match[2] + "," + match[3] for match in STOP.finditer(log)]
    on_landing = [stop for stop in stops if stop in landings]
    print(f"company stops {len(stops)} at {sorted(set(stops))}, landings {sorted(landings)}")
    if not stops or not landings or on_landing:
        faults.append(f"company ships stopped {len(on_landing)} of {len(stops)} times on the workboat's landings {sorted(landings)}")
    blocked = BLOCK.search(log)
    if blocked is not None:
        drops = [f"{match[3]},{match[4]}" for match in DROP_TILE.finditer(log[blocked.end():]) if int(match[1]) == reached]
        print(f"workboat drops after the block at {blocked[1]}: {sorted(set(drops))}")
        if not drops or blocked[1] in drops:
            faults.append(f"the workboat dropped {len(drops)} times after the block, on its tile {blocked[1] in drops}")
    late = [match[1] for match in LATE.finditer(log)]
    if late:
        faults.append(f"a standby vessel brought in crews left at the pens {len(late)} times, farms {sorted(set(late))}")
    searches: dict[tuple[str, str], int] = {}
    for match in MORNING_NOPATH.finditer(log):
        searches[(match[1], match[2])] = searches.get((match[1], match[2]), 0) + 1
    print(f"morning searches with no path, by farm and day: {searches}")
    repeated = {key: count for key, count in searches.items() if count > 1}
    if repeated:
        faults.append(f"workboats searched for the pens more than once a morning: {repeated}")
    if "FISHFARM break wall" in log and not searches:
        faults.append("the walled landing never left a morning with no path")
    return faults


def production_faults(log: str, reached: int) -> list[str]:
    """The reached farm's misses at sea: drops away from its pens, and a settled month with no fish made or taken."""
    faults = []
    dock = DOCK.search(log)
    drops = [match for match in DROP_TILE.finditer(log) if int(match[1]) == reached and int(match[2])]
    if dock is None or not drops:
        faults.append(f"no pens dock ({dock}) or no workboat drops ({len(drops)})")
    else:
        away = [f"{match[3]},{match[4]}" for match in drops if abs(int(match[3]) - int(dock[1])) + abs(int(match[4]) - int(dock[2])) > PENS_REACH]
        print(f"workboat drops {len(drops)}, away from the pens at {dock[1]},{dock[2]}: {away}")
        if away:
            faults.append(f"the workboat dropped the crew {len(away)} of {len(drops)} times away from the pens")
    made = {(int(match[1]), match[2]): (int(match[3]), int(match[4]), int(match[5])) for match in MONTH.finditer(log)}
    print(f"fish made, taken, feed brought: {made}")
    for (month, name), (fish, taken, _) in sorted(made.items()):
        if name == "reached" and month >= SETTLED_FROM and (not fish or not taken):
            faults.append(f"AI month {month}: the reached farm made {fish} fish and the fish ship took {taken}")
    if not any(feed for (_, name), (_, _, feed) in made.items() if name == "reached"):
        faults.append("the reached farm never took feed")
    return faults


if __name__ == "__main__":
    sys.exit(main())
