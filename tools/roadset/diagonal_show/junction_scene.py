"""Writes the console lines and the JunctionShow AI's scene for junctions.sh: every junction kind on a diagonal
(DESIGN.md Diagonal roads, Junctions), for X and Y straights, laid in both orders, and the cases a junction refuses.

Usage: junction_scene.py <x> <y> <out dir>. Writes build_lines.txt, info_lines.txt, change_lines.txt, scene.nut,
pairs.txt, refused.txt and expect.txt there. Only the blocks laid pieces first get stops and buses.
"""

import sys
from pathlib import Path

NE, SE, SW, NW = range(4)
OFF = {NE: (-1, 0), SE: (0, 1), SW: (1, 0), NW: (0, -1)}
PIECE_EDGES = {"upper": (NE, NW), "lower": (SE, SW), "left": (SW, NW), "right": (NE, SE)}
OPPOSITE = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
# Swapping x and y turns an X straight's junction into a Y straight's.
TRANSPOSED_EDGE = {NE: NW, NW: NE, SE: SW, SW: SE}
# Stock RoadBits per edge, as the info line prints a tile's crosswalk arms.
ROAD_BITS = {NE: 8, SE: 4, SW: 2, NW: 1}
TRANSPOSED_PIECE = {"upper": "upper", "lower": "lower", "left": "right", "right": "left"}
LINE_TILES = 3
ARM_TILES = 5
BLOCK = 22

Tile = tuple[int, int]


def step(tile: Tile, edge: int, n: int = 1) -> Tile:
	return (tile[0] + n * OFF[edge][0], tile[1] + n * OFF[edge][1])


class Block:
	"""One junction round local (0, 0) at @p origin: the pieces and straights it lays and its arms, each a straight to a
	stop and a dead end. Local tiles and edges are in the X form, swapped for a Y block."""

	def __init__(self, name: str, origin: Tile, transposed: bool) -> None:
		self.name = name
		self.origin = origin
		self.transposed = transposed
		self.pieces: list[tuple[Tile, str]] = []
		self.straights: list[tuple[Tile, Tile]] = []
		self.junction_straights: list[tuple[Tile, Tile]] = []
		self.after_pieces: list[tuple[Tile, Tile]] = []
		self.arms: list[tuple[Tile, Tile]] = []
		self.junctions: list[Tile] = []
		self.bends: list[tuple[Tile, Tile]] = []
		self.crosswalks: list[tuple[Tile, int]] = []

	def map_tile(self, local: Tile) -> Tile:
		dx, dy = (local[1], local[0]) if self.transposed else local
		return (self.origin[0] + dx, self.origin[1] + dy)

	def map_edge(self, edge: int) -> int:
		return TRANSPOSED_EDGE[edge] if self.transposed else edge

	def line(self, local: Tile, piece: str, entry: int) -> None:
		"""A diagonal line of LINE_TILES pieces from @p piece on @p local, entered by edge @p entry, then its arm."""
		tile, entry = self.map_tile(local), self.map_edge(entry)
		piece = TRANSPOSED_PIECE[piece] if self.transposed else piece
		exit_edge = entry
		for _ in range(LINE_TILES):
			self.pieces.append((tile, piece))
			exit_edge = next(edge for edge in PIECE_EDGES[piece] if edge != entry)
			tile, piece, entry = step(tile, exit_edge), OPPOSITE[piece], exit_edge ^ 2
		self.bends.append((tile, self.pieces[-1][0]))
		self.map_arm(tile, exit_edge)

	def straight(self, local: Tile, toward: int, tiles: int, after_pieces: bool = False) -> None:
		"""A junction straight dragged from @p local. One @p after_pieces starts on an edge a piece holds, so it is laid
		after the pieces in both orders, as a drag through that edge first would leave the tile no plain straight."""
		start, toward = self.map_tile(local), self.map_edge(toward)
		drag = (start, step(start, toward, tiles - 1))
		self.junction_straights.append(drag)
		if after_pieces:
			self.after_pieces.append(drag)

	def arm(self, local: Tile, toward: int, lay: bool = True) -> None:
		self.map_arm(self.map_tile(local), self.map_edge(toward), lay)

	def map_arm(self, start: Tile, toward: int, lay: bool = True) -> None:
		"""A straight arm of ARM_TILES from map tile @p start toward @p toward, its stop on the third tile. An arm on a
		junction straight is laid by the straight's own drag."""
		if lay:
			self.straights.append((start, step(start, toward, ARM_TILES - 1)))
		self.arms.append((step(start, toward, 2), step(start, toward, 1)))

	def crosswalk(self, local: Tile, edge: int | None) -> None:
		"""Plain straight @p local draws a crosswalk only on its edge @p edge, or none."""
		bits = 0 if edge is None else ROAD_BITS[self.map_edge(edge)]
		self.crosswalks.append((self.map_tile(local), bits))

	def mark(self, *locals_: Tile) -> None:
		self.junctions = [self.map_tile(local) for local in locals_]


def straight_kinds(origins: list[Tile], transposed: bool, suffix: str) -> list[Block]:
	c, ne = (0, 0), step((0, 0), NE)
	# A straight ending on a diagonal: X and upper on c, the line running on through lower across the joint NE.
	end_on_diag = Block(f"end_on_diag{suffix}", origins[0], transposed)
	end_on_diag.line(c, "upper", NE)
	end_on_diag.line(ne, "lower", SW)
	end_on_diag.straight(c, SW, 1 + ARM_TILES)
	end_on_diag.arm(step(c, SW), SW, lay=False)
	end_on_diag.mark(c, ne)
	# A diagonal ending on a straight that runs through c and its NE neighbour, which holds lower.
	diag_on_straight = Block(f"diag_on_straight{suffix}", origins[1], transposed)
	diag_on_straight.line(ne, "lower", SW)
	# One drag from arm end to arm end, as a player lays a road through, so its tiles are whole.
	diag_on_straight.straight(step(ne, NE, ARM_TILES), SW, 2 + 2 * ARM_TILES)
	diag_on_straight.arm(step(c, SW), SW, lay=False)
	diag_on_straight.arm(step(ne, NE), NE, lay=False)
	diag_on_straight.mark(c, ne)
	# A straight crossing a diagonal at the joint between c and its NE neighbour.
	crossing = Block(f"crossing{suffix}", origins[2], transposed)
	crossing.line(c, "upper", NE)
	crossing.line(ne, "lower", SW)
	crossing.straight(step(ne, NE, ARM_TILES), SW, 2 + 2 * ARM_TILES)
	crossing.arm(step(c, SW), SW, lay=False)
	crossing.arm(step(ne, NE), NE, lay=False)
	crossing.mark(c, ne)
	return [end_on_diag, diag_on_straight, crossing]


def v_kinds(origins: list[Tile]) -> list[Block]:
	c, nw, ne = (0, 0), step((0, 0), NW), step((0, 0), NE)
	# A diagonal T: V tile c (upper and left, joint NW) beside lower across the joint, which carries upper's line on.
	diag_t = Block("diag_t", origins[0], False)
	diag_t.line(c, "upper", NW)
	diag_t.line(c, "left", NW)
	diag_t.line(nw, "lower", SE)
	diag_t.mark(c, nw)
	# Two diagonals crossing: V tiles c and its NW neighbour, lower and right.
	diag_cross = Block("diag_cross", origins[1], False)
	diag_cross.line(c, "upper", NW)
	diag_cross.line(c, "left", NW)
	diag_cross.line(nw, "lower", SE)
	diag_cross.line(nw, "right", SE)
	diag_cross.mark(c, nw)
	# A diagonal T whose upper piece ends on c, so its far arm holds across a plain straight running NE.
	diag_t_far = Block("diag_t_far", origins[2], False)
	diag_t_far.pieces.append((diag_t_far.map_tile(c), "upper"))
	diag_t_far.arm(ne, NE)
	diag_t_far.line(c, "left", NW)
	diag_t_far.line(nw, "lower", SE)
	diag_t_far.mark(c, nw)
	return [diag_t, diag_cross, diag_t_far]


def bent_kinds(origins: list[Tile]) -> list[Block]:
	"""A plain straight B that a mixed tile's piece bends into (DESIGN.md Diagonal roads, step 5d), its crosswalk past the
	bend: on B bent into once, on B bent into from both ends (none), and on B also across another mixed tile's joint (the
	joint's). Each mixed tile c holds upper and an X straight, its diagonal running on across its joint NE."""
	c, ne, b, m2 = (0, 0), step((0, 0), NE), step((0, 0), NW), step((0, 0), NW, 2)

	def bent_into(block: Block) -> None:
		block.pieces.append((block.map_tile(c), "upper"))
		block.line(ne, "lower", SW)
		block.straight(c, SW, 1 + ARM_TILES)
		block.arm(step(c, SW), SW, lay=False)

	def b_arm(block: Block, toward_tiles: int) -> None:
		# The drag starts on c, whose NW edge its piece holds, so B and the tiles past it are whole.
		block.straight(c, NW, toward_tiles, after_pieces=True)
		block.arm(step(c, NW, toward_tiles - ARM_TILES), NW, lay=False)

	blocks = []
	for name in ("bent_one", "bent_zebra"):
		block = Block(name, origins[len(blocks)], False)
		bent_into(block)
		b_arm(block, 1 + ARM_TILES)
		block.crosswalk(b, SE)
		block.mark(c, ne)
		blocks.append(block)
	# B between c and m2, whose piece lower bends into B's NW edge, its own diagonal running on across its joint SW.
	two = Block("bent_two", origins[2], False)
	bent_into(two)
	two.straight(c, NW, 3, after_pieces=True)
	two.pieces.append((two.map_tile(m2), "lower"))
	two.line(step(m2, SW), "upper", NE)
	two.straight(m2, NE, 1 + ARM_TILES)
	two.arm(step(m2, NE), NE, lay=False)
	two.crosswalk(b, None)
	two.mark(c, m2)
	blocks.append(two)
	# B across m2's joint SE: m2 holds the Y straight and right, whose diagonal runs on across its NE edge.
	joint = Block("bent_joint", origins[3], False)
	bent_into(joint)
	b_arm(joint, 3 + ARM_TILES)
	joint.pieces.append((joint.map_tile(m2), "right"))
	joint.line(step(m2, NE), "left", SW)
	joint.crosswalk(b, NW)
	joint.mark(c, m2)
	blocks.append(joint)
	return blocks


def all_kinds(x: int, y: int) -> list[Block]:
	"""Nine blocks in two rows of five from (x, y), then the bent straights' four in two columns to their right."""
	origins = [(x + BLOCK // 2 + (i % 5) * BLOCK, y + BLOCK // 2 + (i // 5) * BLOCK) for i in range(9)]
	bent_origins = [(x + BLOCK // 2 + (5 + i % 2) * BLOCK, y + BLOCK // 2 + (i // 2) * BLOCK) for i in range(4)]
	return straight_kinds(origins[0:3], False, "_x") + straight_kinds(origins[3:6], True, "_y") + v_kinds(origins[6:9]) + bent_kinds(bent_origins)


def d(*args: object) -> str:
	return "peeps_diagroad " + " ".join(str(a) for a in args)


def t(*args: object) -> str:
	return "peeps_motorway try " + " ".join(str(a) for a in args)


def build_lines(block: Block, pieces_first: bool) -> list[str]:
	pieces = [d("build", *tile, *tile, piece) for tile, piece in block.pieces]
	# Arms first, so a junction straight's drag ends on road and lays whole tiles.
	drags = [drag for drag in block.straights + block.junction_straights if drag not in block.after_pieces]
	roads = [t("road", *start, *end) for start, end in drags]
	late = [t("road", *start, *end) for start, end in block.after_pieces]
	return (pieces + roads if pieces_first else roads + pieces) + late


def refusals(x: int, y: int) -> list[str]:
	"""One case a column: what a junction refuses, each followed by an info line."""
	lines = []
	r = y
	cases = [
		# Two straights and a piece: a crossroads, then a piece onto it.
		[t("road", x, r, x + 2, r), t("road", x + 1, r - 1, x + 1, r + 1), d("build", x + 1, r, x + 1, r, "upper")],
		# A straight and two pieces: a mixed tile, then a second piece onto it.
		[d("build", x + 4, r, x + 4, r, "upper"), t("road", x + 3, r, x + 5, r), d("build", x + 4, r, x + 4, r, "left")],
		# A V tile and a straight.
		[d("build", x + 8, r, x + 8, r, "upper"), d("build", x + 8, r, x + 8, r, "left"), t("road", x + 7, r, x + 9, r)],
		# A parallel pair and a straight.
		[d("build", x + 12, r, x + 12, r, "upper"), d("build", x + 12, r, x + 12, r, "lower"), t("road", x + 11, r, x + 13, r)],
		# A slope: a straight on a tile with one corner up, then a piece.
		[d("raise", x + 16, r, "n"), t("road", x + 15, r, x + 17, r), d("build", x + 16, r, x + 16, r, "upper")],
		# A one-way straight, then a piece.
		[t("oneway", x + 19, r, x + 21, r), d("build", x + 20, r, x + 20, r, "upper")],
		# A tram straight, then a piece; a piece, then a tram straight.
		[t("tram", x + 23, r, x + 25, r), d("build", x + 24, r, x + 24, r, "upper"), d("build", x + 27, r, x + 27, r, "upper"),
			t("tram", x + 26, r, x + 28, r)],
		# A drive-through stop, then a piece; a level crossing, then a piece.
		[t("road", x + 30, r, x + 32, r), t("stop", x + 31, r), d("build", x + 31, r, x + 31, r, "upper")],
		# Lights onto a lone mixed tile, which takes them, and terraforming under it.
		[d("build", x + 36, r, x + 36, r, "upper"), t("road", x + 35, r, x + 37, r), t("lights", x + 36, r), d("raise", x + 36, r, "s")],
		# A junction beside a parallel pair: the pair, then a straight onto the piece beside it.
		[d("build", x + 40, r, x + 40, r, "upper"), d("build", x + 40, r, x + 40, r, "lower"), d("build", x + 41, r, x + 41, r, "lower"),
			t("road", x + 41, r - 1, x + 41, r + 1)],
	]
	for case in cases:
		lines += case
	for col, _, _ in REFUSED_KEEPS:
		lines.append(d("info", x + col, r))
	return lines


# Each refusal case's tile column and the pieces and road bits it keeps, since every refused change leaves it as it was.
REFUSED_KEEPS = [(1, 0, 15), (4, 1, 11), (8, 5, 11), (12, 3, 15), (16, 0, 10), (20, 0, 10), (24, 0, 0), (27, 1, 9), (31, 0, 10),
	(36, 1, 11), (41, 2, 6)]


def case_lines(x: int, y: int) -> tuple[list[str], list[str], Tile]:
	"""Cases with a result to check, three rows from (x, y): owners, the asked road type and a pair beside a junction, then
	the junction shape refusals. Most junctions here are a piece upper on c and an X straight dragged from c - 2 to c + 1,
	so the tile across the joint (A) is c - 1 and holds the whole straight, since a drag's end tiles take half of it.

	Returns:
		The console lines, expect.txt's lines (an output line's start, a tab, then ok or refused and an error's words) and
		the tile the second company lays a straight across.
	"""
	lines: list[str] = []
	expect: list[str] = []
	shape = "would break a junction"

	def case(commands: list[str], prefix: str, want: str) -> None:
		lines.extend(commands)
		expect.append(f"{prefix}\t{want}")

	def try_prefix(what: str, x0: int, y0: int, x1: int | None = None, y1: int | None = None) -> str:
		return f"motorway,try,{what},{x0},{y0},{x0 if x1 is None else x1},{y0 if y1 is None else y1},"

	def junction(c: int, r: int, *extra: str) -> list[str]:
		return [d("build", c, r, c, r, "upper", *extra), t("road", c - 2, r, c + 1, r)]

	r = y
	# A company diagonal into a town street, and the town adding a straight off a company diagonal.
	case([t("townroad", x + 1, r, x + 2, r), d("build", x + 1, r, x + 1, r, "upper")], f"diagroad,build,{x + 1},{r},{x + 1},{r},upper,", "ok")
	case([d("build", x + 5, r, x + 5, r, "upper"), t("townroad", x + 5, r, x + 6, r)], try_prefix("townroad", x + 5, r, x + 6, r), "ok")
	# A straight in the piece's type, in Road onto Street pieces (Road runs on Street, so the tile stays Street), in
	# motorway, and a plain drag onto a stock half road, which adds the same bits and must cost the same.
	case([d("build", x + 9, r, x + 9, r, "upper"), t("roadcost", x + 9, r, x + 10, r)], try_prefix("roadcost", x + 9, r, x + 10, r), "ok")
	case([d("build", x + 13, r, x + 13, r, "upper", "street"), t("roadcost", x + 13, r, x + 14, r)], try_prefix("roadcost", x + 13, r, x + 14, r), "ok")
	case([f"peeps_motorway info {x + 13} {r}"], f"motorway,info,{x + 13},{r},", "type,STRT")
	case([d("build", x + 17, r, x + 17, r, "upper"), t("mwayroad", x + 17, r)], try_prefix("mwayroad", x + 17, r), "refused|motorway tool")
	case([t("road", x + 20, r, x + 21, r), t("roadcost", x + 21, r, x + 22, r)], try_prefix("roadcost", x + 21, r, x + 22, r), "ok")
	# A pair laid on the tile beside a junction.
	case(junction(x + 25, r) + [d("build", x + 25, r + 1, x + 25, r + 1, "lower"), d("build", x + 25, r + 1, x + 25, r + 1, "upper")],
		f"diagroad,build,{x + 25},{r + 1},{x + 25},{r + 1},upper,", "refused|can't cross on a tile")
	# The second company's straight goes across this piece.
	join = (x + 29, r)
	lines.append(d("build", *join, *join, "upper"))

	r = y + 5
	case(junction(x + 2, r) + [t("stop", x + 1, r)], try_prefix("stop", x + 1, r), f"refused|{shape}")
	case(junction(x + 6, r) + [t("rail", x + 5, r)], try_prefix("rail", x + 5, r), f"refused|{shape}")
	case(junction(x + 10, r) + [t("tram", x + 9, r)], try_prefix("tram", x + 9, r), f"refused|{shape}")
	case(junction(x + 14, r) + [d("raise", x + 13, r, "n")], f"diagroad,raise,{x + 13},{r},n,", "refused")
	# A third road at the joint: a piece on A that carries on none of the junction's.
	case(junction(x + 18, r) + [d("build", x + 17, r, x + 17, r, "left")], f"diagroad,build,{x + 17},{r},{x + 17},{r},left,", f"refused|{shape}")
	# Two junction tiles across an edge that is the joint of neither: a piece carrying on upper over its NW edge, then a
	# straight onto that piece.
	case(junction(x + 22, r) + [d("build", x + 22, r - 1, x + 22, r - 1, "lower"), t("road", x + 22, r - 1)], try_prefix("road", x + 22, r - 1), f"refused|{shape}")
	# A Street diagonal T converted to Road without the piece across its joint, since Road and Street draw alike.
	case([d("build", x + 26, r, x + 26, r, "upper", "street"), d("build", x + 26, r, x + 26, r, "left", "street"),
		d("build", x + 26, r - 1, x + 26, r - 1, "lower", "street"), t("convert", x + 26, r)], try_prefix("convert", x + 26, r), "ok")
	# Removing A's road stays allowed: the whole tile, the half away from the junction (with the drag's end beyond it),
	# then the half toward it.
	case(junction(x + 30, r) + [t("clear", x + 29, r)], try_prefix("clear", x + 29, r), "ok")
	case(junction(x + 34, r) + [t("roadremove", x + 32, r, x + 33, r)], try_prefix("roadremove", x + 32, r, x + 33, r), "ok")
	case(junction(x + 38, r) + [t("roadremovesouth", x + 37, r)], try_prefix("roadremovesouth", x + 37, r), "ok")
	lines.extend(d("info", x + c, r) for c in (29, 30, 33, 34, 37, 38))

	r = y + 10
	# A Road drag across a Street diagonal, as a player crosses a town's: built, each tile keeping its type, and costing
	# what the same drag across a Road diagonal costs.
	case([d("build", x + 2, r, x + 2, r, "upper", "street"), t("roadcost", x, r, x + 3, r)], try_prefix("roadcost", x, r, x + 3, r), "ok")
	case([f"peeps_motorway info {x + 2} {r}"], f"motorway,info,{x + 2},{r},", "type,STRT")
	case([f"peeps_motorway info {x + 1} {r}"], f"motorway,info,{x + 1},{r},", "type,ROAD")
	case([d("build", x + 7, r, x + 7, r, "upper"), t("roadcost", x + 5, r, x + 8, r)], try_prefix("roadcost", x + 5, r, x + 8, r), "ok")
	# Across the joint: lowering A's far corner, and on bare A a level crossing laid by road over rail, a drive-through
	# stop and a depot facing the junction. A stub drag gives the junction tile the whole straight up to bare A.
	case(junction(x + 12, r) + [d("lower", x + 11, r, "n")], f"diagroad,lower,{x + 11},{r},n,", "refused")

	def bare_across(c: int) -> list[str]:
		return [d("build", c, r, c, r, "upper"), t("stub", c, r, c + 1, r)]

	# The drag runs from the junction tile, already built, so its error is the crossing's.
	case([t("rail", x + 15, r, x + 16, r)] + bare_across(x + 16) + [t("road", x + 16, r, x + 15, r)], try_prefix("road", x + 16, r, x + 15, r), f"refused|{shape}")
	case(bare_across(x + 20) + [t("stop", x + 19, r, x + 20, r)], try_prefix("stop", x + 19, r, x + 20, r), f"refused|{shape}")
	case(bare_across(x + 24) + [t("roaddepot", x + 23, r, x + 24, r)], try_prefix("roaddepot", x + 23, r, x + 24, r), f"refused|{shape}")
	# Road onto a crossing on bare A that holds only tram, which took no road check when built.
	case([t("rail", x + 27, r, x + 28, r)] + bare_across(x + 28) + [t("tram", x + 26, r, x + 27, r)], try_prefix("tram", x + 26, r, x + 27, r), "ok")
	case([t("road", x + 28, r, x + 27, r)], try_prefix("road", x + 28, r, x + 27, r), f"refused|{shape}")
	# Lights on a lone mixed tile, the stock T it draws, and on a scene: the same with its piece carrying on over NW and a
	# straight on, since its far arm holds on the second tile out. A light on the scene's tile across the joint is refused
	# toward the junction tile, and a scene with no road on that second tile is refused.
	case(junction(x + 33, r) + [t("lights", x + 33, r)], try_prefix("lights", x + 33, r), "ok")
	case(junction(x + 37, r) + [d("build", x + 37, r - 1, x + 37, r - 1, "lower"), t("stub", x + 38, r - 1, x + 39, r - 1), t("lights", x + 36, r)],
		try_prefix("lights", x + 36, r), "refused|go on its junction tile")
	case([t("lights", x + 37, r)], try_prefix("lights", x + 37, r), "ok")
	case(junction(x + 43, r) + [d("build", x + 43, r - 1, x + 43, r - 1, "lower"), t("lights", x + 43, r)], try_prefix("lights", x + 43, r),
		"refused|second tile out")

	r = y + 15
	# Bare A takes a mixed junction's road cast, its piece carrying on over NW so the tile is no lone stock T: laying the
	# junction keeps A's trees, which draw none, no tree is planted on A after, and A's far corner raised carries the
	# cast on its slope.
	lines.append(t("tree", x + 6, r, x + 7, r))
	lines.extend(bare_across(x + 8) + [d("build", x + 8, r - 1, x + 8, r - 1, "lower")])
	lines.append(d("ends", x + 7, r))
	case([t("tree", x + 7, r)], try_prefix("tree", x + 7, r), "refused")
	case([d("raise", x + 7, r, "n")], f"diagroad,raise,{x + 7},{r},n,", "ok")
	return lines, expect, join


def changes(blocks: list[Block]) -> list[str]:
	"""On the blocks laid straights first: take up each element of a junction tile in turn and lay it again, then
	bulldoze the tile and lay both again."""
	lines = []
	for block in blocks:
		tile = block.junctions[0] if block.name.startswith(("end_on", "crossing", "diag_t", "diag_cross", "bent")) else block.junctions[1]
		pieces_here = [piece for at, piece in block.pieces if at == tile]
		covering = [(start, end) for start, end in block.junction_straights
			if min(start[0], end[0]) <= tile[0] <= max(start[0], end[0]) and min(start[1], end[1]) <= tile[1] <= max(start[1], end[1])]
		for piece in pieces_here:
			lines += [d("remove", *tile, *tile, piece), d("info", *tile), d("build", *tile, *tile, piece), d("info", *tile)]
		# A one-tile drag runs along y, so the straight goes and comes back with the whole drag over the tile.
		for start, end in covering[:1]:
			lines += [t("roadremove", *start, *end), d("info", *tile), t("road", *start, *end), d("info", *tile)]
		lines += [t("clear", *tile), d("info", *tile)]
		lines += build_lines(block, True)
		lines += info_lines(block)
	return lines


def info_lines(block: Block) -> list[str]:
	info = [d("info", *tile) for tile in block.junctions + [tile for tile, _ in block.crosswalks]]
	# The tiles round each junction tile, which its scene's casts reach, read for casts and trees.
	return info + [d("ends", jx + dx, jy + dy) for jx, jy in block.junctions for dx in (-1, 0, 1) for dy in (-1, 0, 1)]


def squirrel_tile(tile: Tile) -> str:
	return f"[{tile[0]}, {tile[1]}]"


def main() -> None:
	x, y, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
	driven = all_kinds(x, y)
	laid_after = all_kinds(x, y + 2 * BLOCK)
	build = [line for block in driven for line in build_lines(block, True)]
	build += [line for block in laid_after for line in build_lines(block, False)]
	refused_x, refused_y = x + 2, y + 4 * BLOCK + 2
	build += refusals(refused_x, refused_y)
	keeps = [f"{refused_x + col},{refused_y} {pieces},{bits}" for col, pieces, bits in REFUSED_KEEPS]
	(out / "refused.txt").write_text("\n".join(keeps) + "\n")
	cases, expect, join = case_lines(refused_x, refused_y + 5)
	build += cases
	(out / "expect.txt").write_text("\n".join(expect) + "\n")
	(out / "build_lines.txt").write_text("\n".join(build) + "\n")
	info = [line for block in driven + laid_after for line in info_lines(block)]
	(out / "info_lines.txt").write_text("\n".join(info) + "\n")
	(out / "change_lines.txt").write_text("\n".join(changes(laid_after)) + "\n")
	# The AI waits for the last arm's stop tile, then builds stops and buses. An arm's end is a half bit with no track.
	last_stop = driven[-1].arms[-1][0]
	scene = [f"READY <- {squirrel_tile(last_stop)};", "BLOCKS <- ["]
	for block in driven:
		arms = ", ".join(f"[{squirrel_tile(stop)}, {squirrel_tile(front)}]" for stop, front in block.arms)
		scene.append(f'\t{{name = "{block.name}", arms = [{arms}]}},')
	scene.append("];")
	# The second company lays a straight across the first company's piece, from two tiles NE of it, so the tile across
	# the joint gets the whole straight past a script drag's half-tile end. Buses turn back on the junction tiles.
	scene.append(f"JOIN <- [{squirrel_tile((join[0] - 2, join[1]))}, {squirrel_tile((join[0] + 1, join[1]))}];")
	joints = ", ".join(squirrel_tile(tile) for block in driven for tile in block.junctions)
	scene.append(f"JOINTS <- [{joints}];")
	# Each line's last piece and the straight its end bends into, where a stop comes and goes under a bus mid-bend.
	bends = ", ".join(f"[{squirrel_tile(straight)}, {squirrel_tile(piece)}]" for block in driven for straight, piece in block.bends)
	scene.append(f"BENDS <- [{bends}];")
	(out / "scene.nut").write_text("\n".join(scene) + "\n")
	# The pairs of blocks whose info lines must match: each laid both ways.
	pairs = [f"{a.name} {' '.join(f'{p[0]},{p[1]}' for p in a.junctions)} {' '.join(f'{p[0]},{p[1]}' for p in b.junctions)}" for a, b in zip(driven, laid_after)]
	(out / "pairs.txt").write_text("\n".join(pairs) + "\n")
	# The zebra on B past the bend, laid while its scene is unlit, so lighting that scene is refused after.
	zebras = [(block.map_tile(step((0, 0), NW)), block.junctions[0]) for block in driven if block.name == "bent_zebra"]
	# Each bent block's B and the crosswalk bits it draws: past the bend, none when bent twice, or the joint's.
	crosswalks = [f"{tile[0]},{tile[1]} {bits}" for block in driven + laid_after for tile, bits in block.crosswalks]
	(out / "crosswalks.txt").write_text("\n".join(crosswalks) + "\n")
	(out / "zebras.txt").write_text("".join(f"{b[0]},{b[1]} {m[0]},{m[1]}\n" for b, m in zebras))


if __name__ == "__main__":
	main()
