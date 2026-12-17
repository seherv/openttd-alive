# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The pilot boat's art:
`INDSETS_WORK=<dir> uv run pilotboat.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A 17 m self-righting pilot boat as the Dutch and German pilot stations run, which the game sails a pilot out in to a
big ship at anchor (ship_art.py). Its hull is the pilots' orange and its cabin the company colour, since PILOT on the
wheelhouse is too small to read. Both rows draw the same boat. The cut places each view in the Harbour Point Utility
Vessel's boxes with its wake. The pick it was cut from is art/ships/pilot_boat_picked.png.
"""
import ship_art
from vehicles import Face, Part

ORANGE = (234, 108, 24)
WHITE = (236, 236, 230)
DECK = (120, 122, 120)
FENDER = (36, 36, 38)
WINDOW = (44, 48, 54)

PROMPT = """Isometric pixel art of one modern pilot boat, a 17 metre self-righting pilot boat as the Dutch and German pilot stations run, which takes ship pilots out to big ships, shown sailing in five directions, twice: the same boat on the top row and on the bottom row. Drawn as small ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same boat sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen, the boat lying level, a pure side view with its bow pointing straight right and no tilt), down and to the right, and straight toward the camera (its bow seen). Keep every boat where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the boats: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- A slim fast bright orange hull with a pointed bow and a gray deck, like the orange pilot boats of northern Europe.
- A thick black rubber fender band all round the hull at deck level, where the guide's black blocks are.
- Midships: a low bright green cabin, and at its forward end a taller bright green wheelhouse with large dark windows all round, and a short white mast on the roof. The bow is the pointed end, with a short open foredeck in front of the cabin: at the top of the first view, the upper right end of the second, the right end of the third, the lower right end of the fourth and the bottom of the fifth.
- A short open gray aft deck behind the cabin.
- Both rows are the same boat, identical.

Paint the cabin and wheelhouse, roofs included, in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, keep the hull orange, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a modern pilot boat (a 17 metre self-righting boat with an orange hull) in five directions, the same boat on both rows, drawn as small ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each boat in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each boat stands, which way it faces and where its parts are. From left to right each row shows the boat sailing straight away from the camera (its short aft deck nearest the camera), up and to the right, to the right, down and to the right, and straight toward the camera (its pointed bow nearest the camera, at the bottom). Fix any view of the first image that faces another way than the guide: in the fourth view, down and to the right, the wheelhouse with the mast stands at the lower right end near the pointed bow, and the low cabin and aft deck at the upper left end. The first and fifth views show both sides of the hull alike, with no dark band down one side.

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- A slim bright orange hull with a pointed bow and a gray deck.
- A thick black fender band all round the hull at deck level.
- The low bright green cabin midships, the taller bright green wheelhouse at its forward end with large dark windows all round, and a short white mast.
- A short open foredeck and aft deck.

Keep the cabin and wheelhouse the same bright green in light and shaded tones of that one green, used nowhere else, and the hull orange. The background stays flat pure blue (#0000FF) everywhere outside the boats, with no water, wake or shadows, and no blue on the boats. No text."""


def pilot_boat(loaded: bool) -> list[Part]:
	"""The boat's boxes, s along the heading and t to starboard, 7.6 units long beside the crew boat's 12 for 27 m."""
	del loaded
	deck = 3.0
	hull = Part(-3.8, 2.6, -1.3, 1.3, 0, deck, False, ORANGE, [
		Face("right", -3.8, 2.6, deck - 0.8, deck, FENDER), Face("left", -3.8, 2.6, deck - 0.8, deck, FENDER),
		Face("back", -1.3, 1.3, deck - 0.8, deck, FENDER), Face("top", -3.6, 2.6, -1.0, 1.0, DECK),
	])
	bow = Part(2.6, 3.8, -0.8, 0.8, 0, deck + 0.3, False, ORANGE, [
		Face("right", 2.6, 3.8, deck - 0.5, deck + 0.3, FENDER), Face("left", 2.6, 3.8, deck - 0.5, deck + 0.3, FENDER),
		Face("front", -0.8, 0.8, deck - 0.5, deck + 0.3, FENDER),
	])
	cabin = Part(-2.2, 0.4, -1.1, 1.1, deck, deck + 1.3, True, None, [
		Face("right", -1.8, 0.2, deck + 0.5, deck + 1.0, WINDOW), Face("left", -1.8, 0.2, deck + 0.5, deck + 1.0, WINDOW),
	])
	wheelhouse = Part(0.4, 2.2, -1.1, 1.1, deck, deck + 2.1, True, None, [
		Face("front", -0.9, 0.9, deck + 1.1, deck + 1.8, WINDOW), Face("right", 0.6, 2.0, deck + 1.1, deck + 1.8, WINDOW),
		Face("left", 0.6, 2.0, deck + 1.1, deck + 1.8, WINDOW), Face("back", -0.9, 0.9, deck + 1.4, deck + 1.8, WINDOW),
	])
	mast = Part(0.9, 1.3, -0.2, 0.2, deck + 2.1, deck + 3.6, False, WHITE)
	return [hull, bow, cabin, wheelhouse, mast]


ART = ship_art.ShipArt("pilot_boat", pilot_boat, "harbour_point_utility_vessel",
	("harbour_point_utility_vessel", "sunk_rock_ferry", "cape_spear_trawler"), PROMPT, REFINE_PROMPT, fit_views=True,
	wake_reach=3)

if __name__ == "__main__":
	ship_art.main(ART)
