"""A pair's joined cap as a scene (docs/design/diagonal-drawing-rewrite.md, The cast pass): where a carriageway of a
pair ends open, the asphalt joins across the median to the other carriageway, so a vehicle turning back stays on drawn
road.

The scene is the pair's two roads with one field: the end kerb runs across the median, the median's inner kerbs give
way to asphalt up to the nose, and the nose rounds the median's end. Where only one carriageway ends, it turns back as
a U round the nose into the other (u_turn_distance), and the scene draws the whole ending carriageway, which the game
then leaves out. Every term is a distance from the two roads' own fields, so the median follows a partner that
spreads. The pair tile draws the scene where it differs from its two roads drawn alone,
as casts on itself and the tiles round it. A one-sided cap is a scene per drawing of the partner (PARTNER_DRAWINGS),
so each cut fits the partner it lies over, which the joint check, made per scene, cannot see otherwise.
"""
from dataclasses import dataclass, replace
from functools import cache

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

from diagonal_junctions import (ASPHALT, BARE_SPAN, FLANK_DEPTH, KERB, PAVEMENT, GROUND, Cobbles, Painted, flat_middle,
	layered, scene_surface)
from half_piece_curve import EDGE_INWARD, EDGE_MIDPOINTS, PIECE_EDGES, SPREADS
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, DASH_FIRST, DASH_HALF_WIDTH, DASH_LENGTH, DASH_PERIOD,
	END_DASH_GAP, END_KERB, Centreline, Points, Zoomed, lit_weight, nearest_indices, piece_line, taper_across)
from road_scene import (GRADIENT_STEP, PROFILES, Field, Road, cap_along, centreline_arc, kerb_weight, paint_points)
from strip_spills import EDGE_OFFSETS, open_line

# The two pieces of each pair, first and second as PairCapIndex orders them.
PAIRS = (("upper", "lower"), ("left", "right"))
# How a carriageway open at neither end draws each end: running on, square, or spreading into a straight or a V.
PARTNER_WORDS = ("diagonal", "square", *SPREADS)
# Each drawing of the carriageway beside a one-sided cap, (end at the cap, far end): a spread end's other end draws
# diagonal (half_piece_tables.py drawn_shapes), so no tile draws a spread beside a square end or another spread.
PARTNER_DRAWINGS = tuple((near, far) for near in PARTNER_WORDS for far in PARTNER_WORDS
	if (near not in SPREADS and far not in SPREADS) or "diagonal" in (near, far))
# Which carriageways end open at the cap: both, or only the first, then only the second, the other drawn as each of
# PARTNER_DRAWINGS, since that drawing shapes the cap's kerbs and nose (PairCapIndex).
OPEN_KINDS = ("both", *(f"{side} {near} {far}" for side in ("first", "second") for near, far in PARTNER_DRAWINGS))
# The median's nose tip this far in from the end kerb, room for a turn across at END_KERB plus a lane's reach.
NOSE_GAP = 3.0
# Radius of the kerb's turn from the end kerb into the inner kerb of a carriageway that runs on.
FILLET = 1.5
# Radius of the round where a one-sided cap's U meets the running carriageway's inner kerb.
U_FILLET = 3.0
# A U's turn circle keeps at least this radius where the partner's band nearly meets the ending one.
MIN_TURN = 1.0
TILE_SIZE = 16.0
# Per tile edge, the axis across it and the side of the tile across it: the run-on tile's half plane.
EDGE_SIDES = {0: (0, -1.0), 1: (1, 1.0), 2: (0, 1.0), 3: (1, -1.0)}
# How far out past a band's kerb line its foot is read, to tell a drawn kerb from one the U opens.
FOOT_OUT = 0.3
# Step of the sample whose asphalt edge gives a U's distance to its nearest drawn kerb, under a 2x pixel.
KERB_STEP = 0.1
# The grid a U's corners are rounded on (u_rounded): step, first point and points per side, the pair tile and its ring.
ROUND_STEP = 0.1
ROUND_START = -10.0
ROUND_POINTS = 361
# The rounded field's blur in grid cells.
ROUND_SMOOTH = 1.5
# How far from a rounded corner the field is wholly rounded, then fades back to the raw field.
ROUND_FADE = (1.5, 3.0)
# Cells of edge padding round the grid, so the opening sees no corner at the grid's border.
ROUND_PAD = 40
# The median's nose turns through this share of the median's half width, so the opening keeps a narrow median.
NOSE_ROUND = 0.8
# How near another drawn kerb a U's band point gives up its own rows for that kerb's edge row, a grass edge's grey row.
BULB_EDGE_ROW = 1.0
# The share of the U's arc that takes dashes, from the ending lane's side, so none runs into the partner's own.
ARC_DASH_SHARE = 0.72
# How far past the partner's near edge, on the tile where its kerb runs straight again, an S lands on that kerb.
S_LAND = 2.0
# Step of an S's sampled kerb.
S_STEP = 0.02
# How far a pair tile corner may lie off a running partner's asphalt edge for the S to land there (corner_landing).
CORNER_REACH = 2.0


@dataclass(frozen=True, eq=False)
class Cap:
	"""One cap scene: the pair's two centrelines, first and second, and which of them ends open at the cap. cap_case
	makes each once, so it hashes by identity."""

	lines: tuple[Centreline, Centreline]
	opens: tuple[bool, bool]
	# A one-sided cap's partner: its drawing at the cap (PARTNER_WORDS) and the tile edge that end crosses.
	partner_near: str = "diagonal"
	partner_edge: int = -1


def second_end(pair: tuple[str, str], end: int) -> int:
	"""The second piece's end whose open cap lies on the first piece's end @p end cap line: the end sharing a corner."""
	first_edge = PIECE_EDGES[pair[0]][end]
	return next(index for index, edge in enumerate(PIECE_EDGES[pair[1]]) if (edge - first_edge) % 4 in (1, 3))


def open_side(open_kind: str) -> str:
	"""Which carriageways of @p open_kind end open: both, first or second."""
	return open_kind.split()[0]


@cache
def cap_case(pair_index: int, end: int, open_kind: str) -> Cap:
	"""The cap of pair @p pair_index at its first piece's end @p end, of @p open_kind, a one-sided cap's partner drawn
	as the kind says."""
	pair = PAIRS[pair_index]
	ends = (end, second_end(pair, end))
	side = open_side(open_kind)
	opens = (side != "second", side != "first")
	lines = []
	partner_near, partner_edge = "diagonal", -1
	for index, (piece, piece_end) in enumerate(zip(pair, ends)):
		if opens[index]:
			lines.append(open_line(piece, piece_end))
			continue
		_side, near, far = open_kind.split()
		drawn = (near, far) if piece_end == 0 else (far, near)
		lines.append(piece_line(piece, drawn))
		partner_near, partner_edge = near, PIECE_EDGES[piece][piece_end]
	return Cap((lines[0], lines[1]), opens, partner_near, partner_edge)


# A pair's lamp on its median past a joined cap's nose, per pair and end of its first piece.
CAP_LAMPS = ((13, 3), (3, 13), (3, 3), (13, 13))


def cap_lampless(pair_index: int, end: int, kind: str) -> bool:
	"""Whether this cap's asphalt covers its median lamp spot (CAP_LAMPS), so it stands no lamp."""
	x, y = (np.array([float(value)]) for value in CAP_LAMPS[pair_index * 2 + end])
	return bool(cap_distance(cap_case(pair_index, end, kind), x, y)[0][0] <= 0)


def cap_cases() -> list[tuple[int, int, str]]:
	"""Every cap in PairCapIndex order: per pair, per end of its first piece, the caps of OPEN_KINDS."""
	return [(pair_index, end, kind) for pair_index in range(len(PAIRS)) for end in (0, 1) for kind in OPEN_KINDS]


def round_intersect(h1: Points, h2: Points, radius: float) -> Points:
	"""The field of where both @p h1 and @p h2 are positive, its corner rounded by @p radius: exactly min(h1, h2) away
	from the corner, so the scene keeps its roads' own values there."""
	u, v = h1 - radius, h2 - radius
	rounded = radius - np.hypot(np.minimum(u, 0), np.minimum(v, 0))
	return np.where((u < 0) & (v < 0), rounded, np.minimum(h1, h2))


def inner_across(line: Centreline, other: Centreline, x: Points, y: Points) -> tuple[Points, Points]:
	"""How far tile points (@p x, @p y) lie from @p line toward @p other, and the band's distance there."""
	points = np.stack([x, y], 1)
	nearest = nearest_indices(points, line.points)
	across = ((points - line.points[nearest]) * line.normals[nearest]).sum(1)
	middle = other.points[len(other.points) // 2]
	toward = np.sign(((middle - line.points[nearest]) * line.normals[nearest]).sum(1))
	band = np.abs(across if line.taper is None else taper_across(line.taper, x, y)) - BAND_HALF_WIDTH
	return across * toward, band


@cache
def partner_side(cap: Cap) -> float:
	"""The sign of one-sided @p cap's partner normals toward its inner side, read at the cap's foot."""
	partner = cap.lines[1 - cap.opens.index(True)]
	start, foot = cap_foot(cap)
	near = nearest_indices(foot[None, :], partner.points)[0]
	return float(np.sign((start - foot) @ partner.normals[near]))


def partner_inner(cap: Cap, x: Points, y: Points) -> Points:
	"""How far tile points (@p x, @p y) lie from one-sided @p cap's partner centreline toward its inner side, the side
	facing the ending carriageway at the cap. One sign for the whole line, so a bend cannot flip it."""
	partner = cap.lines[1 - cap.opens.index(True)]
	points = np.stack([x, y], 1)
	nearest = nearest_indices(points, partner.points)
	return partner_side(cap) * ((points - partner.points[nearest]) * partner.normals[nearest]).sum(1)


@cache
def cap_foot(cap: Cap) -> tuple[np.ndarray, np.ndarray]:
	"""The open line's cap point and the other centreline's point nearest it, across the median at the cap line."""
	open_index = cap.opens.index(True)
	line = cap.lines[open_index]
	assert line.cap is not None
	start = np.array(line.cap[:2])
	other = cap.lines[1 - open_index]
	return start, other.points[nearest_indices(start[None, :], other.points)[0]]


@cache
def median_edge(cap: Cap) -> float:
	"""Half the median's width at the cap line: each band's inner edge from the line between the centrelines."""
	start, foot = cap_foot(cap)
	middle = (start + foot) / 2
	bands = [inner_across(own, partner, middle[0:1], middle[1:2])[1][0]
		for own, partner in ((cap.lines[0], cap.lines[1]), (cap.lines[1], cap.lines[0]))]
	return float(np.mean(bands))


@cache
def cap_gap(cap: Cap) -> float:
	"""How far the other centreline lies across from the open line at the cap: the median the cap's kerbs span."""
	open_index = cap.opens.index(True)
	foot = cap_foot(cap)[1]
	return float(inner_across(cap.lines[open_index], cap.lines[1 - open_index], foot[0:1], foot[1:2])[0][0])


def cap_distance(cap: Cap, x: Points, y: Points) -> tuple[Points, Points, np.ndarray, Points]:
	"""The scene's d at tile points (@p x, @p y), the nearer road's own d, each point's nearer road, and the end kerb's
	term. Off the stretch between the centrelines the scene is its roads."""
	if not all(cap.opens):
		d, own, theirs, _past = u_turn_distance(cap, x, y)
		index = cap.opens.index(True)
		nearer = np.where(own < theirs, index, 1 - index)
		return d, np.minimum(own, theirs), nearer, np.full(len(x), -np.inf)
	roads = [Road(line, PROFILES["paved"]) for line in cap.lines]
	alone = np.array([road.distance(x, y)[0] for road in roads])
	inner = [inner_across(cap.lines[index], cap.lines[1 - index], x, y) for index in (0, 1)]
	bands = np.array([band for _, band in inner])
	nearer = np.argmin(alone, 0)
	pick = np.arange(len(x))
	ends = np.array([END_KERB - cap_along(line.cap, x, y) if is_open else np.full(len(x), -np.inf)
		for line, is_open in zip(cap.lines, cap.opens)])
	open_index = cap.opens.index(True)
	end = ends[nearer, pick]
	edge = median_edge(cap)
	past_nose = -(end + NOSE_GAP)
	median = np.minimum(round_intersect(past_nose, bands[0], edge), round_intersect(past_nose, bands[1], edge))
	outer = np.max([-(BAND_HALF_WIDTH + across) for across, _ in inner], 0)
	between = (inner[0][0] >= 0) & (inner[1][0] >= 0) & (inner[open_index][0] <= cap_gap(cap))
	own = alone.min(0)
	return np.where(between, np.maximum(np.maximum(end, median), outer), own), own, nearer, end


def open_index(cap: Cap) -> int:
	return cap.opens.index(True)


def run_on(line: Centreline) -> Centreline:
	"""Open @p line with its end kerb taken off, its band run on past the cap."""
	return replace(line, open_end=False, cap=None)


def band_distance(line: Centreline, x: Points, y: Points) -> Points:
	return Road(line, PROFILES["paved"]).distance(x, y)[0]


@cache
def run_on_edge(cap: Cap) -> int:
	"""The tile edge the ending carriageway of one-sided @p cap runs on across: its edge farther from the cap."""
	line = cap.lines[open_index(cap)]
	assert line.cap is not None
	start = np.array(line.cap[:2])
	on_line = [edge for edge, middle in EDGE_MIDPOINTS.items()
		if np.min(np.hypot(*(line.points - np.array(middle)).T)) < 0.5]
	assert len(on_line) == 2, on_line
	return max(on_line, key=lambda edge: float(np.hypot(*(np.array(EDGE_MIDPOINTS[edge]) - start))))


def run_on_beyond(cap: Cap, x: Points, y: Points) -> np.ndarray:
	"""Which points lie on the tile across the ending carriageway's run-on edge, which draws that band itself."""
	axis, sign = EDGE_SIDES[run_on_edge(cap)]
	coordinate = (x, y)[axis]
	return sign * (coordinate - (TILE_SIZE if sign > 0 else 0.0)) > 0


def run_on_past(cap: Cap, field: Field) -> np.ndarray:
	"""Which points of the ending carriageway's @p field lie past the middle of its run-on edge along the line. Off its
	own tile the run-on piece spills its strip only there (strip_paint), so a point across the edge's line but short
	of its middle is drawn by no tile."""
	line = cap.lines[open_index(cap)]
	assert line.cap is not None
	middles = np.array([EDGE_MIDPOINTS[run_on_edge(cap)], line.cap[:2]])
	past, start = nearest_indices(middles, line.points)
	return (field.nearest - past) * np.sign(past - start) > 0


@dataclass(frozen=True)
class Turn:
	"""A one-sided cap's U. Its outer kerb is an S from the ending band's outer kerb onto the partner's inner kerb: a
	turn on a circle touching the outer kerb at the run-on edge, then a reverse turn tangent to the partner's kerb.
	Also how deep the first circle's centre lies in from the cap, and the radius of the median's nose."""

	tangent: np.ndarray
	normal: np.ndarray
	heading: np.ndarray
	centre: np.ndarray
	radius: float
	reverse: float
	along: float
	nose: float


@cache
def u_turn(cap: Cap) -> Turn:
	"""The S of one-sided @p cap's U. Its first circle touches the ending carriageway's outer kerb where that kerb
	crosses into the pair tile, so the run-on tile keeps its own straight kerb. The two radii add up to the way across
	to the partner's inner kerb along the normal there, read off both real lines: half each, the first small enough
	that its quarter toward the cap stays on the pair tile. The reverse turn can run on past the tile, along the
	partner's band."""
	index = open_index(cap)
	line, partner = cap.lines[index], cap.lines[1 - index]
	assert line.cap is not None
	edge = run_on_edge(cap)
	axis = EDGE_SIDES[edge][0]
	middle = np.array(EDGE_MIDPOINTS[edge], float)
	along_edge = np.zeros(2)
	along_edge[1 - axis] = 1.0
	probes = middle + np.linspace(-8, 8, 3201)[:, None] * along_edge
	toward = inner_across(line, partner, probes[:, 0], probes[:, 1])[0]
	outer = (toward < 0) & (band_distance(run_on(line), probes[:, 0], probes[:, 1]) <= 0)
	tangent = probes[outer][np.argmin(toward[outer])]
	normal = line.normals[nearest_indices(tangent[None, :], line.points)[0]]
	normal = normal * np.sign(inner_across(line, partner, *(tangent + normal)[:, None])[0][0] - np.min(toward[outer]))
	reach = np.linspace(0, 24, 2401)
	ray = tangent + reach[:, None] * normal
	short = band_distance(partner, ray[:, 0], ray[:, 1]) <= 0
	gap = float(reach[np.argmax(short)]) if short.any() else float(reach[-1])
	heading = np.array(line.cap[2:]) / np.hypot(*line.cap[2:])
	angles = np.linspace(np.pi / 2, np.pi, 91)
	quarter = np.cos(angles)[:, None] * normal - np.sin(angles)[:, None] * heading
	spread = normal + quarter
	room = np.where(spread < -1e-9, tangent / -np.minimum(spread, -1e-9),
		np.where(spread > 1e-9, (TILE_SIZE - tangent) / np.maximum(spread, 1e-9), np.inf))
	radius = max(MIN_TURN, min(gap / 2, float(room.min())))
	reverse = max(MIN_TURN, gap - radius)
	centre = tangent + radius * normal
	nose = max(MIN_TURN / 2, (min(gap, 2 * radius) - 2 * BAND_HALF_WIDTH) / 2)
	return Turn(tangent, normal, heading, centre, radius, reverse, float(cap_along(line.cap, centre[0:1], centre[1:2])[0]),
		nose)


def s_first(turn: Turn, x: Points, y: Points) -> Points:
	"""The field of a U's first turn at tile points (@p x, @p y), negative on its asphalt: the circle, then straight
	across toward the partner from the circle's far side. u_turn_raw rounds it into the partner's real kerb through
	the reverse radius, so the S ends tangent to that kerb whether the partner runs on, bends or spreads."""
	offset = np.stack([x, y], 1) - turn.tangent
	past, across = offset @ turn.heading, offset @ turn.normal
	circle = np.hypot(x - turn.centre[0], y - turn.centre[1]) - turn.radius
	beyond = np.maximum(-(past + turn.radius), turn.radius - across)
	return np.minimum(np.minimum(circle, beyond), -past)


@dataclass(frozen=True)
class Landing:
	"""Where the S of a one-sided cap lands tangent on a kerb: the point, the kerb's normal toward the grass, and whether
	it is a square partner's stock arm past the pair tile."""

	point: np.ndarray
	grass: np.ndarray
	stock: bool


@cache
def s_landing(cap: Cap) -> Landing | None:
	"""The landing of one-sided @p cap's S: on a square partner S_LAND past its near edge on the stock arm's kerb,
	where that kerb runs straight again, else corner_landing."""
	if cap.partner_near != "square":
		return corner_landing(cap)
	line = cap.lines[open_index(cap)]
	assert line.cap is not None
	middle = np.array(EDGE_MIDPOINTS[cap.partner_edge], float)
	outward = -np.array(EDGE_INWARD[cap.partner_edge], float)
	start = np.array(line.cap[:2])
	side = np.array([-outward[1], outward[0]])
	side = side * np.sign((start - middle) @ side)
	return Landing(middle + BAND_HALF_WIDTH * side + S_LAND * outward, side, True)


@cache
def corner_landing(cap: Cap) -> Landing | None:
	"""Where a running partner's inner kerb leaves the pair tile at the corner the U drives toward, the corner the facing
	cap's S lands on too, so the tongue of grass between both U's ends in one round tip there and the partner's kerb
	opens through the corner. None where that kerb bends away from the corner, and that S rounds into it."""
	partner = cap.lines[1 - open_index(cap)]
	corners = np.array([[0.0, 0.0], [TILE_SIZE, 0.0], [0.0, TILE_SIZE], [TILE_SIZE, TILE_SIZE]])
	theirs = band_distance(partner, corners[:, 0], corners[:, 1])
	inner = partner_inner(cap, corners[:, 0], corners[:, 1])
	# Traffic drives the ending carriageway against its heading into the U, toward the corner past the U's end.
	onward = (corners - cap_foot(cap)[1]) @ -u_turn(cap).heading
	near = int(np.argmax(onward))
	if abs(theirs[near]) > CORNER_REACH or inner[near] <= 0:
		return None
	nearest = nearest_indices(corners[near][None, :], partner.points)[0]
	grass = partner_side(cap) * partner.normals[nearest]
	return Landing(corners[near] - theirs[near] * grass, grass, False)


@cache
def s_kerb(cap: Cap) -> tuple[cKDTree, np.ndarray]:
	"""One-sided @p cap's S kerb onto its landing (s_landing), sampled every S_STEP: the turn circle from where it leaves
	the ending band, then a reverse turn touching it and tangent to the landing's kerb there. Also each sample's normal
	toward the asphalt."""
	landing = s_landing(cap)
	assert landing is not None
	turn = u_turn(cap)
	w = landing.point - turn.centre
	reverse = float((w @ w - turn.radius ** 2) / (2 * (turn.radius - w @ landing.grass)))
	assert reverse > 0, f"no reverse turn reaches the landing {landing.point}"
	centre = landing.point + reverse * landing.grass
	contact = turn.centre + turn.radius * (centre - turn.centre) / np.hypot(*(centre - turn.centre))

	def arc(middle: np.ndarray, radius: float, start: np.ndarray, end: np.ndarray) -> np.ndarray:
		first, last = (float(np.arctan2(*(point - middle)[::-1])) for point in (start, end))
		sweep = (last - first + np.pi) % (2 * np.pi) - np.pi
		angles = first + sweep * np.linspace(0, 1, max(2, int(abs(sweep) * radius / S_STEP)))
		return middle + radius * np.stack([np.cos(angles), np.sin(angles)], 1)

	first = arc(turn.centre, turn.radius, turn.tangent, contact)
	second = arc(centre, reverse, contact, landing.point)
	normals = np.concatenate([(turn.centre - first) / turn.radius, (second - centre) / reverse])
	return cKDTree(np.concatenate([first, second])), normals


def s_field(cap: Cap, x: Points, y: Points) -> Points:
	"""The field of one-sided @p cap's S kerb (s_kerb) at tile points (@p x, @p y), negative on its asphalt. On a square
	partner it is grass past the partner's near edge, where the S lies within S_LAND ** 2 / 2 R of the stock arm's
	kerb, so the stock tile keeps its own road."""
	tree, normals = s_kerb(cap)
	points = np.stack([x, y], 1)
	distance, nearest = tree.query(points)
	inside = ((points - tree.data[nearest]) * normals[nearest]).sum(1) > 0
	field = np.where(inside, -distance, distance)
	landing = s_landing(cap)
	assert landing is not None
	return np.where(past_partner_edge(cap, x, y), np.inf, field) if landing.stock else field


def past_partner_edge(cap: Cap, x: Points, y: Points) -> np.ndarray:
	"""Which tile points lie across one-sided @p cap's partner's near edge."""
	middle = np.array(EDGE_MIDPOINTS[cap.partner_edge], float)
	return (np.stack([x, y], 1) - middle) @ -np.array(EDGE_INWARD[cap.partner_edge], float) > 0


def stock_band(cap: Cap, x: Points, y: Points) -> Points:
	"""The band distance of the stock straight across a square partner's near edge, at tile points (@p x, @p y) past
	that edge, else inf."""
	middle = np.array(EDGE_MIDPOINTS[cap.partner_edge], float)
	outward = -np.array(EDGE_INWARD[cap.partner_edge], float)
	across = (np.stack([x, y], 1) - middle) @ np.array([-outward[1], outward[0]])
	return np.where(past_partner_edge(cap, x, y), np.abs(across) - BAND_HALF_WIDTH, np.inf)


def u_turn_raw(cap: Cap, x: Points, y: Points) -> tuple[Points, Points, Points, Points, Points]:
	"""One-sided @p cap's d at tile points (@p x, @p y) before u_turn_distance rounds its corners, the ending
	carriageway's own d run on, the partner's d, each point's depth past the turn circle's centre, negative toward
	the cap, and partner_inner. Past the centre the ending carriageway is its own band and the stretch between the
	centrelines is asphalt up to the median's nose, as in a cap on both. Before it, the U is all asphalt inside its S
	(u_turn). The partner keeps its own d, so its rows and outer kerb stay its own."""
	turn = u_turn(cap)
	index = open_index(cap)
	line, partner = cap.lines[index], cap.lines[1 - index]
	assert line.cap is not None
	own = band_distance(run_on(line), x, y)
	theirs = band_distance(partner, x, y)
	landing = s_landing(cap)
	if landing is not None and landing.stock:
		theirs = np.minimum(theirs, stock_band(cap, x, y))
	along = cap_along(line.cap, x, y)
	past = along - turn.along
	toward_partner, open_band = inner_across(line, partner, x, y)
	partner_band = inner_across(partner, line, x, y)[1]
	inner = partner_inner(cap, x, y)
	between = (toward_partner >= 0) & (inner >= 0)
	# The S leaves the band's outer kerb at past 0, so the outer kerb's term runs on across the switch. The S's asphalt
	# reaches the partner's centreline, past which the partner's band is its own.
	first = s_first(turn, x, y) if landing is None else s_field(cap, x, y)
	outer = np.where(past >= 0, own, np.maximum(first, -inner))
	core = np.where(between, -past, np.inf)
	turned = round_intersect(outer, core, U_FILLET)
	# An S with a landing already lands tangent to its kerb. Past the partner's centreline the S's edge is no kerb, so
	# nothing rounds into the partner's outer kerb there.
	rounds = (landing is None) & (inner >= 0)
	joined = np.where(rounds, round_intersect(turned, theirs, turn.reverse), np.minimum(turned, theirs))
	past_nose = along - (END_KERB + NOSE_GAP)
	median = np.minimum(round_intersect(past_nose, open_band, turn.nose),
		round_intersect(past_nose, partner_band, turn.nose))
	carved = np.where(between, np.maximum(joined, median), joined)
	return np.where(theirs <= 0, theirs, carved), own, theirs, past, inner


@cache
def u_rounded(cap: Cap) -> np.ndarray:
	"""One-sided @p cap's d on a grid with its grass opened on the pair tile, and how far each grid point takes it over
	the raw field. Every corner where two kerbs meet turns through a circle of U_FILLET, the median's nose through one
	as wide as the median allows, so a narrow median stays. Rounding two distance fields into each other draws a
	straight-edged spike where they meet at a sharp angle, as where a partner that bends away or ends meets the U."""
	steps = ROUND_START + ROUND_STEP * np.arange(ROUND_POINTS)
	grid_x, grid_y = np.meshgrid(steps, steps)
	raw_flat, *_rest, inner_flat = u_turn_raw(cap, grid_x.ravel(), grid_y.ravel())
	raw = raw_flat.reshape(grid_x.shape)
	grass = raw > 0
	line, partner = cap.lines[open_index(cap)], cap.lines[1 - open_index(cap)]
	assert line.cap is not None
	turn = u_turn(cap)
	x, y = grid_x.ravel(), grid_y.ravel()
	between = (inner_across(line, partner, x, y)[0] >= 0) & (inner_flat >= 0)
	along = cap_along(line.cap, x, y).reshape(grid_x.shape)
	tip = END_KERB + NOSE_GAP - turn.nose
	parts, count = ndimage.label(grass & between.reshape(grid_x.shape) & (along >= tip))
	# The largest part, since a probe point on the median lands on asphalt where a square partner narrows it.
	sizes = np.bincount(parts.ravel(), minlength=count + 1)
	median = (parts == int(np.argmax(sizes[1:])) + 1) if count else np.zeros_like(grass)
	on_tile = (grid_x >= 0) & (grid_x <= TILE_SIZE) & (grid_y >= 0) & (grid_y <= TILE_SIZE)
	width = ndimage.distance_transform_edt(median) * ROUND_STEP
	near_tip = median & (along <= tip + 2 * U_FILLET)
	nose_radius = NOSE_ROUND * min(U_FILLET, float(width[near_tip].max()) if near_tip.any() else turn.nose)
	opened = grass & ~on_tile
	for radius, zone in ((U_FILLET, on_tile & ~median), (nose_radius, on_tile & median)):
		padded = np.pad(grass, ROUND_PAD, mode="edge")
		eroded = ndimage.distance_transform_edt(padded) * ROUND_STEP > radius
		whole = (ndimage.distance_transform_edt(~eroded) * ROUND_STEP <= radius)[ROUND_PAD:-ROUND_PAD, ROUND_PAD:-ROUND_PAD]
		opened |= whole & zone
	outside = ndimage.distance_transform_edt(~opened) * ROUND_STEP
	inside = ndimage.distance_transform_edt(opened) * ROUND_STEP
	# Smoothed so the kerb's facing, read off the field's gradient (cap_outward), does not step with the grid.
	rounded = ndimage.gaussian_filter(np.where(opened, inside - ROUND_STEP / 2, -(outside - ROUND_STEP / 2)), ROUND_SMOOTH)
	# Away from the rounded corners the raw field stays exact, so the kerbs there keep their own roads' faces.
	removed = grass & ~opened
	if not removed.any():
		return np.stack([rounded, np.zeros_like(rounded)])
	away = ndimage.distance_transform_edt(~removed) * ROUND_STEP
	weight = np.clip((ROUND_FADE[1] - away) / (ROUND_FADE[1] - ROUND_FADE[0]), 0.0, 1.0)
	return np.stack([rounded, weight])


def u_turn_distance(cap: Cap, x: Points, y: Points) -> tuple[Points, Points, Points, Points]:
	"""u_turn_raw with its grass corners rounded (u_rounded) where the points lie on its grid, on the partner's inner
	side only: past its centreline the corners are the partner's own, its bends and tapers, which the tile draws
	alone. Asphalt stays its own d, so the partner keeps its field."""
	raw, own, theirs, past, inner_distance = u_turn_raw(cap, x, y)
	rows = (np.asarray(y, float) - ROUND_START) / ROUND_STEP
	columns = (np.asarray(x, float) - ROUND_START) / ROUND_STEP
	inside = (rows >= 0) & (columns >= 0) & (rows <= ROUND_POINTS - 1) & (columns <= ROUND_POINTS - 1)
	rounded, weight = (ndimage.map_coordinates(grid, [rows, columns], order=1, mode="nearest") for grid in u_rounded(cap))
	d = np.where(inside & (raw > 0) & (inner_distance >= 0), raw + weight * (rounded - raw), raw)
	return d, own, theirs, past


@cache
def u_kerbs(cap: Cap) -> cKDTree:
	"""The asphalt's edge of one-sided @p cap round the pair tile, sampled every KERB_STEP: the kerbs it draws."""
	steps = np.arange(-8, 24, KERB_STEP) + KERB_STEP / 2
	grid_x, grid_y = np.meshgrid(steps, steps)
	inside = (u_turn_distance(cap, grid_x.ravel(), grid_y.ravel())[0] <= 0).reshape(grid_x.shape)
	edge = np.zeros_like(inside)
	edge[:-1] |= inside[:-1] & ~inside[1:]
	edge[1:] |= inside[1:] & ~inside[:-1]
	edge[:, :-1] |= inside[:, :-1] & ~inside[:, 1:]
	edge[:, 1:] |= inside[:, 1:] & ~inside[:, :-1]
	return cKDTree(np.stack([grid_x[edge], grid_y[edge]], 1))


def u_lane_depth(cap: Cap, x: Points, y: Points, near_kerb: Points, own: Points, theirs: Points,
		bare: np.ndarray, column: Points) -> tuple[Points, np.ndarray, Points]:
	"""The lane rows of one-sided @p cap's U (user, 2026-12-01: the crossroads middle read as a pale smudge). A lane's
	rows read depth from its kerb, FLANK_DEPTH of dark flank and then a light centre along its centreline. Here the
	flank follows the nearest drawn kerb, and the centre follows the partner's centreline, the ending lane's up to the
	turn, and an arc from it round the median's nose onto the partner's, dashed as a lane is.

	Args:
		cap: the one-sided cap.
		x: tile x of each point.
		y: tile y of each point.
		near_kerb: each point's distance to the nearest drawn kerb.
		own: each point's distance out from the ending band's edge.
		theirs: each point's distance out from the partner band's edge.
		bare: which points lie by a dash the ending lane leaves out.
		column: the stock column each point reads along its own band.

	Returns:
		Each point's depth in lane terms, whether one of the arc's dashes covers it, and the stock column it reads:
		drawn per cell in the flat middle and along a centre with no dash (diagonal_junctions.flat_middle).
	"""
	turn = u_turn(cap)
	offset = np.stack([x, y], 1) - turn.tangent
	past, across = offset @ turn.heading, offset @ turn.normal
	half = (turn.radius + turn.reverse) / 2
	axis = BAND_HALF_WIDTH + half
	start = END_KERB + NOSE_GAP + turn.nose - turn.along
	to_own = np.hypot(own + BAND_HALF_WIDTH, np.maximum(start - past, 0.0))
	to_straight = np.minimum(theirs + BAND_HALF_WIDTH, to_own)
	on_arc = past < start
	to_arc = np.abs(np.hypot(past - start, across - axis) - half)
	to_path = np.where(on_arc, np.minimum(to_straight, to_arc), to_straight)
	run = np.arctan2(start - past, axis - across) * half
	length = np.pi * half
	step = length / max(1, round(length / DASH_PERIOD))
	nearest = (np.floor(run / step) + 0.5) * step
	dashed = on_arc & (nearest <= ARC_DASH_SHARE * length)
	dashes = dashed & (to_arc <= DASH_HALF_WIDTH) & (np.abs(run - nearest) <= DASH_LENGTH / 2)
	dashes &= near_kerb >= END_DASH_GAP
	centre = np.maximum(BAND_HALF_WIDTH - FLANK_DEPTH - to_path, 0.0)
	flat_depth, flat_shift = flat_middle(x, y)
	in_middle = (centre <= 0) & (near_kerb >= FLANK_DEPTH)
	depth = np.where(centre > 0, FLANK_DEPTH + centre, np.where(in_middle, flat_depth, near_kerb))
	column = np.where(in_middle, column + flat_shift, column)
	# The stock's light patch round a dash then sits on each dash drawn, and nowhere along a centre with none.
	low, high = BARE_SPAN
	bare_column = DASH_FIRST + low + flat_shift / 16 * (high - low)
	arc_column = np.where(dashed, DASH_FIRST + DASH_PERIOD * np.floor(run / step) + run - nearest, bare_column)
	column = np.where(bare & ~on_arc & (centre > 0), bare_column, column)
	column = np.where(on_arc & (centre > 0) & (to_arc <= to_straight), arc_column, column)
	return np.minimum(near_kerb, depth), dashes, column


def dash_centres(line: Centreline, field: Field) -> Points:
	"""Where on @p line lies the centre of the dash under each point of @p field."""
	arc = centreline_arc(line)
	rate = np.gradient(line.road_x, arc)
	nearest = field.nearest.astype(int)
	centre_arc = arc[nearest] - field.dash / np.maximum(np.abs(rate[nearest]), 1e-6)
	return np.stack([np.interp(centre_arc, arc, line.points[:, 0]), np.interp(centre_arc, arc, line.points[:, 1])], 1)


def u_turn_scene(cap: Cap, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points]) -> Painted:
	"""One-sided @p cap's scene at tile points (@p x, @p y), both carriageways whole. A point keeps its band's straight
	rows where its foot on that band's kerb is drawn, the ending band only past the turn circle's centre. The rest takes
	lane rows laid round the turn (u_lane_depth). The run-on tile keeps its own band."""
	d, own, theirs, past = u_turn_distance(cap, x, y)
	index = open_index(cap)
	lines = (run_on(cap.lines[index]), cap.lines[1 - index])
	nearer = np.where(own < theirs, 0, 1)
	points = np.stack([x, y], 1)
	kerb_distance = u_kerbs(cap).query(points)[0]
	# Off the pair tile each band keeps its own rows, a partner bending away included.
	box = (d <= 0) & (x >= 0) & (x <= TILE_SIZE) & (y >= 0) & (y <= TILE_SIZE)
	value = np.full(len(x), CLEAR, np.uint8)
	on = np.zeros(len(x), bool)
	kind = np.full(len(x), GROUND)
	edge_width = PROFILES[roadside].edge_width
	heading = np.array(cap.lines[index].cap[2:]) / np.hypot(*cap.lines[index].cap[2:])
	for which, line in enumerate(lines):
		mine = nearer == which
		if not mine.any():
			continue
		road = Road(line, PROFILES[roadside])
		sub_x, sub_y = x[mine], y[mine]
		base = road.field(sub_x, sub_y)
		band = (own, theirs)[which][mine]
		in_band = (band <= 0) & (d[mine] <= 0) & ((past[mine] >= 0) if which == 0 else True)
		normals = line.normals[np.minimum(base.nearest.astype(int), len(line.normals) - 1)]
		foot = points[mine] + ((base.side * (BAND_HALF_WIDTH + FOOT_OUT) - base.across)[:, None] * normals)
		drawn = u_turn_distance(cap, foot[:, 0], foot[:, 1])[0] > 0
		near_kerb = kerb_distance[mine]
		kept = np.ones(len(sub_x), bool)
		if which == 0:
			# The ending carriageway keeps only the dashes that reach the run-on tile, which draws its own part of them.
			reach = dash_centres(line, base) + heading * DASH_LENGTH / 2
			kept = run_on_beyond(cap, reach[:, 0], reach[:, 1])
		# A band point next to another drawn kerb, as the nose's, takes that kerb's edge row. By a dash left out the
		# lane's centre rows still show the light patch round it, as a faded dash.
		own_rows = in_band & drawn & kept & ((-band <= near_kerb + KERB_STEP) | (near_kerb > BULB_EDGE_ROW))
		box[np.nonzero(mine)[0][own_rows]] = False
		sub_box = box[mine]
		lane_depth, lane_dashes, lane_column = u_lane_depth(cap, sub_x, sub_y, near_kerb, own[mine], theirs[mine], ~kept,
			base.column)
		sub_d = np.where(sub_box, -lane_depth, np.where(own_rows, band, d[mine]))
		column = np.where(sub_box, lane_column, base.column)
		keep = np.ones(len(sub_x), bool)
		field = Field(sub_d, base.side, base.across, column, base.dash, np.zeros(len(sub_x), bool), keep, base.nearest)
		dashes = (np.abs(base.across) <= DASH_HALF_WIDTH) & (np.abs(base.dash) <= DASH_LENGTH / 2) & (sub_d <= 0) & kept
		dashes |= lane_dashes & sub_box
		weight = np.zeros(len(sub_x))
		kerb = (sub_d > 0) & (sub_d <= edge_width)
		changes = sub_d != band
		weight[kerb & changes] = lit_weight(cap_outward(cap, sub_x[kerb & changes], sub_y[kerb & changes]))
		weight[kerb & ~changes] = kerb_weight(line, sub_x[kerb & ~changes], sub_y[kerb & ~changes])
		grain_here = (grain[0][mine], grain[1][mine])
		strip = paint_points(road, roadside, sub_x, sub_y, zoom, "strip", labels, grain_here, field, weight=weight)
		road_value, road_on = paint_points(road, roadside, sub_x, sub_y, zoom, "road", labels, grain_here, field,
			weight=weight, dashes=dashes)
		painted = layered(strip, (road_value, road_on), sub_d)
		value[mine], on[mine], kind[mine] = painted.value, painted.on, painted.kind
	beyond = run_on_beyond(cap, x, y)
	if beyond.any():
		plain = cap_plain(cap, roadside, x[beyond], y[beyond], zoom, labels, (grain[0][beyond], grain[1][beyond]))
		value[beyond], on[beyond], kind[beyond] = plain.value, plain.on, plain.kind
	if (landing := s_landing(cap)) is not None and landing.stock:
		# The tile across a square partner's end draws its stock straight, and the S ends on it.
		stock = past_partner_edge(cap, x, y)
		value[stock], on[stock] = CLEAR, False
	return Painted(value, on, kind)


def cap_outward(cap: Cap, x: Points, y: Points) -> Points:
	"""The unit gradient of the scene's d at tile points (@p x, @p y): the way a kerb there faces."""
	step = GRADIENT_STEP

	def at(dx: float, dy: float) -> Points:
		return cap_distance(cap, x + dx, y + dy)[0]

	gradient = np.stack([at(step, 0) - at(-step, 0), at(0, step) - at(0, -step)], 1)
	gradient = np.where(np.isfinite(gradient), gradient, 0.0)
	return gradient / np.maximum(np.linalg.norm(gradient, axis=1, keepdims=True), 1e-9)


def cap_plain(cap: Cap, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points],
		at: tuple[int, int] | None = None) -> Painted:
	"""The pair's two roads each painted alone at tile points (@p x, @p y), as the tile draws its pieces: both strips,
	then both roads, the second on top, in track order. Under a one-sided cap the game leaves the ending carriageway
	out, since the scene draws it whole, and only the run-on tile draws its band. With @p at the points are pixels of
	the sprite of the tile that many tiles off the pair tile, and that band counts only where a sprite draws it:
	nowhere on the pair tile's own, even at a pixel whose centre lies past the run-on edge, and off the run-on tile
	only where its piece spills its strip (run_on_past)."""
	value = np.full(len(x), CLEAR, np.uint8)
	on = np.zeros(len(x), bool)
	kind = np.full(len(x), GROUND)
	one_sided = not all(cap.opens)
	for layer in ("strip", "road"):
		for line, is_open in zip(cap.lines, cap.opens):
			road = Road(line, PROFILES[roadside])
			field = road.field(x, y)
			painted, covers = paint_points(road, roadside, x, y, zoom, layer, labels, grain, field)
			covers &= field.keep
			if one_sided and is_open and at == (0, 0):
				continue
			if one_sided and is_open:
				covers &= run_on_beyond(cap, x, y)
			if one_sided and is_open and at is not None and at != EDGE_OFFSETS[run_on_edge(cap)]:
				covers &= run_on_past(cap, field)
			value[covers] = painted[covers]
			kind[covers] = PAVEMENT if layer == "strip" else np.where(field.d[covers] <= 0, ASPHALT, KERB)
			on |= covers
	return Painted(value, on, kind)


def cap_scene(cap: Cap, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points]) -> Painted:
	"""The cap scene at tile points (@p x, @p y): each point painted from the scene's field along its nearer road's
	columns and grain, so no road's own edge survives inside the other."""
	if not all(cap.opens):
		return u_turn_scene(cap, roadside, x, y, zoom, labels, grain)
	d, own, nearer, end = cap_distance(cap, x, y)
	value = np.full(len(x), CLEAR, np.uint8)
	on = np.zeros(len(x), bool)
	kind = np.full(len(x), GROUND)
	edge_width = PROFILES[roadside].edge_width
	for index, line in enumerate(cap.lines):
		mine = nearer == index
		if not mine.any():
			continue
		road = Road(line, PROFILES[roadside])
		sub_x, sub_y = x[mine], y[mine]
		base = road.field(sub_x, sub_y)
		changes = d[mine] != own[mine]
		sub_d = np.where(changes, d[mine], base.d)
		at_end = np.where(changes, end[mine] >= sub_d, base.at_end)
		column = np.where(at_end, base.across, line.road_x[base.nearest])
		field = Field(sub_d, base.side, base.across, column, base.dash, at_end, base.keep, base.nearest)
		weight = np.zeros(len(sub_x))
		kerb = (sub_d > 0) & (sub_d <= edge_width)
		shifted = kerb & changes
		weight[shifted] = lit_weight(cap_outward(cap, sub_x[shifted], sub_y[shifted]))
		weight[kerb & ~changes] = kerb_weight(line, sub_x[kerb & ~changes], sub_y[kerb & ~changes])
		grain_here = (grain[0][mine], grain[1][mine])
		strip = paint_points(road, roadside, sub_x, sub_y, zoom, "strip", labels, grain_here, field, weight=weight)
		paved = paint_points(road, roadside, sub_x, sub_y, zoom, "road", labels, grain_here, field, weight=weight)
		painted = layered(strip, paved, sub_d)
		value[mine], on[mine], kind[mine] = painted.value, painted.on, painted.kind
	return Painted(value, on, kind)


def cap_changed(cap: Cap, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points],
		at: tuple[int, int]) -> Painted:
	"""The cap scene where it differs from its roads painted alone: what the game draws of the cap on the sprite of the
	tile @p at tiles off the pair tile."""
	whole = cap_scene(cap, roadside, x, y, zoom, labels, grain)
	alone = cap_plain(cap, roadside, x, y, zoom, labels, grain, at)
	differs = whole.on & (~alone.on | (whole.value != alone.value))
	return Painted(np.where(differs, whole.value, CLEAR).astype(np.uint8), differs, whole.kind)


@cache
def cap_surface(case: int, roadside: str, slope: int, offset: tuple[int, int], part: str = "all",
		cobbles: Cobbles | None = None) -> Zoomed | None:
	"""Cap @p case's cut (cap_cases) on a tile of @p slope lying @p offset tiles from the pair tile, its @p part, or its
	cobbled twin, as scene_surface lays it."""
	cap = cap_case(*cap_cases()[case])
	return scene_surface(lambda x, y, zoom, grain: cap_changed(cap, roadside, x, y, zoom, False, grain, offset), slope,
		offset, part, f"cap {cap_cases()[case]} {roadside}", cobbles)


def cap_asphalt(pair_index: int, end: int, open_kind: str, x: Points, y: Points) -> np.ndarray:
	"""Which tile points the cap's scene makes asphalt, which the bus sampler's band reads."""
	cap = cap_case(pair_index, end, open_kind)
	points_x, points_y = np.asarray(x, float), np.asarray(y, float)
	return (cap_distance(cap, points_x.ravel(), points_y.ravel())[0] <= 0).reshape(points_x.shape)


def between_centrelines(pair_index: int, end: int, x: Points, y: Points) -> np.ndarray:
	"""Which tile points lie between the pair's two centrelines, where its inner lanes run."""
	cap = cap_case(pair_index, end, "both")
	inner = [inner_across(cap.lines[index], cap.lines[1 - index], np.asarray(x, float), np.asarray(y, float))[0] for index in (0, 1)]
	return (inner[0] >= 0) & (inner[1] >= 0)

