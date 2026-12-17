# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""Build water_flats.grf, which jgrpp loads at SPR_WATER_FLATS_BASE: the tidal flats' sand overlay (docs/sets-water.md).

`uv run flats_grf.py [--jgrpp <dir>]` writes <jgrpp>/media/baseset/water_flats/ (sheet and nfo) and, through grfcodec,
water_flats.grf. Slot (mask - 1) * 8 + variant holds `flats_<mask>_<variant>`, as the engine's DrawWaterFlats indexes it,
at normal zoom from art/water/flats and at 2x and 4x zoom in from art/water/flats_specks.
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
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "water")
sys.path.insert(0, str(HERE.parent / "airport"))

from airport_art import ROOT, Sprite, load, palette  # noqa: E402
from airport_grf import NFO_HEADER  # noqa: E402

GAP = 4
MASKS = range(1, 16)
VARIANTS = range(8)
NAME = "water_flats"


def slots() -> list[str]:
	return [f"flats_{mask}_{variant}" for mask in MASKS for variant in VARIANTS]


def lay_out(items: list[Sprite], sheet: str, colours: np.ndarray, folder: Path, zoom: str) -> list[str]:
	"""Saves the sprites as one sheet of rows of 8 variants. Returns each sprite's nfo line at that zoom."""
	cell_w = max(cell.shape[1] for cell, _, _ in items)
	cell_h = max(cell.shape[0] for cell, _, _ in items)
	columns = len(VARIANTS)
	rows = -(-len(items) // columns)
	canvas = np.zeros((GAP + rows * (cell_h + GAP), GAP + columns * (cell_w + GAP)), np.uint8)
	lines = []
	for number, (cell, xoffs, yoffs) in enumerate(items):
		x = GAP + (number % columns) * (cell_w + GAP)
		y = GAP + (number // columns) * (cell_h + GAP)
		canvas[y:y + cell.shape[0], x:x + cell.shape[1]] = cell
		lines.append(f"sprites/{sheet}.png 8bpp {x:4} {y:4} {cell.shape[1]:4} {cell.shape[0]:4} {xoffs:4} {yoffs:4} {zoom}")
	image = Image.fromarray(canvas, "P")
	image.putpalette(colours.astype(np.uint8).flatten().tolist())
	image.save(folder / f"{sheet}.png")
	return lines


def scaled(speck: Sprite, factor: int) -> Sprite:
	"""A speck sprite blown up for factor times zoom in.

	Each pixel becomes a square factor pixels wide, as the engine scales the water."""
	cell, xoffs, yoffs = speck
	return np.repeat(np.repeat(cell, factor, axis=0), factor, axis=1), xoffs * factor, yoffs * factor


def write_grf(items: list[Sprite], specks: list[Sprite], colours: np.ndarray, folder: Path, grf: Path) -> None:
	"""The sprites at normal zoom with the specks scaled as their 2x and 4x zoom in alternatives, encoded as a container
	2 grf."""
	folder.mkdir(parents=True, exist_ok=True)
	normal = lay_out(items, NAME, colours, folder, "normal")
	# Chunked stores the transparent runs compactly, and the 4x sprites are mostly empty.
	in_2x = lay_out([scaled(speck, 2) for speck in specks], f"{NAME}_2x", colours, folder, "zi2 chunked")
	in_4x = lay_out([scaled(speck, 4) for speck in specks], f"{NAME}_4x", colours, folder, "zi4 chunked")
	lines = []
	for number, line in enumerate(normal):
		lines += [f"{number:5} {line}", f"    | {in_2x[number]}", f"    | {in_4x[number]}"]
	header = NFO_HEADER.replace("tools/airport/airport_grf.py", "tools/water/flats_grf.py")
	(folder / f"{NAME}.nfo").write_text(header + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(folder, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", f"{NAME}.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / f"{NAME}.grf", grf)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout or worktree to write into")
	args = parser.parse_args()
	baseset = args.jgrpp.resolve() / "media/baseset"
	if not baseset.is_dir():
		raise SystemExit(f"{baseset} is no jgrpp base set folder")
	sprites = load("flats")
	specks = load("flats_specks")
	missing = [name for name in slots() if name not in sprites or name not in specks]
	if missing:
		raise SystemExit(f"not cut yet: {', '.join(missing)}")
	items = [sprites[name] for name in slots()]
	speck_items = [specks[name] for name in slots()]
	write_grf(items, speck_items, palette(), baseset / NAME, baseset / f"{NAME}.grf")
	print(f"{len(items)} sprites into {baseset / NAME}.grf")


if __name__ == "__main__":
	main()
