"""The diagonal motorway's cross-section as data: the X rows of docs/roads-diagonal-motorway-look.md as numbers, in tile units (16 to a
tile) across a carriageway's centre line. motorway_look.py measures paintings against them, the painter reads them."""
import math
from dataclasses import dataclass
from enum import StrEnum

import numpy as np


class SideKind(StrEnum):
	SHOULDER = "shoulder"
	MEDIAN = "median"


class Facing(StrEnum):
	"""A front side's rail faces the viewer: SE and SW edges, the lower side of a line on screen."""

	FRONT = "front"
	BACK = "back"


class Drawn(StrEnum):
	"""Who draws the section: a diagonal piece or the straight's tile, whose median rail stands further out (X8)."""

	PIECE = "piece"
	STRAIGHT = "straight"


@dataclass(frozen=True)
class Side:
	"""One side of a carriageway: its edge line's inner and outer edge (X2, X3), where its asphalt ends (X4, X5, X7)
	and its rail's foot (X6, X8)."""

	line: tuple[float, float]
	asphalt: float
	rail: float

	@property
	def line_middle(self) -> float:
		return (self.line[0] + self.line[1]) / 2


@dataclass(frozen=True)
class End:
	"""A cap across an open end (X17), each offset measured back along the line from the cap line."""

	rail: float
	asphalt: float
	line_middle: float


@dataclass(frozen=True)
class Dashes:
	"""Lane dashes on straights and pieces alike (X14, U1 B), phase from the tile edge on a straight."""

	width: float
	length: float
	period: float
	phase: float
	slot: int

	@property
	def gap(self) -> float:
		return self.period - self.length


@dataclass(frozen=True)
class RailBuild:
	"""The rail's beam and posts (X9) and its colour slots by facing (X10, X11)."""

	beam: tuple[float, float]
	post_width: float
	post_spacing_straight: float
	posts_per_piece: int
	beam_slot: dict[Facing, int]
	top_slot: dict[Facing, int]
	post_slot: dict[Facing, int]
	# Screen rows a column holds, by zoom: beam alone, and with a post (X9). End-on rails are this many columns wide.
	beam_rows: dict[int, tuple[int, int]]
	post_rows: dict[int, int]
	end_on_width: dict[int, int]


@dataclass(frozen=True, eq=False)
class Offsets:
	"""Per point of a piece's line, how far out from it each edge stands on its shoulder and median side, NaN where the
	piece draws none. The painter draws from it and N1 reads it, so no second record exists."""

	shoulder_rail: np.ndarray
	shoulder_asphalt: np.ndarray
	shoulder_line: np.ndarray
	median_rail: np.ndarray
	median_asphalt: np.ndarray
	median_line: np.ndarray


LANE = 5.0
EDGE_LINE = (5.0, 5.5)
# Screen pixels an edge line is thick along the scan, by zoom, on every track (X2).
LINE_THICKNESS = {1: 1, 2: 2}
SHOULDER_RAIL = 7.5
# 4 x sqrt 2: lone or paired, a piece's median rail lies halfway to a pair partner's centre line (X8).
PIECE_MEDIAN_RAIL = 4 * math.sqrt(2)
STRAIGHT_MEDIAN_RAIL = 6.25
# How far inside its rail's foot a side's asphalt stops, as the straight draws it at 1x and 2x alike (X4, X5, X7): a
# back rail stands just past the asphalt's edge, a front one keeps it clear of the beam. Between, it follows frontness.
BACK_INSET = 0.25
FRONT_INSET = 1.0
RAMP_MIN = 4.0
# N1's limit on how fast an offset can change along a line: the ramp from the straight's median rail to a piece's over
# its shortest run.
RAMP_RATE = (STRAIGHT_MEDIAN_RAIL - PIECE_MEDIAN_RAIL) / RAMP_MIN
DASHES = Dashes(width=0.5, length=2.0, period=4.0, phase=1.5, slot=12)
# The straight's dash period on screen at 1x, DASHES.period units along a tile axis (F8).
DASH_SCREEN_PERIOD = 4 * math.sqrt(5)
LINE_SLOT = 12
RAIL_BUILD = RailBuild(
	beam=(1.0, 1.8), post_width=0.35, post_spacing_straight=2.0, posts_per_piece=6,
	beam_slot={Facing.BACK: 20, Facing.FRONT: 21}, top_slot={Facing.BACK: 21, Facing.FRONT: 22},
	post_slot={Facing.BACK: 19, Facing.FRONT: 20},
	beam_rows={1: (1, 2), 2: (2, 3)}, post_rows={1: 1, 2: 2}, end_on_width={1: 1, 2: 2})
# A rail stands upright where its beam's wall is narrower across a pixel row than the zoom (X11, F2): a unit tangent
# moves 2 x steepness across the screen and sqrt(2 - steepness²) down it, and the beam stands BEAM_HEIGHT high.
BEAM_HEIGHT = RAIL_BUILD.beam[1] - RAIL_BUILD.beam[0]
UPRIGHT_AT = math.sqrt(2 / (4 * BEAM_HEIGHT * BEAM_HEIGHT + 1))
# A rail shows its front's colours past this frontness (X10, F3, U4 A), so an upright rail is never front.
RAIL_FRONT_AT = UPRIGHT_AT
# Posts on a piece's rail: posts_per_piece to a piece's 8 x sqrt 2 units along its heading (X9, F7).
POST_SPACING = 8 * math.sqrt(2) / RAIL_BUILD.posts_per_piece
# Pieces paint these zooms, 4x is their 2x doubled as on the straight (X12, U3 A).
ZOOMS = (1, 2)
# A cap's turned edge line, centred this far in from its line (X17).
CAP_LINE_MIDDLE = 2.25


def screen_arc(points: np.ndarray) -> np.ndarray:
	"""Per point of a line through @p points (n, 2) on flat ground, its length on screen at 1x from the first (F8)."""
	step = np.diff(np.asarray(points), axis=0)
	lengths = np.hypot(2 * (step[:, 1] - step[:, 0]), step[:, 0] + step[:, 1])
	return np.concatenate([[0.0], np.cumsum(lengths)])


def dash_plan(screen_length: float) -> tuple[int, float]:
	"""How many dashes a stretch of lane line @p screen_length px long on screen at 1x holds and their period there, so
	they run as even on screen as the straight's (F8, U5 A). Dash k covers the period's middle half. A stretch under
	half a period, as a stub's before its cap, holds none, since one dash there came out a stray 2 px tick."""
	count = round(screen_length / DASH_SCREEN_PERIOD)
	return count, screen_length / count if count else DASH_SCREEN_PERIOD


def frontness(normals: np.ndarray, side: float) -> np.ndarray:
	"""How far a rail on @p side (+1 along the normal, -1 against it) of a line with @p normals (..., 2) faces the viewer,
	from 0 (back, or upright on screen) to 1 (front, as a straight's SE and SW edges). Continuous in the line's screen
	direction, so a bend's section never jumps where its facing turns."""
	return np.clip((np.asarray(normals) * side).sum(-1), 0.0, 1.0)


def steepness(normals: np.ndarray) -> np.ndarray:
	"""How near level on screen a line with @p normals (..., 2) runs (F2): 0 on left and right tracks, 1 on a straight,
	1.41 on upper and lower tracks."""
	return np.abs(np.asarray(normals).sum(-1))


def upright(normals: np.ndarray) -> np.ndarray:
	"""Where a rail along a line with @p normals is seen end-on, drawn as cells one zoom wide down the screen (F2)."""
	return steepness(normals) < UPRIGHT_AT


def rail_front(normals: np.ndarray, side: float) -> np.ndarray:
	"""Where a rail on @p side of a line with @p normals shows its front's colours (X10, F3)."""
	return frontness(normals, side) > RAIL_FRONT_AT


def post_places(low: float, high: float) -> np.ndarray:
	"""The places between @p low and @p high along a piece's diagonal heading, in its tile's frame, where its posts
	stand (F7): a grid fixed to the tile, so every cut and both pieces on a shared rail put them alike."""
	steps = np.arange(np.ceil(low / POST_SPACING - 0.5), np.floor(high / POST_SPACING - 0.5) + 1)
	return (steps + 0.5) * POST_SPACING


def upright_column(x: np.ndarray | float, zoom: int) -> np.ndarray:
	"""The left column of an upright rail's cells in a pixel row, @p x the beam's middle line's screen x at the row's
	centre (F11)."""
	return np.floor(np.asarray(x) - zoom / 2 + 0.5).astype(int)


def inset(front: np.ndarray | float) -> np.ndarray | float:
	"""How far inside its rail's foot a side's asphalt stops at frontness @p front (X4, X5, X7)."""
	return BACK_INSET + front * (FRONT_INSET - BACK_INSET)


def asphalt_edge(kind: SideKind, rail: np.ndarray | float, front: np.ndarray | float,
		share: np.ndarray | float = 1.0) -> np.ndarray | float:
	"""Where a side's asphalt stops, from its rail's foot. A median's runs to the rail on a piece (X8 with X5, U7 A)
	and never stops inside the edge line on the straight (X7).

	Args:
		kind: shoulder or median.
		rail: the side's rail foot.
		front: the side's frontness, 0 back to 1 front.
		share: how far a median is from the straight's section (0) to a piece's (1), as its rail has moved (X16).

	Returns:
		The asphalt's edge, an array where any argument is one.
	"""
	if kind is SideKind.SHOULDER:
		return rail - inset(front)
	return np.maximum(EDGE_LINE[1], rail - inset(front) * (1 - share))


def side(kind: SideKind, front: float, drawn: Drawn = Drawn.PIECE) -> Side:
	"""The section of one side at @p front, a frontness, as a piece or the straight's tile draws it."""
	if kind is SideKind.SHOULDER:
		rail = SHOULDER_RAIL
	else:
		rail = PIECE_MEDIAN_RAIL if drawn is Drawn.PIECE else STRAIGHT_MEDIAN_RAIL
	share = 1.0 if drawn is Drawn.PIECE else 0.0
	return Side(EDGE_LINE, float(asphalt_edge(kind, rail, front, share)), rail)


def cap(front: float) -> End:
	"""A cap's offsets in from its line (X17, F10), @p front the frontness of its outward normal: one facing the viewer
	keeps its asphalt clear of the beam as a front side does."""
	return End(rail=0.0, asphalt=float(inset(front)), line_middle=CAP_LINE_MIDDLE)
