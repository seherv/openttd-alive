"""Junction scenes on a diagonal road (DESIGN.md Diagonal roads, Junctions), each owned by its junction tile J.

A junction is one scene round its joint P, the edge midpoint J shares with the tile A across it: J's roads as
road_scene Roads (a mixed tile's piece and stock straight, or a V tile's two pieces, each carried on onto A where it
runs on across the joint, else capped at P) and a circular fillet in each corner between two arms, tangent to both
kerbs (RADII, look B). One field d covers the scene. Off the asphalt it is the nearest road's or fillet's distance.
On it, it is the distance to the nearest kerb the scene draws: a road's own edge where no other road or fillet covers
it, another road's drawn edge, or a fillet's arc. The box, every point no lone band's own cross-section reaches (an
overlap, a fillet, a mouth), draws lanes as a straight does: the straight's edge rows within FLANK_DEPTH of a drawn
kerb, past them the light centre stripe of the nearest road's centreline, and off every stripe a flat mix of the lane's
rows keyed on the scene's frame, so every tile drawing it agrees. A road's dash
drops whole where its centre lies within DASH_CLEAR of a road it stops at: one that carries on across the joint, or any
road when this one stops there too.

Every tile within one of J, J included, draws the scene where it differs from its roads painted alone, which is what
the tiles draw anyway: J over its pieces and stock straight, the others as casts (road_casts.py).
"""
from collections.abc import Callable, Iterator
from dataclasses import dataclass, replace
from functools import cache

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

from bend_sprites import open_ends, square_ends, v_ends
from half_piece_curve import EDGE_INWARD, EDGE_MIDPOINTS, EDGE_NEIGHBOUR, EDGE_PIECES, PARALLEL, PIECE_EDGES, chord
from half_piece_sprites import (BAND_HALF_WIDTH, CLEAR, DASH, DASH_FIRST, DASH_HALF_WIDTH, DASH_LENGTH, END_KERB,
	KERB_HALF_WIDTH, ROADSIDES, TRACKS, Points, Zoomed, cropped_zoom, lit_weight, piece_line, road_source, straight_line)
from road_scene import DASH_CLEAR, GRADIENT_STEP, PROFILES, Field, Road, cap_along, half_pieces, paint_points, paint_road
from junction_sprites import PAINT_ZOOM, ZOOMS, scaled, tile_points
from strip_spills import RISE, capped_line, clear_sprite, ground_outline, open_line, side_points, surface_points

# Fillet radius by the corner's angle between two arms, look B (user, 2026-11-19).
RADII = {45: 2.0, 90: 1.5, 135: 6.0}
STRAIGHT_AXIS = {0: "x", 1: "y", 2: "x", 3: "y"}
GROUND, ASPHALT, KERB, PAVEMENT = 0, 1, 2, 3
# Points per tile unit along a fillet's arc, finer than a 2x pixel.
ARC_DENSITY = 50
# How deep a lane's dark flank runs in from its kerb before its light centre stripe starts.
FLANK_DEPTH = 3.0
# The depths in from a kerb whose stock rows the flat asphalt between flanks and stripes mixes, cell by cell. One
# depth alone reads a single stock row, whose grain along the road then stripes the middle from kerb to kerb.
MIDDLE_DEPTHS = (1.75, 2.75)
# The side of a cell of that mix, in pixels at normal zoom, so the mix is as fine whichever way the lanes run.
MIDDLE_CELL = 0.75
# How far along from a dash's centre the stock straight's centre rows are free of the light patch round that dash.
BARE_SPAN = (1.25, 2.75)
# How far an open piece's asphalt runs from the joint: the piece's length across the tile, less the room its end kerb
# takes before the far edge.
OPEN_REACH = 8 * np.sqrt(2) - KERB_HALF_WIDTH - END_KERB
Cap = tuple[float, float, float, float]


@dataclass(frozen=True)
class Element:
	"""A piece or straight of the junction tile J, @p across when it carries on over the joint onto tile A. A piece is
	@p open when no road meets its far end on J, where it stops as a run's open end does, and @p open_across when its
	piece on A stops so at A's far end."""

	track: str = ""
	axis: str = ""
	across: bool = False
	open: bool = False
	open_across: bool = False

	def heading(self, joint: int) -> np.ndarray:
		"""The unit heading from the joint into J."""
		if self.axis:
			return np.array(EDGE_INWARD[joint])
		direction = chord(self.track)
		return direction if PIECE_EDGES[self.track][0] == joint else -direction


@dataclass(frozen=True)
class Junction:
	"""A junction's elements on J at its @p joint, J's edge, through roads first, the order asphalt rows prefer."""

	joint: int
	elements: tuple[Element, ...]

	def arms(self) -> list[np.ndarray]:
		headings = []
		for element in self.elements:
			heading = element.heading(self.joint)
			headings.append(heading)
			if element.across:
				headings.append(-heading)
		return sorted(headings, key=lambda heading: np.arctan2(heading[1], heading[0]))

	def point(self) -> np.ndarray:
		return np.array(EDGE_MIDPOINTS[self.joint])

	def reach(self, arm: np.ndarray) -> float:
		"""How far the asphalt of the arm heading @p arm from the joint runs: to its end kerb when it is a piece's open
		half, else infinity, since it runs off the scene."""
		for element in self.elements:
			heading = element.heading(self.joint)
			if (element.open and np.allclose(heading, arm)) or (element.open_across and np.allclose(-heading, arm)):
				return OPEN_REACH
		return np.inf

	def open_caps(self) -> list[tuple[int, Cap]]:
		"""Each open end's element index and cap in J's frame, which its asphalt stops END_KERB inside of."""
		caps = []
		for index, element in enumerate(self.elements):
			own, across = element_parts(self, element, "paved")
			caps += [(index, part_cap(part)) for part, is_open in ((own, element.open), (across, element.open_across)) if is_open]
		return caps

	def across_shift(self) -> np.ndarray:
		"""Where tile A's frame lies in J's."""
		return np.array(EDGE_NEIGHBOUR[self.joint])


MIXED_KINDS = ((True, True), (True, False), (False, True), (False, False))
MIXED_NAMES = ("crossing", "side street", "diagonal ends", "fork")


def mixed(track: str, joint: int, kind: int, far_open: bool = False, across_open: bool = False) -> Junction:
	"""A mixed tile's junction, @p kind of MIXED_KINDS: whether the piece, then the straight carries on across. With
	@p far_open the piece stops open at its far end, with @p across_open its run does one piece past the joint. Only a
	piece carrying on across the joint can do either: one that does neither is lone and draws as the stock T."""
	piece_across, straight_across = MIXED_KINDS[kind]
	assert piece_across or not (far_open or across_open)
	piece = Element(track=track, across=piece_across, open=far_open, open_across=across_open)
	straight = Element(axis=STRAIGHT_AXIS[joint], across=straight_across)
	return Junction(joint, (straight, piece) if straight_across and not piece_across else (piece, straight))


def v_tile(joint: int, kind: int, far_open: int = 0, across_open: int = 0) -> Junction:
	"""A V tile's junction at @p joint, @p kind 0 a crossing, 1 its upper or lower piece carrying on, 2 its left or
	right one, 3 neither. @p far_open is which pieces stop open at their far end: 1 the upper or lower one, 2 the left
	or right one, 3 both. @p across_open is which runs stop open one piece past the joint, by the same bits."""
	first, second = EDGE_PIECES[joint]
	across = (kind in (0, 1), kind in (0, 2))
	assert not (across_open & 1 and not across[0]) and not (across_open & 2 and not across[1])
	elements = (Element(track=first, across=across[0], open=bool(far_open & 1), open_across=bool(across_open & 1)),
		Element(track=second, across=across[1], open=bool(far_open & 2), open_across=bool(across_open & 2)))
	return Junction(joint, elements if kind != 2 else elements[::-1])


def v_open_states(kind: int) -> list[tuple[int, int]]:
	"""Every (far_open, across_open) of a V tile of @p kind with an open end, in SPR_ROAD_JUNCTION_OPEN order: by the
	across bits of the pieces that carry on, then the far bits."""
	across_bits = {0: (0, 1, 2, 3), 1: (0, 1), 2: (0, 2), 3: (0,)}[kind]
	return [(far, across) for across in across_bits for far in range(4) if far or across]


# Mixed tiles lead junction_cases, 4 tracks by 2 joint ends by 4 kinds.
MIXED_CASES = 32
# Junctions with no open far end lead junction_cases, the mixed tiles then 4 joints by 4 kinds of V tile.
CLOSED_CASES = MIXED_CASES + 16
# The mixed kinds whose piece carries on across the joint, the ones whose run can stop open.
OPEN_MIXED_KINDS = tuple(kind for kind, (piece_across, _) in enumerate(MIXED_KINDS) if piece_across)
# A mixed tile's open ends as (far_open, across_open), in SPR_ROAD_JUNCTION_OPEN order.
OPEN_MIXED_STATES = ((True, False), (False, True), (True, True))
# Mixed tiles lead the open cases, 4 tracks by 2 joint ends by OPEN_MIXED_KINDS by OPEN_MIXED_STATES.
OPEN_MIXED_CASES = 8 * len(OPEN_MIXED_KINDS) * len(OPEN_MIXED_STATES)


@cache
def junction_cases() -> tuple[Junction, ...]:
	"""Every junction in junction scene order. First those with no open far end, in SPR_ROAD_JUNCTION_MIXED then
	SPR_ROAD_JUNCTION_V order: a mixed tile per track, the end at its joint and kind, then a V tile per joint and kind.
	Then those with one, in SPR_ROAD_JUNCTION_OPEN order: a mixed tile per track, the end at its joint, kind of
	OPEN_MIXED_KINDS and OPEN_MIXED_STATES, then a V tile per joint, kind and v_open_states."""
	cases = [mixed(track, PIECE_EDGES[track][end], kind) for track in TRACKS for end in (0, 1) for kind in range(4)]
	cases += [v_tile(joint, kind) for joint in range(4) for kind in range(4)]
	cases += [mixed(track, PIECE_EDGES[track][end], kind, far, across) for track in TRACKS for end in (0, 1)
		for kind in OPEN_MIXED_KINDS for far, across in OPEN_MIXED_STATES]
	cases += [v_tile(joint, kind, far, across) for joint in range(4) for kind in range(4) for far, across in v_open_states(kind)]
	return tuple(cases)


@dataclass(frozen=True)
class Part:
	"""One stretch of an element's road: its Road in the frame lying @p shift from J's, and for a straight the axis its
	points wrap along, since the stock straight repeats every tile."""

	road: Road
	shift: tuple[float, float]
	wrap: str = ""


def element_parts(junction: Junction, element: Element, roadside: str) -> tuple[Part, Part]:
	"""@p element's road on J's side of the joint's edge and on A's: each tile keeps the line its own sprite draws, so a
	piece carrying on is A's parallel piece past the edge."""
	profile = PROFILES["grass" if roadside == "snow" else roadside]
	if element.axis:
		part = Part(Road(straight_line(element.axis), profile), (0.0, 0.0), element.axis)
		return part, part
	end = PIECE_EDGES[element.track].index(junction.joint)
	if not element.across:
		line = open_line(element.track, 1 - end, "joint") if element.open else capped_line(element.track, end, "diagonal")
		part = Part(Road(line, profile), (0.0, 0.0))
		return part, part
	line = open_line(element.track, 1 - end) if element.open else piece_line(element.track, ("diagonal", "diagonal"))
	own = Part(Road(line, profile), (0.0, 0.0))
	shift = junction.across_shift()
	parallel = PARALLEL[element.track]
	far_across = 1 - PIECE_EDGES[parallel].index((junction.joint + 2) % 4)
	line_across = open_line(parallel, far_across) if element.open_across else piece_line(parallel, ("diagonal", "diagonal"))
	return own, Part(Road(line_across, profile), (float(shift[0]), float(shift[1])))


def part_cap(part: Part) -> Cap:
	"""@p part's line's cap in J's frame."""
	assert part.road.line.cap is not None
	x, y, heading_x, heading_y = part.road.line.cap
	return (x + part.shift[0], y + part.shift[1], heading_x, heading_y)


def part_points(part: Part, x: Points, y: Points) -> tuple[Points, Points]:
	"""J frame points (@p x, @p y) in @p part's frame."""
	local_x, local_y = x - part.shift[0], y - part.shift[1]
	if part.wrap == "x":
		local_x = np.mod(local_x, 16)
	if part.wrap == "y":
		local_y = np.mod(local_y, 16)
	return local_x, local_y


def joint_depth(junction: Junction, x: Points, y: Points) -> Points:
	"""How far J frame points lie from the joint's edge into J, negative on A's side."""
	inward = np.array(EDGE_INWARD[junction.joint])
	point = junction.point()
	return (x - point[0]) * inward[0] + (y - point[1]) * inward[1]


def a_side(junction: Junction, x: Points, y: Points) -> np.ndarray:
	"""Which J frame points lie on A's side of the joint's edge."""
	return joint_depth(junction, x, y) < 0


def straight_keep(junction: Junction, element: Element, x: Points, y: Points) -> np.ndarray:
	"""A straight stopping at the joint keeps J's side, the edge's points included."""
	if element.across:
		return np.ones(len(x), bool)
	point = junction.point()
	heading = element.heading(junction.joint)
	return cap_along((float(point[0]), float(point[1]), float(heading[0]), float(heading[1])), x, y) >= -1e-6


@dataclass(frozen=True)
class Sample:
	"""One element's field at J frame points: the field, the points in the part's frame each takes, and its part."""

	field: Field
	local_x: Points
	local_y: Points
	on_a: np.ndarray


def element_field(junction: Junction, element: Element, roadside: str, x: Points, y: Points) -> Sample:
	own, across = element_parts(junction, element, roadside)
	on_a = a_side(junction, x, y) if own is not across else np.zeros(len(x), bool)
	fields = []
	for part in (own, across):
		local_x, local_y = part_points(part, x, y)
		fields.append((part.road.field(local_x, local_y), local_x, local_y))
	pick = on_a
	(first, first_x, first_y), (second, second_x, second_y) = fields
	merged = Field(*(np.where(pick, b, a) for a, b in zip(
		(first.d, first.side, first.across, first.column, first.dash, first.at_end, first.keep, first.nearest),
		(second.d, second.side, second.across, second.column, second.dash, second.at_end, second.keep, second.nearest))))
	if element.axis:
		merged = replace(merged, keep=merged.keep & straight_keep(junction, element, x, y))
	return Sample(merged, np.where(pick, second_x, first_x), np.where(pick, second_y, first_y), on_a)


def kept_distance(sample: Sample) -> Points:
	return np.where(sample.field.keep, sample.field.d, np.inf)


def road_distances(junction: Junction, roadside: str, x: Points, y: Points) -> np.ndarray:
	"""Each element's d at J frame points, infinite past its clips, one row per element."""
	return np.array([kept_distance(element_field(junction, element, roadside, x, y)) for element in junction.elements])


def fillet_corners(junction: Junction) -> Iterator[tuple[np.ndarray, float, np.ndarray]]:
	"""Each corner fillet of @p junction in J's frame: its centre, radius and the unit normals of the two kerbs it joins,
	toward the centre."""
	point = junction.point()
	arms = junction.arms()
	for index, first in enumerate(arms):
		second = arms[(index + 1) % len(arms)]
		angle = np.degrees(np.arctan2(first[0] * second[1] - first[1] * second[0], first @ second)) % 360
		radius = next((value for corner, value in RADII.items() if abs(angle - corner) < 1), None)
		if radius is None:
			continue
		# An open piece's kerb that ends inside the other road's band makes no corner with it.
		if BAND_HALF_WIDTH / np.tan(np.radians(angle) / 2) >= min(junction.reach(first), junction.reach(second)):
			continue
		facing = np.array([[-first[1], first[0]], [second[1], -second[0]]])
		corner = point + np.linalg.solve(facing, np.full(2, BAND_HALF_WIDTH + radius))
		yield corner, radius, facing


def short_of_open_ends(junction: Junction, points: Points) -> np.ndarray:
	"""Which J frame points lie on the asphalt's side of every open piece's end kerb, where a fillet may round."""
	short = np.ones(len(points), bool)
	for _, cap in junction.open_caps():
		short &= cap_along(cap, points[:, 0], points[:, 1]) >= END_KERB
	return short


def fillet_betas(corner: np.ndarray, facing: np.ndarray, points: Points) -> Points:
	"""@p points as positive combinations of the fillet's two kerb normals from its centre: both positive in its cone."""
	return np.linalg.solve(facing.T, -(points - corner).T).T


def fillets(junction: Junction, points: Points) -> Points:
	"""Per J frame point the signed distance to the nearest corner fillet's arc, positive on its pavement side, inf
	outside every fillet's cone off both roads' bands."""
	best = np.full(len(points), np.inf)
	point = junction.point()
	short = short_of_open_ends(junction, points)
	for corner, radius, facing in fillet_corners(junction):
		in_cone = (fillet_betas(corner, facing, points) >= 0).all(1) & short
		# The cone from the centre to the tangent points runs on across both roads, so only its part off both bands rounds.
		in_cone &= ((points - point) @ facing.T >= BAND_HALF_WIDTH).all(1)
		best = np.minimum(best, np.where(in_cone, radius - np.linalg.norm(points - corner, axis=1), np.inf))
	return best


def in_any_cone(junction: Junction, points: Points) -> np.ndarray:
	"""Which points lie strictly inside a fillet's cone no farther from its centre than the corner its two kerbs make,
	where its arc and not the bands' edges is the kerb."""
	inside = np.zeros(len(points), bool)
	for corner, _, facing in fillet_corners(junction):
		vertex = junction.point() + np.linalg.solve(facing, np.full(2, BAND_HALF_WIDTH))
		near = np.linalg.norm(points - corner, axis=1) <= np.linalg.norm(vertex - corner)
		inside |= (fillet_betas(corner, facing, points) > 0).all(1) & near
	return inside & short_of_open_ends(junction, points)


def asphalt_of_others(junction: Junction, index: int, points: Points) -> np.ndarray:
	"""Which J frame points lie on the asphalt of an element of @p junction other than its @p index one."""
	covered = np.zeros(len(points), bool)
	for other_index, other in enumerate(junction.elements):
		if other_index != index:
			covered |= kept_distance(element_field(junction, other, "paved", points[:, 0], points[:, 1])) < 0
	return covered


@cache
def drawn_kerb_points(junction: Junction) -> tuple[tuple[Points, ...], Points]:
	"""Points along the kerbs the scene draws in J's frame: per element its band's edges where no other road's asphalt
	or fillet covers them, then the kerbs every road's rows shade toward, each fillet's arc and each open piece's end
	kerb."""
	per_element = []
	end_kerbs = []
	for index, element in enumerate(junction.elements):
		own, across = element_parts(junction, element, "paved")
		edges = []
		for part in {id(own): own, id(across): across}.values():
			line = part.road.line
			for sign in (1.0, -1.0):
				edge = line.points + sign * BAND_HALF_WIDTH * line.normals + np.array(part.shift)
				on_a = a_side(junction, edge[:, 0], edge[:, 1])
				if own is not across:
					edge = edge[on_a == (part is across)]
				if line.open_end:
					edge = edge[cap_along(part_cap(part), edge[:, 0], edge[:, 1]) >= END_KERB]
				edges.append(edge)
		for cap_x, cap_y, heading_x, heading_y in (cap for owner, cap in junction.open_caps() if owner == index):
			across_end = np.linspace(-BAND_HALF_WIDTH, BAND_HALF_WIDTH, int(2 * BAND_HALF_WIDTH * ARC_DENSITY))
			end_kerb = np.array([cap_x + END_KERB * heading_x, cap_y + END_KERB * heading_y]) + across_end[:, None] * np.array([-heading_y, heading_x])
			end_kerbs.append(end_kerb[~asphalt_of_others(junction, index, end_kerb)])
		points = np.concatenate(edges)
		sample = element_field(junction, element, "paved", points[:, 0], points[:, 1])
		points = points[sample.field.keep]
		per_element.append(points[~asphalt_of_others(junction, index, points) & ~in_any_cone(junction, points)])
	arcs = []
	for corner, radius, facing in fillet_corners(junction):
		count = int(np.ceil(2 * np.pi * radius * ARC_DENSITY))
		angles = np.linspace(0, 2 * np.pi, count, endpoint=False)
		circle = corner + radius * np.stack([np.cos(angles), np.sin(angles)], 1)
		arc = circle[(fillet_betas(corner, facing, circle) >= 0).all(1)]
		arcs.append(arc[short_of_open_ends(junction, arc)])
	arcs += end_kerbs
	return tuple(per_element), np.concatenate(arcs) if arcs else np.zeros((0, 2))


@cache
def other_kerbs(junction: Junction, index: int) -> cKDTree:
	"""The drawn kerbs of every element but @p index, and the arcs."""
	per_element, arcs = drawn_kerb_points(junction)
	return cKDTree(np.concatenate([*(points for other, points in enumerate(per_element) if other != index), arcs]))


@cache
def all_kerbs(junction: Junction) -> cKDTree:
	per_element, arcs = drawn_kerb_points(junction)
	return cKDTree(np.concatenate([*per_element, arcs]))


def stops_at(element: Element, other: Element) -> bool:
	return other.across or not element.across


def dash_centres(junction: Junction, element: Element, sample: Sample, x: Points, y: Points) -> Points:
	"""The J frame point of the centre of the dash under each J frame point (@p x, @p y) of @p sample."""
	own, across = element_parts(junction, element, "paved")
	centres = np.zeros((len(x), 2))
	for part, mine in ((own, ~sample.on_a), (across, sample.on_a)):
		if not mine.any():
			continue
		line = part.road.line
		order = np.argsort(line.road_x)
		values = sample.field.column[mine] - sample.field.dash[mine]
		local = np.stack([np.interp(values, line.road_x[order], line.points[order][:, axis]) for axis in (0, 1)], 1)
		at = np.stack([sample.local_x[mine], sample.local_y[mine]], 1)
		centres[mine] = np.stack([x[mine], y[mine]], 1) + local - at
	return centres


@dataclass(frozen=True)
class Painted:
	"""A layer's colours, or labels, at a set of points and which of them it covers, with each point's class."""

	value: np.ndarray
	on: np.ndarray
	kind: np.ndarray


def layered(strip: tuple[np.ndarray, np.ndarray], road: tuple[np.ndarray, np.ndarray], d: Points) -> Painted:
	"""A road layer over its strip layer, classed by @p d."""
	strip_value, strip_on = strip
	road_value, road_on = road
	value = np.where(road_on, road_value, np.where(strip_on, strip_value, CLEAR)).astype(np.uint8)
	kind = np.where(road_on, np.where(d <= 0, ASPHALT, KERB), np.where(strip_on, PAVEMENT, GROUND))
	return Painted(value, road_on | strip_on, kind)


def stock_dashes(roadside: str, axis: str, x: Points, y: Points) -> np.ndarray:
	"""Which J frame points the stock straight on @p axis draws a dash at."""
	mask = (road_source("grass" if roadside == "snow" else roadside, axis) == DASH).astype(np.uint8)
	local_x, local_y = np.clip(np.mod(x, 16), 0.5, 15.5), np.clip(np.mod(y, 16), 0.5, 15.5)
	row = np.clip(np.rint(local_x + local_y - 1), 0, mask.shape[0] - 1).astype(int)
	column = np.clip(np.rint(31.5 + 2 * (local_y - local_x)), 0, mask.shape[1] - 1).astype(int)
	return mask[row, column].astype(bool)


# How far a pixel's point can lie across a tile edge from the tile whose sprite holds it, in tile points at normal zoom.
JOINT_RIM = 0.5


def on_joint_rim(junction: Junction, x: Points, y: Points, zoom: int) -> np.ndarray:
	"""Which J frame points lie on the rim of J's or A's sprite along the joint's edge, between the edge's two vertices.
	A rim pixel can have its point on the other tile's side, where plain paints that tile's road and not the
	sprite's own."""
	inward = np.array(EDGE_INWARD[junction.joint])
	point = junction.point()
	along = (y - point[1]) * inward[0] - (x - point[0]) * inward[1]
	rim = JOINT_RIM / PAINT_ZOOM[zoom]
	return (np.abs(joint_depth(junction, x, y)) <= rim) & (np.abs(along) <= 8 + rim)


def draw_rank(element: Element) -> int:
	"""Where a tile draws @p element among its roads, later on top: the straight, then an upper or lower piece, then a
	left or right one, in track order on J and on A alike, since A's pieces are J's parallels."""
	if element.axis:
		return 0
	return 1 if element.track in ("upper", "lower") else 2


def plain(junction: Junction, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points]) -> Painted:
	"""@p junction's roads each painted alone at J frame points (@p x, @p y), as the tiles draw them without the
	junction: every strip, the straight's on top since a mixed tile draws no strip for its piece, then the roads in the
	tiles' draw order (draw_rank)."""
	samples = [element_field(junction, element, roadside, x, y) for element in junction.elements]
	value = np.full(len(x), CLEAR, np.uint8)
	on = np.zeros(len(x), bool)
	kind = np.full(len(x), GROUND)
	drawn = sorted(zip(junction.elements, samples), key=lambda pair: draw_rank(pair[0]))
	strips = sorted(drawn, key=lambda pair: bool(pair[0].axis))
	past_joint = a_side(junction, x, y)
	for layer, order in (("strip", strips), ("road", drawn)):
		for element, sample in order:
			own, across = element_parts(junction, element, roadside)
			for part, mine in ((own, ~sample.on_a), (across, sample.on_a)):
				if not mine.any():
					continue
				field = Field(*(getattr(sample.field, name)[mine] for name in Field.__dataclass_fields__))
				dashes = None
				if element.axis:
					dashes = stock_dashes(roadside, element.axis, x[mine], y[mine]) & (field.d <= 0)
				painted, covers = paint_points(part.road, roadside, sample.local_x[mine], sample.local_y[mine], zoom, layer,
					labels, (grain[0][mine], grain[1][mine]), field, element.axis or "x", dashes=dashes)
				covers &= field.keep
				if not element.axis and not element.across:
					# A corner of the piece's square cap lies past the joint's edge, and J's sprite stops at that edge.
					covers &= ~past_joint[mine]
				where = np.nonzero(mine)[0][covers]
				value[where] = painted[covers]
				kind[where] = PAVEMENT if layer == "strip" else np.where(field.d[covers] <= 0, ASPHALT, KERB)
				on[where] = True
	return Painted(value, on, kind)


def scene_outward(junction: Junction, roadside: str, points: Points) -> Points:
	"""The unit gradient of the scene's d off the asphalt at J frame @p points: the way a kerb there faces."""

	def outside(at: Points) -> Points:
		return np.minimum(road_distances(junction, roadside, at[:, 0], at[:, 1]).min(0), fillets(junction, at))

	step = GRADIENT_STEP
	gradient = np.stack([outside(points + (step, 0.0)) - outside(points - (step, 0.0)),
		outside(points + (0.0, step)) - outside(points - (0.0, step))], 1)
	gradient = np.where(np.isfinite(gradient), gradient, 0.0)
	return gradient / np.maximum(np.linalg.norm(gradient, axis=1, keepdims=True), 1e-9)


def flat_middle(x: Points, y: Points) -> tuple[Points, Points]:
	"""The stock row depth and the column shift of the flat asphalt at scene frame points (@p x, @p y), one draw per
	MIDDLE_CELL cell of the screen, so every tile that draws a scene draws the same mix."""
	low, high = MIDDLE_DEPTHS
	cell_x, cell_y = (np.floor(value / MIDDLE_CELL).astype(np.int64) for value in (2 * (y - x), x + y))
	mixed = (cell_x * 0x9E3779B1 + cell_y * 0x85EBCA77) & 0xFFFFFFFF
	mixed = ((mixed ^ (mixed >> 15)) * 0x2C1B3C6D) & 0xFFFFFFFF
	mixed ^= mixed >> 12
	draw_depth, draw_along = (mixed & 0x3FF) / 1024, ((mixed >> 10) & 0x3FF) / 1024
	return low + draw_depth * (high - low), 16 * draw_along


def dash_drawn(junction: Junction, roadside: str, index: int, centres: Points) -> np.ndarray:
	"""Whether the scene draws the dash of @p junction's element @p index centred at each of J frame @p centres, by
	the rule scene keeps a dash pixel by, taken at the dash's centre."""
	unique, inverse = np.unique(np.round(centres, 2), axis=0, return_inverse=True)
	element = junction.elements[index]
	samples = [element_field(junction, other, roadside, unique[:, 0], unique[:, 1]) for other in junction.elements]
	distances = np.array([kept_distance(sample) for sample in samples])
	in_band = distances <= 0
	primary = np.where(in_band.any(0), np.argmax(in_band, 0), np.argmin(distances, 0))
	drawn = (primary == index) & in_band[index] & ~stub_half(element, samples[index])
	for other_index, other in enumerate(junction.elements):
		if other_index != index and stops_at(element, other):
			drawn &= distances[other_index] > DASH_CLEAR
	return drawn[inverse.ravel()]


def stub_half(element: Element, sample: Sample) -> np.ndarray:
	"""Which of @p sample's points lie on @p element's open half, the stub that draws no dash."""
	return (element.open & ~sample.on_a) | (element.open_across & sample.on_a)


def scene(junction: Junction, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points]) -> Painted:
	"""@p junction's scene at J frame points (@p x, @p y), painted at @p zoom with the receiving tile's @p grain."""
	samples = [element_field(junction, element, roadside, x, y) for element in junction.elements]
	distances = np.array([kept_distance(sample) for sample in samples])
	points = np.stack([x, y], 1)
	fillet = fillets(junction, points)
	nearest = np.argmin(distances, 0)
	pick = np.arange(len(x))
	in_band = distances <= 0
	banded = in_band.any(0)
	primary = np.where(banded, np.argmax(in_band, 0), nearest)
	d = np.minimum(distances.min(0), fillet)
	inside = d <= 0
	own_rows = np.zeros(len(x), bool)
	for index, sample in enumerate(samples):
		mine = inside & (primary == index) & banded
		if mine.any():
			# The point's foot on its own band's edge is a kerb only where no other road or fillet covers it.
			across = sample.field.across[mine]
			foot = points[mine] + ((sample.field.side[mine] * BAND_HALF_WIDTH - across)[:, None] *
				normals_at(junction, junction.elements[index], sample, mine, roadside))
			others = [kept_distance(element_field(junction, other, roadside, foot[:, 0], foot[:, 1]))
				for other_index, other in enumerate(junction.elements) if other_index != index]
			foot_drawn = ~np.any([distance < 0 for distance in others], axis=0) & ~in_any_cone(junction, foot)
			other_distance = other_kerbs(junction, index).query(points[mine])[0]
			own = distances[index, mine]
			d[mine] = np.where(foot_drawn, np.maximum(own, -other_distance), -other_distance)
			# A piece's open half is too short for rows of its own, so it takes the junction box's shading.
			stub = stub_half(junction.elements[index], sample)[mine]
			own_rows[np.nonzero(mine)[0]] = foot_drawn & (own >= -other_distance) & ~stub
	# The box is every point a lone band's own cross-section does not reach: there the depth is the way to the nearest
	# drawn kerb, so only rows next to one shade, never a band's edge bent round a fillet or carried on into the box.
	box = inside & ~(own_rows & (in_band.sum(0) == 1))
	if box.any():
		d[box] = -all_kerbs(junction).query(points[box])[0]
	# Past the flank the box draws lanes as a straight does (user, 2026-12-01: the stock crossroads' middle over a
	# whole box read as pasty wear): the stripe of the nearest centreline, and the flat mix off every stripe.
	owner = primary.copy()
	column_shift = np.zeros(len(x))
	on_stripe = np.zeros(len(x), bool)
	middle = box & (d <= -FLANK_DEPTH)
	if middle.any():
		lane_halves = [in_band[index, middle] & ~stub_half(element, sample)[middle]
			for index, (element, sample) in enumerate(zip(junction.elements, samples))]
		reach = np.array([np.where(lane_half, np.abs(sample.field.across[middle]), np.inf)
			for lane_half, sample in zip(lane_halves, samples)])
		centre = BAND_HALF_WIDTH - FLANK_DEPTH - reach.min(0)
		striped = centre > 0
		flat_depth, flat_shift = flat_middle(x[middle], y[middle])
		d[middle] = -np.minimum(-d[middle], np.where(striped, FLANK_DEPTH + centre, flat_depth))
		owner[middle] = np.where(striped, np.argmin(reach, 0), primary[middle])
		column_shift[middle] = np.where(striped, 0.0, flat_shift)
		on_stripe[middle] = striped
	dashes = np.zeros(len(x), bool)
	for index, (element, sample) in enumerate(zip(junction.elements, samples)):
		if element.axis:
			dash = stock_dashes(roadside, element.axis, x, y)
		else:
			dash = (np.abs(sample.field.across) <= DASH_HALF_WIDTH) & (np.abs(sample.field.dash) <= DASH_LENGTH / 2)
		dash &= (primary == index) & inside & sample.field.keep
		if element.open:
			dash &= sample.on_a
		if element.open_across:
			dash &= ~sample.on_a
		if not dash.any():
			continue
		centres = dash_centres(junction, element, sample, x, y)[dash]
		hidden = np.zeros(len(centres), bool)
		for other in junction.elements:
			if other is element or not stops_at(element, other):
				continue
			hidden |= kept_distance(element_field(junction, other, roadside, centres[:, 0], centres[:, 1])) <= DASH_CLEAR
		dashes[np.nonzero(dash)[0][~hidden]] = True
	field_parts = [sample.field for sample in samples]

	def pick_owner(name: str) -> np.ndarray:
		return np.array([getattr(field, name) for field in field_parts])[owner, pick]

	column = pick_owner("column") + column_shift
	# The stock's centre rows lighten round each dash, which reads as a faded dash where the scene drops that dash.
	centre_rows = inside & (d <= -FLANK_DEPTH) & ~(middle & ~on_stripe)
	bare = np.zeros(len(x), bool)
	for index, (element, sample) in enumerate(zip(junction.elements, samples)):
		mine = centre_rows & (owner == index)
		if mine.any():
			bare[mine] = ~dash_drawn(junction, roadside, index, dash_centres(junction, element, sample, x, y)[mine])
	# One draw per cell, since columns folded about each dash's centre read as a row of diamonds.
	low, high = BARE_SPAN
	column = np.where(bare, DASH_FIRST + low + flat_middle(x, y)[1] / 16 * (high - low), column)
	field = Field(d, pick_owner("side"), pick_owner("across"), column, pick_owner("dash"),
		np.zeros(len(x), bool), np.isfinite(d), pick_owner("nearest"))
	profile = PROFILES["grass" if roadside == "snow" else roadside]
	weight = np.zeros(len(x))
	kerb = (d > 0) & (d <= profile.edge_width)
	if kerb.any():
		weight[kerb] = lit_weight(scene_outward(junction, roadside, points[kerb]))
	layers = {}
	for layer in ("strip", "road"):
		value = np.full(len(x), CLEAR, np.uint8)
		on = np.zeros(len(x), bool)
		for index, element in enumerate(junction.elements):
			mine = owner == index
			if not mine.any():
				continue
			own, _ = element_parts(junction, element, roadside)
			sub = Field(*(getattr(field, name)[mine] for name in Field.__dataclass_fields__))
			painted, covers = paint_points(own.road, roadside, x[mine], y[mine], zoom, layer, labels,
				(grain[0][mine], grain[1][mine]), sub, element.axis or "x", weight[mine], dashes[mine])
			value[mine] = painted
			on[mine] = covers
		layers[layer] = (value, on)
	return layered(layers["strip"], layers["road"], d)


def normals_at(junction: Junction, element: Element, sample: Sample, mine: np.ndarray, roadside: str) -> Points:
	"""The normal of @p element's line at the nearest point of each of @p mine's points."""
	own, across = element_parts(junction, element, roadside)
	nearest = sample.field.nearest[mine].astype(int)
	on_a = sample.on_a[mine]
	return np.where(on_a[:, None], across.road.line.normals[np.minimum(nearest, len(across.road.line.normals) - 1)],
		own.road.line.normals[np.minimum(nearest, len(own.road.line.normals) - 1)])


def changed(junction: Junction, roadside: str, x: Points, y: Points, zoom: int, labels: bool, grain: tuple[Points, Points]) -> Painted:
	"""The scene where it differs from the roads painted alone: what a tile draws of @p junction over its own. With
	@p labels, the classes of the pixels whose colour changes, since the box's asphalt differs from a road's only in
	colour, and a cobbled box lays setts on pixels classed as road."""
	whole = scene(junction, roadside, x, y, zoom, labels, grain)
	if labels:
		colour = changed(junction, roadside, x, y, zoom, False, grain)
		return Painted(np.where(colour.on, whole.value, CLEAR).astype(np.uint8), colour.on, whole.kind)
	alone = plain(junction, roadside, x, y, zoom, labels, grain)
	differs = whole.on & (~alone.on | (whole.value != alone.value) | on_joint_rim(junction, x, y, zoom))
	return Painted(np.where(differs, whole.value, CLEAR).astype(np.uint8), differs, whole.kind)


def scene_kinds(junction: Junction, tile: str, zoom: int) -> np.ndarray:
	"""Each pixel's class in @p junction's paved scene on its tile @p tile, J or A, at @p zoom."""
	x, y = tile_points(zoom)
	flat_x, flat_y = x.ravel(), y.ravel()
	shift = junction.across_shift() if tile == "A" else np.zeros(2)
	whole = scene(junction, "paved", flat_x + shift[0], flat_y + shift[1], zoom, True, (flat_x, flat_y))
	return whole.kind.reshape(x.shape)


def asphalt_clearance(junction: Junction, point: tuple[float, float]) -> float:
	"""How far J frame @p point stands outside @p junction's asphalt, the corner rounds included, negative on it."""
	at = np.array([point])
	return float(min(road_distances(junction, "paved", at[:, 0], at[:, 1]).min(), fillets(junction, at)[0]))


EMPTY: Zoomed = {zoom: (Image.fromarray(np.zeros((1, 1), np.uint8), "P"), 0, 0) for zoom in ZOOMS}


def cut_part(cut: Painted, part: str) -> np.ndarray:
	"""Which points of @p cut a @p part takes: all of them, the kerb class alone (the kerb cast layer), the rest (road),
	or the rest split into pavement (verge) and what lies over the receiving tile's roads (asphalt)."""
	if part == "kerb":
		return cut.on & (cut.kind == KERB)
	if part == "road":
		return cut.on & (cut.kind != KERB)
	if part == "verge":
		return cut.on & (cut.kind == PAVEMENT)
	if part == "asphalt":
		return cut.on & (cut.kind != KERB) & (cut.kind != PAVEMENT)
	return cut.on


# Lays a cast's asphalt with setts at normal zoom: its pixels, its asphalt, and the receiving tile's points
# (cobble_sprites.cobbled_cast with a scene's lays).
Cobbles = Callable[[np.ndarray, np.ndarray, Points, Points], np.ndarray]


def scene_surface(changed_at: Callable[[Points, Points, int, tuple[Points, Points]], Painted], slope: int,
		offset: tuple[int, int], part: str, name: str, cobbles: Cobbles | None = None) -> Zoomed | None:
	"""A scene's cut on a tile of @p slope lying @p offset tiles from its own, its @p part (cut_part), on the ground a
	strip's spill there takes. @p changed_at paints the cut at points of the scene's tile frame at a zoom, with the
	receiving tile's grain. None when it draws nothing there at any zoom. With @p cobbles, its cobbled twin at normal
	zoom alone, None where the cut has no asphalt."""
	paints = {}
	for zoom in ZOOMS if cobbles is None else (1,):
		paint_zoom = PAINT_ZOOM[zoom]
		x, y, mapped = surface_points(slope, paint_zoom)
		if 0 not in offset:
			x, y, mapped = side_points(slope, offset, paint_zoom)
		keep = (mapped & ground_outline(slope, paint_zoom)).ravel()
		flat_x, flat_y = x.ravel()[keep], y.ravel()[keep]
		cut = changed_at(flat_x + 16 * offset[0], flat_y + 16 * offset[1], zoom, (flat_x, flat_y))
		on = cut_part(cut, part)
		value = np.full(x.size, CLEAR, np.uint8)
		value[np.nonzero(keep)[0][on]] = cut.value[on]
		paints[zoom] = value.reshape(x.shape)
		if cobbles is not None:
			asphalt = np.zeros(x.size, bool)
			asphalt[np.nonzero(keep)[0][on]] = cut.kind[on] == ASPHALT
			if not asphalt.any():
				return None
			paints[zoom] = cobbles(paints[zoom], asphalt.reshape(x.shape), x, y)
	if all((value == CLEAR).all() for value in paints.values()):
		return None
	result: Zoomed = {}
	for zoom, value in paints.items():
		if (value == CLEAR).all():
			result[zoom] = clear_sprite()
			continue
		image, xoffs, yoffs = cropped_zoom(scaled(value, zoom // PAINT_ZOOM[zoom]), zoom, f"{name} at {offset} on {slope}")
		result[zoom] = (image, xoffs, yoffs - RISE * zoom)
	return result


@cache
def junction_surface(junction: Junction, roadside: str, slope: int, offset: tuple[int, int], labels: bool = False,
		part: str = "all", cobbles: Cobbles | None = None) -> Zoomed | None:
	"""@p junction's cut on a tile of @p slope lying @p offset tiles from J: J's own cut over its pieces and straight
	with no offset, a cast's @p part otherwise, or its cobbled twin (scene_surface)."""
	return scene_surface(lambda x, y, zoom, grain: changed(junction, roadside, x, y, zoom, labels, grain), slope, offset,
		part, f"junction {junction}", cobbles)


def junction_cut(junction: Junction, roadside: str, labels: bool = False) -> Zoomed:
	"""What J draws of @p junction over its own pieces and straight, a flat ground sprite of the tile."""
	return junction_surface(junction, roadside, 0, (0, 0), labels) or EMPTY


@cache
def capped_piece(track: str, cap_end: int, far: str, roadside: str, labels: bool = False, strip: bool = False) -> Zoomed:
	"""@p track's piece stopping square across its heading at its end @p cap_end, a junction's joint, its other end
	@p far: run on, square (tapered to the stock arm) or straight (its bend spread into a straight road)."""
	return paint_road(capped_line(track, cap_end, far), roadside, f"{track} capped at {cap_end}, {far}", labels, strip)


def capped_pieces(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""SPR_ROAD_JUNCTION_PIECE: the far end run on then square, per track from TRACK_UPPER capped at its first, then
	second end."""
	return [capped_piece(track, end, far, roadside, strip=strip) for far in ("diagonal", "square") for track in TRACKS for end in (0, 1)]


def capped_spread_pieces(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""SPR_ROAD_JUNCTION_PIECE_SPREAD: the far end's bend spread into a straight road, per track from TRACK_UPPER capped
	at its first, then second end."""
	return [capped_piece(track, end, "straight", roadside, strip=strip) for track in TRACKS for end in (0, 1)]


def piece_strips() -> list[Zoomed]:
	"""SPR_ROAD_PAVED_STRIPS: the paved pavement strip of each paved piece sprite, in the slot order of the half pieces,
	V ends, square ends, open ends and capped pieces, drawn under every piece of a tile so no strip covers another
	piece's road."""
	return [*half_pieces("paved", strip=True), *v_ends("paved", strip=True), *square_ends("paved", strip=True),
		*open_ends("paved", strip=True), *capped_pieces("paved", strip=True), *capped_spread_pieces("paved", strip=True)]


def junction_sprites() -> list[Zoomed]:
	"""Slot order after the square ends, grass then paved in each block: capped pieces, each junction's cut on J in
	junction_cases order, mixed tiles then V tiles, and capped pieces whose far end spreads, then the paved strips
	(SPR_ROAD_JUNCTION_* in table/sprites.h)."""
	items: list[Zoomed] = []
	for roadside in ROADSIDES:
		items += capped_pieces(roadside)
	cases = junction_cases()
	for block in (cases[:MIXED_CASES], cases[MIXED_CASES:CLOSED_CASES]):
		for roadside in ROADSIDES:
			items += [junction_cut(junction, roadside) for junction in block]
	for roadside in ROADSIDES:
		items += capped_spread_pieces(roadside)
	return items + piece_strips()


def open_junction_sprites() -> list[Zoomed]:
	"""SPR_ROAD_JUNCTION_OPEN, grass then paved: the cut on J of each junction with an open far end, in junction_cases
	order."""
	return [junction_cut(junction, roadside) for roadside in ROADSIDES for junction in junction_cases()[CLOSED_CASES:]]
