"""Build label_stand_ins.grf into a scratch dir: usage label_stand_ins.py <dir>. It replaces OpenGFX's flat road
sprites, and peeps_roads.grf's junctions, with each pixel's class from bend_seams.stock_road, so the labelled join
check (join_check.sh with JOIN_LABELS) sees stock roads in the same classes as the labelled road_lights.grf."""
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from bend_seams import ROAD_TILE_SPRITES, ROADSIDE_SHIFT, stock_road
from junction_sprites import PALETTE_SOURCE

GAP = 4
HEADER = """grf {
	grfid: "OAL\\01";
	name: string(STR_GRF_NAME);
	desc: string(STR_GRF_DESC);
	version: 1;
	min_compatible_version: 1;
}
"""
LANG = "##grflangid 0x01\nSTR_GRF_NAME :Road labels\nSTR_GRF_DESC :Stock road sprites painted by class, for the join check\n"


def main() -> None:
	out = Path(sys.argv[1]).resolve()
	(out / "lang").mkdir(parents=True, exist_ok=True)
	palette = Image.open(PALETTE_SOURCE).getpalette()
	sprites = []
	for roadside in ("paved", "grass"):
		for bits in range(1, 16):
			image, xoffs, yoffs = stock_road(bits, "", roadside, True)[1]
			sprites.append((ROAD_TILE_SPRITES[bits] + ROADSIDE_SHIFT[roadside], np.array(image), xoffs, yoffs))
	width = sum(pixels.shape[1] + GAP for _, pixels, _, _ in sprites) + GAP
	height = max(pixels.shape[0] for _, pixels, _, _ in sprites) + 2 * GAP
	sheet = np.zeros((height, width), np.uint8)
	blocks = [HEADER]
	x = GAP
	for number, pixels, xoffs, yoffs in sprites:
		sheet[GAP : GAP + pixels.shape[0], x : x + pixels.shape[1]] = pixels
		blocks.append(f'replace road_{number}({number}, "labels.png") {{ [{x}, {GAP}, {pixels.shape[1]}, {pixels.shape[0]}, {xoffs}, {yoffs}] }}\n')
		x += pixels.shape[1] + GAP
	image = Image.fromarray(sheet, "P")
	image.putpalette(palette)
	image.save(out / "labels.png")
	(out / "labels.nml").write_text("".join(blocks))
	(out / "lang/english.lng").write_text(LANG)
	nmlc = ["uvx", "--from", "nml==0.9.0", "nmlc", "-c", "--lang-dir=lang", "--grf=label_stand_ins.grf", "labels.nml"]
	subprocess.run(nmlc, cwd=out, check=True, timeout=600)


if __name__ == "__main__":
	main()
