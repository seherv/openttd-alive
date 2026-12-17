"""Cotton farm mockup for Gemini: a cotton gin at the back, the FIRS arable farmhouse, cotton modules and round bales."""
from pathlib import Path

from PIL import Image, ImageDraw

import bugfarm
from mockup_kit import Mockup, box, corner, cylinder, gable, mix

FIRS_ARABLE = Path(__file__).resolve().parent.parent.parent / "industryset" / "build" / "firs" / "industries" / "arable_farm.png"
HOUSE = (150, 10, 214, 69)
WALL = (206, 204, 196)
ROOF = (164, 68, 48)
COTTON = (240, 238, 230)
TARP = (232, 192, 40)
STEEL = (150, 152, 156)


def gin(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	box(draw, ox + 2, ox + 14, oy + 3, oy + 13, 0, 13, WALL, WALL, mix(WALL, 0.78))
	gable(draw, ox + 2, ox + 14, oy + 3, oy + 13, 13, 5, ROOF, mix(ROOF, 0.75), mix(WALL, 0.7))
	box(draw, ox + 4, ox + 5.5, oy + 12, oy + 13.5, 0, 16, STEEL, STEEL, mix(STEEL, 0.75))
	cylinder(draw, ox + 9, oy + 8, 0.6, 16, 20, mix(STEEL, 0.8), STEEL)
	cylinder(draw, ox + 9, oy + 8, 1.2, 20, 26, STEEL, mix(STEEL, 1.2))


def house(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	sprite = bugfarm.sprite(Image.open(FIRS_ARABLE), HOUSE)
	left, top = corner(ox // 16, oy // 16)
	image.alpha_composite(sprite, (left, top + 32 - sprite.height))


def modules(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	for y0 in (2, 9):
		box(draw, ox + 2, ox + 14, oy + y0, oy + y0 + 5, 0, 5, TARP, COTTON, mix(COTTON, 0.8))
		box(draw, ox + 2, ox + 14, oy + y0 + 4.2, oy + y0 + 5, 3.5, 5, TARP, TARP, mix(TARP, 0.8))


def bales(draw: ImageDraw.ImageDraw, image: Image.Image, ox: int, oy: int) -> None:
	for x0, y0 in ((2, 2), (9, 2), (2, 9), (9, 9)):
		box(draw, ox + x0, ox + x0 + 5, oy + y0, oy + y0 + 5, 0, 5, mix(TARP, 1.05), TARP, mix(COTTON, 0.85))


PROMPT = """Isometric pixel art of a small cotton farm, drawn as a building sprite for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every building where it is and the same size. The second attached image is another industry from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the buildings, also under and between them: draw no ground, no grass, no concrete, no shadows.
- No text, no people, no vehicles.

Content:
- At the back, a cotton gin: a tall shed with pale gray corrugated metal walls and a rust red pitched roof. On the ridge a steel cyclone separator, a short cylinder on top of a cone, and a steel duct running down the wall facing left.
- On the right, the white farmhouse with the green roof, exactly as in the first image.
- On the left, two long cotton modules: big rectangular blocks of compressed white cotton, each with a bright yellow tarp tied over its top.
- In the front, four big round cotton bales wrapped in bright yellow plastic, standing in two rows.

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprite is shown at a sixth of this size, so favour big clear shapes over fine detail."""

MOCKUP = Mockup("cottonfarm", {(1, 1): gin, (2, 1): house, (1, 2): modules, (2, 2): bales}, PROMPT, ours=[(1, 1), (1, 2), (2, 2)])
