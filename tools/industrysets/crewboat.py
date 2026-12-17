# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The crew boat's art: `INDSETS_WORK=<dir> uv run crewboat.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A 27 m aluminium crew transfer catamaran like the Damen FCS 2710, which the game sails to offshore platforms (ship_art.py).
It carries only people, so both rows draw the same boat and the loaded states copy the empty ones. The cut places each
view in the Sunk Rock Ferry's boxes with the ferry's wake. The pick it was cut from is art/ships/crew_boat_picked.png.
"""
from dataclasses import replace

import ship_art
from vehicles import Face, Part

WHITE = (236, 236, 230)
DECK = (120, 122, 120)
FENDER = (36, 36, 38)
WINDOW = (44, 48, 54)
CONTAINER = (226, 112, 30)
TUNNEL = (28, 30, 34)
# A 27 m boat beside the Sunk Rock Ferry's 40 px and the Cape Spear Trawler's 51 px seen side on.
LENGTH_SCALE = 12 / 14

PROMPT = """Isometric pixel art of one modern crew transfer vessel, a 27 metre aluminium catamaran like a Damen FCS 2710 that carries 12 technicians to offshore platforms and wind farms, shown sailing in five directions, twice: the same boat on the top row and on the bottom row. Drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same boat sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen, the boat lying level, a pure side view with its bow pointing straight right and no tilt), down and to the right, and straight toward the camera (its bow seen). Keep every boat where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the boats: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- Two slim bright green hulls side by side, a catamaran, joined by a wide flat deck. Seen from the bow or the stern, the dark tunnel between the two hulls shows under the deck.
- A thick black rubber fender across the whole bow, where the guide's black blocks are, and a thin black fender line along both sides at deck level.
- Forward half: a low white cabin with a band of dark windows, and on it a white wheelhouse with dark windows all round and a short white mast. The bow is the end with the black fender and the cabin: at the top of the first view, the upper right end of the second, the right end of the third, the lower right end of the fourth and the bottom of the fifth.
- Aft half: an open flat gray work deck with one small orange cargo container on its right side.
- Every one of the five views shows the white cabin and wheelhouse, the fourth view (down and to the right) too: there the cabin stands at the lower right end, nearest the camera, and the open deck with the container at the upper left end.
- Both rows are the same boat, identical.

Paint both hulls in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a modern crew transfer vessel (a 27 metre aluminium catamaran) in five directions, the same boat on both rows, drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each boat in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each boat stands, which way it faces and where its parts are. From left to right each row shows the boat sailing straight away from the camera (its open stern deck nearest the camera, the white cabin farther up), up and to the right, to the right, down and to the right, and straight toward the camera (its black bow fender and white cabin nearest the camera, at the bottom). Fix any view of the first image that faces another way than the guide: the fourth view, down and to the right, shows the white cabin and wheelhouse at its lower right end beside the black bow fender, and the open deck with the orange container at its upper left end.

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- Two slim bright green hulls joined by a flat deck, the dark tunnel between them seen from the bow and stern.
- A thick black rubber fender across the bow and a thin black fender line along both sides.
- The low white cabin and the wheelhouse on it with dark windows and a short mast, on the forward half.
- The open gray aft deck with one small orange container on the right side.

Keep the hulls the same bright green in light and shaded tones of that one green, used nowhere else. The background stays flat pure blue (#0000FF) everywhere outside the boats, with no water, wake or shadows, and no blue on the boats. No text."""


def shortened(part: Part) -> Part:
	"""The part with its lengths along the heading, its side faces' too, times LENGTH_SCALE."""
	details = [replace(face, a0=face.a0 * LENGTH_SCALE, a1=face.a1 * LENGTH_SCALE) if face.side in ("left", "right") else face
		for face in part.details]
	return replace(part, s0=part.s0 * LENGTH_SCALE, s1=part.s1 * LENGTH_SCALE, details=details)


def crew_boat(loaded: bool) -> list[Part]:
	"""The catamaran's boxes, s along the heading and t to starboard, drawn 14 units long and shortened to 27 m beside FISH's ships."""
	del loaded
	deck = 3.6
	hulls = [Part(-7, 6.2, t0, t1, 0, deck, True, DECK, [
		Face("right", -7, 6.2, deck - 0.4, deck, FENDER), Face("left", -7, 6.2, deck - 0.4, deck, FENDER),
		Face("back", t0, t1, deck - 0.4, deck, FENDER),
	]) for t0, t1 in ((-2.7, -1.5), (1.5, 2.7))]
	tunnel = Part(-7, 6.2, -1.5, 1.5, 0, 2.0, False, TUNNEL)
	bridge_deck = Part(-7, 6.2, -1.5, 1.5, 2.0, deck, True, DECK, [Face("back", -1.5, 1.5, deck - 0.4, deck, FENDER)])
	fender = Part(6.2, 7, -2.5, 2.5, 0.6, deck + 0.3, False, FENDER)
	cabin = Part(-0.6, 5.4, -2.3, 2.3, deck, deck + 2.2, False, WHITE, [
		Face("right", -0.2, 5.0, deck + 0.9, deck + 1.6, WINDOW), Face("left", -0.2, 5.0, deck + 0.9, deck + 1.6, WINDOW),
		Face("front", -1.9, 1.9, deck + 0.9, deck + 1.6, WINDOW),
	])
	wheelhouse = Part(1.0, 4.4, -1.8, 1.8, deck + 2.2, deck + 3.8, False, WHITE, [
		Face("front", -1.6, 1.6, deck + 2.6, deck + 3.4, WINDOW), Face("right", 1.2, 4.2, deck + 2.6, deck + 3.4, WINDOW),
		Face("left", 1.2, 4.2, deck + 2.6, deck + 3.4, WINDOW), Face("back", -1.6, 1.6, deck + 2.6, deck + 3.4, WINDOW),
	])
	mast = Part(2.2, 2.6, -0.2, 0.2, deck + 3.8, deck + 5.8, False, WHITE)
	container = Part(-5.4, -3.0, 0.4, 2.0, deck, deck + 1.4, False, CONTAINER)
	return [shortened(part) for part in (*hulls, tunnel, bridge_deck, fender, cabin, wheelhouse, mast, container)]


ART = ship_art.ShipArt("crew_boat", crew_boat, "sunk_rock_ferry",
	("sunk_rock_ferry", "harbour_point_utility_vessel", "cape_spear_trawler"), PROMPT, REFINE_PROMPT, fit_views=True,
	wake_reach=4)

if __name__ == "__main__":
	ship_art.main(ART)
