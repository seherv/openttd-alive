"""Draws bug farm mockups for the scouting page: a FIRS shed with each candidate mark that tells it apart from other sheds."""
import random
from pathlib import Path
from PIL import Image, ImageDraw

BASE = "firs_frozen_food_plant"
LOOKS = ["plain", "mascot", "green", "cages", "roofcricket"]
SHED = (220, 60, 284, 110)
CRATES = (430, 60, 494, 92)
BLUE = (0, 0, 255)
WHITE = (255, 255, 255)  # FIRS sheets mark cell edges in white
GRASS = [(72, 108, 36), (80, 116, 40), (88, 124, 44)]
CONCRETE = [(120, 116, 104), (128, 124, 112), (136, 132, 120)]
OUTLINE = (30, 52, 14)
BODY = (92, 150, 36)
LIGHT = (150, 200, 70)
SHED_GREEN = {
	53: (40, 92, 20), 61: (58, 120, 28), 104: (14, 38, 6), 105: (28, 62, 12), 124: (70, 128, 40),
	70: (10, 30, 4), 71: (22, 50, 10), 72: (34, 70, 20), 73: (48, 92, 28), 74: (62, 112, 34), 75: (78, 132, 42), 76: (96, 150, 52), 77: (116, 168, 64),
}
SHED_GRAY = {
	53: (70, 74, 82), 61: (82, 86, 94), 104: (34, 36, 42), 105: (52, 55, 62), 124: (108, 113, 123),
	70: (24, 26, 32), 71: (34, 37, 43), 72: (66, 70, 78), 73: (88, 92, 102), 74: (106, 111, 121), 75: (122, 127, 137), 76: (138, 143, 153), 77: (154, 159, 169),
}
PAINT = (238, 220, 120)
ROOF = [(2, 17), (41, 0), (60, 12), (60, 18), (30, 30), (2, 18)]
ROOF_CENTRE = (31, 15)
FLAT = 8
CRICKET_LEGS = [
	((1.4, 0.0), (3.4, 4.0), (2.4, 9.0)),
	((1.2, -1.2), (2.8, -0.2), (3.4, 1.6)),
	((1.2, -2.4), (2.8, -3.2), (3.4, -4.8)),
]
CRICKET_ANTENNAE = [((0.6, -4.8), (1.6, -9.0), (3.4, -12.0))]
BIG_CAGES = [(-1, -3), (-1, 5)]
MESH_TOP = (236, 234, 222)
MESH_LEFT = (222, 218, 202)
MESH_RIGHT = (192, 188, 174)
FRAME = (104, 100, 90)
FLY = (24, 24, 24)
SMALL_CAGES = [(2, 2), (9, 2), (2, 9), (9, 9)]


def sprite(sheet: Image.Image, box: tuple[int, int, int, int], recolour: dict[int, tuple[int, int, int]] | None = None) -> Image.Image:
	"""Cut one sprite out of a paletted FIRS sheet, background made transparent, palette slots swapped for other colours."""
	cell = sheet.crop(box)
	palette = cell.getpalette()
	out = Image.new("RGBA", cell.size)
	for y in range(cell.height):
		for x in range(cell.width):
			index = cell.getpixel((x, y))
			colour = tuple(palette[index * 3:index * 3 + 3])
			if colour in (BLUE, WHITE):
				continue
			out.putpixel((x, y), (*(recolour or {}).get(index, colour), 255))
	return out


def cricket() -> Image.Image:
	"""A roadside giant cricket, twice the size a real one would be next to the shed, so it reads at normal zoom."""
	image = Image.new("RGBA", (40, 22))
	draw = ImageDraw.Draw(image)
	draw.line([(5, 8), (10, 2), (22, 0), (30, 1)], fill=OUTLINE)
	draw.ellipse((8, 8, 32, 17), fill=BODY, outline=OUTLINE)
	draw.line([(14, 11), (31, 12)], fill=OUTLINE)
	draw.ellipse((2, 7, 12, 16), fill=BODY, outline=OUTLINE)
	draw.ellipse((4, 9, 7, 12), fill=(16, 16, 16))
	draw.polygon([(16, 12), (29, 2), (34, 4), (22, 15)], fill=LIGHT, outline=OUTLINE)
	draw.line([(33, 3), (38, 21)], fill=OUTLINE)
	draw.line([(34, 4), (39, 21)], fill=OUTLINE)
	draw.line([(9, 15), (6, 21)], fill=OUTLINE)
	draw.line([(15, 16), (13, 21)], fill=OUTLINE)
	draw.line([(21, 16), (21, 21)], fill=OUTLINE)
	return image


def cricket_flat() -> Image.Image:
	"""A cricket seen from above on a flat grid, head up, FLAT px per tile unit, mirrored left to right."""
	size = 28 * FLAT
	image = Image.new("L", (size, size))
	draw = ImageDraw.Draw(image)

	def px(u: float, v: float) -> tuple[float, float]:
		return size / 2 + u * FLAT, size / 2 + v * FLAT

	def blob(u: float, v: float, ru: float, rv: float) -> None:
		draw.ellipse((*px(u - ru, v - rv), *px(u + ru, v + rv)), fill=255)

	blob(0, 3, 1.7, 3.5)
	blob(0, -1, 1.7, 2.0)
	blob(0, -3.8, 1.2, 1.3)
	for sign in (-1, 1):
		for leg, width in zip(CRICKET_LEGS, (1.6, 1.0, 1.0)):
			draw.line([px(sign * u, v) for u, v in leg], fill=255, width=round(width * FLAT), joint="curve")
		for feeler in CRICKET_ANTENNAE:
			draw.line([px(sign * u, v) for u, v in feeler], fill=255, width=round(0.8 * FLAT), joint="curve")
	return image


def paint_roof(shed: Image.Image) -> Image.Image:
	"""Paints the cricket onto the roof plane of a shed sprite, lit by the roof's own light and dark corrugation."""
	mask = Image.new("L", shed.size)
	ImageDraw.Draw(mask).polygon(ROOF, fill=255)
	flat = cricket_flat()
	cx, cy = ROOF_CENTRE
	out = shed.copy()
	for sy in range(shed.height):
		for sx in range(shed.width):
			r, g, b, a = shed.getpixel((sx, sy))
			if not a or not mask.getpixel((sx, sy)):
				continue
			hits = 0
			for oy in (0.125, 0.375, 0.625, 0.875):
				for ox in (0.125, 0.375, 0.625, 0.875):
					dx, dy = sx + ox - cx, sy + oy - cy
					u, v = (dx / 2 + dy) / 2, (dy - dx / 2) / 2
					fx, fy = round(flat.width / 2 + u * FLAT), round(flat.height / 2 + v * FLAT)
					hits += flat.getpixel((fx, fy)) > 0 if 0 <= fx < flat.width and 0 <= fy < flat.height else 0
			if hits < 6:
				continue
			light = 0.78 + 0.22 * min((r + g + b) / 3 / 150, 1)
			out.putpixel((sx, sy), (*(round(c * light) for c in PAINT), 255))
	return out


def ground(scene: Image.Image, left: int, top: int, shades: list[tuple[int, int, int]], rng: random.Random) -> None:
	for v in range(32):
		for u in range(64):
			if abs(u - 31.5) / 32 + abs(v - 15.5) / 16 <= 1:
				scene.putpixel((left + u, top + v), (*rng.choice(shades), 255))


def cages(rng: random.Random, origins: list[tuple[int, int]] = SMALL_CAGES, size: tuple[int, int, int] = (5, 5, 7)) -> Image.Image:
	"""A tile of netted fly cages, the breeding tents of a soldier fly farm, in tile units of 16 per side."""
	layer = Image.new("RGBA", (64, 64))
	draw = ImageDraw.Draw(layer)

	def at(x: float, y: float, z: float) -> tuple[float, float]:
		return 32 + (x - y) * 2, (x + y) - z + 42

	for x0, y0 in origins:
		x1, y1, h = x0 + size[0], y0 + size[1], size[2]
		draw.polygon([at(x0, y1, 0), at(x1, y1, 0), at(x1, y1, h), at(x0, y1, h)], fill=MESH_LEFT, outline=FRAME)
		draw.polygon([at(x1, y0, 0), at(x1, y1, 0), at(x1, y1, h), at(x1, y0, h)], fill=MESH_RIGHT, outline=FRAME)
		draw.polygon([at(x0, y0, h), at(x1, y0, h), at(x1, y1, h), at(x0, y1, h)], fill=MESH_TOP, outline=FRAME)
	pixels = layer.load()
	for y in range(layer.height):
		for x in range(layer.width):
			if pixels[x, y][3] == 0 or x % 2 or y % 2:
				continue
			r, g, b, a = pixels[x, y]
			pixels[x, y] = (r - 24, g - 24, b - 24, a)
	filled = [(x, y) for y in range(layer.height) for x in range(layer.width) if pixels[x, y][3]]
	for x, y in rng.sample(filled, 14):
		pixels[x, y] = (*FLY, 255)
	return layer


def scene(look: str, sheet: Image.Image) -> Image.Image:
	"""A 2x2 bug farm with a grass edge: sheds behind, the look's own tile in front, crates in the yard."""
	rng = random.Random(7)
	image = Image.new("RGBA", (256, 180))
	farm = {(1, 1), (2, 1), (1, 2), (2, 2)}

	def corner(x: int, y: int) -> tuple[int, int]:
		return (x - y) * 32 + 96, (x + y) * 16 + 50

	for x in range(4):
		for y in range(4):
			ground(image, *corner(x, y), CONCRETE if (x, y) in farm else GRASS, rng)
	shed = sprite(sheet, SHED, {"green": SHED_GREEN, "roofcricket": SHED_GRAY}.get(look))
	if look == "roofcricket":
		shed = paint_roof(shed)
	crates = sprite(sheet, CRATES)
	tiles = {(1, 1): shed, (2, 1): shed, (1, 2): shed, (2, 2): crates}
	if look in ("cages", "roofcricket"):
		tiles[(1, 2)] = None
	for (x, y) in sorted(tiles, key=lambda t: t[0] + t[1]):
		left, top = corner(x, y)
		piece = tiles[(x, y)]
		if piece is None:
			piece = cages(rng, BIG_CAGES, (9, 5, 12)) if look == "roofcricket" else cages(rng)
		image.alpha_composite(piece, (left, top + 32 - piece.height))
		if look == "mascot" and (x, y) == (1, 2):
			image.alpha_composite(cricket(), (left + 16, top + 32 - piece.height - 1))
	return image.crop((56, 48, 200, 152))


def draw(raw: Path) -> None:
	sheet = Image.open(raw / f"{BASE}.png")
	for look in LOOKS:
		scene(look, sheet).save(raw / f"bugfarm_{look}.png")
