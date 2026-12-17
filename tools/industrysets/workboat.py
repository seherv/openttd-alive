# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The fish farm workboat's art: `INDSETS_WORK=<dir> uv run workboat.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A 15 m aluminium catamaran workboat as Norwegian yards build them for salmon farms, with its wheelhouse forward and a
deck crane behind it (ship_art.py). It carries only the farm's crew, so both rows draw the same boat. The cut places
each view in the Sunk Rock Ferry's boxes with its wake, as the crew boat does. The pick it was cut from is
art/ships/workboat_picked.png.
"""
from dataclasses import replace

import ship_art
from vehicles import Face, Part

WHITE = (236, 236, 230)
DECK = (120, 122, 120)
FENDER = (36, 36, 38)
WINDOW = (44, 48, 54)
CRANE = (240, 176, 30)
TUNNEL = (28, 30, 34)
# 15 m against the crew boat's 27 m drawn 12 units long, made a little longer so the crane still reads at game scale.
LENGTH_SCALE = 9 / 14

PROMPT = """Isometric pixel art of one small fish farm workboat, a 15 metre aluminium catamaran as Norwegian yards build them for salmon farms, shown sailing in five directions, twice: the same boat on the top row and on the bottom row. Drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same boat sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen, the boat lying level, a pure side view with its bow pointing straight right and no tilt), down and to the right, and straight toward the camera (its bow seen). Keep every boat where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the boats: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- Two short wide bright green hulls side by side, a catamaran, joined by a wide flat gray work deck. Seen from the bow or the stern, the dark tunnel between the two hulls shows under the deck.
- A thick black rubber fender all round the hull at deck level, thickest across the bow.
- At the bow, a small white wheelhouse with dark windows all round and a short white mast. The bow is the end with the wheelhouse: at the top of the first view, the upper right end of the second, the right end of the third, the lower right end of the fourth and the bottom of the fifth.
- Just behind the wheelhouse, a bright yellow knuckle boom deck crane, folded down along the deck toward the stern.
- The rest of the deck behind it open and flat.
- Both rows are the same boat, identical.

Paint both hulls in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a small fish farm workboat (a 15 metre aluminium catamaran) in five directions, the same boat on both rows, drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each boat in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each boat stands, which way it faces and where its parts are. From left to right each row shows the boat sailing straight away from the camera (its open stern deck nearest the camera), up and to the right, to the right, down and to the right, and straight toward the camera (its wheelhouse nearest the camera, at the bottom).

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- Two short wide bright green hulls joined by a flat gray deck, the dark tunnel between them seen from the bow and stern.
- A black rubber fender all round at deck level.
- The small white wheelhouse at the bow with dark windows and a short mast.
- The yellow knuckle boom crane just behind it, folded along the deck.

Keep the hulls the same bright green in light and shaded tones of that one green, used nowhere else. The background stays flat pure blue (#0000FF) everywhere outside the boats, with no water, wake or shadows, and no blue on the boats. No text."""


def shortened(part: Part) -> Part:
	"""The part with its lengths along the heading, its side faces' too, times LENGTH_SCALE."""
	details = [replace(face, a0=face.a0 * LENGTH_SCALE, a1=face.a1 * LENGTH_SCALE) if face.side in ("left", "right") else face
		for face in part.details]
	return replace(part, s0=part.s0 * LENGTH_SCALE, s1=part.s1 * LENGTH_SCALE, details=details)


def workboat(loaded: bool) -> list[Part]:
	"""The catamaran's boxes, s along the heading and t to starboard, drawn 14 units long and shortened to 15 m."""
	del loaded
	deck = 3.0
	hulls = [Part(-7, 6.4, t0, t1, 0, deck, True, DECK, [
		Face("right", -7, 6.4, deck - 0.5, deck, FENDER), Face("left", -7, 6.4, deck - 0.5, deck, FENDER),
		Face("back", t0, t1, deck - 0.5, deck, FENDER),
	]) for t0, t1 in ((-2.9, -1.4), (1.4, 2.9))]
	tunnel = Part(-7, 6.4, -1.4, 1.4, 0, 1.8, False, TUNNEL)
	bridge_deck = Part(-7, 6.4, -1.4, 1.4, 1.8, deck, True, DECK, [Face("back", -1.4, 1.4, deck - 0.5, deck, FENDER)])
	fender = Part(6.4, 7, -2.8, 2.8, 0.6, deck + 0.2, False, FENDER)
	wheelhouse = Part(2.4, 6.0, -2.0, 2.0, deck, deck + 3.4, False, WHITE, [
		Face("front", -1.8, 1.8, deck + 2.0, deck + 3.0, WINDOW), Face("right", 2.6, 5.8, deck + 2.0, deck + 3.0, WINDOW),
		Face("left", 2.6, 5.8, deck + 2.0, deck + 3.0, WINDOW), Face("back", -1.8, 1.8, deck + 2.0, deck + 3.0, WINDOW),
	])
	mast = Part(4.0, 4.5, -0.25, 0.25, deck + 3.4, deck + 5.6, False, WHITE)
	crane_post = Part(0.6, 2.0, -0.7, 0.7, deck, deck + 2.6, False, CRANE)
	crane_boom = Part(-4.6, 1.4, -0.4, 0.4, deck + 1.8, deck + 2.6, False, CRANE)
	return [shortened(part) for part in (*hulls, tunnel, bridge_deck, fender, wheelhouse, mast, crane_post, crane_boom)]


ART = ship_art.ShipArt("workboat", workboat, "sunk_rock_ferry",
	("sunk_rock_ferry", "harbour_point_utility_vessel", "cape_spear_trawler"), PROMPT, REFINE_PROMPT, fit_views=True,
	wake_reach=4)

if __name__ == "__main__":
	ship_art.main(ART)
