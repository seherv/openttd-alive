"""The cut check: every motorway strip's cuts laid on the 3x3 tiles round its piece must equal the strip painted once
on the block, pixel for pixel, at 1x and 2x, on flat land and on the neighbour slopes border_blocks gives, and each 4x sprite
must be its 2x doubled. The ground layers go down
in the game's draw order, each tile's ground clearing what came before, and the rails after all ground, in that order
and in reverse, so a pixel two cuts draw shows. A slot's cut must equal the strip beside every partner shape the slot
holds. A second check lays the rails of each pair group the game draws, a bend beside its bend partner and a run
beside its partner on the pair tile or the facing one, per tile in the game's order, against each piece painted whole
in that order, and proves every median rail point one piece leaves lies on a rail another draws, with a hole planted
in each drawer under the points a piece leaves found. Run by hand with strip numbers, or none for all."""
import multiprocessing
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from motorway_pieces import (BLOCK_ORDER, DIRECTIONS, OWN, SLOPES, WORKERS, Block, Cells, CutPainter, bend_kin,
	bend_shape, block_place, edge_offsets, forget_strips, facing_band, is_stub, joint_of, left_interval, median_band, motorway_strips,
	on_curve, paint_piece, pair_group, pair_partner, pair_slots, pairs, partner_directions, partner_median, partner_of,
	own_span, unpacked, partner_place, piece_jobs, TRACK_ORDER, piece_rails, rail_keeps, shape_slots, strip_bands, tile_mask, tile_share, variant_shapes, strip_cells, strip_ends, strip_lines)
from half_piece_sprites import Points
from motorway_sprites import CUT_ZOOMS
from road_scene import centreline_arc

# A strip, its track, VARIANTS index, JOINT_BANDS index and slot (variant_shapes).
Job = tuple[int, str, int, int, int]
FLAT = Block(tuple([0] * 16))
# Each job's cells: in a worker its strip's, painted where they are checked, then every job's in the main process.
ROWS: dict[Job, Cells] = {}


def border_blocks() -> list[Block]:
	"""Flat land, then each border corner of the block raised a level, each border edge raised, each block corner's tile
	steep or with its two side corners raised, each border corner lowered and each border edge lowered. The own tile
	stays flat."""
	border = [(x, y) for x in range(4) for y in range(4) if x in (0, 3) or y in (0, 3)]
	edges = ((0, None), (3, None), (None, 0), (None, 3))

	def on_edge(x: int, y: int, edge: tuple[int | None, int | None]) -> bool:
		return (edge[0] is not None and x == edge[0]) or (edge[1] is not None and y == edge[1])

	def block(heights: dict[tuple[int, int], int], base: int = 0) -> Block:
		return Block(tuple(heights.get((x, y), base) for x in range(4) for y in range(4)))

	blocks = [FLAT]
	blocks += [block({corner: 1}) for corner in border]
	blocks += [block({(x, y): 1 for x in range(4) for y in range(4) if on_edge(x, y, edge)}) for edge in edges]
	for cx, cy in ((0, 0), (3, 0), (0, 3), (3, 3)):
		sides = {(cx + (1 if cx == 0 else -1), cy): 1, (cx, cy + (1 if cy == 0 else -1)): 1}
		blocks += [block({**sides, (cx, cy): 2}), block(sides)]
	blocks += [block({corner: 0}, 1) for corner in border]
	blocks += [block({(x, y): 0 for x in range(4) for y in range(4) if on_edge(x, y, edge)}, 1) for edge in edges]
	return blocks


def laid_layer(job: Job, cells: Cells, layer: int, block: Block, zoom: int) -> list[np.ndarray | None]:
	"""@p job's @p layer per BLOCK_ORDER tile at @p zoom, each on the slope @p block gives its tile."""
	strip, _, _, bands, _ = job
	joint = joint_of(strip_lines()[strip][1], strip_ends()[strip][1], bands)
	laid: list[np.ndarray | None] = []
	for tile in BLOCK_ORDER:
		direction = DIRECTIONS.index(tile)
		one_slope = direction == OWN or (joint is not None and tile == joint.tile)
		cell = cells[direction][layer]
		laid.append(None if cell is None else unpacked(cell, 0 if one_slope else SLOPES.index(block.slope(tile)[0]), zoom))
	return laid


def over(below: np.ndarray, above: np.ndarray) -> np.ndarray:
	return np.where(above != 0, above, below)


def run_on_tiles(strip: int) -> list[tuple[int, int]]:
	"""The tiles off strip @p strip's piece where its run goes on at a diagonal end, the next piece's, which the game
	keeps flat as it keeps the piece's own (DiagonalMotorwayPieceError)."""
	line, ends = strip_lines()[strip][1], strip_ends()[strip][1]
	arc = centreline_arc(line)
	span = own_span(line, ends)
	tiles = []
	for end, kind in enumerate(ends):
		if kind != "diagonal":
			continue
		past = span[0] - 0.5 if end == 0 else span[1] + 0.5
		point = np.array([np.interp(past, arc, line.points[:, axis]) for axis in (0, 1)])
		tiles.append((int(np.floor(point[0] / 16)), int(np.floor(point[1] / 16))))
	return tiles


def check_strip(strip: int) -> tuple[list[list[str]], dict[Job, Cells]]:
	"""Paints strip @p strip's cells (strip_cells), then per job the blocks and zooms where its composited cells differ
	from its reference beside any partner shape its slot holds, with the rails laid in draw order and in reverse, each
	with its count of differing pixels, and the cells for the group checks. One CutPainter paints every job's
	references, so they share each block's fields and the strip's pair shapes and rails, which no slope changes."""
	cells = strip_cells(strip)
	ROWS.clear()
	ROWS.update({(*job, slot): row for job in piece_jobs({strip}) for slot, row in enumerate(cells[job[2:]])})
	jobs = [job for job in ROWS if job[0] == strip]
	ends = strip_ends()[strip][1]
	joint = joint_of(strip_lines()[strip][1], ends, 0)
	flat_tiles = [(0, 0), *run_on_tiles(strip)] + ([] if joint is None else [joint.tile])
	failures: list[list[str]] = [[] for _ in jobs]
	painter = CutPainter(strip)
	for block in border_blocks():
		slopes = {tile: block.slope(tile)[0] for tile in BLOCK_ORDER}
		if any(slopes[tile] != 0 for tile in flat_tiles):
			continue
		check_block(strip, block, jobs, failures, painter, slopes)
	forget_strips()
	return failures, {job: ROWS[job] for job in jobs}


def check_block(strip: int, block: Block, jobs: list[Job], failures: list[list[str]], painter: CutPainter,
		slopes: dict[tuple[int, int], int]) -> None:
	"""Adds to each of @p failures the zooms where its job's composited cells on @p block differ from its reference.

	Args:
		strip: the strip, an index of strip_lines.
		block: the land under the 3x3 tiles.
		jobs: the strip's jobs in ROWS.
		failures: per job, the failures found so far.
		painter: the strip's CutPainter.
		slopes: each BLOCK_ORDER tile's slope on @p block.
	"""
	ends = strip_ends()[strip][1]
	for zoom in CUT_ZOOMS:
		painter.forget()
		grounds = [tile_mask(zoom, slopes[tile]) for tile in BLOCK_ORDER]
		for job, found in zip(jobs, failures):
			_, track, variant, bands, slot = job
			cells = ROWS[job]
			median = 1.0 if variant % 2 == 0 else -1.0
			shapes = (None,) if variant < 2 else pair_slots(strip, variant)[slot]
			ground = block_place(laid_layer(job, cells, 0, block, zoom), block, zoom, grounds)
			rails = laid_layer(job, cells, 1, block, zoom)
			forward = list(range(len(BLOCK_ORDER)))
			laid_forward = over(ground, block_place(rails, block, zoom, order=forward))
			laid_reverse = over(ground, block_place(rails, block, zoom, order=forward[::-1]))
			for shape in shapes:
				reference = over(*painter.paint(median, shape, zoom, (0, 0), block, bands))
				where = f"strip {strip} {track} {ends} variant {variant} slot {slot} shape {shape} bands {bands} levels {block.levels} zoom {zoom}"
				differ = int((laid_forward != reference).sum())
				if differ:
					found.append(f"{where} rails forward: {differ} px")
				differ = int((laid_reverse != reference).sum())
				if differ:
					found.append(f"{where} rails reverse: {differ} px")


def partner_jobs(chosen: set[int]) -> list[tuple[Job, Job, tuple[int, int]]]:
	"""Each bend or stub and its bend partner a tile over, the same strip or its bend_kin, whose midline rail lies on the
	piece's, in every pair of joint bands the game lays them with, with the partner's tile."""
	pairs = []
	for strip in sorted({job[0] for job in piece_jobs(chosen)}):
		track, ends = strip_ends()[strip]
		for variant, direction in zip((2, 3), partner_directions(strip)):
			if direction == 0xFF:
				continue
			offset = DIRECTIONS[direction]
			other = next(variant_b for variant_b, median_b in ((2, 1.0), (3, -1.0))
				if partner_of(strip, median_b) == (strip, (-offset[0], -offset[1])))
			# The game lays a bend pair only where each straight's edge toward the other is a median (facing_band).
			facing_a, facing_b = facing_band(strip, offset), facing_band(strip, (-offset[0], -offset[1]))
			for partner in (strip, bend_kin(strip)):
				assert partner is not None, strip
				slot_a = variant_shapes(strip, variant).index(bend_shape(is_stub(partner)))
				slot_b = variant_shapes(partner, other).index(bend_shape(is_stub(strip)))
				for bands_a in strip_bands(ends):
					for bands_b in strip_bands(ends):
						if bands_a & facing_a and bands_b & facing_b:
							pairs.append(((strip, track, variant, bands_a, slot_a), (partner, track, other, bands_b, slot_b), offset))
	return pairs


def run_partner_jobs(chosen: set[int]) -> list[tuple[Job, Job, tuple[int, int]]]:
	"""Each pair piece and its partner on the pair tile or the facing one, in every pair of joint bands, with the
	partner's tile, in the two states the game draws: no bend partner beside either piece, or the partner drawn as a bend
	pair with its own bend partner and the piece running on from that pair's midline. A joint's bands hold its median
	edge toward the partner only on that bend pair, as in the game."""
	strips = motorway_strips()
	found = []
	for row, strip in enumerate(strips):
		if chosen and strip not in chosen:
			continue
		track, ends = strip_ends()[strip]
		bends = "straight" in ends
		for median in (1.0, -1.0):
			for partner_row, partner in enumerate(strips):
				place = partner_place(strip, median, partner)
				if place is None:
					continue
				partner_track, partner_ends = strip_ends()[partner]
				partner_bends = "straight" in partner_ends
				median_back = partner_median(strip, partner, place)
				variant, variant_back = (2 if median > 0 else 3), (2 if median_back > 0 else 3)
				states = [(2 * partner_row + int(partner_bends), 2 * row + int(bends))]
				if partner_bends and partner_directions(partner)[variant_back - 2] != 0xFF:
					states.append((2 * partner_row, bend_shape()))
				for shape, shape_back in states:
					if not pairs((strip, median, False), (partner, median_back, shape_back == bend_shape())):
						continue
					slot = shape_slots(strip)[variant - 2][shape]
					slot_back = shape_slots(partner)[variant_back - 2][shape_back]
					assert slot != 0xFF and slot_back != 0xFF, (strip, median, partner, shape, shape_back)
					# Only a bend drawn with its bend partner has a median beside its joint straight (median_band).
					paired_back = shape_back == bend_shape()
					for bands in [bands for bands in strip_bands(ends) if not bends or not bands & median_band(strip, median)]:
						for bands_back in [bands_back for bands_back in strip_bands(partner_ends)
								if not partner_bends or bool(bands_back & median_band(partner, median_back)) == paired_back]:
							found.append(((strip, track, variant, bands, slot), (partner, partner_track, variant_back, bands_back, slot_back), place))
	return found


def shifted(canvas: np.ndarray, offset: tuple[int, int], zoom: int) -> np.ndarray:
	"""@p canvas, a flat Block's at @p zoom, moved onto the Block whose own tile is @p offset off its own."""
	rows, columns = 16 * (offset[0] + offset[1]) * zoom, 32 * (offset[1] - offset[0]) * zoom
	moved = np.zeros_like(canvas)
	height, width = canvas.shape
	moved[max(rows, 0):height + min(rows, 0), max(columns, 0):width + min(columns, 0)] = \
		canvas[max(-rows, 0):height - max(rows, 0), max(-columns, 0):width - max(columns, 0)]
	return moved


# A piece of a pair group: its job and its tile off the group's first piece.
Member = tuple[Job, tuple[int, int]]
# A check_group line that counts planted midline holes and those found, not a failure.
PLANTED = "midline planted"


def job_piece(job: Job) -> tuple[int, float, int | None, int]:
	"""@p job's strip, median side, the partner shape its slot paints and its bands."""
	strip, _, variant, bands, slot = job
	return strip, 1.0 if variant % 2 == 0 else -1.0, variant_shapes(strip, variant)[slot], bands


def slot_shape(first: Job, second: Job, offset: tuple[int, int]) -> int:
	"""The partner shape of @p first's slot that pairs it with @p second @p offset off. A slot paints one cut for every
	shape in it, but only this one says which pieces meet its rails."""
	strip, _, variant, _, slot = first
	median = 1.0 if variant % 2 == 0 else -1.0
	for shape in pair_slots(strip, variant)[slot]:
		partner, _, partner_shape, _, place = pair_partner(strip, median, shape)
		if (partner, place) == (second[0], offset) and shape_slots(partner)[second[2] - 2][partner_shape] == second[4]:
			return shape
	raise AssertionError((first, second, offset))


def pair_members(first: Job, second: Job, offset: tuple[int, int]) -> list[Member]:
	"""@p first, @p second @p offset off it and, where @p first runs beside @p second's bend pair, the bend partner of
	@p second, as pair_group gives the pieces whose rails meet @p first's."""
	members: list[Member] = [(first, (0, 0)), (second, offset)]
	strip, median, shape, _ = job_piece(first)
	if shape is None:
		return members
	group = pair_group(strip, median, slot_shape(first, second, offset))
	for far_strip, far_median, far_shape, far_bands, far_place in group[1:]:
		variant = 2 if far_median > 0 else 3
		slot = shape_slots(far_strip)[variant - 2][far_shape]
		members.append(((far_strip, strip_ends()[far_strip][0], variant, far_bands, slot), far_place))
	return members


def partner_groups(chosen: set[int], runs: bool) -> list[list[Member]]:
	"""pair_members of each of run_partner_jobs if @p runs, else of partner_jobs, for @p chosen strips. Built in a
	worker, since the pair shapes they read take seconds a strip."""
	found_pairs = run_partner_jobs(chosen) if runs else partner_jobs(chosen)
	return [pair_members(first, second, offset) for first, second, offset in found_pairs]


def draw_key(job: Job, local: tuple[int, int]) -> tuple[int, int]:
	"""Where the game draws @p job's cut on the tile @p local off its piece among a tile's rails: the tile's own pieces
	first, then its neighbours' casts by DIRECTIONS (DrawMotorwayPieceCasts), each owner's by track."""
	direction = -1 if local == (0, 0) else DIRECTIONS.index(local)
	return direction, TRACK_ORDER.index(job[1])


def drawn_rails(members: list[Member], zoom: int) -> list[list[Points]]:
	"""Each member's rails as piece_rails draws them, in the group's frame."""
	found = []
	for job, offset in members:
		strip, median, shape, bands = job_piece(job)
		rails = piece_rails(strip, median, shape, bands, zoom)[0]
		found.append([points + 16 * np.array(offset, float) for _, points in rails])
	return found


def left_points(members: list[Member], zoom: int) -> list[Points]:
	"""Each member's median rail points it leaves to another (left_interval) on its kept stretch, in the group's frame."""
	found = []
	for job, offset in members:
		strip, median, shape, bands = job_piece(job)
		if shape is None:
			found.append(np.zeros((0, 2)))
			continue
		line = strip_lines()[strip][1]
		offsets = edge_offsets(strip, median, bands, zoom).median_rail
		left = rail_keeps(strip, bands)[0] & left_interval(strip, median, shape, bands, zoom)
		found.append((line.points + 16 * np.array(offset, float) + median * offsets[:, None] * line.normals)[left])
	return found


def held_by(points: Points, rails: list[Points]) -> np.ndarray:
	"""Which of @p points lie on one of @p rails."""
	held = np.zeros(len(points), bool)
	for rail in rails:
		held |= on_curve(points, rail, np.arange(len(rail) - 1))
	return held


def holed(rails: list[Points], middle: np.ndarray) -> list[Points]:
	"""@p rails with the points within half a unit of @p middle cut out, a planted hole."""
	cut = []
	for points in rails:
		away = np.linalg.norm(points - middle, axis=1) >= 0.5
		edges = np.flatnonzero(np.diff(np.concatenate([[0], away.astype(int), [0]])))
		cut += [points[first:last] for first, last in zip(edges[::2], edges[1::2]) if last - first >= 2]
	return cut


def midline_holes(members: list[Member], zoom: int) -> tuple[int, int, int]:
	"""How many median rail points a member leaves lie on no rail another member draws, then how many drawers had a hole
	planted in their rails under the middle of a stretch left to them, and how many of those holes the count finds."""
	drawn, lefts = drawn_rails(members, zoom), left_points(members, zoom)
	missing, planted, found = 0, 0, 0
	for index, points in enumerate(lefts):
		if not len(points):
			continue
		others = [rail for other, rails in enumerate(drawn) if other != index for rail in rails]
		missing += int((~held_by(points, others)).sum())
		for drawer, rails in enumerate(drawn):
			on_drawer = held_by(points, rails) if drawer != index else np.zeros(len(points), bool)
			if not on_drawer.any():
				continue
			middle = points[np.flatnonzero(on_drawer)[on_drawer.sum() // 2]]
			planted += 1
			others_holed = [rail for other, rails_other in enumerate(drawn) if other != index
				for rail in (holed(rails_other, middle) if other == drawer else rails_other)]
			found += int((~held_by(points, others_holed)).any())
	return missing, planted, found


def colour_clashes(wholes: list[np.ndarray]) -> int:
	"""How many pixels two of @p wholes, the group's pieces' rails each painted whole in one frame, both draw in different
	colours. With none, the game's stack of their cuts is the same in any order."""
	clashing = np.zeros(wholes[0].shape, bool)
	for index, first in enumerate(wholes):
		for second in wholes[index + 1:]:
			clashing |= (first != 0) & (second != 0) & (first != second)
	return int(clashing.sum())


def check_group(members: list[Member], cells: list[Cells]) -> list[str]:
	"""Where the rails of the pieces of @p members, laid on flat land round the first, differ from each piece painted
	whole, stacked per tile in the game's order (draw_key), and where a median rail one leaves is not drawn by another
	(midline_holes), or a hole planted in a drawer is not found."""
	name = "partners " + " and ".join(f"{job}" if offset == (0, 0) else f"{job} at {offset}" for job, offset in members)
	failures = []
	for zoom in CUT_ZOOMS:
		missing, planted, found = midline_holes(members, zoom)
		if missing or found < planted:
			failures.append(f"{name} zoom {zoom}: {missing} left midline points not drawn, {planted - found} of {planted} holes not found")
		failures.append(f"{PLANTED} {planted} found {found}")
		wholes = []
		for job, offset in members:
			strip, median, shape, bands = job_piece(job)
			wholes.append(shifted(paint_piece(strip, median, shape, zoom, (0, 0), FLAT, bands, owned=False)[1], offset, zoom))
		clashes = colour_clashes(wholes)
		if clashes:
			failures.append(f"{name} zoom {zoom}: {clashes} px two pieces draw in different colours")
		share = tile_share(zoom, 0).astype(np.uint8)
		laid = np.zeros_like(wholes[0])
		reference = np.zeros_like(wholes[0])
		for tile in BLOCK_ORDER:
			on_tile = []
			for index, ((job, offset), cells_member) in enumerate(zip(members, cells)):
				local = (tile[0] - offset[0], tile[1] - offset[1])
				if local not in BLOCK_ORDER:
					continue
				cell = laid_layer(job, cells_member, 1, FLAT, zoom)[BLOCK_ORDER.index(local)]
				on_tile.append((draw_key(job, local), index, cell))
			placed = [None] * len(BLOCK_ORDER)
			placed[BLOCK_ORDER.index(tile)] = share
			mine = block_place(placed, FLAT, zoom) != 0
			for _, index, cell in sorted(on_tile, key=lambda item: item[0]):
				reference = np.where(mine & (wholes[index] != 0), wholes[index], reference)
				if cell is None:
					continue
				placed[BLOCK_ORDER.index(tile)] = cell
				laid = over(laid, block_place(placed, FLAT, zoom))
		differ = int((laid != reference).sum())
		if differ:
			failures.append(f"{name} zoom {zoom}: {differ} px")
	forget_strips()
	return failures


def main() -> None:
	"""Checks the strips named on the command line, or all, without writing sprites."""
	chosen = {int(arg) for arg in sys.argv[1:]}
	strips = sorted({job[0] for job in piece_jobs(chosen)})
	# The strips with the most jobs first, so none runs on alone at the end.
	tasks = sorted(strips, key=lambda strip: -len(piece_jobs({strip})))
	with ProcessPoolExecutor(WORKERS, mp_context=multiprocessing.get_context("fork")) as pool:
		checked = pool.map(check_strip, tasks)
		# Queued behind the checks, so the search for partners fills the workers the last strips leave idle.
		bend_groups = pool.map(partner_groups, [{strip} for strip in strips], [False] * len(strips))
		run_strips = [strip for strip in motorway_strips() if strip in strips]
		run_groups = pool.map(partner_groups, [{strip} for strip in run_strips], [True] * len(run_strips))
		found: list[list[str]] = []
		for found_strip, rows in checked:
			found += found_strip
			ROWS.update(rows)
		jobs = list(ROWS)
		groups = [members for found_groups in (*bend_groups, *run_groups) for members in found_groups]
		partnered = [members for members in groups if all(job in ROWS for job, _ in members)]
		# partnered skips a group with a member never painted, as a far slot of 0xFF, so that member fails here.
		checked_strips = set(strips)
		unpainted = sorted({job for members in groups for job, _ in members if job not in ROWS and job[0] in checked_strips})
		found.append([f"strip {job[0]} variant {job[2]} bands {job[3]} slot {job[4]}: in a pair group, never painted" for job in unpainted])
		found += list(pool.map(check_group, partnered, [[ROWS[job] for job, _ in members] for members in partnered]))
	lines = [failure for failures in found for failure in failures]
	holes = [[int(word) for word in line.split()[2::2]] for line in lines if line.startswith(PLANTED)]
	failures = [line for line in lines if not line.startswith(PLANTED)]
	print("\n".join(failures) or "cut check: 0 px")
	planted, found_holes = (sum(counts) for counts in zip(*holes)) if holes else (0, 0)
	print(f"cut check: midline holes planted {planted}, found {found_holes}")
	print(f"cut check: {len(jobs)} jobs, {len(partnered)} partner pairs, {len(failures)} failing")


if __name__ == "__main__":
	main()
