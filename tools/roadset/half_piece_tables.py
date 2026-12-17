"""Write jgrpp's diagonal road drive points, src/table/road_half_piece_lanes.h, from half_piece_curve.py.

Each piece has a lane for each direction and drive side, for each pair of end kinds a piece drives (LANE_KINDS, by
RoadPieceDriveEnd at its two edges), cut by drive_lane_ends with its hops of 2 units split. A straight road tile has a
lane for each way, drive side and the bend a piece spreads into it at each edge (straight_drive_lane). A turn back at
an edge runs from the arriving lane's last point to the leaving lane's first: along the edge onto the same piece, or
round the corner onto the other piece of a pair, the U-turn across the median at a carriageway's open end (DESIGN.md
Diagonal roads). roadveh_cmd.cpp adds the end markers. `uv run --with numpy --with pillow --with scipy half_piece_tables.py [--jgrpp
<dir>]` writes the header into that checkout, jgrpp by default, and the drawn band of each bent half into
src/table/road_bend_bands.h.
"""
import argparse
from pathlib import Path

import numpy as np

from half_piece_curve import (DRIVE_SHIFT, EDGE_NEIGHBOUR, EDGE_PIECES, PIECE_EDGES, RASTER_STEP, SPREADS, STRAIGHT_POINTS,
	bend_lane, bend_path, drive_lane_ends, lane, straight_drive_lane)
from half_piece_sprites import BAND_HALF_WIDTH, piece_line
from road_scene import point_asphalt
from pair_caps import CAP_LAMPS, OPEN_KINDS, PAIRS, PARTNER_DRAWINGS, between_centrelines, cap_asphalt, cap_cases, cap_lampless, second_end
from strip_spills import open_line, strip_ends, strip_lines

ROOT = Path(__file__).resolve().parents[2]
PIECES = ("upper", "lower", "left", "right")
OPPOSITE = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
# The RoadPieceDriveEnd values before Fallback and Open, each as its C++ name and half_piece_curve's end kind.
END_KINDS = (("Diagonal", "diagonal"), ("Square", "square"), ("IntoStraight", "straight"), ("IntoV", "v"))
# Each RoadPieceEnd in its C++ order, with the shape a strip draws it with (strip_ends), None for a lone piece's stock
# corner, which draws no strip.
PIECE_END_SHAPES = (("RunOn", "diagonal"), ("Diagonal", "diagonal"), ("Taper", "square"), ("Open", "open"),
	("IntoStraight", "straight"), ("IntoV", "v"), ("Capped", "capped"), ("CappedThrough", "capped"), ("StockCorner", None))
# The sprite families a strip's piece sprite lies in, in RoadPieceFamily order, each grass then paved.
PIECE_FAMILIES = ("SPR_ROAD_HALF_PIECES", "SPR_ROAD_HALF_PIECE_V", "SPR_ROAD_HALF_PIECE_SQUARE", "SPR_ROAD_HALF_PIECE_OPEN",
	"SPR_ROAD_JUNCTION_PIECE", "SPR_ROAD_JUNCTION_PIECE_SPREAD")
# The table ends past them: a diagonal end that does not run on, eased onto the stock lane, and an open one, where no road
# meets its edge, which stops inside the drawn cap and turns back there (DESIGN.md Diagonal roads).
TABLE_ENDS = (*(kind for _, kind in END_KINDS), "fallback", "open")
# The end pairs a piece drives, first edge then second: run on at both, a lone pair's stock corner ways, a spread or a
# fallback at either end of a piece running on at the other, and a fallback at both on a pair piece that runs on at
# neither.
LANE_KINDS = (("diagonal", "diagonal"), ("square", "square"), ("straight", "diagonal"), ("diagonal", "straight"),
	("v", "diagonal"), ("diagonal", "v"), ("fallback", "diagonal"), ("diagonal", "fallback"), ("fallback", "fallback"),
	("fallback", "straight"), ("straight", "fallback"), ("fallback", "v"), ("v", "fallback"), ("open", "diagonal"),
	("diagonal", "open"), ("open", "fallback"), ("fallback", "open"), ("open", "straight"), ("straight", "open"), ("open", "v"),
	("v", "open"))
# The far end of an element on a junction tile, whose end at the joint is a fallback (DESIGN.md Diagonal roads, Junctions).
FAR_KINDS = ("diagonal", "straight", "v", "fallback", "open")
# Frames a junction turn's C++ table holds, the end marker included.
JUNCTION_FRAMES = 40
# Points each lane keeps back from where two crossing lanes meet, for the turn's curve between them.
TURN_CUT = 3
# RoadVehicleDrivingSide order.
SIDES = ("left", "right")
# Frames a C++ table holds, the end marker included.
FRAMES = 24
# Control reach of the U-turn's Bezier along each lane's heading, short enough to keep the loop on the tile.
U_TURN_REACH = 4.0

Point = tuple[int, int]


def near_lane(candidates: list[Point], reference: np.ndarray) -> Point:
	"""The candidate drive point nearest the lane samples @p reference."""
	return min(candidates, key=lambda c: float(np.min(np.hypot(*(reference - DRIVE_SHIFT - np.array(c)).T))))


def split_hops(points: list[Point], reference: np.ndarray) -> list[Point]:
	"""@p points with a point added inside each hop of 2 units, the one of the hop's middle cells nearest the lane."""
	result = [points[0]]
	for point in points[1:]:
		last = result[-1]
		dx, dy = point[0] - last[0], point[1] - last[1]
		if max(abs(dx), abs(dy)) > 1:
			xs = {last[0] + dx // 2, last[0] + (dx + 1) // 2} if dx % 2 else {last[0] + dx // 2}
			ys = {last[1] + dy // 2, last[1] + (dy + 1) // 2} if dy % 2 else {last[1] + dy // 2}
			result.append(near_lane([(x, y) for x in xs for y in ys], reference))
		result.append(point)
	return result


def open_far(ends: tuple[str, str], end: int) -> str:
	"""The far kind open_line draws for a lane whose end @p end is open: a spread as drawn, else run on."""
	far = ends[1 - end]
	return far if far in SPREADS else "diagonal"


def drive_asphalt(line, points: list[Point]) -> np.ndarray:
	"""Which drive @p points stand on @p line's drawn asphalt."""
	tile = np.array(points, float) + DRIVE_SHIFT
	return point_asphalt(line, tile[:, 0], tile[:, 1])


def right_lane(piece: str, forward: bool, ends: tuple[str, str]) -> list[Point]:
	"""The right-hand lane's drive points with hops of at most a unit. An open end keeps only the points on the drawn
	asphalt before its cap, so a turn back there stays on the road."""
	if "open" in ends:
		end = ends.index("open")
		run_ends = ("diagonal" if end == 0 else ends[0], "diagonal" if end == 1 else ends[1])
		points = right_lane(piece, forward, run_ends)
		on_road = list(drive_asphalt(open_line(piece, end, open_far(ends, end)), points))
		# The lane's last points run into the open end when it heads there, else its first ones come out of it.
		if (end == 1) != forward:
			points, on_road = points[::-1], on_road[::-1]
		while not on_road[-1]:
			points, on_road = points[:-1], on_road[:-1]
		return points if (end == 1) == forward else points[::-1]
	if any(kind in SPREADS for kind in ends):
		spread_first, spread_second = (kind if kind in SPREADS else "diagonal" for kind in ends)
		spread_ends = (spread_first, spread_second)
		reference, _, _ = bend_lane(bend_path(piece, spread_ends), forward)
	else:
		reference, _ = lane(piece, (ends[0] == "square", ends[1] == "square"), forward, RASTER_STEP)
	return split_hops(drive_lane_ends(piece, ends, forward), reference)


def side_lane(side: str, piece: str, forward: bool, ends: tuple[str, str]) -> list[Point]:
	"""A lane in either drive side: left-hand traffic drives the right-hand lane of the way back, the other way."""
	if side == "right":
		return right_lane(piece, forward, ends)
	return right_lane(piece, not forward, ends)[::-1]


def straight_side_lane(side: str, entry: int, bends: tuple[str | None, str | None]) -> list[Point]:
	"""A straight road's lane entering by edge @p entry, with @p bends at the entry and the exit edge."""
	if side == "right":
		return straight_drive_lane(entry, bends)
	return straight_drive_lane(entry ^ 2, bends[::-1])[::-1]


def bend_band(edge: int, piece: str) -> list[int]:
	"""Drive points of a straight road tile in the drawn road of the bend @p piece across its edge @p edge spreads into
	it, a bit per x in a row per y: within the asphalt's half width of the bent centreline."""
	piece_end = [PIECE_EDGES[piece][end] ^ 2 for end in (0, 1)].index(edge)
	ends = ("straight", "diagonal") if piece_end == 0 else ("diagonal", "straight")
	centre = bend_path(piece, ends).points - np.array(EDGE_NEIGHBOUR[PIECE_EDGES[piece][piece_end]])
	rows = []
	for y in range(16):
		row = 0
		for x in range(16):
			if float(np.min(np.hypot(*(centre - (x + DRIVE_SHIFT, y + DRIVE_SHIFT)).T))) <= BAND_HALF_WIDTH:
				row |= 1 << x
		rows.append(row)
	return rows


def walk(start: Point, end: Point) -> list[Point]:
	"""Points from beside @p start to @p end in steps of a unit, diagonal first."""
	points = []
	x, y = start
	while (x, y) != end:
		x += int(np.sign(end[0] - x))
		y += int(np.sign(end[1] - y))
		points.append((x, y))
	return points


def u_turn(arriving: list[Point], leaving: list[Point]) -> list[Point]:
	"""Points from beside the last of @p arriving to the first of @p leaving along a Bezier between their headings,
	kept on the tile."""
	start, end = np.array(arriving[-1], float), np.array(leaving[0], float)
	# A lane cut short by an open end holds as few as 2 points.
	heading_in = np.array(arriving[-1], float) - np.array(arriving[-min(3, len(arriving))], float)
	heading_out = np.array(leaving[min(2, len(leaving) - 1)], float) - np.array(leaving[0], float)
	# A lane an open end cuts to one point beside a spread has no heading to bend from.
	if not (np.any(heading_in) and np.any(heading_out)):
		return walk(arriving[-1], leaving[0])
	heading_in /= np.linalg.norm(heading_in)
	heading_out /= np.linalg.norm(heading_out)
	controls = [start, start + U_TURN_REACH * heading_in, end - U_TURN_REACH * heading_out, end]
	t = np.linspace(0, 1, 256)[:, None]
	curve = (1 - t)**3 * controls[0] + 3 * (1 - t)**2 * t * controls[1] + 3 * (1 - t) * t**2 * controls[2] + t**3 * controls[3]
	# A point is cut each time the curve has moved a unit on either axis, so a slant steps diagonally, never in a zigzag.
	path: list[Point] = [arriving[-1]]
	cut = start
	for sample in np.clip(curve, 0, 15):
		if np.max(np.abs(sample - cut)) < 1 and not np.array_equal(sample, curve[-1].clip(0, 15)):
			continue
		cut = sample
		x, y = np.rint(sample).astype(int)
		path += walk(path[-1], (int(x), int(y)))
	path += walk(path[-1], leaving[0])
	return path[1:]


def turn_edge(piece: str, forward: bool) -> int:
	"""The edge a way along @p piece leaves by."""
	first, second = PIECE_EDGES[piece]
	return second if forward else first


def u_turn_way(piece: str, edge: int) -> tuple[str, bool]:
	"""The other piece of a pair and its way after turning at @p edge: the way entering by the edge that shares a
	corner with @p edge."""
	other = OPPOSITE[piece]
	first, second = PIECE_EDGES[other]
	entry = first if second == (edge + 2) % 4 else second
	return other, entry == first


def emit(name: str, points: list[Point], frames: int = FRAMES) -> str:
	if len(points) >= frames:
		raise SystemExit(f"{name}: {len(points)} points, the table holds {frames - 1} and its end marker")
	if any(not (0 <= x <= 15 and 0 <= y <= 15) for x, y in points):
		raise SystemExit(f"{name}: a point off the tile")
	steps = [max(abs(b[0] - a[0]), abs(b[1] - a[1])) for a, b in zip(points, points[1:])]
	if steps and (max(steps) > 1 or min(steps) == 0):
		raise SystemExit(f"{name}: a step that stands still or hops")
	body = ", ".join(f"{{{x}, {y}}}" for x, y in points)
	return f"{{{len(points)}, {{{{{body}}}}}}}"


def chebyshev(a: Point, b: Point) -> int:
	return max(abs(a[0] - b[0]), abs(a[1] - b[1]))


def junction_turn(arriving: list[Point], leaving: list[Point]) -> list[Point]:
	"""The extra track of a junction tile: along @p arriving towards the joint, a curve onto @p leaving, then along it out.
	Lanes that cross on the tile turn where they meet, TURN_CUT points back on each, else the curve swings out to the
	joint's edge and back, as a U-turn does."""
	half_a, half_b = len(arriving) // 2, len(leaving) - len(leaving) // 2
	gap, i, j = min((chebyshev(arriving[i], leaving[j]), -i, j) for i in range(half_a, len(arriving)) for j in range(half_b))
	i = -i
	cut = TURN_CUT if gap <= 2 else 0
	kept_in = arriving[:max(3, i - cut + 1)]
	kept_out = leaving[max(0, min(len(leaving) - 3, j + cut)):]
	return kept_in + u_turn(kept_in, kept_out) + kept_out[1:]


def junction_lanes(side: str) -> tuple[dict, dict]:
	"""Every junction turn in drive side @p side: mixed tiles by piece, the piece's end at the joint, way (0 in along the
	straight) and far kind, V tiles by joint edge, way (0 from the first piece of EDGE_PIECES) and both far kinds."""
	def piece_lane(piece: str, joint_end: int, far: str, towards_joint: bool) -> list[Point]:
		ends = ["fallback", "fallback"]
		ends[1 - joint_end] = far
		forward = (joint_end == 1) == towards_joint
		return side_lane(side, piece, forward, (ends[0], ends[1]))

	mixed = {}
	for piece in PIECES:
		for joint_end in (0, 1):
			joint = PIECE_EDGES[piece][joint_end]
			far_straight = joint ^ 2
			for far in FAR_KINDS:
				straight_in = straight_side_lane(side, far_straight, (None, None))
				straight_out = straight_side_lane(side, joint, (None, None))
				# Left-hand traffic drives the right-hand path of the other way, backwards.
				if side == "right":
					mixed[piece, joint_end, 0, far] = junction_turn(straight_in, piece_lane(piece, joint_end, far, False))
					mixed[piece, joint_end, 1, far] = junction_turn(piece_lane(piece, joint_end, far, True), straight_out)
	v = {}
	for joint in range(4):
		first, second = EDGE_PIECES[joint]
		ends_first = PIECE_EDGES[first].index(joint)
		ends_second = PIECE_EDGES[second].index(joint)
		for far_first in FAR_KINDS:
			for far_second in FAR_KINDS:
				if side == "right":
					v[joint, 0, far_first, far_second] = junction_turn(piece_lane(first, ends_first, far_first, True), piece_lane(second, ends_second, far_second, False))
					v[joint, 1, far_first, far_second] = junction_turn(piece_lane(second, ends_second, far_second, True), piece_lane(first, ends_first, far_first, False))
	if side == "left":
		right_mixed, right_v = junction_lanes("right")
		mixed = {(p, e, w, f): right_mixed[p, e, 1 - w, f][::-1] for (p, e, w, f) in right_mixed}
		v = {(j, w, a, b): right_v[j, 1 - w, a, b][::-1] for (j, w, a, b) in right_v}
	return mixed, v


def joint_checks() -> None:
	"""Every chain across a junction's joint hops at most 2 units, as an eased fallback end may: the stock straight lane and every piece lane meeting
	it, at any far end, into each of those across, with the pieces there ending as fallbacks, or diagonal where the line
	runs on through the joint."""
	for side in SIDES:
		for joint in range(4):
			for joint_kind in ("fallback", "diagonal"):
				def at_edge(edge: int, leaving: bool) -> list[tuple[str, list[Point]]]:
					paths = [("straight", straight_side_lane(side, edge ^ 2 if leaving else edge, (None, None)))]
					for piece in EDGE_PIECES[edge]:
						end = PIECE_EDGES[piece].index(edge)
						for far in FAR_KINDS:
							ends = [joint_kind, joint_kind]
							ends[1 - end] = far
							if tuple(ends) not in LANE_KINDS:
								continue
							forward = (end == 1) == leaving
							paths.append((f"{piece} {tuple(ends)}", side_lane(side, piece, forward, (ends[0], ends[1]))))
					return paths
				shift = np.array(EDGE_NEIGHBOUR[joint], int)
				for name_out, out in at_edge(joint, True):
					for name_in, into in at_edge(joint ^ 2, False):
						into_x, into_y = (int(c) for c in np.array(into[0]) + shift)
						step = chebyshev(out[-1], (into_x, into_y))
						if step > 2:
							raise SystemExit(f"{side} joint {joint} {joint_kind}: {name_out} {out[-1]} into {name_in} {into[0]}: a step of {step}")


def nested(dims: list[range], cell) -> str:
	"""A C++ initialiser over @p dims, each innermost cell from @p cell called with the indices."""
	def level(prefix: tuple) -> str:
		if len(prefix) == len(dims):
			return cell(*prefix)
		return "{" + ", ".join(level(prefix + (i,)) for i in dims[len(prefix)]) + "}"
	return level(())


def straight_bends(edge: int) -> tuple[str | None, ...]:
	"""A straight road's bend kinds at its edge @p edge: none, then each piece across it in track order."""
	return (None, *EDGE_PIECES[edge ^ 2])


def drawn_line(piece: str, kind: tuple[str, str]):
	"""The centreline piece @p piece draws for lane kind @p kind on a pair tile: an open end's cap, a fallback beside a
	run-on end square (the narrower taper, the Taper end kind unless a diagonal crosses), else run on."""
	if "open" in kind:
		end = kind.index("open")
		return open_line(piece, end, open_far(kind, end))
	ends = tuple("square" if end == "fallback" and kind.count("diagonal") == 1 else end for end in kind)
	return piece_line(piece, tuple("diagonal" if end == "fallback" else end for end in ends))


def pair_cap_kind(kinds: list[tuple[str, str]], ends: tuple[int, int]) -> str | None:
	"""The joined cap PairCapIndex draws at a pair's end, from each piece's lane kind: both open there, or one open there
	and the other open at neither end, named with the other's drawn ends as drawn_line draws them, the cap's end first
	(DESIGN.md Diagonal roads)."""
	opens = [tuple(end == "open" for end in kind) for kind in kinds]
	here = (opens[0][ends[0]], opens[1][ends[1]])
	if all(here):
		return "both"
	for index, kind in enumerate(("first", "second")):
		if here[index] and not any(opens[1 - index]):
			partner = kinds[1 - index]
			drawn = tuple(("square" if partner.count("diagonal") == 1 else "diagonal") if end == "fallback" else end for end in partner)
			return f"{kind} {drawn[ends[1 - index]]} {drawn[1 - ends[1 - index]]}"
	return None


def pair_u_turn_checks(lanes: dict) -> None:
	"""Every U-turn at a pair's end, own end open or a fallback, onto any partner lane, stays on its carriageways' asphalt
	and the joined cap's. Two uncapped layouts a player builds on purpose are counted apart, not failed: a turn at the
	vehicle's own fallback end, and a Z tile, whose carriageways are open at opposite ends."""
	pair_kinds = [k for k, kind in enumerate(LANE_KINDS) if "square" not in kind]
	accepted = {"own fallback end": [0, 0, 0], "Z tile": [0, 0, 0]}
	capped = 0
	for pair_index, pair in enumerate(PAIRS):
		for end in (0, 1):
			ends = (end, second_end(pair, end))
			for arriving in (0, 1):
				piece, other = pair[arriving], pair[1 - arriving]
				forward = ends[arriving] == 1
				other_piece, other_forward = u_turn_way(piece, turn_edge(piece, forward))
				assert other_piece == other
				for k in pair_kinds:
					own_end = LANE_KINDS[k][ends[arriving]]
					if own_end not in ("open", "fallback"):
						continue
					for other_k in pair_kinds:
						kinds = [LANE_KINDS[k], LANE_KINDS[other_k]]
						if arriving:
							kinds.reverse()
						opens = tuple(tuple(e == "open" for e in kind) for kind in kinds)
						cap = pair_cap_kind(kinds, ends)
						for side in SIDES:
							arriving_lane = lanes[side, piece, forward, k]
							leaving_lane = lanes[side, other, other_forward, other_k]
							shifted = np.array(arriving_lane, float) + DRIVE_SHIFT
							# A pair piece carries only the way whose lane runs on its outer side, away from the median.
							if between_centrelines(pair_index, end, shifted[:, 0], shifted[:, 1]).mean() > 0.5:
								continue
							if own_end == "open" or LANE_KINDS[other_k][0 if other_forward else 1] == "open":
								turn = walk(arriving_lane[-1], leaving_lane[0])
							else:
								turn = u_turn(arriving_lane, leaving_lane)
							tile = np.array(turn, float) + DRIVE_SHIFT
							on_road = np.zeros(len(turn), bool)
							for line_piece, kind in zip(pair, kinds):
								# A one-sided cap's scene draws its ending carriageway, the game leaves its piece out.
								if cap is not None and cap != "both" and cap.split()[0] == ("first", "second")[pair.index(line_piece)]:
									continue
								on_road |= point_asphalt(drawn_line(line_piece, kind), tile[:, 0], tile[:, 1])
							if cap is not None:
								on_road |= cap_asphalt(pair_index, end, cap, tile[:, 0], tile[:, 1])
							off = int((~on_road).sum())
							if own_end == "open" and cap is not None:
								capped += 1
								if off:
									raise SystemExit(f"u-turn {side} {pair} cap at {end} {cap} from {piece} {kinds} leaves the asphalt: {turn}")
								continue
							if off == 0:
								continue
							if own_end == "fallback":
								case = "own fallback end"
							elif any(opens[1 - arriving]):
								case = "Z tile"
							else:
								raise SystemExit(f"u-turn {side} {pair} at {end} from {piece} {kinds} has no cap and leaves the asphalt: {turn}")
							counts = accepted[case]
							counts[0] += 1
							counts[1] = min(counts[1] or off, off)
							counts[2] = max(counts[2], off)
	named = ", ".join(f"{case} {n} turns {low}..{high} points off" for case, (n, low, high) in accepted.items())
	print(f"pair u-turns: {capped} capped on asphalt; uncapped, accepted: {named}")


def header() -> str:
	kinds = range(len(LANE_KINDS))
	ways = (True, False)
	lanes = {(side, piece, forward, k): side_lane(side, piece, forward, LANE_KINDS[k])
		for side in SIDES for piece in PIECES for forward in ways for k in kinds}
	# A lane never steps back or sideways against its run, an eased fallback end included.
	for key, points in lanes.items():
		heading = np.subtract(points[-1], points[0])
		if any(np.dot(np.subtract(b, a), heading) <= 0 for a, b in zip(points, points[1:])):
			raise SystemExit(f"lane {key} steps back: {points}")

	# A turn back at an open end stays on the asphalt drawn before its cap.
	for (side, piece, forward, k), points in lanes.items():
		end = 1 if forward else 0
		if LANE_KINDS[k][end] != "open":
			continue
		turn = walk(points[-1], lanes[side, piece, not forward, k][0])
		if not all(drive_asphalt(open_line(piece, end, open_far(LANE_KINDS[k], end)), turn)):
			raise SystemExit(f"turn {side} {piece} {forward} {LANE_KINDS[k]} leaves the asphalt: {turn}")

	pair_u_turn_checks(lanes)

	def lane_cell(s: int, p: int, w: int, k: int) -> str:
		return emit(f"{SIDES[s]} {PIECES[p]} {w} {LANE_KINDS[k]}", lanes[SIDES[s], PIECES[p], ways[w], k])

	def turn_cell(s: int, p: int, w: int, k: int) -> str:
		arriving = lanes[SIDES[s], PIECES[p], ways[w], k]
		leaving = lanes[SIDES[s], PIECES[p], not ways[w], k]
		return emit(f"turn {SIDES[s]} {PIECES[p]} {w}", walk(arriving[-1], leaving[0]))

	def u_turn_cell(s: int, p: int, w: int, k: int, other_k: int) -> str:
		other, other_forward = u_turn_way(PIECES[p], turn_edge(PIECES[p], ways[w]))
		arriving = lanes[SIDES[s], PIECES[p], ways[w], k]
		leaving = lanes[SIDES[s], other, other_forward, other_k]
		# At an open end the turn crosses along the caps and the joined cap between them (pair_caps.py).
		if LANE_KINDS[k][1 if ways[w] else 0] == "open" or LANE_KINDS[other_k][0 if other_forward else 1] == "open":
			return emit(f"u-turn {SIDES[s]} {PIECES[p]} {w}", walk(arriving[-1], leaving[0]))
		return emit(f"u-turn {SIDES[s]} {PIECES[p]} {w}", u_turn(arriving, leaving))

	def kind_cell(a: int, b: int) -> str:
		pair = (TABLE_ENDS[a], TABLE_ENDS[b])
		return str(LANE_KINDS.index(pair)) if pair in LANE_KINDS else "HALF_PIECE_NO_LANE"

	def straight_cell(s: int, entry: int, a: int, b: int) -> str:
		bends = (straight_bends(entry)[a], straight_bends(entry ^ 2)[b])
		points = straight_side_lane(SIDES[s], entry, bends)
		if len(points) != STRAIGHT_POINTS:
			raise SystemExit(f"straight {SIDES[s]} {entry} {bends}: {len(points)} points")
		return emit(f"straight {SIDES[s]} {entry} {bends}", points)

	def straight_turn_cell(s: int, entry: int, a: int, b: int) -> str:
		bends = (straight_bends(entry)[a], straight_bends(entry ^ 2)[b])
		arriving = straight_side_lane(SIDES[s], entry, bends)
		leaving = straight_side_lane(SIDES[s], entry ^ 2, bends[::-1])
		return emit(f"straight turn {SIDES[s]} {entry} {bends}", walk(arriving[-1], leaving[0]))

	joint_checks()
	junctions = {side: junction_lanes(side) for side in SIDES}
	for side, (mixed, v) in junctions.items():
		for key, points in [*mixed.items(), *v.items()]:
			emit(f"junction {side} {key}", points, JUNCTION_FRAMES)

	def mixed_cell(s: int, p: int, e: int, w: int, f: int) -> str:
		return emit(f"junction {SIDES[s]} {PIECES[p]}", junctions[SIDES[s]][0][PIECES[p], e, w, FAR_KINDS[f]], JUNCTION_FRAMES)

	def v_cell(s: int, j: int, w: int, a: int, b: int) -> str:
		return emit(f"junction {SIDES[s]} V {j}", junctions[SIDES[s]][1][j, w, FAR_KINDS[a], FAR_KINDS[b]], JUNCTION_FRAMES)

	far_count = len(FAR_KINDS)
	far_index = ", ".join(str(FAR_KINDS.index(kind)) if kind in FAR_KINDS else "0" for kind in TABLE_ENDS)
	sides, pieces, way_range, edges = range(len(SIDES)), range(len(PIECES)), range(len(ways)), range(4)
	count = len(LANE_KINDS)
	table_end_count = len(TABLE_ENDS)
	drive_end_names = (*(name for name, _ in END_KINDS), "Fallback", "Open")
	enum_lines = "\n".join(f"static_assert(to_underlying(RoadPieceDriveEnd::{name}) == {i});" for i, name in enumerate(drive_end_names))
	return f"""/* Written by tools/roadset/half_piece_tables.py from half_piece_curve.py. Rerun it, never edit this file. */

#ifndef TABLE_ROAD_HALF_PIECE_LANES_H
#define TABLE_ROAD_HALF_PIECE_LANES_H

{enum_lines}
static_assert(to_underlying(RoadPieceDriveEnd::End) == {table_end_count});

/** Frames a piece drive table holds, its end marker included. */
static constexpr uint HALF_PIECE_TABLE_FRAMES = {FRAMES};
/** The end pairs a piece drives, each a lane kind. */
static constexpr uint HALF_PIECE_LANE_KINDS = {count};
/** An end pair no piece drives. */
static constexpr uint8_t HALF_PIECE_NO_LANE = 0xFF;
/** Frames of a straight road's lane, bent or not. */
static constexpr uint STRAIGHT_LANE_FRAMES = {STRAIGHT_POINTS};

/** Drive points on a tile, in driving order. */
struct HalfPiecePoints {{
	uint8_t count;
	std::array<RoadDriveEntry, HALF_PIECE_TABLE_FRAMES - 1> points;
}};

/** Whether a lane kind keeps the both-run-on lane's frame count, so an end change swaps it under a part in place. */
static constexpr bool _half_piece_lane_same_frames[{count}] = {{{", ".join("true" if kind[0] in ("diagonal", "straight", "v") and kind[1] in ("diagonal", "straight", "v") else "false" for kind in LANE_KINDS)}}};

/** The lane kind of a piece by its table end at its first and at its second edge, else HALF_PIECE_NO_LANE. */
static constexpr uint8_t _half_piece_lane_kind[{table_end_count}][{table_end_count}] = {nested([range(table_end_count), range(table_end_count)], kind_cell)};

/**
 * Each piece's lane by drive side, piece from TRACK_UPPER, way (0 from the piece's first edge to its second, 1 back),
 * and lane kind. Edges as ROAD_HALF_PIECE_EDGES.
 */
static constexpr HalfPiecePoints _half_piece_lanes[2][4][2][{count}] = {nested([sides, pieces, way_range, kinds], lane_cell)};

/** The turn back at the edge a way leaves by, onto the same piece's other way, indexed as _half_piece_lanes. */
static constexpr HalfPiecePoints _half_piece_turns[2][4][2][{count}] = {nested([sides, pieces, way_range, kinds], turn_cell)};

/**
 * The U-turn at the edge a way leaves by onto the other piece of a pair, by drive side, piece, way, the lane kind of
 * the piece, then that of the other piece.
 */
static constexpr HalfPiecePoints _half_piece_u_turns[2][4][2][{count}][{count}] = {nested([sides, pieces, way_range, kinds, kinds], u_turn_cell)};

/**
 * A straight road's lane by drive side, the edge it enters by (DiagDirection), and the bend a piece spreads into it at
 * that edge and at the edge it leaves by: 0 none, else 1 + which of the pieces meeting the edge, in track order.
 */
static constexpr HalfPiecePoints _straight_bent_lanes[2][4][3][3] = {nested([sides, edges, range(3), range(3)], straight_cell)};

/** The turn back at the edge a straight road's lane leaves by, onto its other way, indexed as _straight_bent_lanes. */
static constexpr HalfPiecePoints _straight_bent_turns[2][4][3][3] = {nested([sides, edges, range(3), range(3)], straight_turn_cell)};

/** Frames a junction turn's table holds, its end marker included. */
static constexpr uint JUNCTION_TABLE_FRAMES = {JUNCTION_FRAMES};
/** Far end kinds of a junction element's piece: diagonal, straight, V, fallback. */
static constexpr uint JUNCTION_FAR_KINDS = {far_count};

/** Drive points of a junction turn, in driving order. */
struct JunctionPoints {{
	uint8_t count;
	std::array<RoadDriveEntry, JUNCTION_TABLE_FRAMES - 1> points;
}};

/** The far end kind of a junction element's piece by its table end at that edge, a square end never being one. */
static constexpr uint8_t _junction_far_kind[{table_end_count}] = {{{far_index}}};

/**
 * The extra track of a mixed junction tile (DESIGN.md Diagonal roads, Junctions), by drive side, piece from TRACK_UPPER,
 * the piece's end at the joint (0 its first edge), way (0 in along the straight, 1 in along the piece) and the far end
 * kind of the piece: diagonal, straight, V or fallback.
 */
static constexpr JunctionPoints _junction_mixed_turns[2][4][2][2][{far_count}] = {nested([sides, pieces, range(2), range(2), range(far_count)], mixed_cell)};

/**
 * The extra track of a V junction tile, by drive side, joint edge (DiagDirection), way (0 in along the first piece of
 * the two meeting the joint, in track order), then the far end kind of the first and of the second piece.
 */
static constexpr JunctionPoints _junction_v_turns[2][4][2][{far_count}][{far_count}] = {nested([sides, edges, range(2), range(far_count), range(far_count)], v_cell)};

#endif /* TABLE_ROAD_HALF_PIECE_LANES_H */
"""


def band_rows(inside: np.ndarray) -> str:
	"""A drive point mask, indexed [y][x], as a C++ row per y with bit x set."""
	return "{" + ", ".join(f"0x{sum(1 << x for x in range(16) if inside[y, x]):04X}" for y in range(16)) + "}"


def drive_grid() -> tuple[np.ndarray, np.ndarray]:
	"""Each drive point's tile point, indexed [y][x]."""
	ys, xs = np.mgrid[0:16, 0:16]
	return xs + DRIVE_SHIFT, ys + DRIVE_SHIFT


def piece_bands_header() -> str:
	"""The drawn asphalt of each piece sprite on a piece tile, for the bus sampler's check that every part on one stands
	on drawn road, read off the sprites' own rule (half_piece_sprites.py asphalt)."""
	x, y = drive_grid()
	strips = ", ".join(band_rows(point_asphalt(line, x, y)) for _, line in strip_lines())
	lone = ", ".join(band_rows(point_asphalt(piece_line(track, ("square", "square")), x, y)) for track in PIECES)
	caps = ", ".join(band_rows(cap_asphalt(pair, end, kind, x, y)) for pair in range(len(PAIRS)) for end in (0, 1) for kind in OPEN_KINDS)
	# A stock straight's asphalt spans the band across its axis, the half by edge counting to the tile's middle.
	halves = []
	for edge in range(4):
		along, across = (x, y) if edge in (0, 2) else (y, x)
		near = along <= 8 if edge in (0, 3) else along >= 8
		halves.append(band_rows(near & (np.abs(across - 8) <= BAND_HALF_WIDTH)))
	return f"""/* Written by tools/roadset/half_piece_tables.py from half_piece_sprites.py. Rerun it, never edit this file. */

#ifndef TABLE_ROAD_PIECE_BANDS_H
#define TABLE_ROAD_PIECE_BANDS_H

/** Paved strips a piece tile draws from, in strip order (RoadPieceStrip). */
static constexpr uint ROAD_PIECE_BAND_STRIPS = {len(strip_lines())};

/** The drive points inside each piece sprite's drawn asphalt, by strip (RoadPieceStrip): per y a row with bit x set. */
static constexpr uint16_t _road_piece_bands[ROAD_PIECE_BAND_STRIPS][16] = {{{strips}}};

/** The drive points inside a lone piece's stock corner asphalt, by track from TRACK_UPPER. */
static constexpr uint16_t _road_lone_piece_bands[4][16] = {{{lone}}};

/** The drive points a pair's joined cap adds to its carriageways' asphalt, by PairCapIndex. */
static constexpr uint16_t _road_pair_cap_bands[{len(PAIRS) * 2 * len(OPEN_KINDS)}][16] = {{{caps}}};

/** The drive points inside a stock straight's asphalt on the half at each edge (DiagDirection). */
static constexpr uint16_t _road_straight_half_bands[4][16] = {{{", ".join(halves)}}};

#endif /* TABLE_ROAD_PIECE_BANDS_H */
"""


def drawn_shapes(first: str, second: str) -> tuple[str, str]:
	"""The strip shapes that draw a piece whose ends have shapes @p first and @p second. When one end spreads into a V or
	a straight, the other end draws diagonal unless it is open or capped. An open end whose other end is capped draws
	the open strip whose far end is the joint."""
	def at(end: int, shape: str, far: str) -> tuple[str, str]:
		return (shape, far) if end == 0 else (far, shape)
	ends = (first, second)
	for spread in ("v", "straight"):
		if spread in ends:
			end = 1 if second == spread else 0
			other = ends[1 - end]
			return at(end, spread, other if other in ("open", "capped") else "diagonal")
	if "capped" in ends and "open" in ends:
		return at(ends.index("open"), "open", "joint")
	return ends


def piece_strips_header() -> str:
	"""The strip, and so the piece sprite, each piece draws by its end kinds, and each strip's sprite family, place and
	open end, so the game picks sprites from the same list the sprites are drawn from (strip_ends)."""
	strips = strip_ends()
	index = {item: i for i, item in enumerate(strips)}
	def strip(first: int, second: int, track: str) -> str:
		a, b = PIECE_END_SHAPES[first][1], PIECE_END_SHAPES[second][1]
		item = (track, drawn_shapes(a, b)) if a is not None and b is not None else None
		return str(index[item]) if item in index else "ROAD_PIECE_NO_STRIP"
	kinds = range(len(PIECE_END_SHAPES))
	table = nested([kinds, kinds], lambda a, b: "{" + ", ".join(strip(a, b, track) for track in PIECES) + "}")

	def partner(first: int, second: int, near: int) -> str:
		a, b = PIECE_END_SHAPES[first][1], PIECE_END_SHAPES[second][1]
		if a is None or b is None:
			return "UINT8_MAX"
		drawn = drawn_shapes(a, b)
		return str(PARTNER_DRAWINGS.index(drawing)) if (drawing := (drawn[near], drawn[1 - near])) in PARTNER_DRAWINGS else "UINT8_MAX"
	partners = nested([kinds, kinds], lambda a, b: "{" + ", ".join(partner(a, b, near) for near in (0, 1)) + "}")
	families = []
	counts = [0] * len(PIECE_FAMILIES)
	for track, ends in strips:
		if "open" in ends:
			family = 3
		elif "capped" in ends:
			family = 5 if "straight" in ends else 4
		elif "v" in ends:
			family = 1
		elif ends in (("square", "diagonal"), ("diagonal", "square")):
			family = 2
		else:
			family = 0
		families.append(f"{{{family}, {counts[family]}}}")
		counts[family] += 1
	names = ", ".join(PIECE_FAMILIES)
	lamps = ", ".join(f"{{{{0x57E, {x}, {y}}}, {{0, 0, 0}}}}" for x, y in CAP_LAMPS)
	lampless = ", ".join("true" if cap_lampless(*case) else "false" for case in cap_cases())
	end_asserts = "\n".join(f"static_assert(to_underlying(RoadPieceEnd::{name}) == {i});" for i, (name, _) in enumerate(PIECE_END_SHAPES))
	return f"""/* Written by tools/roadset/half_piece_tables.py from strip_spills.py's strip_ends. Rerun it, never edit this file. */

#ifndef TABLE_ROAD_PIECE_STRIPS_H
#define TABLE_ROAD_PIECE_STRIPS_H

{end_asserts}
static_assert(to_underlying(RoadPieceEnd::End) == {len(PIECE_END_SHAPES)});

/** A pair of end kinds no map makes. */
static constexpr uint8_t ROAD_PIECE_NO_STRIP = 0xFF;

/** The strip, in SPR_ROAD_PAVED_STRIPS order, of a piece by its RoadPieceEnd at its first and second edge and its track from TRACK_UPPER. */
static constexpr uint8_t _road_piece_strips[{len(PIECE_END_SHAPES)}][{len(PIECE_END_SHAPES)}][4] = {table};

/** Drawings of the carriageway beside a one-sided pair cap (pair_caps.py PARTNER_DRAWINGS). */
static constexpr uint PAIR_CAP_PARTNER_DRAWINGS = {len(PARTNER_DRAWINGS)};
/** A pair piece's drawing beside a one-sided cap by its RoadPieceEnd at its first and second edge and which of them meets the cap, or UINT8_MAX where no cap kind draws it. */
static constexpr uint8_t _road_pair_cap_partners[{len(PIECE_END_SHAPES)}][{len(PIECE_END_SHAPES)}][2] = {partners};

/** A pair's lamp on its median past a joined cap's nose, by PairCapIndex's pair and end (pair_caps.py CAP_LAMPS). */
static const DrawRoadTileStruct _road_pair_cap_lamps[{len(CAP_LAMPS)}][2] = {{{lamps}}};
/** Whether a cap's asphalt covers its lamp spot, so it stands no lamp, by PairCapIndex (pair_caps.py cap_lampless). */
static constexpr bool _road_pair_cap_lampless[{len(cap_cases())}] = {{{lampless}}};

/** Sprite families a strip's piece sprite lies in. */
static constexpr uint ROAD_PIECE_FAMILIES = {len(PIECE_FAMILIES)};
/** Where each family's sprites start, grass then paved. */
static const SpriteID _road_piece_families[ROAD_PIECE_FAMILIES] = {{{names}}};
/** Sprites a roadside holds in each family. */
static constexpr uint8_t _road_piece_family_sprites[ROAD_PIECE_FAMILIES] = {{{", ".join(str(c) for c in counts)}}};

/** A strip's piece sprite: its family and its place in a roadside's block there. */
struct RoadPieceStripSprite {{
	uint8_t family;
	uint8_t place;
}};

/** Each strip's piece sprite, in SPR_ROAD_PAVED_STRIPS order. */
static constexpr RoadPieceStripSprite _road_piece_strip_sprites[{len(strips)}] = {{{", ".join(families)}}};

#endif /* TABLE_ROAD_PIECE_STRIPS_H */
"""


def bands_header() -> str:
	"""The drawn road of each bent half, for the road runs census's check of where vehicle parts stand."""
	rows = nested([range(4), range(2)], lambda edge, i: "{" + ", ".join(f"0x{row:04X}" for row in bend_band(edge, EDGE_PIECES[edge ^ 2][i])) + "}")
	return f"""/* Written by tools/roadset/half_piece_tables.py from half_piece_curve.py. Rerun it, never edit this file. */

#ifndef TABLE_ROAD_BEND_BANDS_H
#define TABLE_ROAD_BEND_BANDS_H

/**
 * The drive points of a straight road tile inside the drawn road of a bend spread into it, by the tile's edge
 * (DiagDirection) and which piece across meets it, in track order: per y a row with bit x set.
 */
static constexpr uint16_t _road_bend_bands[4][2][16] = {rows};

#endif /* TABLE_ROAD_BEND_BANDS_H */
"""


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout to write into")
	parser.add_argument("--show", action="store_true", help="print the lanes and U-turns instead")
	args = parser.parse_args()
	if args.show:
		for piece in PIECES:
			for forward in (True, False):
				for name, ends in (("dg", ("diagonal", "diagonal")), ("sq", ("square", "square"))):
					points = right_lane(piece, forward, ends)
					edge = turn_edge(piece, forward)
					other, other_forward = u_turn_way(piece, edge)
					turn = u_turn(points, right_lane(other, other_forward, ends))
					print(f"{piece:5} {'fwd ' if forward else 'back'} {name} {len(points):2} {points}")
					print(f"      u-turn onto {other} {len(turn):2} {turn}")
		return
	for name, text in (("road_half_piece_lanes.h", header()), ("road_bend_bands.h", bands_header()), ("road_piece_bands.h", piece_bands_header()),
			("road_piece_strips.h", piece_strips_header())):
		target = args.jgrpp / "src/table" / name
		target.write_text(text)
		print(f"wrote {target}")


if __name__ == "__main__":
	main()
