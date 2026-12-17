"""Builders' yard mockups for Gemini: the town look (game 2x1) and the city look (2x2) of the store that takes building materials.

Buildings are drawn in scene world units and split per tile by mockup_kit.Pen. A game 2x1 fills a scene column, as in
stores.py. Drawn alone, the town yard came back as a square lot filling the picture. Its scene therefore keeps stores.py's
village school in the left column, which is not cut. The yard takes the right column, in front, so the school never
hides it. The goods in the yard tell the store apart, since it carries no sign.
"""
from mockup_kit import Mockup, Pen, mix, spread
from stores import school_town

PROMPT = """Isometric pixel art of {subject}, drawn as town building sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every building and every stack of goods where it is and the same size. The second attached image is a building from the same set. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art. Hard pixel edges, no anti-aliasing, no gradients, no blur.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the buildings, also under and between them: draw no ground, no grass, no shadows, except the paved yard named below.
- No text, letters, numbers, signs or logos anywhere. No people, and no vehicles except the forklift named below.

Content:
{content}

Use no blue anywhere except the background, because pure blue becomes transparent in the game. The glass is pale green-gray, never blue. The finished sprite is shown at an eighth of this size, so favour big clear shapes over fine detail."""

PLASTER = (222, 208, 168)
TILE_ROOF = (164, 68, 48)
WINDOW = (52, 54, 60)
GLASS = (168, 190, 182)
CLADDING = (200, 200, 192)
METAL_ROOF = (128, 128, 132)
GREEN_ROOF = (78, 116, 82)
SHUTTER = (96, 98, 102)
CONCRETE = (178, 174, 164)
TIMBER = (204, 160, 100)
TIMBER_END = (230, 202, 148)
BEARER = (112, 80, 50)
STEEL = (150, 152, 156)
YELLOW = (236, 200, 60)
DARK = (64, 64, 68)


def timber(pen: Pen, x0: float, x1: float, y0: float, y1: float, layers: int) -> None:
	"""A stack of planks lying along x in layers on dark bearers, the plank ends facing right."""
	for n in range(layers):
		z = n * 1.8
		pen.box(x0 + 0.5, x1 - 0.5, y0 + 0.3, y1 - 0.3, z, z + 0.5, BEARER, BEARER, mix(BEARER, 0.8))
		pen.box(x0, x1, y0, y1, z + 0.5, z + 1.8, mix(TIMBER, 1.08), TIMBER, TIMBER_END)


def beams(pen: Pen, x0: float, x1: float, y0: float, y1: float) -> None:
	"""Steel beams lying along x on two bearers, two layers deep."""
	for bx in (x0 + 1, x1 - 2):
		pen.box(bx, bx + 1, y0, y1, 0, 0.8, BEARER, BEARER, mix(BEARER, 0.8))
	for z, inset in ((0.8, 0), (2, 0.6)):
		# Counted in tenths, since float steps of 1.6 can drop the last beam that fits.
		count = round((y1 - y0 - 2 * inset - 1) * 10) // 16 + 1
		for n in range(count):
			y = y0 + inset + n * 1.6
			pen.box(x0, x1, y, y + 1, z, z + 1.2, mix(STEEL, 1.15), STEEL, mix(STEEL, 0.7))


def forklift(pen: Pen, x: float, y: float) -> None:
	"""A small yellow forklift with its mast and forks pointing down right, along x."""
	pen.box(x, x + 1.2, y, y + 2.2, 0.4, 3.4, mix(YELLOW, 1.05), YELLOW, mix(YELLOW, 0.75))
	pen.box(x + 1.2, x + 3.2, y, y + 2.2, 0.4, 2.2, mix(YELLOW, 1.05), YELLOW, mix(YELLOW, 0.75))
	for wx in (x + 0.3, x + 2.2):
		pen.box(wx, wx + 0.9, y + 2.2, y + 2.4, 0, 1.1, DARK, DARK, DARK)
	for px, py in ((x + 1.2, y), (x + 1.2, y + 1.9), (x + 2.9, y), (x + 2.9, y + 1.9)):
		pen.box(px, px + 0.3, py, py + 0.3, 2.2, 5.2, DARK, DARK, DARK)
	pen.box(x + 1.2, x + 3.2, y, y + 2.2, 5.2, 5.6, mix(YELLOW, 1.05), YELLOW, mix(YELLOW, 0.75))
	pen.box(x + 3.2, x + 3.7, y + 0.2, y + 2, 0, 6.5, DARK, DARK, mix(DARK, 0.8))
	for fy in (y + 0.3, y + 1.5):
		pen.box(x + 3.7, x + 5.7, fy, fy + 0.4, 0.2, 0.6, STEEL, STEEL, mix(STEEL, 0.75))


def glass_rack(pen: Pen, x0: float, x1: float, yc: float) -> None:
	"""An A-frame along x with big glass panes leaning on its side facing left."""
	pen.box(x0, x1, yc - 2, yc + 2, 0, 0.6, DARK, DARK, mix(DARK, 0.8))
	for n, shade in enumerate((0.85, 1.0, 1.12)):
		lean = 0.9 + n * 0.5
		pen.polygon([(x0 + 0.3, yc + lean, 0.6), (x1 - 0.3, yc + lean, 0.6), (x1 - 0.3, yc + lean - 1.2, 7), (x0 + 0.3, yc + lean - 1.2, 7)], mix(GLASS, shade))
	pen.polygon([(x1, yc - 2, 0.6), (x1, yc + 2, 0.6), (x1, yc, 7.6)], DARK)
	pen.polygon([(x1, yc - 1.2, 0.6), (x1, yc + 1.2, 0.6), (x1, yc, 5.4)], mix(GLASS, 0.7))


def gantry(pen: Pen, x0: float, x1: float, y0: float, y1: float, height: float) -> None:
	"""A yellow gantry crane: a portal frame across y at each end and one girder along x carrying the hoist."""
	ym = (y0 + y1) / 2
	for gx in (x0, x1 - 0.8):
		pen.box(gx, gx + 0.8, y0, y0 + 0.8, 0, height, YELLOW, YELLOW, mix(YELLOW, 0.75))
		pen.box(gx, gx + 0.8, y1 - 0.8, y1, 0, height, YELLOW, YELLOW, mix(YELLOW, 0.75))
		pen.box(gx, gx + 0.8, y0, y1, height, height + 1.2, mix(YELLOW, 1.05), YELLOW, mix(YELLOW, 0.75))
	hx = (x0 + x1) / 2
	pen.box(hx - 0.1, hx + 0.1, ym - 0.1, ym + 0.1, 4, height + 0.2, DARK, DARK, DARK)
	pen.box(hx - 0.8, hx + 0.8, ym - 0.9, ym + 0.9, height + 0.2, height + 1.2, DARK, DARK, mix(DARK, 0.8))
	pen.box(x0, x1, ym - 0.6, ym + 0.6, height + 1.2, height + 2.2, mix(YELLOW, 1.05), YELLOW, mix(YELLOW, 0.75))


def fence_left(pen: Pen, x0: float, x1: float, y: float) -> None:
	"""A low steel fence along x, posts every 3 units and two rails."""
	x = x0
	while x <= x1:
		pen.box(x, x + 0.4, y - 0.4, y, 0, 4, STEEL, STEEL, mix(STEEL, 0.75))
		x += 3
	for z in (1.6, 3.6):
		pen.box(x0, x1, y - 0.3, y, z, z + 0.4, STEEL, mix(STEEL, 0.9), mix(STEEL, 0.75))


def fence_right(pen: Pen, x: float, y0: float, y1: float) -> None:
	y = y0
	while y <= y1:
		pen.box(x - 0.4, x, y, y + 0.4, 0, 4, STEEL, STEEL, mix(STEEL, 0.75))
		y += 3
	for z in (1.6, 3.6):
		pen.box(x - 0.3, x, y0, y1, z, z + 0.4, STEEL, mix(STEEL, 0.9), mix(STEEL, 0.75))


def town_yard(pen: Pen) -> None:
	ox, oy = 32, 16
	pen.floor(ox + 1, ox + 14.5, oy + 1, oy + 31.5, 0.1, CONCRETE)
	# The open shed: a back wall, timber on two rack levels, posts and a corrugated roof.
	pen.box(ox + 2, ox + 10, oy + 2, oy + 2.8, 0, 12, METAL_ROOF, CLADDING, mix(CLADDING, 0.78))
	for z in (0.4, 5.4):
		pen.box(ox + 2.4, ox + 9.6, oy + 3.4, oy + 6.6, z, z + 4, mix(TIMBER, 1.08), TIMBER, TIMBER_END)
		pen.box(ox + 2.4, ox + 9.6, oy + 7.4, oy + 10.6, z, z + 4, mix(TIMBER, 1.08), TIMBER, TIMBER_END)
	for px in (2, 5.8, 9.4):
		pen.box(ox + px, ox + px + 0.6, oy + 10.6, oy + 11.2, 0, 12, STEEL, STEEL, mix(STEEL, 0.75))
	pen.gable(ox + 1.6, ox + 10.4, oy + 1.6, oy + 11.6, 12, 4, METAL_ROOF, mix(METAL_ROOF, 0.78), mix(CLADDING, 0.78))
	# The trade counter: a small office with a window and door facing the yard.
	pen.box(ox + 10.4, ox + 15, oy + 3, oy + 11, 0, 7, PLASTER, PLASTER, mix(PLASTER, 0.78))
	pen.polygon([(ox + 11, oy + 11, 2), (ox + 12.6, oy + 11, 2), (ox + 12.6, oy + 11, 5), (ox + 11, oy + 11, 5)], GLASS)
	pen.polygon([(ox + 13.2, oy + 11, 0), (ox + 14.4, oy + 11, 0), (ox + 14.4, oy + 11, 5), (ox + 13.2, oy + 11, 5)], WINDOW)
	pen.polygon([(ox + 15, oy + 5, 2), (ox + 15, oy + 9, 2), (ox + 15, oy + 9, 5), (ox + 15, oy + 5, 5)], GLASS)
	pen.gable(ox + 10.4, ox + 15.2, oy + 2.8, oy + 11.2, 7, 3, TILE_ROOF, mix(TILE_ROOF, 0.75), mix(PLASTER, 0.85))
	# The yard: two timber stacks, steel beams, a glass rack and a forklift.
	timber(pen, ox + 2, ox + 9, oy + 15, oy + 18.5, 3)
	beams(pen, ox + 10, ox + 14.5, oy + 15, oy + 21.5)
	timber(pen, ox + 2, ox + 9, oy + 20.5, oy + 24, 2)
	glass_rack(pen, ox + 10, ox + 14.5, oy + 26.5)
	forklift(pen, ox + 3, oy + 27)


def city_yard(pen: Pen) -> None:
	ox, oy = 16, 16
	pen.floor(ox + 1.5, ox + 31.5, oy + 1.5, oy + 31.5, 0.1, CONCRETE)
	# The warehouse along the back, with roller doors and the trade counter's glass front on the yard side.
	# Raised after the drawing toward Gemini's taller hall. The cut splits the committed reference, which keeps what it saw.
	pen.box(ox + 2, ox + 30, oy + 2, oy + 13, 0, 18, GREEN_ROOF, CLADDING, mix(CLADDING, 0.78))
	pen.polygon([(ox + 15.5, oy + 13, 0), (ox + 21, oy + 13, 0), (ox + 21, oy + 13, 9), (ox + 15.5, oy + 13, 9)], GLASS)
	pen.polygon([(ox + 23, oy + 13, 0), (ox + 29, oy + 13, 0), (ox + 29, oy + 13, 10), (ox + 23, oy + 13, 10)], SHUTTER)
	pen.polygon([(ox + 30, oy + 4, 0), (ox + 30, oy + 9, 0), (ox + 30, oy + 9, 10), (ox + 30, oy + 4, 10)], mix(SHUTTER, 0.85))
	pen.gable(ox + 2, ox + 30, oy + 2, oy + 13, 18, 4, GREEN_ROOF, mix(GREEN_ROOF, 0.78), mix(CLADDING, 0.78))
	# The covered racks: timber on three levels under a flat roof on steel posts, open to the left and right.
	posts = (2, 7.7, 13.4)
	for px in posts:
		pen.box(ox + px, ox + px + 0.6, oy + 16.4, oy + 17, 0, 13.5, STEEL, STEEL, mix(STEEL, 0.75))
	for dy in (17, 24):
		for z in (0.4, 4.7, 9):
			pen.box(ox + 2.6, ox + 13.4, oy + dy, oy + dy + 5, z, z + 3.3, mix(TIMBER, 1.08), TIMBER, TIMBER_END)
	for px in posts:
		pen.box(ox + px, ox + px + 0.6, oy + 29.4, oy + 30, 0, 13.5, STEEL, STEEL, mix(STEEL, 0.75))
	pen.box(ox + 1.5, ox + 14.5, oy + 16, oy + 30.5, 13.5, 14.3, METAL_ROOF, mix(METAL_ROOF, 0.9), mix(METAL_ROOF, 0.75))
	# The yard: steel beams under the gantry on the right, a forklift, a glass rack and timber stacks at the front.
	beams(pen, ox + 23, ox + 30.5, oy + 15, oy + 22)
	gantry(pen, ox + 22, ox + 31.2, oy + 14.2, oy + 22.6, 10)
	forklift(pen, ox + 15.5, oy + 21.4)
	glass_rack(pen, ox + 16, ox + 21.5, oy + 27.5)
	timber(pen, ox + 23, ox + 30.5, oy + 24.5, oy + 27.3, 3)
	timber(pen, ox + 23, ox + 30.5, oy + 28.2, oy + 31, 2)
	fence_right(pen, ox + 31.8, oy + 13.4, oy + 31.8)
	fence_left(pen, ox + 15, ox + 31.8, oy + 31.8)


BUILDERS_TOWN = Mockup(
	"store_builders_town",
	prompt=PROMPT.format(subject="a village school and a small builders' yard", content="""Two separate sites side by side, with blue between them:
- On the left, a long two storey red brick village school with tall white-framed windows, a red tiled pitched roof and a small white bell tower on the ridge. Beside it on the right, a schoolyard: a sand pit, a gray play area with yellow markings and a red climbing frame.
- On the right, a small builders' yard, long and narrow, no wider than in the first image. At its back, a low open-fronted timber shed with a gray corrugated metal roof on thin steel posts, its two rack levels full of pale fresh timber planks, and beside it a tiny cream trade counter office with a red tiled pitched roof, a pale green-gray window and a dark door facing the yard. In front, a paved yard of light gray concrete holding two stacks of pale fresh timber planks bundled in layers on dark wooden bearers, a stack of gray steel I-beams on bearers, an A-frame rack of big pale green-gray glass panes, and a small yellow forklift with a dark mast and gray forks."""),
	layers=spread(school_town, [(1, 1), (1, 2)]) | spread(town_yard, [(2, 1), (2, 2)]),
	ours=[(2, 1), (2, 2)],
	style="store_school_forecourt/gemini_picked.png",
	# The school's climbing frame and sand, which the picked picture draws over the shed's left corner.
	filler_pixels=frozenset({
		(87, 52), (88, 52), (89, 52), (86, 53), (87, 53), (88, 53), (89, 53), (85, 54), (86, 54), (87, 54), (88, 54), (89, 54),
		(84, 55), (85, 55), (86, 55), (87, 55), (88, 55), (85, 56), (86, 56), (87, 56), (85, 57),
	}),
)
BUILDERS_CITY = Mockup(
	"store_builders_city",
	prompt=PROMPT.format(subject="a big builders' merchant", content="""A big builders' merchant:
- At the back, a long warehouse with pale gray corrugated metal walls and a dark green metal pitched roof. Facing the yard, a wide pale green-gray glass front at the trade counter and a dark gray roller door, and another roller door at its right end.
- On the left, a long open-sided rack shed: a flat gray metal roof on thin steel posts over racks on three levels, all full of pale fresh timber planks.
- In front of the warehouse, a yard of light gray concrete fenced by a low gray steel mesh fence along its two front edges. In it: on the right, gray steel I-beams on dark wooden bearers under a small yellow gantry crane; in the middle, a small yellow forklift with a dark mast; at the front, an A-frame rack of big pale green-gray glass panes and two stacks of pale fresh timber planks bundled in layers on dark bearers."""),
	layers=spread(city_yard, [(1, 1), (2, 1), (1, 2), (2, 2)]),
	ours=[(1, 1), (2, 1), (1, 2), (2, 2)],
	style="store_supermarket/gemini_picked.png",
)

MOCKUPS = [BUILDERS_TOWN, BUILDERS_CITY]
