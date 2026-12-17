"""Road vehicle mockups for Gemini, two vehicles a picture, each in the five driving views a mirror cannot make.

The road vehicle test draws the food van and the 30 seat bus. The truck pictures draw the six 5 t trucks on the van's cab.
Each view is the vehicle drawn as boxes in the game's projection, screen x = 2(y - x) and y = x + y - z, with 16 units
a tile side and a full length vehicle 8 long. The views stand on plain blue in two rows, from left to right N, NE, E,
SE and S. Body panels are painted in the green the style picture shows its company colour in, so the
cut can tell them apart and map them onto the company colour range.
"""
import math
from collections.abc import Callable
from dataclasses import dataclass, field, replace

from PIL import Image, ImageChops, ImageDraw

Colour = tuple[int, int, int]
Point = tuple[float, float]
SIZE = (144, 108)
BLUE = (0, 0, 255)
DIRECTIONS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
DRAWN = ["N", "NE", "E", "SE", "S"]
# A road vehicle looks alike mirrored, so these views are flipped from their partners instead of drawn.
MIRRORED = {"SW": "SE", "W": "E", "NW": "NE"}
# Screen pixels from a part's position to the next part's, a frame behind it, on a straight road.
BEHIND = {"NE": (-2, 1), "SE": (-2, -1), "SW": (2, -1), "NW": (2, 1)}
HEADING = {
	"N": (-math.sqrt(0.5), -math.sqrt(0.5)), "NE": (-1.0, 0.0), "E": (-math.sqrt(0.5), math.sqrt(0.5)),
	"SE": (0.0, 1.0), "S": (math.sqrt(0.5), math.sqrt(0.5)),
}
# The base set draws its side views longer and its end and diagonal views shorter than the projection would.
LENGTH_SCALE = {"N": 7.5 / 8, "NE": 7 / 8, "E": 10 / 8, "SE": 7 / 8, "S": 7.5 / 8}
# The MPS Regal Bus's middle column and the row below its sprite, from its position, so ours sit on the road like it.
VANILLA_PLACE = {"N": (1, 8), "NE": (-4, 9), "E": (0, 6), "SE": (4, 9), "S": (1, 8)}
# The DOS palette's company colour ramp 198 to 205 as company colour green (recolour sprite 781) shows it.
COMPANY_GREEN: list[Colour] = [
	(32, 80, 4), (48, 96, 4), (64, 112, 12), (84, 132, 20), (92, 156, 52), (108, 176, 64), (124, 200, 76), (144, 224, 92),
]
WINDOW = (44, 48, 54)
WINDSCREEN = (70, 80, 88)
ROOF = (196, 196, 188)
TYRE = (36, 36, 40)
CHASSIS = (64, 64, 68)
BUMPER = (132, 132, 136)
HEADLIGHT = (244, 236, 170)
TAIL = (200, 40, 36)

PROMPT = """Isometric pixel art of two road vehicles, a small box van and a single deck city bus, each shown driving in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. The top row is the box van, the bottom row the bus. From left to right each row shows the same vehicle driving straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every vehicle where it is, facing the same way, and the same size. The second attached image shows vehicles from another set in the same five views. Match its pixel art style, shading and level of detail, but none of its content.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the vehicles: no road, no ground, no shadows.
- No text, letters, numbers or logos anywhere. No people.

Content:
- The box van: a 5 tonne delivery van, a tall square box body behind a small cab, the box overhanging the cab roof at the front. The box sides and the cab are bright green, the box roof light gray. The cab has a dark windscreen, dark side windows, a gray bumper and two small pale yellow headlights. Black tyres.
- The bus: a 30 seat single deck city bus, one long box with a light gray roof. Its body is bright green, with a band of dark windows along each side split by thin green pillars, a big dark windscreen at the front and a smaller dark window at the back. Gray bumpers, small pale yellow headlights at the front, red lights at the back, black tyres.

Paint every body panel in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour, as in the second image. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""


def project(x: float, y: float, z: float) -> Point:
	return 2 * (y - x), x + y - z


@dataclass
class Face:
	"""A detail drawn flat on one side of a box: s and z ranges on a side face, or s and t on the top."""

	side: str
	a0: float
	a1: float
	b0: float
	b1: float
	colour: Colour


@dataclass
class Part:
	"""A box in the vehicle's frame: s along the heading (front positive), t across (right positive), z up."""

	s0: float
	s1: float
	t0: float
	t1: float
	z0: float
	z1: float
	body: bool
	top: Colour | None = None
	details: list[Face] = field(default_factory=list)
	# Drawn before every other part, as wheels and chassis sit under the body and show only below it.
	under: bool = False
	# Body paint the cut turns white instead of company colour, as on a fridge box. Gemini still sees it green.
	white: bool = False


def body_shade(normal: tuple[float, float] | None) -> Colour:
	"""The company green a face takes: the roof lightest, faces toward +x (screen down left) lit, toward +y shaded."""
	if normal is None:
		return COMPANY_GREEN[6]
	light = normal[0] - normal[1]
	return COMPANY_GREEN[4 + round(light)]


def plain_shade(colour: Colour, normal: tuple[float, float] | None) -> Colour:
	if normal is None:
		return colour
	factor = 0.86 + 0.12 * (normal[0] - normal[1])
	r, g, b = (min(round(c * factor), 255) for c in colour)
	return r, g, b


class View:
	"""One driving view of a vehicle, drawn with its position at the origin."""

	def __init__(self, parts: list[Part], direction: str) -> None:
		self.parts = parts
		self.direction = direction
		hx, hy = HEADING[direction]
		self.heading = (hx, hy)
		self.right = (hy, -hx)
		self.scale = LENGTH_SCALE[direction]

	def world(self, s: float, t: float, z: float) -> tuple[float, float, float]:
		hx, hy = self.heading
		rx, ry = self.right
		s *= self.scale
		return s * hx + t * rx, s * hy + t * ry, z

	def screen(self, s: float, t: float, z: float) -> Point:
		return project(*self.world(s, t, z))

	def faces(self, part: Part) -> list[tuple[str, tuple[float, float] | None, list[Point]]]:
		"""The part's sides the camera sees, each with its outward normal and outline, then the top."""
		hx, hy = self.heading
		rx, ry = self.right
		p = part
		sides = {
			"front": ((hx, hy), [(p.s1, p.t0), (p.s1, p.t1)]),
			"back": ((-hx, -hy), [(p.s0, p.t1), (p.s0, p.t0)]),
			"right": ((rx, ry), [(p.s1, p.t1), (p.s0, p.t1)]),
			"left": ((-rx, -ry), [(p.s0, p.t0), (p.s1, p.t0)]),
		}
		out = []
		for name, (normal, ends) in sides.items():
			if normal[0] + normal[1] <= 1e-6:
				continue
			(sa, ta), (sb, tb) = ends
			outline = [self.screen(sa, ta, p.z0), self.screen(sb, tb, p.z0), self.screen(sb, tb, p.z1), self.screen(sa, ta, p.z1)]
			out.append((name, normal, outline))
		top = [self.screen(p.s0, p.t0, p.z1), self.screen(p.s1, p.t0, p.z1), self.screen(p.s1, p.t1, p.z1), self.screen(p.s0, p.t1, p.z1)]
		out.append(("top", None, top))
		return out

	def detail_outline(self, part: Part, face: Face) -> list[Point]:
		p = part
		if face.side == "top":
			return [self.screen(face.a0, face.b0, p.z1), self.screen(face.a1, face.b0, p.z1), self.screen(face.a1, face.b1, p.z1), self.screen(face.a0, face.b1, p.z1)]
		if face.side in ("front", "back"):
			s = p.s1 if face.side == "front" else p.s0
			return [self.screen(s, face.a0, face.b0), self.screen(s, face.a1, face.b0), self.screen(s, face.a1, face.b1), self.screen(s, face.a0, face.b1)]
		t = p.t1 if face.side == "right" else p.t0
		return [self.screen(face.a0, t, face.b0), self.screen(face.a1, t, face.b0), self.screen(face.a1, t, face.b1), self.screen(face.a0, t, face.b1)]

	def behind(self, a: Part, b: Part) -> bool:
		"""Whether a is drawn before b: the lower of two stacked parts, else the farther along an axis that separates them.

		An axis across the view separates nothing on screen, so it decides nothing.
		"""
		if a.z1 <= b.z0 or b.z1 <= a.z0:
			return a.z1 <= b.z0
		toward_s = self.heading[0] + self.heading[1]
		toward_t = self.right[0] + self.right[1]
		for a0, a1, b0, b1, toward in ((a.s0, a.s1, b.s0, b.s1, toward_s), (a.t0, a.t1, b.t0, b.t1, toward_t)):
			if abs(toward) < 1e-6:
				continue
			if a1 <= b0:
				return toward > 0
			if b1 <= a0:
				return toward < 0
		return False

	def drawing_order(self) -> list[Part]:
		"""The parts back to front: those under the body first, then each part once nothing left must come before it."""
		under = [part for part in self.parts if part.under]
		left = [part for part in self.parts if not part.under]
		order = []
		while left:
			free = next((part for part in left if not any(self.behind(other, part) for other in left if other is not part)), left[0])
			order.append(free)
			left.remove(free)
		return under + order

	def painted(self) -> list[tuple[list[Point], Colour, Part]]:
		"""Every polygon back to front with the part it belongs to: each part's sides, top and details, in drawing order."""
		out = []
		for part in self.drawing_order():
			for name, normal, outline in self.faces(part):
				if name == "top" and part.top is not None:
					colour = part.top
				elif part.body:
					colour = body_shade(normal)
				else:
					colour = plain_shade(CHASSIS if part.top is None else part.top, normal)
				out.append((outline, colour, part))
				for face in part.details:
					if face.side == name:
						out.append((self.detail_outline(part, face), plain_shade(face.colour, normal), part))
		return out


def wheels(s_front: float, s_back: float, width: float) -> list[Part]:
	"""Four tyres as short dark boxes under the body, showing below its sides."""
	half = width / 2
	out = []
	for s in (s_back, s_front):
		for t0, t1 in ((-half + 0.05, -half + 0.6), (half - 0.6, half - 0.05)):
			out.append(Part(s - 0.6, s + 0.6, t0, t1, 0, 1.3, False, TYRE, under=True))
	return out


def arches(*positions: float) -> list[Face]:
	"""The tyre tops seen through the wheel arches on both body sides."""
	return [Face(side, s - 0.6, s + 0.6, 0.8, 1.4, TYRE) for s in positions for side in ("left", "right")]


WIDTH = 2.6


def running_gear(back: float = -3.8, rear: float = -2.6, front: float = 2.9) -> list[Part]:
	"""The chassis and tyres under the van and every truck, by default on the half tile food van's wheelbase."""
	half = WIDTH / 2
	chassis = Part(back, 3.9, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True)
	return [chassis, *wheels(front, rear, WIDTH)]


def cab(back: float = 1.3, arch: float = 2.9) -> Part:
	"""The food van's small modern cab, which every light truck shares, by default as long as on the half tile food van."""
	half = WIDTH / 2
	return Part(back, 4, -half + 0.1, half - 0.1, 0.8, 4.4, True, None, [
		Face("front", -half + 0.3, half - 0.3, 2.6, 4.2, WINDSCREEN),
		Face("front", -half + 0.1, -half + 0.6, 1.4, 1.9, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.4, 1.9, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
		Face("right", 2.4, 3.7, 2.6, 4.1, WINDOW),
		Face("left", 2.4, 3.7, 2.6, 4.1, WINDOW),
		*arches(arch),
	])


def tail_lights(z0: float, half: float) -> list[Face]:
	return [Face("back", -half + 0.1, -half + 0.6, z0, z0 + 0.5, TAIL), Face("back", half - 0.6, half - 0.1, z0, z0 + 0.5, TAIL)]


def van() -> list[Part]:
	half = WIDTH / 2
	box = Part(-4, 1.3, -half, half, 0.8, 6.4, True, ROOF, [
		*arches(-2.6),
		Face("back", -0.15, 0.15, 0.8, 6.4, WINDOW),
		*tail_lights(1.0, half),
	], white=True)
	luton = Part(1.3, 2.3, -half, half, 4.6, 6.4, True, ROOF, white=True)
	return [*running_gear(), box, luton, cab()]


def bus() -> list[Part]:
	half = WIDTH / 2
	windows = []
	for side in ("left", "right"):
		start = -3.6
		for n in range(5):
			windows.append(Face(side, start + n * 1.4, start + n * 1.4 + 1.0, 3.6, 5.5, WINDOW))
	body = Part(-4, 4, -half, half, 0.8, 6.6, True, ROOF, [
		*windows,
		*arches(2.6, -2.4),
		Face("front", -half + 0.25, half - 0.25, 3.0, 5.8, WINDSCREEN),
		Face("front", -half + 0.1, -half + 0.6, 1.4, 1.9, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.4, 1.9, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
		Face("back", -half + 0.5, half - 0.5, 3.8, 5.6, WINDOW),
		*tail_lights(1.5, half),
		Face("back", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
	])
	chassis = Part(-3.8, 3.8, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True)
	return [chassis, *wheels(2.6, -2.4, WIDTH), body]


SHUTTER = (176, 176, 170)
RIB = COMPANY_GREEN[3]
STEEL = (180, 186, 190)
STEEL_DARK = (120, 124, 128)
CABINET = (96, 98, 102)
PLATE = (232, 124, 24)
INSIDE = (60, 60, 62)
WOOD = (150, 112, 70)
FRAME = (84, 86, 90)


def box_van() -> list[Part]:
	"""A plain ribbed box lower than the food van's, with no luton over the cab, shut by a gray roller shutter."""
	half = WIDTH / 2
	ribs = [Face(side, s, s + 0.3, 0.9, 5.7, RIB) for s in (-3.1, -1.6, -0.1) for side in ("left", "right")]
	box = Part(-4, 1.3, -half, half, 0.8, 5.8, True, ROOF, [
		*arches(-2.6),
		*ribs,
		Face("back", -half + 0.2, half - 0.2, 1.6, 5.6, SHUTTER),
		*tail_lights(1.0, half),
	])
	return [*running_gear(), box, cab()]


def livestock_vents() -> list[Part]:
	"""A box like the box van's with three long vent slots along each side and across the back."""
	half = WIDTH / 2
	slots = [(2.9, 3.4), (3.8, 4.3), (4.7, 5.2)]
	vents = [Face(side, -3.7, 1.0, z0, z1, WINDOW) for z0, z1 in slots for side in ("left", "right")]
	back = [Face("back", -half + 0.2, half - 0.2, z0, z1, WINDOW) for z0, z1 in slots]
	box = Part(-4, 1.3, -half, half, 0.8, 5.6, True, ROOF, [*arches(-2.6), *vents, *back, *tail_lights(1.0, half)])
	return [*running_gear(), box, cab()]


def tank(s0: float, s1: float, half: float, z0: float, z1: float, body: bool, colour: Colour | None) -> list[Part]:
	"""A tank as three stacked boxes, the middle widest, so its section reads round once Gemini smooths it.

	Args:
		s0: The tank's back end.
		s1: The tank's front end.
		half: The middle box's half width.
		z0: The tank's bottom.
		z1: The tank's top.
		body: Whether the tank takes the company colour.
		colour: Its colour when it does not.

	Returns:
		The bottom, middle and top boxes.
	"""
	rim = (z1 - z0) * 0.18
	narrow = half * 0.7
	bottom = Part(s0 + 0.1, s1 - 0.1, -narrow, narrow, z0, z0 + rim, body, colour)
	middle = Part(s0, s1, -half, half, z0 + rim, z1 - rim, body, colour)
	top = Part(s0 + 0.1, s1 - 0.1, -narrow, narrow, z1 - rim, z1, body, colour)
	return [bottom, middle, top]


def fuel_oval() -> list[Part]:
	"""A short painted oval tank, flatter than the milk tank and no higher than the cab, with a hose cabinet at its back."""
	parts = tank(-3.5, 0.9, 1.25, 1.4, 4.0, True, None)
	parts[1].details.append(Face("back", -0.35, 0.35, 2.4, 2.9, PLATE))
	cabinet = Part(-4, -3.5, -1.1, 1.1, 0.8, 2.6, False, CABINET, [*tail_lights(1.0, 1.1)])
	return [*running_gear(), *parts, cabinet, cab()]


def livestock_truck() -> list[Part]:
	"""An open slatted body, rails with dark gaps between them over its whole height and across the back, under a gray roof."""
	half = WIDTH / 2
	# Gaps a row each at game size and two rows apart, since closer gaps merge into one dark band like a bus's windows.
	gaps = [(2.2, 2.8), (4.2, 4.8)]
	sides = [Face(side, -3.8, 1.1, z0, z1, WINDOW) for z0, z1 in gaps for side in ("left", "right")]
	posts = [Face(side, s, s + 0.4, 0.8, 6.0, RIB) for s in (-2.4, -0.7) for side in ("left", "right")]
	back = [Face("back", -half + 0.15, half - 0.15, z0 + 0.1, z1 - 0.1, WINDOW) for z0, z1 in gaps]
	box = Part(-4, 1.3, -half, half, 0.8, 6.0, True, ROOF, [*arches(-2.6), *sides, *posts, *back, *tail_lights(1.0, half)])
	return [*running_gear(), box, cab()]


def round_tank(s0: float, s1: float, radius: float, z0: float, z1: float, colour: Colour | None = None, bands: int = 5) -> list[Part]:
	"""A cylinder along the truck: stacked bands, narrower and shorter away from the middle, so its ends read round.

	Args:
		s0: The tank's back end along the truck.
		s1: Its front end.
		radius: Its half width at the middle band.
		z0: Its bottom height.
		z1: Its top height.
		colour: Bare metal's colour, or None for company colour paint.
		bands: How many bands it stacks.

	Returns:
		The bands, bottom first.
	"""
	height = (z1 - z0) / bands
	middle = (z0 + z1) / 2
	parts = []
	for k in range(bands):
		bottom = z0 + k * height
		across = math.sqrt(1 - ((bottom + height / 2 - middle) / ((z1 - z0) / 2)) ** 2)
		inset = 1.2 * (1 - across)
		parts.append(Part(s0 + inset, s1 - inset, -radius * across, radius * across, bottom, bottom + height, colour is None, colour))
	return parts


def fuel_tanker() -> list[Part]:
	"""A short round painted tank level with the cab roof, its orange plate on the back end above a low hose cabinet."""
	parts = round_tank(-3.7, 1.0, 1.25, 1.3, 4.4)
	parts[2].details.append(Face("back", -0.3, 0.3, 2.6, 3.1, PLATE))
	cabinet = Part(-4, -3.6, -1.0, 1.0, 0.8, 1.9, False, CABINET, [*tail_lights(1.0, 1.0)])
	return [*running_gear(), *parts, cabinet, cab()]


def milk_tanker() -> list[Part]:
	"""A short round tank in bare steel, level with the cab roof, with a company colour band along each side."""
	parts = tank(-4, 0.9, 1.15, 1.2, 4.4, False, STEEL)
	parts[1].details += [Face(side, -3.8, 0.7, 2.5, 3.0, COMPANY_GREEN[5]) for side in ("left", "right")]
	parts[1].details += tail_lights(1.6, 1.15)
	parts[2].details.append(Face("top", -1.9, -1.1, -0.35, 0.35, STEEL_DARK))
	return [*running_gear(), *parts, cab()]


def tipper() -> list[Part]:
	"""An open steel body with low sides, dark and empty inside, and a front wall whose canopy reaches over the cab roof."""
	half = WIDTH / 2
	rim = COMPANY_GREEN[6]
	edges = [
		Face("top", -3.9, 0.8, -half, -half + 0.25, rim), Face("top", -3.9, 0.8, half - 0.25, half, rim),
		Face("top", -3.9, -3.65, -half, half, rim),
	]
	subframe = Part(-3.9, 0.8, -half + 0.3, half - 0.3, 0.8, 1.5, False, under=True)
	body = Part(-3.9, 0.8, -half, half, 1.5, 3.4, True, INSIDE, [*edges, *tail_lights(1.6, half)])
	wall = Part(0.8, 1.2, -half, half, 1.5, 4.7, True, None)
	canopy = Part(1.2, 2.1, -half + 0.1, half - 0.1, 4.4, 4.7, True, None)
	return [*running_gear(), subframe, body, wall, canopy, cab()]


def flatbed() -> list[Part]:
	"""A bare deck of wooden planks with low green dropsides and a dark ladder headboard as tall as the cab."""
	half = WIDTH / 2
	deck = Part(-4, 1.0, -half, half, 1.3, 2.0, True, WOOD, [*tail_lights(1.4, half)])
	rungs = [Face(side, -half + 0.3, half - 0.3, z, z + 0.4, WINDOW) for z in (2.4, 3.2, 4.0) for side in ("back", "front")]
	headboard = Part(1.0, 1.3, -half, half, 2.0, 4.6, False, FRAME, rungs)
	return [*running_gear(), deck, headboard, cab()]


# Game lengths in eighths (user, 2026-10-19). A part's front sits at local s = 4, where the game keeps a shortened front.
LENGTHS = {
	"parcel_van": 4,
	"food_truck": 6, "box_truck": 6, "fuel_truck": 6, "milk_truck": 6, "stock_truck": 6, "tipper_truck": 6, "flat_truck": 6,
	"tractor": 4,
	"box_trailer": 7, "reefer_trailer": 7, "tank_trailer": 7, "tipper_trailer": 7, "flat_trailer": 7,
	"city_car": 4, "saloon": 4, "hatchback": 4, "estate": 4, "suv": 4,
}
LIGHT_BACK = 4 - LENGTHS["food_truck"]
LIGHT_CAB = 1.5


def parcel_van() -> list[Part]:
	"""A one-piece panel van in company colour all over: a tall body, a sloped windscreen stepped down to a short bonnet."""
	half = WIDTH / 2
	chassis = Part(0.2, 3.8, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True)
	windows = [Face(side, 2.4, 3.1, 3.2, 4.6, WINDOW) for side in ("left", "right")]
	doors = [Face(side, 1.55, 1.7, 0.9, 4.9, RIB) for side in ("left", "right")]
	body = Part(0, 3.2, -half, half, 0.8, 5.4, True, None, [
		*windows, *doors, *arches(0.8), *tail_lights(1.2, half),
		Face("back", -0.1, 0.1, 0.9, 5.2, RIB),
		Face("back", -half + 0.1, half - 0.1, 0.8, 1.1, BUMPER),
	])
	screen = Part(3.2, 3.6, -half + 0.1, half - 0.1, 0.8, 4.8, True, None, [Face("front", -half + 0.3, half - 0.3, 2.7, 4.6, WINDSCREEN)])
	bonnet = Part(3.6, 4.0, -half + 0.1, half - 0.1, 0.8, 2.6, True, None, [
		Face("front", -half + 0.1, -half + 0.6, 1.7, 2.2, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.7, 2.2, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
		*arches(3.1),
	])
	return [chassis, *wheels(3.1, 0.8, WIDTH), body, screen, bonnet]


def light_gear() -> list[Part]:
	return running_gear(LIGHT_BACK + 0.2, LIGHT_BACK + 1.3, 3.0)


def light_cab() -> Part:
	return cab(LIGHT_CAB, 3.0)


def food_truck() -> list[Part]:
	"""The food van shortened: a tall box overhanging the cab roof, which the cut turns white for a fridge."""
	half = WIDTH / 2
	box = Part(LIGHT_BACK, LIGHT_CAB, -half, half, 0.8, 6.0, True, ROOF, [
		*arches(LIGHT_BACK + 1.3),
		Face("back", -0.15, 0.15, 0.8, 6.0, WINDOW),
		*tail_lights(1.0, half),
	], white=True)
	luton = Part(LIGHT_CAB, LIGHT_CAB + 0.9, -half, half, 4.6, 6.0, True, ROOF, white=True)
	return [*light_gear(), box, luton, light_cab()]


def box_truck() -> list[Part]:
	"""The box van shortened: a ribbed company colour box with no luton, shut by a gray roller shutter."""
	half = WIDTH / 2
	ribs = [Face(side, s, s + 0.3, 0.9, 5.5, RIB) for s in (-1.1, 0.3) for side in ("left", "right")]
	box = Part(LIGHT_BACK, LIGHT_CAB, -half, half, 0.8, 5.6, True, ROOF, [
		*arches(LIGHT_BACK + 1.3),
		*ribs,
		Face("back", -half + 0.2, half - 0.2, 1.6, 5.4, SHUTTER),
		*tail_lights(1.0, half),
	])
	return [*light_gear(), box, light_cab()]


def fuel_truck() -> list[Part]:
	"""A round painted tank on two dark saddles, a gap under it, with a smaller domed cap on each end so the ends read round."""
	tank = round_tank(LIGHT_BACK + 0.5, 1.1, 1.25, 1.5, 4.4, bands=7)
	caps = [Part(LIGHT_BACK + 0.25, LIGHT_BACK + 0.5, -0.7, 0.7, 2.2, 3.7, True, None), Part(1.1, 1.3, -0.7, 0.7, 2.2, 3.7, True, None)]
	caps[0].details.append(Face("back", -0.3, 0.3, 2.6, 3.1, PLATE))
	saddles = [Part(s, s + 0.3, -0.8, 0.8, 0.8, 1.6, False, FRAME) for s in (LIGHT_BACK + 0.9, 0.4)]
	cabinet = Part(LIGHT_BACK, LIGHT_BACK + 0.25, -1.0, 1.0, 0.8, 1.9, False, CABINET, [*tail_lights(1.0, 1.0)])
	return [*light_gear(), *saddles, *tank, *caps, cabinet, light_cab()]


def milk_truck() -> list[Part]:
	"""The milk tanker shortened: a round bare steel tank with a company colour band along each side and a hatch on top."""
	parts = tank(LIGHT_BACK, 1.2, 1.15, 1.2, 4.4, False, STEEL)
	parts[1].details += [Face(side, LIGHT_BACK + 0.2, 1.0, 2.5, 3.0, COMPANY_GREEN[5]) for side in ("left", "right")]
	parts[1].details += tail_lights(1.6, 1.15)
	parts[2].details.append(Face("top", -0.8, -0.1, -0.35, 0.35, STEEL_DARK))
	return [*light_gear(), *parts, light_cab()]


def stock_truck() -> list[Part]:
	"""An open-topped slatted body: rails and wide dark gaps along the sides and across the back, dark inside from above."""
	half = WIDTH / 2
	# A whole row each at game size, as thinner gaps vanish there and the body reads as a closed box.
	gaps = [(1.8, 2.8), (3.6, 4.6)]
	sides = [Face(side, LIGHT_BACK + 0.2, LIGHT_CAB - 0.2, z0, z1, WINDOW) for z0, z1 in gaps for side in ("left", "right")]
	posts = [Face(side, s, s + 0.35, 0.8, 5.6, RIB) for s in (-0.9, 0.4) for side in ("left", "right")]
	back = [Face("back", -half + 0.15, half - 0.15, z0, z1, WINDOW) for z0, z1 in gaps]
	rim = COMPANY_GREEN[6]
	edges = [
		Face("top", LIGHT_BACK, LIGHT_CAB, -half, -half + 0.25, rim), Face("top", LIGHT_BACK, LIGHT_CAB, half - 0.25, half, rim),
		Face("top", LIGHT_BACK, LIGHT_BACK + 0.25, -half, half, rim), Face("top", LIGHT_CAB - 0.25, LIGHT_CAB, -half, half, rim),
	]
	body = Part(LIGHT_BACK, LIGHT_CAB, -half, half, 0.8, 5.6, True, INSIDE, [*arches(LIGHT_BACK + 1.3), *sides, *posts, *back, *edges, *tail_lights(1.0, half)])
	return [*light_gear(), body, light_cab()]


def tipper_truck() -> list[Part]:
	"""The tipper shortened: an open steel body with low sides, dark inside, and a front wall whose canopy reaches over the cab."""
	half = WIDTH / 2
	rim = COMPANY_GREEN[6]
	front = LIGHT_CAB - 0.4
	edges = [
		Face("top", LIGHT_BACK + 0.1, front, -half, -half + 0.25, rim), Face("top", LIGHT_BACK + 0.1, front, half - 0.25, half, rim),
		Face("top", LIGHT_BACK + 0.1, LIGHT_BACK + 0.35, -half, half, rim),
	]
	subframe = Part(LIGHT_BACK + 0.1, front, -half + 0.3, half - 0.3, 0.8, 1.5, False, under=True)
	body = Part(LIGHT_BACK + 0.1, front, -half, half, 1.5, 3.4, True, INSIDE, [*edges, *tail_lights(1.6, half)])
	wall = Part(front, LIGHT_CAB, -half, half, 1.5, 4.7, True, None)
	canopy = Part(LIGHT_CAB, LIGHT_CAB + 0.9, -half + 0.1, half - 0.1, 4.4, 4.7, True, None)
	return [*light_gear(), subframe, body, wall, canopy, light_cab()]


def flat_truck() -> list[Part]:
	"""The flatbed shortened: a bare deck of wooden planks with low green dropsides and a dark ladder headboard as tall as the cab."""
	half = WIDTH / 2
	front = LIGHT_CAB - 0.3
	deck = Part(LIGHT_BACK, front, -half, half, 1.3, 2.0, True, WOOD, [*tail_lights(1.4, half)])
	rungs = [Face(side, -half + 0.3, half - 0.3, z, z + 0.4, WINDOW) for z in (2.4, 3.2, 4.0) for side in ("back", "front")]
	headboard = Part(front, LIGHT_CAB, -half, half, 2.0, 4.6, False, FRAME, rungs)
	return [*light_gear(), deck, headboard, light_cab()]


# A trailer's front overhangs the tractor's fifth wheel, past its frame's s = 4, at the fifth wheel's height.
TRAILER_BACK = 4 - LENGTHS["box_trailer"]
TRAILER_FRONT = 6.0
TRAILER_FLOOR = 1.3
TRAILER_DECK = 2.0


def tractor() -> list[Part]:
	"""A short semi tractor: a tall flat-fronted cab with a roof deflector, and a bare chassis behind it with the fifth wheel."""
	half = WIDTH / 2
	chassis = Part(0.1, 3.9, -half + 0.3, half - 0.3, 0.3, 1.0, False, under=True)
	# Its top meets the trailer frame's bottom, so the coupled mask draws the plate under the trailer.
	fifth = Part(0.3, 1.7, -0.8, 0.8, 1.0, TRAILER_FLOOR, False, FRAME)
	cab = Part(1.9, 4, -half + 0.1, half - 0.1, 0.8, 6.2, True, None, [
		Face("front", -half + 0.3, half - 0.3, 3.5, 5.9, WINDSCREEN),
		Face("front", -0.6, 0.6, 1.9, 2.9, FRAME),
		Face("front", -half + 0.1, -half + 0.6, 1.4, 1.9, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.4, 1.9, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
		Face("right", 3.0, 3.8, 3.5, 5.7, WINDOW),
		Face("left", 3.0, 3.8, 3.5, 5.7, WINDOW),
		*arches(3.1),
	])
	deflector = Part(2.3, 3.7, -half + 0.2, half - 0.2, 6.2, 7.0, True, None)
	return [chassis, *wheels(3.1, 0.9, WIDTH), fifth, cab, deflector]


def trailer_gear() -> list[Part]:
	"""A trailer's frame, three axles close together near the back, the landing legs under the front and the rear bar."""
	half = WIDTH / 2
	frame = Part(TRAILER_BACK + 0.1, TRAILER_FRONT - 0.2, -half + 0.4, half - 0.4, TRAILER_FLOOR, TRAILER_DECK, False, FRAME)
	tyres = [
		Part(s - 0.42, s + 0.42, t0, t1, 0, 1.3, False, TYRE, under=True)
		for s in (TRAILER_BACK + 0.9, TRAILER_BACK + 1.8, TRAILER_BACK + 2.7)
		for t0, t1 in ((-half + 0.05, -half + 0.6), (half - 0.6, half - 0.05))
	]
	legs = [Part(3.3, 3.6, t0, t1, 0.2, TRAILER_FLOOR, False, FRAME, under=True) for t0, t1 in ((-half + 0.4, -half + 0.7), (half - 0.7, half - 0.4))]
	bar = Part(TRAILER_BACK, TRAILER_BACK + 0.2, -half + 0.2, half - 0.2, 0.6, 1.0, False, BUMPER, under=True)
	return [*tyres, *legs, bar, frame]


def trailer_arches() -> list[Face]:
	return [
		Face(side, s - 0.42, s + 0.42, TRAILER_DECK, TRAILER_DECK + 0.2, TYRE)
		for s in (TRAILER_BACK + 0.9, TRAILER_BACK + 1.8, TRAILER_BACK + 2.7) for side in ("left", "right")
	]


TRAILER_TOP = 7.2


def box_trailer() -> list[Part]:
	"""A tall ribbed company colour box with a gray roof and two rear doors."""
	half = WIDTH / 2
	ribs = [Face(side, s, s + 0.3, TRAILER_DECK + 0.1, TRAILER_TOP - 0.1, RIB) for s in (-1.6, 0.2, 2.0, 3.8) for side in ("left", "right")]
	box = Part(TRAILER_BACK, TRAILER_FRONT, -half, half, TRAILER_DECK, TRAILER_TOP, True, ROOF, [
		*ribs,
		Face("back", -0.1, 0.1, TRAILER_DECK + 0.1, TRAILER_TOP - 0.1, RIB),
		*tail_lights(TRAILER_DECK + 0.2, half),
	])
	return [*trailer_gear(), box]


def reefer_trailer() -> list[Part]:
	"""A smooth box the cut turns white for a fridge, with a dark fridge unit high on its front end."""
	half = WIDTH / 2
	box = Part(TRAILER_BACK, TRAILER_FRONT - 0.3, -half, half, TRAILER_DECK, TRAILER_TOP, True, ROOF, [
		Face("back", -0.1, 0.1, TRAILER_DECK + 0.1, TRAILER_TOP - 0.1, WINDOW),
		*tail_lights(TRAILER_DECK + 0.2, half),
	], white=True)
	unit = Part(TRAILER_FRONT - 0.3, TRAILER_FRONT, -0.9, 0.9, 4.4, 6.8, False, CABINET)
	return [*trailer_gear(), box, unit]


def tank_trailer() -> list[Part]:
	"""A round bare steel tank with a company colour band along each side and a walkway on top."""
	tank_parts = round_tank(TRAILER_BACK, TRAILER_FRONT, 1.25, TRAILER_DECK, 6.4, STEEL, bands=7)
	middle = tank_parts[3]
	# Taller than its band, as a band a pixel high or less vanishes. The band above covers what reaches past its top.
	middle.details += [Face(side, TRAILER_BACK + 0.6, TRAILER_FRONT - 0.6, 3.2, 4.5, COMPANY_GREEN[5]) for side in ("left", "right")]
	tank_parts[-1].details.append(Face("top", -1.5, 3.5, -0.3, 0.3, STEEL_DARK))
	bar = Part(TRAILER_BACK, TRAILER_BACK + 0.3, -1.0, 1.0, TRAILER_FLOOR, TRAILER_DECK + 0.4, False, CABINET, [*tail_lights(TRAILER_FLOOR + 0.1, 1.0)])
	return [*trailer_gear(), *tank_parts, bar]


def tipper_trailer() -> list[Part]:
	"""A long open steel body with tall straight sides, dark and empty inside, and a tailgate at the back."""
	half = WIDTH / 2
	rim = COMPANY_GREEN[6]
	top = 5.0
	edges = [
		Face("top", TRAILER_BACK, TRAILER_FRONT, -half, -half + 0.25, rim), Face("top", TRAILER_BACK, TRAILER_FRONT, half - 0.25, half, rim),
		Face("top", TRAILER_BACK, TRAILER_BACK + 0.25, -half, half, rim), Face("top", TRAILER_FRONT - 0.25, TRAILER_FRONT, -half, half, rim),
	]
	body = Part(TRAILER_BACK, TRAILER_FRONT, -half, half, TRAILER_DECK, top, True, INSIDE, [
		*edges,
		Face("back", -half + 0.1, half - 0.1, top - 0.6, top - 0.3, RIB),
		*tail_lights(TRAILER_DECK + 0.2, half),
	])
	return [*trailer_gear(), body]


def flat_trailer() -> list[Part]:
	"""A bare deck of wooden planks with low green dropsides and a dark ladder headboard at its front."""
	half = WIDTH / 2
	front = TRAILER_FRONT - 0.3
	deck = Part(TRAILER_BACK, front, -half, half, TRAILER_DECK, TRAILER_DECK + 0.6, True, WOOD, [*tail_lights(TRAILER_DECK + 0.05, half)])
	rungs = [Face(side, -half + 0.3, half - 0.3, z, z + 0.4, WINDOW) for z in (3.2, 4.0, 4.8) for side in ("back", "front")]
	headboard = Part(front, TRAILER_FRONT, -half, half, TRAILER_DECK, 5.6, False, FRAME, rungs)
	return [*trailer_gear(), deck, headboard]


TRACTOR = "tractor"
SEMI: dict[str, Callable[[], list[Part]]] = {
	TRACTOR: tractor, "box_trailer": box_trailer, "reefer_trailer": reefer_trailer, "tank_trailer": tank_trailer,
	"tipper_trailer": tipper_trailer, "flat_trailer": flat_trailer,
}
TRAILERS = [name for name in SEMI if name != TRACTOR]
# The two drawn views a straight road shows, the other two mirrored from them.
STRAIGHT = ["NE", "SE"]


def shifted(parts: list[Part], ds: float) -> list[Part]:
	"""Copies of the parts moved ds along the vehicle, details on the sides and top with them."""
	out = []
	for part in parts:
		details = [replace(face, a0=face.a0 + ds, a1=face.a1 + ds) if face.side in ("left", "right", "top") else face for face in part.details]
		out.append(replace(part, s0=part.s0 + ds, s1=part.s1 + ds, details=details))
	return out


GUIDE = "guide_bus"
COLUMN_MIDDLE = {"N": 18, "NE": 40, "E": 72, "SE": 104, "S": 126}
# Each row's bottom by the number of rows a picture holds.
ROW_BOTTOMS = {2: (44, 86), 3: (32, 66, 100)}


def bounds(outlines: list[list[Point]]) -> tuple[float, float, float, float]:
	xs = [x for outline in outlines for x, _ in outline]
	ys = [y for outline in outlines for _, y in outline]
	return min(xs), max(xs), min(ys), max(ys)


@dataclass
class VehicleMockup:
	"""Two or three vehicles' drawn views in one scene, a row each from the top, with the Gemini prompt, as gemini_draw takes a mockup."""

	name: str
	prompt: str
	# The picture Gemini matches for style, under art/.
	style: str
	vehicles: dict[str, Callable[[], list[Part]]]
	# Vehicles already cut, as (art folder, vehicle), that the preview shows below this mockup's vehicles.
	beside: list[tuple[str, str]] = field(default_factory=list)
	# Whether the top row holds the bus as a size guide for Gemini, which the cut drops.
	guide: bool = False
	# A cut-only option's plain option, whose picture and reference mockup it reuses, since only its white parts differ.
	source: str = ""

	def rows(self) -> dict[str, Callable[[], list[Part]]]:
		return {GUIDE: bus, **self.vehicles} if self.guide else self.vehicles

	def painted(self, vehicle: str, direction: str) -> list[tuple[list[Point], Colour, Part]]:
		return View(self.rows()[vehicle](), direction).painted()

	def origin(self, vehicle: str, direction: str) -> tuple[int, int]:
		"""Where a view's frame origin goes in the scene, so its middle column and bottom sit at its column and row.

		On whole pixels, so a tractor and a trailer drawn in different rows or pictures meet as the coupled mockup does.
		"""
		left, right, _, bottom = bounds([outline for outline, _, _ in self.painted(vehicle, direction)])
		row = list(self.rows()).index(vehicle)
		return round(COLUMN_MIDDLE[direction] - (left + right) / 2), round(ROW_BOTTOMS[len(self.rows())][row] - bottom)

	def placed(self, vehicle: str, direction: str) -> list[tuple[list[Point], Colour, Part]]:
		dx, dy = self.origin(vehicle, direction)
		return [([(x + dx, y + dy) for x, y in outline], colour, part) for outline, colour, part in self.painted(vehicle, direction)]

	def layer(self, vehicle: str, direction: str) -> Image.Image:
		image = Image.new("RGBA", SIZE)
		draw = ImageDraw.Draw(image)
		for outline, colour, _ in self.placed(vehicle, direction):
			draw.polygon(outline, fill=(*colour, 255))
		return image

	def white_layer(self, vehicle: str, direction: str) -> Image.Image:
		"""Where a view shows a white part, drawn in the same order as its layer, so a part in front hides one behind."""
		image = Image.new("L", SIZE)
		draw = ImageDraw.Draw(image)
		for outline, _, part in self.placed(vehicle, direction):
			draw.polygon(outline, fill=255 if part.white else 0)
		return image

	def hidden(self, vehicle: str, direction: str) -> Image.Image:
		"""Where a semi part's straight road view hides behind the other part, coupled as the game places them.

		Only the nearer part, which the game draws over the farther, drops these pixels, so this is empty for a turn view and for the farther part.
		"""
		image = Image.new("L", SIZE)
		if vehicle not in SEMI or direction not in STRAIGHT:
			return image
		tractor_nearer = sum(HEADING[direction]) > 0
		if (vehicle == TRACTOR) != tractor_nearer:
			return image
		# The game places a trailer the tractor's length behind it, while View scales s by the view's length scale.
		gap = LENGTHS[TRACTOR] / LENGTH_SCALE[direction]
		partners = [shifted(SEMI[name](), -gap) for name in TRAILERS] if vehicle == TRACTOR else [shifted(tractor(), gap)]
		dx, dy = self.origin(vehicle, direction)
		hidden = self.layer(vehicle, direction).getchannel("A")
		for partner in partners:
			theirs = {id(part) for part in partner}
			mask = Image.new("L", SIZE)
			draw = ImageDraw.Draw(mask)
			for outline, _, part in View([*self.vehicles[vehicle](), *partner], direction).painted():
				draw.polygon([(x + dx, y + dy) for x, y in outline], fill=255 if id(part) in theirs else 0)
			hidden = ImageChops.darker(hidden, mask)
		return hidden

	def views(self) -> list[tuple[str, str]]:
		return [(vehicle, direction) for vehicle in self.vehicles for direction in DRAWN]

	def guide_views(self) -> list[tuple[str, str]]:
		return [(GUIDE, direction) for direction in DRAWN] if self.guide else []

	def scene(self) -> Image.Image:
		image = Image.new("RGBA", SIZE, (*BLUE, 255))
		for vehicle, direction in self.guide_views() + self.views():
			image.alpha_composite(self.layer(vehicle, direction))
		return image.convert("RGB")


TRUCK_PROMPT = """Isometric pixel art of two small trucks, {pair}, each shown driving in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. The top row is the {top}, the bottom row the {bottom}. From left to right each row shows the same truck driving straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every truck where it is, facing the same way, and the same size. The second attached image is our delivery van in the same five views. Match its pixel art style, shading and level of detail, and give both trucks exactly its cab: the same shape, dark windscreen, dark side window, pale yellow headlights, gray bumper and black tyres. Only the body behind the cab differs. Do not draw the van itself.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the trucks: no road, no ground, no shadows.
- No text, letters, numbers or logos anywhere. No people, no animals, no load.

Content:
- Both are light modern trucks that carry 5 tonnes, as long as the van: small, short and light, nothing like a big lorry.
- {top_text}
- {bottom_text}

Paint the cab and every painted panel in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour, as the van is. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""

TRUCKS = {
	"box": ("box van", box_van, "The box van: a plain square box body behind the cab, a little lower than the van's box and with no part of it over the cab roof. Thin darker green vertical ribs along the box sides, a light gray roller shutter door at the back between two small red lights, a light gray roof."),
	"livestock_vents": ("livestock truck", livestock_vents, "The livestock truck: a box body for a few cattle, with three long dark ventilation slots running along the upper half of each side and across the back, a light gray roof, two small red lights at the back."),
	"fuel_oval": ("fuel tanker", fuel_oval, "The fuel tanker: a short tank of 5,000 litres, a flattened oval in section, painted bright green, sitting low on the chassis with its top no higher than the cab roof. A small dark gray hose cabinet at the back under the tank's end, and a small plain orange square plate on the tank's back end. A small local delivery tanker, not a big tank lorry: the tank is under twice as long as the cab."),
	"livestock": ("livestock truck", livestock_truck, "The livestock truck: an open slatted body for a few cattle, like a railway cattle wagon: long horizontal bright green rails with dark gaps between them that you can see through to the dark inside and the far side's rails, two upright posts on each side, a light gray roof on top and a slatted tailgate at the back. From every side the stripes of rails and gaps must read at once, never as a closed box or as a row of windows."),
	"fuel": ("fuel tanker", fuel_tanker, "The fuel tanker: a short, clearly round tank of 5,000 litres, a cylinder lying along the truck, painted bright green all over, with rounded domed ends that show at the back and front of the tank, so every view, the angled ones too, reads as a tank and never as a van. It sits low on the chassis with its top level with the cab roof. A small dark gray hose cabinet under the tank's back end, and a small plain orange square plate on the back end above it. A small local delivery tanker, not a big tank lorry: the tank is under twice as long as the cab, and it looks nothing like a bare steel milk tank."),
	"milk": ("milk tanker", milk_tanker, "The milk tanker: a short round tank of 5,000 litres in bare polished stainless steel, light silver gray with bright highlights, not painted, with one bright green band along each side and a small hatch on top. It sits low on the chassis with its top level with the cab roof. A small farm collection tanker, not a big tank lorry: the tank is under twice as long as the cab. It must look nothing like the fuel tanker, which is painted green all over."),
	"tipper": ("tipper", tipper, "The tipper: an open steel tipping body with low straight sides, painted bright green, its inside dark gray and empty, a raised front wall behind the cab with a short canopy reaching over the cab roof, and a dark chassis under the body."),
	"flatbed": ("flatbed", flatbed, "The flatbed: a flat open deck of brown wooden planks with low bright green dropsides, empty, and a dark gray ladder frame headboard behind the cab, as tall as the cab roof."),
}


def truck_mockup(name: str, top: str, bottom: str) -> VehicleMockup:
	"""A picture of two of the six 5 t trucks, drawn on the food van's cab in its style."""
	top_name, top_parts, top_text = TRUCKS[top]
	bottom_name, bottom_parts, bottom_text = TRUCKS[bottom]
	prompt = TRUCK_PROMPT.format(
		pair=f"a {top_name} and a {bottom_name}", top=top_name, bottom=bottom_name, top_text=top_text, bottom_text=bottom_text,
	)
	return VehicleMockup(name, prompt, "vehicle_test/style_food_van.png", {top: top_parts, bottom: bottom_parts}, [("vehicle_test", "van")])


MOCKUP = VehicleMockup("vehicle_test", PROMPT, "vehicle_test/style_roadhog.png", {"van": van, "bus": bus})
MOCKUPS = [
	MOCKUP,
	truck_mockup("trucks_box", "box", "livestock_vents"),
	# Both tankers in one picture, so Gemini sets their looks against each other.
	truck_mockup("trucks_tank", "fuel_oval", "milk"),
	truck_mockup("trucks_open", "tipper", "flatbed"),
	# The redraw of the two that read as vans at normal zoom (user, 2026-10-19).
	truck_mockup("trucks_stock_fuel", "livestock", "fuel"),
]


SIZED_PROMPT = """Isometric pixel art of {count} {kind}, {names}, each shown in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. {rows} From left to right each row shows the same one facing straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every one where it is, facing the same way, and exactly as long and as tall as its blocks, since the rows differ in length on purpose. {style} Match its pixel art style, shading and level of detail. {cab}

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the vehicles: no road, no ground, no shadows.
- No text, letters, numbers or logos anywhere. No people, no animals, no load.

Content:
{content}

Paint every painted panel in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour, as the food van is. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""

LIGHT_CAB_TEXT = "Give every truck exactly its cab: the same shape, dark windscreen, dark side window, pale yellow headlights, gray bumper and black tyres. Only the body behind the cab differs."
SEMI_STYLE_TEXT = "The second attached image is our food van in the same five views."
SEMI_STYLE_END = " Do not draw the food van itself."
# The full length food van made Gemini draw the light trucks as long as itself, so these pictures show it shortened.
LIGHT_STYLE = "vehicle_test/style_short_food_van.png"
LIGHT_STYLE_TEXT = "The second attached image is our food truck in the same five views, a light truck as long as the trucks to draw."
LIGHT_SIZE_TEXT = "- The trucks are light 7.5 tonne delivery trucks as long as the food truck in the second image, a cab and a short body, nothing like a big lorry. Keep each exactly as long and as tall as its blocks in every view, the angled views too, and never enlarge one to fill its column."
SIZED: dict[str, tuple[str, str]] = {
	"parcel_van": ("parcel van", "The parcel van: a small modern one-piece panel van like a parcel delivery firm's, the size of a large car and shorter than the trucks. A tall body painted bright green all over, roof included, a sloping dark windscreen over a short bonnet, a small dark side window by the driver, a thin darker line for the sliding side door, two rear doors with a thin dark line between them, small red lights at the back, pale yellow headlights, a gray bumper and black tyres. It has no separate cab: one smooth body from front to back."),
	"food_truck": ("food truck", "The food truck: the truck in the second image, a tall square box body behind the cab, the box overhanging the cab roof at the front, a light gray roof, a thin dark line between the two back doors and two small red lights at the back."),
	"box_truck": ("box truck", "The box truck: a plain square box body behind the cab, a little lower than the food truck's box and with no part of it over the cab roof. Thin darker green vertical ribs along the box sides, a light gray roller shutter door at the back between two small red lights, a light gray roof."),
	"fuel_truck": ("fuel tanker", "The fuel tanker: a short, clearly round tank lying along the truck, a cylinder painted bright green all over, with domed round ends that bulge out at its back and front, so the angled views read as a tank and never as a box. It rests on two dark saddles with a dark gap under it above the chassis, its top level with the cab roof. A small dark gray hose cabinet under the tank's back end, and a small plain orange square plate on the back end. It looks nothing like the bare steel milk tank."),
	"milk_truck": ("milk tanker", "The milk tanker: a short round tank in bare polished stainless steel, light silver gray with bright highlights, not painted, with one bright green band along each side and a small hatch on top. It sits low on the chassis with its top level with the cab roof. It must look nothing like the fuel tanker, which is painted green all over."),
	"stock_truck": ("livestock truck", "The livestock truck: an open-topped slatted body for a few cattle, like a railway cattle wagon with no roof: long horizontal bright green rails along each side and across the back, with wide gaps between them that show the dark inside, never the background, two upright posts on each side, a solid lower panel and dark inside from above. From the side, from the angles and from above, the stripes of rails and gaps and the open dark top must read at once, never as a closed box. In the second column it drives away up and to the right, its back at the lower left nearest the camera and its cab at the upper right, as every other vehicle there."),
	"tipper_truck": ("tipper", "The tipper: an open steel tipping body with low straight sides, painted bright green, its inside dark gray and empty, a raised front wall behind the cab with a short canopy reaching over the cab roof, and a dark chassis under the body. It is small and short, the deck no longer than the food truck's box: in the angled views it is no wider than three quarters of the bus above it."),
	"flat_truck": ("flatbed", "The flatbed: a flat open deck of brown wooden planks with low bright green dropsides, empty, and a dark gray ladder frame headboard behind the cab, as tall as the cab roof. It is small and short, the deck no longer than the food truck's box: in the angled views it is no wider than three quarters of the bus above it."),
	TRACTOR: ("tractor unit", "The tractor unit: a short modern semi tractor, as long as a small van. A tall flat-fronted truck cab painted bright green with a big dark windscreen, a dark grille, a dark side window, pale yellow headlights, a gray bumper and a green roof deflector on top. Behind the cab a short bare dark chassis over the rear wheels with a dark gray fifth wheel coupling plate on it, and nothing else."),
	"box_trailer": ("box semitrailer", "The box semitrailer: a long tall box painted bright green with thin darker green vertical ribs along its sides, a light gray roof, two rear doors with a thin dark line between them and two small red lights at the back."),
	"reefer_trailer": ("refrigerated semitrailer", "The refrigerated semitrailer: a long tall box painted bright green with smooth plain sides and no ribs, a light gray roof, a dark gray fridge unit high on its front end, two rear doors with a thin dark line between them and two small red lights at the back."),
	"tank_trailer": ("tank semitrailer", "The tank semitrailer: a long round tank lying along it in bare polished stainless steel, light silver gray with bright highlights, not painted, with rounded ends, one bright green band along each side, a dark walkway along its top and a small dark cabinet with red lights under its back end."),
	"tipper_trailer": ("tipping semitrailer", "The tipping semitrailer for bulk loads: a long open steel body with tall straight sides, painted bright green, its inside dark gray and empty, a darker green tailgate band at the back and two small red lights."),
	"flat_trailer": ("flatbed semitrailer", "The flatbed semitrailer: a long flat open deck of brown wooden planks with low bright green sides, empty, a dark gray ladder frame headboard at its front and small red lights at the back."),
}
# Gemini drew each light vehicle as long as the food van of the style picture until told, as it drew the tractor as big as the trailers.
VAN_SIZE_TEXT = "The parcel van is short and small on purpose: keep it exactly as long and as tall as its blocks, clearly shorter than the trucks below it, and never enlarge it to fill its row."
SEMI_TEXT = "- The tractor unit and the semitrailers are each drawn standing alone, because the game hitches a trailer to the tractor itself. No trailer is coupled to a tractor and no tractor pulls anything."
TRAILER_TEXT = "- Every semitrailer has the same underside: a dark frame, three axles of black tyres close together near the back, and two thin dark landing legs under the front, which stands on them since no tractor holds it up."
FUNCTIONS: dict[str, Callable[[], list[Part]]] = {
	"parcel_van": parcel_van, "food_truck": food_truck, "box_truck": box_truck, "fuel_truck": fuel_truck, "milk_truck": milk_truck,
	"stock_truck": stock_truck, "tipper_truck": tipper_truck, "flat_truck": flat_truck, **SEMI,
}


GUIDE_ROW_TEXT = "The top row is a city bus, a size guide: draw it as a plain city bus in the same style."
GUIDE_SIZE_TEXT = "- The bus in the top row shows the size: every truck is clearly shorter than the bus in every view, the angled views too, exactly as its blocks are."


def sized_mockup(name: str, vehicles: list[str], guide: bool = False) -> VehicleMockup:
	"""A picture of two or three vehicles of the sized freight ladder, each row drawn to its game length in the food van's style.

	With guide, the bus takes the top row above two vehicles, so Gemini sizes them against it.
	"""
	labels = [SIZED[vehicle][0] for vehicle in vehicles]
	places = (["top", "middle", "bottom"] if len(vehicles) + guide == 3 else ["top", "bottom"])[guide:]
	rows = "The " + ", the ".join(f"{place} row is the {label}" if n == 0 else f"{place} row the {label}" for n, (place, label) in enumerate(zip(places, labels))) + "."
	if guide:
		rows = f"{GUIDE_ROW_TEXT} {rows}"
	semi = vehicles[0] in SEMI
	count = "three" if len(vehicles) + guide == 3 else "two"
	# The first try of the van picture broke the grid into extra rows, which the semi pictures never did.
	layout = f"- Draw exactly {count} rows of five views each, one vehicle a row, and nothing else: no extra rows, no extra vehicles."
	content = [SEMI_TEXT, TRAILER_TEXT] if semi else [layout, LIGHT_SIZE_TEXT]
	if guide:
		content.append(GUIDE_SIZE_TEXT)
	content += [f"- {SIZED[vehicle][1]}" for vehicle in vehicles]
	trucks = [vehicle for vehicle in vehicles if vehicle != "parcel_van"]
	cab = "" if semi else LIGHT_CAB_TEXT if len(trucks) == len(vehicles) else LIGHT_CAB_TEXT + " The parcel van has a body of its own. " + VAN_SIZE_TEXT
	if TRACTOR in vehicles:
		cab = "Give the tractor unit a cab in the same style as the food van's, but taller and flat-fronted. The tractor unit is short and small on purpose: keep it exactly as long and as tall as its blocks, its cab no bigger than in the blocks, and never enlarge it to fill its row."
	cab += SEMI_STYLE_END if semi else ""
	names = " and ".join(filter(None, [", ".join(f"a {label}" for label in labels[:-1]), f"a {labels[-1]}"]))
	if guide:
		names += " below a city bus"
	kind = "road vehicle parts" if semi else "road vehicles"
	style = SEMI_STYLE_TEXT if semi else LIGHT_STYLE_TEXT
	prompt = SIZED_PROMPT.format(count=count, kind=kind, names=names, rows=rows, style=style, cab=cab, content="\n".join(content))
	style_picture = "vehicle_test/style_food_van.png" if semi else LIGHT_STYLE
	return VehicleMockup(name, prompt, style_picture, {vehicle: FUNCTIONS[vehicle] for vehicle in vehicles}, [("vehicle_test", "bus")], guide)


# Drawn in this order, the semi first, so a short budget leaves the half tile trucks in use.
SIZED_MOCKUPS = [
	sized_mockup("semi_boxes", [TRACTOR, "box_trailer", "reefer_trailer"]),
	sized_mockup("semi_bulk", ["tank_trailer", "tipper_trailer", "flat_trailer"]),
	# The parcel van comes from here. Without the bus to size them by, Gemini drew the trucks about as long as the bus.
	sized_mockup("light_vans", ["parcel_van", "food_truck", "box_truck"]),
	sized_mockup("light_tanks", ["fuel_truck", "milk_truck"], guide=True),
	sized_mockup("light_boxes", ["food_truck", "box_truck"], guide=True),
	sized_mockup("light_stock", ["stock_truck", "tipper_truck"], guide=True),
	# The flatbed alone under the bus broke the grid into four rows, as the two row van picture did.
	sized_mockup("light_open", ["tipper_truck", "flat_truck"], guide=True),
]
MOCKUPS += SIZED_MOCKUPS


# The big bus and the coach stay a full tile, the most one part can be, so bay stops still take them. Their height shows their size.
LENGTHS |= {"big_bus": 8, "coach": 8, "electric_bus": 8}
DECKER_TOP = 9.4
DECK_SPLIT = 5.4
COACH_TOP = 7.6
AIR_UNIT = (150, 152, 150)


def bus_front(half: float) -> list[Face]:
	"""Headlights and bumper low on a bus front."""
	return [
		Face("front", -half + 0.1, -half + 0.6, 1.4, 1.9, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.4, 1.9, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER),
	]


def bus_back(half: float) -> list[Face]:
	return [*tail_lights(1.5, half), Face("back", -half + 0.1, half - 0.1, 0.8, 1.2, BUMPER)]


def split_faces(faces: list[Face], z: float) -> tuple[list[Face], list[Face]]:
	"""Side, front and back details cut at height z into what lies below it and above it, for two stacked parts."""
	assert all(face.side != "top" for face in faces), "a top face's ranges run along and across, not up"
	below = [replace(face, b1=min(face.b1, z)) for face in faces if face.b0 < z]
	above = [replace(face, b0=max(face.b0, z)) for face in faces if face.b1 > z]
	return below, above


def window_row(s0: float, s1: float, count: int, z0: float, z1: float, pillar: float) -> list[Face]:
	"""A row of side windows on both sides, count panes between s0 and s1 split by pillars, or one band when pillar is 0."""
	pane = (s1 - s0 - pillar * (count - 1)) / count
	return [
		Face(side, s0 + n * (pane + pillar), s0 + n * (pane + pillar) + pane, z0, z1, WINDOW)
		for n in range(count) for side in ("left", "right")
	]


def decker(white_upper: bool = False, glazed: bool = False) -> list[Part]:
	"""A full tile double decker, the city bus's length and 1.4 times its height, as a lower and an upper deck box.

	The decks are separate parts so the two tone option can whiten the upper deck alone, with the same mockup as the plain one.
	"""
	half = WIDTH / 2
	if glazed:
		lower_windows = window_row(-3.7, 2.3, 1, 3.0, 5.0, 0)
		upper_windows = window_row(-3.7, 3.8, 1, 6.0, 8.6, 0)
		front = [Face("front", -half + 0.2, half - 0.2, 2.6, 8.8, WINDSCREEN)]
	else:
		lower_windows = window_row(-3.6, 2.2, 4, 3.0, 5.0, 0.3)
		upper_windows = window_row(-3.7, 3.7, 5, 6.0, 8.4, 0.3)
		front = [Face("front", -half + 0.25, half - 0.25, 2.6, 5.0, WINDSCREEN), Face("front", -half + 0.25, half - 0.25, 6.0, 8.6, WINDSCREEN)]
	doors = [Face(side, 2.5, 3.5, 1.0, 5.0, WINDOW) for side in ("left", "right")]
	front_lower, front_upper = split_faces(front, DECK_SPLIT)
	lower = Part(-4, 4, -half, half, 0.8, DECK_SPLIT, True, None, [
		*lower_windows, *doors, *front_lower, *arches(2.6, -2.4), *bus_front(half), *bus_back(half),
	])
	upper = Part(-4, 4, -half, half, DECK_SPLIT, DECKER_TOP, True, ROOF, [
		*upper_windows, *front_upper, Face("back", -half + 0.4, half - 0.4, 6.2, 8.4, WINDOW),
	], white=white_upper)
	chassis = Part(-3.8, 3.8, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True)
	return [chassis, *wheels(2.6, -2.4, WIDTH), lower, upper]


def coach(white_upper: bool = False, panoramic: bool = False) -> list[Part]:
	"""A full tile high floor coach, a fifth taller than the city bus, its windows high over the luggage bays.

	A company colour skirt below the bay doors is its own part, so the white option keeps it painted.
	"""
	half = WIDTH / 2
	skirt_top = 2.2
	window_bottom = 4.0 if panoramic else 4.4
	window_top = COACH_TOP - 0.3 if panoramic else 6.8
	windows = window_row(-3.7, 2.6, 5, window_bottom, window_top, 0.15 if panoramic else 0.25)
	bays = [Face(side, s, s + 0.15, skirt_top + 0.2, 3.8, RIB) for s in (-2.6, -0.9, 0.8) for side in ("left", "right")]
	door_skirt, door_body = split_faces([Face(side, 2.8, 3.6, 1.0, window_top, WINDOW) for side in ("left", "right")], skirt_top)
	skirt = Part(-4, 4, -half, half, 0.8, skirt_top, True, None, [*door_skirt, *arches(2.6, -2.2), *bus_front(half), *bus_back(half)])
	body = Part(-4, 4, -half, half, skirt_top, COACH_TOP, True, None if panoramic else ROOF, [
		*windows, *bays, *door_body,
		Face("front", -half + 0.2, half - 0.2, 3.0, COACH_TOP - 0.2, WINDSCREEN),
		Face("back", -half + 0.4, half - 0.4, 5.4, 6.8, WINDOW),
	], white=white_upper)
	parts = [Part(-3.8, 3.8, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True), *wheels(2.6, -2.2, WIDTH), skirt, body]
	if panoramic:
		parts.append(Part(-2.6, -0.6, -0.8, 0.8, COACH_TOP, COACH_TOP + 0.5, False, AIR_UNIT))
	return parts


COVER = (224, 226, 228)
BUS_TOP = 6.6


def electric_bus() -> list[Part]:
	"""A battery city bus filling the tile, as tall as the city bus, with its battery packs under one raised light cover on the roof.

	The cover stops short of the front and leaves a body colour rim around it, so the bus reads apart from the city bus's flat gray roof.
	"""
	half = WIDTH / 2
	doors = [Face(side, s, s + 0.9, 1.0, 5.6, WINDOW) for s in (2.6, -0.5) for side in ("left", "right")]
	body = Part(-4, 4, -half, half, 0.8, BUS_TOP, True, None, [
		*window_row(-3.7, -0.7, 2, 3.4, 5.6, 0.3), *window_row(0.6, 2.4, 1, 3.4, 5.6, 0), *doors,
		*arches(2.6, -2.4),
		Face("front", -half + 0.2, half - 0.2, 2.6, 5.9, WINDSCREEN), *bus_front(half),
		Face("back", -half + 0.5, half - 0.5, 4.0, 5.8, WINDOW), *bus_back(half),
	])
	cover = Part(-3.6, 2.6, -half + 0.35, half - 0.35, BUS_TOP, BUS_TOP + 0.8, False, COVER)
	chassis = Part(-3.8, 3.8, -half + 0.3, half - 0.3, 0.3, 0.8, False, under=True)
	return [chassis, *wheels(2.6, -2.4, WIDTH), body, cover]


BUS_PROMPT = """Isometric pixel art of two buses, a single deck city bus and {name}, each shown in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. The top row is the city bus, a size guide: draw it as the bus in the second image. The bottom row is the {label}. From left to right each row shows the same bus facing straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every bus where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image is our city bus in the same five views. Match its pixel art style, shading and level of detail.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the buses: no road, no ground, no shadows.
- No text, letters, numbers or logos anywhere, and no words on a destination display. No people.

Content:
- Draw exactly two rows of five views each, one bus a row, and nothing else: no extra rows, no extra vehicles.
- The {label} is exactly as long as the city bus, as its blocks are, and taller: {height}. Never enlarge it to fill its row and never make it longer than the city bus.
- {text}

Paint every body panel in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour, as the city bus is. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""

DECKER_HEIGHT = "about one and a half times the city bus's height, as tall as its blocks"
COACH_HEIGHT = "a little taller than the city bus, as tall as its blocks"
E_BUS_HEIGHT = "only by the low cover on its roof, its body exactly the city bus's height, as tall as its blocks"
BUS_OPTIONS: dict[str, tuple[str, str, Callable[[], list[Part]], str]] = {
	"big_bus/modern": ("double decker", DECKER_HEIGHT, decker, "The double decker: a modern low-floor two-deck city bus like an Alexander Dennis Enviro400, a tall box with two decks and a light gray roof, its body bright green all over. Each deck has a row of dark side windows split by thin green pillars, with a plain green band between the decks and a dark door near the front of the lower deck. At the front a big dark windscreen on the lower deck and a dark window across the upper deck front with green between them. At the back a dark upper deck window over a plain green engine panel with two small red lights. Gray bumpers, small pale yellow headlights, black tyres."),
	"big_bus/glazed": ("double decker", DECKER_HEIGHT, lambda: decker(glazed=True), "The double decker: a modern low-floor two-deck city bus with flush glazing like a Wright StreetDeck, a tall box with two decks and a light gray roof, its body bright green. On each deck one long unbroken band of dark tinted glass runs along each side with no pillars showing, and a dark door near the front of the lower deck. The whole front is one tall dark glass face reaching from the lower windscreen up over the upper deck. At the back a dark upper deck window over a plain green engine panel with two small red lights. Gray bumpers, small pale yellow headlights, black tyres."),
	"electric_bus/battery": ("electric bus", E_BUS_HEIGHT, electric_bus, "The electric bus: a modern 12 metre low-floor battery city bus like a Mercedes-Benz eCitaro or a Solaris Urbino electric, a smooth box with its body bright green all over, roof included. On the roof one long raised fairing over the battery packs, a plain smooth box in very light gray, almost white, lighter than anything else on the bus. It is set in a little from the roof edges and stops short of the front, so a thin green rim of roof shows all round it and a green step shows at the front end. Between the fairing and the windows a clear green band runs along each side. A row of big dark side windows split by thin green pillars, and two dark doors, one just behind the front and one in the middle. The front is plain: one big dark windscreen, two small pale yellow headlights and a gray bumper, nothing else. The back is plain: a dark rear window over a green panel with two small red lights and a gray bumper, no exhaust pipe. Black tyres."),
	"coach/touring": ("touring coach", COACH_HEIGHT, coach, "The touring coach: a modern high-floor coach for long trips between towns like a Mercedes-Benz Tourismo, smooth and sleek, a light gray roof, its body bright green all over. One long row of tall dark tinted side windows high up along each side, split by thin pillars, from the dark entrance door just behind the front to the back. Below the windows plain green luggage bay doors marked by thin darker green lines. A tall dark windscreen over the whole front, a small dark rear window high on the back over a plain green engine panel, two small red lights at the back. Gray bumpers, small pale yellow headlights, black tyres."),
	"coach/panoramic": ("touring coach", COACH_HEIGHT, lambda: coach(panoramic=True), "The touring coach: a modern panoramic high-floor coach like a Setra ComfortClass, smooth and rounded, its body bright green all over, roof included, with a small light gray air conditioning unit on the roof. Very deep dark tinted side windows run from mid-height right up to the roof edge, split by thin pillars, from the dark entrance door just behind the front to the back. Below the windows plain green luggage bay doors marked by thin darker green lines. A tall dark windscreen over the whole front, a small dark rear window high on the back over a plain green engine panel, two small red lights at the back. Gray bumpers, small pale yellow headlights, black tyres."),
}
# Cut only, from the plain option's picture. Same mockup, with the upper body whitened by the cut.
BUS_WHITE = {"big_bus/two_tone": ("big_bus/modern", lambda: decker(white_upper=True)), "coach/white": ("coach/touring", lambda: coach(white_upper=True))}


def bus_mockup(name: str, label: str, height: str, parts: Callable[[], list[Part]], text: str) -> VehicleMockup:
	"""A picture of one big bus or coach option under the city bus as a size guide, in the city bus's style."""
	vehicle = name.split("/")[0]
	article = "an" if label[0] in "aeiou" else "a"
	prompt = BUS_PROMPT.format(name=f"{article} {label}", label=label, height=height, text=text)
	return VehicleMockup(name, prompt, "vehicle_test/style_city_bus.png", {vehicle: parts}, [("vehicle_test", "bus")], guide=True)


BUS_MOCKUPS = [bus_mockup(name, *option) for name, option in BUS_OPTIONS.items()]
BUS_MOCKUPS += [replace(next(m for m in BUS_MOCKUPS if m.name == source), name=name, vehicles={name.split("/")[0]: parts}, source=source) for name, (source, parts) in BUS_WHITE.items()]
MOCKUPS += BUS_MOCKUPS


CAR_WIDTH = 1.9
CLADDING = (58, 58, 62)


def car(back: float, front: float, cabin_back: float, cabin_front: float, waist: float, roof: float, clad: bool = False) -> list[Part]:
	"""A private car: a low body with a glazed cabin on it, whose roof takes the body paint too.

	Args:
		back: Where the body ends, in eighths of a tile along the heading.
		front: Where the bonnet ends.
		cabin_back: Where the roof ends, which is near the back on an estate.
		cabin_front: Where the windscreen meets the bonnet.
		waist: How high the body reaches, where the windows start.
		roof: How high the roof is.
		clad: Whether dark plastic runs round the bottom, as on an SUV.

	Returns:
		The parts, under the body first.
	"""
	half = CAR_WIDTH / 2
	rear_wheel, front_wheel = back + 0.6, front - 0.65
	sill = [Face(side, back, front, 0.6, 1.0, CLADDING) for side in ("left", "right")] if clad else []
	tyres = [Face(side, s - 0.4, s + 0.4, 0.6, 1.2, TYRE) for s in (rear_wheel, front_wheel) for side in ("left", "right")]
	body = Part(back, front, -half, half, 0.6, waist, True, None, [
		*sill, *tyres, *tail_lights(waist - 0.7, half),
		Face("back", -half + 0.1, half - 0.1, 0.6, 1.0, BUMPER),
		Face("front", -half, -half + 0.5, waist - 0.7, waist - 0.2, HEADLIGHT),
		Face("front", half - 0.5, half, waist - 0.7, waist - 0.2, HEADLIGHT),
		Face("front", -half + 0.1, half - 0.1, 0.6, 1.0, BUMPER),
	])
	cabin_half = half - 0.1
	middle = (cabin_back + cabin_front) / 2
	panes = [(cabin_back + 0.15, middle - 0.1), (middle + 0.1, cabin_front - 0.1)]
	cabin = Part(cabin_back, cabin_front, -cabin_half, cabin_half, waist, roof, True, None, [
		*[Face(side, s0, s1, waist + 0.2, roof - 0.3, WINDOW) for s0, s1 in panes for side in ("left", "right")],
		Face("front", -cabin_half + 0.15, cabin_half - 0.15, waist + 0.2, roof - 0.2, WINDSCREEN),
		Face("back", -cabin_half + 0.2, cabin_half - 0.2, waist + 0.3, roof - 0.3, WINDOW),
	])
	gear = [Part(s - 0.45, s + 0.45, t0, t1, 0, 1.0, False, TYRE, under=True) for s in (rear_wheel, front_wheel) for t0, t1 in ((-half + 0.05, -half + 0.5), (half - 0.5, half - 0.05))]
	return [*gear, body, cabin]


CARS: dict[str, tuple[str, Callable[[], list[Part]], str]] = {
	"city_car": ("small city car", lambda: car(0.7, 3.4, 0.8, 2.6, 2.0, 4.4), "The small city car: a tiny rounded two-door car like a Fiat 500 or a Renault Twingo, the shortest of all, with a high round cabin that takes up most of its length, a very short stubby bonnet, a steep back and one dark side window."),
	"hatchback": ("hatchback", lambda: car(0.6, 3.5, 0.8, 2.45, 2.0, 4.2), "The hatchback: an ordinary five-door family hatchback like a Volkswagen Golf or a Renault Clio, low, with a short bonnet, a sloping windscreen, two dark side windows split by a thin green pillar and a sloped back window."),
	"estate": ("estate car", lambda: car(0.4, 3.6, 0.45, 2.4, 2.0, 4.1), "The estate car: a long low family estate like a Skoda Octavia Combi or a Volvo V60, with a long bonnet, a long flat roof that runs right to an upright back, three dark side windows in one long row and thin light gray roof rails."),
	"suv": ("SUV", lambda: car(0.5, 3.55, 0.6, 2.5, 2.6, 5.0, clad=True), "The SUV: a compact family SUV like a Dacia Duster, taller and chunkier than the other cars, its body raised on bigger wheels, with dark gray plastic round the wheel arches and along the bottom of its sides, a high flat bonnet and dark side windows."),
	"saloon": ("saloon car", lambda: car(0.4, 3.6, 1.0, 2.5, 2.0, 4.0), "The saloon: a three-box family saloon like a Skoda Octavia or a Peugeot 508 saloon, low, with a cabin in the middle between a flat bonnet in front and a flat boot lid behind it, so from the side it steps down at both ends, and two dark side windows split by a thin green pillar. In the last view, facing the camera, its bonnet, big dark windscreen and two pale yellow headlights show, and nothing red."),
}

CAR_PROMPT = """Isometric pixel art of {count} ({names}), each shown in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. {rows} From left to right each row shows the same car facing straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every car where it is, facing the same way, and exactly as long and as tall as its blocks. The second attached image is our {model} in the same five views, at the same scale. Match its pixel art style, shading and level of detail, and draw every car to its scale.{skip}

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the cars: no road, no ground, no shadows.
- No text, letters, numbers, number plates or logos anywhere. No people.

Content:
- Draw exactly {rows_count} of five views each, one car a row, and nothing else: no extra rows, no extra vehicles.
- The cars are tiny: in the middle column, seen from the side, each is only 11 to 13 blocks long and 8 to 10 blocks tall, as its blocks in the first image are. Seen from the front or back each is 7 blocks wide. Wide empty blue space around every car is right. Never enlarge a car to fill its row or its column.
- {texts}
- All have a dark windscreen and dark windows all round, a roof in the body colour, two small pale yellow headlights, two small red tail lights, gray bumpers and black tyres.

Paint every body panel, roof and bonnet included, in the same bright green, in light and shaded tones of that one green only, because the game repaints it in each car's own colour. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""


def car_mockup(name: str, cars: list[str], model: str, style: str) -> VehicleMockup:
	"""A picture of one to three private cars in the style of one already drawn, which Gemini also takes their size from."""
	labels = [CARS[vehicle][0] for vehicle in cars]
	names = ", ".join(labels)
	count = ["one small private car", "two small private cars", "three small private cars"][len(cars) - 1]
	rows_count = ["one row", "two rows", "three rows"][len(cars) - 1]
	rows = "The rows are, from the top: " + names + "."
	prompt = CAR_PROMPT.format(count=count, rows_count=rows_count, names=names, rows=rows, model=model, skip=" Do not draw any car of the second image.", texts="\n- ".join(CARS[vehicle][2] for vehicle in cars))
	return VehicleMockup(name, prompt, style, {vehicle: CARS[vehicle][1] for vehicle in cars}, [("light_vans", "parcel_van")])


MOCKUPS += [
	car_mockup("private_cars/family", ["hatchback", "estate", "suv"], "small city car (top) and saloon (bottom)", "vehicle_test/style_small_cars.png"),
	car_mockup("private_cars/town", ["city_car", "saloon"], "hatchback", "vehicle_test/style_hatchback.png"),
]
