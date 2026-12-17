"""Judge a tools/layby/run.sh run: trips past each lay-by against the row with no loader, pull outs, turns and faults.

`python3 check.py <work dir>` reads the LayByTest lines of run.log and the month logs. It prints, for each scenario,
the through trips each way (median and longest ticks), the ticks loaders took to leave their lay-by once their loading
ended, and turns at the lay-by, then the last month's peeps_laybys counts. It exits 1 on a stuck vehicle, a build
failure, a backstop, a check_caches complaint, no free trip or no pass at all, or through trips past a loader that fits
slower than free ones.
"""
import statistics
import sys
from collections import defaultdict
from pathlib import Path

# Through trips past a loader standing in its lay-by can take this many ticks over the free row's median.
PASS_SLACK = 30
# Rows whose through traffic only ever meets loaders that fit, so it must drive as freely as on the free row.
CLEAR_ROWS = ["pass1", "turn"]


def main() -> None:
	work = Path(sys.argv[1])
	lines = [line.split("LAYBY ", 1)[1] for line in (work / "run.log").read_text(errors="replace").splitlines() if "LAYBY " in line]
	trips: dict[tuple[str, str], list[int]] = defaultdict(list)
	outs: dict[str, list[int]] = defaultdict(list)
	turns: dict[str, int] = defaultdict(int)
	reloads: dict[str, int] = defaultdict(int)
	faults = []
	for line in lines:
		words = line.split()
		match words[0]:
			case "trip":
				trips[(words[1], f"{words[3]}->{words[4]}")].append(int(words[5]))
			case "out":
				outs[words[1]].append(int(words[3]))
			case "rev" if words[3].startswith("L"):
				turns[words[1]] += 1
			case "reload":
				reloads[words[1]] += 1
			case "stuck" | "fail":
				faults.append(line)

	free_trips = [t for (scene, _), ticks in trips.items() if scene == "free" for t in ticks]
	if not free_trips:
		print("FAULT no free trip")
		sys.exit(1)
	free = statistics.median(free_trips)
	print(f"free trip median {free:.0f}")
	scenes = sorted({scene for scene, _ in trips} | set(outs))
	for scene in scenes:
		ways = [f"{way} {statistics.median(ticks):.0f}/{max(ticks)} ({len(ticks)})" for (s, way), ticks in sorted(trips.items()) if s == scene]
		out = outs.get(scene, [])
		out_text = f"out median {statistics.median(out):.0f} longest {max(out)} ({len(out)})" if out else "no out"
		print(f"{scene}: {', '.join(ways)}; {out_text}; turns {turns.get(scene, 0)}; reloads {reloads.get(scene, 0)}")
		if scene in CLEAR_ROWS:
			for (s, way), ticks in trips.items():
				if s == scene and statistics.median(ticks) > free + PASS_SLACK:
					faults.append(f"{scene} {way} trips median {statistics.median(ticks):.0f} against free {free:.0f}")

	months = sorted(work.glob("m*.txt"), key=lambda path: int(path.stem[1:]))
	last = ""
	for month in months:
		text = month.read_text(errors="replace")
		for line in text.splitlines():
			if line.startswith("laybys,"):
				last = line
			elif line and not line.startswith(("Console log", "Date:")):
				# check_caches prints nothing while every cache agrees.
				faults.append(f"{month.name}: {line}")
	print(last)
	counts = dict(zip(last.split(",")[1::2], last.split(",")[2::2]))
	if int(counts.get("backstops", "0")) > 0:
		faults.append(f"backstops {counts['backstops']}")
	if reloads.get("again", 0) == 0:
		faults.append("no bus loaded again in place on the again row")
	if int(counts.get("passes", "0")) == 0:
		faults.append("no vehicle passed a lay-by")
	for fault in faults:
		print(f"FAULT {fault}")
	sys.exit(1 if faults else 0)


if __name__ == "__main__":
	main()
