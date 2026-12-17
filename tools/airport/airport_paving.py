# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The airport's paving, drawn in code: the runway, apron and terminal grounds, and the taxiway strip's layers the
engine stacks on grass per tile from its arms (docs/sets-airport.md Paving).

  uv run airport_paving.py
  INDSETS_WORK=<dir> uv run airport_paving.py scene <out.png>

The first writes art/airport/paving/sprites.png, sprites.json and preview_2x.png. `scene` draws a test airport's
paving and taxiway lines over OpenGFX grass, picking each tile's layers as the engine does, at normal zoom over 2x.
"""
import functools
import math
import sys
from collections.abc import Callable
from pathlib import Path

import numpy as np

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS / "industrysets"))
sys.path.insert(0, str(TOOLS / "airport_marks"))

import gemini_cut  # noqa: E402
from airport_art import Sprite, palette, write_sheet  # noqa: E402
from airport_pieces import LANDSIDE, STAND_SIDES  # noqa: E402

Points = tuple[np.ndarray, np.ndarray]
Inside = Callable[[np.ndarray, np.ndarray], np.ndarray]

SAMPLES = 4
# The taxiway strip's half width, and the radius of its turn's centreline about the tile corner, in tile units.
HALF = 5.0
CURVE = 8.0
# Rounding of a strip's inside corners, where two strips meet or a strip opens onto a paved piece.
FILLET = 3.0
# How far before and after a tile edge a straight strip bends onto a diagonal one.
BEND_REACH = 4.0
BEND_RADIUS = BEND_REACH / math.tan(math.radians(22.5))
# Each DiagDirection's step in tile x and y, in DiagDirection order NE, SE, SW, NW.
STEPS = [(-1, 0), (0, 1), (1, 0), (0, -1)]
# Half-tile tracks in Track order from TRACK_UPPER, each piece's middle and its two edges as DiagDirections, lower first.
HALF_TRACKS = ["upper", "lower", "left", "right"]
TRACK_MIDDLES = [(4, 4), (12, 12), (12, 4), (4, 12)]
TRACK_EDGES = [(0, 3), (1, 2), (2, 3), (0, 1)]
TURNS = ("left", "right")

# Grey slot of each surface's main shade, the motorway's asphalt on the runway (slot 3) and one step lighter on taxiways.
RUNWAY = 3
TAXIWAY = 4
# Apron concrete: a warm light grey made of neutral pixels with a share of pale stone ones.
APRON = 10
APRON_WARM = 37
APRON_WARM_SHARE = 0.3
JOINT_SPACING = 4.0
JOINT_SHARE = 0.55
FORECOURT = 37
KERB = 8
GROUNDS = ("apron", "runway", *(f"terminal_ground_{side}" for side in STAND_SIDES))


def frame(d: int, x: np.ndarray, y: np.ndarray) -> Points:
	"""Points in the frame the engine's FramePoint uses: u from the back edge to edge @p d, v to the right of it."""
	sx, sy = STEPS[d]
	dx, dy = x - 8, y - 8
	return 8 + dx * sx + dy * sy, dx * sy - dy * sx


def right90(d: int) -> int:
	return (d + 1) % 4


def left90(d: int) -> int:
	return (d + 3) % 4


@functools.cache
def samples() -> Points:
	"""Tile units of SAMPLES by SAMPLES points in each pixel of a 64 by 31 flat tile cell, as airport_marks.py maps them."""
	rows, cols = np.mgrid[0:gemini_cut.GROUND_H, 0:64]
	offsets = (np.arange(SAMPLES) + 0.5) / SAMPLES - 0.5
	sx = (cols - 31)[..., None, None] + offsets[None, None, :, None]
	sy = rows[..., None, None] + offsets[None, None, None, :]
	diff = (sx - 0.5) / 2
	total = sy + 1
	shape = (gemini_cut.GROUND_H, 64, SAMPLES * SAMPLES)
	return ((total - diff) / 2).reshape(shape), ((total + diff) / 2).reshape(shape)


@functools.cache
def centres() -> Points:
	x, y = samples()
	return x.mean(2), y.mean(2)


@functools.cache
def edge_threshold() -> np.ndarray:
	"""A pixel's share of a shape needed to pave it, dithered a little so strip edges carry the ground's grain."""
	rng = np.random.default_rng(5)
	return 0.5 + (rng.random((gemini_cut.GROUND_H, 64)) - 0.5) * 0.3


def mask(inside: Inside) -> np.ndarray:
	x, y = samples()
	covered = inside(x, y).mean(2)
	return (covered >= edge_threshold()) & gemini_cut.diamond()


def grained(indices: np.ndarray, colours: np.ndarray, seed: int, share: float = 0.35) -> np.ndarray:
	"""gemini_cut.grain over the whole cell, so the diamond's rim is grained like its middle, then cut to the diamond."""
	padded = np.pad(indices, 2, mode="wrap")
	out = gemini_cut.grain(padded, colours, gemini_cut.ART_SLOTS, share=share, seed=seed)[2:-2, 2:-2]
	return np.where(gemini_cut.diamond(), out, 0).astype(np.uint8)


def asphalt(main: int, seed: int, colours: np.ndarray) -> np.ndarray:
	"""Asphalt on grey slot @p main, grained like the motorway."""
	x, _ = centres()
	return grained(np.full(x.shape, main, np.uint8), colours, seed)


def concrete(colours: np.ndarray) -> np.ndarray:
	"""Warm light concrete in slabs, the joints one shade darker on about half their pixels."""
	x, _ = centres()
	rng = np.random.default_rng(21)
	flat = np.where(rng.random(x.shape) < APRON_WARM_SHARE, APRON_WARM, APRON).astype(np.uint8)
	out = grained(flat, colours, 22, share=0.3)
	sx, sy = samples()
	# Joints sit off the tile edges, so a joint never doubles where two tiles meet.
	along_x = np.abs((sx - JOINT_SPACING / 2) % JOINT_SPACING - JOINT_SPACING / 2) < 0.22
	along_y = np.abs((sy - JOINT_SPACING / 2) % JOINT_SPACING - JOINT_SPACING / 2) < 0.22
	joint = ((along_x | along_y).mean(2) > 0.3) & (rng.random(x.shape) < JOINT_SHARE) & gemini_cut.diamond()
	# One step down each slot's own ramp, since the nearest darker shade by hue can be a blue grey.
	out[joint] = out[joint] - 1
	return out


def forecourt(apron: np.ndarray, side: str, colours: np.ndarray) -> np.ndarray:
	"""The terminal's ground: apron airside, the landside forecourt in pale stone with a grey kerb along its edge."""
	x, y = centres()
	across = y if side in ("se", "nw") else x
	if side not in ("se", "sw"):
		across = 16 - across
	rng = np.random.default_rng(31)
	stone = grained(np.full(x.shape, FORECOURT, np.uint8), colours, 32, share=0.3)
	kerb = (across >= LANDSIDE - 0.5) & (across < LANDSIDE) & (rng.random(x.shape) < 0.8)
	out = np.where(across < LANDSIDE, stone, apron)
	out[kerb & gemini_cut.diamond()] = KERB
	return out


# The taxiway strip's layers, each a test of points in tile units. Layers overlap where they meet, so the union of a
# tile's layers paves with no gap, and every layer takes the same texture, so the overlap never shows.

def hub(x: np.ndarray, y: np.ndarray) -> np.ndarray:
	return (x - 8) ** 2 + (y - 8) ** 2 <= HALF * HALF


def arm(d: int) -> Inside:
	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, v = frame(d, x, y)
		return (u >= 7) & (np.abs(v) <= HALF)
	return inside


def corner_radius(d: int, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	"""Distance from frame @p d's corner between its back edge and its right edge, the corner a turn bends about."""
	u, v = frame(d, x, y)
	return np.hypot(u, v - 8)


def curve(d: int) -> Inside:
	"""A turn from the back edge to the right edge, its centreline a quarter circle about their shared corner."""
	return lambda x, y: np.abs(corner_radius(d, x, y) - CURVE) <= HALF


def fillet(d: int) -> Inside:
	"""The rounded inside corner between strips leaving through the back and right edges."""
	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, v = frame(d, x, y)
		return (u <= 8 - HALF) & (v >= HALF) & (corner_radius(d, x, y) >= FILLET)
	return inside


def fill(d: int) -> Inside:
	"""The quarter of the tile at that corner, paved where the tiles round it are all paved."""
	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, v = frame(d, x, y)
		return (u <= 9) & (v >= -1)
	return inside


def flare(d: int) -> Inside:
	"""The strip widening into a paved piece beyond edge @p d, with rounded corners."""
	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, v = frame(d, x, y)
		side = np.abs(v)
		return (u >= 16 - FILLET) & (side >= HALF) & (np.hypot(u - (16 - FILLET), side - 8) >= FILLET)
	return inside


def band(d: int) -> Inside:
	"""Paving from the strip's edge to edge @p d, where a paved piece lies beyond with no taxiway joining it."""
	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, v = frame(d, x, y)
		return (u >= 8 + HALF - 1.5) & (np.abs(v) <= HALF)
	return inside


def bend_shape(point: tuple[float, float], along: tuple[float, float], onward: tuple[float, float]) -> Inside:
	"""A strip coming along @p along to @p point on a tile edge and leaving it along @p onward at 45 degrees, rounded
	by an arc that leaves the straight BEND_REACH before the point and joins the diagonal BEND_REACH after it."""
	p = np.array(point, float)
	a = np.array(along, float)
	b = np.array(onward, float) / np.hypot(*onward)
	normal = b - (b @ a) * a
	normal /= np.hypot(*normal)
	start = p - BEND_REACH * a
	end = p + BEND_REACH * b
	centre = start + BEND_RADIUS * normal
	to_start = start - centre
	to_end = end - centre
	turn = to_start[0] * to_end[1] - to_start[1] * to_end[0]

	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		qx, qy = x - p[0], y - p[1]
		straight = (qx * a[0] + qy * a[1] <= -BEND_REACH + 0.2) & (np.abs(qx * normal[0] + qy * normal[1]) <= HALF)
		diagonal = (qx * b[0] + qy * b[1] >= BEND_REACH - 0.2) & (np.abs(qx * b[1] - qy * b[0]) <= HALF)
		cx, cy = x - centre[0], y - centre[1]
		ring = np.abs(np.hypot(cx, cy) - BEND_RADIUS) <= HALF
		sector = (np.sign(to_start[0] * cy - to_start[1] * cx) == np.sign(turn)) & (np.sign(cx * to_end[1] - cy * to_end[0]) == np.sign(turn))
		return straight | diagonal | (ring & sector)
	return inside


def bend(d: int, turn: int) -> Inside:
	"""A straight taxiway's arm through edge @p d bending onto the diagonal taxiway beyond, which leaves that tile through
	its edge to the left (@p turn 0) or right (1) of @p d."""
	sx, sy = STEPS[d]
	ex, ey = STEPS[left90(d) if turn == 0 else right90(d)]
	shape = bend_shape((8 + 8 * sx, 8 + 8 * sy), (sx, sy), (sx + ex, sy + ey))

	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		u, _ = frame(d, x, y)
		return shape(x, y) & (u >= 7)
	return inside


def in_half(track: int, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	return [x + y <= 16, x + y >= 16, x >= y, y >= x][track]


def diagonal_end(track: int, end: int, bent: bool) -> Inside:
	"""The half of a diagonal taxiway from its piece's middle to its @p end th edge, straight on or bending onto the
	straight taxiway beyond that edge."""
	edge = TRACK_EDGES[track][end]
	other = TRACK_EDGES[track][1 - end]
	mx, my = TRACK_MIDDLES[track]
	sx, sy = STEPS[edge]
	ox, oy = STEPS[other]
	px, py = 8 + 8 * sx, 8 + 8 * sy
	reach = math.hypot(px - mx, py - my)
	cx, cy = (px - mx) / reach, (py - my) / reach
	shape = bend_shape((px, py), (-sx, -sy), (ox - sx, oy - sy)) if bent else None

	def inside(x: np.ndarray, y: np.ndarray) -> np.ndarray:
		along = (x - mx) * cx + (y - my) * cy
		half = (along >= -1) & in_half(track, x, y)
		if shape is not None:
			return half & shape(x, y)
		return half & (np.abs((x - mx) * cy - (y - my) * cx) <= HALF)
	return inside


def diagonal_cap(track: int) -> Inside:
	mx, my = TRACK_MIDDLES[track]
	return lambda x, y: ((x - mx) ** 2 + (y - my) ** 2 <= HALF * HALF) & in_half(track, x, y)


def strip_layers() -> dict[str, Inside]:
	"""Every taxiway layer by name, in the slot order airport_grf.py appends them and SPR_AIRPORT_ART_TAXI_* indexes."""
	sides = STAND_SIDES
	layers: dict[str, Inside] = {"taxi_hub": hub}
	layers |= {f"taxi_arm_{sides[d]}": arm(d) for d in range(4)}
	layers |= {f"taxi_curve_{sides[d]}": curve(d) for d in range(4)}
	layers |= {f"taxi_fillet_{sides[d]}": fillet(d) for d in range(4)}
	layers |= {f"taxi_fill_{sides[d]}": fill(d) for d in range(4)}
	layers |= {f"taxi_flare_{sides[d]}": flare(d) for d in range(4)}
	layers |= {f"taxi_band_{sides[d]}": band(d) for d in range(4)}
	layers |= {f"taxi_bend_{sides[d]}_{TURNS[t]}": bend(d, t) for d in range(4) for t in range(2)}
	ends = (("straight", False), ("bend", True))
	layers |= {f"diag_{HALF_TRACKS[t]}_{e}_{kind}": diagonal_end(t, e, bent) for t in range(4) for e in range(2) for kind, bent in ends}
	layers |= {f"diag_cap_{HALF_TRACKS[t]}": diagonal_cap(t) for t in range(4)}
	return layers


def paving_sprites() -> dict[str, Sprite]:
	colours = palette()
	apron = concrete(colours)
	taxiway = asphalt(TAXIWAY, 41, colours)
	out: dict[str, Sprite] = {"apron": (apron, -31, 0), "runway": (asphalt(RUNWAY, 11, colours), -31, 0)}
	out |= {f"terminal_ground_{side}": (forecourt(apron, side, colours), -31, 0) for side in STAND_SIDES}
	for name, inside in strip_layers().items():
		out[name] = (np.where(mask(inside), taxiway, 0).astype(np.uint8), -31, 0)
	return out


def main() -> None:
	if len(sys.argv) == 1:
		write_sheet("paving", paving_sprites(), palette())
		return
	if len(sys.argv) == 3 and sys.argv[1] == "scene":
		import airport_paving_scene
		airport_paving_scene.write(Path(sys.argv[2]))
		return
	raise SystemExit("usage: airport_paving.py [scene <out.png>]")


if __name__ == "__main__":
	main()
