"""Shapes for 2x2 industry mockups that Gemini redraws, each building on its own layer so the cut knows its tile.

Scene tiles (1,1) to (2,2) hold the industry. As in the other mockups, x counts down to the right. World units
are 16 per tile side, one unit two pixels across and one down. Buildings stand on plain blue with no ground, since the
base set draws the ground in game.
"""
from collections.abc import Callable
from dataclasses import dataclass

from PIL import Image, ImageDraw

Colour = tuple[int, int, int]
Point = tuple[float, float]
SIZE = (256, 180)
# 144x108 is 4:3, which Gemini can return at 1K.
CROP = (56, 44, 200, 152)
TILES = [(1, 1), (2, 1), (1, 2), (2, 2)]
BLUE = (0, 0, 255)


def at(wx: float, wy: float, wz: float) -> Point:
	return 128 + (wx - wy) * 2, 50 + (wx + wy) - wz


def corner(x: int, y: int) -> tuple[int, int]:
	"""Top left of a tile's 64x32 ground box in the scene."""
	return (x - y) * 32 + 96, (x + y) * 16 + 50


def mix(colour: Colour, light: float) -> Colour:
	return tuple(min(round(c * light), 255) for c in colour)


def polygon(draw: ImageDraw.ImageDraw, points: list[tuple[float, float, float]], fill: Colour) -> None:
	draw.polygon([at(*p) for p in points], fill=fill)


def box(draw: ImageDraw.ImageDraw, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, top: Colour, left: Colour, right: Colour) -> None:
	"""A box with its three faces the camera sees: the top, the lit wall facing left (y1) and the shaded one facing right (x1)."""
	polygon(draw, [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], left)
	polygon(draw, [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)], right)
	polygon(draw, [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], top)


def gable(draw: ImageDraw.ImageDraw, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
	"""A pitched roof with its ridge along x on walls of the given height, and the gable end facing right."""
	ym, top = (y0 + y1) / 2, wall + ridge
	polygon(draw, [(x0, y0, wall), (x1, y0, wall), (x1, ym, top), (x0, ym, top)], shade)
	polygon(draw, [(x0, ym, top), (x1, ym, top), (x1, y1, wall), (x0, y1, wall)], lit)
	polygon(draw, [(x1, y0, wall), (x1, y1, wall), (x1, ym, top)], end)


def gable_y(draw: ImageDraw.ImageDraw, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
	"""A pitched roof with its ridge along y, the gable end facing left."""
	xm, top = (x0 + x1) / 2, wall + ridge
	polygon(draw, [(x0, y0, wall), (x0, y1, wall), (xm, y1, top), (xm, y0, top)], lit)
	polygon(draw, [(xm, y0, top), (xm, y1, top), (x1, y1, wall), (x1, y0, wall)], shade)
	polygon(draw, [(x0, y1, wall), (x1, y1, wall), (xm, y1, top)], end)


def cylinder(draw: ImageDraw.ImageDraw, cx: float, cy: float, radius: float, z0: float, z1: float, side: Colour, top: Colour) -> None:
	"""An upright cylinder, drawn as its body and an elliptic top."""
	left, right = at(cx - radius, cy + radius, 0)[0], at(cx + radius, cy - radius, 0)[0]
	_, low = at(cx, cy, z0)
	_, high = at(cx, cy, z1)
	half = (right - left) / 4
	draw.rectangle([left, high, right, low], fill=side)
	draw.ellipse([left, low - half, right, low + half], fill=side)
	draw.ellipse([left, high - half, right, high + half], fill=top)


Layer = Callable[[ImageDraw.ImageDraw, Image.Image, int, int], None]


class Pen:
	"""Draws one tile's share of a building that spans several tiles, so each tile's layer holds only its own part."""

	def __init__(self, draw: ImageDraw.ImageDraw, ox: int, oy: int) -> None:
		self.draw = draw
		self.x0, self.y0 = ox, oy
		self.x1, self.y1 = ox + 16, oy + 16

	def mine(self, x: float, y: float) -> bool:
		return self.x0 <= x < self.x1 and self.y0 <= y < self.y1

	def box(self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float, top: Colour, left: Colour, right: Colour) -> None:
		"""The box cut to this tile. Faces on the cut are hidden in the scene by the next tile's part."""
		cx0, cx1, cy0, cy1 = max(x0, self.x0), min(x1, self.x1), max(y0, self.y0), min(y1, self.y1)
		if cx0 < cx1 and cy0 < cy1:
			box(self.draw, cx0, cx1, cy0, cy1, z0, z1, top, left, right)

	def gable(self, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
		"""Ridge along x, cut along x only, so the roof must sit within one tile row."""
		cx0, cx1 = max(x0, self.x0), min(x1, self.x1)
		if cx0 < cx1 and self.mine(cx0, (y0 + y1) / 2):
			gable(self.draw, cx0, cx1, y0, y1, wall, ridge, lit, shade, end)

	def gable_y(self, x0: float, x1: float, y0: float, y1: float, wall: float, ridge: float, lit: Colour, shade: Colour, end: Colour) -> None:
		"""Ridge along y, cut along y only, so the roof must sit within one tile column."""
		cy0, cy1 = max(y0, self.y0), min(y1, self.y1)
		if cy0 < cy1 and self.mine((x0 + x1) / 2, cy0):
			gable_y(self.draw, x0, x1, cy0, cy1, wall, ridge, lit, shade, end)

	def floor(self, x0: float, x1: float, y0: float, y1: float, z: float, fill: Colour) -> None:
		"""A flat rectangle such as a car park or a sports field, cut to this tile."""
		cx0, cx1, cy0, cy1 = max(x0, self.x0), min(x1, self.x1), max(y0, self.y0), min(y1, self.y1)
		if cx0 < cx1 and cy0 < cy1:
			polygon(self.draw, [(cx0, cy0, z), (cx1, cy0, z), (cx1, cy1, z), (cx0, cy1, z)], fill)

	def polygon(self, points: list[tuple[float, float, float]], fill: Colour) -> None:
		"""A flat detail such as a window or sign, drawn whole by the tile holding its centre."""
		cx = sum(p[0] for p in points) / len(points)
		cy = sum(p[1] for p in points) / len(points)
		if self.mine(cx, cy):
			polygon(self.draw, points, fill)

	def cylinder(self, cx: float, cy: float, radius: float, z0: float, z1: float, side: Colour, top: Colour) -> None:
		if self.mine(cx, cy):
			cylinder(self.draw, cx, cy, radius, z0, z1, side, top)


def spread(building: Callable[[Pen], None], tiles: list[tuple[int, int]]) -> dict[tuple[int, int], Layer]:
	"""One layer per tile for a building drawn in scene world units across those tiles."""
	return {tile: lambda draw, image, ox, oy: building(Pen(draw, ox, oy)) for tile in tiles}


@dataclass
class Mockup:
	"""One industry's mockup: a drawing per scene tile, the Gemini prompt, and which tiles become our sprites."""

	name: str
	layers: dict[tuple[int, int], Layer]
	prompt: str
	ours: list[tuple[int, int]]
	# The picture Gemini matches for style, under art/.
	style: str = "bugfarm/gemini_flash_picked.png"
	# Scene pixels (x, y) of the picked picture where Gemini drew uncut filler over one of our tiles, listed by hand.
	filler_pixels: frozenset[tuple[int, int]] = frozenset()
	# Pieces stand apart on the blue, so each joined blob of the picture goes whole to the tile it mostly falls on.
	apart: bool = False

	def layer(self, tile: tuple[int, int]) -> Image.Image:
		"""One tile's building alone on a transparent scene, its world origin at the tile's north corner."""
		image = Image.new("RGBA", SIZE)
		self.layers[tile](ImageDraw.Draw(image), image, tile[0] * 16, tile[1] * 16)
		return image.crop(CROP)

	def scene(self) -> Image.Image:
		"""All layers back to front on the game's blue."""
		image = Image.new("RGBA", (CROP[2] - CROP[0], CROP[3] - CROP[1]), (*BLUE, 255))
		for tile in sorted(self.layers, key=sum):
			image.alpha_composite(self.layer(tile))
		return image.convert("RGB")
