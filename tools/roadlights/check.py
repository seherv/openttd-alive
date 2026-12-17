# /// script
# requires-python = ">=3.12"
# ///
"""Judges a LightTest run: crossing paths, a standing vehicle or one inside during a walk turn in a lit tile, walk turns too close or too late for their presses, the backstop, stuck buses, a bus that stopped finishing trips, a green lit tile holding back the vehicles tailing into it, the lights left at the end and the arms their posts face.

Usage: uv run check.py <work dir> [unlit work dir]. With a second run made with LIGHTS=0, it prints both runs' median
trip ticks per route side by side and judges only the first.
"""

import re
import statistics
import sys
from collections import defaultdict
from dataclasses import dataclass, field
from pathlib import Path

LINE = re.compile(r"LIGHTTEST (\w+) (.*)$")
# Junction centres in LightTest's ScenarioNames order, as run.sh lights them.
NAMES = ["cross", "tee", "crossing", "queue", "tram", "stream", "toggle", "bitremove", "uturn", "stop2", "grid", "bayfull", "hill", "zebraslope", "tailzebra", "oneway"]
CENTRES = {name: (30 + (k % 4) * 50, 30 + (k // 4) * 50) for k, name in enumerate(NAMES)}
# Arms each lit tile has at the end: bitremove lost its stem, so it ends a straight road with its lights kept.
END_ARMS = {
	"cross": 4, "tee": 3, "crossing": 2, "queue": 4, "tram": 4, "stream": 4, "bitremove": 2, "uturn": 4, "stop2": 4, "grid": 4,
	"bayfull": 3, "hill": 3, "zebraslope": 2, "tailzebra": 3, "oneway": 4,
}
# The oneway junction's arms a vehicle comes in by, bits in DiagDirection order: W is NE, bit 0, the tram stub S is SE,
# bit 1, and N is NW, bit 3. Every other scenario junction's posts all face their traffic.
ONEWAY_WAYS_IN = 0b1011
# tailzebra's zebra, 2 tiles out on its east arm. With no presses and no crossing traffic, the junction refuses an
# eastbound bus only for want of room, so a green zebra counted as a stop line shows as refusals there. The zebra still
# holds westbound buses for the junction, which crossing traffic can turn red any tick, so it is not judged.
TAIL_ZEBRA = (132, 180)
TAIL_REFUSED_PER_ENTRY = 1.0
# A straight road lit in month 1 that the AI cuts to a dead end, so its light drops.
SPARE = (186, 76)
# A bus must finish a trip within the last part of the run, so none stopped going round.
LATE_SHARE = 0.25
# Walk turns come at least ROAD_LIGHT_WALK_GAP_TICKS apart, end to start. A press waits at most that gap, the 60 ticks
# vehicles close by keep their green, the 24 tick amber and the time the last vehicle in takes to leave the tile.
WALK_GAP = 160
PRESS_BOUND = 400


@dataclass
class Run:
	trips: dict[str, dict[str, list[int]]] = field(default_factory=lambda: defaultdict(lambda: defaultdict(list)))
	last_trip: dict[str, int] = field(default_factory=dict)
	vehicles: dict[str, str] = field(default_factory=dict)
	stuck: list[str] = field(default_factory=list)
	fails: list[str] = field(default_factory=list)
	end_tick: int = 0
	stats: dict[str, str] = field(default_factory=dict)
	lights_by_month: dict[int, dict[tuple[int, int], int]] = field(default_factory=dict)
	# Per lit tile at the last month's log, refused asks and entries since the counts were reset.
	light_counts: dict[tuple[int, int], tuple[int, int]] = field(default_factory=dict)
	# Per lit tile at the last month's log, the arms a vehicle comes in by, which its posts face.
	ways_in: dict[tuple[int, int], int] = field(default_factory=dict)


def read_run(work: Path) -> Run:
	run = Run()
	for line in (work / "run.log").read_text(errors="replace").splitlines():
		match = LINE.search(line)
		if match is None:
			continue
		kind, rest = match.groups()
		words = rest.split()
		if kind == "trip":
			scenario, vehicle, route, start, end, ticks, tick = words
			run.trips[scenario][route].append(int(ticks))
			run.last_trip[vehicle] = int(tick)
			run.end_tick = max(run.end_tick, int(tick))
		elif kind == "vehicle":
			run.vehicles[words[1]] = f"{words[0]} {words[2]}"
		elif kind == "stuck":
			run.stuck.append(rest)
		elif kind == "fail":
			run.fails.append(rest)
	logs = sorted(work.glob("m*.txt"), key=lambda p: int(p.stem[1:]))
	for log in logs:
		month = int(log.stem[1:])
		lights: dict[tuple[int, int], int] = {}
		for line in log.read_text(errors="replace").splitlines():
			fields = line.split(",")
			if fields[0] == "lights" and fields[1] == "count":
				run.stats = dict(zip(fields[1::2], fields[2::2]))
			elif fields[0] == "light":
				values = dict(zip(fields[3::2], fields[4::2]))
				lights[(int(fields[1]), int(fields[2]))] = int(values["arms"])
				run.light_counts[(int(fields[1]), int(fields[2]))] = (int(values.get("refused", 0)), int(values.get("entries", 0)))
				run.ways_in[(int(fields[1]), int(fields[2]))] = int(values["waysin"])
		run.lights_by_month[month] = lights
	return run


def median(values: list[int]) -> str:
	return f"{statistics.median(values):.0f}" if values else "-"


def mean(values: list[int]) -> str:
	return f"{statistics.mean(values):.0f}" if values else "-"


def judge(run: Run) -> list[str]:
	problems = [f"fail {line}" for line in run.fails]
	problems += [f"stuck {line}" for line in run.stuck]
	if not run.stats:
		return problems + ["no peeps_lights counters logged"]
	if run.stats["conflicts"] != "0":
		problems.append(f"{run.stats['conflicts']} ticks with crossing paths inside a lit tile, first at {run.stats['conflicttile']}")
	if run.stats["stopped"] != "0":
		problems.append(f"{run.stats['stopped']} ticks with a vehicle standing still inside a lit tile, first at {run.stats['stoppedtile']}")
	if run.stats["walkinside"] != "0":
		problems.append(f"{run.stats['walkinside']} ticks with a vehicle inside a lit tile during its walk turn, first at {run.stats['walkinsidetile']}")
	if int(run.stats["walkturns"]) == 0 or int(run.stats["presses"]) == 0:
		problems.append(f"{run.stats['presses']} presses and {run.stats['walkturns']} walk turns, wants some of each")
	if run.stats["walkgap"] != "none" and int(run.stats["walkgap"]) < WALK_GAP:
		problems.append(f"walk turns {run.stats['walkgap']} ticks apart, wants {WALK_GAP} or more")
	if int(run.stats["presswait"]) > PRESS_BOUND:
		problems.append(f"a press waited {run.stats['presswait']} ticks for its walk turn, wants {PRESS_BOUND} at most")
	if run.stats["giveups"] != "0":
		problems.append(f"{run.stats['giveups']} walk turns given up for a tile that did not empty")
	if run.stats["backstops"] != "0":
		problems.append(f"{run.stats['backstops']} vehicles drove through after the 1480 tick backstop")
	late = run.end_tick * (1 - LATE_SHARE)
	for vehicle, route in sorted(run.vehicles.items()):
		if run.last_trip.get(vehicle, -1) < late:
			problems.append(f"vehicle {vehicle} ({route}) finished no trip in the last {LATE_SHARE:.0%} of the run")
	months = sorted(run.lights_by_month)
	if not months:
		return problems + ["no month logs"]
	final = run.lights_by_month[months[-1]]
	if final.get(TAIL_ZEBRA) != 2:
		problems.append(f"tailzebra's zebra at {TAIL_ZEBRA} has {final.get(TAIL_ZEBRA, 'no light')} arms at the end, wants 2")
	refused, entries = run.light_counts.get(CENTRES["tailzebra"], (0, 0))
	if entries == 0 or refused > TAIL_REFUSED_PER_ENTRY * entries:
		problems.append(f"tailzebra junction refused {refused} asks for {entries} entries, wants some entries and {TAIL_REFUSED_PER_ENTRY:g} refusal an entry at most")
	for name, arms in END_ARMS.items():
		centre = CENTRES[name]
		if final.get(centre) != arms:
			problems.append(f"{name} light at {centre} has {final.get(centre, 'no light')} arms at the end, wants {arms}")
	for name, centre in CENTRES.items():
		arms = final.get(centre, 0)
		if arms < 3:
			continue
		ways_in = run.ways_in[centre]
		if name == "oneway" and ways_in != ONEWAY_WAYS_IN:
			problems.append(f"oneway light faces posts to arms {ways_in:04b}, wants {ONEWAY_WAYS_IN:04b}")
		elif name != "oneway" and ways_in.bit_count() != arms:
			problems.append(f"{name} light faces posts to arms {ways_in:04b} of its {arms}, wants all")
	# Month N logs before its steps run, so it shows the toggle as month N-1 left it: on after odd months, off after even.
	if run.stats["removed"] != "1" or SPARE in final:
		problems.append(f"the spare light at {SPARE} was removed {run.stats['removed']} times and is {'still' if SPARE in final else 'not'} listed, wants once and gone")
	toggle = CENTRES["toggle"]
	for month in months[1:]:
		want = (month - 1) % 2 == 1
		if (toggle in run.lights_by_month[month]) != want:
			problems.append(f"toggle light {'missing' if want else 'still there'} in month {month}'s log")
	return problems


def main() -> int:
	work = Path(sys.argv[1])
	run = read_run(work)
	base = read_run(Path(sys.argv[2])) if len(sys.argv) > 2 else None
	print("scenario route trips median mean" + ("  unlit trips median mean" if base else ""))
	for scenario in NAMES:
		for route, ticks in sorted(run.trips[scenario].items()):
			line = f"{scenario:9} {route:5} {len(ticks):5} {median(ticks):>6} {mean(ticks):>4}"
			if base:
				base_ticks = base.trips[scenario][route]
				line += f"  {len(base_ticks):5} {median(base_ticks):>6} {mean(base_ticks):>4}"
			print(line)
	print(" ".join(f"{key} {value}" for key, value in run.stats.items()))
	problems = judge(run)
	for problem in problems:
		print(f"FAIL {problem}")
	print("roadlights: " + ("ok" if not problems else f"{len(problems)} problems"))
	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main())
