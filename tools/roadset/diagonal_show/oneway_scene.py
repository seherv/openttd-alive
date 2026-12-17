"""Writes the console lines and the JunctionShow AI's scene for oneway.sh: a one-way loop of lone diagonal pieces
(docs/roads-diagonal-oneway.md), four sides turning at four V tiles, with a straight side road ending on each side at
a junction, and the cases a one-way run refuses or keeps. A stock one-way straight and a pair lie beside it.

The loop is a town's, laid in Street as a town lays it, so its side roads join it and its tiles keep their way. One
side's road is a diagonal branch off a T, which stays two-way.

Usage: oneway_scene.py <x> <y> <out dir>. Writes build_lines.txt, info_lines.txt, scene.nut, expect.txt, ways.txt and
piece_ways.txt there: each case's result line and wanted result, each tile's wanted way as `x,y way`, and each loop
piece's as `x,y,piece way`. The T's branch has way 0, then its far edge and the run's entry and exit edge in the flow.
"""

import itertools
import sys
from pathlib import Path

NE, SE, SW, NW = range(4)
OFF = {NE: (-1, 0), SE: (0, 1), SW: (1, 0), NW: (0, -1)}
PIECE_EDGES = {"upper": (NE, NW), "lower": (SE, SW), "left": (SW, NW), "right": (NE, SE)}
OPPOSITE = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
HORIZONTAL = ("upper", "lower")
# Trackdirs 0 to 5 run each piece from its first edge here to its second: UPPER_E from NW to NE, LEFT_S from NW to SW.
TRACKDIR_FROM = {"upper": NW, "lower": SW, "left": NW, "right": NE}
SIDE_TILES = 9
ARM_TILES = 5
DRD_SOUTHBOUND, DRD_NORTHBOUND = 1, 2

Tile = tuple[int, int]
# A tile, its piece and the edge the loop's flow enters it by.
Element = tuple[Tile, str, int]


def step(tile: Tile, edge: int, n: int = 1) -> Tile:
	return (tile[0] + n * OFF[edge][0], tile[1] + n * OFF[edge][1])


def other_edge(piece: str, edge: int) -> int:
	return next(e for e in PIECE_EDGES[piece] if e != edge)


def way_of(piece: str, entry: int) -> int:
	"""The way a piece entered by @p entry is set to so only that way drives: DRD_NORTHBOUND leaves trackdirs 0 to 5."""
	return DRD_NORTHBOUND if TRACKDIR_FROM[piece] == entry else DRD_SOUTHBOUND


# Where each edge lies on screen from the tile's middle, x right and y down, as a run leaves by it.
SCREEN = {NE: (2, -1), SE: (2, 1), SW: (-2, 1), NW: (-2, -1)}


def flow_from(piece: str, entry: int) -> tuple[int, int]:
	"""The screen way a line runs on from @p piece entered by @p entry: the sum of two pieces' exits."""
	exit_edge = other_edge(piece, entry)
	next_exit = other_edge(OPPOSITE[piece], exit_edge ^ 2)
	return (SCREEN[exit_edge][0] + SCREEN[next_exit][0], SCREEN[exit_edge][1] + SCREEN[next_exit][1])


class Loop:
	"""A one-way loop traced in its flow: four sides, each a line of pieces, turning clockwise on screen at four V tiles.
	Each side's drag runs from the corner before it, on that V tile's piece of its line, to the corner after it."""

	def __init__(self, start: Tile) -> None:
		for lengths in itertools.product(range(SIDE_TILES, SIDE_TILES + 4), repeat=4):
			traced = self.trace(start, lengths)
			if traced is not None:
				sides, turns = traced
				break
		else:
			raise SystemExit("no side lengths close the loop")
		self.corners = [tile for tile, _, _ in turns]
		self.flow = [element for side, turn in zip(sides, turns) for element in [*side, turn]]
		self.drags = [[turns[k - 1], *sides[k]] for k in range(4)]
		self.sides = sides
		self.turns = turns

	def trace(self, start: Tile, lengths: tuple[int, ...]) -> tuple[list[list[Element]], list[Element]] | None:
		"""The sides and corner turns of a loop whose sides hold @p lengths pieces, None unless each corner turns
		clockwise and the loop closes."""
		tile, piece, entry = start, "lower", SW
		sides: list[list[Element]] = []
		turns: list[Element] = []
		for length in lengths:
			side = []
			for n in range(length):
				side.append((tile, piece, entry))
				joint = other_edge(piece, entry)
				if n < length - 1:
					tile, piece, entry = step(tile, joint), OPPOSITE[piece], joint ^ 2
			turn = next(p for p in PIECE_EDGES if (p in HORIZONTAL) != (piece in HORIZONTAL) and joint in PIECE_EDGES[p])
			flow_in, flow_out = self.flow_into(piece, entry), flow_from(turn, joint)
			if flow_in[0] * flow_out[1] - flow_in[1] * flow_out[0] <= 0:
				return None
			sides.append(side)
			turns.append((tile, turn, joint))
			exit_edge = other_edge(turn, joint)
			tile, piece, entry = step(tile, exit_edge), OPPOSITE[turn], exit_edge ^ 2
		return (sides, turns) if (tile, piece, entry) == (start, "lower", SW) else None

	@staticmethod
	def flow_into(piece: str, entry: int) -> tuple[int, int]:
		"""The screen way a line runs as it reaches @p piece by @p entry: the previous piece's exit and this one's."""
		exit_edge = other_edge(piece, entry)
		return (SCREEN[entry ^ 2][0] + SCREEN[exit_edge][0], SCREEN[entry ^ 2][1] + SCREEN[exit_edge][1])


def screen_distance(tile: Tile, middle: tuple[float, float]) -> float:
	"""How far @p tile lies from @p middle on screen, where x runs 2 (y - x) and y runs x + y at half the scale."""
	dx, dy = tile[0] - middle[0], tile[1] - middle[1]
	return (2 * (dy - dx)) ** 2 + (2 * (dx + dy)) ** 2


def d(*args: object) -> str:
	return "peeps_diagroad " + " ".join(str(a) for a in args)


def t(*args: object) -> str:
	return "peeps_motorway try " + " ".join(str(a) for a in args)


def branch_piece(piece: str, joint: int) -> str:
	"""The piece at a right angle to @p piece that shares its edge @p joint, a T's branch."""
	return next(p for p in PIECE_EDGES if (p in HORIZONTAL) != (piece in HORIZONTAL) and joint in PIECE_EDGES[p])


def scene(x: int, y: int) -> tuple[list[str], list[str], str, list[str], list[str], list[str]]:
	"""The loop at (x, y), its side roads, and the case rows below it."""
	loop = Loop((x, y))
	lines = [d("build", *tile, *tile, piece, "street") for tile, piece, _ in loop.flow]
	tiles = list(dict.fromkeys(tile for tile, _, _ in loop.flow))
	middle = (sum(p[0] for p in tiles) / len(tiles), sum(p[1] for p in tiles) / len(tiles))
	# One-way drags in the flow, a side at a time from corner to corner: a V tile toggles only from its upper or lower
	# piece. A junction tile takes no toggle, so the side roads join after.
	for drag in loop.drags:
		(first, piece, _), (last, _, _) = drag[0], drag[-1]
		lines.append(d("oneway", *first, *last, piece, "street"))
	arms: list[tuple[Tile, Tile]] = []
	piece_ways = [f"{tile[0]},{tile[1]},{piece} {way_of(piece, entry)}" for tile, piece, entry in loop.flow]
	for k, side in enumerate(loop.sides):
		half = len(side) // 2
		middle_first = sorted(side[2:-2], key=lambda e: abs(side.index(e) - half))
		if k == 0:
			# The first side runs upper and lower, so its T keeps its way stored as laid. Its branch leaves the joint out of
			# the loop, and a straight on from the branch's far end takes the stops.
			tile, piece, entry, branch, out = next((tile, piece, entry, branch_piece(piece, joint), other_edge(branch_piece(piece, joint), joint))
				for tile, piece, entry in middle_first for joint in PIECE_EDGES[piece]
				if screen_distance(step(tile, other_edge(branch_piece(piece, joint), joint)), middle) > screen_distance(tile, middle))
			lines += [d("build", *tile, *tile, branch, "street"), t("road", *step(tile, out, ARM_TILES + 1), *step(tile, out))]
			arms.append((step(tile, out, 4), step(tile, out, 3)))
			piece_ways.append(f"{tile[0]},{tile[1]},{branch} 0 {out} {entry} {other_edge(piece, entry)}")
			continue
		# A straight ends on a piece near the side's middle that faces out of the loop, at an edge the run crosses.
		tile, out = next((tile, joint ^ 2) for tile, piece, _ in middle_first
			for joint in PIECE_EDGES[piece] if screen_distance(step(tile, joint ^ 2), middle) > screen_distance(tile, middle))
		lines.append(t("road", *step(tile, out, ARM_TILES), *tile))
		arms.append((step(tile, out, 3), step(tile, out, 2)))
	ways = [f"{tile[0]},{tile[1]} {way_of(piece, entry)}" for tile, piece, entry in loop.flow
		if tile not in loop.corners or piece in HORIZONTAL]
	info = [d("info", *tile) for tile in tiles]
	expect: list[str] = []

	# A company's straight onto its own one-way piece run is refused. The drag runs over a stub the company laid first,
	# so the junction tile is all it would lay. A town's run, laid in Street as the town, takes a company's straight and
	# a town's, as a town's one-way straight does, and keeps its way. Each one-way drag lays its pieces, upper on
	# (cx, cy), lower on (cx, cy - 1) and on along the line, all run toward the drag's end. The town lays a whole
	# straight across a tile, which meets a run tile's piece at one of its ends, so the town's case is a one-tile run,
	# set the way the piece's first trackdir runs.
	cx, cy = x, y + 30
	sx = cx + 8
	line = [(0, 0), (0, -1), (1, -1), (1, -2), (2, -2)]
	lines += [d("oneway", cx, cy, cx + 2, cy - 2, "upper"), t("stub", cx + 4, cy - 1, cx + 2, cy - 1), t("road", cx + 4, cy - 1, cx + 1, cy - 1)]
	lines += [d("oneway", sx, cy, sx + 2, cy - 2, "upper", "street"), t("stub", sx + 4, cy - 1, sx + 2, cy - 1), t("road", sx + 4, cy - 1, sx + 1, cy - 1)]
	lines += [d("oneway", sx, cy - 5, sx, cy - 5, "upper", "street"), t("townroad", sx, cy - 5, sx + 1, cy - 5)]
	expect += [f"motorway,try,road,{cx + 4},{cy - 1},{cx + 1},{cy - 1},\trefused|one way roads", f"motorway,try,road,{sx + 4},{cy - 1},{sx + 1},{cy - 1},\tok",
		f"motorway,try,townroad,{sx},{cy - 5},\tok"]
	# A company cannot set a town's run one way, nor turn it. A drag over the run's junction tile is refused there too.
	lines.append(d("oneway", sx + 2, cy - 2, sx, cy, "upper"))
	expect.append(f"diagroad,oneway,{sx + 2},{cy - 2},{sx},{cy},upper,road,\trefused|owned by")
	# The one-tile town run's straight is a dead end across its joint: buses on a road onto it can turn back on the
	# straight, never on the one-way piece.
	lines.append(t("road", sx + 6, cy - 5, sx + 1, cy - 5))
	dead_arms = [((sx + 5, cy - 5), (sx + 4, cy - 5)), ((sx + 2, cy - 5), (sx + 1, cy - 5))]
	ways.append(f"{sx},{cy - 5} {way_of('upper', TRACKDIR_FROM['upper'])}")
	info.append(d("info", sx, cy - 5))
	for ox in (cx, sx):
		ways += [f"{ox + dx},{cy + dy} {DRD_SOUTHBOUND}" for dx, dy in line]
		info += [d("info", ox + dx, cy + dy) for dx, dy in line]
	# Two one-way runs crossing: A along upper and lower, B along left and right through the same joint. The two V tiles
	# across the joint carry no way, the tiles on each side keep theirs.
	px, py = x + 16, y + 30
	run_a = [(px, py), (px, py - 1), (px + 1, py - 1), (px + 1, py - 2), (px + 2, py - 2), (px + 2, py - 3), (px + 3, py - 3)]
	run_b = [(px + 2, py), (px + 2, py - 1), (px + 1, py - 1), (px + 1, py - 2), (px, py - 2), (px, py - 3)]
	crossing = [(px + 1, py - 1), (px + 1, py - 2)]
	# As on stock straights, a company's run is refused across a one-way run, so the crossing is laid two-way and then set
	# one way, where the toggle passes over the crossing tiles. Setting A twice takes its way off again.
	lines += [d("oneway", px, py, px + 3, py - 3, "upper"), d("build", px + 1, py - 1, px, py - 3, "left")]
	expect.append(f"diagroad,build,{px + 1},{py - 1},{px},{py - 3},left,road,\trefused|one way roads")
	lines += [d("oneway", px, py, px + 3, py - 3, "upper"), d("build", px + 2, py, px, py - 3, "left")]
	lines += [d("oneway", px, py, px + 3, py - 3, "upper"), d("oneway", px + 2, py, px, py - 3, "left")]
	ways += [f"{tx},{ty} {0 if (tx, ty) in crossing else DRD_SOUTHBOUND}" for tx, ty in dict.fromkeys(run_a + run_b)]
	info += [d("info", tx, ty) for tx, ty in dict.fromkeys(run_a + run_b)]
	# A pair: a one-way drag over its carriageways is refused.
	qx, qy = x + 26, y + 30
	lines += [d("build", qx, qy, qx - 4, qy + 3, "upper"), d("build", qx, qy, qx - 3, qy + 4, "lower")]
	lines += [d("oneway", qx, qy, qx - 4, qy + 3, "upper")]
	expect.append(f"diagroad,oneway,{qx},{qy},{qx - 4},{qy + 3},upper,road,\trefused|pair of diagonal roads")
	ways += [f"{qx},{qy} 0", f"{qx - 1},{qy} 0"]
	info += [d("info", qx, qy), d("info", qx - 1, qy)]
	# A second row. A company's one-way drag over its own junction tile leaves that tile two-way and sets the rest.
	kx, ky = x, y + 42
	lines += [d("build", kx, ky, kx + 2, ky - 2, "upper"), t("road", kx + 4, ky - 1, kx + 1, ky - 1), d("oneway", kx, ky, kx + 2, ky - 2, "upper")]
	ways += [f"{kx + dx},{ky + dy} {0 if (dx, dy) == (1, -1) else DRD_SOUTHBOUND}" for dx, dy in line]
	info += [d("info", kx + dx, ky + dy) for dx, dy in line]
	# A one-way drag that lays a run across a straight stops where its piece would make a junction.
	mx, my = x + 6, y + 42
	lines += [t("road", mx + 4, my - 1, mx + 1, my - 1), d("oneway", mx, my, mx + 2, my - 2, "upper")]
	ways += [f"{mx + dx},{my + dy} {DRD_SOUTHBOUND if dy == 0 or (dx, dy) == (0, -1) else 0}" for dx, dy in line]
	info += [d("info", mx + dx, my + dy) for dx, dy in line]
	# One-tile clicks: on the half the piece's first trackdir leaves by, then with back on the half it enters by.
	bx, by = x + 12, y + 42
	lines += [d("oneway", bx, by, bx, by, "upper"), d("oneway", bx + 2, by, bx + 2, by, "upper", "road", "back")]
	ways += [f"{bx},{by} {DRD_NORTHBOUND}", f"{bx + 2},{by} {DRD_SOUTHBOUND}"]
	info += [d("info", bx, by), d("info", bx + 2, by)]
	# A corner set both ways blocks, as a straight with both: no trackdir is open.
	vx, vy = x + 16, y + 42
	lines += [d("build", vx, vy, vx, vy, "upper"), d("build", vx, vy, vx, vy, "left"), d("oneway", vx, vy, vx, vy, "upper"),
		d("oneway", vx, vy, vx, vy, "upper", "road", "back")]
	ways.append(f"{vx},{vy} 3")
	info.append(d("info", vx, vy))
	expect.append(f"diagroad,info,{vx},{vy},\tways,0,walk")
	# A pair laid beside a one-way piece that does not meet it leaves the piece its way.
	ex, ey = x + 20, y + 42
	lines += [d("oneway", ex - 1, ey, ex - 1, ey, "upper"), d("build", ex, ey, ex, ey, "upper"), d("build", ex, ey, ex, ey, "lower")]
	expect.append(f"diagroad,build,{ex},{ey},{ex},{ey},lower,road,\tok")
	ways += [f"{ex - 1},{ey} {DRD_NORTHBOUND}", f"{ex},{ey} 0"]
	info += [d("info", ex - 1, ey), d("info", ex, ey)]
	# A third row. A pair is refused on a tile of a one-way run, a company's or a town's, and where its other line would
	# run on into a one-way piece: the pair's lines would take ways of their own.
	ry = y + 56
	for gx, kind in ((x, "road"), (x + 6, "street")):
		lines += [d("oneway", gx, ry, gx + 2, ry - 2, "upper", kind), d("build", gx, ry, gx, ry, "lower")]
		expect.append(f"diagroad,build,{gx},{ry},{gx},{ry},lower,road,\trefused|pair of diagonal roads")
		ways += [f"{gx + dx},{ry + dy} {DRD_SOUTHBOUND}" for dx, dy in line]
		info += [d("info", gx + dx, ry + dy) for dx, dy in line]
	nx = x + 12
	lines += [d("oneway", nx + 1, ry, nx + 1, ry, "upper"), d("build", nx, ry, nx, ry, "upper"), d("build", nx, ry, nx, ry, "lower")]
	expect.append(f"diagroad,build,{nx},{ry},{nx},{ry},lower,road,\trefused|pair of diagonal roads")
	ways += [f"{nx + 1},{ry} {DRD_NORTHBOUND}", f"{nx},{ry} 0"]
	info += [d("info", nx + 1, ry), d("info", nx, ry)]
	# A company drags the next side of its one-way run from the run's last tile, turning a corner there that keeps the
	# run's way. Laid two-way the new side has none, laid one way it runs on from the corner.
	side_next = [(3, -2), (3, -1), (4, -1)]
	for ax, verb in ((x + 16, "build"), (x + 23, "oneway")):
		lines += [d("oneway", ax, ry, ax + 2, ry - 2, "upper"), d(verb, ax + 2, ry - 2, ax + 4, ry - 1, "left")]
		expect.append(f"diagroad,{verb},{ax + 2},{ry - 2},{ax + 4},{ry - 1},left,road,\tok")
		ways += [f"{ax + dx},{ry + dy} {DRD_SOUTHBOUND}" for dx, dy in line]
		ways += [f"{ax + dx},{ry + dy} {0 if verb == 'build' else DRD_NORTHBOUND}" for dx, dy in side_next]
		info += [d("info", ax + dx, ry + dy) for dx, dy in line + side_next]
	# Dragged one way from its far end toward the corner, the new side still runs on from the corner, never head on.
	ax = x + 44
	lines += [d("oneway", ax, ry, ax + 2, ry - 2, "upper"), d("oneway", ax + 4, ry - 1, ax + 2, ry - 2, "right")]
	expect.append(f"diagroad,oneway,{ax + 4},{ry - 1},{ax + 2},{ry - 2},right,road,\tok")
	ways += [f"{ax + dx},{ry + dy} {DRD_SOUTHBOUND}" for dx, dy in line]
	ways += [f"{ax + dx},{ry + dy} {DRD_NORTHBOUND}" for dx, dy in side_next]
	info += [d("info", ax + dx, ry + dy) for dx, dy in line + side_next]
	# One-tile clicks on a corner's left and right pieces set its way through the corner, the way the piece's first
	# trackdir runs: stored against the upper piece, into the joint from the left and out of it to the right.
	for vx2, piece, way in ((x + 31, "left", DRD_SOUTHBOUND), (x + 34, "right", DRD_NORTHBOUND)):
		lines += [d("build", vx2, ry, vx2, ry, "upper"), d("build", vx2, ry, vx2, ry, piece), d("oneway", vx2, ry, vx2, ry, piece)]
		ways.append(f"{vx2},{ry} {way}")
		info.append(d("info", vx2, ry))
	# A lone one-way piece draws its arrows on the stock corner, since every one-way road shows its way.
	lines += [d("build", x + 50, ry, x + 50, ry, "upper"), d("oneway", x + 50, ry, x + 50, ry, "upper")]
	info.append(d("info", x + 50, ry))
	# A drag the company cannot pay for is refused whole.
	lines.append(d("broke", x + 38, ry, x + 40, ry - 2, "upper"))
	expect.append(f"diagroad,broke,{x + 38},{ry},{x + 40},{ry - 2},upper,road,\trefused|spent 0")
	# A one-way corner offers its turn alone: no trackdir into its joint, where a vehicle could not turn back.
	straight_trackdir = {NE: 0, SE: 1, SW: 8, NW: 9}
	for corner, turn, joint in loop.turns:
		expect.append(f"diagroad,info,{corner[0]},{corner[1]},\tways,{1 << straight_trackdir[other_edge(turn, joint)]},walk")
	# A stock one-way straight beside the loop, for its arrows. The AI starts once its middle is laid: a one-way end tile
	# offers no trackdir, so the AI reads no road there.
	lines.append(t("oneway", x - 10, y - 3, x - 10, y + 3))

	stops = ", ".join(f"[[{a[0][0]}, {a[0][1]}], [{a[1][0]}, {a[1][1]}]]" for a in arms)
	dead_stops = ", ".join(f"[[{a[0][0]}, {a[0][1]}], [{a[1][0]}, {a[1][1]}]]" for a in dead_arms)
	nut = "\n".join([
		f"READY <- [{x - 10}, {y}];",
		f"BLOCKS <- [\n\t{{name = \"loop\", arms = [{stops}]}},\n\t{{name = \"dead\", arms = [{dead_stops}]}},\n];",
		f"JOIN <- [[{x + 30}, {y + 50}], [{x + 32}, {y + 50}]];",
		"JOINTS <- [];",
		"BENDS <- [];",
		"",
	])
	return lines, info, nut, expect, ways, piece_ways


def main() -> None:
	x, y, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
	lines, info, nut, expect, ways, piece_ways = scene(x, y)
	out.mkdir(parents=True, exist_ok=True)
	(out / "build_lines.txt").write_text("\n".join(lines) + "\n")
	(out / "info_lines.txt").write_text("\n".join(info) + "\n")
	(out / "scene.nut").write_text(nut)
	(out / "expect.txt").write_text("\n".join(expect) + "\n")
	(out / "ways.txt").write_text("\n".join(ways) + "\n")
	(out / "piece_ways.txt").write_text("\n".join(piece_ways) + "\n")


if __name__ == "__main__":
	main()
