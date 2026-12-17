# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Sends a mockup to Gemini for redraws: `INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run gemini_draw.py <name> <count> [seedream]`.

Seedream draws instead of Gemini when named. The mockup goes at 8x, with the picture its style names as the style reference. Candidates go to
<work>/gemini/<name>_<n>.png and the calls' costs to <work>/gemini_ledger.jsonl.
"""
import sys
from pathlib import Path

from PIL import Image

import buildersyard
import clothingfactory
import civic
import cottonfarm
import fishfarm
import gemini_api
import page
import stores
import vehicles

MOCKUPS = {mockup.name: mockup for mockup in (cottonfarm.MOCKUP, clothingfactory.MOCKUP, fishfarm.MOCKUP, *stores.MOCKUPS, *civic.MOCKUPS, *buildersyard.MOCKUPS, *vehicles.MOCKUPS)}
ART = Path(__file__).resolve().parent.parent.parent / "art"


def main() -> None:
	name, count = sys.argv[1], int(sys.argv[2])
	model = gemini_api.SEEDREAM if sys.argv[3:] == ["seedream"] else gemini_api.GEMINI
	mockup = MOCKUPS[name]
	if getattr(mockup, "source", ""):
		raise SystemExit(f"{name} is cut from {mockup.source}'s picture, so it needs no drawing")
	out = page.WORK / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	# An option's name holds its vehicle's folder, as in big_bus/modern.
	(out / name).parent.mkdir(parents=True, exist_ok=True)
	scene = mockup.scene()
	reference = scene.resize((scene.width * 8, scene.height * 8), Image.NEAREST)
	reference.save(out / f"{name}_reference.png")
	style = Image.open(ART / mockup.style).convert("RGB")
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{name}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + count):
		gemini_api.redraw(mockup.prompt, [reference, style], out / f"{name}_{n}.png", page.WORK / "gemini_ledger.jsonl", "4:3", model=model)


if __name__ == "__main__":
	main()
