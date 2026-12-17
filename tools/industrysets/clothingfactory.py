"""Clothing factory mockup for Gemini: a brick mill with a shirt sign, two sawtooth sewing halls and a dispatch yard."""
from PIL import Image, ImageDraw

from mockup_kit import Mockup, box, mix, polygon

BRICK = (164, 76, 54)
ROOF = (118, 118, 122)
WINDOW = (52, 54, 60)
GLASS = (182, 196, 188)
SIGN = (236, 236, 228)
SHIRT = (200, 40, 36)
CARTON = (196, 150, 92)
FABRIC = [(200, 40, 36), (60, 140, 70), (236, 200, 60)]


def windows(draw: ImageDraw.ImageDraw, x0: float, x1: float, y: float, floors: list[float]) -> None:
	"""Window bands along the lit wall, one per floor."""
	for z in floors:
		x = x0 + 1
		while x + 1.5 <= x1 - 1:
			polygon(draw, [(x, y, z), (x + 1.5, y, z), (x + 1.5, y, z + 3), (x, y, z + 3)], WINDOW)
			x += 3


def mill(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	box(draw, ox + 1, ox + 15, oy + 2, oy + 14, 0, 22, ROOF, BRICK, mix(BRICK, 0.75))
	windows(draw, ox + 1, ox + 15, oy + 14, [3, 10, 17])
	polygon(draw, [(ox + 3, oy + 8, 23), (ox + 13, oy + 8, 23), (ox + 13, oy + 8, 31), (ox + 3, oy + 8, 31)], SIGN)
	shirt = [(4.5, 30), (7, 30), (8, 29.2), (9, 30), (11.5, 30), (11.5, 28), (10.5, 28.5), (10.5, 24), (5.5, 24), (5.5, 28.5), (4.5, 28)]
	polygon(draw, [(ox + x, oy + 8, z) for x, z in shirt], SHIRT)


def hall(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	"""A sewing hall with a sawtooth roof, glass on the steep faces."""
	box(draw, ox + 1, ox + 15, oy + 2, oy + 14, 0, 9, ROOF, BRICK, mix(BRICK, 0.75))
	windows(draw, ox + 1, ox + 15, oy + 14, [3])
	for x in (1, 5, 9):
		polygon(draw, [(ox + x, oy + 2, 13), (ox + x + 4, oy + 2, 9), (ox + x + 4, oy + 14, 9), (ox + x, oy + 14, 13)], ROOF)
		polygon(draw, [(ox + x, oy + 14, 9), (ox + x + 4, oy + 14, 9), (ox + x, oy + 14, 13)], mix(BRICK, 1.05))
		polygon(draw, [(ox + x + 4, oy + 2, 9), (ox + x + 4, oy + 14, 9), (ox + x + 4, oy + 14, 12.5), (ox + x + 4, oy + 2, 12.5)], GLASS)


def yard(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	"""Pallets of cartons and rolls of cloth waiting for trucks."""
	for x0, y0 in ((2, 2), (7, 2), (2, 7)):
		box(draw, ox + x0, ox + x0 + 4, oy + y0, oy + y0 + 4, 0, 4, mix(CARTON, 1.1), CARTON, mix(CARTON, 0.8))
	for n, colour in enumerate(FABRIC):
		y0 = 8 + n * 2.2
		box(draw, ox + 8, ox + 14, oy + y0, oy + y0 + 2, 0, 2, mix(colour, 1.15), colour, mix(colour, 0.75))


PROMPT = """Isometric pixel art of a small clothing factory, drawn as a building sprite for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every building where it is and the same size. The second attached image is another industry from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the buildings, also under and between them: draw no ground, no grass, no concrete, no shadows.
- No text, no people, no vehicles.

Content:
- At the back, a three storey red brick garment mill with rows of dark windows and a flat gray roof. On the roof stands a white billboard facing left with one big red T-shirt painted on it, so the building reads as a clothing factory at a glance.
- On the left and on the right, two low red brick sewing halls with sawtooth roofs: gray roof slopes with a strip of pale green-gray glass on each steep face.
- In the front, a small dispatch yard: stacks of brown cardboard cartons and three big rolls of cloth lying side by side, one red, one green, one yellow.

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at a sixth of this size, so favour big clear shapes over fine detail."""

MOCKUP = Mockup("clothingfactory", {(1, 1): mill, (2, 1): hall, (1, 2): hall, (2, 2): yard}, PROMPT, ours=[(1, 1), (2, 1), (1, 2), (2, 2)])
