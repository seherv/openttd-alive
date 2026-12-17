"""Compares sprawl census logs: residents per tile of land a player must cover, what a stop on a town road catches, and the dead ends
streets leave, except those stopped by water, a slope, a railway or the map edge."""
import os
import sys
from pathlib import Path

OUT = Path(os.environ["SPRAWL_OUT"])


def read(path: Path) -> list[dict]:
	towns = []
	for line in path.read_text().splitlines():
		f = line.split(",")
		if f[0] != "town":
			continue
		towns.append(dict(
			residents=int(f[2]), jobs=int(f[3]), houses=int(f[4]), house_tiles=int(f[5]), roads=int(f[6]),
			footprint=int(f[7]), catch=int(f[8]), radius=int(f[9]), city=f[10] == "1", name=",".join(f[13:]),
		))
	return towns


def read_ends(path: Path) -> list[list[int]]:
	return [[int(v) for v in line.split(",")[2:11]] for line in path.read_text().splitlines() if line.startswith("ends,")]


def ends_summary(towns: int, ends: list[list[int]]) -> str:
	free, free_housed, stopped, stopped_housed, nubs = (sum(e[k] for e in ends) for k in range(5))
	at_house, at_road, at_land, in_core = (sum(e[k] for e in ends if len(e) > k) for k in range(5, 9))
	per = max(1, towns)
	return (f"dead ends a town: free {free / per:5.2f} ({100 * free_housed / max(1, free):3.0f}% with houses)  "
		f"stopped {stopped / per:5.2f} ({100 * stopped_housed / max(1, stopped):3.0f}%)  stubs on junctions {nubs / per:5.2f}  "
		f"free ends facing a house {at_house / per:5.2f}, a road {at_road / per:5.2f}, open land {at_land / per:5.2f}, in the dense core {in_core / per:5.2f}")


def summary(label: str, towns: list[dict]) -> None:
	res = sum(t["residents"] for t in towns)
	jobs = sum(t["jobs"] for t in towns)
	foot = sum(t["footprint"] for t in towns)
	roads = sum(t["roads"] for t in towns)
	tiles = sum(t["house_tiles"] for t in towns)
	catch = sum(t["catch"] * t["roads"] for t in towns) / max(1, roads)
	print(f"  {label:<6} towns {len(towns):>3}  residents {res:>7}  jobs {jobs:>6}  house tiles {tiles:>6}  road {roads:>6}  "
		f"land {foot:>7}  res/land {res / max(1, foot):5.2f}  road/house {roads / max(1, tiles):4.2f}  stop catches {catch:6.1f}")


for run in sys.argv[1:]:
	print(f"== {run}")
	for k, label in ((0, "start"), (1, "end")):
		p = OUT / run / f"census{k}.log"
		if p.exists():
			summary(label, read(p))
			print(f"         {ends_summary(len(read(p)), read_ends(p))}")
	towns = sorted(read(OUT / run / "census1.log"), key=lambda t: -t["residents"])
	for t in towns[:5]:
		print(f"    {t['name'][:18]:<19} res {t['residents']:>6} jobs {t['jobs']:>5} land {t['footprint']:>5} res/land {t['residents'] / t['footprint']:5.2f} "
			f"catch {t['catch']:>5} radius {t['radius']:>3}")
