# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The sand dredger's art: `INDSETS_WORK=<dir> uv run dredger.py guide | draw <count> [gemini <picture>] | cut <picture> [S picture]`.

A trailing suction hopper dredger, empty on the top row and loaded with sand on the bottom (ship_art.py). The cut places
each view in the Cape Spear Trawler's boxes, loaded one pixel deeper, with the trawler's wake. The picks it was cut from
are art/ships/dredger_picked.png and dredger_picked_s.png (its S views).
"""
import numpy as np

import ship_art
from gemini_cut import to_lab
from vehicles import Face, Part

# The DOS palette's sand browns, dark to light, and the yellows Gemini's sand quantises to.
SAND_RAMP = [33, 34, 35, 36, 37, 38]
SAND_YELLOWS = [37, 38, 39, 50, 51, 52, 57, 58, 59, *range(64, 70), *range(192, 198)]

WHITE = (236, 236, 230)
DECK = (140, 62, 44)
BOOT = (104, 28, 26)
HOPPER = (66, 48, 38)
SAND = (224, 190, 120)
YELLOW = (238, 190, 30)
PIPE = (226, 112, 30)
SOOT = (40, 40, 42)
WINDOW = (44, 48, 54)

PROMPT = """Isometric pixel art of one modern trailing suction hopper dredger, a 2020 European sand dredger like a Damen TSHD 1500, shown sailing in five directions, twice: empty on the top row and loaded with sand on the bottom row. Drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. From left to right each row shows the same ship sailing straight away from the camera (its stern seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its bow seen). Keep every ship where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image shows ships from another set in the same five views. Match their pixel art style, shading, outline and level of detail, but none of their content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and decks are lightest.
- Flat pure blue background (#0000FF) everywhere outside the ships: no water, no waves, no wake, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- The hull is bright green with a dark red band at the waterline, and a red brown deck.
- The bow is the pointed front end, and the white wheelhouse stands near it, exactly where the guide's white blocks are: at the top of the first view, the upper right end of the second, the right end of the third, the lower right end of the fourth and the bottom of the fifth. The stern is the square back end with the exhaust stacks. Never put the wheelhouse at the stern.
- Forward: a white accommodation block with a row of dark windows, and on it a white wheelhouse with a band of dark windows all round and a short mast.
- Midships: the open hopper, a long box with green walls. On the top row it is empty, its dark rusty floor seen from above. On the bottom row it is heaped full of pale yellow sand, rising a little above its walls.
- Along the ship's right side, the side facing the camera in the middle three views: the long orange suction pipe lying on the deck edge, its wide drag head at the stern end, held by three yellow gantries (davits) standing on the right side of the deck.
- Aft: a low white engine casing with two short green exhaust stacks with black tops.
- Both rows are the same ship: everything but the hopper's load is identical between the rows.

Paint the hull and the hopper walls in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at a tenth of this size, so favour big clear shapes over fine detail."""

REFINE_PROMPT = """The first attached image is pixel art of a modern trailing suction hopper dredger (a 2020 sand dredger) in five directions, empty on the top row and loaded with sand on the bottom row, drawn as ship sprites for Transport Tycoon Deluxe and OpenTTD. Redraw it as a clean finished sprite sheet: the same layout, each ship in the same place, the same size and the same colours.

The second attached image is the layout guide, block for block: each square block is one pixel of the finished sprite. Follow it for where each ship stands, which way it faces and where its parts are. From left to right each row shows the ship sailing straight away from the camera (its square stern nearest the camera, its white wheelhouse farther up), up and to the right, to the right, down and to the right, and straight toward the camera (its pointed bow and white wheelhouse nearest the camera, at the bottom, the exhaust stacks at the far top). Fix any view of the first image that faces another way than the guide, the rightmost view especially.

The third attached image shows ships from another set. Match their crisp style: hard one-block pixels on the guide's block grid, a clear darker outline, shading with light from the upper left, no anti-aliasing, no blur.

Content, the same in every view and both rows:
- A bright green hull with a dark red band at the waterline, a red brown deck.
- The white accommodation block and wheelhouse with dark windows and a short mast near the bow.
- The long open hopper midships with green walls.
- The dredging gear, what makes it a dredger, on the ship's right side, the side facing the camera in the middle three views, the view to the right included: the long orange suction pipe lying along the deck edge outside the hopper wall, its wide orange drag head hanging at the stern corner, and three upright yellow gantries (davits) standing over the pipe, taller than the hopper walls.
- At the stern a low white engine casing with two short green exhaust stacks with black tops.
- Top row: the hopper empty, its dark rusty floor seen. Bottom row: the hopper heaped full of pale yellow sand in every one of the five views, rising a little above its walls. Nothing else differs between the rows.

Keep the hull and hopper walls the same bright green in light and shaded tones of that one green, used nowhere else. The background stays flat pure blue (#0000FF) everywhere outside the ships, with no water, wake or shadows, and no blue on the ships. No text."""


def dredger(loaded: bool) -> list[Part]:
	"""The dredger's boxes, 18 units long like FISH's trawler so its wake fits: s along the heading, t to starboard."""
	boot = 0.9
	deck = 4.0
	hull = Part(-9, 7, -2.2, 2.2, 0, deck, True, DECK, [
		Face("right", -9, 7, 0, boot, BOOT), Face("left", -9, 7, 0, boot, BOOT), Face("back", -2.2, 2.2, 0, boot, BOOT),
	])
	bow = Part(7, 9, -1.5, 1.5, 0, deck + 0.6, True, DECK, [
		Face("right", 7, 9, 0, boot, BOOT), Face("left", 7, 9, 0, boot, BOOT), Face("front", -1.5, 1.5, 0, boot, BOOT),
	])
	hopper = Part(-5.6, 2.9, -1.7, 1.5, deck, deck + 1.4, True, SAND if loaded else HOPPER)
	parts = [hull, bow, hopper]
	if loaded:
		parts.append(Part(-4.9, 2.2, -1.1, 0.9, deck + 1.4, deck + 2.0, False, SAND))
	accommodation = Part(3.4, 7.4, -1.9, 1.9, deck, deck + 2.2, False, WHITE, [
		Face("right", 3.8, 7.0, deck + 0.9, deck + 1.5, WINDOW), Face("left", 3.8, 7.0, deck + 0.9, deck + 1.5, WINDOW),
		Face("front", -1.5, 1.5, deck + 0.9, deck + 1.5, WINDOW),
	])
	bridge = Part(4.6, 6.8, -2.1, 2.1, deck + 2.2, deck + 3.8, False, WHITE, [
		Face("front", -1.9, 1.9, deck + 2.7, deck + 3.4, WINDOW), Face("right", 4.8, 6.6, deck + 2.7, deck + 3.4, WINDOW),
		Face("left", 4.8, 6.6, deck + 2.7, deck + 3.4, WINDOW), Face("back", -1.9, 1.9, deck + 2.7, deck + 3.4, WINDOW),
	])
	mast = Part(5.5, 5.9, -0.2, 0.2, deck + 3.8, deck + 6.0, False, WHITE)
	casing = Part(-8.7, -6.3, -1.7, 1.2, deck, deck + 1.6, False, WHITE)
	stacks = [Part(-8.0, -7.2, t, t + 0.7, deck + 1.6, deck + 3.0, True, SOOT) for t in (-1.2, 0.3)]
	pipe = Part(-7.4, 3.2, 1.6, 2.3, deck, deck + 0.7, False, PIPE)
	drag_head = Part(-9.0, -7.4, 1.5, 2.5, deck, deck + 1.0, False, PIPE)
	davits = [Part(s, s + 0.6, 1.5, 2.4, deck, deck + 2.4, False, YELLOW) for s in (-6.9, -2.3, 2.4)]
	return [*parts, accommodation, bridge, mast, casing, *stacks, pipe, drag_head, *davits]


def sand(indices: np.ndarray, colours: np.ndarray, cargo: np.ndarray, palette: np.ndarray) -> None:
	"""Puts the load's yellows on the sand ramp by lightness, since the nearest colour of Gemini's pale sand is lemon yellow."""
	loaded = cargo & np.isin(indices, SAND_YELLOWS)
	ramp_lightness = to_lab(palette[SAND_RAMP].astype(float))[:, 0]
	lightness = to_lab(colours[loaded])[:, 0]
	indices[loaded] = np.array(SAND_RAMP)[np.abs(lightness[:, None] - ramp_lightness[None, :]).argmin(1)]


def is_cargo(part: Part) -> bool:
	"""The hopper and its load, the parts that differ between the rows."""
	return part.top in (SAND, HOPPER)


ART = ship_art.ShipArt("dredger", dredger, ship_art.TRAWLER,
	("cape_spear_trawler", "harbour_point_utility_vessel", "whitgift_freight_barge"), PROMPT, REFINE_PROMPT, is_cargo, sand)

if __name__ == "__main__":
	ship_art.main(ART)
