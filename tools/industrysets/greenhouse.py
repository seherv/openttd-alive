"""Draws greenhouse mockups for the scouting page. Gemini redraws them into the final art, using them as layout and camera references."""
import math
import random
from collections.abc import Callable
from pathlib import Path

from PIL import Image, ImageDraw

import bugfarm

LOOKS = ["venlo", "glasshouses", "tunnels"]
Point = tuple[float, float]
Project = Callable[[float, float, float], Point]

# Glass tinted by the crop under it, so it never reads as the white of a polytunnel.
ROOF_LIT = (172, 204, 178)
ROOF_SHADE = (138, 170, 150)
GLASS_LEFT = (150, 184, 158)
GLASS_RIGHT = (116, 146, 126)
FRAME_LIT = (242, 242, 234)
FRAME_SHADE = (196, 198, 190)
LEAF = [(54, 104, 32), (70, 124, 40), (84, 140, 48)]
TOMATO = (200, 52, 34)
PLINTH_LEFT = (156, 124, 98)
PLINTH_RIGHT = (120, 94, 76)
PLASTIC = (238, 238, 230)
TUNNEL_END = (54, 74, 50)
GROWING = [(2, 1), (1, 2), (2, 2)]


def mix(colour: tuple[int, int, int], light: float) -> tuple[int, int, int]:
	r, g, b = colour
	return round(r * light), round(g * light), round(b * light)


def polygon(draw: ImageDraw.ImageDraw, at: Project, points: list[tuple[float, float, float]], fill: tuple[int, int, int], outline: tuple[int, int, int] | None = None) -> None:
	draw.polygon([at(*p) for p in points], fill=fill, outline=outline)


def plants(image: Image.Image, at: Project, rng: random.Random, band: list[tuple[float, float, float]]) -> None:
	"""Fills a band of wall with leaves and a few tomatoes, the crop seen through the glass."""
	mask = Image.new("L", image.size)
	ImageDraw.Draw(mask).polygon([at(*p) for p in band], fill=255)
	box = mask.getbbox()
	if box is None:
		return
	for y in range(box[1], box[3]):
		for x in range(box[0], box[2]):
			if mask.getpixel((x, y)):
				image.putpixel((x, y), (*(TOMATO if rng.random() < 0.1 else rng.choice(LEAF)), 255))


def glasshouse(image: Image.Image, at: Project, rng: random.Random, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, bays: float = 3) -> None:
	"""A glasshouse on a low brick plinth with its ridge along x: both roof slopes, the long left wall and the right gable end."""
	draw = ImageDraw.Draw(image)
	ym = (y0 + y1) / 2
	plinth = 2
	top = wall + ridge
	polygon(draw, at, [(x0, y0, wall), (x1, y0, wall), (x1, ym, top), (x0, ym, top)], ROOF_SHADE)
	polygon(draw, at, [(x0, ym, top), (x1, ym, top), (x1, y1, wall), (x0, y1, wall)], ROOF_LIT)
	polygon(draw, at, [(x0, y1, 0), (x1, y1, 0), (x1, y1, wall), (x0, y1, wall)], GLASS_LEFT)
	plants(image, at, rng, [(x0, y1, plinth), (x1, y1, plinth), (x1, y1, wall - 2), (x0, y1, wall - 2)])
	polygon(draw, at, [(x0, y1, 0), (x1, y1, 0), (x1, y1, plinth), (x0, y1, plinth)], PLINTH_LEFT)
	polygon(draw, at, [(x1, y0, 0), (x1, y1, 0), (x1, y1, wall), (x1, ym, top), (x1, y0, wall)], GLASS_RIGHT)
	plants(image, at, rng, [(x1, y0, plinth), (x1, y1, plinth), (x1, y1, wall - 2), (x1, y0, wall - 2)])
	polygon(draw, at, [(x1, y0, 0), (x1, y1, 0), (x1, y1, plinth), (x1, y0, plinth)], PLINTH_RIGHT)
	x = x0
	while x <= x1 + 0.01:
		draw.line([at(x, ym, top), at(x, y1, wall), at(x, y1, plinth)], fill=FRAME_LIT)
		x += bays
	draw.line([at(x0, ym, top), at(x1, ym, top)], fill=FRAME_LIT)
	draw.line([at(x0, y1, wall), at(x1, y1, wall), at(x1, ym, top)], fill=FRAME_LIT)
	draw.line([at(x1, y1, wall), at(x1, y0, wall)], fill=FRAME_SHADE)
	draw.line([at(x1, ym, top), at(x1, ym, plinth)], fill=FRAME_SHADE)


def tunnel(draw: ImageDraw.ImageDraw, at: Project, x0: float, x1: float, y0: float, y1: float, height: float, segments: int = 8) -> None:
	"""A plastic polytunnel with its axis along x, shaded by each strip's slope, dark open end facing right."""
	ym, radius = (y0 + y1) / 2, (y1 - y0) / 2
	arc = []
	for i in range(segments + 1):
		angle = math.pi * (1 - i / segments)
		arc.append((ym + radius * math.cos(angle), height * math.sin(angle)))
	for (ya, za), (yb, zb) in zip(arc, arc[1:]):
		slope = (zb - za) / max(abs(yb - ya), 0.01)
		light = 0.86 if slope > 0.6 else 1.0 if slope > -0.6 else 0.94
		polygon(draw, at, [(x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb)], mix(PLASTIC, light))
	for x in (x0 + (x1 - x0) * k / 4 for k in range(1, 4)):
		draw.line([at(x, y, z) for y, z in arc[segments // 2:]], fill=mix(PLASTIC, 0.8))
	end = [(x1, y, z) for y, z in arc]
	polygon(draw, at, end, mix(PLASTIC, 0.72))
	door = [(x1, ym - radius * 0.45, 0), (x1, ym + radius * 0.45, 0), (x1, ym + radius * 0.45, height * 0.7), (x1, ym - radius * 0.45, height * 0.7)]
	polygon(draw, at, door, TUNNEL_END)


def venlo(image: Image.Image, at: Project, rng: random.Random, x0: float, x1: float, y0: float, y1: float, wall: float, spans: int) -> None:
	"""One block of a multi-span glass hall: narrow pitched spans side by side, ridges along x, meeting the next block flush."""
	draw = ImageDraw.Draw(image)
	width = (y1 - y0) / spans
	for i in range(spans):
		a, b = y0 + i * width, y0 + (i + 1) * width
		m = (a + b) / 2
		polygon(draw, at, [(x0, a, wall), (x1, a, wall), (x1, m, wall + 3), (x0, m, wall + 3)], ROOF_SHADE)
		polygon(draw, at, [(x0, m, wall + 3), (x1, m, wall + 3), (x1, b, wall), (x0, b, wall)], ROOF_LIT)
		draw.line([at(x0, m, wall + 3), at(x1, m, wall + 3)], fill=FRAME_LIT)
	polygon(draw, at, [(x0, y1, 0), (x1, y1, 0), (x1, y1, wall), (x0, y1, wall)], GLASS_LEFT)
	plants(image, at, rng, [(x0, y1, 0), (x1, y1, 0), (x1, y1, wall - 2), (x0, y1, wall - 2)])
	gable = [(x1, y0, 0), (x1, y1, 0)]
	for i in range(spans, -1, -1):
		y = y0 + i * width
		gable.append((x1, y, wall))
		if i:
			gable.append((x1, y - width / 2, wall + 3))
	polygon(draw, at, gable, GLASS_RIGHT)
	plants(image, at, rng, [(x1, y0, 0), (x1, y1, 0), (x1, y1, wall - 2), (x1, y0, wall - 2)])
	x = x0
	while x <= x1 + 0.01:
		draw.line([at(x, y1, wall), at(x, y1, 0)], fill=FRAME_LIT)
		x += 4
	draw.line([at(x0, y1, wall), at(x1, y1, wall), at(x1, y0, wall)], fill=FRAME_LIT)


def scene(look: str, sheet: Image.Image) -> Image.Image:
	"""A 2x2 greenhouse with a grass edge: the FIRS shed as the packhouse at the back, growing tiles on the other three."""
	rng = random.Random(7)
	image = Image.new("RGBA", (256, 180))
	draw = ImageDraw.Draw(image)
	farm = {(1, 1), *GROWING}

	def corner(x: int, y: int) -> tuple[int, int]:
		return (x - y) * 32 + 96, (x + y) * 16 + 50

	def at(wx: float, wy: float, wz: float) -> Point:
		return 128 + (wx - wy) * 2, 50 + (wx + wy) - wz

	for x in range(4):
		for y in range(4):
			bugfarm.ground(image, *corner(x, y), bugfarm.CONCRETE if (x, y) in farm else bugfarm.GRASS, rng)
	shed = bugfarm.sprite(sheet, bugfarm.SHED)
	left, top = corner(1, 1)
	image.alpha_composite(shed, (left, top + 32 - shed.height))
	for x, y in sorted(GROWING, key=lambda t: t[0] + t[1]):
		ox, oy = x * 16, y * 16
		if look == "glasshouses":
			glasshouse(image, at, rng, ox + 1, ox + 15, oy + 2, oy + 14, 7, 5)
		elif look == "tunnels":
			tunnel(draw, at, ox + 1, ox + 15, oy + 1, oy + 7.5, 7)
			tunnel(draw, at, ox + 1, ox + 15, oy + 8.5, oy + 15, 7)
		else:
			venlo(image, at, rng, ox, ox + 16, oy, oy + 16, 8, 4)
	return image.crop((56, 48, 200, 152))


def draw(raw: Path) -> None:
	sheet = Image.open(raw / f"{bugfarm.BASE}.png")
	for look in LOOKS:
		scene(look, sheet).save(raw / f"greenhouse_{look}.png")
