"""The joint check of the cast pass (docs/design/diagonal-drawing-rewrite.md, The cast pass): a scene's cuts, each
placed on its tile as the game draws them on flat ground, against the scene painted once over every tile within one
of its own. 0 pixels different is the pass.

A Scene says how it paints a layer at a tile's points and which cuts the game draws for it: the run strips
(strip_paint), the junctions (junction_paint), the bends (bend_paint) and the pair caps (cap_paint).
"""
from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from half_piece_sprites import CLEAR, Points, Zoomed
from junction_sprites import PAINT_ZOOM, ZOOMS, scaled
from diagonal_junctions import EMPTY, changed, cut_part, junction_cases
from road_bends import BEND_CASES, BEND_VARIANTS, bend_offset, bend_part
from pair_caps import cap_case, cap_cases, cap_changed
from road_casts import (CAP_VARIANTS, CAST_DIRECTIONS, CAST_LAYERS, JUNCTION_VARIANTS, CastTable, bend_rows, cap_rows, junction_rows,
	taper_row)
from road_scene import PROFILES, Road, paint_points
from road_tapers import taper_cut
from strip_spills import DIRECTIONS, RISE, ground_outline, strip_lines, strip_reach, surface_points, tip_paint

Offset = tuple[int, int]
# Every tile a scene can reach in the game's draw order, screen row by row and left to right in a row. On flat ground
# the tiles' outlines never overlap, so the order cannot hide a difference there.
TILES = tuple(sorted(((0, 0), *DIRECTIONS), key=lambda at: (at[0] + at[1], at[1] - at[0])))
# A layer of a scene at a tile: its colours and which of them it covers, at that tile's flat points at a zoom.
Paint = Callable[[str, Offset, Points, Points, int], tuple[np.ndarray, np.ndarray]]


@dataclass(frozen=True)
class Cut:
	"""One sprite the game draws for a scene: the tile it lies on from the scene's own, and its layer."""

	at: Offset
	layer: str
	sprite: Zoomed


@dataclass(frozen=True)
class Scene:
	name: str
	paint: Paint
	cuts: tuple[Cut, ...]


def strip_paint(index: int) -> Paint:
	"""Strip @p index's layers: its verge on its own tile, and off it its kerb where it differs from its line run on
	(tip_paint), whose piece sprite draws the kerb on its own tile. Off its own tile both cover only what lies between
	its run's edges, since past them the next tile on the run draws its own."""
	track, line = strip_lines()[index]
	road = Road(line, PROFILES["paved"])
	low, high = strip_reach(track, line)

	def paint(layer: str, at: Offset, x: Points, y: Points, zoom: int) -> tuple[np.ndarray, np.ndarray]:
		if layer in ("bend", "road") or layer == "kerb" and at == (0, 0):
			return np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool)
		if layer == "kerb":
			return tip_paint(track, line, x, y, np.ones(len(x), bool), zoom, (16 * at[0], 16 * at[1]))
		world_x, world_y = x + 16 * at[0], y + 16 * at[1]
		field = road.field(world_x, world_y)
		value, on = paint_points(road, "paved", world_x, world_y, 1, "strip", field=field)
		if at != (0, 0):
			on &= (field.nearest > low) & (field.nearest < high)
		return value, on

	return paint


def junction_paint(case: int, roadside: str) -> Paint:
	"""Junction @p case's road and kerb layers on @p roadside: its scene where it differs from its roads painted alone,
	on J and every tile round it, its kerb class in the kerb layer (cut_part)."""
	junction = junction_cases()[case]

	def paint(layer: str, at: Offset, x: Points, y: Points, zoom: int) -> tuple[np.ndarray, np.ndarray]:
		if layer not in ("road", "kerb"):
			return np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool)
		cut = changed(junction, roadside, x + 16 * at[0], y + 16 * at[1], zoom, False, (x, y))
		on = cut_part(cut, layer)
		return cut.value, on

	return paint


def junction_joint(scene: int, own: Zoomed, cast_table: CastTable, cast_items: list[Zoomed]) -> dict[int, int]:
	"""joint_problems of the junction at cast table row @p scene, J's @p own cut and its casts."""
	variant, case = divmod(scene - len(strip_lines()), len(junction_cases()))
	cuts = scene_cuts(scene, Cut((0, 0), "road", own), cast_table, cast_items)
	return joint_problems(Scene(f"junction {case}", junction_paint(case, JUNCTION_VARIANTS[variant]), cuts))


def bend_paint(case: int, variant: str) -> Paint:
	"""Bend @p case's bend and kerb layers on @p variant: its cut on the straight's tile, where it differs from the
	straight painted alone, its kerb class in the kerb layer. The piece's own sprite draws the bend on its tile, so the
	scene changes nothing there."""
	offset = bend_offset(case)

	def paint(layer: str, at: Offset, x: Points, y: Points, zoom: int) -> tuple[np.ndarray, np.ndarray]:
		if layer not in ("bend", "kerb") or at != offset:
			return np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool)
		return bend_part(case, variant, x, y, zoom, layer)

	return paint


def bend_joint(scene: int, cast_table: CastTable, cast_items: list[Zoomed]) -> dict[int, int]:
	"""joint_problems of the bend at cast table row @p scene and its cast."""
	variant, case = divmod(scene - len(strip_lines()) - junction_rows(), len(BEND_CASES))
	cuts = scene_cuts(scene, Cut((0, 0), "bend", EMPTY), cast_table, cast_items)
	return joint_problems(Scene(f"bend {case}", bend_paint(case, BEND_VARIANTS[variant]), cuts))


def cap_paint(case: int, roadside: str) -> Paint:
	"""Pair cap @p case's road and kerb layers on @p roadside: its scene where it differs from its roads painted alone,
	on the pair tile and every tile round it, its kerb class in the kerb layer (cut_part)."""
	cap = cap_case(*cap_cases()[case])

	def paint(layer: str, at: Offset, x: Points, y: Points, zoom: int) -> tuple[np.ndarray, np.ndarray]:
		if layer not in ("road", "kerb"):
			return np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool)
		cut = cap_changed(cap, roadside, x + 16 * at[0], y + 16 * at[1], zoom, False, (x, y), at)
		return cut.value, cut_part(cut, layer)

	return paint


def cap_joint(scene: int, cast_table: CastTable, cast_items: list[Zoomed]) -> dict[int, int]:
	"""joint_problems of the pair cap at cast table row @p scene, whose casts include its cut on its own tile."""
	variant, case = divmod(scene - len(strip_lines()) - junction_rows() - bend_rows(), len(cap_cases()))
	cuts = scene_cuts(scene, None, cast_table, cast_items)
	return joint_problems(Scene(f"cap {case}", cap_paint(case, CAP_VARIANTS[variant]), cuts))


def taper_paint(index: int, kind: str, variant: str, far: str) -> Paint:
	"""Taper scene @p index's road and kerb layers on its stock tile of @p kind and @p variant and its joined band on the
	piece tile whose other end is @p far, its kerb class in the kerb layer (cut_part)."""

	def paint(layer: str, at: Offset, x: Points, y: Points, zoom: int) -> tuple[np.ndarray, np.ndarray]:
		if layer not in ("road", "kerb"):
			return np.full(len(x), CLEAR, np.uint8), np.zeros(len(x), bool)
		cut = taper_cut(index, kind, variant, at, x + 16 * at[0], y + 16 * at[1], zoom, False, (x, y), far)
		return cut.value, cut_part(cut, layer)

	return paint


def taper_joint(scene: int, cast_table: CastTable, cast_items: list[Zoomed]) -> dict[int, int]:
	"""joint_problems of the taper at cast table row @p scene and its cast."""
	index, kind, variant, far = taper_row(scene - len(strip_lines()) - junction_rows() - bend_rows() - cap_rows())
	cuts = scene_cuts(scene, None, cast_table, cast_items)
	return joint_problems(Scene(f"taper {index} {kind} {variant} {far}", taper_paint(index, kind, variant, far), cuts))


def scene_cuts(scene: int, own: Cut | None, cast_table: CastTable, cast_items: list[Zoomed]) -> tuple[Cut, ...]:
	"""Row @p scene's cuts: its @p own tile's sprite, if it has one, then each cast the table gives it on flat ground."""
	cuts = [own] if own is not None else []
	for at, layers in zip(CAST_DIRECTIONS, cast_table[1][scene]):
		for layer, (sprite, _, _) in zip(CAST_LAYERS, layers):
			if sprite:
				cuts.append(Cut(at, layer, cast_items[sprite - 1]))
	return tuple(cuts)


def strip_joint(index: int, own: Zoomed, cast_table: CastTable, cast_items: list[Zoomed]) -> dict[int, int]:
	"""joint_problems of strip @p index, its @p own strip sprite and its casts, one worker's part of light_sprites.py's
	check."""
	cuts = scene_cuts(index, Cut((0, 0), "verge", own), cast_table, cast_items)
	return joint_problems(Scene(f"strip {index}", strip_paint(index), cuts))


def canvas_at(at: Offset, zoom: int, xoffs: int, yoffs: int) -> tuple[int, int]:
	"""Where a sprite of tile @p at with offsets (@p xoffs, @p yoffs) lies on a canvas framing every TILES tile."""
	return (64 + 32 * (at[1] - at[0]) + 31) * zoom + xoffs, (RISE + 32 + 16 * (at[0] + at[1])) * zoom + yoffs


def joint_problems(scene: Scene) -> dict[int, int]:
	"""Per zoom, the pixels where @p scene's cuts, drawn tile by tile and layer by layer as the game does, differ from
	the scene painted at every tile's points."""
	problems = {}
	for zoom in ZOOMS:
		paint_zoom = PAINT_ZOOM[zoom]
		x, y, mapped = surface_points(0, paint_zoom)
		keep = (mapped & ground_outline(0, paint_zoom)).ravel()
		shape = ((3 * 32 + 31 + 2 * RISE) * zoom, (3 * 64 + 2) * zoom)
		drawn = np.full(shape, CLEAR, np.uint8)
		painted = np.full(shape, CLEAR, np.uint8)
		for at in TILES:
			for layer in CAST_LAYERS:
				value, on = scene.paint(layer, at, x.ravel(), y.ravel(), zoom)
				whole = scaled(np.where(keep & on, value, CLEAR).reshape(x.shape).astype(np.uint8), zoom // paint_zoom)
				left, top = canvas_at(at, zoom, -31 * zoom, -RISE * zoom)
				window = painted[top:top + whole.shape[0], left:left + whole.shape[1]]
				window[whole != CLEAR] = whole[whole != CLEAR]
				for cut in scene.cuts:
					if cut.at != at or cut.layer != layer:
						continue
					image, xoffs, yoffs = cut.sprite[zoom]
					pixels = np.array(image)
					left, top = canvas_at(at, zoom, xoffs, yoffs)
					window = drawn[top:top + pixels.shape[0], left:left + pixels.shape[1]]
					window[pixels != CLEAR] = pixels[pixels != CLEAR]
		problems[zoom] = int((drawn != painted).sum())
	return problems
