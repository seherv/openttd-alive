"""Build walkers.grf, the code-drawn walker figure jgrpp loads at SPR_WALKERS_BASE (DESIGN.md Walkers on the map).

`uv run --with pillow walker_sprites.py` writes <jgrpp>/media/baseset/walkers/ (sheet and nfo) and, through grfcodec,
<jgrpp>/media/baseset/walkers.grf: 8 directions in Direction order (N, NE, E, SE, S, SW, W, NW), 4 walk frames each,
then the 8 seated views, at normal zoom only, so zoomed in the engine scales the 1x figure up. The shirt is drawn in the
first company colour ramp and the trousers in the second, which the engine recolours per peep through a 2CC map.
`--jgrpp <dir>` picks the checkout, jgrpp/ by default. `--preview <png>` draws the sheet at 8 times size on a road grey.
"""
import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]

# Palette indices: skin, hair and shoes fixed, the shirt on the 1CC ramp (198-205), the trousers on the 2CC ramp (80-87).
COLOURS = {
	".": 0,
	"s": 120,  # skin
	"z": 119,  # skin in shade
	"h": 112,  # hair
	"S": 204,  # shirt, high on the ramp so it stands off pavement and road
	"d": 202,  # shirt in shade
	"T": 82,   # trousers
	"t": 80,   # trousers in shade
	"k": 3,    # shoes
	"c": 4,    # café chair, a dark grey that stands off a wooden deck and paving
}

# Each view's 4 frames as rows, 4 pixels wide and 8 high: passing, left stride, passing, right stride. The feet sit on
# the bottom row, which the engine puts on the walker's ground point.
FRONT = [
	[".hh.", ".ss.", "dSSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".ss.", "dSSd", "dSSz", "zSS.", ".Tt.", ".Tk.", ".k.."],
	[".hh.", ".ss.", "dSSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".ss.", "dSSd", "zSSd", ".SSz", ".tT.", ".kT.", "..k."],
]
BACK = [
	[".hh.", ".hh.", "dSSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hh.", "dSSd", "dSSz", "zSS.", ".Tt.", ".Tk.", ".k.."],
	[".hh.", ".hh.", "dSSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hh.", "dSSd", "zSSd", ".SSz", ".tT.", ".kT.", "..k."],
]
# Facing screen right.
SIDE = [
	[".hh.", ".hs.", ".dS.", ".dS.", ".dz.", ".TT.", ".tT.", ".kk."],
	[".hh.", ".hs.", ".dS.", ".dSS", ".d.z", ".TT.", "t..T", "k..k"],
	[".hh.", ".hs.", ".dS.", ".dS.", ".dz.", ".TT.", ".tT.", ".kk."],
	[".hh.", ".hs.", ".dS.", "ddS.", "z.S.", ".TT.", "T..t", "k..k"],
]
# Facing toward the viewer and screen right.
FRONT_SIDE = [
	[".hh.", ".hs.", "dSS.", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hs.", "dSS.", "dSSz", "zSS.", ".TT.", ".t.T", ".k.k"],
	[".hh.", ".hs.", "dSS.", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hs.", "dSS.", "zSSd", ".SSz", ".TT.", "T.t.", "k.k."],
]
# Facing away from the viewer and screen right.
BACK_SIDE = [
	[".hh.", ".hh.", ".SSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hh.", ".SSd", "dSSz", "zSS.", ".TT.", ".t.T", ".k.k"],
	[".hh.", ".hh.", ".SSd", "dSSd", "zSSz", ".TT.", ".TT.", ".kk."],
	[".hh.", ".hh.", ".SSd", "zSSd", ".SSz", ".TT.", "T.t.", "k.k."],
]


def mirrored(frames: list[list[str]]) -> list[list[str]]:
	return [[row[::-1] for row in frame] for frame in frames]


# Seated on a café chair, one frame a view, 7 high, the chair's grey legs on the ground point. The hand nearest the
# table rests on it.
SEATED_FRONT = [".hh.", ".ss.", "dSSd", "zSSz", "TTTT", "cTTc", "ckkc"]
SEATED_BACK = [".hh.", ".hh.", "dSSd", "dSSd", "cccc", "c..c", "c..c"]
SEATED_SIDE = [".hh.", ".hs.", ".dS.", ".dSs", ".TTT", ".c.T", ".c.k"]
SEATED_FRONT_SIDE = [".hh.", ".hs.", "dSS.", "zSSs", "cTTT", "c.TT", "c.kk"]
SEATED_BACK_SIDE = [".hh.", ".hh.", ".SSd", "dSSs", "ccTT", "c..T", "c..k"]


# Direction order: N up the screen, NE up right, E right, SE down right, S down, SW down left, W left, NW up left.
VIEWS = [BACK, BACK_SIDE, SIDE, FRONT_SIDE, FRONT, mirrored(FRONT_SIDE), mirrored(SIDE), mirrored(BACK_SIDE)]
SEATED = [SEATED_BACK, SEATED_BACK_SIDE, SEATED_SIDE, SEATED_FRONT_SIDE, SEATED_FRONT] + mirrored(
	[SEATED_FRONT_SIDE, SEATED_SIDE, SEATED_BACK_SIDE])
WIDTH = 4
HEIGHT = 8
# The sprite's offset from the ground point: centred across, feet on the point.
XOFFS = -2

NFO_HEADER = """// Written by tools/walkers/walker_sprites.py, rerun it instead of editing.
// (Info version 32)
// Escapes: 2+ 2- 2< 2> 2u< 2u> 2/ 2% 2u/ 2u% 2* 2& 2| 2^ 2sto = 2s 2rst = 2r 2psto 2ror = 2rot 2cmp 2ucmp 2<< 2u>> 2>>
// Escapes: 71 70 7= 7! 7< 7> 7G 7g 7gG 7GG 7gg 7c 7C
// Escapes: D= = DR D+ = DF D- = DC Du* = DM D* = DnF Du<< = DnC D<< = DO D& D| Du/ D/ Du% D%
// Format: spritenum imagefile depth xpos ypos xsize ysize xrel yrel zoom flags
"""


def frame_image(rows: list[str], palette: list[int]) -> Image.Image:
	assert len(rows) <= HEIGHT and all(len(row) == WIDTH for row in rows), rows
	image = Image.new("P", (WIDTH, len(rows)), 0)
	image.putpalette(palette)
	for y, row in enumerate(rows):
		for x, glyph in enumerate(row):
			image.putpixel((x, y), COLOURS[glyph])
	return image


def write_grf(walking: list[Image.Image], seated: list[Image.Image], palette: list[int], jgrpp: Path) -> None:
	"""Walking frames stand one pixel above the ground point, clear of a far kerb stone. Seated views keep their chair legs
	on it, where the terrace seats were placed."""
	images = walking + seated
	gap = 2
	source_dir = jgrpp / "media/baseset/walkers"
	source_dir.mkdir(parents=True, exist_ok=True)
	sheet = Image.new("P", (gap + len(images) * (WIDTH + gap), HEIGHT + 2 * gap), 0)
	sheet.putpalette(palette)
	lines = []
	for number, image in enumerate(images):
		x = gap + number * (WIDTH + gap)
		sheet.paste(image, (x, gap))
		yoffs = -image.height if number < len(walking) else 1 - image.height
		lines.append(f"{number:5} sprites/walkers.png 8bpp {x:4} {gap:4} {WIDTH:4} {image.height:4} {XOFFS:4} {yoffs:4} normal")
	sheet.save(source_dir / "walkers.png")
	(source_dir / "walkers.nfo").write_text(NFO_HEADER + "\n".join(lines) + "\n")
	with tempfile.TemporaryDirectory() as work_dir:
		work = Path(work_dir)
		shutil.copytree(source_dir, work / "sprites")
		subprocess.run(["grfcodec", "-e", "-g", "2", "walkers.grf"], cwd=work, check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
		shutil.copy(work / "walkers.grf", jgrpp / "media/baseset/walkers.grf")


def preview(views: list[list[Image.Image]], palette: list[int], out: Path) -> None:
	"""Each view's images as a row, the walk frames then the seated pose, on a road grey, at 8 times size."""
	gap = 2
	columns = max(len(row) for row in views)
	canvas = Image.new("P", (gap + columns * (WIDTH + gap), gap + len(views) * (HEIGHT + gap)), 6)
	canvas.putpalette(palette)
	for view, row in enumerate(views):
		for column, image in enumerate(row):
			mask = image.point(lambda i: 255 if i else 0, "1")
			canvas.paste(image, (gap + column * (WIDTH + gap), gap + view * (HEIGHT + gap) + HEIGHT - image.height), mask)
	canvas.resize((canvas.width * 8, canvas.height * 8), Image.Resampling.NEAREST).convert("RGB").save(out)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="jgrpp checkout to write the sheet and grf into")
	parser.add_argument("--preview", type=Path, help="png to draw the sheet into at 8 times size")
	args = parser.parse_args()
	palette_source = args.jgrpp / "media/baseset/openttd/roadstops.png"
	palette = Image.open(palette_source).getpalette()
	if palette is None:
		raise SystemExit(f"{palette_source} has no palette")
	walking = [[frame_image(frame, palette) for frame in view] for view in VIEWS]
	seated = [frame_image(view, palette) for view in SEATED]
	write_grf([image for view in walking for image in view], seated, palette, args.jgrpp)
	if args.preview:
		preview([view + [seat] for view, seat in zip(walking, seated)], palette, args.preview)


if __name__ == "__main__":
	main()
