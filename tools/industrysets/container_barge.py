# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The container barge's art:
`INDSETS_WORK=<dir> uv run container_barge.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A 110 m Rhine container barge of 208 TEU, its wheelhouse and living quarters aft, empty on the top row and stacked with
containers in mixed colours on the bottom (ship_art.py, docs/design/river-barges.md). The cut places each view in the
Duisburg Large Motor Barge's boxes, the same 110 m hull cut from SHARK, with its wake. The pick it was cut from is
art/ships/container_barge_picked.png.
"""
import ship_art
from vehicles import Face, Part

WHITE = (236, 236, 230)
DECK = (140, 62, 44)
BOOT = (104, 28, 26)
HOLD = (66, 48, 38)
WINDOW = (44, 48, 54)
SOOT = (40, 40, 42)
MAST = (226, 112, 30)
# Container colours, no green (company colour) and no blue (the transparent background).
CONTAINERS = [(196, 52, 40), (232, 150, 40), (226, 196, 60), (214, 214, 206), (176, 44, 112), (150, 104, 64),
	(150, 150, 146), (124, 40, 36)]
BOW = 16.5
STERN = -19.5
HOLD_AFT = -14.4
HOLD_FORE = 15.6
BEAM = 3.1
DECK_Z = 2.8
TIER = 1.15
BAYS = 8
TIERS_BY_BAY = (2, 3, 3, 3, 3, 3, 3, 2)

PROMPT = """Isometric pixel art of one modern Rhine container barge, a 110 metre European inland motor barge carrying containers, shown sailing in five directions, twice: empty on the top row and stacked with containers on the bottom row. Drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same barge sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen, the barge lying level, a pure side view with its bow pointing straight right and no tilt), down and to the right, and straight toward the camera (its bow seen). Keep every barge where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the barges: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- A long, low, narrow bright green hull with a dark red band at the waterline and a red brown deck edge.
- At the stern, the end with the white buildings: a white block of living quarters, and on it a tall white wheelhouse with a band of dark windows all round, standing higher than the containers, a short orange mast and a short black exhaust stack. The stern is at the bottom of the first view, the lower left end of the second, the left end of the third, the upper left end of the fourth and the top of the fifth.
- At the bow, the pointed front end, a short raised forecastle deck.
- Between them, the long open cargo hold with low bright green walls (hatch coamings) along both sides.
- Top row: the hold empty, its dark rusty floor seen from above.
- Bottom row: the hold stacked full of shipping containers, two and three high, in mixed colours: red, orange, yellow, white, grey, dark red and brown boxes side by side, each container a clear box with darker ends, like a real container barge on the Rhine.
- Both rows are the same barge: everything but the hold's load is identical between the rows.

Paint the hull and the hold walls in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a modern Rhine container barge (a 110 metre inland motor barge) in five directions, empty on the top row and stacked with containers on the bottom row, drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each barge in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each barge stands, which way it faces and where its parts are. From left to right each row shows the barge sailing straight away from the camera (its white wheelhouse at the stern nearest the camera, at the bottom), up and to the right, to the right, down and to the right, and straight toward the camera (its pointed bow nearest the camera, at the bottom, the white wheelhouse at the far top). Fix any view of the first image that faces another way than the guide.

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- A long low bright green hull with a dark red band at the waterline.
- At the stern the white living quarters and the tall white wheelhouse with dark windows all round, an orange mast and a black exhaust stack.
- A short raised forecastle at the pointed bow.
- The long open hold with low bright green walls along both sides.
- Top row: the hold empty, its dark rusty floor seen. Bottom row: the hold stacked with shipping containers two and three high in mixed colours, red, orange, yellow, white, grey, dark red and brown, each a clear box. Nothing else differs between the rows.

Keep the hull and hold walls the same bright green in light and shaded tones of that one green, used nowhere else. The background stays flat pure blue (#0000FF) everywhere outside the barges, with no water, wake or shadows, and no blue on the barges. No text."""


def containers() -> list[Part]:
	"""The load: three rows of 40 foot boxes across the hold, two or three tiers by bay, in colours that never repeat side by side."""
	bay = (HOLD_FORE - HOLD_AFT) / BAYS
	out = []
	for n, tiers in enumerate(TIERS_BY_BAY):
		s0 = HOLD_AFT + n * bay + 0.1
		for side, (t0, t1) in enumerate(((-2.7, -0.95), (-0.85, 0.85), (0.95, 2.7))):
			for tier in range(tiers):
				colour = CONTAINERS[(3 * n + 5 * side + 2 * tier) % len(CONTAINERS)]
				z0 = DECK_Z + 0.2 + tier * TIER
				out.append(Part(s0, s0 + bay - 0.2, t0, t1, z0, z0 + TIER - 0.08, False, colour))
	return out


def container_barge(loaded: bool) -> list[Part]:
	"""The barge's boxes, 36 units long to draw at the Duisburg barge's length: s along the heading, t to starboard."""
	boot = 0.7
	hull = Part(STERN, BOW, -BEAM, BEAM, 0, DECK_Z, True, DECK, [
		Face("right", STERN, BOW, 0, boot, BOOT), Face("left", STERN, BOW, 0, boot, BOOT), Face("back", -BEAM, BEAM, 0, boot, BOOT),
	])
	bow = Part(BOW, BOW + 2.2, -2.1, 2.1, 0, DECK_Z + 0.6, True, DECK, [
		Face("right", BOW, BOW + 2.2, 0, boot, BOOT), Face("left", BOW, BOW + 2.2, 0, boot, BOOT),
		Face("front", -2.1, 2.1, 0, boot, BOOT),
	])
	forecastle = Part(HOLD_FORE + 0.2, BOW, -BEAM, BEAM, DECK_Z, DECK_Z + 0.6, True, DECK)
	hold = Part(HOLD_AFT, HOLD_FORE, -2.75, 2.75, DECK_Z, DECK_Z + 0.1, True, HOLD)
	# Company coloured hatch coamings round the hold, since seen from above the deck and hold hide most of the hull's sides.
	coamings = [Part(HOLD_AFT, HOLD_FORE, t0, t1, DECK_Z, DECK_Z + 1.0, True) for t0, t1 in ((-3.0, -2.75), (2.75, 3.0))]
	coamings += [Part(s0, s1, -3.0, 3.0, DECK_Z, DECK_Z + 1.0, True) for s0, s1 in ((HOLD_AFT - 0.25, HOLD_AFT),
		(HOLD_FORE, HOLD_FORE + 0.25))]
	quarters = Part(STERN, HOLD_AFT - 0.4, -BEAM, BEAM, DECK_Z, DECK_Z + 1.8, False, WHITE, [
		Face("right", STERN + 0.6, HOLD_AFT - 1.0, DECK_Z + 0.7, DECK_Z + 1.2, WINDOW),
		Face("left", STERN + 0.6, HOLD_AFT - 1.0, DECK_Z + 0.7, DECK_Z + 1.2, WINDOW),
	])
	wheelhouse = Part(HOLD_AFT - 3.2, HOLD_AFT - 0.6, -2.4, 2.4, DECK_Z + 1.8, DECK_Z + 4.6, False, WHITE, [
		Face("front", -2.2, 2.2, DECK_Z + 3.4, DECK_Z + 4.2, WINDOW), Face("right", HOLD_AFT - 3.0, HOLD_AFT - 0.8, DECK_Z + 3.4,
			DECK_Z + 4.2, WINDOW), Face("left", HOLD_AFT - 3.0, HOLD_AFT - 0.8, DECK_Z + 3.4, DECK_Z + 4.2, WINDOW),
		Face("back", -2.2, 2.2, DECK_Z + 3.4, DECK_Z + 4.2, WINDOW),
	])
	mast = Part(HOLD_AFT - 2.2, HOLD_AFT - 1.8, -0.2, 0.2, DECK_Z + 4.6, DECK_Z + 6.2, False, MAST)
	stack = Part(STERN + 0.6, STERN + 1.4, -0.4, 0.4, DECK_Z + 1.8, DECK_Z + 3.0, False, SOOT)
	parts = [hull, bow, forecastle, hold, *coamings, quarters, wheelhouse, mast, stack]
	return parts + containers() if loaded else parts


def is_cargo(part: Part) -> bool:
	"""The hold floor and the containers, the parts that differ between the rows."""
	return part.top == HOLD or part.top in CONTAINERS


# 16:9 like the default, since Seedream spreads a wider guide's rows to fill its 16:9 picture and the cut then misses them.
LAYOUT = ship_art.Layout((400, 225), {"N": 14, "NE": 88, "E": 200, "SE": 312, "S": 386}, {"empty": 95, "full": 200})

ART = ship_art.ShipArt("container_barge", container_barge, "big_barge",
	("big_barge", "europa_barge", "whitgift_freight_barge"), PROMPT, REFINE_PROMPT, is_cargo, fit_views=True, layout=LAYOUT)

if __name__ == "__main__":
	ship_art.main(ART)
