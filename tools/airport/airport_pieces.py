"""Guides for the modular airport's art: each sheet's pieces sketched on the tile grid in game coordinates, as Gemini
redraws them (docs/sets-airport.md).

Coordinates are the game's: x runs to the screen's lower left, y to its lower right, 16 units a tile side, z in pixels.
A piece belongs to one tile, its sprite's offsets count from that tile's north corner at ground, and pieces drawn as one
building share a group, which the cut registers as one.
"""
from collections.abc import Callable
from dataclasses import dataclass

from PIL import Image, ImageDraw

Colour = tuple[int, int, int]
Tile = tuple[float, float]
Point3 = tuple[float, float, float]

BLUE = (0, 0, 255)
SCALE = 8

CONCRETE = (178, 176, 168)
WALL = (186, 184, 176)
ROOF = (124, 124, 126)
GLASS = (92, 112, 124)
FRAME = (70, 74, 78)
OAK = (140, 92, 56)
CANOPY = (200, 200, 196)
STEEL = (170, 172, 172)
BRIDGE = (196, 196, 190)
TOWER = (200, 198, 190)
CAB_GLASS = (60, 76, 84)
DOOR = (150, 154, 156)
HANGAR_WALL = (164, 168, 170)
HANGAR_ROOF = (130, 134, 136)
TANK = (210, 210, 204)
BUND = (156, 150, 138)
PIPE = (176, 120, 40)
RUBBER = (40, 40, 44)
STRIPE = (255, 0, 255)


def mix(colour: Colour, light: float) -> Colour:
	red, green, blue = colour
	return min(round(red * light), 255), min(round(green * light), 255), min(round(blue * light), 255)


@dataclass
class Pen:
	"""Draws in game coordinates on a canvas whose origin is the scene's (0, 0, 0), cut to one tile when a tile is
	given, so each tile of a building that spans several holds only its own part."""

	draw: ImageDraw.ImageDraw
	origin: tuple[float, float]
	tile: Tile | None = None

	def at(self, x: float, y: float, z: float) -> tuple[float, float]:
		return self.origin[0] + 2 * (y - x), self.origin[1] + x + y - z

	def polygon(self, points: list[Point3], fill: Colour) -> None:
		self.draw.polygon([self.at(*p) for p in points], fill=fill)

	def clip(self, x0: float, x1: float, y0: float, y1: float) -> tuple[float, float, float, float] | None:
		if self.tile is None:
			return x0, x1, y0, y1
		tx, ty = self.tile[0] * 16, self.tile[1] * 16
		cx0, cx1, cy0, cy1 = max(x0, tx), min(x1, tx + 16), max(y0, ty), min(y1, ty + 16)
		if cx0 >= cx1 or cy0 >= cy1:
			return None
		return cx0, cx1, cy0, cy1

	def mine(self, x: float, y: float) -> bool:
		if self.tile is None:
			return True
		return self.tile[0] * 16 <= x < self.tile[0] * 16 + 16 and self.tile[1] * 16 <= y < self.tile[1] * 16 + 16

	def box(self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, wall: Colour, top: Colour) -> None:
		"""A box with the faces the camera sees: the lit wall facing SW (x1), the shaded one facing SE (y1) and the top."""
		clipped = self.clip(x0, x1, y0, y1)
		if clipped is None:
			return
		x0, x1, y0, y1 = clipped
		self.polygon([(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)], wall)
		self.polygon([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], mix(wall, 0.75))
		self.polygon([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], top)

	def floor(self, x0: float, x1: float, y0: float, y1: float, z: float, fill: Colour) -> None:
		clipped = self.clip(x0, x1, y0, y1)
		if clipped is None:
			return
		x0, x1, y0, y1 = clipped
		self.polygon([(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], fill)

	def patch_sw(self, x: float, y0: float, y1: float, z0: float, z1: float, fill: Colour) -> None:
		"""A flat patch such as a window or door on a wall facing SW, at depth x, drawn whole by the tile that holds it."""
		if self.mine(x - 0.01, (y0 + y1) / 2):
			self.polygon([(x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1)], fill)

	def patch_se(self, y: float, x0: float, x1: float, z0: float, z1: float, fill: Colour) -> None:
		if self.mine((x0 + x1) / 2, y - 0.01):
			self.polygon([(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)], mix(fill, 0.85))

	def cylinder(self, cx: float, cy: float, radius: float, z0: float, z1: float, side: Colour, top: Colour) -> None:
		"""An upright cylinder: its body, shaded toward the right, and an elliptic top."""
		if not self.mine(cx, cy):
			return
		mid_x, low = self.at(cx, cy, z0)
		_, high = self.at(cx, cy, z1)
		half_w = radius * 2 * 1.414
		half_h = half_w / 2
		self.draw.rectangle([mid_x - half_w, high, mid_x + half_w, low], fill=side)
		self.draw.ellipse([mid_x - half_w, low - half_h, mid_x + half_w, low + half_h], fill=side)
		self.draw.rectangle([mid_x + half_w * 0.3, high, mid_x + half_w, low], fill=mix(side, 0.8))
		self.draw.ellipse([mid_x - half_w, high - half_h, mid_x + half_w, high + half_h], fill=top)


Draw = Callable[[Pen], None]


@dataclass
class Piece:
	"""One sprite's drawing in a guide: its name in the slot list, its tile, its group and its drawing."""

	name: str
	tile: Tile
	group: str
	draw: Draw
	# Ahead of the tile's other pieces for the cut's pixel ownership, as a tower on a roof is.
	lift: float = 0.0
	# Whether the drawing is cut to its tile. A jet bridge reaches back over the terminal tile's airside strip.
	clipped: bool = True
	# How far past its guide shape the piece claims Gemini's pixels from the tile under it, so its drawn outline never
	# stays on that tile, where it would show as stray lines once the piece is drawn apart.
	reach: int = 0

	@property
	def depth(self) -> float:
		return self.tile[0] + self.tile[1] + self.lift


@dataclass(frozen=True)
class Master:
	"""Another sheet's pick of the same building, sent mirrored left to right with the guide, so a side is drawn as that
	building seen along the other axis. A piece name crops it to that piece."""

	sheet: str
	text: str
	piece: str | None = None


@dataclass
class Sheet:
	"""One Gemini picture's guide: the pieces, the canvas and the prompt's piece list."""

	name: str
	subject: str
	pieces: list[Piece]
	text: str
	size: tuple[int, int] = (384, 216)
	aspect: str = "16:9"
	# The pieces the cut keeps, all when empty. The rest only hold the layout Gemini drew around.
	ships: tuple[str, ...] = ()
	master: Master | None = None

	def origin(self) -> tuple[float, float]:
		"""The scene's origin that centres every piece on the canvas."""
		probe = Image.new("RGBA", (2048, 2048))
		pen = Pen(ImageDraw.Draw(probe), (1024, 1024))
		for piece in self.pieces:
			piece.draw(pen)
		box = probe.getbbox()
		if box is None:
			raise SystemExit("the sheet has no pieces to centre")
		left, top, right, bottom = box
		return round(1024 - (left + right) / 2 + self.size[0] / 2), round(1024 - (top + bottom) / 2 + self.size[1] / 2)

	def layer(self, piece: Piece) -> Image.Image:
		"""One piece alone on a transparent canvas."""
		image = Image.new("RGBA", self.size)
		piece.draw(Pen(ImageDraw.Draw(image), self.origin(), piece.tile if piece.clipped else None))
		return image

	def scene(self) -> Image.Image:
		image = Image.new("RGBA", self.size, (*BLUE, 255))
		for piece in sorted(self.pieces, key=lambda p: p.depth):
			image.alpha_composite(self.layer(piece))
		return image.convert("RGB")

	def corner(self, tile: Tile) -> tuple[float, float]:
		"""A tile's north corner at ground on the canvas."""
		ox, oy = self.origin()
		return ox + 32 * (tile[1] - tile[0]), oy + 16 * (tile[0] + tile[1])


# DiagDirection order, as the map bits store a terminal's stand side.
STAND_SIDES = ("ne", "se", "sw", "nw")


@dataclass(frozen=True)
class Frame:
	"""A terminal row's own axes: u along the row, a across it from the landside edge (0) to the airside edge (16)."""

	side: str
	tile: Tile

	@property
	def along_x(self) -> bool:
		return self.side in ("se", "nw")

	@property
	def airside_far(self) -> bool:
		return self.side in ("se", "sw")

	def xy(self, u: float, a: float) -> tuple[float, float]:
		across = a if self.airside_far else 16 - a
		tx, ty = self.tile[0] * 16, self.tile[1] * 16
		return (tx + u, ty + across) if self.along_x else (tx + across, ty + u)

	def box(self, pen: Pen, u0: float, u1: float, a0: float, a1: float, z0: float, z1: float, wall: Colour, top: Colour) -> None:
		xa, ya = self.xy(u0, a0)
		xb, yb = self.xy(u1, a1)
		pen.box(min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb), z0, z1, wall, top)

	def floor(self, pen: Pen, u0: float, u1: float, a0: float, a1: float, z: float, fill: Colour) -> None:
		xa, ya = self.xy(u0, a0)
		xb, yb = self.xy(u1, a1)
		pen.floor(min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb), z, fill)

	def facade(self, pen: Pen, a: float, u0: float, u1: float, z0: float, z1: float, fill: Colour) -> None:
		"""A patch on the long wall at depth a, drawn only when that wall faces the camera."""
		x0, y0 = self.xy(u0, a)
		x1, y1 = self.xy(u1, a)
		if self.along_x:
			pen.patch_se(y0, min(x0, x1), max(x0, x1), z0, z1, fill)
		else:
			pen.patch_sw(x0, min(y0, y1), max(y0, y1), z0, z1, fill)

	def end(self, pen: Pen, u: float, a0: float, a1: float, z0: float, z1: float, fill: Colour) -> None:
		"""A patch on the end wall at u, which faces the camera at the row's far end along its axis."""
		x0, y0 = self.xy(u, a0)
		x1, y1 = self.xy(u, a1)
		if self.along_x:
			pen.patch_sw(x0, min(y0, y1), max(y0, y1), z0, z1, fill)
		else:
			pen.patch_se(y0, min(x0, x1), max(x0, x1), z0, z1, fill)


# A terminal's depth across its tile: the landside forecourt, the building, then the airside strip the jet bridge
# crosses to the stand.
LANDSIDE = 3.0
AIRSIDE = 14.0
ROOF_Z = 16.0
FLOOR_Z = 8.0
GATE_U = (9.0, 12.0)
BRIDGE_Z = (6.5, 10.5)
BRIDGE_U = (0.4, 3.4)
# The roof's company stripe, a third across the roof from the landside edge. Painted on the guide, since Seedream
# follows the guide over the words.
STRIPE_A = (6.1, 7.3)
# Each block's roof skylight, flat on the roof so the outline stays the one the picks were drawn on.
SKYLIGHT_A = (9.5, 12.5)
SKYLIGHT_U = (6.5, 9.5)
# The end wall's oak panels, between white columns.
END_PANELS = 3


def terminal(side: str, first: Tile, length: int) -> Draw:
	"""A row of terminal tiles along the axis across its stand side, from its first tile: two storeys of concrete and
	glass, a glass airside wall with a gate door a tile, a canopy over the landside entrance, a company stripe a third
	across the roof from the landside, a skylight a block and an oak end wall."""
	def draw(pen: Pen) -> None:
		span = 16 * length
		row = Frame(side, first)
		row.box(pen, 0, span, LANDSIDE, AIRSIDE, 0, ROOF_Z, WALL, ROOF)
		row.box(pen, 0, span, LANDSIDE - 0.4, AIRSIDE + 0.4, ROOF_Z, ROOF_Z + 1, WALL, mix(ROOF, 1.1))
		row.floor(pen, 0, span, *STRIPE_A, ROOF_Z + 1, STRIPE)
		near_airside = side in ("se", "sw")
		wall_a = AIRSIDE if near_airside else LANDSIDE
		for k in range(length):
			u = 16 * k
			if near_airside:
				row.facade(pen, wall_a, u + 0.5, u + 15.5, 1, ROOF_Z - 1, GLASS)
				for mullion in range(1, 8):
					row.facade(pen, wall_a, u + 2 * mullion - 0.15, u + 2 * mullion + 0.15, 1, ROOF_Z - 1, FRAME)
				row.facade(pen, wall_a, u + 0.5, u + 15.5, FLOOR_Z - 0.4, FLOOR_Z + 0.4, WALL)
				row.facade(pen, wall_a, u + GATE_U[0], u + GATE_U[1], BRIDGE_Z[0], BRIDGE_Z[1], FRAME)
			else:
				row.facade(pen, wall_a, u + 1, u + 15, 1, 7, GLASS)
				row.facade(pen, wall_a, u + 1, u + 15, 9.5, 14, GLASS)
				row.facade(pen, wall_a, u + 6, u + 10, 0, 5, FRAME)
		if not near_airside:
			for k in range(length):
				row.box(pen, 16 * k + 2, 16 * k + 14, 0.6, LANDSIDE, 6, 7, CANOPY, CANOPY)
		for k in range(length):
			row.floor(pen, 16 * k + SKYLIGHT_U[0], 16 * k + SKYLIGHT_U[1], *SKYLIGHT_A, ROOF_Z + 1, GLASS)
		row.end(pen, span, LANDSIDE + 0.5, AIRSIDE - 0.5, 1, ROOF_Z - 1, OAK)
		panel = (AIRSIDE - LANDSIDE) / END_PANELS
		for column in range(1, END_PANELS):
			a = LANDSIDE + column * panel
			row.end(pen, span, a - 0.3, a + 0.3, 0, ROOF_Z, WALL)
	return draw


TOWER_AT = (12.0, 6.5)


def tower(side: str, tile: Tile) -> Draw:
	"""The control tower on a terminal's roof near the row's end and its landside: a round shaft, a wide glazed cab and
	a mast, about as tall again as the terminal."""
	def draw(pen: Pen) -> None:
		frame = Frame(side, tile)
		cx, cy = frame.xy(*TOWER_AT)
		pen.cylinder(cx, cy, 1.8, ROOF_Z + 1, 34, TOWER, TOWER)
		pen.cylinder(cx, cy, 2.8, 34, 35, TOWER, TOWER)
		pen.cylinder(cx, cy, 2.6, 35, 39, CAB_GLASS, CAB_GLASS)
		pen.cylinder(cx, cy, 3.0, 39, 40.5, TOWER, ROOF)
		pen.cylinder(cx, cy, 0.4, 40.5, 46, STEEL, STEEL)
	return draw


def jet_bridge(side: str, stand: Tile) -> Draw:
	"""A jet bridge on the stand in front of a terminal tile: a raised glazed tube along the stand's edge far from the
	viewer, from the terminal wall out to a cab turned toward the stand's middle, on a wheeled leg."""
	def draw(pen: Pen) -> None:
		# The stand's own frame, where a counts outward from the terminal and u small is the edge far from the viewer.
		frame = Frame(side, stand)
		reach = 9.0
		u0, u1 = BRIDGE_U
		# The tube starts at the terminal's airside wall, which lies on the terminal tile.
		frame.box(pen, u0, u1, AIRSIDE - 16, reach, BRIDGE_Z[0], BRIDGE_Z[1], BRIDGE, ROOF)
		frame.box(pen, u0 + 0.6, u1 - 0.6, reach - 2.2, reach - 1.2, 0, BRIDGE_Z[0], STEEL, STEEL)
		frame.box(pen, u0 + 0.2, u1 - 0.2, reach - 2.4, reach - 1.0, 0, 1.2, RUBBER, RUBBER)
		frame.box(pen, u0, u1 + 2, reach, reach + 2.5, BRIDGE_Z[0] - 0.5, BRIDGE_Z[1] + 0.5, BRIDGE, ROOF)
	return draw


def gable(pen: Pen, x0: float, x1: float, y0: float, y1: float, wall: float, rise: float, along_x: bool, lit: Colour, shade: Colour, end: Colour) -> None:
	"""A low pitched roof on walls of the given height, its ridge along x or y, with the gable end the camera sees."""
	top = wall + rise
	if along_x:
		ym = (y0 + y1) / 2
		pen.polygon([(x0, y0, wall), (x1, y0, wall), (x1, ym, top), (x0, ym, top)], lit)
		pen.polygon([(x0, ym, top), (x1, ym, top), (x1, y1, wall), (x0, y1, wall)], shade)
		pen.polygon([(x1, y0, wall), (x1, y1, wall), (x1, ym, top)], end)
	else:
		xm = (x0 + x1) / 2
		pen.polygon([(x0, y0, wall), (x0, y1, wall), (xm, y1, top), (xm, y0, top)], shade)
		pen.polygon([(xm, y0, top), (xm, y1, top), (x1, y1, wall), (x1, y0, wall)], lit)
		pen.polygon([(x0, y1, wall), (x1, y1, wall), (xm, y1, top)], mix(end, 0.75))


HANGAR_WALL_Z = 16.0


def hangar(door: str, tile: Tile) -> Draw:
	"""A maintenance hangar that fills its tile: steel walls, a low ridged roof running from the door to the back, and a
	sliding door across the whole front, seen only when the door faces SE or SW."""
	def draw(pen: Pen) -> None:
		tx, ty = tile[0] * 16, tile[1] * 16
		x0, x1, y0, y1 = tx + 1, tx + 15, ty + 1, ty + 15
		pen.box(x0, x1, y0, y1, 0, HANGAR_WALL_Z, HANGAR_WALL, HANGAR_ROOF)
		along_x = door in ("ne", "sw")
		gable(pen, x0, x1, y0, y1, HANGAR_WALL_Z, 4, along_x, HANGAR_ROOF, mix(HANGAR_ROOF, 0.8), HANGAR_WALL)
		if door == "sw":
			pen.patch_sw(x1, y0 + 1, y1 - 1, 0, HANGAR_WALL_Z - 2, DOOR)
			for k in range(1, 6):
				pen.patch_sw(x1, y0 + 1 + k * 2.33 - 0.1, y0 + 1 + k * 2.33 + 0.1, 0, HANGAR_WALL_Z - 2, FRAME)
		elif door == "se":
			pen.patch_se(y1, x0 + 1, x1 - 1, 0, HANGAR_WALL_Z - 2, DOOR)
			for k in range(1, 6):
				pen.patch_se(y1, x0 + 1 + k * 2.33 - 0.1, x0 + 1 + k * 2.33 + 0.1, 0, HANGAR_WALL_Z - 2, FRAME)
		if door != "sw":
			pen.patch_sw(x1, y0 + 3, y0 + 5, 0, 5, FRAME)
			pen.patch_sw(x1, y0 + 2, y1 - 2, 11, 13, GLASS)
		if door != "se":
			pen.patch_se(y1, x0 + 3, x0 + 5, 0, 5, FRAME)
			pen.patch_se(y1, x0 + 2, x1 - 2, 11, 13, GLASS)
	return draw


def fuel_farm(tile: Tile) -> Draw:
	"""An aviation fuel farm: three upright tanks in a low concrete bund, a pump house and pipework to the apron."""
	def draw(pen: Pen) -> None:
		tx, ty = tile[0] * 16, tile[1] * 16
		pen.floor(tx + 1, tx + 15, ty + 1, ty + 15, 0, mix(CONCRETE, 0.8))
		for x0, x1, y0, y1 in ((1, 15, 1, 1.8), (1, 1.8, 1, 15), (14.2, 15, 1, 15), (1, 15, 14.2, 15)):
			pen.box(tx + x0, tx + x1, ty + y0, ty + y1, 0, 1.8, BUND, BUND)
		for cx, cy in ((5, 5), (5, 11), (11, 5)):
			pen.cylinder(tx + cx, ty + cy, 2.6, 0, 9, TANK, mix(TANK, 1.05))
		pen.box(tx + 9.5, tx + 13.5, ty + 9.5, ty + 13, 0, 5, WALL, ROOF)
		pen.box(tx + 7, tx + 9.5, ty + 10.6, ty + 11.2, 0.5, 1.1, PIPE, PIPE)
		pen.box(tx + 10.6, tx + 11.2, ty + 7, ty + 9.5, 0.5, 1.1, PIPE, PIPE)
	return draw


ROW = 3


def terminal_pieces(side: str, first: Tile) -> list[Piece]:
	"""A row of three terminal tiles with their jet bridges and the tower on the row's end tile nearer the camera."""
	along_x = side in ("se", "nw")
	step = {"ne": (-1, 0), "se": (0, 1), "sw": (1, 0), "nw": (0, -1)}[side]
	group = f"terminal_{side}"
	building = terminal(side, first, ROW)
	pieces = []
	for k in range(ROW):
		tile = (first[0] + k, first[1]) if along_x else (first[0], first[1] + k)
		stand = (tile[0] + step[0], tile[1] + step[1])
		pieces.append(Piece(f"terminal_{side}_{k}", tile, group, building))
		pieces.append(Piece(f"jet_bridge_{side}_{k}", stand, group, jet_bridge(side, stand), clipped=False, reach=2))
	last = pieces[-2].tile
	pieces.append(Piece(f"tower_{side}", last, group, tower(side, last), lift=0.5, reach=3))
	return pieces

BUILDING_PROMPT = """Isometric pixel art of {subject} at a handsome continental European regional airport in 2020, drawn as tile sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. Keep every piece where it is and the same size, and draw nothing outside them. The second attached image shows a building from the same game. Match only its pixel art technique: pixel size, shading, dither and level of detail. Do not copy its building or its grey colours. The colours come from the list below.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south, like every Transport Tycoon building.
- 1990s 8-bit palette pixel art in the rich, saturated colours of the original Transport Tycoon buildings. Hard pixel edges, no anti-aliasing, no gradients, no blur. Textured surfaces with slight dither and noise, never smooth flat areas.
- Colourful and inviting, never drab: grey may appear only on small details. Large surfaces take the colours named below.
- Light from the upper left, so walls facing left are lighter than walls facing right.
- Clean and well kept, in daily use.
- Flat pure blue background (#0000FF) everywhere outside the pieces below, also under and between them: no grass, no ground and no shadows on the blue. Draw ground only where named.
- AIRLINE COLOUR: every part named "airline colour" below is painted pure magenta (#FF00FF), shaded lighter and darker magenta like any painted surface. The game recolours magenta to each airline's own colour. Use magenta nowhere else.
- Use no pure blue anywhere except the background, because pure blue becomes transparent in the game. Glass is sea green or teal, never blue.
- No text, letters, numbers, logos or signs anywhere. No people, no vehicles, no aircraft.

{pieces}

The finished sprite is shown at an eighth of this size, so favour big clear shapes and strong colour areas over fine detail."""

# The second stage on a picked building drawing. Asking roofs for a "pale warm cream white, never grey" turned them pink,
# a tower green and lost the company stripes, so the colour line only names each area to keep.
POLISH_PROMPT = """The first attached image is a finished sheet of isometric pixel art building sprites for Transport Tycoon Deluxe and OpenTTD. Redraw the same picture with richer surfaces. This is a polish pass, not a new drawing.

Keep exactly as it is:
- Every outline, position, size and angle. Nothing moves, grows, shrinks, is added or is removed. Lay your picture over the first image and every edge must match.
- Every colour area: white stays white, brown timber stays brown timber, glass stays green glass, sand stays sand, yellow stays yellow, red stays red.
- The flat pure blue background (#0000FF), with nothing drawn on it.
- Every pure magenta (#FF00FF) part stays magenta, shaded lighter and darker magenta. The game recolours magenta. Use magenta nowhere else.

Improve:
- Timber walls get clear vertical plank lines with slight tone changes between planks.
- White steel roofs get fine standing seam lines and a soft shade toward the side away from the light.
- Glass gets mullions and a few lighter reflection streaks.
- Light from the upper left, so walls facing left are lighter than walls facing right. Give every surface slight dither and noise, never a smooth flat area.
- Hard pixel edges, no anti-aliasing, no gradients, no blur. No text, no people, no vehicles.

The second attached image shows a building from the same game. Match only its pixel art technique: pixel size, shading, dither and level of detail. Do not copy its building or its colours."""
# Added to the polish prompt of a sheet with a master, sent with the master's polish mirrored, so its sides match.
POLISH_MATCH = """The third attached image is this same building already polished, seen from another side and mirrored left to right, so its light falls the wrong way: light still comes from the upper left. Give this sheet the same finish, and add no part the third image lacks. The layout, size and every outline still come from the first image alone."""

# The look of the buildings, the one place to edit when it changes. Name glass teal or sea green and every company
# coloured part "airline colour (magenta)", since the cut keys on both.
TERMINAL_LOOK = """A warm modern terminal of oak timber under a white steel roof:
- Walls of muted oak brown (a calm mid brown like oiled oak, never orange) vertical timber cladding between slim bright white steel columns, on a low white base.
- The roof is bright white standing seam steel that overhangs the walls a little, with a bold broad airline colour (magenta) stripe running its whole length a third of the way in from the landside edge, and exactly one large round sea green glass skylight centred on each block's roof, between the stripe and the airside edge. No other skylights.
- The airside long wall, facing the aircraft stands, is a full height curtain wall of sea green tinted glass in white mullions, split by a slim oak timber floor band, with one gate door a block at the upper floor where the jet bridge joins.
- The landside long wall is sea green glass in white mullions on both floors, with one long flat airline colour (magenta) canopy over the ground floor entrance doors on every block.
- Each end wall is three tall oak timber panels between full height white columns, with no windows and no floor band.
- In front of each block's airside wall a jet bridge: a raised enclosed walkway painted airline colour (magenta) with a white stripe and a row of small sea green windows along it, as long and as high as its block, standing on one white steel leg with two black wheels near its outer end, and ending in a small square white cab. The bridges hang in the air over the blue, nothing under them but the leg.
- On the roof of the end block nearer the viewer, the control tower: a slim round white shaft rising above the roof, an airline colour (magenta) ring under a wide round cab of sea green tinted glass all round, a white rim roof over the cab and a thin mast striped red and white on top."""
HANGAR_WALL_LOOK = "muted oak brown (a calm mid brown like oiled oak, never orange) vertical timber cladding between slim white steel columns on a low white base"
HANGAR_ROOF_LOOK = "bright white steel"
HANGAR_GLASS_LOOK = "sea green"
FUEL_FARM_LOOK = "three bright white upright steel fuel tanks, each with a broad airline colour (magenta) band round its middle and a pale roof, inside a low sand coloured bund wall on a sand coloured pad, a small pump house with a red roof and bright yellow pipework running low between them"

TERMINAL_TEXT = f"""One airport terminal building with blue around it, a row of three tile blocks joined into one long building, no taller than its blocks in the first image. Every block is alike, its roof and walls built of regular, evenly spaced parts, so the blocks repeat seamlessly in a long row. {TERMINAL_LOOK}
- {{side}}"""

# Each stand side as the picture shows it: where the building runs, which wall faces the viewer, where the bridges reach.
SIDE_TEXT = {
	"se": "The building runs from lower left to upper right. Its airside glass wall faces down and right toward the viewer, and the jet bridges reach down to the right from it. Its landside wall faces back and is not seen. The tower stands on the lower left end block. On the roof the stripe runs a third of the way in from the back edge, with the skylights in front of it.",
	"sw": "The building runs from upper left to lower right. Its airside glass wall faces down and left toward the viewer, and the jet bridges reach down to the left from it. Its landside wall faces back and is not seen. The tower stands on the lower right end block. On the roof the stripe runs a third of the way in from the back edge, with the skylights in front of it.",
	"nw": "The building runs from lower left to upper right. Its landside wall with the entrance doors and canopy faces down and right toward the viewer. The airside glass wall faces back, and the jet bridges reach back up to the left from it, mostly hidden behind the building. The tower stands on the lower left end block. On the roof the stripe runs a third of the way in from the front edge, just behind the eave over the canopies, with the skylights behind it.",
	"ne": "The building runs from upper left to lower right. Its landside wall with the entrance doors and canopy faces down and left toward the viewer. The airside glass wall faces back, and the jet bridges reach back up to the right from it, mostly hidden behind the building. The tower stands on the lower right end block. On the roof the stripe runs a third of the way in from the front edge, just behind the eave over the canopies, with the skylights behind it.",
}

HANGAR_TEXT = f"walls of {HANGAR_WALL_LOOK}, a low pitched {HANGAR_ROOF_LOOK} roof with a broad airline colour (magenta) stripe along its ridge, and a band of high {HANGAR_GLASS_LOOK} windows"

BUILDINGS_TEXT = f"""Five separate pieces in two rows, each standing alone with blue around it and under it, no taller than its block in the first image.
- The top row and the bottom left piece are the same aircraft maintenance hangar four times, seen from four sides: {HANGAR_TEXT}. Its main front is one huge sliding door painted airline colour (magenta) across the whole front, almost wall height, with a row of small {HANGAR_GLASS_LOOK} windows in it. Top row, left to right: this piece shows NO big door, its door faces back up and right and is not seen, so only plain walls with a small service door show; the huge door faces down and right toward the viewer; the huge door faces down and left toward the viewer. Bottom left: this piece shows NO big door, its door faces back up and left and is not seen, so only plain walls with a small service door show.
- Bottom right: an aviation fuel farm, {FUEL_FARM_LOOK}."""

HANGARS_Y_TEXT = f"""Two separate pieces side by side, each standing alone with blue around it and under it, no taller than its block in the first image. Both are the same aircraft maintenance hangar: {HANGAR_TEXT}. Each roof's ridge runs from upper left to lower right, so the gable ends face down and right toward the viewer and up and left away from it, and the long walls under the roof slopes face down and left and up and right.
- Left: one huge sliding door painted airline colour (magenta) fills the whole gable end facing down and right toward the viewer, almost wall height, with a row of small {HANGAR_GLASS_LOOK} windows in it. The long wall facing down and left is plain with the band of high windows.
- Right: this piece shows NO big door, the huge door is at the far gable end and is not seen. The gable end facing down and right is plain with a small service door, and the long wall facing down and left has the band of high windows."""


# What a side drawn from a master keeps of it. Told only to match, Gemini once redrew the master's layout, hence the
# last line.
TERMINAL_MATCH = """The third attached image is this same terminal already drawn for the game, seen from another side. It is mirrored left to right to face this sheet's way, so its light falls the wrong way: light still comes from the upper left. Draw the very same building turned round to this sheet's view, alike in every part:
- The roof: the same bright white standing seam steel, the airline colour (magenta) stripe as wide and at the same place on the building, a third of the way in from the landside edge, and exactly one large round sea green glass skylight a block, as large as in the third image.
- The airside long wall: full height sea green glass in white mullions, split by a slim oak timber floor band, one gate door a block where the jet bridge joins.
- The landside long wall: sea green glass in white mullions on both floors, with one long flat airline colour (magenta) canopy over the ground floor entrance doors on every block. No gate doors and no bridges on the landside.
- The end wall: three tall oak timber panels between full height white columns.
- The control tower and the jet bridges, alike in shape, colours and windows.
The layout still comes from the first image alone: where the building runs, which wall faces the viewer and where the bridges reach."""
HANGAR_MATCH = """The third attached image is this same hangar already drawn for the game. It is mirrored left to right to face this sheet's way, so its light falls the wrong way: light still comes from the upper left. The left piece is that very hangar, alike in every part: the oak timber walls and their white columns, the band of high sea green windows, the white roof with its airline colour (magenta) stripe along the ridge at the same width, and the huge airline colour (magenta) door. The right piece is the same hangar seen from its plain side. The layout still comes from the first image alone."""


# Terminal se is the master and sw its mirror image. Nw draws from its guide alone, since any part of se sent with it
# came back copied as seen on screen, airside wall, bridges and stripe on the landside front. Ne is nw's mirror image.
TERMINAL_MASTERS = {"sw": "se", "ne": "nw"}


def terminal_master(side: str) -> Master | None:
	if side not in TERMINAL_MASTERS:
		return None
	return Master(f"terminal_{TERMINAL_MASTERS[side]}", TERMINAL_MATCH)


def terminal_sheet(side: str) -> Sheet:
	pieces = terminal_pieces(side, (0, 0))
	text = TERMINAL_TEXT.format(side=SIDE_TEXT[side])
	return Sheet(f"terminal_{side}", "a terminal building with jet bridges and a control tower", pieces, text, size=(192, 108),
		master=terminal_master(side))


def buildings_sheet() -> Sheet:
	"""The hangar from each side and the fuel farm, three over two and closer than whole tiles allow, so the pieces fill
	the picture as Gemini wants."""
	places = [(2.25, -0.25), (1.0, 1.0), (-0.25, 2.25), (3.375, 2.125)]
	pieces = [Piece(f"hangar_{door}", tile, f"hangar_{door}", hangar(door, tile)) for door, tile in zip(("ne", "se", "sw", "nw"), places)]
	pieces.append(Piece("fuel_farm", (2.125, 3.375), "fuel_farm", fuel_farm((2.125, 3.375))))
	# Gemini drew the door facing down and right on the lit end too, so that hangar comes from hangars_y.
	return Sheet("buildings", "an aircraft hangar and a fuel farm", pieces, BUILDINGS_TEXT, size=(256, 144), ships=("hangar_ne", "hangar_sw", "hangar_nw", "fuel_farm"))


def hangars_y_sheet() -> Sheet:
	"""The two hangars whose ridge runs along y, the door toward the viewer on the shaded end."""
	pieces = [Piece(f"hangar_{door}", tile, f"hangar_{door}", hangar(door, tile)) for door, tile in (("se", (1.25, -0.25)), ("nw", (-0.25, 1.25)))]
	# Only hangar se ships: the plain hangar beside it is there to keep Gemini's layout. Its master is hangar sw
	# mirrored, which shows the door facing down and right as hangar se does.
	master = Master("buildings", HANGAR_MATCH, piece="hangar_sw")
	return Sheet("hangars_y", "an aircraft hangar", pieces, HANGARS_Y_TEXT, size=(192, 108), ships=("hangar_se",), master=master)


SHEETS = {
	"terminal_se": terminal_sheet("se"),
	"terminal_sw": terminal_sheet("sw"),
	"terminal_nw": terminal_sheet("nw"),
	"terminal_ne": terminal_sheet("ne"),
	"buildings": buildings_sheet(),
	"hangars_y": hangars_y_sheet(),
}
