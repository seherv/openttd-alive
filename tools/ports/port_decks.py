# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Code-drawn decks of the port's quays and piers, in palette slots on tile-periodic grain as the airport paving is, so
tiles join cleanly (docs/sets-ports.md).

  uv run port_decks.py

writes art/ports/decks/sprites.png and sprites.json: the concrete ground under terminal pieces, a quay deck per water
side with its yellow edge line and black bollards, the wall face with rubber fenders for the two water sides the camera
sees, and a pier's deck as ground (its root) and on piles (over the water), per axis.
"""
import json
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "ports")
sys.path.insert(0, str(HERE.parent / "airport"))
sys.path.insert(0, str(HERE.parent / "industrysets"))

import gemini_cut  # noqa: E402
from airport_art import ART, Sprite, palette, write_sheet  # noqa: E402
from airport_paving import centres, concrete  # noqa: E402

SIDES = ("ne", "se", "sw", "nw")
YELLOW = 67
YELLOW_DARK = 65
BOLLARD = 1
BOLLARD_TOP = 4
FENDER = 2
WALL_LIT = 8
WALL_SHADED = 6
PILE = 3
# The yellow line's band, in tile units in from the water edge, and the bollards' places along the edge.
LINE = (1.4, 2.1)
BOLLARD_AT = 0.7
BOLLARDS = (3.0, 8.0, 13.0)
FENDERS = (2.0, 6.0, 10.0, 14.0)
WALL = 8
PIER_DECK = 8
PIER_SLAB = 2
PIER_EDGE = 1.0
PIER_PILES = (2.0, 8.0, 14.0)


def edge_distance(side: str, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	"""Tile units from the water edge of a quay on @p side, and the place along that edge."""
	return {"ne": x, "se": 16 - y, "sw": 16 - x, "nw": y}[side]


def along(side: str, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	return y if side in ("ne", "sw") else x


def edge_line(cell: np.ndarray, distance: np.ndarray) -> None:
	"""Paints the yellow edge line in its band, its lower rim one shade down, so it reads as paint on the deck."""
	band = (distance >= LINE[0]) & (distance < LINE[1]) & gemini_cut.diamond()
	cell[band] = YELLOW
	rng = np.random.default_rng(31)
	cell[band & (rng.random(cell.shape) < 0.25)] = YELLOW_DARK


def bollards(cell: np.ndarray, spots: list[tuple[float, float]], z: int = 0) -> None:
	"""A black bollard, two pixels wide and three tall with a lighter cap, at each spot in tile units."""
	for x, y in spots:
		sx, sy = round(2 * (y - x)) + 31, round(x + y) - z
		for dx in (0, 1):
			for dy in (0, -1, -2):
				if 0 <= sy + dy < cell.shape[0] and 0 <= sx + dx < cell.shape[1]:
					cell[sy + dy, sx + dx] = BOLLARD_TOP if dy == -2 else BOLLARD


def bollard_spots(side: str) -> list[tuple[float, float]]:
	out = []
	for u in BOLLARDS:
		match side:
			case "ne":
				out.append((BOLLARD_AT, u))
			case "sw":
				out.append((16 - BOLLARD_AT, u))
			case "se":
				out.append((u, 16 - BOLLARD_AT))
			case _:
				out.append((u, BOLLARD_AT))
	return out


def quay_deck(side: str, colours: np.ndarray) -> Sprite:
	x, y = centres()
	cell = concrete(colours)
	edge_line(cell, edge_distance(side, x, y))
	bollards(cell, bollard_spots(side))
	return cell, -31, 0


def wall(side: str, colours: np.ndarray) -> Sprite:
	"""The quay wall under a deck's water edge on a side the camera sees: concrete, a rubber fender every 4 units and a
	dark wet band at its foot. Its offsets count from the tile's north corner at deck level."""
	image = Image.new("L", (70, 48), 0)
	pen = ImageDraw.Draw(image)
	ox, oy = 34, 0
	along_x = side == "se"

	def at(u: float, z: float) -> tuple[float, float]:
		# A point on the water edge, u along it from its north end, z above the wall's foot.
		x, y = (u, 16.0) if along_x else (16.0, u)
		return ox + 2 * (y - x), oy + x + y - z + WALL

	face = WALL_SHADED if along_x else WALL_LIT
	# One unit over the deck's height, as the deck's last pixel row lies a unit inside its edge.
	pen.polygon([at(0, 0), at(16, 0), at(16, WALL + 1), at(0, WALL + 1)], fill=face)
	pen.polygon([at(0, 0), at(16, 0), at(16, 1.5), at(0, 1.5)], fill=face - 3)
	for u in FENDERS:
		pen.polygon([at(u - 0.4, 1), at(u + 0.4, 1), at(u + 0.4, WALL - 1), at(u - 0.4, WALL - 1)], fill=FENDER)
	cell = np.asarray(image).copy()
	grained = gemini_cut.grain(cell, colours, gemini_cut.ART_SLOTS, share=0.3, seed=41)
	cell = np.where(np.isin(cell, (FENDER,)), cell, grained).astype(np.uint8)
	return trim(cell, -ox, -oy)


def trim(cell: np.ndarray, xoffs: int, yoffs: int) -> Sprite:
	rows = np.flatnonzero(cell.any(1))
	columns = np.flatnonzero(cell.any(0))
	top, left = rows[0], columns[0]
	return cell[top:rows[-1] + 1, left:columns[-1] + 1], xoffs + int(left), yoffs + int(top)


def pier_band(axis: str, x: np.ndarray, y: np.ndarray) -> np.ndarray:
	"""Tile units from the nearer water side of a pier along @p axis."""
	across = y if axis == "x" else x
	return np.minimum(across, 16 - across)


def pier_bollards(axis: str) -> list[tuple[float, float]]:
	"""Bollards along both water sides of a pier, PIER_EDGE in from the tile edge as its deck is."""
	if axis == "x":
		return [(u, y) for u in BOLLARDS for y in (PIER_EDGE + BOLLARD_AT, 16 - PIER_EDGE - BOLLARD_AT)]
	return [(x, u) for u in BOLLARDS for x in (PIER_EDGE + BOLLARD_AT, 16 - PIER_EDGE - BOLLARD_AT)]


def pier_ground(axis: str, colours: np.ndarray) -> Sprite:
	"""A pier's root on land: the deck as ground, edge lines and bollards on both water sides."""
	x, y = centres()
	cell = concrete(colours)
	edge_line(cell, pier_band(axis, x, y) - PIER_EDGE + 0.6)
	bollards(cell, pier_bollards(axis))
	return cell, -31, 0


def pier_frame(axis: str) -> tuple[float, float, float, float]:
	"""A pier deck's x0, x1, y0 and y1, narrowed by PIER_EDGE a side across @p axis."""
	if axis == "x":
		return 0.0, 16.0, PIER_EDGE, 16 - PIER_EDGE
	return PIER_EDGE, 16 - PIER_EDGE, 0.0, 16.0


def pier_at(x: float, y: float, z: float) -> tuple[float, float]:
	"""A point's place on a pier sprite's canvas, its tile's north corner at water level PIER_DECK + 2 rows down."""
	return 31 + 2 * (y - x), PIER_DECK + 2 + x + y - z


def pier(axis: str, colours: np.ndarray) -> Sprite:
	"""A pier tile over water: the deck PIER_DECK above the water on steel piles, narrowed by PIER_EDGE a side, with its
	slab's side face, edge lines and bollards. Offsets count from the tile's north corner at water level."""
	height = 31 + PIER_DECK + 4
	top = PIER_DECK + 2
	image = Image.new("L", (64, height), 0)
	pen = ImageDraw.Draw(image)
	at = pier_at
	x0, x1, y0, y1 = pier_frame(axis)
	if axis == "x":
		piles = [(px, py) for px in PIER_PILES for py in (y0 + 0.5, y1 - 0.5)]
	else:
		piles = [(px, py) for py in PIER_PILES for px in (x0 + 0.5, x1 - 0.5)]
	for px, py in sorted(piles, key=lambda p: p[0] + p[1]):
		pen.polygon([at(px - 0.4, py, 0), at(px, py + 0.4, 0), at(px, py + 0.4, PIER_DECK), at(px - 0.4, py, PIER_DECK)], fill=PILE)
		pen.polygon([at(px, py + 0.4, 0), at(px + 0.4, py, 0), at(px + 0.4, py, PIER_DECK), at(px, py + 0.4, PIER_DECK)], fill=PILE - 1)
	slab = PIER_DECK - PIER_SLAB
	if axis == "x":
		pen.polygon([at(x0, y1, slab), at(x1, y1, slab), at(x1, y1, PIER_DECK), at(x0, y1, PIER_DECK)], fill=WALL_SHADED)
	else:
		pen.polygon([at(x1, y0, slab), at(x1, y1, slab), at(x1, y1, PIER_DECK), at(x1, y0, PIER_DECK)], fill=WALL_LIT)
	cell = np.asarray(image).copy()
	deck_x, deck_y = centres()
	deck = concrete(colours)
	edge_line(deck, pier_band(axis, deck_x, deck_y) - PIER_EDGE + 0.6)
	inside = (deck_x >= x0) & (deck_x <= x1) & (deck_y >= y0) & (deck_y <= y1) & gemini_cut.diamond()
	deck[~inside] = 0
	bollards(deck, pier_bollards(axis))
	lift = top - PIER_DECK
	drawn = deck != 0
	cell[lift:lift + deck.shape[0]][drawn] = deck[drawn]
	return trim(cell, -31, -top)


def pier_end(axis: str) -> Sprite:
	"""The slab's end face at a pier's tip on the camera's side (SW along X, SE along Y), drawn only where the pier
	ends over water, since between two pier tiles it would show across the next deck. Offsets as pier()'s."""
	image = Image.new("L", (64, 31 + PIER_DECK + 4), 0)
	pen = ImageDraw.Draw(image)
	x0, x1, y0, y1 = pier_frame(axis)
	slab = PIER_DECK - PIER_SLAB
	if axis == "x":
		face = [pier_at(x1, y0, slab), pier_at(x1, y1, slab), pier_at(x1, y1, PIER_DECK + 1), pier_at(x1, y0, PIER_DECK + 1)]
		fill = WALL_LIT
	else:
		face = [pier_at(x0, y1, slab), pier_at(x1, y1, slab), pier_at(x1, y1, PIER_DECK + 1), pier_at(x0, y1, PIER_DECK + 1)]
		fill = WALL_SHADED
	pen.polygon(face, fill=fill)
	return trim(np.asarray(image).copy(), -31, -(PIER_DECK + 2))


def sprites() -> dict[str, Sprite]:
	colours = palette()
	out: dict[str, Sprite] = {"port_ground": (concrete(colours), -31, 0)}
	for side in SIDES:
		out[f"quay_{side}"] = quay_deck(side, colours)
	for side in ("se", "sw"):
		out[f"wall_{side}"] = wall(side, colours)
	for axis in ("x", "y"):
		out[f"pier_ground_{axis}"] = pier_ground(axis, colours)
		out[f"pier_{axis}"] = pier(axis, colours)
		out[f"pier_end_{axis}"] = pier_end(axis)
	return out


if __name__ == "__main__":
	cut = sprites()
	(ART / "decks").mkdir(parents=True, exist_ok=True)
	write_sheet("decks", cut, palette())
	print(json.dumps({name: [cell.shape[1], cell.shape[0], xoffs, yoffs] for name, (cell, xoffs, yoffs) in cut.items()}))
