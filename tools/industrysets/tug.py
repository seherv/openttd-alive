# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The harbour tug's art:
`INDSETS_WORK=<dir> uv run tug.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A 28 m azimuth stern drive harbour tug like the Damen ASD Tug 2811, which the game sends in pairs to berth big ships
(ship_art.py). It carries only its crew, so both rows draw the same tug and the loaded states copy the empty ones. The
cut places each view in the Sunk Rock Ferry's boxes with the ferry's wake. The pick it was cut from is
art/ships/tug_picked.png.
"""
import ship_art
from vehicles import Face, Part

WHITE = (236, 236, 230)
DECK = (140, 62, 44)
FENDER = (36, 36, 38)
WINDOW = (44, 48, 54)
WINCH = (238, 190, 30)
MAST = (226, 112, 30)
SOOT = (40, 40, 42)

PROMPT = """Isometric pixel art of one modern harbour tug, a 28 metre azimuth stern drive tug like a Damen ASD Tug 2811, shown sailing in five directions, twice: the same tug on the top row and on the bottom row. Drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same tug sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen, the tug lying level, a pure side view with its bow pointing straight right and no tilt), down and to the right, and straight toward the camera (its bow seen). Keep every tug where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the tugs: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- A short, wide, sturdy bright green hull with a red brown deck, much wider for its length than a normal ship, and low bright green bulwarks round the aft deck.
- Thick black rubber fenders: a big one across the whole bow and one across the stern, where the guide's black blocks are, and a thick black fender band along both sides at deck level.
- Forward of the middle: a white deckhouse, and on it a tall white wheelhouse with a band of dark windows all round, and an orange mast on its roof. The bow is the end with the deckhouse close to it: at the top of the first view, the upper right end of the second, the right end of the third, the lower right end of the fourth and the bottom of the fifth.
- Two short black exhaust stacks at the back of the deckhouse.
- The first and fifth views are the two ends of the tug and look different. The first view shows the stern: the open deck with the yellow winch nearest the camera, at the bottom, and the wheelhouse behind it. The fifth view shows the bow: the big black bow fender across its bottom, the white wheelhouse front with its dark windows right above it, and no yellow at all, since the winch is hidden behind the wheelhouse.
- Aft: the open red brown towing deck with a yellow towing winch drum on it.
- Every one of the five views shows the white wheelhouse: in the fourth view (down and to the right) it stands at the lower right end, nearest the camera, and the open deck with the yellow winch at the upper left end.
- Both rows are the same tug, identical.

Paint the hull and bulwarks in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a modern harbour tug (a 28 metre azimuth stern drive tug) in five directions, the same tug on both rows, drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each tug in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each tug stands, which way it faces and where its parts are. From left to right each row shows the tug sailing straight away from the camera (its open stern deck with the yellow winch nearest the camera, the white wheelhouse farther up), up and to the right, to the right, down and to the right, and straight toward the camera (its black bow fender and white wheelhouse nearest the camera, at the bottom). Fix any view of the first image that faces another way than the guide: the fourth view, down and to the right, shows the wheelhouse at its lower right end and the open deck with the yellow winch at its upper left end. The fifth view, straight toward the camera, is not the first view again: it shows the bow, with the big black bow fender across its bottom and the wheelhouse front with its dark windows just above it, and the yellow winch is hidden behind the wheelhouse.

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- A short wide bright green hull with a red brown deck and low bright green bulwarks round the aft deck.
- Thick black fenders across the bow and the stern and a thick black fender band along both sides.
- The white deckhouse and the tall white wheelhouse on it with dark windows all round and an orange mast, forward of the middle, with two short black exhaust stacks behind it.
- The open red brown aft deck with a yellow winch drum.

Keep the hull and bulwarks the same bright green in light and shaded tones of that one green, used nowhere else. The background stays flat pure blue (#0000FF) everywhere outside the tugs, with no water, wake or shadows, and no blue on the tugs. No text."""


def tug(loaded: bool) -> list[Part]:
	"""The tug's boxes, s along the heading and t to starboard, 12.8 units long with its fenders and 5 wide, by the crew boat's 12 for 27 m."""
	del loaded
	deck = 3.6
	hull = Part(-5.8, 4.8, -2.5, 2.5, 0, deck, True, DECK, [
		Face("right", -5.8, 4.8, deck - 0.7, deck, FENDER), Face("left", -5.8, 4.8, deck - 0.7, deck, FENDER),
	])
	bow = Part(4.8, 5.8, -1.9, 1.9, 0, deck + 0.4, True, DECK, [
		Face("right", 4.8, 5.8, deck - 0.3, deck + 0.4, FENDER), Face("left", 4.8, 5.8, deck - 0.3, deck + 0.4, FENDER),
	])
	bow_fender = Part(5.8, 6.4, -1.6, 1.6, 0.8, deck + 0.4, False, FENDER)
	stern_fender = Part(-6.4, -5.8, -2.3, 2.3, 0.8, deck, False, FENDER)
	# Company coloured bulwarks round the aft deck, since seen from above the deck hides most of the hull's sides.
	bulwarks = [Part(-5.8, -1.2, t0, t1, deck, deck + 0.7, True) for t0, t1 in ((-2.5, -2.2), (2.2, 2.5))]
	bulwarks.append(Part(-5.8, -5.5, -2.2, 2.2, deck, deck + 0.7, True))
	deckhouse = Part(-1.2, 3.8, -2.0, 2.0, deck, deck + 1.8, False, WHITE, [
		Face("right", -0.8, 3.4, deck + 0.7, deck + 1.2, WINDOW), Face("left", -0.8, 3.4, deck + 0.7, deck + 1.2, WINDOW),
	])
	wheelhouse = Part(0.6, 3.4, -1.8, 1.8, deck + 1.8, deck + 4.2, False, WHITE, [
		Face("front", -1.6, 1.6, deck + 2.6, deck + 3.6, WINDOW), Face("right", 0.8, 3.2, deck + 2.6, deck + 3.6, WINDOW),
		Face("left", 0.8, 3.2, deck + 2.6, deck + 3.6, WINDOW), Face("back", -1.6, 1.6, deck + 2.6, deck + 3.6, WINDOW),
	])
	mast = Part(1.6, 2.1, -0.25, 0.25, deck + 4.2, deck + 6.4, False, MAST)
	stacks = [Part(-1.0, -0.3, t, t + 0.6, deck + 1.8, deck + 3.0, False, SOOT) for t in (-1.6, 1.0)]
	winch = Part(-3.6, -2.4, -1.2, 1.2, deck, deck + 1.0, False, WINCH)
	return [hull, bow, bow_fender, stern_fender, *bulwarks, deckhouse, wheelhouse, mast, *stacks, winch]


ART = ship_art.ShipArt("tug", tug, "sunk_rock_ferry",
	("sunk_rock_ferry", "harbour_point_utility_vessel", "cape_spear_trawler"), PROMPT, REFINE_PROMPT, fit_views=True,
	wake_reach=4)

if __name__ == "__main__":
	ship_art.main(ART)
