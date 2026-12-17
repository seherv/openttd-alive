"""Labelled contact sheets of traffic light posts, one a zoom, from shots.py runs of each build or post option.

Usage: uv run --with pillow contact.py <out dir> <name>=<shots dir>...
Writes contact_normal.png, contact_2x.png and contact_4x.png into the out dir: a column a run in the order given,
a row a pose, each crop at its own size.
"""

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROWS = [
	("rest_cross", "lit X at rest, all green"),
	("rest_tee", "lit T at rest, all green"),
	("keep_cross", "X in Keep after a press, buses passing"),
	("walk_cross", "X in its walk turn, buses waiting"),
	("rest_hill", "hillside T at rest"),
	("rest_oneway", "X with a one-way arm out, one in and a tram stub, at rest"),
]
ZOOMS = ("normal", "2x", "4x")
GROUND = (46, 52, 58)
TEXT = (226, 226, 220)
LABEL_HEIGHT = 22
GAP = 6


def sheet(zoom: str, runs: dict[str, Path]) -> Image.Image:
	try:
		font = ImageFont.load_default(size=14)
	except (ImportError, TypeError):
		# A Pillow built without FreeType, or before 10.1, has only its small bitmap font.
		font = ImageFont.load_default()
	cells = {(name, shot): Image.open(shots / f"{shot}_{zoom}.png").convert("RGB") for name, shots in runs.items() for shot, _ in ROWS}
	cell_width, cell_height = next(iter(cells.values())).size
	width = len(runs) * (cell_width + GAP) + GAP
	height = LABEL_HEIGHT + len(ROWS) * (cell_height + LABEL_HEIGHT + GAP) + GAP
	canvas = Image.new("RGB", (width, height), GROUND)
	draw = ImageDraw.Draw(canvas)
	for column, name in enumerate(runs):
		draw.text((GAP + column * (cell_width + GAP), 4), f"{name} ({zoom})", fill=TEXT, font=font)
	for row, (shot, label) in enumerate(ROWS):
		top = LABEL_HEIGHT + row * (cell_height + LABEL_HEIGHT + GAP)
		draw.text((GAP, top + 4), label, fill=TEXT, font=font)
		for column, name in enumerate(runs):
			canvas.paste(cells[(name, shot)], (GAP + column * (cell_width + GAP), top + LABEL_HEIGHT))
	return canvas


def main() -> None:
	out = Path(sys.argv[1])
	runs = {name: Path(path) for name, path in (argument.split("=", 1) for argument in sys.argv[2:])}
	for zoom in ZOOMS:
		sheet(zoom, runs).save(out / f"contact_{zoom}.png", optimize=True)
		print(f"contact_{zoom}.png")


if __name__ == "__main__":
	main()
