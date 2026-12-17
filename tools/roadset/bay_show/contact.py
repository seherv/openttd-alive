"""Labelled contact sheets of the bus bay looks, one a zoom, from shots.py runs of each look.

Usage: uv run --with pillow contact.py <out dir> <scene dir> <look>=<shots dir>...
The scene dir is the bay_show/run.sh work dir the shots loaded. Writes contact_normal.png, contact_2x.png and contact_4x.png into the out dir: a column a look, a row a scene, each at
the pose where most buses stand on that scene's stop, then a row at the pose where a bus is drawn partway into a bay.
Every look's run steps the same save alike, so the first look's bays logs pick the poses for all.
"""

import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SCENES = {
	"x1": "X axis, 1 tile",
	"y1": "Y axis, 1 tile",
	"x2": "X axis, 2 tiles by a junction",
	"y2": "Y axis, 2 tiles by a junction",
	"oneway": "one-way road",
	"back": "two-way country road",
	"twin": "second stop of the station just left",
}
# A crop's middle share kept on the sheet at each zoom, since a whole 4x crop makes a sheet of 4000 pixels a side.
KEEP = {"normal": 1.0, "2x": 0.8, "4x": 0.6}
GROUND = (46, 52, 58)
TEXT = (226, 226, 220)
LABEL_HEIGHT = 22
GAP = 6


def scene_tiles(log: Path) -> dict[str, set[tuple[int, int]]]:
	"""Each scene's stop tiles, from the BayShow lines the scene run logged."""
	tiles = {}
	for line in log.read_text().splitlines():
		match = re.search(r"BAYSHOW scene (\w+) (\d+),(\d+) axis (\w) tiles (\d+)", line)
		if not match:
			continue
		name, x, y, axis, length = match.groups()
		x, y, length = int(x), int(y), int(length)
		tiles[name] = {(x + k, y) if axis == "x" else (x, y + k) for k in range(length)}
	return tiles


def parts(bays: Path) -> list[dict[str, tuple[int, int] | int]]:
	"""The peeps_bays part lines of one pose: `bay,veh,<id>,part,<n>,tile,<x>,<y>,<stop|lead>,x,..,shift,<x>,<y>`."""
	found = []
	for line in bays.read_text().splitlines():
		fields = line.strip().split(",")
		if fields[0] != "bay" or "shift" not in fields:
			continue

		def after(key: str, n: int = 0) -> int:
			return int(fields[fields.index(key) + 1 + n])

		found.append({"tile": (after("tile"), after("tile", 1)), "speed": after("speed"), "shift": max(abs(after("shift")), abs(after("shift", 1)))})
	return found


def pick_poses(shots: Path, tiles: dict[str, set[tuple[int, int]]]) -> tuple[dict[str, tuple[int, int]], tuple[str, int] | None]:
	"""The pose with the most buses standing on each scene's stop and how many, and a scene and pose with a bus partway in."""
	poses = sorted(shots.glob("bays_*.txt"), key=lambda path: int(path.stem.split("_")[1]))
	logged = [parts(path) for path in poses]
	best = {}
	for name, stop in tiles.items():
		counts = [sum(1 for part in pose if part["tile"] in stop and part["speed"] == 0) for pose in logged]
		pose = max(range(len(counts)), key=lambda n: counts[n])
		best[name] = (pose, counts[pose])
	sliding = None
	for n, pose in enumerate(logged):
		for name, stop in tiles.items():
			if any(part["tile"] in stop and 0 < part["shift"] < 2 for part in pose):
				sliding = (name, n)
				break
		if sliding:
			break
	return best, sliding


def middle(image: Image.Image, share: float) -> Image.Image:
	width, height = round(image.width * share), round(image.height * share)
	left, top = (image.width - width) // 2, (image.height - height) // 2
	return image.crop((left, top, left + width, top + height))


def sheet(zoom: str, looks: dict[str, Path], rows: list[tuple[str, str, int]]) -> Image.Image:
	try:
		font = ImageFont.load_default(size=14)
	except (ImportError, TypeError):
		# A Pillow built without FreeType, or before 10.1, has only its small bitmap font.
		font = ImageFont.load_default()
	cells = {(look, scene, n): middle(Image.open(shots / f"{scene}_{zoom}_{n}.png").convert("RGB"), KEEP[zoom]) for look, shots in looks.items() for _, scene, n in rows}
	cell_width, cell_height = next(iter(cells.values())).size
	width = len(looks) * (cell_width + GAP) + GAP
	height = LABEL_HEIGHT + len(rows) * (cell_height + LABEL_HEIGHT + GAP) + GAP
	canvas = Image.new("RGB", (width, height), GROUND)
	draw = ImageDraw.Draw(canvas)
	for column, look in enumerate(looks):
		draw.text((GAP + column * (cell_width + GAP), 4), f"{look} ({zoom})", fill=TEXT, font=font)
	for row, (label, scene, n) in enumerate(rows):
		top = LABEL_HEIGHT + row * (cell_height + LABEL_HEIGHT + GAP)
		draw.text((GAP, top + 4), label, fill=TEXT, font=font)
		for column, look in enumerate(looks):
			canvas.paste(cells[(look, scene, n)], (GAP + column * (cell_width + GAP), top + LABEL_HEIGHT))
	return canvas


def main() -> None:
	out = Path(sys.argv[1])
	tiles = scene_tiles(Path(sys.argv[2]) / "run.log")
	looks = {name: Path(path) for name, path in (argument.split("=", 1) for argument in sys.argv[3:])}
	first = next(iter(looks.values()))
	best, sliding = pick_poses(first, tiles)
	rows = []
	for name in SCENES:
		if name not in best:
			continue
		pose, standing = best[name]
		rows.append((f"{SCENES[name]}, {standing} bus{'es' if standing != 1 else ''} standing", name, pose))
	if sliding:
		rows.append((f"{SCENES[sliding[0]]}, a bus sliding in or out", sliding[0], sliding[1]))
	for zoom in KEEP:
		sheet(zoom, looks, rows).save(out / f"contact_{zoom}.png", optimize=True)
		print(f"contact_{zoom}.png")


if __name__ == "__main__":
	main()
