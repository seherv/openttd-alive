"""Build coverage_marks.grf, the coverage view's ground wash and outline edges jgrpp loads at SPR_COVERAGE_MARKS_BASE.

`uv run --with pillow coverage_marks.py` writes <jgrpp>/media/baseset/coverage_marks/ (sheets and nfo) and, through
grfcodec, <jgrpp>/media/baseset/coverage_marks.grf (REDESIGN.md Coverage view, Quieter look). For each of the 19 slopes
in SlopeToSpriteOffset order: a dot wash over the whole tile, then after all washes each slope's 4 edge lines in
DiagDirection order (NE, SE, SW, NW), then the same edge lines dashed. Drawn in grey indices that the selection and zoning recolours both remap, so
either can tint them. Sprites sit on the tile's ground point with no z offset. Each zoom-out level gets its own sprites,
since the engine's halving would turn the dot lattice into stripes. Zoomed in, the engine doubles the normal ones.
`--jgrpp <dir>` picks the checkout, jgrpp/ by default. `--check <decoded nfo>` compares the normal-zoom shapes with
the base set's selection sprites 752 to 770, decoded by `grfcodec -d`.
"""
import argparse
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]

RIM = 10  # an edge line's outer row, the darkest grey the zoning recolours map, since they drop index 9
CORE = 13  # an edge line's inner row
DOT = 13
LINE_ROWS = 2  # an edge line's thickness in screen rows at any zoom
DASH = 4  # a dashed edge's dash and gap length along screen x, in normal-zoom pixels
ZOOMS = [("normal", 1), ("zo2", 2), ("zo4", 4), ("zo8", 8)]

# Corner bits W, S, E, N as in Slope, and the corner a steep slope raises twice, by sprite offset 15 to 18.
STEEP = {15: (0b1101, "N"), 16: (0b0111, "S"), 17: (0b1011, "W"), 18: (0b1110, "E")}
CORNER_BITS = {"W": 1, "S": 2, "E": 4, "N": 8}

NFO_HEADER = """// Written by tools/coverage_marks/coverage_marks.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


@dataclass
class Sprite:
	"""One zoom level's pixels by (x, y) relative to the ground point, in that zoom's pixels."""
	pixels: dict[tuple[int, int], int]

	def bounds(self) -> tuple[int, int, int, int]:
		xs = [x for x, _ in self.pixels]
		ys = [y for _, y in self.pixels]
		return min(xs), min(ys), max(xs), max(ys)


def corner_heights(offset: int) -> dict[str, int]:
	"""Each corner's height in levels above the tile's lowest corner."""
	bits, steep = STEEP.get(offset, (offset, None))
	heights = {name: 1 if bits & bit else 0 for name, bit in CORNER_BITS.items()}
	if steep is not None:
		heights[steep] = 2
	return heights


def corners(offset: int) -> dict[str, tuple[float, float]]:
	"""Screen corners in normal-zoom pixels from the ground point, matching the base set's ground and selection sprites."""
	h = corner_heights(offset)
	return {
		"N": (0.5, -1 - 8 * h["N"]),
		"E": (32.5, 15 - 8 * h["E"]),
		"S": (0.5, 31 - 8 * h["S"]),
		"W": (-31.5, 15 - 8 * h["W"]),
	}


# Each edge as its two corners, in DiagDirection order, and whether the tile lies below it on screen.
EDGES = [("N", "E", True), ("E", "S", False), ("S", "W", False), ("W", "N", True)]


def inside(point: tuple[float, float], quad: list[tuple[float, float]]) -> bool:
	"""Whether @p point is in the convex quad, boundary included, with the corners in screen clockwise order."""
	px, py = point
	for (ax, ay), (bx, by) in zip(quad, quad[1:] + quad[:1]):
		if (bx - ax) * (py - ay) - (by - ay) * (px - ax) < -1e-9:
			return False
	return True


def edge_depth(point: tuple[float, float], a: tuple[float, float], b: tuple[float, float], below: bool) -> float | None:
	"""Vertical distance from the edge a-b into the tile at @p point, or None outside the edge's span."""
	px, py = point
	(ax, ay), (bx, by) = sorted([a, b])
	if px < ax or px >= bx:
		return None
	line_y = ay + (by - ay) * (px - ax) / (bx - ax)
	return py - line_y if below else line_y - py


def tile_samples(offset: int, scale: int):
	"""Yields each pixel of the tile shape at zoom divisor @p scale with its centre in normal-zoom pixels."""
	c = corners(offset)
	quad = [c["N"], c["E"], c["S"], c["W"]]
	low_x = int(min(x for x, _ in quad) // scale) - 1
	high_x = int(max(x for x, _ in quad) // scale) + 1
	low_y = int(min(y for _, y in quad) // scale) - 1
	high_y = int(max(y for _, y in quad) // scale) + 1
	half = (scale - 1) / 2
	for v in range(low_y, high_y + 1):
		for u in range(low_x, high_x + 1):
			centre = (u * scale + half, v * scale + half)
			if inside(centre, quad):
				yield u, v, centre


def wash(offset: int, scale: int) -> Sprite:
	"""Dots one pixel in four on a lattice along the tile edges' 2:1 lines, aligned on screen across tiles."""
	return Sprite({(u, v): DOT for u, v, _ in tile_samples(offset, scale) if (u - 2 * v) % 4 == 0})


def edge(offset: int, scale: int, direction: int, dashed: bool = False) -> Sprite:
	"""The band just inside one tile edge, rim grey on the outer row and core grey on the inner, in dashes when @p dashed."""
	c = corners(offset)
	first, second, below = EDGES[direction]
	pixels = {}
	for u, v, centre in tile_samples(offset, scale):
		depth = edge_depth(centre, c[first], c[second], below)
		if depth is None:
			continue
		# Dashes count from the ground point, whose x steps by whole tile halves, so they line up across tiles.
		if dashed and (u * scale // DASH) % 2 == 1:
			continue
		row = int((depth + 0.5) // scale)
		if 0 <= row < LINE_ROWS:
			pixels[(u, v)] = RIM if row == 0 else CORE
	return Sprite(pixels)


def all_sprites(scale: int) -> list[Sprite]:
	washes = [wash(offset, scale) for offset in range(19)]
	edges = [edge(offset, scale, direction) for offset in range(19) for direction in range(4)]
	dashes = [edge(offset, scale, direction, dashed=True) for offset in range(19) for direction in range(4)]
	return washes + edges + dashes


def write_grf(palette: list[int], jgrpp: Path) -> None:
	gap = 2
	per_row = 10
	source_dir = jgrpp / "media/baseset/coverage_marks"
	source_dir.mkdir(parents=True, exist_ok=True)
	lines: dict[int, list[str]] = {}
	for zoom, scale in ZOOMS:
		sprites = all_sprites(scale)
		cell_w = max(s.bounds()[2] - s.bounds()[0] + 1 for s in sprites) + gap
		cell_h = max(s.bounds()[3] - s.bounds()[1] + 1 for s in sprites) + gap
		rows = (len(sprites) + per_row - 1) // per_row
		sheet = Image.new("P", (gap + per_row * cell_w, gap + rows * cell_h), 0)
		sheet.putpalette(palette)
		name = "coverage_marks.png" if scale == 1 else f"coverage_marks_{zoom}.png"
		for number, sprite in enumerate(sprites):
			left, top, right, bottom = sprite.bounds()
			x = gap + (number % per_row) * cell_w
			y = gap + (number // per_row) * cell_h
			for (u, v), index in sprite.pixels.items():
				sheet.putpixel((x + u - left, y + v - top), index)
			lead = f"{number:5}" if scale == 1 else "    |"
			size = f"{right - left + 1:4} {bottom - top + 1:4} {left:4} {top:4}"
			lines.setdefault(number, []).append(f"{lead} sprites/{name} 8bpp {x:4} {y:4} {size} {zoom}")
		sheet.save(source_dir / name)
	body = "\n".join(line for number in sorted(lines) for line in lines[number])
	(source_dir / "coverage_marks.nfo").write_text(NFO_HEADER + body + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		grfcodec = ["grfcodec", "-e", "-g", "2", "coverage_marks.grf"]
		subprocess.run(grfcodec, cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "coverage_marks.grf", jgrpp / "media/baseset/coverage_marks.grf")


def check(nfo: Path) -> None:
	"""Prints, per slope, the pixels where the normal tile shape and the base set's selection sprite, filled, disagree."""
	sheets: dict[str, Image.Image] = {}
	for line in nfo.read_text(errors="replace").splitlines():
		fields = line.split()
		if len(fields) < 9 or not fields[0].isdigit() or not 752 <= int(fields[0]) <= 770 or "png" not in fields[1]:
			continue
		number, path = int(fields[0]), nfo.parent.parent / fields[1]
		x, y, w, h, xrel, yrel = (int(f) for f in fields[3:9])
		sheet = sheets.setdefault(str(path), Image.open(path))
		band = {(i + xrel, j + yrel - 7) for i in range(w) for j in range(h) if sheet.getpixel((x + i, y + j))}
		offset = number - 752
		ours = {(u, v) for u, v, _ in tile_samples(offset, 1)}
		only_ours, only_base = len(ours - row_filled(band)), len(row_filled(band) - ours)
		print(f"slope {offset:2}: {len(ours)} px, only ours {only_ours}, only base {only_base}")


def row_filled(pixels: set[tuple[int, int]]) -> set[tuple[int, int]]:
	"""@p pixels with each row filled between its ends, since a tile's shape has no gaps along a screen row."""
	rows: dict[int, list[int]] = {}
	for x, y in pixels:
		rows.setdefault(y, []).append(x)
	return {(x, y) for y, xs in rows.items() for x in range(min(xs), max(xs) + 1)}


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="jgrpp checkout to write the sheets and grf into")
	parser.add_argument("--check", type=Path, help="decoded base set nfo to compare the shapes with")
	args = parser.parse_args()
	if args.check:
		check(args.check)
		return
	palette_source = args.jgrpp / "media/baseset/openttd/roadstops.png"
	palette = Image.open(palette_source).getpalette()
	if palette is None:
		raise SystemExit(f"{palette_source} has no palette")
	write_grf(palette, args.jgrpp)


if __name__ == "__main__":
	main()
