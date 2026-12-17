"""Motorway tiles: the pieces each tile draws, read from its neighbours as the engine will, and each piece's exact shape.

A motorway tile is one-way and laid by hand (DESIGN.md Highways). It draws its lanes, then each long edge: half the
median where a motorway tile running the other way lies beside it, else a hard shoulder with a guardrail. A shoulder
whose neighbour along carries the median swings its rail out from the median's, a ramp opens the shoulder and its
neighbours taper toward it, and a tile meeting an ordinary road fades into it. The lanes keep the 10 units in the
middle where road vehicles drive, and each edge band the 3 units beside them. A merge is a ramp whose side road is
another motorway side, so its opening takes that side's whole width and keeps its rails. Before a bridge head the
rails, lines and asphalt narrow to the bridge's deck, which the head and span draw between the bridge type's own
railings, and a waypoint stands a sign gantry over the lanes, cut apart from the ground since it is drawn above
vehicles. A slip peels when its first tile bends to run alongside right after its ramp, merge or split, and it then
runs straight on beside the carriageway. One long piece across both rows draws a lane leaving or joining over three
tiles. Its outer rail swings out in one smooth S beside a painted gore, and the slip fades to road or widens on the
fourth.
motorway_mockup.py sketches the pieces for Gemini and motorway_sprites.py cuts them.
"""
from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from functools import cache
from itertools import pairwise

import numpy as np
from PIL import Image, ImageDraw

import motorway_section as ms
from junction_sprites import ROOT, ogfx_sprites, palette_rgb

ART = ROOT / "art/motorway"

DIRS = ("ne", "se", "sw", "nw")
STEP = {"ne": (-1, 0), "se": (0, 1), "sw": (1, 0), "nw": (0, -1)}
REVERSE = {"ne": "sw", "sw": "ne", "se": "nw", "nw": "se"}
AXIS = {"ne": "x", "sw": "x", "se": "y", "nw": "y"}
OTHER_AXIS = {"x": "y", "y": "x"}
# Each axis's long edges, low then high across, and its ends, low then high along.
EDGES = {"x": ("nw", "se"), "y": ("ne", "sw")}
ENDS = {"x": ("ne", "sw"), "y": ("nw", "se")}
# Where each tile edge lies: the coordinate it fixes and its value.
EDGE_AT = {"ne": (0, 0.0), "sw": (0, 16.0), "nw": (1, 0.0), "se": (1, 16.0)}
# The ground plane z = a x + b y + k of an inclined tile by its raised edge, z in pixels of height.
PLANES = {None: (0.0, 0.0, 0.0), "sw": (0.5, 0.0, 0.0), "ne": (-0.5, 0.0, 8.0), "se": (0.0, 0.5, 0.0), "nw": (0.0, -0.5, 8.0)}
GRASS_SPRITES = {None: 3981, "sw": 3984, "se": 3987, "nw": 3990, "ne": 3993}
# OpenGFX's country road: the straight Y road, GetRoadSpriteOffset by RoadBits (NW 1, SW 2, SE 4, NE 8), slopes.
ROAD_Y = 1332
ROAD_OFFSETS = [0, 18, 17, 7, 16, 0, 10, 5, 15, 8, 1, 4, 9, 3, 6, 2]
ROAD_BITS = {"nw": 1, "sw": 2, "se": 4, "ne": 8}
ROAD_SLOPE_OFFSETS = {"ne": 11, "se": 12, "sw": 13, "nw": 14}

# Rows above a tile's top corner a piece's canvas holds, at normal zoom: a raised slope's 8 and a rail on top.
TOP = 12
CANVAS = (64, TOP + 32)

# Tile units across a straight tile. The lanes are where road vehicles drive, 1 unit wider than OpenGFX's road.
LANES = (3.0, 13.0)
ORDINARY = (3.6, 12.4)
BAND = 3.0
LANE_LINE = (7.75, 8.25)
# A dash every 4 units along, as OpenGFX's centre line, so the lane line spacing matches ordinary roads.
DASH_ON = (1.5, 3.5)
DASH_PERIOD = 4.0
# Band units from the tile edge: the edge line, and by the band's kind the rail and where the asphalt starts.
EDGE_LINE = (2.5, 3.0)
BROAD_LINE = (2.4, 3.0)
RAIL = {"M": 1.75, "S": 0.5}
ASPHALT = {"M": 2.0, "S": 0.75}
RAMP_ASPHALT = 0.3
# A taper's outer line, from the edge line at its far end to the ramp's outer line.
TAPER_LINE = (2.75, 0.6)
OUTER_LINE = 0.6
THIN = 0.45
# Along a ramp tile, where the side road's asphalt comes in: OpenGFX's road on the side road's tile.
RAMP_OPENING = ORDINARY
RAIL_BEAM = (1.0, 1.8)
POST_SPACING = 2.0
POST_WIDTH = 0.35
# A merge's opening along its ramp tile: the joining side's asphalt, shoulders included.
MERGE_OPENING = (0.75, 15.25)
# A taper toward a merge keeps its rail, so its outer line ends inside it.
MERGE_TAPER_LINE = (2.75, 1.0)
# A peel's frame runs across from the carriageway's far edge, 16 at the slip's side, 32 past its first tile.
PEEL_SEAM = 16.0

# A bridge's road between OpenGFX's head railings (3.5 to 12.2 units across), the rail and edge line inset from it.
DECK = (3.6, 12.4)
DECK_RAIL = 0.35
DECK_LINE = (0.8, 1.25)
# OpenGFX's bridge head ramps by the direction to the span: the generic recoloured head and the wooden bridge's.
HEAD_SPRITES = {"ne": (2449, 2531), "se": (2452, 2529), "sw": (2450, 2530), "nw": (2451, 2532)}
# A closing rail across the median at a bridge's end, this far inside the tile.
CLOSING_INSET = 0.3
# A dead end (K14): its end rail's foot in from the tile's end, the turned line's middle, as a piece's cap has it
# (X17), and how far in from the end the lanes hold no dash, which clears one whole dash at either end.
DEAD_RAIL = 0.5
DEAD_LINE = DEAD_RAIL + ms.CAP_LINE_MIDDLE
DEAD_DASH_CLEAR = 4.0

# A waypoint's sign gantry, in tile units across and pixels of height, its canvas taller than a ground piece's.
GANTRY_TOP = 16
GANTRY_CANVAS = (64, GANTRY_TOP + 32)
GANTRY_ALONG = 8.0
GANTRY_POSTS = (0.3, 15.7)
GANTRY_POST = 0.35
GANTRY_BEAM = (18.0, 21.0)
GANTRY_BEAM_DEPTH = 0.4
GANTRY_SIGNS = ((3.4, 7.6), (8.4, 12.6))
GANTRY_SIGN_Z = (11.0, 18.0)
GANTRY_SIGN_DEPTH = 0.1
# Supersampling for the rail and shrub polygons.
SUPER = 4

Pos = tuple[int, int]


def smooth(t: np.ndarray | float) -> np.ndarray:
	t = np.clip(t, 0.0, 1.0)
	return t * t * (3 - 2 * t)


def step(pos: Pos, direction: str, count: int = 1) -> Pos:
	dx, dy = STEP[direction]
	return pos[0] + dx * count, pos[1] + dy * count


def direction_to(a: Pos, b: Pos) -> str:
	delta = (b[0] - a[0], b[1] - a[1])
	return next(d for d, s in STEP.items() if s == delta)


# The map.


@dataclass(frozen=True)
class Mway:
	"""A motorway tile: its road edges, the edge its traffic leaves by, its ground slope, a ramp's side road edge.

	A bridge head's @p head is the way its bridge leaves it. The head draws the bridge's deck alone, up a ramp on flat
	ground or level on a slope. A @p tunnel mouth is a head too, which the road type draws, so the tile before it
	narrows as before a bridge.
	"""

	arms: frozenset[str]
	flow: str
	slope: str | None = None
	side: str | None = None
	head: str | None = None
	tunnel: bool = False


@dataclass(frozen=True)
class Road:
	arms: frozenset[str]


@dataclass(frozen=True)
class Span:
	"""A motorway bridge's middle over a tile, one level up."""

	axis: str


@dataclass
class Layout:
	"""Map tiles by (x, y): motorway and ordinary road, the ground slope and height of every tile shown, bridge spans and
	the motorway tiles that are waypoints."""

	tiles: dict[Pos, Mway | Road] = field(default_factory=dict)
	ground: dict[Pos, tuple[str | None, int]] = field(default_factory=dict)
	spans: dict[Pos, Span] = field(default_factory=dict)
	waypoints: set[Pos] = field(default_factory=set)

	def area(self, x0: int, y0: int, x1: int, y1: int, slope: str | None = None, height: int = 0) -> None:
		for x in range(x0, x1 + 1):
			for y in range(y0, y1 + 1):
				self.ground[(x, y)] = (slope, height)

	def side(self, path: list[Pos], heads: tuple[int, ...] = (), closed: bool = False) -> None:
		"""One carriageway along @p path in its traffic's order, a ring when @p closed. The tiles at the @p heads indices
		are bridge heads."""
		count = len(path)
		for i, pos in enumerate(path):
			if pos in self.spans:
				continue
			after = path[(i + 1) % count] if closed or i + 1 < count else None
			before = path[i - 1] if closed or i > 0 else None
			out = direction_to(pos, after) if after else REVERSE[direction_to(pos, before)]
			back = direction_to(pos, before) if before else REVERSE[out]
			slope, _ = self.ground.get(pos, (None, 0))
			head = None
			if i in heads:
				head = out if after in self.spans else back
			self.tiles[pos] = Mway(frozenset({back, out}), out, slope, head=head)

	def road(self, path: list[Pos]) -> None:
		for a, b in pairwise(path):
			for pos, arm in ((a, direction_to(a, b)), (b, direction_to(b, a))):
				tile = self.tiles.get(pos)
				if isinstance(tile, Mway):
					continue
				arms = tile.arms if isinstance(tile, Road) else frozenset()
				self.tiles[pos] = Road(arms | {arm})

	def ramp(self, pos: Pos, side: str, length: int = 2, path: list[Pos] | None = None) -> None:
		"""A ramp on the motorway tile at @p pos, its side road running @p length tiles straight out from @p side, or
		along @p path from the tile there."""
		tile = self.tiles[pos]
		assert isinstance(tile, Mway)
		self.tiles[pos] = Mway(tile.arms | {side}, tile.flow, tile.slope, side)
		self.road([pos] + (path or [step(pos, side, n) for n in range(1, length + 1)]))

	def merge(self, pos: Pos, side: str, length: int = 3, joining: bool = True, path: list[Pos] | None = None) -> None:
		"""A merge on the motorway tile at @p pos: another side runs @p length tiles straight out from @p side, or along
		@p path from the tile there. Its traffic joins there, or leaves it for a split."""
		tile = self.tiles[pos]
		assert isinstance(tile, Mway)
		joined = Mway(tile.arms | {side}, tile.flow, tile.slope, side)
		if path is None:
			path = [step(pos, side, n) for n in range(length, 0, -1)]
			self.side(path if joining else path[::-1])
		else:
			# The join tile goes in the path so the side's first tile turns toward it, then takes its ramp back.
			self.side(path[::-1] + [pos] if joining else [pos] + path)
		self.tiles[pos] = joined


def is_straight(tile: Mway) -> bool:
	return any(REVERSE[arm] in tile.arms for arm in tile.arms)


def straight_axis(tile: Mway) -> str:
	return AXIS[tile.flow]


def bend_arms(tile: Mway) -> tuple[str, str]:
	"""A bend's two road edges in DIRS order."""
	return tuple(d for d in DIRS if d in tile.arms)  # type: ignore[return-value]


def motion(tile: Mway | Road | None, axis: str) -> str | None:
	"""The way a motorway tile's traffic moves along @p axis, which a bend has on each axis, else None."""
	if not isinstance(tile, Mway):
		return None
	if is_straight(tile):
		return tile.flow if AXIS[tile.flow] == axis else None
	entry = next(arm for arm in tile.arms if arm != tile.flow)
	for moving in (REVERSE[entry], tile.flow):
		if AXIS[moving] == axis:
			return moving
	return None


def opposite_beside(layout: Layout, pos: Pos, edge: str) -> bool:
	"""Whether the tile across @p edge is motorway running the other way along that edge: a median edge."""
	parallel = OTHER_AXIS[AXIS[edge]]
	mine = motion(layout.tiles.get(pos), parallel)
	theirs = motion(layout.tiles.get(step(pos, edge)), parallel)
	return mine is not None and theirs == REVERSE[mine]


def is_merge(layout: Layout, pos: Pos) -> bool:
	"""Whether the ramp on the motorway tile at @p pos joins another motorway side rather than an ordinary road."""
	tile = layout.tiles[pos]
	return isinstance(tile, Mway) and tile.side is not None and isinstance(layout.tiles.get(step(pos, tile.side)), Mway)


def bridge_beyond(layout: Layout, pos: Pos, end: str) -> bool:
	"""Whether the tile past @p end is a bridge head or tunnel mouth leading on away from @p pos."""
	neighbour = layout.tiles.get(step(pos, end))
	return isinstance(neighbour, Mway) and neighbour.head == end


# The pieces.


@dataclass(frozen=True)
class Band:
	"""One long edge of a straight tile: its kind, M for half a median or S for a shoulder, and what each end meets.

	An end can meet a median on a shoulder ("M", the rail swings out from the median's), a ramp next along ("taper"),
	a merge next along ("mtaper", its rail kept), a bridge head ("bridge", narrowing to the deck) or an ordinary road
	("end"). A ramp's own side road edge is open, a merge's across the joining side's width. Where nothing lies past
	the end ("dead") the band stops at an end rail, and both ends can.
	"""

	kind: str
	ramp: bool = False
	low: str | None = None
	high: str | None = None
	merge: bool = False

	def name(self) -> str:
		if self.ramp:
			return "merge" if self.merge else "ramp"
		ends = "".join(f"_{end}{feature}" for end, feature in (("lo", self.low), ("hi", self.high)) if feature)
		return f"{self.kind}{ends}"


@dataclass(frozen=True)
class Lanes:
	axis: str
	slope: str | None = None
	fade_low: bool = False
	fade_high: bool = False
	bridge_low: bool = False
	bridge_high: bool = False
	dead_low: bool = False
	dead_high: bool = False

	def name(self) -> str:
		ends = (
			("fade", "lo", self.fade_low), ("fade", "hi", self.fade_high), ("bridge", "lo", self.bridge_low),
			("bridge", "hi", self.bridge_high), ("dead", "lo", self.dead_low), ("dead", "hi", self.dead_high),
		)
		features = "".join(f"_{kind}{end}" for kind, end, on in ends if on)
		return f"lanes_{self.axis}{'_' + self.slope if self.slope else ''}{features}"


@dataclass(frozen=True)
class Edge:
	axis: str
	slope: str | None
	edge: str
	band: Band

	def name(self) -> str:
		return f"edge_{self.axis}{'_' + self.slope if self.slope else ''}_{self.edge}_{self.band.name()}"


@dataclass(frozen=True)
class BendLanes:
	arms: tuple[str, str]

	def name(self) -> str:
		return f"bend_{''.join(self.arms)}_lanes"


@dataclass(frozen=True)
class Arc:
	"""A bend's outer arc, its kind at each arm in the arms' order: where it meets that arm's straight."""

	arms: tuple[str, str]
	ends: tuple[str, str]

	def name(self) -> str:
		return f"bend_{''.join(self.arms)}_arc_{''.join(self.ends)}"


@dataclass(frozen=True)
class Inside:
	arms: tuple[str, str]
	kind: str

	def name(self) -> str:
		return f"bend_{''.join(self.arms)}_inside_{self.kind}"


@dataclass(frozen=True)
class Ramp:
	"""A bridge head's deck on flat ground, climbing the way its bridge leaves: the road type's bridge sprites 2 to 5."""

	direction: str

	def name(self) -> str:
		return f"bridge_ramp_{self.direction}"


@dataclass(frozen=True)
class Deck:
	"""A bridge's level deck along @p axis, over a span or on a head on a slope: the road type's bridge sprites 0 and 1."""

	axis: str

	def name(self) -> str:
		return f"bridge_deck_{self.axis}"


@dataclass(frozen=True)
class Gantry:
	"""One part of a waypoint's sign gantry over a carriageway whose traffic leaves by @p flow: the post behind the lanes
	("back"), the beam with its signs ("beam") or the post in front ("front"), drawn behind, above and in front of
	vehicles."""

	flow: str
	part: str

	def name(self) -> str:
		return f"gantry_{self.flow}_{self.part}"


@dataclass(frozen=True)
class LongPeel:
	"""One tile of a slip peeling off or into its carriageway over LONG_PEEL_TILES tiles.

	The slip lies across the carriageway's @p side edge and runs on toward @p out. @p step counts tiles along from the
	join, 0 for the ramp, merge or split tile and the slip's first tile beside it, and @p slip says which of the two
	rows the tile is in: the slip's, or the carriageway's, where the piece stands for the band on @p side. A @p merge
	slip is another motorway side, else an ordinary road. An exit and an entry draw alike.
	"""

	side: str
	out: str
	step: int
	slip: bool
	merge: bool

	def name(self) -> str:
		row = "slip" if self.slip else "lane"
		return f"{'mpeel' if self.merge else 'peel'}_{self.side}_{self.out}_{row}{self.step}"


Piece = Lanes | Edge | BendLanes | Arc | Inside | Ramp | Deck | Gantry | LongPeel
GANTRY_PARTS = ("back", "beam", "front")


def is_flat(layout: Layout, pos: Pos) -> bool:
	return layout.ground.get(pos, (None, 0))[0] is None


def runs_on(layout: Layout, pos: Pos, end: str) -> bool:
	"""Whether the motorway lanes at @p pos run on past @p end at full width, into no road end or bridge."""
	beyond = layout.tiles.get(step(pos, end))
	road_end = isinstance(beyond, Road) and REVERSE[end] in beyond.arms
	return not road_end and not bridge_beyond(layout, pos, end)


def plain_lane(layout: Layout, pos: Pos, flow: str) -> bool:
	"""Whether the tile at @p pos is a flat straight of the carriageway flowing @p flow whose lanes run on plain at both
	ends, with no bridge, road end or waypoint, so a peel's band piece fits beside them."""
	tile = layout.tiles.get(pos)
	if not isinstance(tile, Mway) or tile.flow != flow or tile.slope or not is_straight(tile) or tile.head or tile.tunnel:
		return False
	if pos in layout.waypoints:
		return False
	return all(runs_on(layout, pos, end) for end in ENDS[straight_axis(tile)])


def runs_alongside(layout: Layout, pos: Pos, first: Mway | Road, out: str) -> bool:
	"""Whether the tile at @p pos carries a peeling slip whose first tile is @p first straight on toward @p out: flat,
	the same kind of road, with no junction, ramp, bridge, tunnel or waypoint."""
	tile = layout.tiles.get(pos)
	if tile is None or type(tile) is not type(first) or not is_flat(layout, pos):
		return False
	if tile.arms != frozenset({out, REVERSE[out]}):
		return False
	if pos in layout.waypoints:
		return False
	return not isinstance(tile, Mway) or (tile.side is None and tile.head is None and not tile.tunnel)


def lone_peel_end(layout: Layout, pos: Pos) -> str | None:
	"""The end of the ramp, merge or split tile at @p pos where its slip runs alongside, taken alone, or None.

	A slip peels when its first tile is a flat bend turning along the motorway, downstream off an exit or upstream into
	an entry, and it runs straight alongside for LONG_PEEL_TILES - 1 more flat tiles, beside plain carriageway until
	the gore closes. The engine also wants a road slip one-way with the carriageway's flow, which a layout can't say.
	"""
	tile = layout.tiles.get(pos)
	if not isinstance(tile, Mway) or tile.side is None or not plain_lane(layout, pos, tile.flow):
		return None
	first_pos = step(pos, tile.side)
	first = layout.tiles.get(first_pos)
	join = REVERSE[tile.side]
	if first is None or len(first.arms) != 2 or join not in first.arms or not is_flat(layout, first_pos):
		return None
	out = next(arm for arm in first.arms if arm != join)
	if AXIS[out] != straight_axis(tile):
		return None
	if isinstance(first, Mway) and out != (tile.flow if first.flow == out else REVERSE[tile.flow]):
		return None
	if not all(runs_alongside(layout, step(first_pos, out, k), first, out) for k in range(1, LONG_PEEL_TILES)):
		return None
	# A motorway slip's last tile widens to a whole carriageway, which a road end or bridge past it would cut off.
	if isinstance(first, Mway) and not runs_on(layout, step(first_pos, out, LONG_PEEL_TILES - 1), out):
		return None
	for k in range(1, LONG_PEEL_TILES - 1):
		lane = step(pos, out, k)
		lane_tile = layout.tiles.get(lane)
		if not plain_lane(layout, lane, tile.flow) or not isinstance(lane_tile, Mway) or lane_tile.side is not None:
			return None
	return out


def peel_places(pos: Pos, side: str, out: str) -> tuple[list[Pos], list[Pos]]:
	"""The carriageway's tiles a peel off @p pos draws until the gore closes, and the slip's first LONG_PEEL_TILES."""
	first = step(pos, side)
	return [step(pos, out, k) for k in range(LONG_PEEL_TILES - 1)], [step(first, out, k) for k in range(LONG_PEEL_TILES)]


def peel_claims(pos: Pos, side: str, out: str) -> set[tuple[Pos, str]]:
	"""The tile edges a peel off @p pos draws on: its band's edge on each carriageway tile, every edge of a slip tile."""
	lanes, slips = peel_places(pos, side, out)
	return {(lane, side) for lane in lanes} | {(slip, edge) for slip in slips for edge in DIRS}


def nearby(pos: Pos, along: int, across: int) -> list[Pos]:
	"""The tiles less than @p along away on either axis and at most @p across off it, in a fixed order."""
	x, y = pos
	reach = range(1 - along, along)
	offsets = range(-across, across + 1)
	return sorted({(x + a, y + b) for a in reach for b in offsets} | {(x + b, y + a) for a in reach for b in offsets})


def peel_end(layout: Layout, pos: Pos) -> str | None:
	"""lone_peel_end's end for the ramp, merge or split at @p pos, or None where another peel draws on its tiles' edges.
	Two gores can't share an edge, so both slips then meet square on."""
	tile = layout.tiles.get(pos)
	out = lone_peel_end(layout, pos)
	if out is None or not isinstance(tile, Mway) or tile.side is None:
		return None
	mine = peel_claims(pos, tile.side, out)
	for other in nearby(pos, 2 * LONG_PEEL_TILES, 2):
		other_tile = layout.tiles.get(other)
		other_out = lone_peel_end(layout, other) if other != pos else None
		if other_out is None or not isinstance(other_tile, Mway) or other_tile.side is None:
			continue
		if mine & peel_claims(other, other_tile.side, other_out):
			return None
	return out


def peel_tiles(layout: Layout, pos: Pos) -> list[tuple[Pos, LongPeel]]:
	"""Each tile a peel off the ramp, merge or split at @p pos draws, with its piece. None for a square-on slip."""
	out = peel_end(layout, pos)
	tile = layout.tiles.get(pos)
	if out is None or not isinstance(tile, Mway) or tile.side is None:
		return []
	merge = is_merge(layout, pos)
	lanes, slips = peel_places(pos, tile.side, out)
	lane_pieces = [(at, LongPeel(tile.side, out, k, False, merge)) for k, at in enumerate(lanes)]
	slip_pieces = [(at, LongPeel(tile.side, out, k, True, merge)) for k, at in enumerate(slips)]
	return lane_pieces + slip_pieces


def long_peel_pieces() -> list[LongPeel]:
	"""Every long peel piece in motorway.grf's slot order: by axis, the slip's side and the way it runs on in the art's
	order, a road slip then a motorway one, the carriageway's tiles then the slip's."""
	return [
		LongPeel(side, out, k, slip, merge)
		for axis in ("x", "y") for side in EDGES[axis] for out in ENDS[axis] for merge in (False, True)
		for slip, count in ((False, LONG_PEEL_TILES - 1), (True, LONG_PEEL_TILES)) for k in range(count)
	]


def long_peels(layout: Layout, pos: Pos) -> list[LongPeel]:
	"""The long peel pieces the tile at @p pos draws, from every peeling ramp, merge or split within a peel's reach."""
	return [piece for join in nearby(pos, LONG_PEEL_TILES, 1) for at, piece in peel_tiles(layout, join) if at == pos]


def draws_pieces(layout: Layout, pos: Pos) -> bool:
	"""Whether the tile at @p pos draws motorway pieces: a motorway tile, or an ordinary road peeling off one."""
	tile = layout.tiles.get(pos)
	return isinstance(tile, Mway) or (isinstance(tile, Road) and bool(long_peels(layout, pos)))


def base_kind(layout: Layout, pos: Pos, edge: str) -> str:
	return "M" if opposite_beside(layout, pos, edge) else "S"


def facing_kind(layout: Layout, pos: Pos, side: str, arm: str) -> str | None:
	"""The band kind a motorway tile shows on @p side where its @p arm meets the neighbour, or None for no band."""
	tile = layout.tiles.get(pos)
	if not isinstance(tile, Mway) or tile.head or arm not in tile.arms:
		return None
	if is_straight(tile):
		if AXIS[arm] != straight_axis(tile) or tile.side == side:
			return None
		return base_kind(layout, pos, side)
	other = next(a for a in tile.arms if a != arm)
	if side == other:
		return bend_inside(layout, pos)
	return arc_end(layout, pos, arm)


def straight_band(layout: Layout, pos: Pos, edge: str) -> Band:
	tile = layout.tiles[pos]
	assert isinstance(tile, Mway)
	if tile.side == edge:
		return Band("S", ramp=True, merge=is_merge(layout, pos))
	kind = base_kind(layout, pos, edge)
	features = []
	for end in ENDS[straight_axis(tile)]:
		neighbour = layout.tiles.get(step(pos, end))
		feature = None
		if bridge_beyond(layout, pos, end):
			feature = "bridge"
		elif isinstance(neighbour, Road) and REVERSE[end] in neighbour.arms:
			feature = "end"
		elif isinstance(neighbour, Mway) and neighbour.side == edge and is_straight(neighbour):
			# A peel's taper starts on its own ramp tile, so the tile before keeps its plain shoulder.
			if peel_end(layout, step(pos, end)) is None:
				feature = "mtaper" if is_merge(layout, step(pos, end)) else "taper"
		elif kind == "S" and facing_kind(layout, step(pos, end), edge, REVERSE[end]) == "M":
			feature = "M"
		features.append(feature)
	return Band(kind, False, features[0], features[1])


def arc_end(layout: Layout, pos: Pos, arm: str) -> str:
	"""A bend's outer arc kind where it meets @p arm: by the edge it runs along there, or the median of the straight there."""
	tile = layout.tiles[pos]
	assert isinstance(tile, Mway)
	other = next(a for a in tile.arms if a != arm)
	edge = REVERSE[other]
	if opposite_beside(layout, pos, edge):
		return "M"
	neighbour = layout.tiles.get(step(pos, arm))
	if isinstance(neighbour, Mway) and is_straight(neighbour) and not neighbour.head and opposite_beside(layout, step(pos, arm), edge):
		return "M"
	return "S"


def bend_inside(layout: Layout, pos: Pos) -> str:
	"""A bend's inside corner: half a median where either straight it joins has one on that side."""
	tile = layout.tiles[pos]
	assert isinstance(tile, Mway)
	a, b = bend_arms(tile)
	for arm, other in ((a, b), (b, a)):
		neighbour = layout.tiles.get(step(pos, arm))
		if isinstance(neighbour, Mway) and is_straight(neighbour) and not neighbour.head and opposite_beside(layout, step(pos, arm), other):
			return "M"
	diagonal = layout.tiles.get(step(step(pos, a), b))
	for axis in ("x", "y"):
		mine, theirs = motion(tile, axis), motion(diagonal, axis)
		if mine is not None and theirs == REVERSE[mine]:
			return "M"
	return "S"


# The band end features a slope keeps, a ramp's taper and a bridge's narrowing, whose rails break without their own piece.
SLOPE_FEATURES = {None, "taper", "bridge"}


def tile_pieces(layout: Layout, pos: Pos) -> list[Piece]:
	"""The pieces a motorway tile or a peeling slip's tile draws, lanes first, as the engine will pick them, and a
	waypoint's gantry last. A carriageway tile beside a peel draws its piece in place of that edge's band."""
	tile = layout.tiles[pos]
	peels = long_peels(layout, pos)
	slip: list[Piece] = [piece for piece in peels if piece.slip]
	if slip:
		return slip
	if not isinstance(tile, Mway):
		return []
	if not is_straight(tile):
		arms = bend_arms(tile)
		ends = (arc_end(layout, pos, arms[0]), arc_end(layout, pos, arms[1]))
		return [BendLanes(arms), Arc(arms, ends), Inside(arms, bend_inside(layout, pos))]
	axis = straight_axis(tile)
	if tile.tunnel:
		return []
	if tile.head:
		return [Ramp(tile.head) if tile.slope is None else Deck(axis)]
	fades = [isinstance(n := layout.tiles.get(step(pos, end)), Road) and REVERSE[end] in n.arms for end in ENDS[axis]]
	bridges = [bridge_beyond(layout, pos, end) for end in ENDS[axis]]
	if tile.slope is not None:
		fades = [False, False]
	# More than one feature at once, which no piece draws, takes the plain lanes, median or shoulder, and so does a slope's
	# merge taper, whose rail runs on unbroken. The engine refuses ramps, road ends and partings on slopes.
	lanes = Lanes(axis, tile.slope, *fades, *bridges) if sum(fades + bridges) < 2 else Lanes(axis, tile.slope)
	peel_bands = {piece.side: piece for piece in peels}
	bands: list[Edge | LongPeel] = []
	for edge in EDGES[axis]:
		if edge in peel_bands:
			bands.append(peel_bands[edge])
			continue
		band = straight_band(layout, pos, edge)
		sloped_plain = tile.slope is not None and (band.ramp or not {band.low, band.high} <= SLOPE_FEATURES)
		if sloped_plain or (band.low and band.high):
			band = Band(band.kind)
		bands.append(Edge(axis, tile.slope, edge, band))
	gantry = [Gantry(tile.flow, part) for part in GANTRY_PARTS] if pos in layout.waypoints else []
	return [lanes, *bands, *gantry]


# The engine draws a span's deck at bridge height, its middle sprites BRIDGE_Z_START lower and their front 12 units across.
DECK_LIFT = 8
MIDDLE_LIFT = 5
MIDDLE_FRONT_SHIFT = 12


@dataclass(frozen=True)
class BridgeType:
	"""A base game road bridge the pictures draw: which of HEAD_SPRITES' pair its heads are, and its middle's rear and
	front sprites by axis."""

	head: int
	middle: tuple[tuple[str, tuple[int, int]], ...]

	def middle_sprites(self, axis: str) -> tuple[int, int]:
		return dict(self.middle)[axis]


BRIDGE_TYPES = {
	"girder": BridgeType(0, (("x", (2555, 2557)), ("y", (2556, 2558)))),
	"wood": BridgeType(1, (("x", (2548, 2550)), ("y", (2547, 2549)))),
}


def span_pieces(layout: Layout) -> dict[Pos, Deck]:
	"""The deck each bridge span draws."""
	return {pos: Deck(span.axis) for pos, span in layout.spans.items()}


def layout_pieces(layout: Layout) -> dict[Piece, Pos]:
	"""Every piece the layout's motorway draws, with the first tile drawing it."""
	found: dict[Piece, Pos] = {}
	for pos in sorted(layout.tiles):
		if draws_pieces(layout, pos):
			for piece in tile_pieces(layout, pos):
				found.setdefault(piece, pos)
	for pos, deck in sorted(span_pieces(layout).items()):
		found.setdefault(deck, pos)
	return found


# Each piece's shape.


def piece_slope(piece: Piece) -> str | None:
	if isinstance(piece, Ramp):
		return piece.direction
	return piece.slope if isinstance(piece, (Lanes, Edge)) else None


def piece_top(piece: Piece) -> int:
	"""Rows a piece's canvas holds above the tile's top corner at normal zoom."""
	return GANTRY_TOP if isinstance(piece, Gantry) else TOP


@cache
def footprint(zoom: int, slope: str | None) -> np.ndarray:
	"""The tile's pixels in a piece canvas at @p zoom: OpenGFX's grass sprite's, scaled up as the game scales it."""
	image, xoffs, yoffs = ogfx_sprites()[GRASS_SPRITES[slope]]
	if xoffs != -31:
		raise SystemExit(f"OpenGFX grass for slope {slope} sits at x {xoffs}, where the canvas assumes -31")
	canvas = np.zeros((CANVAS[1], CANVAS[0]), bool)
	sprite = np.asarray(image) != 0
	canvas[TOP + yoffs:TOP + yoffs + sprite.shape[0], :sprite.shape[1]] = sprite
	return np.repeat(np.repeat(canvas, zoom, 0), zoom, 1)


def ground_under(slope: str | None, u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The ground point x, y and height z on @p slope's plane under piece canvas points (u, v) in normal zoom pixels."""
	a, b, k = PLANES[slope]
	d = (u - 32) / 2
	s = v + 0.5 - TOP
	x = (s + k - (1 - b) * d) / (2 - a - b)
	y = x + d
	return x, y, a * x + b * y + k


@cache
def ground_points(zoom: int, slope: str | None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The ground point x, y and height z under each pixel centre of a piece canvas at @p zoom."""
	height, width = CANVAS[1] * zoom, CANVAS[0] * zoom
	u, v = np.meshgrid((np.arange(width) + 0.5) / zoom, (np.arange(height) + 0.5) / zoom)
	return ground_under(slope, u, v)


def screen(zoom: int, x: float, y: float, z: float) -> tuple[float, float]:
	"""A point's place in a piece canvas at @p zoom, continuous, so pixel i covers [i, i + 1)."""
	return (32 + 2 * (y - x)) * zoom, (x + y - 0.5 - z + TOP) * zoom


def plane_z(slope: str | None, x: float, y: float) -> float:
	a, b, k = PLANES[slope]
	return a * x + b * y + k


@dataclass
class Rail:
	"""A guardrail along ground points, its beam's height scaled by each point's share, posts every POST_SPACING. A rail
	across a dead end says whether it faces the viewer. Any other takes its edge's facing."""

	points: list[tuple[float, float, float]]
	shares: list[float]
	posts: list[tuple[float, float, float]]
	front: bool | None = None


@dataclass
class Shrub:
	x: float
	y: float
	z: float
	radius: float
	height: float


@dataclass
class Paint:
	"""What a piece draws at one zoom, as masks over its canvas, and its rails and shrubs as shapes."""

	region: np.ndarray
	asphalt: np.ndarray
	tone: np.ndarray
	lines: np.ndarray
	rails: list[Rail]
	shrubs: list[Shrub]
	rail_mask: np.ndarray
	shrub_mask: np.ndarray
	shrub_zone: np.ndarray


def hashed(*values: float) -> float:
	"""A fixed value from 0 to 1 for a tuple of numbers, so every zoom and cut places a shrub alike."""
	h = 2166136261
	for value in values:
		h = ((h ^ (round(value * 1000) & 0xFFFFFFFF)) * 16777619) & 0xFFFFFFFF
	return h / 2**32


def rail_shapes(rail: Rail, zoom: int) -> tuple[list[list[tuple[float, float]]], list[list[tuple[float, float]]]]:
	"""A rail's beam segments and posts as canvas polygons at @p zoom."""
	beams = []
	for (p, sp), (q, sq) in zip(zip(rail.points, rail.shares), zip(rail.points[1:], rail.shares[1:])):
		if sp <= 0 and sq <= 0:
			continue
		low_p, high_p = RAIL_BEAM[0] * sp, RAIL_BEAM[1] * sp
		low_q, high_q = RAIL_BEAM[0] * sq, RAIL_BEAM[1] * sq
		beams.append([
			screen(zoom, p[0], p[1], p[2] + high_p), screen(zoom, q[0], q[1], q[2] + high_q),
			screen(zoom, q[0], q[1], q[2] + low_q), screen(zoom, p[0], p[1], p[2] + low_p),
		])
	posts = []
	for x, y, z in rail.posts:
		left, bottom = screen(zoom, x, y, z)
		_, top = screen(zoom, x, y, z + RAIL_BEAM[1])
		half = POST_WIDTH * zoom
		posts.append([(left - half, top), (left + half, top), (left + half, bottom), (left - half, bottom)])
	return beams, posts


def shrub_ellipse(shrub: Shrub, zoom: int) -> tuple[float, float, float, float]:
	cx, cy = screen(zoom, shrub.x, shrub.y, shrub.z + shrub.height / 2)
	rx = 2 * shrub.radius * zoom
	ry = (shrub.radius + shrub.height / 2) * zoom
	return cx - rx, cy - ry, cx + rx, cy + ry


def shape_mask(
	zoom: int, polygons: list[list[tuple[float, float]]], ellipses: list[tuple[float, float, float, float]], canvas: tuple[int, int] = CANVAS,
) -> np.ndarray:
	size = (canvas[0] * zoom * SUPER, canvas[1] * zoom * SUPER)
	mask = Image.new("L", size, 0)
	draw = ImageDraw.Draw(mask)
	for polygon in polygons:
		draw.polygon([(px * SUPER, py * SUPER) for px, py in polygon], fill=255)
	for left, top, right, bottom in ellipses:
		draw.ellipse((left * SUPER, top * SUPER, right * SUPER, bottom * SUPER), fill=255)
	small = mask.resize((canvas[0] * zoom, canvas[1] * zoom), Image.Resampling.BOX)
	return np.asarray(small) >= 96


@dataclass
class Profile:
	"""A band along its length: where its rail stands and asphalt starts, in band units, its lines, shrubs and fade, the
	edge line's inner and outer side, and how far across the band reaches, past BAND only before a bridge."""

	rail: np.ndarray
	rail_on: np.ndarray
	asphalt: np.ndarray
	edge_solid: np.ndarray
	edge_broad: np.ndarray
	taper_line: np.ndarray
	outer_line: np.ndarray
	shrubs: np.ndarray
	tone: np.ndarray
	opening: np.ndarray
	edge_low: np.ndarray
	edge_high: np.ndarray
	reach: np.ndarray


def lanes_closing(t: np.ndarray) -> np.ndarray:
	"""How far the lanes' asphalt has closed toward the deck, at toward-share @p t of a tile meeting a bridge head.

	The band closes to the lanes over the first half and the lanes close to the deck over the second, so a lanes piece
	narrows alike beside either kind of band.
	"""
	return (DECK[0] - LANES[0]) * smooth((t - 0.5) / 0.5)


def band_profile(band: Band, along: np.ndarray) -> Profile:
	"""A straight band's profile at each @p along, in tile units from the band's low end."""
	ones = np.ones_like(along, bool)
	nan = np.full_like(along, np.nan)
	edge_low = np.full_like(along, EDGE_LINE[0])
	edge_high = np.full_like(along, EDGE_LINE[1])
	reach = np.full_like(along, BAND)
	if band.merge:
		opening = (along >= MERGE_OPENING[0]) & (along < MERGE_OPENING[1])
		return Profile(
			nan, ~ones, np.where(opening, -1.0, ASPHALT["S"]), ~ones, ones, nan, ~ones, ~ones, np.zeros_like(along), opening,
			edge_low, edge_high, reach,
		)
	if band.ramp:
		opening = (along >= RAMP_OPENING[0]) & (along < RAMP_OPENING[1])
		return Profile(
			nan, ~ones, np.where(opening, -1.0, RAMP_ASPHALT), ~ones, ones, nan, ~opening, ~ones, np.zeros_like(along), opening,
			edge_low, edge_high, reach,
		)
	toward = {"low": 1 - along / 16, "high": along / 16}
	median = np.full_like(along, 1.0 if band.kind == "M" else 0.0)
	for end, feature in (("low", band.low), ("high", band.high)):
		if feature == "M":
			median = np.maximum(median, smooth((toward[end] - 0.25) / 0.75))
	rail = RAIL["S"] + (RAIL["M"] - RAIL["S"]) * median
	asphalt = ASPHALT["S"] + (ASPHALT["M"] - ASPHALT["S"]) * median
	rail_on = ones.copy()
	edge_solid = ones.copy()
	edge_broad = ~ones
	taper_line = nan.copy()
	shrubs = median > 0.5
	tone = np.zeros_like(along)
	features = (("low", band.low), ("high", band.high))
	# Tapers first, so a road end at the other end fades the taper's asphalt and lines out with the rest.
	for end, feature in features:
		t = toward[end]
		if feature == "taper":
			edge_broad = ones.copy()
			taper_line = TAPER_LINE[0] + (TAPER_LINE[1] - TAPER_LINE[0]) * t
			asphalt = asphalt + (RAMP_ASPHALT - asphalt) * t
			rail_on &= t < 0.85
		if feature == "mtaper":
			edge_broad = ones.copy()
			taper_line = MERGE_TAPER_LINE[0] + (MERGE_TAPER_LINE[1] - MERGE_TAPER_LINE[0]) * t
		if feature == "bridge":
			# The rail keeps its place at the asphalt's edge, then steps inside it to meet the deck's rail.
			asphalt = np.where(t < 0.5, asphalt + (LANES[0] - asphalt) * smooth(t / 0.5), LANES[0] + lanes_closing(t))
			swing = smooth(t)
			rail = asphalt - (ASPHALT["S"] - RAIL["S"]) + (DECK_RAIL + ASPHALT["S"] - RAIL["S"]) * swing
			edge_low = EDGE_LINE[0] + (DECK[0] + DECK_LINE[0] - EDGE_LINE[0]) * swing
			edge_high = EDGE_LINE[1] + (DECK[0] + DECK_LINE[1] - EDGE_LINE[1]) * swing
			reach = np.maximum(reach, edge_high + 0.25)
			shrubs = shrubs & (t < 0.92)
	for end, feature in features:
		t = toward[end]
		if feature == "dead":
			rail_on &= (1 - t) * 16 >= DEAD_RAIL
		if feature == "end":
			fade = smooth((t - 0.3) / 0.7)
			asphalt = asphalt + (ORDINARY[0] - asphalt) * fade
			rail_on &= t < 0.5
			edge_solid &= t < 0.62
			edge_broad &= t < 0.62
			taper_line = np.where(t < 0.62, taper_line, np.nan)
			shrubs &= t < 0.45
			tone = np.maximum(tone, fade)
	return Profile(
		rail, rail_on, asphalt, edge_solid & ~edge_broad, edge_broad, taper_line, ~ones, shrubs, tone, ~ones, edge_low, edge_high, reach,
	)


def dashed(along: np.ndarray, on: tuple[float, float] = DASH_ON, period: float = DASH_PERIOD) -> np.ndarray:
	phase = np.mod(along, period)
	return (phase >= on[0]) & (phase < on[1])


def column_line(where: np.ndarray, d: np.ndarray, middle: np.ndarray | float, half: np.ndarray | float) -> np.ndarray:
	"""A line across @p d at @p middle, @p half wide each side, in @p where: in each column the whole rows nearest its
	width, at least one, centred on it. Sampled at pixel centres, a line under a row thick broke on a slope and one
	over a row swelled and thinned along it. A straight's line is never steeper than 45 degrees on screen."""
	height, width = where.shape
	off = np.where(where, np.abs(d - middle), np.inf)
	nearest = np.argmin(off, axis=0)
	columns = np.arange(width)
	below = np.minimum(nearest + 1, height - 1)
	above = np.maximum(nearest - 1, 0)
	slope = (d[below, columns] - d[above, columns]) / np.maximum(below - above, 1)
	middles = np.broadcast_to(middle, where.shape)[nearest, columns]
	halves = np.broadcast_to(half, where.shape)[nearest, columns]
	safe = np.where(np.abs(slope) > 1e-9, slope, 1.0)
	centre = nearest + (middles - d[nearest, columns]) / safe
	# Half a row rounds up, so float noise in the step never flips a column's width.
	count = np.maximum(1, np.floor(2 * halves / np.abs(safe) + 0.51)).astype(int)
	# Row i's pixel centre lies at index i, so count rows centred on centre start half a row past centre - count / 2.
	first = np.floor(np.nan_to_num(centre) - count / 2 + 1.0).astype(int)
	# A column whose pixel centres already hold the line's width keeps them, so a centre on a row edge never moves it.
	line = where & (d >= middle - half) & (d < middle + half)
	near = np.isfinite(off[nearest, columns]) & (off[nearest, columns] < halves + np.abs(safe) / 2) & (line.sum(0) != count)
	for column in columns[near]:
		line[:, column] = False
		line[max(0, first[column]):max(0, min(height, first[column] + count[column])), column] = True
	return line & where


def column_beam(rail: Rail, zoom: int, shape: tuple[int, ...], heights: tuple[float, float] = RAIL_BEAM) -> np.ndarray:
	"""A rail's beam between @p heights in whole rows per screen column, at least one, from its top and bottom edges
	over the column. A straight's rail is never steeper than 45 degrees on screen. Filled by how much of each pixel it
	covered, a beam less than a pixel tall left gaps and steps on a slope."""
	mask = np.zeros(shape, bool)
	for (p, sp), (q, sq) in zip(zip(rail.points, rail.shares), zip(rail.points[1:], rail.shares[1:])):
		if sp <= 0 and sq <= 0:
			continue
		xp, top_p = screen(zoom, p[0], p[1], p[2] + heights[1] * sp)
		xq, top_q = screen(zoom, q[0], q[1], q[2] + heights[1] * sq)
		bottom_p = screen(zoom, p[0], p[1], p[2] + heights[0] * sp)[1]
		bottom_q = screen(zoom, q[0], q[1], q[2] + heights[0] * sq)[1]
		if xp == xq:
			continue
		left, right = min(xp, xq), max(xp, xq)
		for column in range(max(0, int(np.floor(left))), min(shape[1], int(np.ceil(right)))):
			# The segment's part over this column, so a steep beam's columns meet by an edge, never only a corner.
			ts = np.clip((np.array([column, column + 1.0]) - xp) / (xq - xp), 0, 1)
			top = int(np.floor(min(top_p + (top_q - top_p) * ts) + 0.5))
			bottom = max(top + 1, int(np.floor(max(bottom_p + (bottom_q - bottom_p) * ts) + 0.5)))
			mask[max(0, top):max(0, min(shape[0], bottom)), column] = True
	return mask


def column_posts(rail: Rail, zoom: int, shape: tuple[int, ...]) -> np.ndarray:
	"""A rail's posts, each whole columns wide, at least one, so no post splits into two faint halves."""
	mask = np.zeros(shape, bool)
	width = max(1, round(2 * POST_WIDTH * zoom))
	for x, y, z in rail.posts:
		middle, bottom = screen(zoom, x, y, z)
		top = screen(zoom, x, y, z + RAIL_BEAM[1])[1]
		first = int(np.floor(middle - width / 2 + 0.5))
		rows = slice(max(0, int(np.floor(top + 0.5))), max(0, min(shape[0], int(np.floor(bottom + 0.5)))))
		mask[rows, max(0, first):max(0, min(shape[1], first + width))] = True
	return mask


def straight_frame(axis: str, x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	return (x, y) if axis == "x" else (y, x)


def straight_point(axis: str, slope: str | None, along: float, across: float) -> tuple[float, float, float]:
	x, y = (along, across) if axis == "x" else (across, along)
	return x, y, plane_z(slope, x, y)


def rail_runs(samples: np.ndarray, on: np.ndarray) -> list[np.ndarray]:
	"""The runs of consecutive samples where a rail stands."""
	runs = []
	start = None
	for i, value in enumerate(on):
		if value and start is None:
			start = i
		if not value and start is not None:
			runs.append(samples[start:i])
			start = None
	if start is not None:
		runs.append(samples[start:])
	return [run for run in runs if len(run) > 1]


def make_rail(
	points: list[tuple[float, float, float]], lengths: np.ndarray, tile_ends: tuple[bool, bool], cut_run: bool = False
) -> Rail:
	"""A rail through @p points at @p lengths along it. An end inside the tile ramps its beam down over a unit, a terminal.
	An end on a tile edge runs on into the neighbour's rail at full height. A @p cut_run keeps its posts on the whole
	path's grid from length 0, so the two pieces a seam cuts it into share them."""
	shares = []
	for length in lengths:
		share = 1.0
		if not tile_ends[0]:
			share = min(share, (length - lengths[0]) / 1.0)
		if not tile_ends[1]:
			share = min(share, (lengths[-1] - length) / 1.0)
		shares.append(max(0.0, min(1.0, share)))
	posts = []
	next_post = math.ceil(lengths[0] / POST_SPACING) * POST_SPACING + POST_SPACING / 2
	if cut_run:
		next_post = max(0, math.ceil((lengths[0] - POST_SPACING / 2) / POST_SPACING)) * POST_SPACING + POST_SPACING / 2
	for i in range(len(points) - 1):
		while lengths[i] <= next_post < lengths[i + 1]:
			t = (next_post - lengths[i]) / (lengths[i + 1] - lengths[i])
			p, q = points[i], points[i + 1]
			posts.append(tuple(p[k] + (q[k] - p[k]) * t for k in range(3)))
			next_post += POST_SPACING
	return Rail(points, shares, posts)  # type: ignore[arg-type]


def shrub_field(zoom_key: str, inside: callable, slope: str | None) -> list[Shrub]:  # type: ignore[valid-type]
	"""Shrubs on a fixed jittered grid of the tile wherever @p inside(x, y) holds, the same for every zoom."""
	shrubs = []
	spacing = 1.25
	for i in range(int(16 / spacing) + 1):
		for j in range(int(16 / spacing) + 1):
			jx, jy, jr, jh = (hashed(i, j, n, len(zoom_key)) for n in range(4))
			x = (i + 0.2 + 0.6 * jx) * spacing
			y = (j + 0.2 + 0.6 * jy) * spacing
			if not (0.3 < x < 15.7 and 0.3 < y < 15.7) or not inside(x, y):
				continue
			if hashed(i, j, 7) < 0.25:
				continue
			shrubs.append(Shrub(x, y, plane_z(slope, x, y), 0.45 + 0.3 * jr, 1.1 + 0.8 * jh))
	return shrubs


@cache
def paint(piece: Piece, zoom: int) -> Paint:
	"""A piece's shape at @p zoom over its canvas, in tile units: the guide's sketch and the cut's masks alike. An edge's
	rails and lines are those its cut draws."""
	assert not isinstance(piece, Gantry), "a gantry's shape is gantry_shape's"
	slope = piece_slope(piece)
	x, y, _ = ground_points(zoom, slope)
	tile = footprint(zoom, slope)
	empty = np.zeros_like(tile)
	rails: list[Rail] = []
	shrubs: list[Shrub] = []
	if isinstance(piece, (Ramp, Deck)):
		return deck_paint(piece, zoom)
	if isinstance(piece, LongPeel):
		return long_peel_paint(piece, zoom)
	if isinstance(piece, Lanes):
		along, across = straight_frame(piece.axis, x, y)
		u = along / 16
		fade = np.zeros_like(along)
		if piece.fade_low:
			fade = np.maximum(fade, smooth((1 - u - 0.3) / 0.7))
		if piece.fade_high:
			fade = np.maximum(fade, smooth((u - 0.3) / 0.7))
		low = LANES[0] + (ORDINARY[0] - LANES[0]) * fade
		high = LANES[1] + (ORDINARY[1] - LANES[1]) * fade
		for on, t in ((piece.bridge_low, 1 - u), (piece.bridge_high, u)):
			if on:
				low = np.maximum(low, LANES[0] + lanes_closing(t))
				high = np.minimum(high, LANES[1] - lanes_closing(t))
		region = tile & (across >= LANES[0]) & (across < LANES[1])
		asphalt = region & (across >= low) & (across < high)
		dash_zone = dashed(along)
		dead_ends = dead_end_distances(piece.axis, (piece.dead_low, piece.dead_high), along)
		for end, from_end in dead_ends:
			asphalt &= from_end >= dead_asphalt(end)
			dash_zone &= from_end >= DEAD_DASH_CLEAR
		lane_middle, lane_half = (LANE_LINE[0] + LANE_LINE[1]) / 2, (LANE_LINE[1] - LANE_LINE[0]) / 2
		lines = column_line(asphalt & dash_zone, across, lane_middle, lane_half)
		for _, from_end in dead_ends:
			lines |= column_line(asphalt, from_end, DEAD_LINE, EDGE_LINE_HALF)
		return Paint(region, asphalt, fade, lines, [], [], empty, empty, empty)
	if isinstance(piece, Edge):
		axis = piece.axis
		along, across = straight_frame(axis, x, y)
		low_edge = piece.edge == EDGES[axis][0]
		d = across if low_edge else 16 - across
		profile = band_profile(piece.band, np.clip(along, 0, 16))
		ground = tile & (d < profile.reach)
		in_opening = profile.opening
		asphalt = ground & ((d >= profile.asphalt) | in_opening)
		edge_middle = (profile.edge_low + profile.edge_high) / 2
		kinds = (
			(profile.edge_solid, edge_middle, (profile.edge_high - profile.edge_low) / 2),
			(profile.edge_broad & dashed(along), (BROAD_LINE[0] + BROAD_LINE[1]) / 2, (BROAD_LINE[1] - BROAD_LINE[0]) / 2),
			(np.ones_like(tile), profile.taper_line, THIN / 2),
			(profile.outer_line, OUTER_LINE, THIN / 2),
		)
		# A line on the band's inner side takes its nearest row in the lanes piece where that row lies past the band.
		line_zone = tile & (d < profile.reach + 1) & ((d >= profile.asphalt) | in_opening)
		dead_ends = dead_end_distances(axis, (piece.band.low == "dead", piece.band.high == "dead"), along)
		for end, from_end in dead_ends:
			asphalt &= from_end >= dead_asphalt(end)
			# Each side line ends on the turned line.
			line_zone &= from_end >= DEAD_LINE - EDGE_LINE_HALF
		lines = np.zeros_like(tile)
		for on, middle, half in kinds:
			lines |= column_line(line_zone & on, d, middle, half)
		for _, from_end in dead_ends:
			lines |= column_line(ground & (d >= EDGE_LINE[0]), from_end, DEAD_LINE, EDGE_LINE_HALF)
		asphalt |= lines
		ground |= lines
		tone = profile.tone
		if piece.band.ramp and not piece.band.merge:
			tone = np.where(in_opening, smooth((BAND - 0.5 - d) / (BAND - 0.5)), tone)
		samples = np.linspace(0, 16, 65)
		sample_profile = band_profile(piece.band, samples)
		for run in rail_runs(np.arange(len(samples)), sample_profile.rail_on):
			points = []
			for i in run:
				d_rail = sample_profile.rail[i]
				across_rail = d_rail if low_edge else 16 - d_rail
				points.append(straight_point(axis, slope, samples[i], across_rail))
			lengths = samples[run]
			dead = (piece.band.low == "dead", piece.band.high == "dead")
			rail = make_rail(points, lengths, (lengths[0] <= 0 or dead[0], lengths[-1] >= 16 or dead[1]), cut_run=any(dead))
			# A dead end's corner post stands for the side rail's post beside it.
			corners = [corner for corner, on in zip((0.0, 16.0), dead) if on]
			along_of = 0 if axis == "x" else 1
			rail.posts = [post for post in rail.posts if all(abs(post[along_of] - corner) > POST_SPACING for corner in corners)]
			rails.append(rail)
		rails += band_end_rails(piece, low_edge)
		rails += dead_end_rails(piece, low_edge)

		def shrub_here(sx: float, sy: float) -> bool:
			s_along, s_across = (sx, sy) if axis == "x" else (sy, sx)
			s_d = s_across if low_edge else 16 - s_across
			p = band_profile(piece.band, np.array([s_along]))
			return bool(p.shrubs[0]) and s_d < p.rail[0] - 0.55

		zone = empty
		if (piece.band.kind == "M" or "M" in (piece.band.low, piece.band.high)) and not piece.band.ramp:
			# A dead end is cut from its plain band's art, so it takes that band's shrubs.
			shrubs = shrub_field(without_dead_end(piece).name(), shrub_here, slope)
			zone = ground & ~asphalt & profile.shrubs & (d < profile.rail - 0.35)
		region_ground = ground
	else:
		arms = piece.arms
		# The inner corner, where the two road edges meet: one fixes x, the other y.
		x_edge, y_edge = sorted(arms, key=lambda arm: EDGE_AT[arm][0])
		cx, cy = EDGE_AT[x_edge][1], EDGE_AT[y_edge][1]
		qa = edge_vector(arms[0], cx, cy)
		qb = edge_vector(arms[1], cx, cy)
		qx, qy = x - cx, y - cy
		r = np.hypot(qx, qy)
		u = np.arctan2(qx * qb[0] + qy * qb[1], qx * qa[0] + qy * qa[1]) / (math.pi / 2)
		u = np.clip(u, 0, 1)
		if isinstance(piece, BendLanes):
			region = tile & (r >= LANES[0]) & (r < LANES[1])
			arc_length = 8 * (math.pi / 2)
			third = arc_length / 3
			phase = np.mod(u * arc_length, third) / third
			lines = region & (r >= LANE_LINE[0]) & (r < LANE_LINE[1]) & (phase >= 0.26) & (phase < 0.74)
			return Paint(region, region.copy(), np.zeros_like(r), lines, [], [], empty, empty, empty)
		if isinstance(piece, Arc):
			weight_a, weight_b = (1.0 if end == "M" else 0.0 for end in piece.ends)

			def median_weight(t: np.ndarray | float) -> np.ndarray:
				blend = smooth((np.asarray(t) - 0.3) / 0.4)
				return weight_a + (weight_b - weight_a) * blend

			d = 16 - r
			median = median_weight(u)
			rail_d = RAIL["S"] + (RAIL["M"] - RAIL["S"]) * median
			asphalt_d = ASPHALT["S"] + (ASPHALT["M"] - ASPHALT["S"]) * median
			ground = tile & (r >= LANES[1])
			asphalt = ground & (d >= asphalt_d)
			lines = asphalt & (d >= EDGE_LINE[0]) & (d < EDGE_LINE[1])
			samples = np.linspace(0, 1, 49)
			radii = 16 - (RAIL["S"] + (RAIL["M"] - RAIL["S"]) * median_weight(samples))
			points = [arc_point(qa, qb, cx, cy, rad, t) for rad, t in zip(radii, samples)]
			lengths = path_lengths(points)
			rails.append(make_rail(points, lengths, (True, True)))
			zone = ground & ~asphalt & (median > 0.5) & (d < rail_d - 0.35)
			if "M" in piece.ends:

				def shrub_here(sx: float, sy: float) -> bool:
					sr = math.hypot(sx - cx, sy - cy)
					st = math.atan2((sx - cx) * qb[0] + (sy - cy) * qb[1], (sx - cx) * qa[0] + (sy - cy) * qa[1]) / (math.pi / 2)
					w = float(median_weight(min(max(st, 0.0), 1.0)))
					return w > 0.5 and 16 - sr < RAIL["S"] + (RAIL["M"] - RAIL["S"]) * w - 0.55

				shrubs = shrub_field(piece.name(), shrub_here, None)
		else:
			kind = piece.kind
			d = r
			ground = tile & (r < LANES[0])
			asphalt = ground & (d >= ASPHALT[kind])
			lines = asphalt & (d >= EDGE_LINE[0]) & (d < EDGE_LINE[1])
			samples = np.linspace(0, 1, 13)
			points = [arc_point(qa, qb, cx, cy, RAIL[kind], t) for t in samples]
			lengths = path_lengths(points)
			rails.append(make_rail(points, lengths, (True, True)))
			zone = ground & (r < RAIL["M"] - 0.35) if kind == "M" else empty
			if kind == "M":
				shrubs = shrub_field(piece.name(), lambda sx, sy: math.hypot(sx - cx, sy - cy) < RAIL["M"] - 0.5, None)
		tone = np.zeros_like(r)
		region_ground = ground
	if isinstance(piece, Edge):
		# The cut draws an edge's rails by whole rows per column, so asphalt and lines give way to exactly those pixels.
		rail_mask = np.zeros_like(tile)
		for rail in rails:
			rail_mask |= column_beam(rail, zoom, tile.shape) | column_posts(rail, zoom, tile.shape)
		if zoom == 1:
			# At 1x the beam in front of a one-pixel edge line covers every other pixel of it. Move each covered pixel
			# one row up, even onto the lanes sprite's area, so the line runs unbroken above the beam (U2 B).
			lifted = np.roll(lines & rail_mask, -1, 0)
			lifted[-1] = False
			lifted &= (asphalt | (tile & ~ground)) & ~rail_mask
			lines = lines | lifted
			asphalt = asphalt | lifted
			region_ground = region_ground | lifted
	else:
		polygons = []
		for rail in rails:
			beams, posts = rail_shapes(rail, zoom)
			polygons += beams + posts
		rail_mask = shape_mask(zoom, polygons, [])
	shrub_mask = shape_mask(zoom, [], [shrub_ellipse(s, zoom) for s in shrubs]) & ~rail_mask
	region = region_ground | rail_mask | shrub_mask
	return Paint(region | zone, asphalt & ~rail_mask, tone, lines & ~rail_mask, rails, shrubs, rail_mask, shrub_mask, zone & ~rail_mask)


def band_end_rails(piece: Edge, low_edge: bool) -> list[Rail]:
	"""A band's short rails at its ends: a median's closing rail across to the other side's before a bridge, and a
	merge's corner stubs turning into the joining side's rails."""
	band = piece.band
	paths: list[list[tuple[float, float]]] = []
	if band.merge:
		stub = RAIL["S"]
		paths += [[(0.0, stub), (stub, stub), (stub, 0.0)], [(16.0, stub), (16 - stub, stub), (16 - stub, 0.0)]]
	for at, feature in ((CLOSING_INSET, band.low), (16 - CLOSING_INSET, band.high)):
		if feature == "bridge" and band.kind == "M":
			rail_at = float(band_profile(band, np.array([at])).rail[0])
			paths.append([(at, d) for d in np.linspace(0.0, rail_at, 9)])
	rails = []
	for path in paths:
		points = [straight_point(piece.axis, piece.slope, along, d if low_edge else 16 - d) for along, d in path]
		rails.append(make_rail(points, path_lengths(points), (True, True)))
	return rails


EDGE_LINE_MIDDLE = (EDGE_LINE[0] + EDGE_LINE[1]) / 2
EDGE_LINE_HALF = (EDGE_LINE[1] - EDGE_LINE[0]) / 2


def dead_end_distances(axis: str, dead: tuple[bool, bool], along: np.ndarray) -> list[tuple[str, np.ndarray]]:
	"""Each dead end of a straight piece along @p axis: the end and every point's distance in from it."""
	distances = zip(ENDS[axis], dead, (along, 16 - along))
	return [(end, from_end) for end, on, from_end in distances if on]


def dead_asphalt(end: str) -> float:
	"""How far in from a dead end at @p end the asphalt stops: inside the end rail's foot as a piece's cap has it (X17),
	further where the end faces the viewer, so its beam stands over the tile's ground."""
	return DEAD_RAIL + float(ms.inset(1.0 if end in ("se", "sw") else 0.0))


def without_dead_end(piece: Lanes | Edge) -> Lanes | Edge:
	"""The piece a dead end's piece is cut from, the other end's feature kept, or @p piece itself when it has no dead end."""
	if isinstance(piece, Lanes):
		return replace(piece, dead_low=False, dead_high=False)
	low, high = (None if feature == "dead" else feature for feature in (piece.band.low, piece.band.high))
	return replace(piece, band=replace(piece.band, low=low, high=high))


# Every end feature of a flat band except a dead end, in the order of the engine's MotorwayEndFeature. A dead end's band
# comes with each of them at its other end.
BAND_FEATURES = ("M", "taper", "mtaper", "bridge", "end")


def dead_end_lanes(axis: str) -> list[Lanes]:
	"""An axis' flat lanes with a dead end (K14), in motorway.grf's order: dead at the low end, the high end and both,
	then a fade to road and a bridge's narrowing at the low end with the dead end at the high one, then the two mirrored."""
	return [
		Lanes(axis, dead_low=True),
		Lanes(axis, dead_high=True),
		Lanes(axis, dead_low=True, dead_high=True),
		Lanes(axis, fade_low=True, dead_high=True),
		Lanes(axis, bridge_low=True, dead_high=True),
		Lanes(axis, dead_low=True, fade_high=True),
		Lanes(axis, dead_low=True, bridge_high=True),
	]


def dead_end_bands(kind: str) -> list[Band]:
	"""A kind's flat bands with a dead end (K14), in motorway.grf's order: dead at the low end, the high end and both,
	then each of BAND_FEATURES at the low end with the dead end at the high one, then each mirrored."""
	bands = [Band(kind, low="dead"), Band(kind, high="dead"), Band(kind, low="dead", high="dead")]
	bands += [Band(kind, low=feature, high="dead") for feature in BAND_FEATURES]
	bands += [Band(kind, low="dead", high=feature) for feature in BAND_FEATURES]
	return bands


def dead_end_pieces() -> list[Lanes | Edge]:
	"""Every piece of a flat straight's dead end: per axis the lanes and each edge's median and shoulder."""
	pieces: list[Lanes | Edge] = []
	for axis in ("x", "y"):
		pieces += dead_end_lanes(axis)
		pieces += [Edge(axis, None, edge, band) for edge in EDGES[axis] for kind in ("M", "S") for band in dead_end_bands(kind)]
	return pieces


def dead_end_rails(piece: Edge, low_edge: bool) -> list[Rail]:
	"""A band's half of the rail across each dead end, from its own rail to the carriageway's middle, where the other
	edge's half meets it. Its posts stand on the tile's own grid, so the halves' posts space evenly whatever the two
	bands' kinds, after one at the corner where it meets the side rail."""
	rails = []
	features = zip(ENDS[piece.axis], (piece.band.low, piece.band.high), (DEAD_RAIL, 16 - DEAD_RAIL))
	for end, feature, at in features:
		if feature != "dead":
			continue
		rail_at = float(band_profile(piece.band, np.array([at])).rail[0])
		grid = [d for d in np.arange(POST_SPACING / 2, 8.0, POST_SPACING) if d > rail_at + POST_SPACING / 2]
		points = [straight_point(piece.axis, piece.slope, at, d if low_edge else 16 - d) for d in np.linspace(rail_at, 8.0, 9)]
		posts = [straight_point(piece.axis, piece.slope, at, d if low_edge else 16 - d) for d in [rail_at, *grid]]
		rails.append(Rail(points, [1.0] * len(points), posts, front=end in ("se", "sw")))
	return rails


def edge_distance(edge: str, x: np.ndarray | float, y: np.ndarray | float) -> np.ndarray | float:
	coordinate, at = EDGE_AT[edge]
	return abs((x, y)[coordinate] - at)


def toward_edge(edge: str, distance: float) -> float:
	"""The coordinate @p distance in from @p edge, on the axis that edge fixes."""
	_, at = EDGE_AT[edge]
	return at + distance if at == 0 else at - distance


# A long peel draws in one frame across all its tiles: s along the slip from the join tile's far end, w across from the
# carriageway's median edge, with the slip's row beyond PEEL_SEAM. Its last tile fades the slip to road or widens it to a
# carriageway.
RAIL_INSET = ASPHALT["S"] - RAIL["S"]
SHOULDER_RAIL = PEEL_SEAM - RAIL["S"]
LANE_EDGE = (PEEL_SEAM - EDGE_LINE[1], PEEL_SEAM - EDGE_LINE[0])
LANE_BROAD = (PEEL_SEAM - BROAD_LINE[1], PEEL_SEAM - BROAD_LINE[0])
SLIP_RAILS = (PEEL_SEAM + ORDINARY[0] - RAIL_INSET, PEEL_SEAM + ORDINARY[1] + RAIL_INSET)
SIDE_RAILS = (PEEL_SEAM + RAIL["S"], 2 * PEEL_SEAM - RAIL["S"])
SLIP_LINES = (SLIP_RAILS[0] + RAIL_INSET + OUTER_LINE, SLIP_RAILS[1] - RAIL_INSET - OUTER_LINE)
SIDE_LINES = (PEEL_SEAM + EDGE_LINE_MIDDLE, 2 * PEEL_SEAM - EDGE_LINE_MIDDLE)
SLIP_MIDDLE = PEEL_SEAM + (LANE_LINE[0] + LANE_LINE[1]) / 2
# The slip's outer rail swings out of the shoulder's in one smooth S over the first three tiles. A car drawn drifting
# across them stays inside it, since stock cars turn within the first tile.
TAPER_LENGTH = 48.0
# The painted gore's hatched wedge runs from the second tile's middle into the third, its rail nose's tip just past it.
GORE_WEDGE = (24.0, 40.0)
GORE_BASE = 0.5
GORE_NOSE = 40.75
HATCH_PERIOD = 2.5
HATCH_WIDTH = 0.7
# The gore's rails stand at their places from the last tile on, which fades the slip or widens it.
LAST_TILE = 48.0
LONG_PEEL_TILES = int(LAST_TILE // 16) + 1
# A road slip's rails and lines end on its last tile where a road end's do (band_profile's "end").
ROAD_RAIL_END = LAST_TILE + 0.5 * 16
ROAD_LINES_END = LAST_TILE + 0.62 * 16


def long_peel_frame(piece: LongPeel, x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	s = 16.0 * piece.step + 16 - edge_distance(piece.out, x, y)
	if piece.slip:
		return s, PEEL_SEAM + edge_distance(REVERSE[piece.side], x, y)
	return s, PEEL_SEAM - edge_distance(piece.side, x, y)


def long_peel_point(piece: LongPeel, s: float, w: float) -> tuple[float, float, float]:
	"""The ground point at long peel frame (@p s, @p w) on @p piece's tile."""
	point = [0.0, 0.0]
	point[EDGE_AT[piece.out][0]] = toward_edge(piece.out, 16 * (piece.step + 1) - s)
	if piece.slip:
		point[EDGE_AT[piece.side][0]] = toward_edge(REVERSE[piece.side], w - PEEL_SEAM)
	else:
		point[EDGE_AT[piece.side][0]] = toward_edge(piece.side, PEEL_SEAM - w)
	return point[0], point[1], 0.0


def widening(merge: bool, s: np.ndarray) -> np.ndarray:
	"""How far a motorway slip widens to a carriageway at @p s, over the last tile, as the parting's sides swing."""
	if not merge:
		return np.zeros_like(s)
	return smooth(np.clip((s - LAST_TILE) / 16, 0, 1))


def slip_rails(merge: bool, s: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
	"""The slip's inner and outer rail across the frame at @p s, past its gore and taper."""
	t = widening(merge, s)
	return SLIP_RAILS[0] + (SIDE_RAILS[0] - SLIP_RAILS[0]) * t, SLIP_RAILS[1] + (SIDE_RAILS[1] - SLIP_RAILS[1]) * t


def slip_lines(merge: bool, s: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
	"""The slip's inner and outer edge line's middle and their width at @p s, past its gore and taper."""
	t = widening(merge, s)
	inner = SLIP_LINES[0] + (SIDE_LINES[0] - SLIP_LINES[0]) * t
	outer = SLIP_LINES[1] + (SIDE_LINES[1] - SLIP_LINES[1]) * t
	return inner, outer, THIN + (EDGE_LINE[1] - EDGE_LINE[0] - THIN) * t


def gore_nose() -> tuple[float, float, float]:
	"""The gore's rail nose: its round cap's centre and radius."""
	radius = (SLIP_RAILS[0] - SHOULDER_RAIL) / 2
	return GORE_NOSE + radius, SHOULDER_RAIL + radius, radius


def taper_distance(merge: bool, s: np.ndarray, w: np.ndarray) -> np.ndarray:
	"""How far a frame point lies inside the slip's outer rail, toward the road, across the taper's S as it swings out
	of the shoulder's rail, then along the slip's outer rail."""
	_, outer = slip_rails(merge, s)
	t = np.clip(s / TAPER_LENGTH, 0.0, 1.0)
	rise = SLIP_RAILS[1] - SHOULDER_RAIL
	swing = SHOULDER_RAIL + rise * smooth(t)
	slope = rise * 6 * t * (1 - t) / TAPER_LENGTH
	return np.where(s >= TAPER_LENGTH, outer - w, (swing - w) / np.sqrt(1 + slope * slope))


def gore_grass(merge: bool, s: np.ndarray, w: np.ndarray) -> np.ndarray:
	"""The grass between the carriageway's rail and the slip's inner rail, from the gore's nose on."""
	inner, _ = slip_rails(merge, s)
	between = (w > SHOULDER_RAIL - RAIL_INSET) & (w < inner + RAIL_INSET)
	centre_s, centre_w, radius = gore_nose()
	return (between & (s >= centre_s)) | (np.hypot(s - centre_s, w - centre_w) < radius + RAIL_INSET)


def within(w: np.ndarray, middle: np.ndarray | float, width: np.ndarray | float) -> np.ndarray:
	return np.abs(w - middle) < np.asarray(width) / 2


def long_peel_lines(piece: LongPeel, s: np.ndarray, w: np.ndarray, along: np.ndarray) -> np.ndarray:
	"""The paint over a long peel tile: the lane's edge line, broad and dashed where the slip is joined, the slip's
	edge lines, the gore's hatched wedge, and a motorway slip's lane line as it widens. A road slip is one-way, so it
	fades to road with no centre line."""
	lane_edge = (s >= GORE_WEDGE[0]) & (w >= LANE_EDGE[0]) & (w < LANE_EDGE[1])
	lane_broad = (s < GORE_WEDGE[0]) & (w >= LANE_BROAD[0]) & (w < LANE_BROAD[1]) & dashed(along)
	inner, outer, width = slip_lines(piece.merge, s)
	taper = taper_distance(piece.merge, s, w)
	outer_line = np.where(s < TAPER_LENGTH, within(taper, RAIL_INSET + OUTER_LINE, THIN) & (w >= PEEL_SEAM), within(w, outer, width))
	lane_middle = (LANE_EDGE[0] + LANE_EDGE[1]) / 2
	wedge = lane_middle + (SLIP_LINES[0] - lane_middle) * smooth((s - GORE_WEDGE[0]) / (GORE_WEDGE[1] - GORE_WEDGE[0]))
	inner = np.where(s < GORE_WEDGE[1], wedge, inner)
	inner_line = within(w, inner, width) & (s >= GORE_WEDGE[0])
	in_wedge = (s >= GORE_WEDGE[0]) & (s < GORE_WEDGE[1]) & (w >= LANE_EDGE[1]) & (w < inner)
	base = in_wedge & (s >= GORE_WEDGE[1] - GORE_BASE)
	hatch = in_wedge & (np.mod(s + w, HATCH_PERIOD) < HATCH_WIDTH)
	edges = outer_line | inner_line
	if not piece.merge:
		return lane_edge | lane_broad | base | hatch | (edges & (s < ROAD_LINES_END))
	centre = (s >= LAST_TILE + 0.5 * 16) & within(w, SLIP_MIDDLE, LANE_LINE[1] - LANE_LINE[0]) & dashed(along)
	return lane_edge | lane_broad | base | hatch | edges | centre


def densified(points: list[tuple[float, float]], spacing: float = 0.25) -> list[tuple[float, float]]:
	"""@p points with points added along each segment, at most @p spacing apart."""
	out = [points[0]]
	for p, q in pairwise(points):
		count = max(1, math.ceil(math.dist(p, q) / spacing))
		out += [(p[0] + (q[0] - p[0]) * i / count, p[1] + (q[1] - p[1]) * i / count) for i in range(1, count + 1)]
	return out


def long_peel_rail_paths(piece: LongPeel) -> list[tuple[list[tuple[float, float]], tuple[bool, bool], str]]:
	"""A long peel's rails across all its tiles in its frame, with whether each end runs on into a neighbour's rail and
	the edge of its own roadway it stands on, which sets its colour as Gemini lit each edge's rail.

	The outer rail swings out of the shoulder's from the join tile's far end. The carriageway's rail comes back from the
	last tile round the gore's nose into the slip's inner rail. A road slip's rails end as a road end's do.
	"""
	end = LONG_PEEL_TILES * 16.0 if piece.merge else ROAD_RAIL_END
	tail = np.linspace(LAST_TILE, end, 33)
	inner_tail, outer_tail = slip_rails(piece.merge, tail)
	swing_s = np.linspace(0.0, TAPER_LENGTH, 49)
	swing = SHOULDER_RAIL + (SLIP_RAILS[1] - SHOULDER_RAIL) * smooth(swing_s / TAPER_LENGTH)
	outer = [(float(s), float(w)) for s, w in zip(swing_s, swing)] + [(float(s), float(w)) for s, w in zip(tail[1:], outer_tail[1:])]
	centre_s, centre_w, radius = gore_nose()
	cap = [(centre_s - radius * math.sin(a), centre_w - radius * math.cos(a)) for a in np.linspace(0, math.pi, 25)]
	carriageway = [(LAST_TILE, SHOULDER_RAIL)] + cap[:13]
	slip = cap[12:] + [(LAST_TILE, SLIP_RAILS[0])] + [(float(s), float(w)) for s, w in zip(tail[1:], inner_tail[1:])]
	return [
		(densified(outer), (True, piece.merge), piece.side),
		(densified(carriageway), (True, True), piece.side),
		(densified(slip), (True, piece.merge), REVERSE[piece.side]),
	]


def clipped_runs(
	path: list[tuple[float, float]], ends: tuple[bool, bool], inside: Callable[[tuple[float, float]], bool]
) -> list[tuple[list[tuple[float, float]], np.ndarray, tuple[bool, bool]]]:
	"""The runs of a frame path inside one tile, cut where they leave it, with their lengths along the whole path and
	whether each end keeps full height, as a cut does or a path end that runs on."""
	lengths = path_lengths([(s, w, 0.0) for s, w in path])

	def crossing(a: int, b: int) -> tuple[tuple[float, float], float]:
		low, high = 0.0, 1.0
		for _ in range(24):
			middle = (low + high) / 2
			point = (path[a][0] + (path[b][0] - path[a][0]) * middle, path[a][1] + (path[b][1] - path[a][1]) * middle)
			if inside(point) == inside(path[a]):
				low = middle
			else:
				high = middle
		f = (low + high) / 2
		point = (path[a][0] + (path[b][0] - path[a][0]) * f, path[a][1] + (path[b][1] - path[a][1]) * f)
		return point, float(lengths[a] + (lengths[b] - lengths[a]) * f)

	runs = []
	flags = [inside(point) for point in path]
	i = 0
	while i < len(path):
		if not flags[i]:
			i += 1
			continue
		j = i
		while j + 1 < len(path) and flags[j + 1]:
			j += 1
		points = list(path[i:j + 1])
		run_lengths = [float(length) for length in lengths[i:j + 1]]
		if i > 0:
			point, length = crossing(i - 1, i)
			points.insert(0, point)
			run_lengths.insert(0, length)
		if j < len(path) - 1:
			point, length = crossing(j, j + 1)
			points.append(point)
			run_lengths.append(length)
		if len(points) > 1:
			runs.append((points, np.array(run_lengths), (i > 0 or ends[0], j < len(path) - 1 or ends[1])))
		i = j + 1
	return runs


@cache
def long_peel_rails(piece: LongPeel) -> list[tuple[Rail, str]]:
	"""The runs of a long peel's rails on @p piece's tile, each with the edge of its roadway it stands on."""
	s0 = 16.0 * piece.step

	def inside(point: tuple[float, float]) -> bool:
		mine = point[1] >= PEEL_SEAM if piece.slip else point[1] <= PEEL_SEAM
		return s0 <= point[0] <= s0 + 16 and mine

	rails = []
	for path, ends, edge in long_peel_rail_paths(piece):
		for run, lengths, run_ends in clipped_runs(path, ends, inside):
			points = [long_peel_point(piece, ps, pw) for ps, pw in run]
			rails.append((make_rail(points, lengths, run_ends, cut_run=True), edge))
	return rails


def long_peel_paint(piece: LongPeel, zoom: int) -> Paint:
	"""A long peel tile's shape: the carriageway's outer band beside the slip, or the slip's row."""
	x, y, _ = ground_points(zoom, None)
	tile = footprint(zoom, None)
	empty = np.zeros_like(tile)
	s, w = long_peel_frame(piece, x, y)
	along = (x, y)[EDGE_AT[piece.out][0]]
	ground = tile.copy() if piece.slip else tile & (w > PEEL_SEAM - BAND)
	asphalt = ground & (taper_distance(piece.merge, s, w) >= RAIL_INSET) & ~gore_grass(piece.merge, s, w)
	lines = asphalt & long_peel_lines(piece, s, w, along)
	fade = np.zeros_like(s) if piece.merge else smooth((np.clip((s - LAST_TILE) / 16, 0, 1) - 0.3) / 0.7)
	tone = np.where(w >= PEEL_SEAM, fade, 0.0)
	rails = [rail for rail, _ in long_peel_rails(piece)]
	polygons = []
	for rail in rails:
		beams, posts = rail_shapes(rail, zoom)
		polygons += beams + posts
	rail_mask = shape_mask(zoom, polygons, [])
	return Paint(ground | rail_mask, asphalt & ~rail_mask, tone, lines & ~rail_mask, rails, [], rail_mask, empty, empty)


@cache
def head_railing(direction: str, zoom: int) -> np.ndarray:
	"""The pixels of a ramp piece's canvas at @p zoom where any OpenGFX head ramp's front railing stands, since the
	engine draws the road type's deck after the bridge's head."""
	palette = np.array(palette_rgb())
	x, y, _ = ground_points(1, direction)
	_, across = straight_frame(AXIS[direction], x, y)
	railing = np.zeros((CANVAS[1], CANVAS[0]), bool)
	for number in HEAD_SPRITES[direction]:
		image, xoffs, yoffs = ogfx_sprites()[number]
		sprite = np.asarray(image)
		canvas = np.zeros(railing.shape, np.uint8)
		canvas[TOP + yoffs:TOP + yoffs + sprite.shape[0], 31 + xoffs:31 + xoffs + sprite.shape[1]] = sprite
		colours = palette[canvas]
		coloured = colours.max(-1) - colours.min(-1) > 20
		railing |= (canvas != 0) & coloured & (across > 8)
	return np.repeat(np.repeat(railing, zoom, 0), zoom, 1)


def deck_paint(piece: Ramp | Deck, zoom: int) -> Paint:
	"""A bridge deck between the bridge's railings: the motorway's asphalt, edge lines, lane dashes and a rail along each
	edge, a head's kept off its front railing."""
	slope = piece_slope(piece)
	axis = AXIS[piece.direction] if isinstance(piece, Ramp) else piece.axis
	x, y, _ = ground_points(zoom, slope)
	tile = footprint(zoom, slope)
	along, across = straight_frame(axis, x, y)
	deck = tile & (across >= DECK[0]) & (across < DECK[1])
	near_line = (across >= DECK[0] + DECK_LINE[0]) & (across < DECK[0] + DECK_LINE[1])
	far_line = (across >= DECK[1] - DECK_LINE[1]) & (across < DECK[1] - DECK_LINE[0])
	lane_line = (across >= LANE_LINE[0]) & (across < LANE_LINE[1]) & dashed(along)
	samples = np.linspace(0, 16, 65)
	rails = []
	for rail_across in (DECK[0] + DECK_RAIL, DECK[1] - DECK_RAIL):
		points = [straight_point(axis, slope, along_at, rail_across) for along_at in samples]
		rails.append(make_rail(points, samples, (True, True)))
	polygons = []
	for rail in rails:
		beams, posts = rail_shapes(rail, zoom)
		polygons += beams + posts
	railing = head_railing(piece.direction, zoom) if isinstance(piece, Ramp) else np.zeros_like(tile)
	rail_mask = shape_mask(zoom, polygons, []) & ~railing
	asphalt = deck & ~rail_mask & ~railing
	lines = asphalt & (near_line | far_line | lane_line)
	empty = np.zeros_like(tile)
	return Paint((deck | rail_mask) & ~railing, asphalt, np.zeros(tile.shape), lines, rails, [], rail_mask, empty, empty)


@dataclass
class GantryShape:
	"""A gantry part's polygons at one zoom over its taller canvas, each with what it is: steel, a sign's blue face, a
	sign's grey back or a white arrow, and its mask with the parts in front of it taken out."""

	polygons: list[tuple[str, list[tuple[float, float]]]]
	mask: np.ndarray


def gantry_screen(zoom: int, x: float, y: float, z: float) -> tuple[float, float]:
	sx, sy = screen(zoom, x, y, z)
	return sx, sy + (GANTRY_TOP - TOP) * zoom


def hull(points: list[tuple[float, float]]) -> list[tuple[float, float]]:
	"""The convex hull of @p points, counter-clockwise."""
	ordered = sorted(set(points))

	def turn(o: tuple[float, float], a: tuple[float, float], b: tuple[float, float]) -> float:
		return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

	lower: list[tuple[float, float]] = []
	upper: list[tuple[float, float]] = []
	for point in ordered:
		while len(lower) >= 2 and turn(lower[-2], lower[-1], point) <= 0:
			lower.pop()
		lower.append(point)
	for point in reversed(ordered):
		while len(upper) >= 2 and turn(upper[-2], upper[-1], point) <= 0:
			upper.pop()
		upper.append(point)
	return lower[:-1] + upper[:-1]


def gantry_box(zoom: int, axis: str, along: tuple[float, float], across: tuple[float, float], z: tuple[float, float]) -> list[tuple[float, float]]:
	"""The screen outline of an upright box of a gantry, a post or the beam.

	Args:
		zoom: The zoom to draw at.
		axis: The carriageway's axis.
		along: The box's extent along the carriageway, in tile units.
		across: Its extent across, in tile units.
		z: Its bottom and top, in pixels above the ground.

	Returns:
		The convex hull of its corners in gantry canvas pixels.
	"""
	corners = []
	for a in along:
		for c in across:
			x, y = (a, c) if axis == "x" else (c, a)
			corners += [gantry_screen(zoom, x, y, h) for h in z]
	return hull(corners)


def sign_faces_front(flow: str) -> bool:
	"""Whether the camera sees a gantry's signs from the front: they face the traffic coming, which comes toward the
	camera when it leaves by the north-east or north-west."""
	return flow in ("ne", "nw")


@cache
def gantry_shape(piece: Gantry, zoom: int) -> GantryShape:
	"""One gantry part at @p zoom: the posts stand on the shoulder and median edges, the beam spans them and two signs
	hang from it, one over each lane, on the side the traffic comes from."""
	axis = AXIS[piece.flow]
	toward = 1.0 if sign_faces_front(piece.flow) else -1.0
	along_post = (GANTRY_ALONG - GANTRY_POST, GANTRY_ALONG + GANTRY_POST)
	z_top = (0.0, GANTRY_BEAM[1])
	posts = {
		part: gantry_box(zoom, axis, along_post, (at - GANTRY_POST, at + GANTRY_POST), z_top)
		for part, at in (("back", GANTRY_POSTS[0]), ("front", GANTRY_POSTS[1]))
	}
	beam_along = (GANTRY_ALONG - GANTRY_BEAM_DEPTH / 2, GANTRY_ALONG + GANTRY_BEAM_DEPTH / 2)
	beam = gantry_box(zoom, axis, beam_along, GANTRY_POSTS, GANTRY_BEAM)
	sign_middle = GANTRY_ALONG + toward * (GANTRY_BEAM_DEPTH + GANTRY_SIGN_DEPTH) / 2
	sign_along = (sign_middle - GANTRY_SIGN_DEPTH / 2, sign_middle + GANTRY_SIGN_DEPTH / 2)
	face_along = sign_middle + toward * GANTRY_SIGN_DEPTH / 2
	polygons: dict[str, list[tuple[str, list[tuple[float, float]]]]] = {
		"back": [("steel", posts["back"])],
		"beam": [("steel", beam)],
		"front": [("steel", posts["front"])],
	}
	for low, high in GANTRY_SIGNS:
		sign = gantry_box(zoom, axis, sign_along, (low, high), GANTRY_SIGN_Z)
		polygons["beam"].append(("sign" if toward > 0 else "back_of_sign", sign))
		if toward < 0:
			continue
		middle = (low + high) / 2
		arrow = [(middle - 0.45, 16.6), (middle + 0.45, 16.6), (middle + 0.45, 13.8), (middle + 1.3, 13.8), (middle, 12.0), (middle - 1.3, 13.8), (middle - 0.45, 13.8)]
		points = [gantry_screen(zoom, *((face_along, c) if axis == "x" else (c, face_along)), v) for c, v in arrow]
		polygons["beam"].append(("arrow", points))
	masks = {part: shape_mask(zoom, [polygon for _, polygon in shapes], [], GANTRY_CANVAS) for part, shapes in polygons.items()}
	# The beam stands in front of the back post and the front post in front of the beam.
	masks["beam"] &= ~masks["front"]
	masks["back"] &= ~masks["beam"] & ~masks["front"]
	return GantryShape(polygons[piece.part], masks[piece.part])


def path_lengths(points: list[tuple[float, float, float]]) -> np.ndarray:
	"""The ground distance from a path's first point to each of its points."""
	return np.concatenate([[0.0], np.cumsum([math.dist(p[:2], q[:2]) for p, q in pairwise(points)])])


def edge_vector(edge: str, cx: float, cy: float) -> tuple[float, float]:
	"""The unit vector along @p edge away from the bend's inner corner (cx, cy)."""
	coordinate, _ = EDGE_AT[edge]
	if coordinate == 0:
		return 0.0, 1.0 if cy == 0 else -1.0
	return 1.0 if cx == 0 else -1.0, 0.0


def arc_point(qa: tuple[float, float], qb: tuple[float, float], cx: float, cy: float, radius: float, t: float) -> tuple[float, float, float]:
	angle = t * math.pi / 2
	return cx + radius * (math.cos(angle) * qa[0] + math.sin(angle) * qb[0]), cy + radius * (math.cos(angle) * qa[1] + math.sin(angle) * qb[1]), 0.0


# Where tiles go on a picture of a layout.


def tile_height(layout: Layout, pos: Pos) -> int:
	return layout.ground.get(pos, (None, 0))[1]


def island_box(layout: Layout, margin: int = 6) -> tuple[int, int, int, int]:
	"""The normal zoom box (left, top, right, bottom) round every ground tile's canvas, in map screen pixels."""
	lefts, tops, rights, bottoms = [], [], [], []
	for pos in layout.ground:
		left, top = canvas_origin(layout, pos, (0, 0))
		lefts.append(left)
		tops.append(top - (GANTRY_TOP - TOP if pos in layout.waypoints else 0))
		rights.append(left + CANVAS[0])
		bottoms.append(top + CANVAS[1])
	return min(lefts) - margin, min(tops) - margin, max(rights) + margin, max(bottoms) + margin


def canvas_origin(layout: Layout, pos: Pos, origin: tuple[int, int]) -> tuple[int, int]:
	"""The normal zoom pixel a tile's piece canvas starts at, its top corner at (32 (y - x), 16 (x + y)) - origin."""
	x, y = pos
	top_x = 32 * (y - x) - origin[0]
	top_y = 16 * (x + y) - 8 * tile_height(layout, pos) - origin[1]
	return top_x - 31, top_y - TOP


def gantry_origin(layout: Layout, pos: Pos, origin: tuple[int, int]) -> tuple[int, int]:
	"""The normal zoom pixel a waypoint's gantry canvas starts at, GANTRY_TOP rows above the tile's top corner."""
	left, top = canvas_origin(layout, pos, origin)
	return left, top - (GANTRY_TOP - TOP)


def ground_sprite(layout: Layout, pos: tuple[int, int]) -> int:
	"""The OpenGFX ground a tile shows under the motorway: its grass, or its country road."""
	slope, _ = layout.ground[pos]
	tile = layout.tiles.get(pos)
	if isinstance(tile, Road) and not draws_pieces(layout, pos):
		if slope is not None:
			return ROAD_Y + ROAD_SLOPE_OFFSETS[slope]
		return ROAD_Y + ROAD_OFFSETS[sum(ROAD_BITS[arm] for arm in tile.arms)]
	return GRASS_SPRITES[slope]


def draw_order(layout: Layout) -> list[Pos]:
	return sorted(layout.ground, key=lambda p: (p[0] + p[1], p[0]))


# The sheets Gemini paints: small motorways at exact tile shapes, together drawing every piece.


def pair_x(layout: Layout, x0: int, x1: int, y: int) -> None:
	"""Two sides along x from @p x0 to @p x1: row @p y runs south-west, the row below it north-east, as right-hand traffic lays them."""
	layout.side([(x, y) for x in range(x0, x1 + 1)])
	layout.side([(x, y + 1) for x in range(x1, x0 - 1, -1)])


def pair_y(layout: Layout, x: int, y0: int, y1: int) -> None:
	"""Two sides along y: column @p x runs north-west, the column beside it south-east."""
	layout.side([(x, y) for y in range(y1, y0 - 1, -1)])
	layout.side([(x + 1, y) for y in range(y0, y1 + 1)])


def straight_x() -> Layout:
	"""Both sides with a ramp each, between ordinary roads at both ends."""
	layout = Layout()
	layout.area(-1, -1, 6, 2)
	pair_x(layout, 0, 5, 0)
	layout.ramp((3, 0), "nw", 1)
	layout.ramp((3, 1), "se", 1)
	for row in (0, 1):
		layout.road([(-1, row), (0, row)])
		layout.road([(5, row), (6, row)])
	return layout


def straight_y() -> Layout:
	layout = Layout()
	layout.area(-1, -1, 2, 6)
	pair_y(layout, 0, 0, 5)
	layout.ramp((0, 3), "ne", 1)
	layout.ramp((1, 3), "sw", 1)
	for column in (0, 1):
		layout.road([(column, -1), (column, 0)])
		layout.road([(column, 5), (column, 6)])
	return layout


def parting_x() -> Layout:
	"""The near side parts south round two tiles, then the far side north, so each median ends and starts again."""
	layout = Layout()
	layout.area(0, -1, 12, 2)
	layout.side([(x, 0) for x in range(8)] + [(7, -1), (8, -1), (9, -1), (10, -1)] + [(x, 0) for x in range(10, 13)])
	layout.side([(x, 1) for x in range(12, 4, -1)] + [(5, 2), (4, 2), (3, 2), (2, 2)] + [(x, 1) for x in range(2, -1, -1)])
	return layout


def parting_y() -> Layout:
	layout = Layout()
	layout.area(-1, 0, 2, 12)
	layout.side([(0, y) for y in range(12, 4, -1)] + [(-1, 5), (-1, 4), (-1, 3), (-1, 2)] + [(0, y) for y in range(2, -1, -1)])
	layout.side([(1, y) for y in range(8)] + [(2, 7), (2, 8), (2, 9), (2, 10)] + [(1, y) for y in range(10, 13)])
	return layout


def corners() -> Layout:
	"""A ring of both sides round a block, for each corner's outer and inner bend."""
	layout = Layout()
	layout.area(-1, -1, 5, 5)
	outer = [(x, 0) for x in range(4)] + [(4, y) for y in range(4)] + [(x, 4) for x in range(4, 0, -1)] + [(0, y) for y in range(4, 0, -1)]
	inner = [(1, y) for y in range(1, 3)] + [(x, 3) for x in range(1, 3)] + [(3, y) for y in range(3, 1, -1)] + [(x, 1) for x in range(3, 1, -1)]
	layout.side(outer, closed=True)
	layout.side(inner, closed=True)
	return layout


def slopes() -> Layout:
	"""Both sides over a hill along x, and along y, for each inclined straight."""
	layout = Layout()
	for x, (slope, height) in enumerate([(None, 0), ("sw", 0), (None, 1), ("ne", 0), (None, 0)]):
		layout.area(x, -1, x, 2, slope, height)
	pair_x(layout, 0, 4, 0)
	for y, (slope, height) in enumerate([(None, 0), ("se", 0), (None, 1), ("nw", 0), (None, 0)]):
		layout.area(7, y, 10, y, slope, height)
	pair_y(layout, 8, 0, 4)
	return layout


# A hill strip's ground tile by tile along it, as (rise, height). Each slope lies between a ramp or bridge head and
# more slope, so it keeps that one feature. Both rises appear once plain.
HILLS = [
	(None, 0), ("up", 0), (None, 1), ("down", 0), ("up", 0), (None, 1), (None, 1), (None, 1), ("down", 0), ("up", 0),
	("down", 0), (None, 0), ("up", 0), ("down", 0), (None, 0), (None, 0), (None, 0), ("up", 0), ("down", 0), (None, 0),
]
HILL_RAMPS = (2, 11)
HILL_SPANS = (6, 15)


def hills(axis: str) -> Layout:
	"""Both sides along @p axis over ridges and dips, with a ramp each on a hilltop and in a dip and a bridge over an
	ordinary road on a plateau and in a dip, for the slopes that taper to a ramp or narrow to a bridge."""
	low_end, high_end = ENDS[axis]
	rises = {None: None, "up": high_end, "down": low_end}

	def at(along: int, across: int) -> Pos:
		return (along, across) if axis == "x" else (across, along)

	layout = Layout()
	for along, (rise, height) in enumerate(HILLS):
		layout.area(*at(along, -1), *at(along, 2), rises[rise], height)
	for span in HILL_SPANS:
		layout.spans[at(span, 0)] = Span(axis)
		layout.spans[at(span, 1)] = Span(axis)
	heads = {span + offset for span in HILL_SPANS for offset in (-1, 1)}
	forward = list(range(len(HILLS)))
	# Right-hand traffic: the x pair's first row runs south-west, the y pair's first column north-west.
	firsts = (forward, forward[::-1]) if axis == "x" else (forward[::-1], forward)
	for across, order in enumerate(firsts):
		path = [at(along, across) for along in order]
		layout.side(path, heads=tuple(i for i, along in enumerate(order) if along in heads))
	for along in HILL_RAMPS:
		layout.ramp(at(along, 0), EDGES[axis][0], 1)
		layout.ramp(at(along, 1), EDGES[axis][1], 1)
	for span in HILL_SPANS:
		layout.road([at(span, across) for across in range(-1, 3)])
	return layout


def hills_x() -> Layout:
	return hills("x")


def hills_y() -> Layout:
	return hills("y")


def features_x() -> Layout:
	"""Both sides along x over a two-tile bridge, a gantry on each, a merge into the near side and a split off the far."""
	layout = Layout()
	layout.area(0, -4, 16, 5)
	for x in (11, 12):
		for y in (0, 1):
			layout.spans[(x, y)] = Span("x")
	far = [(x, 0) for x in range(17)]
	near = [(x, 1) for x in range(16, -1, -1)]
	layout.side(far, heads=(far.index((10, 0)), far.index((13, 0))))
	layout.side(near, heads=(near.index((13, 1)), near.index((10, 1))))
	layout.road([(11, y) for y in range(-2, 4)])
	layout.merge((3, 1), "se")
	layout.merge((7, 0), "nw", joining=False)
	layout.waypoints |= {(3, 0), (1, 1)}
	return layout


def features_y() -> Layout:
	"""features_x along y: a merge into the near side's south-west shoulder and a split off the far side's north-east."""
	layout = Layout()
	layout.area(-4, 0, 5, 16)
	for y in (11, 12):
		for x in (0, 1):
			layout.spans[(x, y)] = Span("y")
	far = [(0, y) for y in range(16, -1, -1)]
	near = [(1, y) for y in range(17)]
	layout.side(far, heads=(far.index((0, 13)), far.index((0, 10))))
	layout.side(near, heads=(near.index((1, 10)), near.index((1, 13))))
	layout.road([(x, 11) for x in range(-2, 4)])
	layout.merge((1, 3), "sw")
	layout.merge((0, 7), "ne", joining=False)
	layout.waypoints |= {(0, 1), (1, 16)}
	return layout


SHEETS = {
	"straight_x": straight_x,
	"straight_y": straight_y,
	"parting_x": parting_x,
	"parting_y": parting_y,
	"corners": corners,
	"slopes": slopes,
	"features_x": features_x,
	"features_y": features_y,
	"hills_x": hills_x,
	"hills_y": hills_y,
}
# Sheets drawn after cut_0 was picked. They give only the pieces the first sheets lack, so the base stays as picked.
LATER_SHEETS = ("features_x", "features_y", "hills_x", "hills_y")
