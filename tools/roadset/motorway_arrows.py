# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The one-way arrows on a motorway's straight tiles and bridge heads, drawn in code: arrow_shape.py's arrow lying on
each tile's plane, an arrow in each lane, as OpenGFX's flat one-way sprite holds them.

Each arrow lies on its lane's middle as the pieces paint their lines, moved by under a pixel to where its pixels follow
the shape most closely with their centre on that middle, both lanes' arrows by the same move along the road. A bridge
head's deck has narrower lanes, so its arrows narrow by as much. OpenGFX's arrows take no grain or worn paint, so these
take none either: white, with OpenGFX's grey on pixels the shape covers only in part. The 4x sprite is the 2x one
doubled.

`uv run motorway_arrows.py` writes the 24 sprites in slot order to arrows.json and one sheet a zoom, plus
check_<zoom>x.png: the slopes sheet with every tile's arrows drawn as the engine will, and below it each bridge head's
deck piece with its arrows. It fails on an arrow whose pixels sit off its lane's middle, or a head's arrow the bridge's
front railing hides much of.
"""
import json
from dataclasses import dataclass, replace
from functools import cache

import numpy as np
from PIL import Image

from arrow_shape import (ACROSS_REACH, ALONG_REACH, HEAD_WIDTH, LENGTH, MAX_OFF, SUB, LaneFit, best_pair, lane_fits,
	pixels_centre)
from junction_sprites import palette_rgb
from motorway_scene import render
from motorway_sprites import CUT, CUT_ZOOMS, load_cut, luma
from motorway_tiles import (
	ART,
	CANVAS,
	ENDS,
	PLANES,
	TOP,
	Layout,
	Mway,
	Pos,
	canvas_origin,
	ground_points,
	ground_under,
	is_straight,
	island_box,
	slopes,
	straight_axis,
)

FOLDER = ART / "arrows"
# How far past the tile's middle the arrow's middle sits the way traffic flows, as OpenGFX's.
DOWNSTREAM = 2.25
# Where across the road to look for the far edge line and the lane line. The near edge line is skipped, since the
# guardrail on it hides it on many tiles and a head's front railing on some ramps. A deck's far band keeps inside its rail.
LINE_BANDS = ((1.8, 3.8), (7.0, 9.0))
DECK_LINE_BANDS = ((4.2, 5.8), (7.0, 9.0))
LINE_LUMA = 150.0
# The most of a head's arrow pixels the bridge's front railing can hide.
MAX_HIDDEN = 0.2
ZOOMS = (1, 2, 4)
# Each axis' flow in the oneway sprites' order: DRD_SOUTHBOUND's flow, then DRD_NORTHBOUND's.
FLOWS = {"x": ("sw", "ne"), "y": ("nw", "se")}
CHECK_GROUND = (72, 104, 52)

Sprite = tuple[Image.Image, int, int]


@dataclass(frozen=True)
class Spot:
	"""What a sprite's arrows lie on: the road's axis, flow and slope, None when level, and whether a bridge head's deck."""

	axis: str
	flow: str
	slope: str | None
	deck: bool = False

	def slot(self) -> int:
		"""The sprite's place among the 24: the road tiles' 12, then the bridge heads', each by axis, then level and each
		slope in ENDS order, then flow in FLOWS order."""
		ground = 0 if self.slope is None else 1 + ENDS[self.axis].index(self.slope)
		return 12 * self.deck + ("x", "y").index(self.axis) * 6 + ground * 2 + FLOWS[self.axis].index(self.flow)

	def downstream(self) -> int:
		"""1 when traffic flows toward the higher along coordinate, else -1."""
		return 1 if self.flow in ("sw", "se") else -1

	def piece(self) -> str:
		"""A head's piece under its arrows: the level deck on a slope, else the ramp up to the way its bridge leaves."""
		return f"bridge_deck_{self.axis}" if self.slope is None else f"bridge_ramp_{self.slope}"


SPOTS = sorted(
	(Spot(axis, flow, slope, deck) for deck in (False, True) for axis in ("x", "y") for slope in (None, *ENDS[axis]) for flow in FLOWS[axis]),
	key=Spot.slot,
)


def road_spots(layout: Layout) -> list[tuple[Pos, Spot]]:
	found = []
	for pos, tile in sorted(layout.tiles.items()):
		if isinstance(tile, Mway) and is_straight(tile) and not tile.side and not tile.head:
			found.append((pos, Spot(straight_axis(tile), tile.flow, tile.slope)))
	return found


@cache
def cut_pieces() -> dict[str, dict[int, Sprite]]:
	return load_cut(CUT)


@cache
def head_canvas(spot: Spot, zoom: int) -> np.ndarray:
	"""A head's deck piece as palette indices over its tile canvas at @p zoom, where the engine draws it under the
	arrows, 0 where it leaves the canvas clear."""
	image, xoffs, yoffs = cut_pieces()[spot.piece()][zoom]
	indices = np.asarray(image)
	canvas = np.zeros((CANVAS[1] * zoom, CANVAS[0] * zoom), np.uint8)
	top, left = TOP * zoom + yoffs, 31 * zoom + xoffs
	canvas[top:top + indices.shape[0], left:left + indices.shape[1]] = indices
	return canvas


def across_of(spot: Spot, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""Each tile canvas pixel's ground place along and across the road at @p zoom."""
	x, y, _ = ground_points(zoom, spot.slope)
	return (x, y) if spot.axis == "x" else (y, x)


def line_middles(light: np.ndarray, spot: Spot, zoom: int, bands: tuple[tuple[float, float], ...]) -> tuple[float, float]:
	"""Each lane's middle across the road from the lines painted in @p bands on a tile canvas of luma @p light at
	@p zoom, since a piece's lines sit a little off the planned ones. The near lane is taken as wide as the far one."""
	along, across = across_of(spot, zoom)
	paint = (along > 1) & (along < 15) & (light > LINE_LUMA)
	centres = []
	for low, high in bands:
		band = paint & (across > low) & (across < high)
		if not band.any():
			raise SystemExit(f"no line painted between {low} and {high} across {spot} at {zoom}x")
		weight = light[band] - LINE_LUMA
		centres.append(float((across[band] * weight).sum() / weight.sum()))
	edge, lane_line = centres
	half = (lane_line - edge) / 2
	return lane_line - half, lane_line + half


@cache
def samples(slope: str | None, zoom: int) -> tuple[np.ndarray, np.ndarray]:
	"""The ground x and y under SUB x SUB points of each tile canvas pixel at @p zoom, shaped (rows, columns, SUB, SUB)."""
	height, width = CANVAS[1] * zoom, CANVAS[0] * zoom
	steps = (np.arange(SUB) + 0.5) / SUB
	u = (np.arange(width)[:, None] + steps).reshape(1, width, 1, SUB) / zoom
	v = (np.arange(height)[:, None] + steps).reshape(height, 1, SUB, 1) / zoom
	x, y, _ = ground_under(slope, u, v)
	return x, y


def arrow_window(spot: Spot, zoom: int, along: float, across: float) -> tuple[slice, slice]:
	"""The tile canvas rows and columns the arrow centred on @p along and @p across can reach as it moves."""
	along_all, across_all = across_of(spot, zoom)
	pad = 1 / zoom
	near = (np.abs(along_all - along) < LENGTH / 2 + ALONG_REACH + pad) & (np.abs(across_all - across) < HEAD_WIDTH / 2 + ACROSS_REACH + pad)
	rows, columns = np.nonzero(near)
	return slice(rows.min() - 1, rows.max() + 2), slice(columns.min() - 1, columns.max() + 2)


def column_pixels(spot: Spot, zoom: int) -> float:
	"""Pixels up a screen column a tile unit across the road spans at @p zoom on the tile's plane."""
	a, b, _ = PLANES[spot.slope]
	return (2 - a - b) * zoom


def lane_rasters(spot: Spot, zoom: int, middle: float, narrow: float) -> list[LaneFit]:
	"""One lane's arrow at each move along in ALONG_MOVES (lane_fits), as palette indices over the tile canvas at
	@p zoom."""
	along = 8 + DOWNSTREAM * spot.downstream()
	rows, columns = arrow_window(spot, zoom, along, middle)
	x, y = samples(spot.slope, zoom)
	along_samples, across_samples = (x, y) if spot.axis == "x" else (y, x)
	along_samples, across_samples = along_samples[rows, columns], across_samples[rows, columns]
	across_pixels = across_of(spot, zoom)[1][rows, columns]
	fits = lane_fits(along_samples - along, across_samples - middle, across_pixels, middle, column_pixels(spot, zoom),
		spot.downstream(), narrow, f"{spot} at {zoom}x")
	found = []
	for miss, stray, move, colours in fits:
		out = np.zeros((CANVAS[1] * zoom, CANVAS[0] * zoom), np.uint8)
		out[rows, columns] = colours
		found.append((miss, stray, move, out))
	return found


def tile_arrows(spot: Spot, zoom: int, middles: tuple[float, float], narrow: float) -> np.ndarray:
	"""Both lanes' arrows over the tile canvas at @p zoom, moved along together by best_pair."""
	far, near = (lane_rasters(spot, zoom, middle, narrow) for middle in middles)
	best = best_pair(far, near)
	return np.maximum(far[best][3], near[best][3])


def arrow_anchor(spot: Spot, zoom: int) -> tuple[int, int]:
	"""The tile canvas pixel at @p zoom the engine draws a sprite's arrows from: the tile's middle, half way up a slope
	or ramp."""
	return 31 * zoom, (TOP + 16 - (4 if spot.slope else 0)) * zoom


def anchor_pixel(layout: Layout, origin: tuple[int, int], pos: Pos, spot: Spot, zoom: int) -> tuple[int, int]:
	"""The island pixel at @p zoom the engine draws a tile's arrows from."""
	cx, cy = canvas_origin(layout, pos, origin)
	ax, ay = arrow_anchor(spot, zoom)
	return cx * zoom + ax, cy * zoom + ay


def palette_image(indices: np.ndarray) -> Image.Image:
	image = Image.fromarray(indices.astype(np.uint8), "P")
	image.putpalette([value for colour in palette_rgb() for value in colour])
	return image


def paste_arrow(picture: Image.Image, sprite: Sprite, at: tuple[int, int]) -> None:
	image, xoffs, yoffs = sprite
	coloured_image = palette_image(np.asarray(image)).convert("RGB")
	picture.paste(coloured_image, (at[0] + xoffs, at[1] + yoffs), image.point(lambda i: 255 if i else 0, "1"))


def tile_sprite(spot: Spot, zoom: int, out: np.ndarray) -> Sprite:
	"""A tile's arrows over its canvas at @p zoom, cropped, with offsets from the tile's arrow anchor."""
	rows, columns = np.nonzero(out)
	top, left = rows.min(), columns.min()
	ax, ay = arrow_anchor(spot, zoom)
	return palette_image(out[top:rows.max() + 1, left:columns.max() + 1]), int(left - ax), int(top - ay)


def off_middles(spot: Spot, out: np.ndarray, zoom: int, middles: tuple[float, float]) -> list[float]:
	"""How far each lane's arrow over the tile canvas sits off its lane's middle across the road, in pixels up a screen
	column at @p zoom, NaN for a lane with no arrow."""
	rows, columns = np.nonzero(out)
	colours = out[rows, columns]
	across = across_of(spot, zoom)[1][rows, columns]
	sides = (across < 8, across >= 8)
	return [(pixels_centre(colours[side], across[side]) - middle) * column_pixels(spot, zoom) for side, middle in zip(sides, middles)]


def lane_middles(layout: Layout) -> dict[int, dict[int, tuple[float, float]]]:
	"""Each slot's lane middles at each cut zoom: a road slot's from the painted lines of every sheet tile that draws
	its sprite, a head's from its deck piece."""
	left, top, _, _ = island_box(layout)
	grounds = {zoom: np.asarray(render(layout, cut_pieces(), zoom, set()).convert("RGB")).astype(np.float32) for zoom in CUT_ZOOMS}
	found: dict[int, dict[int, list[tuple[float, float]]]] = {}
	for pos, spot in road_spots(layout):
		cx, cy = canvas_origin(layout, pos, (left, top))
		for zoom in CUT_ZOOMS:
			light = luma(grounds[zoom][cy * zoom:(cy + CANVAS[1]) * zoom, cx * zoom:(cx + CANVAS[0]) * zoom])
			found.setdefault(spot.slot(), {}).setdefault(zoom, []).append(line_middles(light, spot, zoom, LINE_BANDS))
	middles = {}
	for slot, zooms in found.items():
		middles[slot] = {zoom: (float(np.mean([m[0] for m in seen])), float(np.mean([m[1] for m in seen]))) for zoom, seen in zooms.items()}
	palette = np.array(palette_rgb(), np.float32)
	for spot in SPOTS:
		if not spot.deck:
			continue
		middles[spot.slot()] = {}
		for zoom in CUT_ZOOMS:
			canvas = head_canvas(spot, zoom)
			light = np.where(canvas == 0, 0.0, luma(palette[canvas]))
			middles[spot.slot()][zoom] = line_middles(light, spot, zoom, DECK_LINE_BANDS)
	return middles


def narrowing(middles: dict[int, dict[int, tuple[float, float]]], spot: Spot) -> float:
	"""How much narrower a head's lanes are than the road's on the same ground, 1 on a road tile."""
	if not spot.deck:
		return 1.0
	road = replace(spot, deck=False).slot()
	widths = [(middles[spot.slot()][zoom][1] - middles[spot.slot()][zoom][0]) / (middles[road][zoom][1] - middles[road][zoom][0]) for zoom in CUT_ZOOMS]
	return float(np.mean(widths))


def arrows() -> list[dict[int, Sprite]]:
	"""The 24 sprites in slot order, each checked against its lanes' painted middles, a head's cut where its deck piece
	leaves the bridge's own front railing showing."""
	middles = lane_middles(slopes())
	missing = [spot.slot() for spot in SPOTS if spot.slot() not in middles]
	if missing:
		raise SystemExit(f"the sheet has no tile for slots {missing}")
	failed = []
	sprites = []
	for spot in SPOTS:
		slot = spot.slot()
		narrow = narrowing(middles, spot)
		name = f"{'head' if spot.deck else 'road'} {spot.axis} slope {spot.slope} flow {spot.flow}"
		zoomed: dict[int, Sprite] = {}
		for zoom in CUT_ZOOMS:
			out = tile_arrows(spot, zoom, middles[slot][zoom], narrow)
			for lane, off in enumerate(off_middles(spot, out, zoom, middles[slot][zoom]), 1):
				line = f"{name} lane {lane} at {zoom}x: off {off:+.3f} px"
				print(line)
				if not abs(off) <= MAX_OFF:
					failed.append(line)
			if spot.deck:
				# The railing stands in front of the deck, so it hides the arrow under it rather than moving it.
				shown_out = np.where(head_canvas(spot, zoom) != 0, out, 0)
				hidden = int(np.count_nonzero(out) - np.count_nonzero(shown_out))
				if hidden:
					print(f"{name} at {zoom}x: {hidden} pixels behind the railing")
				if hidden > MAX_HIDDEN * np.count_nonzero(out):
					failed.append(f"{name} at {zoom}x: {hidden} of {np.count_nonzero(out)} pixels behind the railing")
				out = shown_out
			zoomed[zoom] = tile_sprite(spot, zoom, out)
		image, xoffs, yoffs = zoomed[2]
		doubled = np.repeat(np.repeat(np.asarray(image), 2, 0), 2, 1)
		zoomed[4] = (palette_image(doubled), xoffs * 2, yoffs * 2)
		sprites.append(zoomed)
	if failed:
		raise SystemExit("arrows off their lanes' middles or under railings:\n" + "\n".join(failed))
	return sprites


def write(sprites: list[dict[int, Sprite]]) -> None:
	"""One sheet a zoom with the sprites in slot order and arrows.json with each one's box and offsets."""
	index: list[dict[str, list[int]]] = [{} for _ in sprites]
	for zoom in ZOOMS:
		gap = 2 * zoom
		width = sum(sprite[zoom][0].width for sprite in sprites) + gap * (len(sprites) + 1)
		height = max(sprite[zoom][0].height for sprite in sprites) + 2 * gap
		sheet = palette_image(np.zeros((height, width), np.uint8))
		x = gap
		for n, sprite in enumerate(sprites):
			image, xoffs, yoffs = sprite[zoom]
			sheet.paste(image, (x, gap))
			index[n][f"{zoom}x"] = [x, gap, image.width, image.height, xoffs, yoffs]
			x += image.width + gap
		sheet.save(FOLDER / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png"))
	(FOLDER / "arrows.json").write_text(json.dumps({"arrows": index}, indent=1) + "\n")


@cache
def load_arrows() -> list[dict[int, Sprite]]:
	"""The written arrows in slot order: each zoom's sprite and its offsets from the tile's arrow anchor."""
	data = json.loads((FOLDER / "arrows.json").read_text())
	sheets = {zoom: Image.open(FOLDER / ("sprites.png" if zoom == 1 else f"sprites_{zoom}x.png")) for zoom in ZOOMS}
	loaded = []
	for entry in data["arrows"]:
		arrow = {}
		for key, (x, y, w, h, xoffs, yoffs) in entry.items():
			zoom = int(key[:-1])
			arrow[zoom] = (sheets[zoom].crop((x, y, x + w, y + h)), xoffs, yoffs)
		loaded.append(arrow)
	return loaded


def check(zoom: int) -> Image.Image:
	"""The slopes sheet from cut_0 at @p zoom with every tile's arrows as the engine draws them, and below it each
	head's deck piece with its arrows in slot order."""
	layout = slopes()
	sheet = render(layout, cut_pieces(), zoom, set()).convert("RGB")
	left, top, _, _ = island_box(layout)
	loaded = load_arrows()
	for pos, spot in road_spots(layout):
		paste_arrow(sheet, loaded[spot.slot()][zoom], anchor_pixel(layout, (left, top), pos, spot, zoom))
	heads = [spot for spot in SPOTS if spot.deck]
	width, height = CANVAS[0] * zoom, CANVAS[1] * zoom
	picture = Image.new("RGB", (max(sheet.width, width * len(heads)), sheet.height + height), CHECK_GROUND)
	picture.paste(sheet, (0, 0))
	for n, spot in enumerate(heads):
		canvas = head_canvas(spot, zoom)
		at = (n * width, sheet.height)
		picture.paste(palette_image(canvas).convert("RGB"), at, Image.fromarray(np.where(canvas == 0, 0, 255).astype(np.uint8), "L"))
		ax, ay = arrow_anchor(spot, zoom)
		paste_arrow(picture, loaded[spot.slot()][zoom], (at[0] + ax, at[1] + ay))
	return picture


def main() -> None:
	FOLDER.mkdir(parents=True, exist_ok=True)
	write(arrows())
	load_arrows.cache_clear()
	for zoom in (1, 2):
		check(zoom).save(FOLDER / f"check_{zoom}x.png")
	print(f"{len(SPOTS)} arrows written to art/motorway/arrows")


if __name__ == "__main__":
	main()
