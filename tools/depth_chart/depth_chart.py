"""Build depth_chart.grf, the depth view's band recolours and soundings jgrpp loads at SPR_DEPTH_CHART_BASE.

`uv run --with pillow tools/depth_chart/depth_chart.py` writes <jgrpp>/media/baseset/depth_chart/ (sheets and nfo) and,
through grfcodec, <jgrpp>/media/baseset/depth_chart.grf (docs/water-depth-code.md Depth view). In order: a recolour
per band (flats, shallow, medium, deep) that turns every water index into the band's chart colour mixed 65% over open
water, a recolour that turns the coverage edge lines' inner row dark and drops their outer row, then the soundings 0
to 25 m in dark figures, then in light ones. A sounding sits centred on a flat tile's middle. The zoomed-out sheets
keep the normal pixel size, so a figure reads the same at 2x and 4x out. `--jgrpp <dir>` picks the checkout, jgrpp/
by default.
"""
import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]

BANDS = [(226, 222, 178), (170, 212, 230), (96, 150, 210), (38, 70, 140)]
BAND_SHARE = 0.65
WATER_INDICES = range(245, 255)
WATER_BODY = range(245, 250)  # the open water shades, without the ripple highlights
FIRST_HUE = 24  # indices below are greys and steel greys, which read as paving on a river
EDGE_DARK = (30, 30, 40)
EDGE_RIM = 10  # coverage_marks.py's outer row of an edge line, every other pixel
EDGE_CORE = 13  # its inner row, a solid 2:1 line
FIGURE_DARK = (20, 20, 24)
FIGURE_LIGHT = (236, 236, 230)
SOUNDINGS = 26
# Tile middle below the ground point, in each zoom's own pixels.
ZOOMS = [("normal", 16), ("zo2", 8), ("zo4", 4)]

DIGITS = {
	"0": [".##.", "#..#", "#..#", "#..#", "#..#", ".##."],
	"1": [".#..", "##..", ".#..", ".#..", ".#..", "###."],
	"2": [".##.", "#..#", "...#", "..#.", ".#..", "####"],
	"3": ["###.", "...#", ".##.", "...#", "...#", "###."],
	"4": ["#..#", "#..#", "####", "...#", "...#", "...#"],
	"5": ["####", "#...", "###.", "...#", "...#", "###."],
	"6": [".##.", "#...", "###.", "#..#", "#..#", ".##."],
	"7": ["####", "...#", "..#.", "..#.", ".#..", ".#.."],
	"8": [".##.", "#..#", ".##.", "#..#", "#..#", ".##."],
	"9": [".##.", "#..#", "#..#", ".###", "...#", ".##."],
}

NFO_HEADER = """// Written by tools/depth_chart/depth_chart.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def nearest(palette: list[int], colour: tuple[float, ...], first: int = 1) -> int:
	"""The closest palette index from @p first on that never animates and is not transparent."""
	best_index, best_distance = first, float("inf")
	for index in range(first, 215):
		r, g, b = palette[3 * index:3 * index + 3]
		distance = (r - colour[0]) ** 2 + (g - colour[1]) ** 2 + (b - colour[2]) ** 2
		if distance < best_distance:
			best_index, best_distance = index, distance
	return best_index


def recolour_line(number: int, table: list[int]) -> str:
	rows = [" ".join(f"{value:02X}" for value in table[start:start + 32]) for start in range(0, 256, 32)]
	return f"{number:5} * 257\t 00 " + "\n\t ".join(rows)


def band_table(palette: list[int], band: tuple[int, int, int]) -> list[int]:
	"""Every water index to one shade, the band mixed over open water, so a band reads flat as on a chart."""
	water = [sum(palette[3 * index + c] for index in WATER_BODY) / len(WATER_BODY) for c in range(3)]
	mixed = tuple(water[c] * (1 - BAND_SHARE) + band[c] * BAND_SHARE for c in range(3))
	shade = nearest(palette, mixed, FIRST_HUE)
	table = list(range(256))
	for index in WATER_INDICES:
		table[index] = shade
	return table


def edge_table(palette: list[int]) -> list[int]:
	table = list(range(256))
	table[EDGE_RIM] = 0
	table[EDGE_CORE] = nearest(palette, EDGE_DARK)
	return table


def figure(text: str) -> list[str]:
	"""The bitmap rows of a sounding, digits one column apart."""
	glyphs = [DIGITS[c] for c in text]
	return [".".join(glyph[row] for glyph in glyphs) for row in range(6)]


def write_grf(palette: list[int], jgrpp: Path) -> None:
	source_dir = jgrpp / "media/baseset/depth_chart"
	source_dir.mkdir(parents=True, exist_ok=True)
	tables = [band_table(palette, band) for band in BANDS] + [edge_table(palette)]
	lines = [recolour_line(number, table) for number, table in enumerate(tables)]
	inks = [nearest(palette, FIGURE_DARK), nearest(palette, FIGURE_LIGHT)]
	gap, cell_w, cell_h, per_row = 2, 12, 8, 13
	count = SOUNDINGS * len(inks)
	sheet = Image.new("P", (gap + per_row * cell_w, gap + (count + per_row - 1) // per_row * cell_h), 0)
	sheet.putpalette(palette)
	placed: list[tuple[int, int, int, int]] = []
	for ink_number, ink in enumerate(inks):
		for metres in range(SOUNDINGS):
			number = ink_number * SOUNDINGS + metres
			rows = figure(str(metres))
			x = gap + (number % per_row) * cell_w
			y = gap + (number // per_row) * cell_h
			for v, row in enumerate(rows):
				for u, cell in enumerate(row):
					if cell == "#":
						sheet.putpixel((x + u, y + v), ink)
			placed.append((x, y, len(rows[0]), len(rows)))
	sheet.save(source_dir / "depth_chart.png")
	first = len(tables)
	for number, (x, y, width, height) in enumerate(placed):
		for zoom, middle in ZOOMS:
			lead = f"{first + number:5}" if zoom == "normal" else "    |"
			size = f"{width:4} {height:4} {-(width // 2):4} {middle - height // 2:4}"
			lines.append(f"{lead} sprites/depth_chart.png 8bpp {x:4} {y:4} {size} {zoom}")
	(source_dir / "depth_chart.nfo").write_text(NFO_HEADER + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		grfcodec = ["grfcodec", "-e", "-g", "2", "depth_chart.grf"]
		encoded = subprocess.run(grfcodec, cwd=work, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=60)
		if encoded.returncode != 0:
			raise SystemExit(f"grfcodec failed:\n{encoded.stdout}{encoded.stderr}")
		shutil.copy(work / "depth_chart.grf", jgrpp / "media/baseset/depth_chart.grf")
	print(f"{first} recolours, {count} soundings, inks {inks}")
	print("smallmap", [nearest(palette, band) for band in BANDS])
	for name, table in zip(["flats", "shallow", "medium", "deep"], tables):
		print(name, [table[index] for index in WATER_INDICES])


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="jgrpp checkout to write the grf into")
	args = parser.parse_args()
	palette_source = args.jgrpp / "media/baseset/openttd/roadstops.png"
	palette = Image.open(palette_source).getpalette()
	if palette is None:
		raise SystemExit(f"{palette_source} has no palette")
	write_grf(palette, args.jgrpp)


if __name__ == "__main__":
	main()
