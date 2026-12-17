# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Draws the tidal flats' sand picture with Seedream (docs/sets-water.md).

  OPENROUTER_KEY_FILE=<file> uv run flats_draw.py <count> <work dir>

Writes <work dir>/sand_<n>.png, a top-down picture of wet rippled sand that flats_art.py cuts.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "industrysets"))

import gemini_api  # noqa: E402

PROMPT = (
	"Top-down view straight from above of a patch of wet tidal sand flat at low tide, filling the whole picture edge to "
	"edge. Fine wave ripples in the sand, small shallow puddles and darker wet patches, a few scattered tiny pale shell "
	"fragments. Warm golden, ochre and honey-brown sand with lighter dry tan ridges and darker brown wet hollows, rich "
	"and colourful, never grey. Even lighting, no shadows, no horizon, no sky, no water body, no objects, no people, "
	"no text. Flat texture, like a seamless game ground texture, medium-small scale detail."
)


def main() -> None:
	count, work = int(sys.argv[1]), Path(sys.argv[2])
	work.mkdir(parents=True, exist_ok=True)
	for n in range(1, count + 1):
		out = work / f"sand_{n}.png"
		if out.exists():
			continue
		gemini_api.redraw(PROMPT, [], out, work / "ledger.jsonl", "1:1", model=gemini_api.SEEDREAM)


if __name__ == "__main__":
	main()
