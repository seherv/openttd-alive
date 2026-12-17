# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "pillow"]
# ///
"""Repaints 2x shots of a bus and a truck lay-by with a coloured floor and coloured furniture, one picture a level.

The colour round of DESIGN.md U-turns, bus bays and lay-bys, its stop furniture bullets.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run stop_colour_mockup.py [--model seedream] <stop>:<level>...`
reads art/road_stops/colour/<stop>_scene_2x.png (bay_show/shots.py, scenes x1 and semi1) and writes
art/road_stops/colour/mock_<model>_<stop>_<level>.png. A picture that exists is skipped, so move it to redraw.
"""
import argparse
import os
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api

ART = Path(__file__).resolve().parents[2] / "art/road_stops/colour"
COMMON = (
	"This is a screenshot from the video game OpenTTD in its 2:1 isometric pixel-art view, set in continental Europe "
	"with traffic on the right. {scene} {change} Keep everything else exactly as it is: every tile's size and place, "
	"the road and its markings, the grass, trees and buildings, every vehicle exactly where it stands in its own "
	"colours, the view angle and the framing. No text or lettering, no people, no British road markings or signs. "
	"Match the game's pixel-art style with crisp pixel edges and the slight dither and grain of the game's own art."
)
SCENES = {
	"bus": (
		"A town street runs from the top right to the bottom left. At its bus stop the road widens into a bay on each "
		"side, edged by a dotted yellow line, two blue buses stand in the bays, and on the pavement behind each bay "
		"stands a glass bus shelter with a blue roof and a bus sign with a blue plate."
	),
	"truck": (
		"A country road runs from the top right to the bottom left across grass. At its lorry stop the road widens "
		"into a loading bay on each side, edged by a dashed yellow line. A blue lorry stands in the far bay. Beside "
		"each bay stands a small dark green corrugated metal shed with a blue roof and a street lamp, the near one on "
		"the right."
	),
}
GROUNDS = {
	"bus": (
		"Paint the floor of both bus bays, the widened asphalt between the dotted yellow line and the kerb where the "
		"buses stop, in a deep brick red asphalt, as continental cities colour their bus stops. Keep the dotted yellow "
		"line."
	),
	"truck": (
		"Mark the floor of both lorry bays as loading zones: bold yellow diagonal hatching stripes fill each bay's "
		"asphalt between its dashed yellow line and the kerb, and the stripes stay visible around the lorry."
	),
}
# The light level keeps each stop's one main prop, the full level adds the small ones.
FURNITURE = {
	("bus", "light"): (
		"The end wall of each shelter holds a brightly lit advertising poster glowing in warm orange and yellow with a "
		"colourful picture. Nothing else is added. The shelter's glass, frame and blue roof stay as they are."
	),
	("bus", "full"): (
		"The end wall of each shelter holds a brightly lit advertising poster glowing in warm orange and yellow with a "
		"colourful picture, and beside each shelter stand a bright yellow litter bin and a low planter box full of red "
		"and orange flowers. The shelter's glass, frame and blue roof stay as they are."
	),
	("truck", "light"): (
		"Repaint each shed's corrugated metal walls a bright warm signal yellow, keeping its blue roof. Nothing else is "
		"added."
	),
	("truck", "full"): (
		"Repaint each shed's corrugated metal walls a bright warm signal yellow, keeping its blue roof, and beside each "
		"shed stack two or three wooden pallets loaded with orange and light blue crates, with a short yellow and black "
		"striped bollard at each end of the bay."
	),
}
MODELS = {"seedream": gemini_api.SEEDREAM, "gemini": gemini_api.GEMINI}
# Enlarged with no smoothing, so the model reads the game's pixels rather than upscaling blur.
UPSCALE = 5


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--model", choices=sorted(MODELS), default="gemini")
	parser.add_argument("picks", nargs="+", choices=[f"{stop}:{level}" for stop, level in FURNITURE])
	args = parser.parse_args()
	ledger = Path(os.environ["INDSETS_WORK"]) / "gemini_ledger.jsonl"
	for pick in args.picks:
		stop, level = pick.split(":")
		out = ART / f"mock_{args.model}_{stop}_{level}.png"
		if out.exists():
			print(f"{out.name} exists, skipped")
			continue
		with Image.open(ART / f"{stop}_scene_2x.png") as shot:
			scene = shot.convert("RGB")
		scene_big = scene.resize((scene.width * UPSCALE, scene.height * UPSCALE), Image.Resampling.NEAREST)
		change = f"{GROUNDS[stop]} {FURNITURE[(stop, level)]} The vehicles stay exactly as they are."
		prompt = COMMON.format(scene=SCENES[stop], change=change)
		gemini_api.redraw(prompt, [scene_big], out, ledger, "16:9", model=MODELS[args.model])


if __name__ == "__main__":
	main()
