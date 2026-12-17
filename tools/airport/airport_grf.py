# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Build airport_art.grf, which jgrpp loads at SPR_AIRPORT_ART_BASE: every cut piece of the airport art in the slot
the engine indexes (docs/sets-airport.md).

`uv run airport_grf.py` writes <jgrpp>/media/baseset/airport_art/ (sheet and nfo) and, through grfcodec,
<jgrpp>/media/baseset/airport_art.grf. `--jgrpp <dir>` picks the checkout, jgrpp/ by default, and `--out <dir>` writes
all three into one folder instead, for a run that leaves the checkout alone. It prints each slot. `slots()` lays out
the pieces in the order the engine's SPR_AIRPORT_ART_* names index them, so both change together. Sprites are normal zoom only.
"""
import argparse
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from airport_art import ART, ROOT, Sprite, load, palette
from airport_icons import ICONS, icons
from airport_paving import strip_layers
from airport_pieces import STAND_SIDES as SIDES

# Direction order, as the vehicle sheet and the engine's Direction count views.
VIEWS = ("N", "NE", "E", "SE", "S", "SW", "W", "NW")
VEHICLES = ("tug", "apron_bus")
# The half-tile tracks a diagonal piece lies on, in Track order from TRACK_UPPER.
HALF_TRACKS = ("upper", "lower", "left", "right")
GAP = 4

# grfcodec 6.1 hangs on an nfo without its escape and format lines, so the header copies the one it writes.
NFO_HEADER = """// Written by tools/airport/airport_grf.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def slots() -> list[str]:
	"""Every sprite's name in slot order: the grounds, each side's terminal pieces, the hangars, the fuel farm, each
	vehicle's 8 views, the runway's half-tile triangles under diagonal pieces, the taxiway strip's layers, then the
	toolbar's icons."""
	names = ["apron", "runway", *(f"terminal_ground_{side}" for side in SIDES)]
	for side in SIDES:
		names += [f"terminal_{side}", f"terminal_end_{side}", f"tower_{side}", f"jet_bridge_{side}"]
	names += [f"hangar_{side}" for side in SIDES]
	names.append("fuel_farm")
	names += [f"{vehicle}_{view}" for vehicle in VEHICLES for view in VIEWS]
	names += [f"runway_{track}" for track in HALF_TRACKS]
	names += list(strip_layers())
	names += [f"icon_{name}" for name in ICONS]
	return names


def half_tile(ground: Sprite, track: str) -> Sprite:
	"""The half of a flat ground sprite a diagonal piece on @p track covers: the top, bottom, left or right of the diamond.
	The halves split at the screen row and column through the tile's middle, so two halves of one tile meet without a gap."""
	cell, xoffs, yoffs = ground
	rows, columns = np.indices(cell.shape)
	screen_x = columns + xoffs
	screen_y = rows + yoffs
	keep = {"upper": screen_y < 16, "lower": screen_y >= 16, "left": screen_x < 0, "right": screen_x >= 0}[track]
	return np.where(keep, cell, 0).astype(cell.dtype), xoffs, yoffs


def trimmed(sprite: Sprite) -> Sprite:
	"""@p sprite cut to its painted pixels, so a strip layer drawn over every taxiway tile blits no empty rows."""
	cell, xoffs, yoffs = sprite
	rows = np.flatnonzero(cell.any(1))
	columns = np.flatnonzero(cell.any(0))
	top, left = rows[0], columns[0]
	return cell[top:rows[-1] + 1, left:columns[-1] + 1], xoffs + int(left), yoffs + int(top)


def vehicle_sprites() -> dict[str, Sprite]:
	"""The tug's and apron bus's views by `<vehicle>_<view>`, from the sheet airport_vehicles.py cuts."""
	folder = ART / "vehicles"
	sheet = np.asarray(Image.open(folder / "vehicles_sprites.png"))
	layout = json.loads((folder / "sprites.json").read_text())
	out: dict[str, Sprite] = {}
	for vehicle in VEHICLES:
		for view, (x, y, w, h, xoffs, yoffs) in zip(VIEWS, layout[vehicle]):
			out[f"{vehicle}_{view}"] = sheet[y:y + h, x:x + w], xoffs, yoffs
	return out


def cut_sprites() -> dict[str, Sprite]:
	"""Every sprite by name: the cuts of the building and ground sheets and the vehicle sheet, and the drawn icons."""
	out: dict[str, Sprite] = {}
	for folder in sorted(ART.iterdir()):
		if folder.name != "vehicles" and (folder / "sprites.json").exists():
			out |= load(folder.name)
	out |= vehicle_sprites()
	if "runway" in out:
		out |= {f"runway_{track}": half_tile(out["runway"], track) for track in HALF_TRACKS}
	out |= {name: trimmed(out[name]) for name in strip_layers() if name in out}
	out |= icons()
	return out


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
		lines.append(f"{number:5} sprites/airport_art.png 8bpp {x:4} {GAP:4} {cell.shape[1]:4} {cell.shape[0]:4} {xoffs:4} {yoffs:4} normal")
		x += cell.shape[1] + GAP
	sheet = Image.fromarray(canvas, "P")
	sheet.putpalette(colours.astype(np.uint8).flatten().tolist())
	sheet.save(folder / "airport_art.png")
	(folder / "airport_art.nfo").write_text(NFO_HEADER + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(folder, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "airport_art.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "airport_art.grf", grf)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout or worktree to write into")
	parser.add_argument("--out", type=Path, help="write the sheet, nfo and grf into this folder instead")
	args = parser.parse_args()
	if args.out:
		folder, grf = args.out, args.out / "airport_art.grf"
	else:
		baseset = args.jgrpp.resolve() / "media/baseset"
		if not baseset.is_dir():
			raise SystemExit(f"{baseset} is no jgrpp base set folder")
		folder, grf = baseset / "airport_art", baseset / "airport_art.grf"
	sprites = cut_sprites()
	missing = [name for name in slots() if name not in sprites]
	if missing:
		raise SystemExit(f"not cut yet: {', '.join(missing)}")
	items = [sprites[name] for name in slots()]
	write_grf(items, palette(), folder, grf)
	for number, (name, (cell, xoffs, yoffs)) in enumerate(zip(slots(), items)):
		print(f"{number:3} {name:22} {cell.shape[1]:3}x{cell.shape[0]:<3} at ({xoffs}, {yoffs})")
	print(f"{len(items)} sprites written to {grf}")


if __name__ == "__main__":
	main()
