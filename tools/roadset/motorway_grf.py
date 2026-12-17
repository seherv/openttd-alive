# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""Build motorway.grf, which jgrpp loads at SPR_MOTORWAY_BASE: every piece of the picked cut in the slots the engine
indexes.

`uv run motorway_grf.py [checkout]` writes <checkout>/media/baseset/motorway/ (sheets and nfo) and, through grfcodec,
<checkout>/media/baseset/motorway.grf. The checkout is jgrpp/ unless a worktree is named. `slots()` lays out the
pieces as SPR_MOTORWAY_* in table/sprites.h and the piece choice in motorway.cpp index them, so all three change
together. The one-way arrows motorway_arrows.py draws follow the pieces, at SPR_MOTORWAY_ARROWS, then the diagonal
pieces' arrows piece_arrows.py draws, at SPR_MOTORWAY_PIECE_ARROWS, then their cuts motorway_pieces.py paints, at
SPR_MOTORWAY_PIECE_CASTS with their table in table/motorway_piece_casts.h, and last the Ramp tool's icon and cursor from
ramp_icon.py, at SPR_IMG_MOTORWAY_RAMP. A slot whose piece tile_pieces never picks,
such as a median band with a shoulder's feature, holds the plain band or lanes instead.
"""
import argparse
from pathlib import Path

from PIL import Image

from junction_sprites import PALETTE_SOURCE, ROOT
from grf_sheets import Zoomed, write_grf
from motorway_arrows import load_arrows
from motorway_pieces import casts, header, lopsided_slots
from motorway_sprites import CUT, load_cut
from piece_arrows import motorway_piece_arrows
from half_piece_sprites import ARROW_COLUMNS, cursor, normal_only
from ramp_icon import ramp_icon
from motorway_tiles import (
	BAND_FEATURES,
	DIRS,
	EDGES,
	ENDS,
	GANTRY_PARTS,
	Arc,
	Band,
	BendLanes,
	Deck,
	Edge,
	Gantry,
	Inside,
	Lanes,
	Piece,
	Ramp,
	dead_end_bands,
	dead_end_lanes,
	long_peel_pieces,
)

# A band end's features in slot order, after the plain band, on flat ground and on a slope.
SLOPED_FEATURES = ("taper", "bridge")
# Each bend's arms by its road bits' value, as RoadBits orders them: NW|SW, SW|SE, NW|NE, SE|NE.
BENDS = (("sw", "nw"), ("se", "sw"), ("ne", "nw"), ("ne", "se"))


def straight_lanes(axis: str) -> list[Piece]:
	"""An axis' 18 lane slots: on flat ground the plain lanes, a fade to road at each end, a narrowing to a bridge at
	each and the 7 with a dead end (dead_end_lanes), then on each slope the plain lanes and a narrowing to a bridge at
	each end."""
	pieces: list[Piece] = [
		Lanes(axis),
		Lanes(axis, fade_low=True),
		Lanes(axis, fade_high=True),
		Lanes(axis, bridge_low=True),
		Lanes(axis, bridge_high=True),
		*dead_end_lanes(axis),
	]
	for slope in ENDS[axis]:
		pieces += [Lanes(axis, slope), Lanes(axis, slope, bridge_low=True), Lanes(axis, slope, bridge_high=True)]
	return pieces


def straight_edge(axis: str, edge: str) -> list[Piece]:
	"""One long edge's 50 slots: each kind plain, then with one feature at the low end or the high end, then the 13 with
	a dead end (dead_end_bands), and last the ramp and merge openings."""
	bands = []
	for kind in ("M", "S"):
		bands.append(Band(kind))
		bands += [Band(kind, low=feature) for feature in BAND_FEATURES]
		bands += [Band(kind, high=feature) for feature in BAND_FEATURES]
		bands += dead_end_bands(kind)
	bands += [Band("S", ramp=True), Band("S", ramp=True, merge=True)]
	return [Edge(axis, None, edge, band) for band in bands]


def sloped_edges(axis: str) -> list[Piece]:
	"""An axis' sloped edges, 10 a slope and edge: each kind plain then with a slope's feature at the low end or the high
	end."""
	bands = []
	for kind in ("M", "S"):
		bands.append(Band(kind))
		bands += [Band(kind, low=feature) for feature in SLOPED_FEATURES]
		bands += [Band(kind, high=feature) for feature in SLOPED_FEATURES]
	return [Edge(axis, slope, edge, band) for slope in ENDS[axis] for edge in EDGES[axis] for band in bands]


def bend(arms: tuple[str, str]) -> list[Piece]:
	arcs = [Arc(arms, (first, second)) for first in ("M", "S") for second in ("M", "S")]
	return [BendLanes(arms), *arcs, Inside(arms, "M"), Inside(arms, "S")]


def slots() -> list[Piece]:
	"""Every piece in its sprite's slot: the straights' lanes, flat edges and sloped edges, each by axis, then the
	bends, the bridge decks and ramps, the gantries and the long peels."""
	pieces: list[Piece] = []
	for axis in ("x", "y"):
		pieces += straight_lanes(axis)
	for axis in ("x", "y"):
		for edge in EDGES[axis]:
			pieces += straight_edge(axis, edge)
	for axis in ("x", "y"):
		pieces += sloped_edges(axis)
	for arms in BENDS:
		pieces += bend(arms)
	pieces += [Deck("x"), Deck("y")]
	pieces += [Ramp(direction) for direction in DIRS]
	pieces += [Gantry(flow, part) for flow in DIRS for part in GANTRY_PARTS]
	pieces += long_peel_pieces()
	return pieces


def plain(piece: Piece) -> Piece:
	"""The plain band or lanes that stand in for a piece the cut lacks, with the piece's dead ends kept."""
	if isinstance(piece, Edge):
		low, high = (feature if feature == "dead" else None for feature in (piece.band.low, piece.band.high))
		return Edge(piece.axis, piece.slope, piece.edge, Band(piece.band.kind, low=low, high=high))
	if isinstance(piece, Lanes):
		return Lanes(piece.axis, piece.slope, dead_low=piece.dead_low, dead_high=piece.dead_high)
	return piece


def count_header(count: int) -> str:
	"""table/motorway_sprite_count.h, which sizes motorway.grf's range in table/sprites.h."""
	return f"""/* Written by tools/roadset/motorway_grf.py. Rerun it, never edit this file. */

#ifndef TABLE_MOTORWAY_SPRITE_COUNT_H
#define TABLE_MOTORWAY_SPRITE_COUNT_H

/** Sprites in motorway.grf. */
static const uint16_t MOTORWAY_SPRITE_COUNT = {count};

#endif /* TABLE_MOTORWAY_SPRITE_COUNT_H */
"""


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("checkout", nargs="?", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout or worktree to write into")
	args = parser.parse_args()
	baseset = args.checkout.resolve() / "media/baseset"
	if not baseset.is_dir():
		raise SystemExit(f"{baseset} is no jgrpp base set folder")
	grf = baseset / "motorway.grf"
	cut = load_cut(CUT)
	items: list[Zoomed] = []
	for piece in slots():
		sprite = cut.get(piece.name()) or cut.get(plain(piece).name())
		if sprite is None:
			raise SystemExit(f"cut_{CUT} has no {piece.name()}")
		items.append(sprite)
	items += load_arrows()
	items += motorway_piece_arrows()
	lopsided = lopsided_slots()
	if lopsided:
		raise SystemExit(f"pairings where only one side draws as a pair (row, variant, partner row): {lopsided}")
	piece_casts, rows, tables = casts()
	items += piece_casts
	icon = ramp_icon()
	items += [normal_only(icon, 0, 0), normal_only(cursor(icon, ARROW_COLUMNS, 11), 0, 0)]
	casts_header = header(rows, tables, len(piece_casts))
	(args.checkout.resolve() / "src/table/motorway_piece_casts.h").write_text(casts_header)
	palette = Image.open(PALETTE_SOURCE).getpalette()
	if palette is None:
		raise SystemExit(f"{PALETTE_SOURCE} has no palette")
	write_grf(items, palette, grf, baseset / "motorway", stem="motorway", writer="motorway_grf.py")
	(args.checkout.resolve() / "src/table/motorway_sprite_count.h").write_text(count_header(len(items)))
	print(f"{len(items)} sprites from cut_{CUT} written to {grf}")


if __name__ == "__main__":
	main()
