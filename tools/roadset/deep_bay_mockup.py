# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "pillow"]
# ///
"""Sends Gemini the DeepBayShow scene at 2x zoom to repaint its truck and bus spurs as deep bays in one look each.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run deep_bay_mockup.py <look>...` sends art/deep_bays/scene_2x.png
(shot by deep_bay_show/shots.py) with each look's prompt. It saves one picture a look as art/deep_bays/look_<look>.png.
Costs log to <work>/gemini_ledger.jsonl. A look whose picture exists is refused, so move it first to redraw.
"""
import argparse
import os
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api

ART = Path(__file__).resolve().parents[2] / "art/deep_bays"
COMMON = (
	"This is a screenshot from the video game OpenTTD in its 2:1 isometric pixel-art view. The game is set in "
	"continental Europe and traffic drives on the right. A straight two-lane country road runs from the top right to "
	"the bottom left across grass. Off its near side, toward the viewer, are five dead-end spurs. On the right, three "
	"side by side, each 3 tiles deep, where articulated lorries stand; on the left, two side by side, each 2 tiles "
	"deep, where buses stand. Each spur is a deep bay: a loading yard where vehicles drive in from the road and load "
	"nose to tail, its dead end nearest the viewer. Right now the spurs are drawn as plain road with roadside stop "
	"furniture. Repaint them as deep bays. {look} Everything between bays stands on the light strips along each "
	"spur's edges inside its own tiles, where the pavement is now, and each lane stays as wide as it is. The yard "
	"floor is exactly the road's own grey asphalt and kerb, with no change of colour or surface between the road and "
	"the yards. Bay markings follow the game's road stops: a dotted yellow line for the bus bays and a dashed yellow "
	"line for the lorry bays. Keep everything else exactly as it is: every tile's size and place, the road and its "
	"crossings, the grass, every vehicle exactly where it stands, in its own colours and fully visible, the view angle "
	"and the framing. Add only the yards' lines and furniture: no text or lettering, no people, no extra vehicles, "
	"roads or buildings beyond those described, and no British road markings or signs. Match the game's pixel-art "
	"style with crisp edges."
)
PLATFORMS = (
	"Raised concrete loading platforms, a step up from the asphalt at the height of a lorry's floor, run between the "
	"lorry bays and along the yard's two outer sides, with no walls, doors or buildings on them. A few tall lamp posts "
	"with small blank bay sign plates stand on the platforms, and two or three short yellow and black striped bollards "
	"stand at each platform's end by the road."
)
LOOKS = {
	"docks": (
		"Along the side of each lorry bay toward the top right runs a raised concrete loading dock edge with roll-up "
		"dock doors in a low warehouse wall, and a low warehouse wall stands just past the dead ends nearest the "
		"viewer, low enough that the lorries' fronts stay in view. The bus bays get raised island platforms between "
		"them with glass bus shelters on the islands."
	),
	"open": (
		"No buildings, roofs or shelters at all. Each bay is marked out only by its painted lines on the asphalt. Short "
		"bollards line the strips between bays and a few tall lamp posts stand along them, alike in the lorry yard and "
		"the bus yard."
	),
	"platforms": (
		f"{PLATFORMS} The bus bays get raised island platforms between them with glass bus shelters on the islands."
	),
	"platforms_shed": (
		f"{PLATFORMS} On the grass just past the lorry yard's side toward the top right, along the yard's whole length, "
		"stands a low flat-roofed freight shed one tile deep, its long wall facing the yard lined with roll-up dock "
		"doors that open onto the nearest platform. The bus bays get raised island platforms between them with glass "
		"bus shelters on the islands."
	),
	"sheds": (
		"Narrow raised platforms run between the bays, and a low, thin flat canopy roof on slim posts covers only those "
		"platforms, never the lanes, drawn so the lorries and buses beside and behind it stay in view. The lorry "
		"platforms are loading platforms, the bus platforms have benches."
	),
}


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("looks", nargs="+", choices=sorted(LOOKS))
	args = parser.parse_args()
	ledger = Path(os.environ["INDSETS_WORK"]) / "gemini_ledger.jsonl"
	outs = {look: ART / f"look_{look}.png" for look in args.looks}
	drawn = [out.name for out in outs.values() if out.exists()]
	if drawn:
		raise SystemExit(f"already drawn, move them first: {', '.join(drawn)}")
	with Image.open(ART / "scene_2x.png") as shot:
		scene = shot.convert("RGB")
	# Doubled with no smoothing, so Gemini reads the game's pixels rather than upscaling blur.
	scene_doubled = scene.resize((scene.width * 2, scene.height * 2), Image.Resampling.NEAREST)
	for look, out in outs.items():
		prompt = COMMON.format(look=LOOKS[look])
		gemini_api.redraw(prompt, [scene_doubled], out, ledger, "16:9")


if __name__ == "__main__":
	main()
