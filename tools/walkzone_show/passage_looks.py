# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "pillow"]
# ///
"""Sends Gemini a 2x shot of Pradingtown with its passage plots cleared, to repaint them as footpath plots in one look each.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run passage_looks.py <scene> <out dir> <look>...` saves one picture a
look as <out dir>/look_<look>.png and refuses a look whose picture exists. art/passages/scene_2x.png is the standing
save at 2x zoom on 100,600 after `peeps_walkpairs passages need 4 4` and `peeps_walkpairs passages clear` (walk-passages
branch), cropped to 260,10 1400x1050.
"""
import argparse
import os
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api

COMMON = (
	"This is a screenshot from the video game OpenTTD in its 2:1 isometric pixel-art view, zoomed in. It shows part of "
	"a town in continental Europe: streets with pavements, junctions with zebra stripes, and blocks of small houses. "
	"In a few places a single house plot, or two plots in a row, is bare brown ground where a house was cleared. Each "
	"bare plot runs through its block from a street on one side to a street or open ground on the other. Repaint every "
	"bare plot as a public footpath that anyone can walk into from any side. {look} The plot is open on all four sides: "
	"no wall, fence or hedge along any of its edges, so it never reads as a private garden. Where it meets a street "
	"pavement stands one small round blue sign with a white adult and child walking, the continental European footpath "
	"sign. Everything stays inside the bare plot's own tile. Keep everything else exactly as it is: every house, "
	"street, pavement, tree, vehicle, station sign and tile in its place, the view angle and the framing. Add nothing "
	"outside the bare plots: no text or lettering, no people, no new buildings or roads. Match the game's pixel-art "
	"style with crisp edges."
)
LOOKS = {
	"paved": (
		"The whole plot is paved in pale grey slabs a shade lighter than the street pavement, with a band of darker "
		"slabs marking the way straight through along the plot's long way, two small trees in square tree grates near "
		"its corners, and one slim black lamp post."
	),
	"lawn": (
		"A lawn crossed by two pale paved paths that meet in its middle, one along the plot's long way and one across "
		"it, so the plot opens to every side, with one slim black lamp post and a wooden bench beside the crossing."
	),
	"bollards": (
		"A pale paved path as wide as a pavement along the plot's long way, short grass verges either side running "
		"straight up to the neighbouring gardens with no edging, a pair of short black bollards at each street end "
		"keeping cars out, and one slim black lamp post."
	),
}


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("scene", type=Path)
	parser.add_argument("out_dir", type=Path)
	parser.add_argument("looks", nargs="+", choices=sorted(LOOKS))
	args = parser.parse_args()
	ledger = Path(os.environ["INDSETS_WORK"]) / "gemini_ledger.jsonl"
	outs = {look: args.out_dir / f"look_{look}.png" for look in args.looks}
	drawn = [out.name for out in outs.values() if out.exists()]
	if drawn:
		raise SystemExit(f"already drawn, move first: {', '.join(drawn)}")
	scene = Image.open(args.scene).convert("RGB")
	aspect = "4:3" if scene.width * 3 >= scene.height * 4 else "1:1"
	for look, out in outs.items():
		prompt = COMMON.format(look=LOOKS[look])
		gemini_api.redraw(prompt, [scene], out, ledger, aspect, "2K")


if __name__ == "__main__":
	main()
