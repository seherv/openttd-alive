"""Checks the trackdirs bus parts drove on tiles with a way against the ways oneway_scene.py laid, without the game's
track status: a part on a piece whose way is 2 (DRD_NORTHBOUND) drives trackdirs 0 to 5, one whose way is 1 drives
8 to 13. On the T, buses must come in off the branch and go out onto it, joining the run only its way: one coming in by
the branch's far edge leaves by the run's exit edge, one going out by it came in by the run's entry edge.

Usage: oneway_dirs.py <piece_ways.txt> <m4.txt>. Prints one line and exits 1 on a failure.
"""

import sys
from pathlib import Path

PIECE_OF_TRACK = {2: "upper", 3: "lower", 4: "left", 5: "right"}
NE, SE, SW, NW = range(4)
# The edge each trackdir leaves its tile by, from TRACKDIR_X_NE. A trackdir enters by the edge its reverse leaves by.
EXIT_EDGE = {0: NE, 1: SE, 2: NE, 3: SE, 4: SW, 5: SE, 8: SW, 9: NW, 10: NW, 11: SW, 12: NW, 13: NE}
DRD_NORTHBOUND = 2


def entry_edge(trackdir: int) -> int:
	return EXIT_EDGE[trackdir ^ 8]


def main() -> None:
	ways_path, log_path = Path(sys.argv[1]), Path(sys.argv[2])
	ways: dict[tuple[int, int, str], int] = {}
	branches: dict[tuple[int, int], tuple[int, int, int]] = {}
	for row in ways_path.read_text().split("\n"):
		if not row:
			continue
		key, way, *edges = row.split(" ")
		x, y, piece = key.split(",")
		if int(way) == 0:
			out, run_entry, run_exit = (int(e) for e in edges)
			branches[(int(x), int(y))] = (out, run_entry, run_exit)
			continue
		ways[(int(x), int(y), piece)] = int(way)
	seen: list[tuple[int, int, int]] = []
	for row in log_path.read_text().split("\n"):
		if not row.startswith("roadruns onewayseen:"):
			continue
		for entry in row.removeprefix("roadruns onewayseen:").split():
			x, y, trackdir = (int(n) for n in entry.split(","))
			seen.append((x, y, trackdir))
	failures: list[str] = []
	checked: set[tuple[int, int, str]] = set()
	for x, y, trackdir in seen:
		if trackdir & 7 not in PIECE_OF_TRACK:
			continue
		key = (x, y, PIECE_OF_TRACK[trackdir & 7])
		if key not in ways:
			continue
		checked.add(key)
		if (trackdir < 8) != (ways[key] == DRD_NORTHBOUND):
			failures.append(f"{x},{y} {key[2]} trackdir {trackdir} against way {ways[key]}")
	for (x, y), (out, run_entry, run_exit) in branches.items():
		on_tile = [td for tx, ty, td in seen if (tx, ty) == (x, y) and td in EXIT_EDGE]
		joining = [td for td in on_tile if entry_edge(td) == out]
		leaving = [td for td in on_tile if EXIT_EDGE[td] == out]
		if not joining or not leaving:
			failures.append(f"branch {x},{y} driven {'in' if joining else ''}{'out' if leaving else ''}{'' if joining or leaving else 'never'}, not both ways")
		failures += [f"branch {x},{y} trackdir {td} joins against the run" for td in joining if EXIT_EDGE[td] != run_exit]
		failures += [f"branch {x},{y} trackdir {td} leaves the run against it" for td in leaving if entry_edge(td) != run_entry]
	if len(checked) * 2 < len(ways):
		failures.append(f"only {len(checked)} of {len(ways)} loop pieces seen")
	result = f"oneway: directions checked on {len(checked)} of {len(ways)} loop pieces and {len(branches)} branch"
	print(result + (", FAIL " + "; ".join(failures[:5]) if failures else ", ok"))
	sys.exit(1 if failures else 0)


if __name__ == "__main__":
	main()
