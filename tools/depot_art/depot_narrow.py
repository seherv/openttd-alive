"""The stock OpenGFX road, tram and rail depots cut narrower across their long walls, which leaves a concrete pad for the
fuel tank beside them (docs/ui/depot-window.md On the map). depot_art.py writes them into depot_art.grf."""
import re
import subprocess
import tempfile
from collections.abc import Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

BASESET = Path("/usr/share/openttd/baseset")


@dataclass(frozen=True)
class Band:
	"""A strip of the building taken out, from @p start along the cut axis, and the roof's height at both its edges."""

	start: float
	width: int
	roof: float


@dataclass(frozen=True)
class Cut:
	"""How a depot kind narrows: the axis its bands run across, its camera-facing end wall on the other axis, and how
	far its far side moves, all in world units."""

	axis: str
	end: float
	bands: tuple[Band, ...]
	far_shift: int

	@property
	def near_shift(self) -> int:
		return self.far_shift - sum(band.width for band in self.bands)


@dataclass(frozen=True)
class Stock:
	"""One stock depot sprite and the box the engine's layout table draws it in."""

	name: str
	grf: str
	sprite: int
	box: tuple[int, int]
	cut: Cut

	def moved(self, shift: int) -> tuple[int, int]:
		x, y = self.box
		return (x, y + shift) if self.cut.axis == "y" else (x + shift, y)


# The road roof is two gabled bays with ridges along the long walls, so each band is cut around a ridge, where the
# roof stands as high on both edges. The tram roof is flat and the rail roof one gable over the track.
ROAD_Y = Cut("y", 16, (Band(3.75, 2, 21.25), Band(10.25, 2, 20.75)), 1)
ROAD_X = Cut("x", 16, (Band(2.75, 2, 20.5), Band(9.75, 2, 20.25)), 1)
TRAM_Y = Cut("y", 16, (Band(12, 3, 18.5),), 0)
TRAM_X = Cut("x", 16, (Band(12, 3, 18.5),), 0)
RAIL_Y = Cut("y", 15, (Band(7, 2, 15.5),), 1)
RAIL_X = Cut("x", 15, (Band(6, 2, 14.5),), 1)

# DiagDirection order within each kind: NE, SE, SW, NW. The big pieces hold the near long wall and the roof.
BIG = (
	Stock("road_ne", "ogfx1_base", 1412, (0, 15), ROAD_Y),
	Stock("road_se", "ogfx1_base", 1409, (15, 0), ROAD_X),
	Stock("road_sw", "ogfx1_base", 1411, (0, 15), ROAD_Y),
	Stock("road_nw", "ogfx1_base", 1413, (15, 0), ROAD_X),
	Stock("rail_ne", "ogfx1_base", 1067, (2, 13), RAIL_Y),
	Stock("rail_se", "ogfx1_base", 1064, (13, 2), RAIL_X),
	Stock("rail_sw", "ogfx1_base", 1066, (2, 13), RAIL_Y),
	Stock("rail_nw", "ogfx1_base", 1068, (13, 2), RAIL_X),
	Stock("tram_ne", "ogfxe_extra", 2644, (0, 15), TRAM_Y),
	Stock("tram_se", "ogfxe_extra", 2641, (15, 0), TRAM_X),
	Stock("tram_sw", "ogfxe_extra", 2643, (0, 15), TRAM_Y),
	Stock("tram_nw", "ogfxe_extra", 2645, (15, 0), TRAM_X),
)
# The far walls seen through an open door, kept as drawn and moved with the far side.
SMALL = {
	"road_se": Stock("road_se_far", "ogfx1_base", 1408, (0, 0), ROAD_X),
	"road_sw": Stock("road_sw_far", "ogfx1_base", 1410, (0, 0), ROAD_Y),
	"rail_se": Stock("rail_se_far", "ogfx1_base", 1063, (2, 2), RAIL_X),
	"rail_sw": Stock("rail_sw_far", "ogfx1_base", 1065, (2, 2), RAIL_Y),
	"tram_se": Stock("tram_se_far", "ogfxe_extra", 2640, (0, 0), TRAM_X),
	"tram_sw": Stock("tram_sw_far", "ogfxe_extra", 2642, (0, 0), TRAM_Y),
}
CONCRETE = 2634
GRASS = 3981
# Each tank's footprint north corner on the pad, in the back half away from the door, by kind and DiagDirection. NE and
# SW depots run along X and take the tank lying along X. The engine's DepotTankPlace table holds the same places.
TANK_PLACES = {
	"road": ((8, 13), (13, 1), (1, 13), (13, 8)),
	"rail": ((8, 13), (13, 2), (2, 13), (13, 8)),
	"tram": ((8, 13), (13, 1), (1, 13), (13, 8)),
}
# The rail depot's pad, from its near wall to the tile edge. Road and tram depots stand on concrete already.
RAIL_PAD = 13


def project(x: float, y: float) -> tuple[float, float]:
	"""The screen offset of a ground point from its tile's north corner."""
	return 2 * (y - x), x + y


class Sprites:
	"""The OpenGFX base set decoded into a scratch folder, read back by sprite number."""

	def __init__(self, work: Path) -> None:
		self.lines: dict[tuple[str, int], tuple[Path, int, int, int, int, int, int]] = {}
		for name in ("ogfx1_base", "ogfxe_extra"):
			grf = work / f"{name}.grf"
			grf.write_bytes((BASESET / f"{name}.grf").read_bytes())
			subprocess.run(["grfcodec", "-d", "-p", "1", "-x", grf.name], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=300)
			nfo = (work / "sprites" / f"{name}.nfo").read_bytes().decode("latin-1")
			for match in re.finditer(r"^\s*(\d+) (sprites/\S+\.png)\s+8bpp\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(-?\d+)\s+(-?\d+) normal", nfo, re.M):
				number, sheet, *numbers = match.groups()
				self.lines[(name, int(number))] = (work / sheet, *(int(n) for n in numbers))
		self.sheets: dict[Path, np.ndarray] = {}

	def get(self, grf: str, number: int) -> tuple[np.ndarray, int, int]:
		sheet, x, y, w, h, xoffs, yoffs = self.lines[(grf, number)]
		if sheet not in self.sheets:
			self.sheets[sheet] = np.asarray(Image.open(sheet))
		return self.sheets[sheet][y:y + h, x:x + w].copy(), xoffs, yoffs


def near(cut: Cut, sx: np.ndarray, sy: np.ndarray, at: float, roof: float) -> np.ndarray:
	"""Whether each pixel shows the building at or past @p at on the cut axis. The end wall test reads the pixel's
	place along that wall, the roof test its height: a point on the roof or a wall below it is past @p at when both hold.

	Args:
		cut: The depot kind's cut.
		sx: Pixel centres' screen x from the tile's north corner.
		sy: Pixel centres' screen y from the tile's north corner at ground.
		at: The plane across the cut axis, in world units.
		roof: The roof's height at that plane.

	Returns:
		A mask the shape of @p sx.
	"""
	along = sx if cut.axis == "y" else -sx
	return (along >= 2 * (at - cut.end)) & (along + 2 * sy >= 4 * at - 2 * roof)


def narrow(stock: Stock, cell: np.ndarray, xoffs: int, yoffs: int) -> tuple[np.ndarray, int, int]:
	"""The big piece with each band taken out and everything past it slid back, offsets from its moved box."""
	cut = stock.cut
	rows, columns = np.nonzero(cell)
	origin_x, origin_y = project(*stock.box)
	sx = origin_x + xoffs + columns + 0.5
	sy = origin_y + yoffs + rows + 0.5
	passed = np.zeros(rows.size, int)
	shift = np.full(rows.size, cut.far_shift)
	keep = np.ones(rows.size, bool)
	for band in cut.bands:
		past_end = near(cut, sx, sy, band.start + band.width, band.roof)
		past_start = near(cut, sx, sy, band.start, band.roof)
		keep &= past_end | ~past_start
		passed += past_end
		shift -= np.where(past_end, band.width, 0)
	step_x = 2 if cut.axis == "y" else -2
	new_x = (origin_x + xoffs + columns + step_x * shift).astype(int)
	new_y = (origin_y + yoffs + rows + shift).astype(int)
	left, top = new_x[keep].min(), new_y[keep].min()
	out = np.zeros((new_y[keep].max() - top + 1, new_x[keep].max() - left + 1), np.uint8)
	# Far pixels first, so the near wall slid over the gap covers the roof behind it.
	for layer in range(passed.max() + 1):
		chosen = keep & (passed == layer)
		out[new_y[chosen] - top, new_x[chosen] - left] = cell[rows[chosen], columns[chosen]]
	box_x, box_y = project(*stock.moved(cut.near_shift))
	return out, int(left - box_x), int(top - box_y)


def pad_strip(sprites: Sprites, along: str) -> tuple[np.ndarray, int, int]:
	"""The concrete ground under the pad of a rail depot running along @p along, drawn over its grass from the near
	wall to the tile edge."""
	cell, xoffs, yoffs = sprites.get("ogfx1_base", CONCRETE)
	rows, columns = np.indices(cell.shape)
	sx = xoffs + columns + 0.5
	sy = yoffs + rows + 0.5
	world = (sy + sx / 2) / 2 if along == "x" else (sy - sx / 2) / 2
	strip = np.where(world >= RAIL_PAD, cell, 0).astype(np.uint8)
	used_rows = np.flatnonzero(strip.any(1))
	used_columns = np.flatnonzero(strip.any(0))
	trimmed = strip[used_rows[0]:used_rows[-1] + 1, used_columns[0]:used_columns[-1] + 1]
	return trimmed, int(xoffs + used_columns[0]), int(yoffs + used_rows[0])


@contextmanager
def decoded() -> Iterator[Sprites]:
	with tempfile.TemporaryDirectory(prefix="depot_narrow_") as work:
		yield Sprites(Path(work))


def build(sprites: Sprites) -> dict[str, tuple[np.ndarray, int, int]]:
	"""Every narrowed big piece and both pad strips by name, each with its offsets."""
	out = {stock.name: narrow(stock, *sprites.get(stock.grf, stock.sprite)) for stock in BIG}
	out["pad_x"] = pad_strip(sprites, "x")
	out["pad_y"] = pad_strip(sprites, "y")
	return out
