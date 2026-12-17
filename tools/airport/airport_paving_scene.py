"""A test airport's paving and taxiway lines over OpenGFX grass, each tile's layers picked as the engine's
airport_look.cpp picks them, to judge the strip at game scale before a build (airport_paving.py scene)."""
import os
from dataclasses import dataclass
from pathlib import Path

import airport_marks
import gemini_cut
import numpy as np

from airport_art import palette
from airport_paving import (
	HALF_TRACKS,
	STEPS,
	TRACK_EDGES,
	TURNS,
	left90,
	paving_sprites,
	right90,
)
from airport_pieces import STAND_SIDES
from airport_scene import Scene, grass, two_zooms

Tile = tuple[int, int]


@dataclass(frozen=True)
class Piece:
	"""A modular airport piece: its kind, its DiagDirection, and its half-tile track when diagonal."""
	kind: str
	direction: int = 0
	track: int | None = None


def has_edge(piece: Piece, edge: int) -> bool:
	"""AirportPieceHasEdge."""
	if piece.track is not None:
		return edge in TRACK_EDGES[piece.track]
	if piece.kind in ("runway", "taxiway"):
		return True
	if piece.kind == "stand":
		return edge == (piece.direction + 2) % 4
	if piece.kind in ("hangar", "fuel"):
		return edge == piece.direction
	return False


def beside(tile: Tile, side: int) -> Tile:
	return tile[0] + STEPS[side][0], tile[1] + STEPS[side][1]


class Airport:
	def __init__(self, pieces: dict[Tile, Piece]) -> None:
		self.pieces = pieces

	def straight(self, tile: Tile) -> bool:
		piece = self.pieces.get(tile)
		return piece is not None and piece.track is None

	def is_kind(self, tile: Tile, kind: str) -> bool:
		"""IsPieceOfStation: diagonal pieces count too."""
		piece = self.pieces.get(tile)
		return piece is not None and piece.kind == kind

	def is_arm(self, tile: Tile, side: int) -> bool:
		other = self.pieces.get(beside(tile, side))
		return other is not None and has_edge(self.pieces[tile], side) and has_edge(other, (side + 2) % 4)

	def arms(self, tile: Tile) -> list[bool]:
		"""GetTaxiArms."""
		arms = [self.is_arm(tile, side) for side in range(4)]
		for side in range(4):
			runway = beside(tile, side)
			if not arms[side] or not self.is_kind(runway, "runway"):
				continue
			crossing = self.is_kind(beside(runway, side), "taxiway")
			if arms[left90(side)] and arms[right90(side)] and not crossing:
				arms[side] = False
		return arms

	def layers(self, tile: Tile) -> list[str]:
		"""The paving layers of a straight taxiway tile, as GetTaxiwayShape and DrawTaxiwayPaving pick them."""
		arms = self.arms(tile)
		state = []
		for side in range(4):
			other = self.pieces.get(beside(tile, side))
			if arms[side] and other is not None and other.track is not None:
				far = next(edge for edge in TRACK_EDGES[other.track] if edge != (side + 2) % 4)
				state.append("bend_" + TURNS[1 if far == right90(side) else 0])
			elif arms[side]:
				state.append("arm" if other is not None and other.kind == "taxiway" else "throat")
			elif other is not None and other.track is None:
				state.append("band")
			else:
				state.append("none")
		joined = [s in ("arm", "throat") for s in state]
		paved = [s in ("arm", "throat", "band") for s in state]
		fills = []
		for corner in range(4):
			a, b = (corner + 2) % 4, right90(corner)
			across = beside(beside(tile, a), b)
			fills.append(paved[a] and paved[b] and self.straight(across))
		turn = self.corner(arms, state)
		names = []
		if turn is not None and not fills[turn] and "band" not in state:
			names.append(f"taxi_curve_{STAND_SIDES[turn]}")
		else:
			turn = None
			names.append("taxi_hub")
			names += [f"taxi_arm_{STAND_SIDES[side]}" for side in range(4) if joined[side]]
		names += [f"taxi_bend_{STAND_SIDES[side]}_{state[side].removeprefix('bend_')}" for side in range(4) if state[side].startswith("bend")]
		names += [f"taxi_flare_{STAND_SIDES[side]}" for side in range(4) if state[side] == "throat"]
		names += [f"taxi_band_{STAND_SIDES[side]}" for side in range(4) if state[side] == "band"]
		for corner in range(4):
			a, b = (corner + 2) % 4, right90(corner)
			if fills[corner]:
				names.append(f"taxi_fill_{STAND_SIDES[corner]}")
			elif joined[a] and joined[b] and turn is None:
				names.append(f"taxi_fillet_{STAND_SIDES[corner]}")
		return names

	@staticmethod
	def corner(arms: list[bool], state: list[str]) -> int | None:
		"""GetTaxiCorner: the frame of a turn between exactly two arms at right angles, neither onto a diagonal piece."""
		if sum(arms) != 2 or any(s.startswith("bend") for s in state):
			return None
		for d in range(4):
			if arms[(d + 2) % 4] and arms[right90(d)]:
				return d
		return None

	def diagonal_layers(self, tile: Tile) -> list[str]:
		track = self.pieces[tile].track
		assert track is not None
		names = []
		capped = False
		for end, edge in enumerate(TRACK_EDGES[track]):
			if not self.is_arm(tile, edge):
				capped = True
				continue
			other = self.pieces[beside(tile, edge)]
			names.append(f"diag_{HALF_TRACKS[track]}_{end}_{'straight' if other.track is not None else 'bend'}")
		if capped:
			names.append(f"diag_cap_{HALF_TRACKS[track]}")
		return names


def mark_pixels(mark: airport_marks.GroundMark) -> np.ndarray:
	"""A yellow mark's normal zoom pixels on a flat tile cell."""
	cell = np.zeros((gemini_cut.GROUND_H, 64), np.uint8)
	for (x, y), index in airport_marks.render(mark, 1.0, 3).pixels.items():
		if 0 <= y < gemini_cut.GROUND_H and 0 <= x + 31 < 64:
			cell[y, x + 31] = index
	return cell


def taxi_marks(airport: Airport, tile: Tile) -> list[airport_marks.GroundMark]:
	piece = airport.pieces[tile]
	yellow = airport_marks.YELLOW
	if piece.track is not None:
		marks = []
		for end, edge in enumerate(TRACK_EDGES[piece.track]):
			if airport.is_arm(tile, edge):
				bent = airport.pieces[beside(tile, edge)].track is None
				marks.append(airport_marks.GroundMark(0, yellow, airport_marks.diagonal_taxi(piece.track, end, bent), mask=piece.track))
		return marks
	arms = airport.arms(tile)
	state = ["bend" if arms[s] and airport.pieces[beside(tile, s)].track is not None else "" for s in range(4)]
	turn = Airport.corner(arms, state)
	if turn is not None:
		return [airport_marks.GroundMark(0, yellow, airport_marks.taxi_curve(turn))]
	marks = []
	for side in range(4):
		if not arms[side]:
			continue
		other = airport.pieces[beside(tile, side)]
		if other.track is None:
			marks.append(airport_marks.GroundMark(side, yellow, airport_marks.taxi_arm()))
			continue
		far = next(edge for edge in TRACK_EDGES[other.track] if edge != (side + 2) % 4)
		marks.append(airport_marks.GroundMark(0, yellow, airport_marks.taxi_bend(side, 1 if far == right90(side) else 0)))
	return marks


def test_airport() -> dict[Tile, Piece]:
	"""A runway with a parallel taxiway turning onto it, a crossing, a taxiway hard beside the runway, a lane of stands
	joined by a link, a hangar and fuel farm, a 3 by 2 apron of taxiway tiles and two diagonal links bending both ways."""
	pieces: dict[Tile, Piece] = {}
	for y in range(14):
		pieces[(10, y)] = Piece("runway", 1)
	for y in range(1, 13):
		pieces[(8, y)] = Piece("taxiway")
	pieces[(9, 1)] = pieces[(9, 12)] = pieces[(9, 8)] = Piece("taxiway")
	for y in range(3, 9):
		pieces[(11, y)] = Piece("taxiway")
	for y in range(3, 8):
		pieces[(6, y)] = Piece("taxiway")
		pieces[(5, y)] = Piece("stand", 0)
	pieces[(7, 5)] = Piece("taxiway")
	pieces[(6, 8)] = Piece("hangar", 3)
	pieces[(6, 2)] = Piece("fuel", 1)
	for x in (6, 7):
		for y in (10, 11, 12):
			pieces[(x, y)] = Piece("taxiway")
	# Diagonal links, each between two straight taxiways: across the screen bending right, down it bending right, and
	# across it bending left.
	for tile in ((1, 20), (2, 20), (5, 18), (6, 18), (8, 16), (8, 17), (10, 20), (10, 21), (1, 23), (2, 23), (5, 25), (6, 25)):
		pieces[tile] = Piece("taxiway")
	for tile, track in (((3, 20), 0), ((3, 19), 1), ((4, 19), 0), ((4, 18), 1)):
		pieces[tile] = Piece("taxiway", track=track)
	for tile, track in (((8, 18), 2), ((9, 18), 3), ((9, 19), 2), ((10, 19), 3)):
		pieces[tile] = Piece("taxiway", track=track)
	for tile, track in (((3, 23), 3), ((3, 24), 2), ((4, 24), 3), ((4, 25), 2)):
		pieces[tile] = Piece("taxiway", track=track)
	return pieces


def render() -> np.ndarray:
	airport = Airport(test_airport())
	art = paving_sprites()
	lawn = grass()
	scene = Scene()
	xs = [x for x, _ in airport.pieces]
	ys = [y for _, y in airport.pieces]
	for x in range(min(xs) - 1, max(xs) + 2):
		for y in range(min(ys) - 1, max(ys) + 2):
			scene.ground((x, y), lawn)
	for tile, piece in airport.pieces.items():
		if piece.kind == "taxiway":
			names = airport.diagonal_layers(tile) if piece.track is not None else airport.layers(tile)
			cell = lawn[0].copy()
			for name in names:
				layer = art[name][0]
				cell[layer != 0] = layer[layer != 0]
			for mark in taxi_marks(airport, tile):
				paint = mark_pixels(mark)
				cell[paint != 0] = paint[paint != 0]
			scene.ground(tile, (cell, -31, 0))
		elif piece.kind == "runway":
			scene.ground(tile, art["runway"])
		else:
			scene.ground(tile, art["apron"])
	return scene.render()


def write(out: Path) -> None:
	if "INDSETS_WORK" not in os.environ:
		raise SystemExit("set INDSETS_WORK to the art scratch folder, which holds the decoded OpenGFX grass")
	gemini_cut.save(two_zooms(render()), palette(), out)
