"""The curve rule of a diagonal road piece (DESIGN.md Diagonal roads, Map), the one source drawing and driving read.

Tile points run 0 to 16 on each axis, x toward SW and y toward SE, edges in DiagDirection order NE, SE, SW, NW. A piece's
centreline is the cubic Bezier between the midpoints of its two edges. An end that runs on into the next piece of its
line leaves along the chord between the midpoints. Every other end leaves square to its edge. Both control points sit
CONTROL units out along those headings. Lanes run LANE units off the centreline along its normal. A drive table point
is the lattice point nearest the lane across it, in tile points minus DRIVE_SHIFT.

A piece whose one end runs on and whose other end meets a straight road or a right-angle piece spreads its bend across
the joint (bend_path): the chord, then an arc tangent to it and to the neighbour's centreline BEND_REACH units each side
of the edge midpoint, drawn and driven half in each tile.
`uv run --with numpy half_piece_curve.py` prints the checks against the stock tables.
"""
from dataclasses import dataclass
import numpy as np

# Fits the stock road corner: OpenGFX's corner sprites (1339 to 1342) and its corner drive tables (DESIGN.md Diagonal
# roads, Look).
CONTROL = 6.0
LANE = 2.0
# Tile points to the drive frame. The stock straight lanes at 5 and 9 sit a little under the drawn lane lines at
# tile 6 and 10, so the shift is a shade over half a unit and a lane on 5.5 falls on 5.
DRIVE_SHIFT = 0.6
# Lane samples a drive table is cut from, a quarter unit apart, so each drive point takes its own sample.
RASTER_STEP = 0.25
# Points the Bezier is measured at before its arc is cut into even steps.
DENSE = 512

PIECE_EDGES = {"upper": (0, 3), "lower": (1, 2), "left": (2, 3), "right": (0, 1)}
EDGE_MIDPOINTS = {0: (0.0, 8.0), 1: (8.0, 16.0), 2: (16.0, 8.0), 3: (8.0, 0.0)}
# Square into the tile from each edge.
EDGE_INWARD = {0: (1.0, 0.0), 1: (0.0, -1.0), 2: (-1.0, 0.0), 3: (0.0, 1.0)}


def controls(piece: str, square: tuple[bool, bool]) -> np.ndarray:
	"""The Bezier's four points from @p piece's first edge to its second. @p square says which ends leave square, both or
	neither, since a piece with one square end draws a taper (half_piece_sprites.piece_line)."""
	assert square[0] == square[1], f"{piece} has one square end"
	first, second = PIECE_EDGES[piece]
	start, end = np.array(EDGE_MIDPOINTS[first]), np.array(EDGE_MIDPOINTS[second])
	chord = (end - start) / np.linalg.norm(end - start)
	heading_start = np.array(EDGE_INWARD[first]) if square[0] else chord
	heading_end = np.array(EDGE_INWARD[second]) if square[1] else -chord
	return np.array([start, start + CONTROL * heading_start, end + CONTROL * heading_end, end])


def bezier(points: np.ndarray, t: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""Positions and unit tangents at parameters @p t."""
	u = (1 - t)[:, None]
	t = t[:, None]
	position = u**3 * points[0] + 3 * u**2 * t * points[1] + 3 * u * t**2 * points[2] + t**3 * points[3]
	tangent = 3 * u**2 * (points[1] - points[0]) + 6 * u * t * (points[2] - points[1]) + 3 * t**2 * (points[3] - points[2])
	return position, tangent / np.linalg.norm(tangent, axis=1)[:, None]


def lane(piece: str, square: tuple[bool, bool], forward: bool, step: float = 1.0) -> tuple[np.ndarray, np.ndarray]:
	"""Tile points of the right-hand lane for travel from the first edge to the second, or back when not @p forward,
	edge to edge in steps of at most @p step units, with the normal at each. Past the centreline's ends the lane runs on
	along the end headings, since an offset lane at a diagonal end meets the edge off the midpoint."""
	position, tangent = bezier(controls(piece, square), np.linspace(0, 1, DENSE))
	reach = np.linspace(LANE * 2, 0, DENSE // 8, endpoint=False)[:, None]
	before = position[0] - reach * tangent[0]
	after = position[-1] + reach[::-1] * tangent[-1]
	tangents = np.concatenate([np.repeat(tangent[:1], len(reach), 0), tangent, np.repeat(tangent[-1:], len(reach), 0)])
	if not forward:
		tangents = -tangents[::-1]
		before, position, after = after[::-1], position[::-1], before[::-1]
	normals = np.stack([tangents[:, 1], -tangents[:, 0]], 1)
	offset = np.concatenate([before, position, after]) + LANE * normals
	inside = np.all((offset >= 0) & (offset <= 16), axis=1)
	offset, normals = offset[inside], normals[inside]
	arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(offset, axis=0), axis=1))])
	along = np.linspace(0, arc[-1], int(np.ceil(arc[-1] / step)) + 1)
	lane_points = np.stack([np.interp(along, arc, offset[:, 0]), np.interp(along, arc, offset[:, 1])], 1)
	return lane_points, normals[np.searchsorted(arc, along).clip(0, len(arc) - 1)]


def edge_distance(point: tuple[int, int], edge: int) -> int:
	"""How far drive point @p point lies in from @p edge."""
	return (point[0], 15 - point[1], 15 - point[0], point[1])[edge]


def drive_lane(piece: str, square: tuple[bool, bool], forward: bool) -> list[tuple[int, int]]:
	"""The lane as drive table points on the tile. Each sample takes the on-tile corner of its drive cell nearest the
	lane across it, so a diagonal keeps one lane line, and a point that would not move the vehicle on is dropped. The
	inner lane is bent off its run by a diagonal edge, so the points next to one are the straight run's."""
	curve = raster(*lane(piece, square, forward, RASTER_STEP))
	if square == (True, True):
		return curve
	run = raster(*lane(piece, (False, False), forward, RASTER_STEP))
	first, second = PIECE_EDGES[piece] if forward else PIECE_EDGES[piece][::-1]
	square_first, square_second = square if forward else square[::-1]
	head = [] if square_first else [point for point in run if edge_distance(point, first) <= 1]
	tail = [] if square_second else [point for point in run if edge_distance(point, second) <= 1]
	middle = [point for point in curve if point not in head and point not in tail
		and (square_first or edge_distance(point, first) > 1) and (square_second or edge_distance(point, second) > 1)]
	return head + middle + tail


# End kinds: "diagonal" runs on along the chord, "square" leaves square as the stock corner, "straight" spreads its bend
# into a straight road across the edge and "v" into the piece there at a right angle.
SPREADS = ("straight", "v")
# The bend's tangent points, along the chord and the neighbour's centreline from the edge midpoint. The inner kerb at the
# chord's tangent point sits KERB_HALF_WIDTH 5.5 in toward the piece's corner and leaves the two tiles past 8 * sqrt(2)
# - 5.5 = 5.81, so this is the gentlest bend both a 45 and a 90 degree turn keep on their tiles.
BEND_REACH = 5.6
# How far the bent centreline runs on past each end of its piece, through a whole neighbour tile.
RUN_ON = 24.0
BEND_STEP = 1 / 32
# The neighbour across each edge, in tile points.
EDGE_NEIGHBOUR = {0: (-16.0, 0.0), 1: (0.0, 16.0), 2: (16.0, 0.0), 3: (0.0, -16.0)}
# The pieces meeting each edge, in track order.
EDGE_PIECES = {0: ("upper", "right"), 1: ("lower", "right"), 2: ("lower", "left"), 3: ("upper", "left")}
PARALLEL = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
# A straight road's half is cut into drive points like the stock table's half.
STRAIGHT_POINTS = 16


@dataclass(frozen=True)
class Bend:
	"""A dense centreline from RUN_ON units before a piece's first edge to RUN_ON units past its second."""

	points: np.ndarray
	tangents: np.ndarray
	arc: np.ndarray

	def normals(self) -> np.ndarray:
		return np.stack([self.tangents[:, 1], -self.tangents[:, 0]], 1)

	def at(self, point: np.ndarray) -> float:
		"""Arc position of the centreline sample nearest @p point."""
		return float(self.arc[np.argmin(np.hypot(*(self.points - point).T))])


def chord(piece: str) -> np.ndarray:
	first, second = PIECE_EDGES[piece]
	start, end = np.array(EDGE_MIDPOINTS[first]), np.array(EDGE_MIDPOINTS[second])
	return (end - start) / np.linalg.norm(end - start)


def v_partner(piece: str, end: int) -> str:
	"""The piece across @p piece's edge at @p end that meets it at a right angle."""
	edge = PIECE_EDGES[piece][end]
	return next(other for other in EDGE_PIECES[(edge + 2) % 4] if other != PARALLEL[piece])


def heading_past(piece: str, end: int, kind: str) -> np.ndarray:
	"""The centreline's heading out of @p piece's tile past its edge at @p end: the chord for a diagonal end, square out
	into a straight road, or the chord mirrored in the edge into a V's other piece."""
	outward = chord(piece) if end == 1 else -chord(piece)
	if kind == "diagonal":
		return outward
	normal = -np.array(EDGE_INWARD[PIECE_EDGES[piece][end]])
	if kind == "straight":
		return normal
	return 2 * (outward @ normal) * normal - outward


def fillet(start: np.ndarray, corner: np.ndarray, end: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The line from @p start to BEND_REACH before @p corner, then the arc to BEND_REACH past it toward @p end: points,
	unit tangents, and the arc's last point."""
	heading_in = (corner - start) / np.linalg.norm(corner - start)
	heading_out = (end - corner) / np.linalg.norm(end - corner)
	tangent_in = corner - BEND_REACH * heading_in
	tangent_out = corner + BEND_REACH * heading_out
	line_count = max(2, int(np.linalg.norm(tangent_in - start) / BEND_STEP))
	t = np.linspace(0, 1, line_count, endpoint=False)[:, None]
	line = start + t * (tangent_in - start)
	turn = float(np.arccos(np.clip(heading_in @ heading_out, -1, 1)))
	sense = float(np.sign(heading_in[0] * heading_out[1] - heading_in[1] * heading_out[0]))
	radius = BEND_REACH / np.tan(turn / 2)
	inward = sense * np.array([-heading_in[1], heading_in[0]])
	centre = tangent_in + radius * inward
	angles = np.linspace(0, sense * turn, max(2, int(radius * turn / BEND_STEP)), endpoint=False)
	cos, sin = np.cos(angles)[:, None], np.sin(angles)[:, None]
	spoke = tangent_in - centre
	arc_points = centre + np.concatenate([spoke[0] * cos - spoke[1] * sin, spoke[0] * sin + spoke[1] * cos], 1)
	arc_tangents = np.concatenate([heading_in[0] * cos - heading_in[1] * sin, heading_in[0] * sin + heading_in[1] * cos], 1)
	points = np.concatenate([line, arc_points])
	tangents = np.concatenate([np.repeat(heading_in[None], len(line), 0), arc_tangents])
	return points, tangents, tangent_out


def bend_path(piece: str, ends: tuple[str, str]) -> Bend:
	"""@p piece's centreline with its @p ends, each "diagonal" or a spread, in the piece tile's points: the chord, with
	the bend round each spread end's edge midpoint, run on RUN_ON units past both ends."""
	first, second = PIECE_EDGES[piece]
	start, end = np.array(EDGE_MIDPOINTS[first]), np.array(EDGE_MIDPOINTS[second])
	corners = [corner for corner, kind in ((start, ends[0]), (end, ends[1])) if kind in SPREADS]
	vertices = [start + RUN_ON * heading_past(piece, 0, ends[0]), *corners, end + RUN_ON * heading_past(piece, 1, ends[1])]
	parts_points, parts_tangents = [], []
	cursor = vertices[0]
	for corner, after in zip(vertices[1:], vertices[2:]):
		points, tangents, cursor = fillet(cursor, corner, after)
		parts_points.append(points)
		parts_tangents.append(tangents)
	heading = (vertices[-1] - cursor) / np.linalg.norm(vertices[-1] - cursor)
	t = np.linspace(0, 1, int(np.linalg.norm(vertices[-1] - cursor) / BEND_STEP) + 1)[:, None]
	parts_points.append(cursor + t * (vertices[-1] - cursor))
	parts_tangents.append(np.repeat(heading[None], len(t), 0))
	points = np.concatenate(parts_points)
	arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])
	return Bend(points, np.concatenate(parts_tangents), arc)


def bend_lane(bend: Bend, forward: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The right-hand lane of @p bend for travel from its first end, or back when not @p forward: points, normals and
	arc position along the lane."""
	points, tangents = bend.points, bend.tangents
	if not forward:
		points, tangents = points[::-1], -tangents[::-1]
	normals = np.stack([tangents[:, 1], -tangents[:, 0]], 1)
	offset = points + LANE * normals
	arc = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(offset, axis=0), axis=1))])
	return offset, normals, arc


def raster(points: np.ndarray, normals: np.ndarray, bounds: tuple[int, int] = (0, 15)) -> list[tuple[int, int]]:
	"""Lane samples @p points with their @p normals as drive points, each coordinate kept in @p bounds."""
	result: list[tuple[int, int]] = []
	for point, normal in zip(points - DRIVE_SHIFT, normals):
		base = np.floor(point)
		corners = [np.clip(base + offset, *bounds) for offset in ((0, 0), (1, 0), (0, 1), (1, 1))]
		chosen = min(corners, key=lambda c: (abs(float((c - point) @ normal)), float(np.hypot(*(c - point)))))
		x, y = int(chosen[0]), int(chosen[1])
		if result:
			heading = np.array([normal[1], -normal[0]]) * -1
			step = np.array([x - result[-1][0], y - result[-1][1]])
			if float(step @ heading) <= 0:
				continue
		result.append((x, y))
	return result


def joint_raster(piece: str, ends: tuple[str, str], forward: bool) -> list[tuple[int, int]]:
	"""The right-hand lane of @p piece's bent centreline as drive points on one lattice through the piece tile and its
	neighbours, in the piece tile's frame, so both sides of a joint cut the same points."""
	lane_points, normals, lane_arc = bend_lane(bend_path(piece, ends), forward)
	along = np.arange(0, lane_arc[-1], RASTER_STEP)
	index = np.searchsorted(lane_arc, along).clip(0, len(lane_arc) - 1)
	points = raster(lane_points[index], normals[index], (-32, 47))
	# A hop over an edge takes its middle cell, so each tile's last point before the joint sits on its edge row.
	result = [points[0]]
	for point in points[1:]:
		last = result[-1]
		if chebyshev(last, point) == 2 and (last[0] // 16, last[1] // 16) != (point[0] // 16, point[1] // 16):
			xs = {(last[0] + point[0]) // 2, (last[0] + point[0] + 1) // 2}
			ys = {(last[1] + point[1]) // 2, (last[1] + point[1] + 1) // 2}
			result.append(min(((x, y) for x in xs for y in ys),
				key=lambda c: float(np.min(np.hypot(*(lane_points - DRIVE_SHIFT - np.array(c)).T)))))
		result.append(point)
	return result


def leg_distance(point: tuple[int, int], corner: np.ndarray, leg: np.ndarray) -> float:
	"""How far drive point @p point lies from a bend's @p corner along the @p leg heading away from it."""
	return float((np.array(point, float) + DRIVE_SHIFT - corner) @ leg)


def chebyshev(a: tuple[int, int], b: tuple[int, int]) -> int:
	return max(abs(a[0] - b[0]), abs(a[1] - b[1]))


def fit_count(points: list[tuple[int, int]], fixed: list[bool], count: int) -> list[tuple[int, int]]:
	"""@p points thinned or filled to @p count without moving a @p fixed one: a free point whose neighbours stay within
	2 units goes, the tightest first, or a hop of 2 units takes its middle cell."""
	points, fixed = list(points), list(fixed)
	while len(points) > count:
		free = [i for i in range(1, len(points) - 1) if not fixed[i] and chebyshev(points[i - 1], points[i + 1]) <= 2]
		if not free:
			raise ValueError(f"cannot thin {points} to {count}")
		drop = min(free, key=lambda i: float(np.hypot(points[i + 1][0] - points[i - 1][0], points[i + 1][1] - points[i - 1][1])))
		del points[drop], fixed[drop]
	while len(points) < count:
		hops = [i for i in range(len(points) - 1) if chebyshev(points[i], points[i + 1]) == 2]
		if not hops:
			raise ValueError(f"cannot fill {points} to {count}")
		i = hops[len(hops) // 2]
		a, b = points[i], points[i + 1]
		points.insert(i + 1, ((a[0] + b[0]) // 2, (a[1] + b[1]) // 2))
		fixed.insert(i + 1, False)
	return points


def spread_legs(piece: str, end: int, kind: str) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""A spread end's corner, the edge midpoint, and the headings away from it into the piece and past the edge."""
	corner = np.array(EDGE_MIDPOINTS[PIECE_EDGES[piece][end]])
	return corner, -heading_past(piece, end, "diagonal"), heading_past(piece, end, kind)


# The stock right-hand straight lane across each edge, for traffic entering by it and leaving by it.
STOCK_ENTERING = {0: 5, 1: 5, 2: 9, 3: 9}
STOCK_LEAVING = {0: 9, 1: 9, 2: 5, 3: 5}
# Points before a fallback end over which its lane eases onto the stock lane.
EASE_POINTS = 4


def ease_end(points: list[tuple[int, int]], edge: int, leaving: bool) -> list[tuple[int, int]]:
	"""@p points with their end at @p edge, the last when @p leaving else the first, eased across over EASE_POINTS points
	to within a unit of the stock lane there, so the step onto the next tile's stock table is a unit. Hops of 2 can
	result."""
	ordered = list(points) if leaving else points[::-1]
	# A short lane eased at both ends shares no point between the two eases.
	ease = min(EASE_POINTS, (len(ordered) - 1) // 2)
	across = 1 if edge in (0, 2) else 0
	target = (STOCK_LEAVING if leaving else STOCK_ENTERING)[edge]
	end = ordered[-1][across]
	if abs(end - target) <= 1:
		return points
	shift = target + (1 if end > target else -1) - end
	for i in range(1, ease + 1):
		index = len(ordered) - ease - 1 + i
		offset = int(np.sign(shift) * np.floor(abs(shift) * i / ease + 0.5))
		point = list(ordered[index])
		point[across] = int(np.clip(point[across] + offset, 0, 15))
		ordered[index] = (point[0], point[1])
	return ordered if leaving else ordered[::-1]


def drive_lane_ends(piece: str, ends: tuple[str, str], forward: bool) -> list[tuple[int, int]]:
	"""@p piece's right-hand lane as drive points with @p ends each diagonal, square, fallback or one of SPREADS. With a
	spread end it keeps the points off the bend of the lane with both ends diagonal, and that lane's point count, so a
	run reads the same tables either way. A fallback end runs diagonal to its edge and eases onto the stock lane there (ease_end)."""
	if "fallback" in ends:
		# A fallback end at a junction's joint leaves the other end free to spread.
		other = [kind if kind in SPREADS else "diagonal" for kind in ends]
		points = drive_lane_ends(piece, (other[0], other[1]), forward) if any(kind in SPREADS for kind in ends) else drive_lane(piece, (False, False), forward)
		edges = PIECE_EDGES[piece]
		for end, kind in enumerate(ends):
			if kind == "fallback":
				points = ease_end(points, edges[end], leaving=(end == 1) == forward)
		return points
	if not any(kind in SPREADS for kind in ends):
		return drive_lane(piece, (ends[0] == "square", ends[1] == "square"), forward)
	if sum(kind in SPREADS for kind in ends) > 1 or "square" in ends:
		raise ValueError(f"{piece} {ends}: a spread end needs a diagonal other end")
	run = drive_lane(piece, (False, False), forward)
	spread_end = 0 if ends[0] in SPREADS else 1
	corner, into_piece, _ = spread_legs(piece, spread_end, ends[spread_end])
	bent = [point for point in joint_raster(piece, ends, forward)
		if all(0 <= c <= 15 for c in point) and leg_distance(point, corner, into_piece) <= BEND_REACH]
	off_bend = [point for point in run if leg_distance(point, corner, into_piece) > BEND_REACH]
	points = off_bend + bent if (spread_end == 1) == forward else bent + off_bend
	edge_row = bent[-1] if (spread_end == 1) == forward else bent[0]
	fixed = [point in off_bend or point == edge_row for point in points]
	return fit_count(points, fixed, len(run))


def straight_drive_lane(entry: int, bends: tuple[str | None, str | None]) -> list[tuple[int, int]]:
	"""A straight road's right-hand lane as STRAIGHT_POINTS drive points, for travel in by edge @p entry and out by the
	opposite edge. @p bends names the piece across each of those edges whose bend spreads into this tile, or None for
	the stock half."""
	axis = 0 if entry in (0, 2) else 1
	across = {0: 5, 1: 5, 2: 9, 3: 9}[entry]
	steps = range(STRAIGHT_POINTS) if entry in (0, 3) else range(STRAIGHT_POINTS - 1, -1, -1)
	points = [(step, across) if axis == 0 else (across, step) for step in steps]
	half = STRAIGHT_POINTS // 2
	for side, (edge, piece) in enumerate(((entry, bends[0]), (entry ^ 2, bends[1]))):
		if piece is None:
			continue
		piece_edges = [PIECE_EDGES[piece][end] ^ 2 for end in (0, 1)]
		if edge not in piece_edges:
			raise ValueError(f"{piece} does not meet edge {edge}")
		piece_end = piece_edges.index(edge)
		ends = ("straight", "diagonal") if piece_end == 0 else ("diagonal", "straight")
		# The piece's frame has this tile across the piece's edge.
		low = np.array(EDGE_NEIGHBOUR[PIECE_EDGES[piece][piece_end]], int)
		forward = (piece_end == 0) == (side == 1)
		corner, _, past = spread_legs(piece, piece_end, "straight")
		bent = [(x - int(low[0]), y - int(low[1])) for x, y in joint_raster(piece, ends, forward)
			if all(0 <= c - o <= 15 for c, o in zip((x, y), low)) and leg_distance((x, y), corner, past) <= BEND_REACH]
		stock = points[half:] if side == 1 else points[:half]
		line = (0.0, 16.0, 16.0, 0.0)[edge]
		off_bend = [point for point in stock if abs(point[axis] + DRIVE_SHIFT - line) > BEND_REACH]
		joined = off_bend + bent if side == 1 else bent + off_bend
		edge_row = bent[-1] if side == 1 else bent[0]
		fitted = fit_count(joined, [point in off_bend or point == edge_row for point in joined], half)
		points = points[:half] + fitted if side == 1 else fitted + points[half:]
	return points


def checks() -> None:
	"""Square ends against the stock straight lanes, both diagonal ends against step 2's lane lines, and the hops a
	drive table allows."""
	entering_lanes, leaving_lanes = STOCK_ENTERING, STOCK_LEAVING
	# Step 2's lane lines (_half_piece_ways), forward and back: x + y on upper and lower, y - x on left and right.
	step2_lanes = {"upper": (4, 10), "lower": (20, 26), "left": (-5, -11), "right": (5, 11)}
	failures = 0
	for piece, (first, second) in PIECE_EDGES.items():
		for square in ((False, False), (False, True), (True, False), (True, True)):
			for forward in (True, False):
				points = drive_lane(piece, square, forward)
				steps = [(b[0] - a[0], b[1] - a[1]) for a, b in zip(points, points[1:])]
				hop = max(max(abs(dx), abs(dy)) for dx, dy in steps)
				ends = [(first, points[0] if forward else points[-1]), (second, points[-1] if forward else points[0])]
				for (edge, point), is_square in zip(ends, square):
					lateral = point[0] + point[1] if piece in ("upper", "lower") else point[1] - point[0]
					entering = (edge == first) == forward
					across = point[1] if edge in (0, 2) else point[0]
					want_square = entering_lanes[edge] if entering else leaving_lanes[edge]
					want_diagonal = step2_lanes[piece][0 if forward else 1]
					if (is_square and across != want_square) or (not is_square and lateral != want_diagonal):
						failures += 1
						print(f"  {piece} {square} {'fwd' if forward else 'back'} edge {edge}: {point}")
				print(f"{piece:5} {'sq' if square[0] else 'dg'}-{'sq' if square[1] else 'dg'} {'fwd ' if forward else 'back'}"
					f" {len(points):2} points, hop {hop}, {points[0]} to {points[-1]}")
				if hop > 2:
					failures += 1
	print(f"CONTROL {CONTROL}, LANE {LANE}: {failures} failures")
	bend_checks()


def lane_faults(points: list[tuple[int, int]], low: np.ndarray, lane_points: np.ndarray) -> list[str]:
	"""What breaks a drive table: a point off its tile or off the lane, a repeat, a hop over 2 or a step back."""
	faults = []
	frame = np.array(points, float)
	if np.any(frame < low) or np.any(frame > low + 15):
		faults.append("off tile")
	if len(set(points)) != len(points):
		faults.append("repeat")
	gaps = [float(np.min(np.hypot(*(lane_points - point - DRIVE_SHIFT).T))) for point in frame]
	if max(gaps) > 1.0:
		faults.append(f"off lane {max(gaps):.2f}")
	for a, b in zip(frame, frame[1:]):
		if np.max(np.abs(b - a)) > 2:
			faults.append(f"hop {tuple(a)} {tuple(b)}")
		index = int(np.argmin(np.hypot(*(lane_points - a - DRIVE_SHIFT).T)))
		heading = lane_points[min(index + 4, len(lane_points) - 1)] - lane_points[max(index - 4, 0)]
		if float((b - a) @ heading) <= 0:
			faults.append(f"back {tuple(a)} {tuple(b)}")
	return faults


def bend_checks() -> None:
	"""Spread ends and straight halves: point counts, the tile, the lane, hops, and each joint's step across the edge."""
	failures = 0
	for piece, (first, second) in PIECE_EDGES.items():
		for spread_end in (0, 1):
			edge = PIECE_EDGES[piece][spread_end]
			neighbour = np.array(EDGE_NEIGHBOUR[edge])
			for kind in SPREADS:
				ends = (kind, "diagonal") if spread_end == 0 else ("diagonal", kind)
				for forward in (True, False):
					points = drive_lane_ends(piece, ends, forward)
					run = drive_lane(piece, (False, False), forward)
					lane_points, _, _ = bend_lane(bend_path(piece, ends), forward)
					faults = lane_faults(points, np.zeros(2), lane_points)
					if len(points) != len(run):
						faults.append(f"{len(points)} points against {len(run)}")
					diagonal_end = 0 if (spread_end == 1) == forward else -1
					if points[diagonal_end] != run[diagonal_end]:
						faults.append("diagonal end moved")
					if kind == "straight":
						entry = edge ^ 2
						leaving = forward == (spread_end == 1)
						straight = straight_drive_lane(entry, (piece, None)) if leaving else straight_drive_lane(edge, (None, piece))
						other = [(x + int(neighbour[0]), y + int(neighbour[1])) for x, y in straight]
					else:
						partner = v_partner(piece, spread_end)
						partner_end = [PIECE_EDGES[partner][end] for end in (0, 1)].index(edge ^ 2)
						partner_ends = ("v", "diagonal") if partner_end == 0 else ("diagonal", "v")
						into_partner = forward == (spread_end == 1)
						partner_forward = into_partner == (partner_end == 0)
						lane_other = drive_lane_ends(partner, partner_ends, partner_forward)
						other = [(x + int(neighbour[0]), y + int(neighbour[1])) for x, y in lane_other]
					joined = points + other if forward == (spread_end == 1) else other + points
					joint_faults = [fault for fault in lane_faults(joined, np.array([-16.0, -16.0]), lane_points)
						if fault.startswith(("hop", "back", "repeat"))]
					faults += [f"joint {fault}" for fault in joint_faults]
					print(f"{piece:5} {ends[0]:8}-{ends[1]:8} {'fwd ' if forward else 'back'} {len(points):2} points"
						f" {points[0]} to {points[-1]}{'  ' + ', '.join(faults) if faults else ''}")
					failures += len(faults)
	for entry in range(4):
		leave = entry ^ 2
		for entry_piece in (None, *EDGE_PIECES[entry ^ 2]):
			for leave_piece in (None, *EDGE_PIECES[leave ^ 2]):
				points = straight_drive_lane(entry, (entry_piece, leave_piece))
				stock = straight_drive_lane(entry, (None, None))
				faults = [] if len(points) == STRAIGHT_POINTS else [f"{len(points)} points"]
				if entry_piece is None and points[:8] != stock[:8] or leave_piece is None and points[8:] != stock[8:]:
					faults.append("stock half moved")
				frame = np.array(points, float)
				if np.any(frame < 0) or np.any(frame > 15) or len(set(points)) != len(points):
					faults.append("off tile or repeat")
				if any(max(abs(b[0] - a[0]), abs(b[1] - a[1])) > 2 for a, b in zip(points, points[1:])):
					faults.append("hop")
				if faults:
					print(f"straight in {entry} {entry_piece}-{leave_piece}: {points}  {', '.join(faults)}")
				failures += len(faults)
	print(f"BEND_REACH {BEND_REACH}: {failures} bend failures")


if __name__ == "__main__":
	checks()
