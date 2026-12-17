"""The one-way arrow drawn in code on a road's plane, and its fit to the pixel grid, shared by motorway_arrows.py,
straight_arrows.py and piece_arrows.py.

The arrow is one shape in road units from its tail the way traffic flows: a shaft, then a head. A pixel takes its share
of the shape from SUB x SUB samples, white or OpenGFX's grey by that share. A lane's arrow moves by a fraction of a road
unit to where its pixels follow the shape most closely with their centre on the lane's middle.
"""
import numpy as np

# The arrow in road units: a shaft, then a head from HEAD_FROM to the tip. The head is wider and longer than OpenGFX's,
# whose size blurs into a bar at normal zoom anywhere but its own hand-drawn place.
SHAFT_WIDTH = 0.75
HEAD_WIDTH = 2.75
HEAD_FROM = 2.0
LENGTH = 3.75
# Samples a pixel takes across and down for its share of the arrow. A pixel is white from WHITE_FROM, else grey from
# GREY_FROM.
SUB = 16
WHITE_FROM = 0.5
GREY_FROM = 0.25
# How far an arrow can move along and across the road for faithful pixels, in road units, a step at a time. Moving across
# only puts its pixels' centre on the middle, since rounding the shape to pixels moves their centre off the shape's.
ALONG_REACH = 0.375
ACROSS_REACH = 0.125
STEP = 1 / 64
ALONG_MOVES = np.arange(-ALONG_REACH, ALONG_REACH + STEP / 2, STEP)
ACROSS_MOVES = np.arange(-ACROSS_REACH, ACROSS_REACH + STEP / 2, STEP)
# A grey pixel shows about half as bright as a white one over the asphalt, so it counts half in an arrow's centre and
# stands for half a pixel of the shape.
GREY_WEIGHT = 0.5
ARROW_WHITE, ARROW_GREY = 15, 9
# The most an arrow's pixels can sit off its lane's middle, in pixels across the road on screen.
MAX_OFF = 0.05

LaneFit = tuple[float, float, float, np.ndarray]


def cover(along: np.ndarray, across: np.ndarray, sign: int, narrow: float) -> np.ndarray:
	"""Each pixel's share of the arrow from its samples.

	Args:
		along: the samples' place along the road from the arrow's middle, in road units.
		across: their place across it.
		sign: 1 for an arrow pointing toward +along, -1 the other way.
		narrow: how many times as wide as the shape the arrow draws.

	Returns:
		Each pixel's share, the mean over its last two axes.
	"""
	tail = along * sign + LENGTH / 2
	side = np.abs(across) / narrow
	shaft = (tail >= 0) & (tail <= HEAD_FROM) & (side <= SHAFT_WIDTH / 2)
	head = (tail >= HEAD_FROM) & (tail <= LENGTH) & (side <= HEAD_WIDTH / 2 * (LENGTH - tail) / (LENGTH - HEAD_FROM))
	return (shaft | head).mean((-2, -1))


def coloured(share: np.ndarray) -> np.ndarray:
	return np.where(share >= WHITE_FROM, ARROW_WHITE, np.where(share >= GREY_FROM, ARROW_GREY, 0)).astype(np.uint8)


def shown(colours: np.ndarray) -> np.ndarray:
	"""How much of a pixel each colour stands for, white all of it and grey GREY_WEIGHT."""
	return np.where(colours == ARROW_WHITE, 1.0, np.where(colours == ARROW_GREY, GREY_WEIGHT, 0.0))


def pixels_centre(colours: np.ndarray, across: np.ndarray) -> float:
	"""Where across the road an arrow's pixels are centred, each weighed by how much of it its colour shows, NaN when
	it has none."""
	weight = shown(colours)
	total = weight.sum()
	return float((across * weight).sum() / total) if total else float("nan")


def lane_fits(along: np.ndarray, across: np.ndarray, across_pixels: np.ndarray, middle: float, pixel_scale: float,
	sign: int, narrow: float, name: str) -> list[LaneFit]:
	"""One lane's arrow at each move along in ALONG_MOVES. Each takes the move across that ranks best: first by how far
	its pixels' centre misses the lane's middle past MAX_OFF / 2, then by how far its pixels stray from the shape's share
	of each, then by the smaller move.

	Args:
		along: the pixels' samples placed along the road from the arrow's unmoved middle, in road units.
		across: the samples placed across it.
		across_pixels: the pixels' centres' place across the road.
		middle: the lane's middle across the road.
		pixel_scale: screen pixels a road unit across spans.
		sign: 1 for an arrow pointing toward +along, -1 the other way.
		narrow: how many times as wide as the shape the arrow draws.
		name: the arrow's name for the error when no pixel shows.

	Returns:
		Each move along's (miss, stray, move across, colours).
	"""
	found = []
	for along_move in ALONG_MOVES:
		best_key, best = None, None
		for across_move in ACROSS_MOVES:
			share = cover(along - along_move, across - across_move, sign, narrow)
			colours = coloured(share)
			if not colours.any():
				continue
			off = (pixels_centre(colours, across_pixels) - middle) * pixel_scale
			stray = float(np.abs(shown(colours) - share).sum())
			key = (max(abs(off) - MAX_OFF / 2, 0.0), stray, abs(across_move))
			if best_key is None or key < best_key:
				best_key, best = key, colours
		if best_key is None or best is None:
			raise SystemExit(f"no arrow pixels for {name}")
		found.append((*best_key, best))
	return found


def best_pair(far: list[LaneFit], near: list[LaneFit]) -> int:
	"""The move along that ranks best for both lanes' arrows together, so they stand side by side."""

	def rank(n: int) -> tuple[float, float, float, float]:
		return far[n][0] + near[n][0], far[n][1] + near[n][1], far[n][2] + near[n][2], abs(float(ALONG_MOVES[n]))

	return min(range(len(ALONG_MOVES)), key=rank)
