"""Writes the console lines and the MotorwayDiagShow AI's scene for motorway.sh: diagonal motorway stretches bent from
straight sides at both ends (docs/roads-diagonal-motorway.md), and the refusals round a lone diagonal motorway piece.

Block P runs upright on LEFT and RIGHT pieces with its sides a pair on one tile, block R level on UPPER and LOWER
pieces with its sides a tile row apart. Each bends from straights along X at one end and along Y at the other, and an
ordinary road loop with a stop closes each end. Raising a corner of a lone piece's bare half on each stretch is refused.

Usage: motorway_scene.py <x> <y> <out dir>. Writes build_lines.txt, info_lines.txt, scene.nut and expect.txt there:
each case's result line prefix and its wanted result, ok or refused with words of the error. joins.txt holds the map
each join case must leave.
"""

import sys
from pathlib import Path

Tile = tuple[int, int]

# The two blocks' diagonal length in tiles and their straights' length past each bend.
DIAGONAL = 6
STRAIGHT = 6
# The refusal cases' lone pieces sit this far right of the blocks, one case every CASE_ROWS rows. The second column
# holds each refusal in the other build order and the joint cases, whose straights reach 10 tiles west.
CASE_COLUMN = 27
SECOND_COLUMN = 45
THIRD_COLUMN = 56
CASE_ROWS = 4
CASE_SPAN = 100
# The stub pair cases, one every STUB_ROWS rows, the 180 degree turned ones a column further.
STUB_COLUMN = 66
STUB_ROWS = 12
# The join cases, two columns of them, one every JOIN_ROWS rows.
JOIN_COLUMN = 106
JOIN_ROWS = 16
# The console's Track numbers, which `peeps_diagroad ends` prints.
TRACK_NUMBERS = {"upper": 2, "lower": 3, "left": 4, "right": 5}
# A motorway piece tile's slope refusal, in either build order.
FLAT = "refused|diagonal motorway lies only on flat"


def motorway(a: Tile, b: Tile) -> str:
	return f"peeps_motorway {a[0]} {a[1]} {b[0]} {b[1]}"


def diagonal(a: Tile, b: Tile, track: str, kind: str = "motorway", verb: str = "build") -> str:
	return f"peeps_diagroad {verb} {a[0]} {a[1]} {b[0]} {b[1]} {track} {kind}"


def raise_(x: int, y: int) -> str:
	"""Raise the north corner of tile (@p x, @p y) one step."""
	return f"peeps_diagroad raise {x} {y} n"


def lower(x: int, y: int) -> str:
	"""Lower the north corner of tile (@p x, @p y) one step."""
	return f"peeps_diagroad lower {x} {y} n"


def prefix(line: str) -> str:
	"""The console's result line for @p line starts with its words after the command, comma separated. A motorway
	drag's line names it build, and its flow follows before the result."""
	words = line.split()
	if words[0] == "peeps_motorway" and words[1].isdigit():
		words.insert(1, "build")
	return ",".join([words[0].removeprefix("peeps_")] + words[1:]) + ","


def block_upright(x: int, y: int) -> tuple[list[str], dict[str, list[Tile]]]:
	"""Side A runs +x on row y, bends south on RIGHT and LEFT pieces and runs +y down a column. Side B comes back up
	the next column west and along row y + 1. Both straights end at the same column, so the sides pair on each
	diagonal tile. Side A is dragged as one road, each drag from the last tile of the one before, side B each drag
	from the tile after."""
	n = DIAGONAL
	a_end = (x + 7 + n, y + n)
	b_column = x + 6 + n
	lines = [
		motorway((x, y), (x + 6, y)),
		diagonal((x + 6, y), a_end, "left"),
		motorway(a_end, (a_end[0], y + n + STRAIGHT)),
		motorway((b_column, y + n + STRAIGHT), (b_column, y + n + 1)),
		diagonal((b_column, y + n), (x + 7, y + 1), "right"),
		motorway((x + 6, y + 1), (x, y + 1)),
	]
	far = y + n + STRAIGHT
	tiles = {
		"west": [(x, y), (x, y + 1)],
		"far": [(a_end[0], far), (b_column, far)],
		"verge": [(x + 9, y + 2)],
	}
	return lines, tiles


def block_level(x: int, y: int) -> tuple[list[str], dict[str, list[Tile]]]:
	"""Side A runs +x on row y, bends west on UPPER and LOWER pieces and runs -y up a column. Side B comes back down
	the next column east and along row y + 1. B reaches a tile further at both bends, so the sides run a
	tile row apart. Side A is dragged as one road, as the upright block's."""
	n = DIAGONAL
	a_end = (x + 7 + n, y - n)
	b_start = (x + 8 + n, y + 1 - n)
	lines = [
		motorway((x, y), (x + 6, y)),
		diagonal((x + 6, y), a_end, "lower"),
		motorway(a_end, (a_end[0], y - n - STRAIGHT)),
		motorway((b_start[0], y - n - STRAIGHT), (b_start[0], y - n)),
		diagonal(b_start, (x + 8, y + 1), "upper"),
		motorway((x + 7, y + 1), (x, y + 1)),
	]
	far = y - n - STRAIGHT
	tiles = {
		"west": [(x, y), (x, y + 1)],
		"far": [(a_end[0], far), (b_start[0], far)],
		"verge": [(x + 9, y - 3)],
	}
	return lines, tiles


def refusals(x: int, y: int) -> tuple[list[str], list[str], list[Tile], Tile]:
	"""Each case lays a lone RIGHT piece at its tile, whose north east neighbour holds what the piece would meet, its
	south east one a tram stub. The first column builds the piece first, but for its last six rows, which lay a piece
	between two straights in each order and a sloped joint straight before and after the piece, the second the other
	thing first, then the joints: a straight ending at the piece, with a gantry, a bridge head or a ramp on it or 2
	tiles back. Returns the lines, the expect rows, the hills the AI raises under the tunnel cases' neighbours and the
	open pair's tile."""
	lines: list[str] = []
	expect: list[str] = []
	hills: list[Tile] = []
	rows = iter(range(y, y + CASE_SPAN, CASE_ROWS))

	def case(line: str, want: str) -> None:
		lines.append(line)
		expect.append(f"{prefix(line)}\t{want}")

	def piece(z: Tile, want: str = "ok", track: str = "right") -> None:
		case(diagonal(z, z, track), want)

	def try_(what: str, *coords: int, want: str) -> None:
		case(f"peeps_motorway try {what} " + " ".join(str(c) for c in coords), want)

	cx = x + CASE_COLUMN
	# Ordinary road dragged onto the diagonal tile, and up to its edge before or after the piece.
	zy = next(rows)
	piece((cx, zy))
	try_("road", cx, zy - 2, cx, zy, want="refused|no ramps or slips")
	zy = next(rows)
	case(diagonal((cx, zy + 1), (cx, zy + 1), "left", "road"), "ok")
	piece((cx, zy), "refused|no ramps or slips")
	zy = next(rows)
	piece((cx, zy))
	case(diagonal((cx, zy + 1), (cx, zy + 1), "left", "road"), "refused|no ramps or slips")
	# A motorway side dragged across the diagonal tile. One ending at a lone piece's bare half waits for the other side.
	zy = next(rows)
	piece((cx, zy))
	case(motorway((cx - 2, zy), (cx + 2, zy)), "refused|no merges or splits")
	zy = next(rows)
	piece((cx, zy))
	case(motorway((cx, zy - 3), (cx, zy - 1)), "ok")
	# A straight road through the tile, a piece at a right angle, ordinary road sharing the tile.
	zy = next(rows)
	try_("road", cx - 2, zy, cx + 2, zy, want="ok")
	piece((cx, zy), "refused|no junctions")
	zy = next(rows)
	piece((cx, zy))
	piece((cx, zy), "refused|turns only into a straight", "upper")
	zy = next(rows)
	case(diagonal((cx, zy), (cx, zy), "left", "road"), "ok")
	piece((cx, zy), "refused|only with its other side")
	# Gantries, stops and depots on the tile or at its edge.
	zy = next(rows)
	piece((cx, zy))
	try_("waypoint", cx, zy, want="refused|gantry stands only")
	zy = next(rows)
	piece((cx, zy))
	try_("stop", cx, zy, want="refused|no stop meets")
	zy = next(rows)
	try_("stop", cx - 1, zy, cx - 2, zy, want="ok")
	piece((cx, zy), "refused|no stop meets")
	zy = next(rows)
	piece((cx, zy))
	try_("roaddepot", cx - 1, zy, cx, zy, want="refused|no depot opens")
	zy = next(rows)
	try_("roaddepot", cx - 1, zy, cx, zy, want="ok")
	piece((cx, zy), "refused|no depot opens")
	# Bridges and tunnels whose heads would meet the piece.
	zy = next(rows)
	piece((cx, zy))
	case(f"peeps_motorway bridge {cx - 4} {zy} {cx - 1} {zy}", "refused|before a bridge")
	try_("roadbridge", cx - 4, zy, cx - 1, zy, want="refused|before a bridge")
	zy = next(rows)
	hills.append((cx - 6, zy))
	piece((cx, zy))
	case(f"peeps_motorway tunnel {cx - 1} {zy}", "refused|before a tunnel")
	try_("tunnel", cx - 1, zy, want="refused|before a tunnel")
	# Rail and tram across it, the one-way button, and a click whose half points against the straight it meets, which
	# takes the straight's way.
	zy = next(rows)
	piece((cx, zy))
	try_("rail", cx, zy, want="refused|railways only by bridge")
	try_("tram", cx, zy - 2, cx, zy, want="refused|no tram tracks")
	case(diagonal((cx, zy), (cx, zy), "right", verb="oneway"), "refused|keep their own one-way")
	zy = next(rows)
	case(motorway((cx - 1, zy), (cx - 4, zy)), "ok")
	piece((cx, zy))
	# A run of one piece from straight to straight, in each build order: it has room for one joint only.
	short = "refused|needs at least two pieces"
	zy = next(rows)
	case(motorway((cx - 3, zy), (cx - 1, zy)), "ok")
	case(motorway((cx, zy + 1), (cx, zy + 2)), "ok")
	piece((cx, zy), short)
	zy = next(rows)
	case(motorway((cx - 3, zy), (cx - 1, zy)), "ok")
	piece((cx, zy))
	case(motorway((cx, zy + 1), (cx, zy + 2)), short)
	zy = next(rows)
	case(motorway((cx, zy + 1), (cx, zy + 2)), "ok")
	piece((cx, zy))
	case(motorway((cx - 3, zy), (cx - 1, zy)), short)
	# A joint straight lies flat: an incline under the straight's end, before or after the piece, and a corner lowered
	# under a flat joint straight, refused even though a levelled foundation keeps the straight at its height.
	sloped = "refused|bends into a diagonal only on flat land"
	zy = next(rows)
	case(raise_(cx - 1, zy), "ok")
	case(raise_(cx - 1, zy + 1), "ok")
	case(motorway((cx - 4, zy), (cx - 1, zy)), "ok")
	piece((cx, zy), sloped)
	zy = next(rows)
	piece((cx, zy))
	case(raise_(cx - 1, zy), "ok")
	case(raise_(cx - 1, zy + 1), "ok")
	case(motorway((cx - 4, zy), (cx - 1, zy)), sloped)
	zy = next(rows)
	case(motorway((cx - 4, zy), (cx - 1, zy)), "ok")
	piece((cx, zy))
	case(lower(cx - 1, zy), "refused")
	# A motorway piece tile lies flat: its bare half's corner raised before the piece, or lowered after it.
	zy = next(rows)
	case(raise_(cx + 1, zy), "ok")
	piece((cx, zy), FLAT)
	zy = next(rows)
	piece((cx, zy))
	case(lower(cx + 1, zy), FLAT)

	cx = x + SECOND_COLUMN
	rows = iter(range(y, y + CASE_SPAN, CASE_ROWS))
	zy = next(rows)
	case(motorway((cx - 2, zy), (cx + 2, zy)), "ok")
	piece((cx, zy), "refused|no junctions")
	zy = next(rows)
	piece((cx, zy))
	try_("tramdepot", cx - 1, zy, cx, zy, want="refused|no depot opens")
	zy = next(rows)
	try_("tramdepot", cx - 1, zy, cx, zy, want="ok")
	piece((cx, zy), "refused|no depot opens")
	zy = next(rows)
	piece((cx, zy))
	try_("tramrun", cx - 1, zy, cx - 2, zy, want="refused|no stop meets")
	zy = next(rows)
	try_("tram", cx - 3, zy, cx - 1, zy, want="ok")
	try_("tramrun", cx - 1, zy, cx - 2, zy, want="ok")
	piece((cx, zy), "refused|no stop meets")
	zy = next(rows)
	try_("roadbridge", cx - 4, zy, cx - 1, zy, want="ok")
	piece((cx, zy), "refused|before a bridge")
	zy = next(rows)
	hills.append((cx - 6, zy))
	try_("tunnel", cx - 1, zy, want="ok")
	piece((cx, zy), "refused|before a tunnel")
	zy = next(rows)
	try_("road", cx - 3, zy, cx - 1, zy, want="ok")
	try_("rail", cx - 1, zy, want="ok")
	piece((cx, zy), "refused|railways only by bridge")
	zy = next(rows)
	piece((cx, zy))
	try_("tram", cx, zy + 1, want="refused|no tram tracks")
	zy = next(rows)
	try_("tram", cx, zy + 1, want="ok")
	piece((cx, zy), "refused|no tram tracks")
	zy = next(rows)
	piece((cx, zy))
	case(motorway((cx - 1, zy), (cx - 4, zy)), "refused|run against the motorway")
	# Joints: the straight's end is the bend's tile, so gantries, ramps and heads keep off it and 2 tiles back. The
	# straights flow south west, so their ramps leave by the north west shoulder. A ramp on the joint tile itself needs
	# straight motorway either side, so only the piece-first order meets it.
	zy = next(rows)
	case(motorway((cx - 6, zy), (cx - 1, zy)), "ok")
	piece((cx, zy))
	try_("waypoint", cx - 1, zy, want="refused|gantry stands only")
	zy = next(rows)
	case(motorway((cx - 6, zy), (cx - 1, zy)), "ok")
	try_("waypoint", cx - 1, zy, want="ok")
	piece((cx, zy), "refused|gantry stands only")
	zy = next(rows)
	case(motorway((cx - 2, zy), (cx - 1, zy)), "ok")
	piece((cx, zy))
	case(f"peeps_motorway bridge {cx - 6} {zy} {cx - 3} {zy}", "refused|too close to a motorway bridge head")
	zy = next(rows)
	case(f"peeps_motorway bridge {cx - 6} {zy} {cx - 3} {zy}", "ok")
	case(motorway((cx - 2, zy), (cx - 1, zy)), "ok")
	piece((cx, zy), "refused|too close to a motorway bridge head")
	zy = next(rows)
	case(motorway((cx - 6, zy), (cx - 1, zy)), "ok")
	piece((cx, zy))
	try_("road", cx - 1, zy - 2, cx - 1, zy, want="refused|no ramps or slips")
	try_("road", cx - 2, zy - 2, cx - 2, zy, want="refused|too close to another ramp")
	try_("road", cx - 3, zy - 2, cx - 3, zy, want="refused|too close to another ramp")
	zy = next(rows)
	case(motorway((cx - 6, zy), (cx - 1, zy)), "ok")
	try_("road", cx - 2, zy - 2, cx - 2, zy, want="ok")
	piece((cx, zy), "refused|too close to another ramp")
	zy = next(rows)
	case(motorway((cx - 6, zy), (cx - 1, zy)), "ok")
	try_("road", cx - 3, zy - 2, cx - 3, zy, want="ok")
	piece((cx, zy), "refused|too close to another ramp")
	# A gantry and a drive-through stop on a straight ending at a run's bare halves, on the corner it crosses, are not
	# refused.
	next(rows)
	zy = next(rows)
	case(diagonal((cx, zy), (cx + 2, zy - 2), "upper"), "ok")
	case(motorway((cx, zy - 5), (cx, zy - 2)), "ok")
	try_("waypoint", cx, zy - 2, want="ok")
	next(rows)
	zy = next(rows)
	case(diagonal((cx, zy), (cx + 2, zy - 2), "upper", "road"), "ok")
	try_("road", cx, zy - 4, cx, zy - 2, want="ok")
	try_("stop", cx, zy - 2, want="ok")
	# A drag that ends beside a piece is refused whole, never built up to the tile before it.
	zy = next(rows)
	piece((cx, zy))
	try_("road", cx - 5, zy, cx - 1, zy, want="refused|no ramps or slips")
	try_("tram", cx - 5, zy + 1, cx - 1, zy + 1, want="ok")
	try_("roadremove", cx - 5, zy, cx - 2, zy, want="refused")
	# A tram drag keeps its end tile's half toward the piece, which it cannot join, so it never meets it.
	zy = next(rows)
	piece((cx, zy))
	try_("tram", cx - 5, zy, cx - 1, zy, want="ok")
	# Side B ends where its traffic arrives, on a pair tile beside side A, which runs on: no cap and no turn there,
	# since no vehicle turns across a motorway's median (pair_tile, read by motorway.sh). The last free row.
	zy = next(rows)
	case(diagonal((cx, zy), (cx + 2, zy + 2), "right"), "ok")
	case(diagonal((cx + 1, zy + 2), (cx, zy + 1), "right"), "ok")
	return lines, expect, hills, (cx, zy + 1)


def third_sides(x: int, y: int, bend: Tile) -> tuple[list[str], list[str]]:
	"""A pair of runs, side A forward on RIGHT pieces and side B back beside it, with a lone piece on A's other side, in
	each build order. The last of the three is refused, since a piece would run with a carriageway on both sides. A run
	laid last stops at that piece and keeps the pieces before it, so the piece alone is laid again and refused. Then a
	lone piece on the other track of the upright block's first bend tile @p bend, beside the bend's piece on the side
	away from that piece's bend partner. The partner's side is the right one for the pair's traffic, so the pair tile's
	driver's side refuses the lone piece, either way it is laid. Returns the lines and the expect rows."""
	lines: list[str] = []
	expect: list[str] = []
	third = "refused|has two sides"

	def case(line: str, want: str) -> None:
		lines.append(line)
		expect.append(f"{prefix(line.removesuffix(' back'))}\t{want}")

	cx = x + THIRD_COLUMN
	for row, order in enumerate(((0, 1, 2), (0, 2, 1), (2, 1, 0))):
		zy = y + 4 + 8 * row
		runs = [diagonal((cx, zy), (cx + 3, zy + 3), "right"), diagonal((cx + 3, zy + 4), (cx, zy + 1), "right"),
			diagonal((cx + 2, zy + 1), (cx + 2, zy + 1), "right")]
		# The first piece of each run with the lone piece on one side and the other run on the other.
		stops = [diagonal((cx + 1, zy + 1), (cx + 1, zy + 1), "right"),
			diagonal((cx + 1, zy + 2), (cx + 1, zy + 2), "right") + " back"]
		for index, run in enumerate(order):
			last = index == 2
			case(runs[run], third if last and run == 2 else "ok")
			if last and run != 2:
				case(stops[run], third)
	case(diagonal(bend, bend, "left"), "refused|would run against the motorway")
	return lines, expect


def bends_apart(x: int, y: int) -> tuple[list[str], list[str]]:
	"""A pair tile whose RIGHT piece bends out of a straight across its south east edge and whose LEFT piece bends out
	of one across its north west edge, so the sides part both ways. The last of them is refused, a piece in the first
	order and a straight in the second, then the same across a tile corner. Returns the lines and the expect rows."""
	lines: list[str] = []
	expect: list[str] = []
	apart = "refused|bend apart both ways"
	cx = x + THIRD_COLUMN + 1
	for row in range(2):
		zy = y + 36 + 12 * row
		south_east = motorway((cx, zy + 3), (cx, zy + 1))
		north_west = motorway((cx, zy - 3), (cx, zy - 1))
		right = diagonal((cx, zy), (cx, zy), "right")
		left = diagonal((cx, zy), (cx, zy), "left")
		steps = [(south_east, "ok"), (right + " back", "ok"), (north_west, "ok"), (left, apart)] if row == 0 else [
			(south_east, "ok"), (right + " back", "ok"), (left, "ok"), (north_west, apart)]
		for line, want in steps:
			lines.append(line)
			expect.append(f"{prefix(line.removesuffix(' back'))}\t{want}")
	# The same across a tile corner: an UPPER piece out of a straight across its north east edge, the LOWER piece on
	# the facing tile out of one across its south west edge, each open end against the other's straight.
	tx, ty = cx + 1, y + 60
	for line, want in ((motorway((tx - 1, ty), (tx - 3, ty)), "ok"), (diagonal((tx, ty), (tx, ty), "upper"), "ok"),
			(motorway((tx + 2, ty - 1), (tx, ty - 1)), "ok"), (diagonal((tx - 1, ty - 1), (tx - 1, ty - 1), "lower"), apart)):
		lines.append(line)
		expect.append(f"{prefix(line)}\t{want}")
	return lines, expect


def stub_pairs(x: int, y: int) -> tuple[list[str], list[str], list[str]]:
	"""Bend partners laid a piece at a time, at each end of the upright block's shape and that shape turned 180 degrees:
	the two pieces beside the straights alone, two stubs, then one side's next piece, which makes its first a bend
	beside the other's stub. After each the two partners must draw as a pair. Returns the lines, the expect rows and
	the stub rows, each an `ends` line's prefix and the track whose cut must be a pair variant."""
	lines: list[str] = []
	expect: list[str] = []
	stubs: list[str] = []
	n = 3
	for turned in (False, True):
		sign = -1 if turned else 1
		track = "left" if turned else "right"
		for far in (False, True):
			for grown in (False, True):
				ox, oy = x + STUB_COLUMN + (24 if turned else 0), y + 4 + STUB_ROWS * (2 * far + grown) + (8 if turned else 0)

				def at(dx: int, dy: int) -> Tile:
					return ox + sign * dx, oy + sign * dy

				def piece(tile: Tile, back: bool) -> str:
					# A single tile's drag runs one way on the map, so the turned shape's pieces each run the other.
					return diagonal(tile, tile, track) + (" back" if back != turned else "")

				if far:
					a_x, b_x = 7 + n, 6 + n
					steps = [motorway(at(a_x, n + 1), at(a_x, n + STRAIGHT)), motorway(at(b_x, n + STRAIGHT), at(b_x, n + 1)),
						piece(at(a_x, n), False), piece(at(b_x, n), True)] + ([piece(at(b_x - 1, n - 1), True)] if grown else [])
					partners = [at(a_x, n), at(b_x, n)]
				else:
					steps = [motorway(at(0, 0), at(6, 0)), motorway(at(6, 1), at(0, 1)), piece(at(7, 0), False),
						piece(at(7, 1), True)] + ([piece(at(8, 1), False)] if grown else [])
					partners = [at(7, 0), at(7, 1)]
				for line in steps:
					lines.append(line)
					expect.append(f"{prefix(line.removesuffix(' back'))}\tok")
				for tile in partners:
					lines.append(f"peeps_diagroad ends {tile[0]} {tile[1]}")
					stubs.append(f"diagroad,ends,{tile[0]},{tile[1]},\t{TRACK_NUMBERS[track]}")
	return lines, expect, stubs


def joins(x: int, y: int) -> tuple[list[str], list[str], list[str]]:
	"""One side dragged in two steps, the second from the last tile of the first or onto its first tile
	(docs/roads-diagonal-motorway-joins.md). Each order comes twice: the second drag runs on along the
	first, which stays, or turns off it, and takes its end tile over. Then the drags that stay refused: one that turns
	back, one begun inside a straight, one against the flow, and one off an end ordinary road meets. Returns the
	lines, the expect rows and the join rows, each an info line's prefix and the words it must hold."""
	lines: list[str] = []
	expect: list[str] = []
	rows: list[str] = []
	origins = ((x + JOIN_COLUMN + 22 * (n % 2), y + 6 + JOIN_ROWS * (n // 2)) for n in range(12))

	def case(line: str, want: str = "ok") -> None:
		lines.append(line)
		expect.append(f"{prefix(line)}\t{want}")

	def pieces(tile: Tile, want: str) -> None:
		lines.append(f"peeps_diagroad info {tile[0]} {tile[1]}")
		rows.append(f"diagroad,info,{tile[0]},{tile[1]},\t{want}")

	def straight(tile: Tile, flow: int) -> None:
		lines.append(f"peeps_motorway info {tile[0]} {tile[1]}")
		rows.append(f"motorway,info,{tile[0]},{tile[1]},\tkind,straight,flow,{flow},")

	junction = "refused|no junctions"
	against = "refused|run against the motorway"
	# A straight flowing south east, then a diagonal from its last tile: on along it, then turning off it.
	ox, oy = next(origins)
	case(motorway((ox, oy), (ox, oy + 5)))
	case(diagonal((ox, oy + 5), (ox - 2, oy + 8), "lower"))
	straight((ox, oy + 5), 1)
	pieces((ox, oy + 6), "pieces,1,bits,9,")
	pieces((ox - 2, oy + 8), "pieces,1,bits,9,")
	ox, oy = next(origins)
	case(motorway((ox, oy), (ox, oy + 5)))
	case(diagonal((ox, oy + 5), (ox - 2, oy + 6), "upper"))
	straight((ox, oy + 4), 1)
	pieces((ox, oy + 5), "pieces,1,bits,9,")
	pieces((ox - 2, oy + 6), "pieces,2,bits,6,")
	# A diagonal, then a straight from its last piece.
	ox, oy = next(origins)
	case(diagonal((ox, oy), (ox + 3, oy + 3), "right"))
	case(motorway((ox + 3, oy + 3), (ox + 3, oy + 8)))
	pieces((ox + 3, oy + 3), "pieces,8,bits,12,")
	straight((ox + 3, oy + 4), 1)
	ox, oy = next(origins)
	case(diagonal((ox, oy), (ox + 3, oy + 3), "right"))
	case(motorway((ox + 3, oy + 3), (ox + 8, oy + 3)))
	pieces((ox + 3, oy + 3), "pieces,0,bits,10,")
	straight((ox + 3, oy + 3), 2)
	pieces((ox + 2, oy + 3), "pieces,4,bits,3,")
	# A straight flowing north west, then a diagonal ending on its first tile.
	ox, oy = next(origins)
	case(motorway((ox, oy + 5), (ox, oy)))
	case(diagonal((ox + 2, oy + 8), (ox, oy + 5), "left"))
	straight((ox, oy + 5), 3)
	pieces((ox, oy + 6), "pieces,4,bits,3,")
	ox, oy = next(origins)
	case(motorway((ox, oy + 5), (ox, oy)))
	case(diagonal((ox + 2, oy + 7), (ox, oy + 5), "left"))
	straight((ox, oy + 4), 3)
	pieces((ox, oy + 5), "pieces,4,bits,3,")
	# A diagonal, then a straight ending on its first piece.
	ox, oy = next(origins)
	case(diagonal((ox, oy), (ox + 3, oy + 3), "right"))
	case(motorway((ox - 5, oy), (ox, oy)))
	pieces((ox, oy), "pieces,8,bits,12,")
	straight((ox - 1, oy), 2)
	ox, oy = next(origins)
	case(diagonal((ox, oy), (ox + 3, oy + 3), "right"))
	case(motorway((ox, oy - 5), (ox, oy)))
	pieces((ox, oy), "pieces,0,bits,5,")
	straight((ox, oy), 1)
	# A one-tile click on a straight's last tile takes it over.
	ox, oy = next(origins)
	case(motorway((ox, oy), (ox, oy + 5)))
	case(diagonal((ox, oy + 5), (ox, oy + 5), "upper"))
	pieces((ox, oy + 5), "pieces,1,bits,9,")
	# A click on the piece's other half takes it over the same way, since the straight leaves it one way to run.
	half_line = diagonal((ox + 10, oy + 5), (ox + 10, oy + 5), "upper")
	case(motorway((ox + 10, oy), (ox + 10, oy + 5)))
	lines.append(f"{half_line} back")
	expect.append(f"{prefix(half_line)}\tok")
	pieces((ox + 10, oy + 5), "pieces,1,bits,9,")
	# Refused: a drag turning back on the straight, and two begun inside it.
	ox, oy = next(origins)
	case(motorway((ox, oy), (ox, oy + 8)))
	case(diagonal((ox, oy + 8), (ox - 2, oy + 6), "left"), junction)
	case(diagonal((ox, oy + 4), (ox - 2, oy + 7), "lower"), junction)
	case(diagonal((ox, oy + 4), (ox - 2, oy + 5), "upper"), junction)
	straight((ox, oy + 8), 1)
	straight((ox, oy + 4), 1)
	# Refused: a drag out of the tile the straight's traffic comes in by.
	ox, oy = next(origins)
	case(motorway((ox, oy + 5), (ox, oy)))
	case(diagonal((ox, oy + 5), (ox - 2, oy + 8), "lower"), against)
	case(diagonal((ox, oy + 5), (ox - 2, oy + 6), "upper"), against)
	straight((ox, oy + 5), 3)
	# Refused: a drag turning off an end ordinary road meets, which would cut that road off.
	ox, oy = next(origins)
	case(motorway((ox, oy), (ox, oy + 5)))
	case(f"peeps_motorway try road {ox} {oy + 6} {ox} {oy + 8}")
	case(diagonal((ox, oy + 5), (ox - 2, oy + 6), "upper"), junction)
	straight((ox, oy + 5), 1)
	# Refused whole: a drag turning off an end whose next piece has ordinary road in its way, so the end stays a straight.
	case(motorway((ox + 10, oy), (ox + 10, oy + 5)))
	case(f"peeps_motorway try road {ox + 9} {oy + 5} {ox + 9} {oy + 7}")
	case(diagonal((ox + 10, oy + 5), (ox + 8, oy + 6), "upper"), "refused")
	straight((ox + 10, oy + 5), 1)
	return lines, expect, rows


def scene(x: int, y: int) -> tuple[list[str], list[str], str, list[str], list[str], list[str]]:
	up_lines, up = block_upright(x + 4, y + 4)
	level_lines, level = block_level(x + 4, y + 52)
	case_lines, expect, hills, pair_tile = refusals(x, y)
	third_lines, third_expect = third_sides(x, y, (x + 4 + 7, y + 4))
	apart_lines, apart_expect = bends_apart(x, y)
	stub_lines, stub_expect, stubs = stub_pairs(x, y)
	join_lines, join_expect, join_rows = joins(x, y)
	third_lines += apart_lines + stub_lines + join_lines
	third_expect += apart_expect + stub_expect + join_expect
	lines = up_lines + level_lines
	expect = [f"{prefix(line)}\tok" for line in lines] + expect + third_expect
	case_lines += third_lines
	# A corner raised on a lone piece's bare half, the outer verge of each stretch, is refused.
	verge_lines = [f"peeps_diagroad raise {up['verge'][0][0]} {up['verge'][0][1]} w",
			f"peeps_diagroad raise {level['verge'][0][0]} {level['verge'][0][1]} n"]
	expect += [f"{prefix(line)}\t{FLAT}" for line in verge_lines]
	info = [f"peeps_diagroad info {t[0]} {t[1]}" for t in (*up["verge"], *level["verge"])]
	info.append(f"peeps_diagroad ends {pair_tile[0]} {pair_tile[1]}")

	def nut_tiles(name: str, tiles: list[Tile]) -> str:
		return f"{name} <- [" + ", ".join(f"[{t[0]}, {t[1]}]" for t in tiles) + "];"

	nut = "\n".join([
		f"AREA <- [{x}, {y}, {x + JOIN_COLUMN + 32}, {y + CASE_SPAN + 4}];",
		nut_tiles("HILLS", hills),
		nut_tiles("UP_WEST", up["west"]), nut_tiles("UP_FAR", up["far"]),
		nut_tiles("LEVEL_WEST", level["west"]), nut_tiles("LEVEL_FAR", level["far"]),
	]) + "\n"
	return lines + verge_lines + case_lines, info, nut, expect, stubs, join_rows


def main() -> None:
	x, y, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
	lines, info, nut, expect, stubs, join_rows = scene(x, y)
	out.mkdir(parents=True, exist_ok=True)
	(out / "build_lines.txt").write_text("\n".join(lines) + "\n")
	(out / "info_lines.txt").write_text("\n".join(info) + "\n")
	(out / "scene.nut").write_text(nut)
	(out / "expect.txt").write_text("\n".join(expect) + "\n")
	(out / "stubs.txt").write_text("\n".join(stubs) + "\n")
	(out / "joins.txt").write_text("\n".join(join_rows) + "\n")


if __name__ == "__main__":
	main()
