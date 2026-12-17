# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Generated art for the port's terminal pieces, through the airport pipeline (docs/sets-ports.md).

  uv run port_art.py guide
  OPENROUTER_KEY_FILE=<file> uv run port_art.py draw <sheet|all> <count> <work dir>
  uv run port_art.py pick <sheet> <picture>
  OPENROUTER_KEY_FILE=<file> uv run port_art.py polish <crane sheet> <tries> <work dir>
  uv run port_art.py cut

The stages are airport_art.py's, run on the sheets of port_pieces.py with art/ports/ as the art folder. Glass cuts to
the teal ramp 154 to 161, which the engine lights at night on port sprites, and red containers keep red slots.
"""
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "ports")
sys.path.insert(0, str(HERE.parent / "airport"))

import numpy as np  # noqa: E402

import airport_art  # noqa: E402
from airport_art import Sprite, Tones  # noqa: E402
from port_pieces import CRANE_POLISH_MATCH, CRANE_POLISH_PROMPT, PORT_PROMPT, SHEETS  # noqa: E402

GLASS = list(range(154, 162))
RED = [179, 180, 181, 182, 183]
# The grey of the same lightness that a stray glass pixel takes, per glass shade.
GLASS_TO_GREY = np.arange(256, dtype=np.uint8)
GLASS_TO_GREY[GLASS] = (3, 4, 5, 6, 8, 10, 12, 14)
# A glass pixel with fewer glass neighbours than this is a stray on a roof rim or base strip.
GLASS_NEIGHBOURS = 3
# Company colour cuts and grains on the ramp's middle, since Seedream paints it pale pink and the ramp's light end reads
# cream for an orange company. A remap after the grain merged shade steps and hid the grain on lit faces.
MIDDLE_COMPANY = list(range(199, 204))

cut_sheet = airport_art.cut_buildings
polish_sheet = airport_art.polish


def without_stray_glass(cell: np.ndarray) -> np.ndarray:
	"""@p cell with its lone glass pixels in grey, since the engine lights every glass pixel of a hall at night and a
	stray one glows as a thin line. A greyed stray can leave its neighbour a stray, so it repeats until none is left."""
	height, width = cell.shape
	while True:
		glass = np.isin(cell, GLASS)
		padded = np.pad(glass, 1)
		neighbours = sum(padded[1 + dy:1 + dy + height, 1 + dx:1 + dx + width].astype(int) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx)
		stray = glass & (neighbours < GLASS_NEIGHBOURS)
		if not stray.any():
			return cell
		cell = np.where(stray, GLASS_TO_GREY[cell], cell)


def cut_buildings(sampled: airport_art.Sampled, own: Tones, shared: Tones, colours: np.ndarray) -> dict[str, Sprite]:
	sprites = cut_sheet(sampled, own, shared, colours)
	for name, (cell, xoffs, yoffs) in sprites.items():
		if name.startswith("terminal_"):
			sprites[name] = without_stray_glass(cell), xoffs, yoffs
	return sprites


def polish(name: str, tries: int, work: Path) -> None:
	if not name.startswith("crane_"):
		raise SystemExit(f"{name}: only the crane sheets have a polish prompt")
	polish_sheet(name, tries, work)


airport_art.SHEETS = SHEETS
airport_art.POLISH_PROMPT = CRANE_POLISH_PROMPT
airport_art.POLISH_MATCH = CRANE_POLISH_MATCH
airport_art.polish = polish
airport_art.BUILDING_PROMPT = PORT_PROMPT
airport_art.GLASS = GLASS
airport_art.COMPANY = MIDDLE_COMPANY
airport_art.cut_buildings = cut_buildings
airport_art.BUILDING_SLOTS = [*airport_art.BUILDING_SLOTS, *RED]
airport_art.MATCH_BASE_SET = True

if __name__ == "__main__":
	airport_art.main()
