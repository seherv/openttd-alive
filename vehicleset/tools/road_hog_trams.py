# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow"]
# ///
"""Cuts the trams' art from Road Hog 1.4.1 into art/trams: `uv run road_hog_trams.py <Road Hog checkout>`.

The checkout is github.com/andythenorth/road-hog at f5d7999 (the 1.4.1 changelog, hg tag 1.4.1), after its own pipeline ran from
the checkout: `uv run --no-project --with pillow --with chameleon python src/render_graphics.py x 1.4.1 0 '*'`, then the same
with render_nml.py. Each tram takes one row of its generated sheet, 8 views at Road Hog's own boxes and offsets, read from the
generated nml, into one sheet at the same palette indices. Road Hog's art is GPL v2, so its licence goes beside the cut.
"""
import json
import re
import sys
import tarfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "art" / "trams"
SHEET = OUT / "trams_sprites.png"
ROW_PITCH = 30  # Road Hog's spriterow_height
SHEET_WIDTH = 350  # the 8 views, without Road Hog's buy menu column at x 370

# The release tar BaNaNaS downloaded, whose licence the source checkout lacks.
RELEASES = Path.home() / ".local/share/openttd/content_download/newgrf"
CREDITS = """Cut from Road Hog 1.4.1 by andythenorth and others, GPL v2 (LICENSE.txt), github.com/andythenorth/road-hog at f5d7999,
by vehicleset/tools/road_hog_trams.py.
"""
# The art key: Road Hog's consist and the y of the row it draws, the row its nml picks for the default cargo.
CUTS = {
	"passenger_tram": ("twinhills_pax", 10),
	"mail_tram": ("singing_river_mail", 10),
	"grocery_tram": ("sparkford_refrigerated", 10),
	"box_tram": ("colbiggan_box", 10),
	"tanker_tram": ("catchcan_tanker", 190),  # its PETR livery, sg_6
	"milk_tram": ("bottlebrook_edibles_tanker", 10),
	"hopper_tram": ("thurlbear_covered_hopper", 10),
	"flatbed_tram": ("stancliffe_flat", 10),  # empty, its loads left out
	"livestock_tram": ("shotover_livestock", 10),
}
VIEW = re.compile(r"\[(\d+), y, (\d+), (\d+), (-?\d+), (-?\d+), ANIM\]")


def template(checkout: Path, consist: str) -> list[tuple[int, int, int, int, int]]:
	"""The 8 views of a consist's spriteset template: x, width, height and offsets, the row's y left to the spriteset."""
	text = (checkout / "generated" / "nml" / f"{consist}.nml").read_text()
	body = text.split(f"template spriteset_template_{consist}(y) {{", 1)[1].split("}", 1)[0]
	views = [(int(x), int(w), int(h), int(xrel), int(yrel)) for x, w, h, xrel, yrel in VIEW.findall(body)]
	assert len(views) == 8, (consist, views)
	return views


def main() -> None:
	if len(sys.argv) != 2:
		raise SystemExit("usage: uv run road_hog_trams.py <Road Hog 1.4.1 checkout, pipeline run>")
	checkout = Path(sys.argv[1]).resolve()
	OUT.mkdir(parents=True, exist_ok=True)
	sheet = Image.new("P", (SHEET_WIDTH, 10 + ROW_PITCH * len(CUTS)), 0)
	palette = None
	sprites = {}
	for n, (key, (consist, row_y)) in enumerate(CUTS.items()):
		source = Image.open(checkout / "generated" / "graphics" / f"{consist}.png")
		assert source.mode == "P"
		palette = palette or source.getpalette()
		assert source.getpalette() == palette, f"{consist} has another palette"
		y = 10 + ROW_PITCH * n
		views = []
		for x, w, h, xrel, yrel in template(checkout, consist):
			sheet.paste(source.crop((x, row_y, x + w, row_y + h)), (x, y))
			views.append([x, y, w, h, xrel, yrel])
		sprites[key] = views
	sheet.putpalette(palette)
	sheet.save(SHEET, transparency=0)
	(OUT / "sprites.json").write_text(json.dumps(sprites, indent=1) + "\n")
	preview = sheet.convert("RGB")
	preview.resize((preview.width * 3, preview.height * 3), Image.NEAREST).save(OUT / "preview_3x.png")
	release = next(RELEASES.glob("*Road_Hog*1.4.1.tar"))
	with tarfile.open(release) as tar:
		licence = tar.extractfile("Road_Hog-1.4.1/license.txt")
		assert licence
		(OUT / "LICENSE.txt").write_bytes(licence.read())
	(OUT / "CREDITS.txt").write_text(CREDITS)
	print(f"wrote {SHEET.relative_to(ROOT)} with {len(sprites)} trams")


if __name__ == "__main__":
	main()
