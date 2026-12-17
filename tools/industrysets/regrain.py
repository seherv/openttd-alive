# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Grains committed sprite sheets in place: `uv run tools/industrysets/regrain.py [--store] <sheet.png>...`.

Runs gemini_cut.visible_grain over a sheet without a re-cut, which would change colours an older cut picked from
other slots, at the store shares with --store. Each sheet's seed comes from its file name, so a rerun on the same
input writes the same pixels. A rerun grains the pixels the last run left alike again.
"""
import sys
import zlib
from pathlib import Path

import numpy as np
from gemini_cut import (
	SLOTS,
	STORE_SHARE,
	STORE_WHITE_SHARE,
	VISIBLE_SHARE,
	VISIBLE_WHITE_SHARE,
	visible_grain,
)
from PIL import Image

DOS_PALETTE_SHEET = Path(__file__).resolve().parent.parent.parent / "art" / "bugfarm" / "bugfarm_sprites.png"


def flat_share(indices: np.ndarray) -> float:
	"""Share of drawn pixels, white sheet background aside, whose 3x3 block is one palette index."""
	padded = np.pad(indices, 1, mode="edge")
	height, width = indices.shape
	drawn = (indices != 0) & (indices != 255)
	flat = drawn.copy()
	for dy in (0, 1, 2):
		for dx in (0, 1, 2):
			flat &= padded[dy:dy + height, dx:dx + width] == indices
	return float(flat.sum() / max(drawn.sum(), 1))


def regrain(sheet: Path, palette: np.ndarray, shares: tuple[float, float]) -> None:
	"""Grains one sheet at shares (all colours, whites) and rewrites it with its own palette, refusing a sheet in
	another palette."""
	image = Image.open(sheet)
	colours = image.getpalette() if image.mode == "P" else None
	if colours is None or len(colours) < 768 or not np.array_equal(np.array(colours[:768]).reshape(256, 3), palette):
		sys.exit(f"{sheet}: not a DOS palette sheet, left as it is")
	indices_before = np.asarray(image)
	seed = zlib.crc32(sheet.name.encode())
	share, white_share = shares
	indices_after = visible_grain(indices_before, palette, SLOTS, seed=seed, share=share, white_share=white_share)
	regrained = Image.fromarray(indices_after, "P")
	regrained.putpalette(colours)
	keep = {"transparency": image.info["transparency"]} if "transparency" in image.info else {}
	regrained.save(sheet, **keep)
	print(f"{sheet}: flat {flat_share(indices_before):.3f} -> {flat_share(indices_after):.3f}")


def main() -> None:
	palette = np.array(Image.open(DOS_PALETTE_SHEET).getpalette()[:768]).reshape(256, 3)
	names = sys.argv[1:]
	store = "--store" in names
	shares = (STORE_SHARE, STORE_WHITE_SHARE) if store else (VISIBLE_SHARE, VISIBLE_WHITE_SHARE)
	for name in names:
		if name != "--store":
			regrain(Path(name), palette, shares)


if __name__ == "__main__":
	main()
