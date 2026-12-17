# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Game scale checks of the airport art, composed from the cut sprites as the game draws them (docs/sets-airport.md).

  INDSETS_WORK=<dir> uv run airport_scene.py tiles <out.png>
  INDSETS_WORK=<dir> uv run airport_scene.py sides <out.png>
  INDSETS_WORK=<dir> uv run airport_scene.py scene <out.png>

`tiles` lays each paving tile 4 by 4 beside OpenGFX grass. `sides` builds a terminal row of each side. `scene` draws a small airport: runway, taxiways, a terminal
row with jet bridges and tower, a remote stand with the apron bus, a hangar, the fuel farm and a tug behind a stand.
`sides` and `scene` show it three times side by side, in dark blue, red and yellow company colours. Each writes the
picture at normal zoom over the same at 2x. AIRPORT_ART names the art folder, read through airport_art.
"""
import functools
import json
import os
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS / "industrysets"))

import gemini_cut  # noqa: E402
from airport_art import Sprite, load, palette  # noqa: E402
from airport_grf import VIEWS, cut_sprites  # noqa: E402
from airport_paving import GROUNDS  # noqa: E402

ROOT = TOOLS.parent
AIRCRAFT = ROOT / "art" / "aircraft"
Tile = tuple[int, int]
# Company colour ramps from OpenGFX's recolour sprites for dark blue, red and yellow (775, 779 and 778): the slots the
# game draws for palette 198 to 205. A yellow and a red company show a clash with warm walls and roofs.
COMPANY_RAMPS = (
	list(range(198, 206)),
	[179, 180, 181, 182, 183, 164, 165, 166],
	list(range(62, 70)),
)


def tile_corner(tile: Tile) -> tuple[int, int]:
	"""A tile's north corner on screen, in the game's projection."""
	tx, ty = tile
	return 32 * (ty - tx), 16 * (tx + ty)


def point(x: float, y: float) -> tuple[int, int]:
	"""A spot in game units, 16 a tile, on screen."""
	return round(2 * (y - x)), round(x + y)


@dataclass
class Scene:
	"""Sprites to draw in the game's order: every ground first, then the rest back to front by their sort depth."""

	grounds: dict[Tile, Sprite] = field(default_factory=dict)
	items: list[tuple[float, tuple[int, int], Sprite]] = field(default_factory=list)

	def ground(self, tile: Tile, sprite: Sprite) -> None:
		self.grounds[tile] = sprite

	def piece(self, tile: Tile, sprite: Sprite, lift: float = 0.0) -> None:
		self.items.append((tile[0] + tile[1] + lift, tile_corner(tile), sprite))

	def vehicle(self, x: float, y: float, sprite: Sprite) -> None:
		self.items.append(((x + y) / 16 + 0.5, point(x, y), sprite))

	def render(self, margin: int = 8) -> np.ndarray:
		placed = [(tile_corner(tile), sprite) for tile, sprite in self.grounds.items()]
		placed += [(at, sprite) for _, at, sprite in sorted(self.items, key=lambda item: item[0])]
		boxes = [(at[0] + xoffs, at[1] + yoffs, cell.shape[1], cell.shape[0]) for at, (cell, xoffs, yoffs) in placed]
		left = min(x for x, _, _, _ in boxes) - margin
		top = min(y for _, y, _, _ in boxes) - margin
		right = max(x + w for x, _, w, _ in boxes) + margin
		bottom = max(y + h for _, y, _, h in boxes) + margin
		canvas = np.zeros((bottom - top, right - left), np.uint8)
		for (x, y, w, h), (_, (cell, _, _)) in zip(boxes, placed):
			window = canvas[y - top:y - top + h, x - left:x - left + w]
			window[cell != 0] = cell[cell != 0]
		return canvas


def aircraft(plane: str, view: str) -> Sprite:
	"""A grounded plane's sprite from the aircraft set's cut sheet."""
	views = json.loads((AIRCRAFT / "sprites.json").read_text())[plane]["states"]["grounded"]
	sheet = np.asarray(Image.open(AIRCRAFT / "aircraft_sprites.png"))
	x, y, w, h, xoffs, yoffs = views[VIEWS.index(view)]
	return sheet[y:y + h, x:x + w], xoffs, yoffs


@functools.cache
def grass() -> Sprite:
	return gemini_cut.opengfx_tiles(Path(os.environ["INDSETS_WORK"]))["grass"], -31, 0


def in_company_colours(canvas: np.ndarray, gap: int = 8) -> np.ndarray:
	"""The picture once per company colour, side by side."""
	out = np.zeros((canvas.shape[0], len(COMPANY_RAMPS) * (canvas.shape[1] + gap) - gap), np.uint8)
	for n, ramp in enumerate(COMPANY_RAMPS):
		remap = np.arange(256, dtype=np.uint8)
		remap[198:206] = ramp
		left = n * (canvas.shape[1] + gap)
		out[:, left:left + canvas.shape[1]] = remap[canvas]
	return out


def two_zooms(canvas: np.ndarray) -> np.ndarray:
	"""The picture at normal zoom over the same at 2x, as the game shows them."""
	double = canvas.repeat(2, 0).repeat(2, 1)
	out = np.zeros((canvas.shape[0] + 8 + double.shape[0], double.shape[1]), np.uint8)
	out[:canvas.shape[0], :canvas.shape[1]] = canvas
	out[canvas.shape[0] + 8:] = double
	return out


def tiles_check() -> np.ndarray:
	"""Each paving ground 4 by 4 inside a ring of grass, side by side."""
	paving = load("paving")
	scene = Scene()
	for n, sprite in enumerate(paving[ground] for ground in GROUNDS):
		base = (0, 7 * n)
		for dx in range(-1, 5):
			for dy in range(-1, 5):
				inside = 0 <= dx < 4 and 0 <= dy < 4
				scene.ground((base[0] + dx, base[1] + dy), sprite if inside else grass())
	return scene.render()


# Each side's step from one terminal tile to the next, and from a terminal tile to its stand.
SIDE_STEPS = {"se": ((1, 0), (0, 1)), "nw": ((1, 0), (0, -1)), "sw": ((0, 1), (1, 0)), "ne": ((0, 1), (-1, 0))}


# Long enough that a roof unit repeated tile after tile shows as a pattern.
SIDES_ROW = 6


def sides_check() -> np.ndarray:
	"""A terminal row of each side with its tower and a bridge on every stand, on apron in a ring of grass."""
	art = cut_sprites()
	scene = Scene()
	for n, (side, (along, out)) in enumerate(SIDE_STEPS.items()):
		base = (2, 2 + (SIDES_ROW + 4) * n)
		row = [(base[0] + along[0] * k, base[1] + along[1] * k) for k in range(SIDES_ROW)]
		stands = [(tx + out[0], ty + out[1]) for tx, ty in row]
		for dx in range(-2, SIDES_ROW + 2):
			for dy in range(-2, SIDES_ROW + 2):
				scene.ground((dx, base[1] + dy), grass())
		for tile in stands:
			scene.ground(tile, art["apron"])
			scene.piece(tile, art[f"jet_bridge_{side}"])
		for tile in row:
			scene.ground(tile, art[f"terminal_ground_{side}"])
			name = f"terminal_end_{side}" if tile == row[-1] else f"terminal_{side}"
			scene.piece(tile, art[name])
		scene.piece(row[-1], art[f"tower_{side}"], 0.5)
	return scene.render()


def airport_scene() -> np.ndarray:
	art = cut_sprites()
	scene = Scene()
	runway = {(x, 8) for x in range(0, 12)}
	taxiway = {(x, 6) for x in range(0, 12)} | {(1, 7), (10, 7)}
	terminal = [(x, 3) for x in range(3, 7)]
	stands = [(x, 4) for x in range(3, 7)] + [(9, 4)]
	hangar, fuel = (1, 5), (9, 2)
	apron = taxiway | set(stands) | {(x, 5) for x in range(2, 12)} | {hangar, fuel, (1, 4), (9, 3)}
	for tx in range(-1, 13):
		for ty in range(1, 10):
			scene.ground((tx, ty), grass())
	for tile in apron:
		scene.ground(tile, art["apron"])
	for tile in runway:
		scene.ground(tile, art["runway"])
	for tile in terminal:
		scene.ground(tile, art["terminal_ground_se"])
	for tile in terminal:
		name = "terminal_end_se" if tile == terminal[-1] else "terminal_se"
		scene.piece(tile, art[name])
	scene.piece(terminal[-1], art["tower_se"], 0.5)
	for tile in stands[:4]:
		scene.piece(tile, art["jet_bridge_se"])
	scene.piece(hangar, art["hangar_se"])
	scene.piece(fuel, art["fuel_farm"])
	# Every other stand stays empty, so its bridge shows whole and the planes' wings never cross.
	for tile, plane in ((stands[1], "e190"), (stands[3], "atr42"), (stands[4], "a320")):
		scene.vehicle(16 * tile[0] + 8, 16 * tile[1] + 8, aircraft(plane, "NW"))
	scene.vehicle(16 * 4 + 8, 16 * 5 + 3, art["tug_NW"])
	scene.vehicle(16 * 10 + 6, 16 * 5 + 4, art["apron_bus_NE"])
	return scene.render()


def main() -> None:
	checks = {"tiles": tiles_check, "sides": sides_check, "scene": airport_scene}
	if len(sys.argv) != 3 or sys.argv[1] not in checks:
		raise SystemExit("usage: tiles|sides|scene <out.png>")
	canvas = checks[sys.argv[1]]()
	if sys.argv[1] != "tiles":
		canvas = in_company_colours(canvas)
	gemini_cut.save(two_zooms(canvas), palette(), Path(sys.argv[2]))


if __name__ == "__main__":
	main()
