"""Fish farm mockup for Seedream: two net pens on one water tile, the moored feed barge on the next, the shore base.

The pens and the barge stand on the game's water, so their tiles draw nothing outside the rings and the hull. The
shore base stands on a coast tile. Cut by art_sprites.py into art/fishfarm.
"""
import math

from PIL import Image, ImageDraw

from mockup_kit import Mockup, at, box, gable, mix

RING = (40, 40, 44)
RAIL = (96, 98, 104)
NET_WATER = (40, 76, 66)
NET = (150, 154, 150)
POLE = (210, 208, 200)
BUOY = (236, 120, 30)
HULL = (176, 40, 36)
DECK = (120, 122, 120)
WHITE = (236, 236, 230)
WINDOW = (44, 48, 54)
HATCH = (156, 160, 164)
CRANE = (232, 192, 40)
SHED = (168, 52, 40)
TRIM = (240, 238, 230)
ROOF = (70, 72, 76)
BAG = (238, 238, 230)
BAG_BAND = (236, 120, 30)
CONTAINER = (60, 128, 70)


def ring(draw: ImageDraw.ImageDraw, cx: float, cy: float, radius: float) -> None:
	"""A floating pen: the dark water in its net, the black pipe ring, the rail, the bird net up to its middle pole."""
	points = [(cx + radius * math.cos(a / 24 * math.tau), cy + radius * math.sin(a / 24 * math.tau)) for a in range(24)]
	inner = [(cx + (radius - 0.8) * math.cos(a / 24 * math.tau), cy + (radius - 0.8) * math.sin(a / 24 * math.tau)) for a in range(24)]
	draw.polygon([at(x, y, 0) for x, y in points], fill=RING)
	draw.polygon([at(x, y, 0) for x, y in inner], fill=NET_WATER)
	draw.line([at(x, y, 1.2) for x, y in points + points[:1]], fill=RAIL)
	for x, y in points[::3]:
		draw.line([at(x, y, 1.2), at(cx, cy, 7)], fill=NET)
	draw.line([at(cx, cy, 0), at(cx, cy, 7.5)], fill=POLE, width=2)
	bx, by = cx + radius + 0.6, cy - radius * 0.3
	draw.ellipse([at(bx, by, 1)[0] - 1.5, at(bx, by, 1)[1] - 1.5, at(bx, by, 1)[0] + 1.5, at(bx, by, 1)[1] + 1.5], fill=BUOY)


def pens(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	radius = 3.8
	ring(draw, ox + 8, oy + 4.2, radius)
	ring(draw, ox + 8, oy + 11.8, radius)


def barge(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	"""The feed barge: a red hull, a white house holding the feed silos and the staff room, hatches and a crane on top."""
	box(draw, ox + 2, ox + 14, oy + 4, oy + 12, 0, 2.5, DECK, HULL, mix(HULL, 0.75))
	box(draw, ox + 3, ox + 12, oy + 5, oy + 11, 2.5, 8, WHITE, WHITE, mix(WHITE, 0.8))
	box(draw, ox + 3, ox + 12, oy + 10.9, oy + 11, 5, 6.2, WINDOW, WINDOW, WINDOW)
	box(draw, ox + 11.9, ox + 12, oy + 6, oy + 10, 5, 6.2, WINDOW, WINDOW, WINDOW)
	for x in (4.5, 7, 9.5):
		box(draw, ox + x, ox + x + 1.6, oy + 6.5, oy + 8.1, 8, 8.8, HATCH, HATCH, mix(HATCH, 0.8))
	box(draw, ox + 12.6, ox + 13.4, oy + 7.6, oy + 8.4, 2.5, 9, CRANE, CRANE, mix(CRANE, 0.8))
	draw.line([at(ox + 13, oy + 8, 9), at(ox + 10, oy + 10, 11)], fill=CRANE, width=2)
	draw.line([at(ox + 4, oy + 6, 8), at(ox + 4, oy + 6, 12)], fill=WHITE)


def base(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	"""The shore base: a red boathouse with white trim, bulk bags of feed and a green container. No pier, since one sprite
	serves all four sides the water can lie on."""
	box(draw, ox + 2, ox + 10, oy + 2, oy + 10, 0, 7, SHED, SHED, mix(SHED, 0.78))
	box(draw, ox + 2, ox + 10, oy + 9.9, oy + 10, 0, 5, TRIM, TRIM, TRIM)
	box(draw, ox + 4, ox + 8, oy + 9.95, oy + 10.05, 0, 4.5, mix(SHED, 0.6), mix(SHED, 0.6), mix(SHED, 0.6))
	gable(draw, ox + 2, ox + 10, oy + 2, oy + 10, 7, 3.5, ROOF, mix(ROOF, 0.75), mix(SHED, 0.7))
	for x, y in ((11.5, 3), (13.5, 3), (11.5, 5), (13.5, 5)):
		box(draw, ox + x, ox + x + 1.7, oy + y, oy + y + 1.7, 0, 2, BAG, BAG, mix(BAG, 0.8))
		box(draw, ox + x + 0.5, ox + x + 1.2, oy + y + 0.5, oy + y + 1.2, 2, 2.5, BAG_BAND, BAG_BAND, mix(BAG_BAND, 0.8))
	box(draw, ox + 11, ox + 15, oy + 8, oy + 10.5, 0, 3, CONTAINER, CONTAINER, mix(CONTAINER, 0.75))


PROMPT = """Isometric pixel art of a Norwegian salmon fish farm, drawn as building sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every object where it is and the same size. The second attached image is another industry from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the objects, also under and between them: draw no sea, no waves, no ground, no grass, no shadows.
- No text, no people, no boats.

Content:
- At the back, two round floating net pens side by side: each a thick black plastic pipe ring with a thin gray handrail, dark green water inside the ring, a white pole in the middle and a gray bird net stretched from the pole down to the ring like a low tent, and one small orange buoy beside it.
- On the left, the moored feed barge: a boxy red steel hull with a white deckhouse on it that holds the feed silos and the staff room, a band of dark windows, three gray round hatches on the flat roof, a short white antenna and a small yellow crane at its right end.
- On the right, the shore base: a red wooden boathouse with white trim, a dark gray pitched roof and a wide dark door, four white bulk bags of feed with orange straps beside it, and a green shipping container in front.

Use no blue anywhere except the background, because pure blue becomes transparent in the game. Colourful, but the colours of real working equipment. The finished sprite is shown at a sixth of this size, so favour big clear shapes over fine detail."""

MOCKUP = Mockup("fishfarm", {(1, 1): pens, (1, 2): barge, (2, 1): base}, PROMPT, ours=[(1, 1), (1, 2), (2, 1)],
	style="cottonfarm/gemini_picked.png", apart=True)
