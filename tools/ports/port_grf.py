# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Build port_art.grf, which jgrpp loads at SPR_PORT_ART_BASE: the port's decks, terminal pieces and toolbar icons in
the slots the engine indexes (docs/sets-ports.md).

`uv run port_grf.py [--jgrpp <dir>]` writes <jgrpp>/media/baseset/port_art/ (sheet and nfo) and, through grfcodec,
port_art.grf, and prints each slot. `slots()` and the engine's SPR_PORT_ART_* names change together.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "ports")
sys.path.insert(0, str(HERE.parent / "airport"))

from airport_art import ROOT, Sprite, load, palette  # noqa: E402
from airport_grf import NFO_HEADER  # noqa: E402
from port_icons import ICONS, icons  # noqa: E402
from port_pieces import FRONTS, KINDS  # noqa: E402

GAP = 4


def slots() -> list[str]:
	"""Every sprite's name in slot order: the decks, each terminal kind's four fronts in DiagDirection order, then the
	toolbar icons."""
	names = ["port_ground", *(f"quay_{side}" for side in FRONTS), "wall_se", "wall_sw"]
	names += ["pier_ground_x", "pier_ground_y", "pier_x", "pier_y", "pier_end_x", "pier_end_y"]
	names += [f"{kind}_{front}" for kind in KINDS for front in FRONTS]
	names += [f"icon_{name}" for name in ICONS]
	return names


def write_grf(items: list[Sprite], colours: np.ndarray, folder: Path, grf: Path) -> None:
	"""One sheet and an nfo listing each sprite at normal zoom, encoded as a container 2 grf."""
	folder.mkdir(parents=True, exist_ok=True)
	width = sum(cell.shape[1] for cell, _, _ in items) + GAP * (len(items) + 1)
	height = max(cell.shape[0] for cell, _, _ in items) + 2 * GAP
	canvas = np.zeros((height, width), np.uint8)
	lines = []
	x = GAP
	for number, (cell, xoffs, yoffs) in enumerate(items):
		canvas[GAP:GAP + cell.shape[0], x:x + cell.shape[1]] = cell
		lines.append(f"{number:5} sprites/port_art.png 8bpp {x:4} {GAP:4} {cell.shape[1]:4} {cell.shape[0]:4} {xoffs:4} {yoffs:4} normal")
		x += cell.shape[1] + GAP
	sheet = Image.fromarray(canvas, "P")
	sheet.putpalette(colours.astype(np.uint8).flatten().tolist())
	sheet.save(folder / "port_art.png")
	header = NFO_HEADER.replace("tools/airport/airport_grf.py", "tools/ports/port_grf.py")
	(folder / "port_art.nfo").write_text(header + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(folder, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "port_art.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "port_art.grf", grf)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout or worktree to write into")
	args = parser.parse_args()
	baseset = args.jgrpp.resolve() / "media/baseset"
	if not baseset.is_dir():
		raise SystemExit(f"{baseset} is no jgrpp base set folder")
	sprites: dict[str, Sprite] = {}
	for name in ("decks", *(f"{sheet}_{front}" for sheet in ("front", "crane") for front in FRONTS)):
		sprites |= load(name)
	sprites |= icons.icons()
	missing = [name for name in slots() if name not in sprites]
	if missing:
		raise SystemExit(f"not cut yet: {', '.join(missing)}")
	items = [sprites[name] for name in slots()]
	write_grf(items, palette(), baseset / "port_art", baseset / "port_art.grf")
	for number, (name, (cell, xoffs, yoffs)) in enumerate(zip(slots(), items)):
		print(f"{number:3} {name:16} {cell.shape[1]:3}x{cell.shape[0]:<3} at ({xoffs}, {yoffs})")


if __name__ == "__main__":
	main()
