# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Sends Gemini a bus or truck yard sketched on OpenGFX's road, two bays wide, for yard_sprites.py to cut.

`INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run yard_mockup.py draw <kind> <facing> <picture> <count>` saves the
reference as <work>/gemini/yard_<kind>_<facing>_<picture>_reference.png, sends it with the kind's prompt and saves
<work>/gemini/yard_<kind>_<facing>_<picture>_<n>.png beside a copy of its reference, _reference_<n>.png. A count of 0
writes only the reference. `pick <kind> <facing>
<picture> <n>` copies picture n and its reference to art/deep_bays/yards/<kind>/<facing>/<picture>/, where the cut reads
them.
"""
import argparse
import os
import shutil
import sys
from pathlib import Path

from bay_sprites import BACKDROP_NAME
from yard_sprites import (
	BAYS,
	FACINGS,
	KINDS,
	PICTURES,
	Layout,
	picture_dir,
	reference,
	shed_height,
	street_word,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api

COMMON = (
	"This picture shows a {kind} loading yard from the video game OpenTTD, seen from above in the game's 2:1 isometric "
	"view, on a plain {backdrop} background. The yard is two dead-end bays side by side, each a piece of straight road "
	"{length} long: grey asphalt with a dashed white centre line. {vehicles} drive in from the open end at the {street} "
	"and stop nose to tail. Raised concrete platforms, one step up from the asphalt, run along both sides of each bay, "
	"sketched as pale grey slabs. Redraw the sketch as clean, tidy pixel-art in the game's style: the asphalt keeps the "
	"road's fine grain and centre line, the platforms are pale concrete with a crisp kerb face where they step down to "
	"the asphalt. {look} Every piece stands exactly where it is sketched, at the sketched size. Keep the tiles' size "
	"and place in the picture, the view angle and the plain flat {backdrop} background. Add nothing else: no vehicles, "
	"people, shadows, text, borders, extra roads, tiles or grass. No British road markings or signs. Draw at full "
	"resolution with crisp edges, not as chunky pixel blocks."
)
FENCE = (
	"Along the outer edge of the platform toward the {left} runs a low chain-link wire fence on thin dark posts, the "
	"bays' whole length."
)
SHEDS = {
	"full": "The shed is a full storey tall, as sketched.",
	"dock": "The shed is low, only as tall as a dock door, as sketched, so the bays behind it stay in view.",
}
LOOKS = {
	"truck": (
		"The lanes carry no markings but the road's own centre line. On the platform between the two bays stands one "
		"tall street lamp a tile: a thin grey pole, a warm yellow lamp head, unlit with no glow, and a small square sign "
		"plate on the pole in one plain even bright red. Short yellow and black striped bollards stand at the platforms' "
		"ends by the open end, and in a row on a low kerb across each bay's dead end at the {head}. On the platform "
		"between the two bays, across from each lamp, where sketched, two wooden pallets a tile, each loaded with a neat stack of square "
		"crates, orange crates on one and light blue crates on the other. Along the outer edge of the platform toward "
		"the {right}, the bays' whole length, stands a long industrial freight shed of corrugated metal painted bright "
		"warm signal yellow, scuffed and dirty near the ground, with dark grey roll-up dock doors facing the lane, every "
		"door shut, and a flat roof in one plain even bright red. {shed} {fence} The shed roof and the sign plates are "
		"the only red."
	),
	"bus": (
		"A dotted yellow line of small square dots runs along each bay's lane beside its platform toward the {right}. "
		"Across each bay's dead end at the {head} a platform joins its two side platforms, so platform rings each bay on "
		"three sides. Neither bay is open at the {head}: a raised concrete platform as high as the side ones crosses both "
		"lanes there, and the asphalt stops at its kerb. On each bay's platform toward the {right} stands one slim modern "
		"bus shelter a tile: a dark grey frame, clear glass walls with a pale blue tint, a wooden bench inside and a flat "
		"roof in one plain even bright red. Its end wall sketched orange holds a brightly lit advertising poster glowing "
		"in warm orange and yellow with a colourful picture. Before each shelter, where sketched, a low grey concrete "
		"planter box full of scarlet and orange flowers among green leaves. Beside each shelter stands a bus stop sign: "
		"a thin grey pole with a square plate in the same plain bright red showing a simple white bus. {fence} The "
		"shelter roofs and the sign plates are the only plain bright red."
	),
}
VEHICLES = {"bus": "Buses", "truck": "Trucks"}
LENGTHS = {1: "one tile", 3: "three tiles"}
# Without it Gemini lengthened or enlarged most 1-tile yards past what the cut can place.
ONE_TILE = (
	" The yard is exactly one tile long and no longer: the bays, platforms and shed end where the sketch ends, and the "
	"whole yard keeps the sketched size and place in the picture, not enlarged or moved."
)


def prompt(kind: str, facing: str, picture: str) -> str:
	layout = Layout(facing, BAYS, PICTURES[picture])
	corners = {name: street_word(layout, step) for name, step in (("street", (-1, 0)), ("head", (1, 0)), ("left", (0, -1)), ("right", (0, 1)))}
	fence = FENCE.format(**corners)
	look = LOOKS[kind].format(shed=SHEDS[shed_height(facing)], fence=fence, **corners)
	text = COMMON.format(kind=kind, backdrop=BACKDROP_NAME, length=LENGTHS[layout.depth], vehicles=VEHICLES[kind], street=corners["street"], look=look)
	return text + (ONE_TILE if layout.depth == 1 else "")


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	commands = parser.add_subparsers(dest="command", required=True)
	for name in ("draw", "pick"):
		command = commands.add_parser(name)
		command.add_argument("kind", choices=KINDS)
		command.add_argument("facing", choices=FACINGS)
		command.add_argument("picture", choices=sorted(PICTURES))
		command.add_argument("count" if name == "draw" else "n", type=int)
	args = parser.parse_args()
	work = Path(os.environ["INDSETS_WORK"])
	out = work / "gemini"
	stem = f"yard_{args.kind}_{args.facing}_{args.picture}"
	if args.command == "pick":
		folder = picture_dir(args.kind, args.facing, args.picture)
		folder.mkdir(parents=True, exist_ok=True)
		shutil.copyfile(out / f"{stem}_{args.n}.png", folder / "gemini_picked.png")
		shutil.copyfile(out / f"{stem}_reference_{args.n}.png", folder / "reference.png")
		return
	out.mkdir(parents=True, exist_ok=True)
	sketch = reference(args.kind, args.facing, PICTURES[args.picture])
	sketch.save(out / f"{stem}_reference.png")
	text = prompt(args.kind, args.facing, args.picture)
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in out.glob(f"{stem}_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + args.count):
		sketch.save(out / f"{stem}_reference_{n}.png")
		gemini_api.redraw(text, [sketch], out / f"{stem}_{n}.png", work / "gemini_ledger.jsonl", "16:9")


if __name__ == "__main__":
	main()
