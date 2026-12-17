"""Guides for the port's terminal pieces: each piece sketched on its tile in game coordinates, one sheet per front, the
side of the piece that faces the quay it serves (docs/sets-ports.md).

A piece's own axes: u runs along its quay edge, a from that edge (0) to the tile's back (16). Every piece keeps to its
tile except the crane's boom, which reaches across the quay tile in front to the water a ship moors on.
"""
import random
from collections.abc import Callable

from airport_pieces import Draw, Master, Pen, Piece, Sheet, mix

Colour = tuple[int, int, int]

MAGENTA = (255, 0, 255)
STEEL = (176, 178, 180)
WHITE = (226, 226, 220)
CREAM = (214, 204, 170)
CAP = (150, 152, 156)
GLASS = (60, 150, 160)
FRAME = (90, 94, 100)
ROOF = (196, 198, 196)
CONCRETE = (186, 180, 166)
PIPE = (120, 124, 128)
CONTAINERS: list[Colour] = [(200, 52, 40), (230, 170, 40), (50, 150, 90), (230, 110, 40), (236, 236, 226), (150, 70, 40), (40, 160, 150)]

FRONTS = ("ne", "se", "sw", "nw")
KINDS = ("cranes", "silos", "tanks", "terminal")
# How far the crane's boom reaches past its tile's front edge: across the quay tile and over a moored ship's deck. A
# viewport redraw collects tiles one screen column past its edges, so a boom that reaches 21 or more units gets cut off.
BOOM_REACH = 20.0
# The boom on the front sheets' guides, which the silos, tanks and hall were cut from.
FRONT_SHEET_BOOM = 11.0
CRANE_TOP = 42.0


class Frame:
	"""Maps a piece's (u, a) to the game's (x, y) for its front and draws its parts back to front."""

	def __init__(self, front: str, tile: tuple[float, float]) -> None:
		self.front = front
		self.tx, self.ty = tile[0] * 16, tile[1] * 16
		self.queue: list[tuple[float, Callable[[], None]]] = []

	def xy(self, u: float, a: float) -> tuple[float, float]:
		match self.front:
			case "sw":
				return self.tx + 16 - a, self.ty + u
			case "ne":
				return self.tx + a, self.ty + u
			case "se":
				return self.tx + u, self.ty + 16 - a
			case _:
				return self.tx + u, self.ty + a

	def box(self, pen: Pen, u0: float, u1: float, a0: float, a1: float, z0: float, z1: float, wall: Colour, top: Colour) -> None:
		x0, y0 = self.xy(u0, a0)
		x1, y1 = self.xy(u1, a1)
		# Pads and bunds go down first, so whatever stands on them draws over them.
		near = max(x0, x1) + max(y0, y1) - (100 if z1 <= 2 else 0)
		self.queue.append((near + z0 / 64, lambda: pen.box(min(x0, x1), max(x0, x1), min(y0, y1), max(y0, y1), z0, z1, wall, top)))

	def cylinder(self, pen: Pen, u: float, a: float, radius: float, z0: float, z1: float, side: Colour, top: Colour) -> None:
		x, y = self.xy(u, a)
		self.queue.append((x + y + radius + z0 / 64, lambda: pen.cylinder(x, y, radius, z0, z1, side, top)))

	def flush(self) -> None:
		"""Draws the queued parts back to front by their near corner, so a part behind another stays behind it."""
		for _, draw in sorted(self.queue, key=lambda item: item[0]):
			draw()
		self.queue.clear()


def crane(front: str, tile: tuple[float, float], reach: float = BOOM_REACH) -> Draw:
	"""A container gantry crane over stacked containers: four company coloured legs on rails along the quay, a portal
	beam, a boom across the tile that reaches out over the quay and a white machinery house at its back."""
	def draw(pen: Pen) -> None:
		f = Frame(front, tile)
		rng = random.Random(7)
		for u0 in (1.0, 4.0, 10.0, 13.0):
			for a0 in (7.0, 10.5, 13.0):
				levels = rng.choice((1, 2, 2))
				for level in range(levels):
					colour = rng.choice(CONTAINERS)
					f.box(pen, u0, u0 + 2.6, a0, a0 + 2.2, 5 * level, 5 * level + 5, colour, mix(colour, 1.1))
		for u in (3.0, 12.0):
			for a in (2.0, 12.0):
				f.box(pen, u, u + 1.0, a, a + 1.0, 0, 30, MAGENTA, MAGENTA)
			f.box(pen, u, u + 1.0, 2.0, 13.0, 28, 31, MAGENTA, MAGENTA)
		f.box(pen, 3.0, 13.0, 2.0, 3.0, 29, 32, MAGENTA, MAGENTA)
		f.box(pen, 3.0, 13.0, 12.0, 13.0, 29, 32, MAGENTA, MAGENTA)
		f.box(pen, 6.5, 9.5, -reach, 16.0, 32, 35, MAGENTA, MAGENTA)
		f.box(pen, 5.5, 10.5, 11.0, 16.0, 35, CRANE_TOP, WHITE, ROOF)
		f.box(pen, 6.5, 9.5, 3.0, 6.0, 26, 32, FRAME, CAP)
		f.flush()
	return draw


def silos(front: str, tile: tuple[float, float]) -> Draw:
	"""Three steel silos at the back and a covered company coloured conveyor gallery that steps down to a loader at the
	quay edge."""
	def draw(pen: Pen) -> None:
		f = Frame(front, tile)
		for u in (3.5, 8.0, 12.5):
			f.cylinder(pen, u, 11.5, 2.2, 0, 30, CREAM, CAP)
		f.box(pen, 2.0, 14.0, 9.0, 14.0, 30, 33, STEEL, CAP)
		for k, a in enumerate((9.0, 6.0, 3.0)):
			f.box(pen, 7.0, 9.0, a - 3.0, a, 27 - 4 * k, 31 - 4 * k, MAGENTA, MAGENTA)
		for a in (7.0, 3.0):
			f.box(pen, 7.6, 8.4, a, a + 0.8, 0, 26 - 4 * (7.0 - a) / 2, PIPE, PIPE)
		f.box(pen, 6.0, 10.0, 0.0, 3.0, 0, 18, STEEL, CAP)
		f.flush()
	return draw


def tanks(front: str, tile: tuple[float, float]) -> Draw:
	"""Two white tanks in a low bund with a pipe on company coloured posts out to the quay edge."""
	def draw(pen: Pen) -> None:
		f = Frame(front, tile)
		f.box(pen, 1.0, 15.0, 5.0, 15.5, 0, 1.5, CONCRETE, CONCRETE)
		for u in (4.5, 11.5):
			f.cylinder(pen, u, 10.5, 3.2, 0, 14, WHITE, mix(WHITE, 1.05))
		for a in (1.0, 4.5):
			f.box(pen, 7.5, 8.5, a, a + 1.0, 0, 4, MAGENTA, MAGENTA)
		f.box(pen, 7.6, 8.4, 0.0, 7.0, 4, 5, PIPE, PIPE)
		f.flush()
	return draw


def hall(front: str, tile: tuple[float, float]) -> Draw:
	"""A glass and steel passenger hall: a full glass front toward the quay under a flat steel roof with a company
	coloured stripe along its front edge."""
	def draw(pen: Pen) -> None:
		f = Frame(front, tile)
		f.box(pen, 1.0, 15.0, 3.0, 15.0, 0, 16, STEEL, ROOF)
		f.box(pen, 1.0, 15.0, 3.0, 5.0, 16, 17, MAGENTA, MAGENTA)
		f.box(pen, 1.5, 14.5, 1.0, 3.0, 0, 14, GLASS, GLASS)
		f.box(pen, 1.0, 15.0, 0.5, 1.5, 14, 15, FRAME, ROOF)
		f.flush()
	return draw


DRAWS = {"cranes": crane, "silos": silos, "tanks": tanks, "terminal": hall}
# Each kind's tile on its sheet: a 2 by 2 diamond with a tile between, so the boom's reach never meets another piece.
PLACES = {"cranes": (0, 0), "silos": (2, 0), "tanks": (0, 2), "terminal": (2, 2)}

# Where each front's quay lies on screen, and so which faces show.
FRONT_TEXT = {
	"ne": "The quay each piece serves lies behind it, up and to the right, so the side facing the quay faces away from the viewer.",
	"se": "The quay each piece serves lies in front of it, down and to the right, so the side facing the quay faces down and right toward the viewer.",
	"sw": "The quay each piece serves lies in front of it, down and to the left, so the side facing the quay faces down and left toward the viewer.",
	"nw": "The quay each piece serves lies behind it, up and to the left, so the side facing the quay faces away from the viewer.",
}

PORT_LOOK = {
	"cranes": "Top piece: a modern container terminal tile. A steel container gantry crane painted company colour (magenta): four tall lattice legs, a portal beam joining them, a long boom crossing the tile and reaching out past its quay side over the quay, a small white machinery house at the boom's back end and a dark trolley under the boom. Under and behind the legs, stacked shipping containers in red, orange, yellow, green, white, brown and teal, never blue.",
	"silos": "Left piece: a bulk grain terminal tile. Three tall round steel silos in pale cream with grey conical caps and a grey steel walkway across their tops, and a covered conveyor gallery painted company colour (magenta) stepping down from the silo tops on grey steel trestles to a grey steel ship loader tower at the quay side.",
	"tanks": "Right piece: a small tank farm tile. Two squat round white steel oil tanks with pale roofs in a low sand coloured concrete bund, and a grey pipe on two posts painted company colour (magenta) running out to the quay side.",
	"terminal": "Bottom piece: a modern ferry passenger terminal tile. A glass and steel hall: its long wall on the quay side is a full height curtain wall of teal tinted glass in slim grey mullions under a slim grey canopy, the other walls pale steel panels, a flat pale grey steel roof with a broad company colour (magenta) stripe along its quay side edge.",
}

PORT_PROMPT = """Isometric pixel art of {subject} of a modern continental European seaport in 2020, drawn as tile sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every piece where it is and the same size, and draw nothing outside them. The second attached image shows a building from the same game. Match only its pixel art technique: pixel size, shading, dither and level of detail. Do not copy its building or its grey colours. The colours come from the list below.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art in the rich, saturated colours of the original Transport Tycoon buildings. Hard pixel edges, no anti-aliasing, no gradients, no blur. Textured surfaces with slight dither and noise, never smooth flat areas.
- Colourful and lively, never gray and dry.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Flat pure blue background (#0000FF) everywhere outside the pieces below, also under and between them: no ground, no water, no shadows on the blue.
- COMPANY COLOUR: every part named "company colour" below is painted pure magenta (#FF00FF), shaded lighter and darker magenta like any painted surface. The game recolours magenta to each company's own colour. Use magenta nowhere else.
- Use no pure blue anywhere except the background, because pure blue becomes transparent in the game. Glass is teal, never blue.
- No text, letters, numbers, logos or signs anywhere. No people, no vehicles, no ships.

{pieces}

The finished sprite is shown at an eighth of this size, so favour big clear shapes and strong colour areas over fine detail."""


CRANE_LOOK = "A ship to shore container gantry crane on a modern container terminal tile, painted company colour (magenta) in a strong, saturated middle magenta, never pale pink: four tall lattice legs, a portal beam joining them, and a long boom reaching far out past the tile's quay side, where it will hang over a moored ship's deck. A small white machinery house at the boom's back end and a dark trolley under the boom. Under and behind the legs, stacked shipping containers in red, orange, yellow, green, white, brown and teal, never blue."


def front_sheet(front: str) -> Sheet:
	"""The four pieces of one front. The cut keeps all but the crane, whose long boom has its own sheet."""
	pieces = []
	for kind in KINDS:
		tile = PLACES[kind]
		draw = crane(front, tile, FRONT_SHEET_BOOM) if kind == "cranes" else DRAWS[kind](front, tile)
		pieces.append(Piece(f"{kind}_{front}", tile, f"{kind}_{front}", draw, clipped=kind != "cranes", reach=2))
	text = "\n".join(f"- {PORT_LOOK[kind]}" for kind in KINDS) + f"\n- {FRONT_TEXT[front]}"
	ships = tuple(f"{kind}_{front}" for kind in KINDS if kind != "cranes")
	return Sheet(f"front_{front}", "four separate terminal pieces", pieces, text, size=(256, 160), ships=ships)


CRANE_POLISH_PROMPT = """The first attached image is a finished isometric pixel art sprite of a container gantry crane for Transport Tycoon Deluxe and OpenTTD. Redraw the same picture with shaded, textured surfaces. This is a polish pass, not a new drawing. The second attached image shows a building from the same game: match only its pixel art technique, its shading, dither and pixel size.

Keep exactly as it is:
- Every outline, position, size and angle. Nothing moves, grows, shrinks, is added or is removed. Lay your picture over the first image and every edge must match.
- Every colour area: the containers keep their colours, the machinery house stays white, the trolley stays dark grey.
- The flat pure blue background (#0000FF), with nothing drawn on it.
- Every magenta part stays magenta. The game recolours magenta to each company's own colour. Use magenta nowhere else.

Improve:
- Shade the magenta steel like painted steel lit from the upper left: top faces and faces turned left in bright magenta, faces turned right a clearly darker magenta, undersides and the inner sides of the legs the darkest magenta. Every leg, beam and the boom shows at least two shades. The darkest shade is still plainly magenta, about #800080, never near black.
- Texture stays inside each part's outline. The faces of the legs and the boom may show diagonal bracing as darker magenta lines drawn on the face itself. Never draw new beams, braces, cables or frames across the open gaps between the legs or above the boom.
- No black outlines anywhere. An edge is drawn in the darker shade of its own surface's colour, never in black or dark grey.
- Containers get vertical corrugation lines and a darker side facing right.
- Give every surface slight dither and noise, never a smooth flat area.
- Hard pixel edges, no anti-aliasing, no gradients, no blur. No text, no people, no vehicles."""
CRANE_POLISH_MATCH = """The third attached image is this same crane already polished, seen from another side and mirrored left to right, so its light falls the wrong way: light still comes from the upper left. Give this crane the same finish: its magenta shades, its bracing lines on the leg and boom faces and its container corrugation. Draw the boom solid like the third image's, and add no part the third image lacks. Every container keeps its colour from the first image, never the third image's. The layout, size and every outline still come from the first image alone."""

CRANE_MATCH = """The third attached image is this same crane already drawn for the game, seen from another side. It is mirrored left to right to face this sheet's way, so its light falls the wrong way: light still comes from the upper left. Draw the very same crane at the first image's size and place, alike in every part: the legs, portal, boom, machinery house and containers. The layout and size still come from the first image alone."""
# A front's crane drawn from the mirrored pick of the front whose view is its mirror image.
CRANE_MASTERS = {"se": "sw", "ne": "nw"}


def crane_sheet(front: str) -> Sheet:
	"""One front's crane alone, so its boom reaches over the tile in front and the next one's edge."""
	tile = (0, 0)
	piece = Piece(f"cranes_{front}", tile, f"cranes_{front}", crane(front, tile), clipped=False, reach=2)
	text = f"- {CRANE_LOOK}\n- {FRONT_TEXT[front].replace('each piece', 'the crane')}"
	master = Master(f"crane_{CRANE_MASTERS[front]}", CRANE_MATCH) if front in CRANE_MASTERS else None
	return Sheet(f"crane_{front}", "one container crane", [piece], text, size=(256, 160), master=master)


SHEETS = {f"front_{front}": front_sheet(front) for front in FRONTS} | {f"crane_{front}": crane_sheet(front) for front in FRONTS}
