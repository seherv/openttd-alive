"""Diagonal road sprites for bends spread across a joint (DESIGN.md Diagonal roads, Look feedback).

A piece's V end comes from its bent centreline (half_piece_curve.py bend_path). The spread ends into a straight road
are half_piece_sprites.py's, in the shipped END_COMBOS slots, and their cut on the straight's tile is a cast
(road_bends.py).
A square end, where no bend spreads, draws the run-on piece with its band narrowed to the stock arm's at that edge.
`uv run --with numpy --with pillow --with scipy bend_sprites.py [--preview <png>]` lists the lamps moved off the road, runs every
join check (bend_seams.py) and draws every normal zoom sprite at 4 times size.
"""
import argparse
from functools import cache
from pathlib import Path

import numpy as np
from PIL import Image

import half_piece_sprites
from half_piece_sprites import (CLEAR, GRASS_GROUND, LABEL_GROUND, ROADSIDES, TRACKS, Points, Zoomed,
	stock)
from road_scene import half_piece, paint_road
from junction_sprites import PALETTE_SOURCE
from strip_spills import OPEN_FARS, open_line

# OpenGFX's flat snow ground (SPR_FLAT_SNOW_DESERT_TILE), the snow road's verge.
SNOW_GROUND = 4550


def sample_tile(source: np.ndarray, tile_x: Points, tile_y: Points) -> np.ndarray:
	"""A flat tile sprite's pixel at tile point (@p tile_x, @p tile_y), or nearer the middle where that falls off the
	tile's diamond."""

	def at(x: Points, y: Points) -> np.ndarray:
		row = np.clip(np.rint(x + y - 1), 0, source.shape[0] - 1).astype(int)
		column = np.clip(np.rint(31.5 + 2 * (y - x)), 0, source.shape[1] - 1).astype(int)
		return source[row, column]

	exact = at(np.clip(tile_x, 0, 16), np.clip(tile_y, 0, 16))
	return np.where(exact == CLEAR, at(np.clip(tile_x, 0.5, 15.5), np.clip(tile_y, 0.5, 15.5)), exact)


@cache
def plain_ground(roadside: str, labels: bool) -> np.ndarray:
	"""OpenGFX's flat ground beside a road on @p roadside, snow for snow and grass otherwise, or with @p labels its
	LABEL_GROUND class."""
	image = np.array(stock()[SNOW_GROUND if roadside == "snow" else GRASS_GROUND][0])
	return np.where(image != CLEAR, LABEL_GROUND, CLEAR).astype(np.uint8) if labels or half_piece_sprites.LABELS_EVERYWHERE else image


def v_ends(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""SPR_ROAD_HALF_PIECE_V: per track from TRACK_UPPER, the piece with its first end then its second spread into a V,
	or with @p strip its pavement strip."""
	return [half_piece(track, ("v", "diagonal") if end == 0 else ("diagonal", "v"), roadside, strip=strip)
		for track in TRACKS for end in (0, 1)]


def square_ends(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""SPR_ROAD_HALF_PIECE_SQUARE: per track from TRACK_UPPER, the run-on piece with its first end then its second
	square, its band tapered there to the stock arm's (half_piece_sprites.py taper_across), or with @p strip its
	pavement strip."""
	return [half_piece(track, ("square", "diagonal") if end == 0 else ("diagonal", "square"), roadside, strip=strip)
		for track in TRACKS for end in (0, 1)]


def open_ends(roadside: str, strip: bool = False) -> list[Zoomed]:
	"""SPR_ROAD_HALF_PIECE_OPEN: per other end in OPEN_FARS, per track from TRACK_UPPER, the piece ending open at its
	first, then its second end (strip_spills.py open_line), or with @p strip its pavement strip and apron."""
	return [paint_road(open_line(track, end, far), roadside, f"{track} open at {end}, {far}", strip=strip)
		for far in OPEN_FARS for track in TRACKS for end in (0, 1)]


def bend_sprites() -> list[Zoomed]:
	"""The sprites after the shipped diagonal ones, in slot order: V ends of each ROADSIDES."""
	return [sprite for roadside in ROADSIDES for sprite in v_ends(roadside)]


def preview(items: list[Zoomed], out: Path) -> None:
	"""Every normal zoom sprite at 4 times size on a blue ground, 8 a row."""
	palette = Image.open(PALETTE_SOURCE).getpalette()
	cell = 72
	sheet = Image.new("P", (cell * 8, cell * ((len(items) + 7) // 8)), 0)
	for n, item in enumerate(items):
		image, xoffs, yoffs = item[1]
		mask = Image.fromarray(np.where(np.array(image) != CLEAR, 255, 0).astype(np.uint8), "L")
		sheet.paste(image, (cell * (n % 8) + 36 + xoffs, cell * (n // 8) + 20 + yoffs), mask)
	sheet.putpalette(palette)
	sheet.convert("RGB").resize((sheet.width * 4, sheet.height * 4), Image.Resampling.NEAREST).save(out)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--preview", type=Path, help="png to draw every normal zoom sprite into")
	args = parser.parse_args()
	items = [*bend_sprites(), *(sprite for roadside in ROADSIDES for sprite in square_ends(roadside))]
	print(f"{len(items)} sprites")
	if args.preview:
		preview(items, args.preview)
	# Imported here, since bend_seams composites this module's sprites.
	from bend_seams import check, check_spots
	misplaced = check_spots()
	for name, kind, spot, moved in misplaced:
		print(f"{name}: the {kind} at {spot} stands off the road's pavement strip, fits at {moved}")
	if check() or misplaced:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
