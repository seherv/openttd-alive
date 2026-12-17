# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Sends Gemini a drive-through bus or truck stop on OpenGFX's straight road with a look's bus bay sketched on, for bay_sprites.py to cut.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run bay_mockup.py <look> <axis> <count>` draws three tiles of the
road along the axis at bay_sprites.REFERENCE_SCALE on bay_sprites.BACKDROP, the stop in the middle with the look's
widening, line and furniture sketched, saves it as <work>/gemini/bay_<look>_<axis>_reference.png, sends it with the
look's prompt and saves <work>/gemini/bay_<look>_<axis>_<n>.png. A count of 0 writes only the reference. Copy the pick
to art/road_stops/<look>/<axis>/gemini_picked.png and the reference to reference.png beside it, since the cut reads the
picture's backdrop from its reference.
"""
import argparse
import os
import sys
from pathlib import Path

from bay_sprites import AXES, BACKDROP_NAME, LOOKS, reference

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api  # noqa: E402

COMMON = (
	"This picture shows three tiles of one straight town road from the video game OpenTTD, seen from above in the "
	"game's 2:1 isometric view, on a plain {backdrop} background: grey asphalt with a dashed white centre line between two "
	"light grey pavements. The middle tile is a {stop} stop. On both sides of the road, the road there is widened into "
	"the pavement as a {stop} bay, sketched with a light kerb line along its new edge, so a stopping {vehicle} pulls "
	"out of its lane into the bay. Redraw the sketch as clean, tidy pixel-art road in the same style and colours as "
	"the rest of the road: the bay is {floor} with the same fine grain as the road, its new kerb edge "
	"looks like the road's existing kerbs, and the pavement left behind it stays light grey. {look} Keep everything "
	"else exactly as it is: the road, its centre line, the pavements, the tiles' size and place in the picture, the "
	"view angle and the plain flat {backdrop} background. Add nothing else: no vehicles, people, shadows, text, borders, "
	"extra roads or tiles. Draw at full resolution with crisp edges, not as chunky pixel blocks."
)
VEHICLES = {"bus": "bus", "truck": "truck"}
FLOORS = {
	"plain": "the same grey asphalt",
	"hatched": "the same grey asphalt",
	"red": "deep brick red asphalt, as continental cities colour their bus stops,",
}


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("look", choices=sorted(LOOKS))
	parser.add_argument("axis", choices=AXES)
	parser.add_argument("count", type=int)
	args = parser.parse_args()
	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	out.mkdir(parents=True, exist_ok=True)
	look = LOOKS[args.look]
	picture = reference(look, args.axis)
	stem = f"bay_{args.look}_{args.axis}"
	picture.save(out / f"{stem}_reference.png")
	prompt = COMMON.format(backdrop=BACKDROP_NAME, look=look.prompt, stop=look.stop, vehicle=VEHICLES[look.stop],
		floor=FLOORS[look.floor])
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{stem}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + args.count):
		gemini_api.redraw(prompt, [picture], out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


if __name__ == "__main__":
	main()
