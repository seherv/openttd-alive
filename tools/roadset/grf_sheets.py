"""Sprite helpers the road grf builders share: sheets and grf writing, cropping, and the zebra's place and shear onto an
inclined slope, which both the paved and the cobbled zebras take."""
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from junction_sprites import ZOOMS, tile_points

CLEAR = 0

# Where the zebra's stripes start along its road, in tile units, so they span the middle 3 units of the tile.
ZEBRA_NEAR = 6.5
# Pixels a height level raises a ground point at normal zoom.
LEVEL_PIXELS = 8
# The inclined slopes in DiagDirection order, as SPR_ROAD_ZEBRA_SLOPE_NE counts them: the road's axis and the raised edge.
SLOPES = [("x", "x", 0.0), ("y", "y", 16.0), ("x", "x", 16.0), ("y", "y", 0.0)]

# A sprite at each zoom it has: image, xoffs, yoffs. Normal zoom alone draws scaled at the others.
Zoomed = dict[int, tuple[Image.Image, int, int]]

# grfcodec 6.1 hangs on an nfo without its escape and format lines, so the header copies the one it writes.
NFO_HEADER = """// Written by tools/roadset/{writer}, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""
ZOOM_NAMES = {1: "normal", 2: "zi2", 4: "zi4"}


def new_image(width: int, height: int, palette: list[int]) -> Image.Image:
	image = Image.new("P", (width, height), CLEAR)
	image.putpalette(palette)
	return image


def cropped(image: Image.Image, xoffs: int, yoffs: int) -> tuple[Image.Image, int, int]:
	box = image.getbbox()
	if box is None:
		raise SystemExit("an empty zebra sprite")
	return image.crop(box), xoffs + box[0], yoffs + box[1]


def shear_to_slope(flat: Image.Image, zoom: int, axis: str, edge: float) -> tuple[Image.Image, int, int]:
	"""A flat ground overlay at offset (-31 * zoom, 0) moved onto an inclined slope raised at @p edge along @p axis.

	Each ground point rises with its height on the slope, as the base set's sloped road sprites draw it, so the sprite
	grows a level's pixels upward and sits that much higher.
	"""
	xs, ys = tile_points(zoom)
	along = xs if axis == "x" else ys
	share = (16.0 - along) / 16.0 if edge == 0 else along / 16.0
	rise = share * LEVEL_PIXELS * zoom
	# The rise is linear in the pixel's column and row, so each column's source row follows from its target row in closed form.
	height, width = rise.shape
	slope_row = rise[1, 0] - rise[0, 0]
	lift = LEVEL_PIXELS * zoom
	source = np.asarray(flat)
	target = np.zeros((height + lift, width), np.uint8)
	rows = np.arange(height + lift)
	for column in range(width):
		base = rise[0, column]
		# Target row t shows source row r where t = r - rise(r) + lift, rise(r) = base + slope_row * r.
		r = np.rint((rows - lift + base) / (1 - slope_row)).astype(int)
		inside = (r >= 0) & (r < height)
		target[rows[inside], column] = source[r[inside], column]
	image = Image.fromarray(target, "P")
	image.putpalette(flat.getpalette())
	return cropped(image, -31 * zoom, -lift)


# Sprites a sheet holds. grfcodec decodes a sheet from its top for each sprite, and a sprite's zooms alternate sheets, so
# its time grows with sprites times sheet size: 64 to a sheet took 6 s where one sheet a zoom took 228.
SHEET_SPRITES = 64


def write_grf(items: list[Zoomed], palette: list[int], grf: Path, source_dir: Path, stem: str = "road_lights", writer: str = "light_sprites.py") -> None:
	"""Sheets of SHEET_SPRITES sprites a zoom named after @p stem, and an nfo listing each sprite at normal zoom then its
	alternatives, encoded as a container 2 grf. The nfo names @p writer as the tool to rerun."""
	gap = 4
	shutil.rmtree(source_dir, ignore_errors=True)
	source_dir.mkdir(parents=True)
	lines = []
	for first in range(0, len(items), SHEET_SPRITES):
		chunk = first // SHEET_SPRITES
		for zoom in ZOOMS:
			at_zoom = [(number, item[zoom]) for number, item in enumerate(items[first:first + SHEET_SPRITES], first) if zoom in item]
			if not at_zoom:
				continue
			width = sum(image.width for _, (image, _, _) in at_zoom) + gap * (len(at_zoom) + 1)
			height = max(image.height for _, (image, _, _) in at_zoom) + 2 * gap
			sheet = new_image(width, height, palette)
			name = f"{stem}_{chunk:03}.png" if zoom == 1 else f"{stem}_{chunk:03}_{zoom}x.png"
			x = gap
			for number, (image, xoffs, yoffs) in at_zoom:
				sheet.paste(image, (x, gap))
				# An alternative zoom continues its sprite's entry on a line of its own that starts with a bar.
				lead = f"{number:5}" if zoom == 1 else "    |"
				lines.append((number, zoom, f"{lead} sprites/{name} 8bpp {x:4} {gap:4} {image.width:4} {image.height:4} {xoffs:4} {yoffs:4} {ZOOM_NAMES[zoom]}"))
				x += image.width + gap
			sheet.save(source_dir / name)
	lines.sort(key=lambda line: (line[0], line[1]))
	(source_dir / f"{stem}.nfo").write_text(NFO_HEADER.format(writer=writer) + "\n".join(line for _, _, line in lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", f"{stem}.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=600)
		shutil.copy(work / f"{stem}.grf", grf)
