"""The casts of diagonal road scenes onto the tiles round their own (docs/design/diagonal-drawing-rewrite.md, The cast
pass): a scene's cut on each neighbour tile it reaches, per layer and on every slope, and table/road_casts.h, which
the game's DrawRoadCasts reads.

A scene is a strip of strip_lines, owned by its piece's tile, a junction (diagonal_junctions.py), owned by its J
tile, a bend into a straight (road_bends.py), owned by its piece's tile, a pair cap (pair_caps.py), owned by its
pair tile, whose cut on that tile stands in for a cap sprite, or a square end's taper into a stock road
(road_tapers.py), owned by its piece's tile. Each casts where it differs from what the
receiving tile draws of its own roads, only between the run's two edges for a strip, since past them the next tile on
the run draws its own. A strip's verge layer is its paved strip there. A junction's or a cap's road layer is its scene where it
differs from its roads painted alone. A bend's layer is its cut on the straight's tile, drawn first, so the strips of
other runs, a pair partner's crossing the bent half, lie over the grass it lays. Every scene's kerb class goes in one
kerb layer, a strip's where it differs from its line run on: an open end's kerb past the tile vertex beside its open
edge. The game draws the bend and the verge after the receiving tile's ground, the road after its own roads and the
kerb after its marks, so a kerb crossing them stays on top.

A paved scene's cast with asphalt has a cobbled twin in cobbles.grf at the same place in its block, which an old
centre draws: the cast with its asphalt laid with setts by the scene's own roads (cobble_sprites.cobbled_cast), so its
setts lie the way that scene's roads lay them.
"""
from collections.abc import Callable
from functools import partial

import numpy as np

from cobble_sprites import Lay, cobbled_cast, junction_lays, piece_lay
from diagonal_junctions import Cobbles, junction_cases, junction_surface
from half_piece_sprites import ROADSIDES, Centreline, Zoomed, piece_centreline
from pair_caps import PAIRS, cap_cases, cap_surface
from road_bends import BEND_CASES, BEND_VARIANTS, bend_offset, bend_piece, bend_surface
from road_tapers import TAPER_FARS, TAPER_KINDS, TAPER_VARIANTS, TAPERS, taper_case, taper_line, taper_surface
from strip_spills import (DIRECTIONS, EDGE_OFFSETS, SLOPES, clear_zoomed, paint_surface, painted_spill, reaches, slope_shape,
	strip_lines)

# In RoadCastLayer order (road_cmd.cpp).
CAST_LAYERS = ("bend", "verge", "road", "kerb")
# The tiles a scene casts onto, as offsets from its own: its neighbours, then its own tile, where only a pair cap casts.
CAST_DIRECTIONS = (*DIRECTIONS, (0, 0))

Offset = tuple[int, int]
# One layer of a scene's cast toward one direction: its sprite on every slope of SLOPES, or on flat ground alone where
# the receiving tile is always flat, the tile beyond the receiving tile's corner it lies at, as an offset from the
# receiving tile, and its cobbled twins at normal zoom on the same slopes, None where it has no asphalt. None where it
# casts nothing.
Cast = tuple[list[Zoomed | None], Offset, list[Zoomed | None] | None] | None
# A scene's casts, per direction of CAST_DIRECTIONS and per layer of CAST_LAYERS.
SceneCasts = tuple[tuple[Cast, ...], ...]
# One layer's entry: the cast's first sprite in SPR_ROAD_CASTS plus one, or 0 for none, whether it has a sprite per
# slope, and the offset its Cast carries.
CastEntry = tuple[int, bool, Offset]
# The casts' sprite count, per scene, direction and layer its CastEntry, and how many sprites from the first have a
# cobbled twin.
CastTable = tuple[int, tuple[tuple[tuple[CastEntry, ...], ...], ...], int]
NO_CASTS = (None,) * len(CAST_LAYERS)


def cast_shift(offset: Offset) -> np.ndarray | None:
	"""How far a scene's roads move from its tile into the tile @p offset from it, in tile points, None on its own."""
	return None if offset == (0, 0) else 16 * np.array(offset, float)


def twins(painted: list[Zoomed | None], twin_at: Callable[[int], Zoomed | None]) -> list[Zoomed | None] | None:
	"""The cobbled twin on each slope @p painted draws on, from @p twin_at by slope index, or None where no slope's cut
	has asphalt."""
	result = [None if part is None else twin_at(number) for number, part in enumerate(painted)]
	return result if any(twin is not None for twin in result) else None


def verge_cast(index: int, offset: Offset) -> Cast:
	"""Strip @p index's paved strip on the tile @p offset from its own, which lies at the corner toward the strip's
	tile, or for an edge neighbour at either corner of that edge."""
	if not reaches(index, offset):
		return None
	painted = [painted_spill(index, slope, offset) for slope in SLOPES]
	if slope_shape(painted) is None:
		return None
	return painted, (-offset[0], -offset[1]), None


def tip_corner(line: Centreline, offset: Offset) -> Offset:
	"""The corner of the tile @p offset from a strip's where its open end's kerb tip lies: the strip tile's vertex nearest
	the cap, seen from that tile's middle."""
	assert line.cap is not None
	cap = np.array(line.cap[:2])
	vertices = np.array([(0, 0), (16, 0), (0, 16), (16, 16)], float)
	vertex = vertices[np.argmin(np.hypot(*(vertices - cap).T))]
	return int(np.sign(vertex[0] - 8 - 16 * offset[0])), int(np.sign(vertex[1] - 8 - 16 * offset[1]))


def kerb_cast(index: int, offset: Offset) -> Cast:
	"""Strip @p index's kerb on the tile @p offset from its own where it differs from its line run on (tip_paint): an
	open end's kerb past the tile vertex beside its open edge, which lies at that vertex's corner of the tile."""
	track, line = strip_lines()[index]
	painted = [paint_surface(track, line, slope, offset, f"strip {index} kerb at {offset} on {slope}", tip=True) for slope in SLOPES]
	if slope_shape(painted) is None:
		return None
	return painted, tip_corner(line, offset), None


def junction_cast(case: int, roadside: str, offset: Offset, layer: str) -> Cast:
	"""Junction @p case's @p layer, road or kerb, on the tile @p offset from J, which lies at the corner toward J. Slopes map a
	sprite's pixels to points of the same tile square, so a junction that changes nothing there on flat ground casts
	nothing on any slope."""
	junction = junction_cases()[case]
	flat = junction_surface(junction, roadside, 0, offset, part=layer)
	if flat is None:
		return None
	painted = [flat if slope == 0 else junction_surface(junction, roadside, slope, offset, part=layer) for slope in SLOPES]
	if slope_shape(painted) is None:
		return None
	cobbles = scene_cobbles(roadside, layer, junction_lays(junction, cast_shift(offset)))
	cobbled = None if cobbles is None else twins(painted, lambda number: junction_surface(junction, roadside, SLOPES[number], offset,
		part=layer, cobbles=cobbles))
	return painted, (-offset[0], -offset[1]), cobbled


# The junction scenes follow the strips, a block of junction_cases per roadside.
JUNCTION_VARIANTS = ROADSIDES


def bend_cast(case: int, variant: str, offset: Offset, layer: str) -> Cast:
	"""Bend @p case's @p layer, bend or kerb, on the tile @p offset from its piece: its cut on the straight's tile,
	always flat."""
	if offset != bend_offset(case):
		return None
	surface = bend_surface(case, variant, part=layer)
	if surface is None:
		return None
	track, line, shift, axis = bend_piece(case)
	cobbles = scene_cobbles(variant, layer, [piece_lay(line, track, shift), Lay(axis=axis)])
	cobbled = None if cobbles is None else twins([surface], lambda _number: bend_surface(case, variant, part=layer, cobbles=cobbles))
	return [surface], (-offset[0], -offset[1]), cobbled


def cap_cast(case: int, roadside: str, offset: Offset, layer: str) -> Cast:
	"""Pair cap @p case's @p layer (a cut_part) on the tile @p offset from the pair tile, as a junction_cast. On the
	pair tile itself it stands in for the cap sprite, flat, drawn at the tile's middle height."""
	flat = cap_surface(case, roadside, 0, offset, part=layer)
	if flat is None:
		return None
	slopes = [0] if offset == (0, 0) else SLOPES
	painted = [flat if slope == 0 else cap_surface(case, roadside, slope, offset, part=layer) for slope in slopes]
	if slope_shape(painted) is None:
		return None
	# The setts follow the pair's run: the cut is where the cap differs from the pair drawn alone, which a partner's far
	# end never does.
	lays = [piece_lay(piece_centreline(track, False), track, cast_shift(offset)) for track in PAIRS[cap_cases()[case][0]]]
	cobbles = scene_cobbles(roadside, layer, lays)
	cobbled = None if cobbles is None else twins(painted, lambda number: cap_surface(case, roadside, slopes[number], offset, part=layer,
		cobbles=cobbles))
	return painted, (-offset[0], -offset[1]), cobbled


def scene_cobbles(ground: str, layer: str, lays: list[Lay]) -> Cobbles | None:
	"""What lays @p layer's asphalt with setts for a scene on @p ground whose roads are @p lays, None for a kerb, which
	has none, and off a paved ground, which an old centre never cobbles."""
	if ground != "paved" or layer in ("kerb", "verge"):
		return None
	return partial(cobbled_cast, lays=lays)


# The pair cap scenes follow the bends, a block of cap_cases per roadside.
CAP_VARIANTS = ROADSIDES


def taper_cast(index: int, kind: str, variant: str, far: str, offset: Offset, layer: str) -> Cast:
	"""Taper scene @p index's @p layer, road or kerb, on the tile @p offset from its piece, whose other end is @p far.
	Across the square edge it is the scene's cut over the stock tile, one per slope when that tile is a straight, returned
	with the run-on tile's offset from it. On the piece tile itself it is the joined band, flat, drawn at the tile's
	middle height."""
	square_edge, run_edge = TAPERS[index]
	own = offset == (0, 0)
	if not own and offset != EDGE_OFFSETS[square_edge]:
		return None
	slopes = SLOPES if kind == "straight" and not own else (0,)
	painted = [taper_surface(index, kind, variant, slope, layer, own=own, far=far) for slope in slopes]
	if slope_shape(painted) is None:
		return None
	taper = taper_case(index, kind)
	track, line = taper_line(index, False, far)
	stock = [] if own else [Lay(axis=taper.axis), *([Lay(axis=taper.corner_axis)] if kind == "corner" else [])]
	cobbles = scene_cobbles(variant, layer, [piece_lay(line, track, cast_shift(offset)), *stock])
	cobbled = None if cobbles is None else twins(painted, lambda number: taper_surface(index, kind, variant, slopes[number], layer,
		cobbles=cobbles, own=own, far=far))
	if own:
		return painted, (0, 0), cobbled
	run = EDGE_OFFSETS[run_edge]
	return painted, (run[0] - offset[0], run[1] - offset[1]), cobbled


def junction_rows() -> int:
	return len(JUNCTION_VARIANTS) * len(junction_cases())


def bend_rows() -> int:
	return len(BEND_VARIANTS) * len(BEND_CASES)


def cap_rows() -> int:
	return len(CAP_VARIANTS) * len(cap_cases())


def taper_rows() -> int:
	return len(TAPER_FARS) * len(TAPER_VARIANTS) * len(TAPER_KINDS) * len(TAPERS)


def taper_row(index: int) -> tuple[int, str, str, str]:
	"""Taper row @p index's square end, stock kind, ground and far end: a block of TAPERS per kind, per ground, per
	TAPER_FARS."""
	block, case = divmod(index, len(TAPERS))
	block, kind = divmod(block, len(TAPER_KINDS))
	far, variant = divmod(block, len(TAPER_VARIANTS))
	return case, TAPER_KINDS[kind], TAPER_VARIANTS[variant], TAPER_FARS[far]


def scene_casts(index: int) -> SceneCasts:
	"""Scene @p index's casts, the part of the cast table one worker builds (light_sprites.py): a strip's below
	len(strip_lines()), then the junctions', the bends', a block of BEND_CASES per BEND_VARIANTS, the pair caps', a
	block of cap_cases per CAP_VARIANTS, and the tapers' (taper_row). Only a cap or a taper casts onto its own tile."""
	strips = len(strip_lines())
	if index < strips:
		return (*((None, verge_cast(index, offset), None, kerb_cast(index, offset)) for offset in DIRECTIONS), NO_CASTS)
	if index < strips + junction_rows():
		variant, case = divmod(index - strips, len(junction_cases()))
		roadside = JUNCTION_VARIANTS[variant]
		return (*((None, None, junction_cast(case, roadside, offset, "road"), junction_cast(case, roadside, offset, "kerb"))
			for offset in DIRECTIONS), NO_CASTS)
	if index < strips + junction_rows() + bend_rows():
		variant, case = divmod(index - strips - junction_rows(), len(BEND_CASES))
		ground = BEND_VARIANTS[variant]
		return (*((bend_cast(case, ground, offset, "bend"), None, None, bend_cast(case, ground, offset, "kerb"))
			for offset in DIRECTIONS), NO_CASTS)
	if index < strips + junction_rows() + bend_rows() + cap_rows():
		variant, case = divmod(index - strips - junction_rows() - bend_rows(), len(cap_cases()))
		roadside = CAP_VARIANTS[variant]
		# A one-sided cap draws its ending carriageway whole, so off the pair tile its pavement goes under the receiving
		# tile's roads, as a strip's spill does.
		return tuple((None, None, cap_cast(case, roadside, offset, "road"), cap_cast(case, roadside, offset, "kerb"))
			if offset == (0, 0) or cap_cases()[case][2] == "both" else
			(None, cap_cast(case, roadside, offset, "verge"), cap_cast(case, roadside, offset, "asphalt"),
			cap_cast(case, roadside, offset, "kerb")) for offset in CAST_DIRECTIONS)
	case, kind, ground, far = taper_row(index - strips - junction_rows() - bend_rows() - cap_rows())
	return tuple((None, None, taper_cast(case, kind, ground, far, offset, "road"),
		taper_cast(case, kind, ground, far, offset, "kerb")) for offset in CAST_DIRECTIONS)


def scene_count() -> int:
	return len(strip_lines()) + junction_rows() + bend_rows() + cap_rows() + taper_rows()


def cast_layout(scenes: list[SceneCasts]) -> tuple[CastTable, list[Zoomed], list[Zoomed]]:
	"""The cast table from every scene's casts in scene order, SPR_ROAD_CASTS: each distinct cast on each slope it has,
	in SlopeToSpriteOffset order, and SPR_COBBLES_CASTS: the cobbled twins of the first ones, those with asphalt. Casts
	alike on all their slopes, paved and cobbled, share their sprites, whatever scene or layer makes them."""
	distinct: dict[tuple, tuple[list[Zoomed | None], list[Zoomed | None] | None]] = {}
	for scene in scenes:
		for direction in scene:
			for cast in direction:
				if cast is not None:
					distinct.setdefault(cast_key(cast), (cast[0], cast[2]))
	# The casts with a cobbled twin come first, so cobbles.grf's block holds only theirs.
	order = sorted(distinct, key=lambda key: distinct[key][1] is None)
	starts: dict[tuple, int] = {}
	sprites: list[Zoomed] = []
	cobbled: list[Zoomed] = []
	for key in order:
		painted, cobbled_twins = distinct[key]
		starts[key] = len(sprites)
		# A sliver only 2x reaches on flat ground can miss a slope's ground outline, which then takes a clear sprite.
		sprites += [part if part is not None else clear_zoomed() for part in painted]
		if cobbled_twins is not None:
			cobbled += [twin_or_paved(part, twin) for part, twin in zip(painted, cobbled_twins)]
	table = tuple(tuple(tuple((0, False, (0, 0)) if cast is None else (starts[cast_key(cast)] + 1, len(cast[0]) > 1, cast[1])
		for cast in direction) for direction in scene) for scene in scenes)
	return (len(sprites), table, len(cobbled)), sprites, cobbled


def cast_key(cast: tuple[list[Zoomed | None], Offset, list[Zoomed | None] | None]) -> tuple:
	"""What a cast draws on all its slopes, paved and cobbled: two casts share their sprites only when both agree."""
	painted, _toward, cobbled_twins = cast
	key = slope_shape(painted)
	assert key is not None, "a cast draws on some slope"
	return key, None if cobbled_twins is None else slope_shape(cobbled_twins)


def twin_or_paved(part: Zoomed | None, twin: Zoomed | None) -> Zoomed:
	"""A cobbled slot: the twin, else the paved cast's normal zoom where that slope's cut has no asphalt."""
	if twin is not None:
		return twin
	return {1: (part or clear_zoomed())[1]}


def cast_header(cast_table: CastTable) -> str:
	"""table/road_casts.h from @p cast_table."""
	count, table, cobbled = cast_table

	def entry(sprite: int, sloped: bool, toward: Offset) -> str:
		return f"{{{sprite:4}, {str(sloped).lower():5}, {toward[0]:2}, {toward[1]:2}}}"

	rows = ",\n".join("\t{" + ", ".join("{" + ", ".join(entry(*cast) for cast in direction) + "}" for direction in scene) + "}"
		for scene in table)
	return (f"/* Written by tools/roadset/road_casts.py through light_sprites.py, rerun it instead of editing. */\n\n"
		f"/** Sprites in SPR_ROAD_CASTS: each cast on every slope, or on flat ground alone where its receiving tile is always flat. */\n"
		f"static constexpr uint ROAD_CAST_SPRITES = {count};\n"
		f"/** The first sprites in SPR_ROAD_CASTS with a cobbled twin at the same place in SPR_COBBLES_CASTS: the casts with asphalt of paved scenes. */\n"
		f"static constexpr uint ROAD_CAST_COBBLED_SPRITES = {cobbled};\n\n"
		f"/** Per scene (an SPR_ROAD_PAVED_STRIPS index, then RoadJunctionScene, RoadBendScene, RoadPairCapScene, then RoadTaperScene), direction (x, y from the scene's tile: {CAST_DIRECTIONS}) and RoadCastLayer, its RoadCast. */\n"
		f"static constexpr RoadCast _road_casts[{len(table)}][{len(CAST_DIRECTIONS)}][{len(CAST_LAYERS)}] = {{\n{rows},\n}};\n")
