# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Pulls a FIRS sheet's colours toward grey, each to the nearest colour of the game's palette (docs/design/industry-giants.md Round 5).

Usage: calm_sheet.py <percent> <sheet> <out>. The yards of the mill, the mine, the wells and the refinery draw from its copies.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

# No company or animated colour is a target, so what a sheet draws in company colours comes out in fixed ones.
TARGETS = np.array([*range(1, 80), *range(88, 198), *range(206, 227)])
LAST_STILL = 226
LUMA = (0.299, 0.587, 0.114)
EYE = (2, 4, 3)
# The flare's picture on the refinery sheet, as left, top, right and bottom. Its short pipe ends in nothing on open ground.
FLARE = (80, 10, 144, 138)


def softened(sheet: Image.Image, percent: int) -> Image.Image:
	flat = (sheet.getpalette() or [])[:768]
	palette = np.array(flat + [0] * (768 - len(flat)), float).reshape(256, 3)
	luma = palette @ LUMA
	wanted = luma[:, None] + (1 - percent / 100) * (palette - luma[:, None])
	table = np.arange(256)
	for index in range(1, LAST_STILL + 1):
		distance = ((palette[TARGETS] - wanted[index]) ** 2 * EYE).sum(axis=1)
		table[index] = TARGETS[int(distance.argmin())]
	out = Image.fromarray(table[np.asarray(sheet)].astype(np.uint8), "P")
	out.putpalette(flat)
	return out


def without_flare_pipe(sheet: Image.Image) -> Image.Image:
	pixels = np.asarray(sheet).copy()
	left, top, right, bottom = FLARE
	flare = pixels[top:bottom, left:right]
	tower = np.flatnonzero(((flare != 0) & (flare != 255))[40:90].any(axis=0))
	flare[90:, :tower.min()] = 0
	flare[90:, tower.max() + 1:] = 0
	out = Image.fromarray(pixels, "P")
	out.putpalette(sheet.getpalette())
	return out


def main() -> None:
	percent, source, target = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
	calm = softened(Image.open(source), int(percent))
	if source.stem == "oil_refinery":
		calm = without_flare_pipe(calm)
	target.parent.mkdir(parents=True, exist_ok=True)
	calm.save(target)


if __name__ == "__main__":
	main()
