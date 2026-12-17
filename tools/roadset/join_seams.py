"""Counts seams in the join check's pictures (join_check.sh), as the game drew them: usage join_seams.py <dir>.

A seam pixel is a grey (road, kerb or pavement) within 1.5 px of a tile edge, with greys within 2.3 px across the edge
but none of a like colour, and not on a run along the edge, so a kerb, pavement or asphalt run that stops at the edge
counts. Road meeting grass at an edge does not, so a missing spill on grass ground needs a look. The same count on lines through tile middles is the
noise floor the grain gives, printed beside it. At 4x, a flat run counts the pixels in rows or columns of one colour
longer than any the stock reference shots show, and a gap counts the ground pixels one or two wide with road on both
sides, which stock shots have none of.

With `labels` after the dir, the pictures come from the labelled set (join_check.sh with JOIN_LABELS), where each pixel
is its class, and it counts by class instead: a road class pixel near a tile edge with none of its class across though
road is across, and kerb holes, a pixel of another class between two kerb pixels of one side."""
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
VIRTUAL_PER_PIXEL = {"normal": 4, "2x": 2, "4x": 1}
PLATEAU_Z = 3 * 8
MATCH = 40.0
BAND = 1.5
REACH = 2.3


def picture(path: Path) -> tuple[np.ndarray, np.ndarray]:
	image = Image.open(path)
	if image.mode != "P":
		raise SystemExit(f"{path} is not paletted: shoot with the 8bpp blitter")
	palette = np.array(image.getpalette(), float).reshape(-1, 3)
	return np.asarray(image), palette


def shot_origin(rect: tuple[int, int, int, int]) -> tuple[int, int]:
	"""The virtual left and top peeps_vehshot crops at, as ConPeepsVehShot works them out."""
	x0, y0, x1, y1 = rect
	margin = 64 * 4
	left = ((y0 * 16 - (x1 + 1) * 16) * 8 - margin) & ~15
	top = ((x0 * 16 + y0 * 16) * 4 - 2 * margin) & ~15
	return left, top


def vertex_pixel(vx: float, vy: float, origin: tuple[int, int], per_pixel: int) -> np.ndarray:
	left, top = origin
	virtual_x = (vy - vx) * 16 * 8
	virtual_y = ((vx + vy) * 16 - PLATEAU_Z) * 4
	return np.array([(virtual_x - left) / per_pixel, (virtual_y - top) / per_pixel])


def segments(rect: tuple[int, int, int, int], offset: float) -> list[tuple[tuple[float, float], tuple[float, float]]]:
	"""Each inner tile edge of @p rect as two vertices, shifted @p offset tiles (0.5 gives the control lines)."""
	x0, y0, x1, y1 = rect
	found = []
	for x in range(x0 + 1, x1 + 1):
		for y in range(y0, y1 + 1):
			found.append(((x + offset, y), (x + offset, y + 1)))
	for y in range(y0 + 1, y1 + 1):
		for x in range(x0, x1 + 1):
			found.append(((x, y + offset), (x + 1, y + offset)))
	return found


def seam_pixels(index: np.ndarray, palette: np.ndarray, start: np.ndarray, end: np.ndarray) -> list[tuple[int, int]]:
	"""The pixels beside the line from @p start to @p end with no like colour across it."""
	direction = end - start
	length = float(np.hypot(*direction))
	unit = direction / length
	normal = np.array([-unit[1], unit[0]])
	low = np.floor(np.minimum(start, end) - 3).astype(int)
	high = np.ceil(np.maximum(start, end) + 3).astype(int)
	low = np.maximum(low, 0)
	high = np.minimum(high, [index.shape[1] - 1, index.shape[0] - 1])
	xs, ys = np.meshgrid(np.arange(low[0], high[0] + 1), np.arange(low[1], high[1] + 1))
	centres = np.stack([xs.ravel() + 0.5, ys.ravel() + 0.5], 1)
	along = (centres - start) @ unit
	across = (centres - start) @ normal
	near = (along >= 0) & (along <= length) & (np.abs(across) <= BAND)
	side_a = near & (across < -0.25)
	side_b = near & (across > 0.25)
	colours = palette[index[ys.ravel(), xs.ravel()]]
	drawn = grey(colours)
	found = []
	for mine, other in ((side_a, side_b), (side_b, side_a)):
		other_points = centres[other]
		other_colours = colours[other]
		other_grey = drawn[other]
		for n in np.nonzero(mine & drawn)[0]:
			# Road meeting ground at an edge is how stock road ends and verges look, so only greys across count.
			close = (np.hypot(*(other_points - centres[n]).T) <= REACH) & other_grey
			if not close.any():
				continue
			distance = np.sqrt(((other_colours[close] - colours[n]) ** 2).sum(1)).min()
			if distance <= MATCH:
				continue
			# A boundary that runs along the edge, as a road's outer pavement on a tile edge, is no seam.
			beside = np.hypot(*(centres[mine] - centres[n]).T)
			along_mine = (beside > 0.5) & (beside <= 1.5)
			alike = np.sqrt(((colours[mine][along_mine] - colours[n]) ** 2).sum(1)) <= MATCH
			if alike.sum() < 2:
				found.append((int(xs.ravel()[n]), int(ys.ravel()[n])))
	return found


def grey(colours: np.ndarray) -> np.ndarray:
	"""Road, kerb and pavement colours: the greys, which grass and the grid lines are not."""
	return (colours.max(-1) - colours.min(-1) < 24) & (colours.sum(-1) > 0)


def ground_gaps(index: np.ndarray, palette: np.ndarray) -> list[tuple[int, int]]:
	"""Ground pixels in a row run of one or two with road greys at both ends, wherever they lie. Two sprites
	leave this gap when neither draws a pixel on their shared edge, and seam_pixels passes it as like colours meeting.
	A grass lane also counts here for each green speck OpenGFX's road has inside its asphalt edge (indices 89 and 97),
	which the lanes copy at half the size of the scaled stock's, so a count is compared before and after, never to 0."""
	road = np.pad(grey(palette)[index], ((0, 0), (1, 2)))
	single = ~road[:, 1:-2] & road[:, :-3] & road[:, 2:-1]
	double = ~road[:, 1:-2] & ~road[:, 2:-1] & road[:, :-3] & road[:, 3:]
	found = single | double
	found[:, 1:] |= double[:, :-1]
	ys, xs = np.nonzero(found)
	return list(zip(xs.tolist(), ys.tolist()))


def flat_runs(index: np.ndarray, palette: np.ndarray, longest: int) -> int:
	"""Pixels in row or column runs of one grey longer than @p longest."""
	road = grey(palette)
	count = 0
	for grid in (index, index.T):
		for row in grid:
			edges = np.flatnonzero(np.diff(row) != 0) + 1
			bounds = np.concatenate([[0], edges, [len(row)]])
			for first, last in zip(bounds[:-1], bounds[1:]):
				if last - first > longest and road[row[first]]:
					count += int(last - first)
	return count


def longest_run(index: np.ndarray, palette: np.ndarray) -> int:
	road = grey(palette)
	best = 0
	for grid in (index, index.T):
		for row in grid:
			edges = np.flatnonzero(np.diff(row) != 0) + 1
			bounds = np.concatenate([[0], edges, [len(row)]])
			runs = np.diff(bounds)
			drawn = road[row[bounds[:-1]]]
			if drawn.any():
				best = max(best, int(runs[drawn].max()))
	return best


# Palette index to class in a labelled picture (half_piece_sprites LABEL_*): asphalt with its specks and markings, kerb
# lit, kerb dark, pavement. Every other index is ground. Dashes and crosswalk stripes end at tile edges by design.
CLASSES = {3: 1, 16: 1, 15: 1, 14: 1, 20: 3, 21: 4, 9: 5}
KERBS = (3, 4)
# Steps along which a kerb runs on screen: rows, columns and the two tile axes.
KERB_STEPS = ((1, 0), (0, 1), (2, 1), (2, -1))


def classes_of(index: np.ndarray) -> np.ndarray:
	lookup = np.zeros(256, np.uint8)
	for value, label in CLASSES.items():
		lookup[value] = label
	return lookup[index]


def class_seams(classes: np.ndarray, start: np.ndarray, end: np.ndarray, scale: int) -> list[tuple[int, int]]:
	"""Road class pixels within BAND of the line from @p start to @p end with road across within REACH but none of their
	own class: a class that stops at the edge."""
	direction = end - start
	length = float(np.hypot(*direction))
	unit = direction / length
	normal = np.array([-unit[1], unit[0]])
	low = np.maximum(np.floor(np.minimum(start, end) - 3 * scale).astype(int), 0)
	high = np.minimum(np.ceil(np.maximum(start, end) + 3 * scale).astype(int), [classes.shape[1] - 1, classes.shape[0] - 1])
	xs, ys = np.meshgrid(np.arange(low[0], high[0] + 1), np.arange(low[1], high[1] + 1))
	centres = np.stack([xs.ravel() + 0.5, ys.ravel() + 0.5], 1)
	along = (centres - start) @ unit
	across = (centres - start) @ normal
	band = np.abs(across) <= BAND * scale
	near = (along >= 0) & (along <= length) & band
	# Past a vertex the road runs on in the fourth tile, diagonally across the corner.
	reach = (along >= -4 * scale) & (along <= length + 4 * scale) & band
	labels = classes[ys.ravel(), xs.ravel()]
	found = []
	for mine, other in ((near & (across < -0.25), reach & (across > 0.25)), (near & (across > 0.25), reach & (across < -0.25))):
		other_points = centres[other]
		other_labels = labels[other]
		for n in np.nonzero(mine & (labels > 0))[0]:
			offset = np.abs(other_points - centres[n])
			close = np.hypot(*offset.T) <= REACH * scale
			# A piece's kerbs run along screen rows and columns and cross a tile edge at a shallow angle, so look on along them.
			in_line = ((offset[:, 1] < 0.5) | (offset[:, 0] < 0.5)) & (offset.max(1) <= 4 * scale)
			road_across = other_labels[close] > 0
			if road_across.any() and not (other_labels[close | in_line] == labels[n]).any():
				found.append((int(xs.ravel()[n]), int(ys.ravel()[n])))
	return found


def kerb_holes(classes: np.ndarray, scale: int) -> list[tuple[int, int]]:
	"""Pixels of another class after two kerb pixels of one side and before a third, one or two normal zoom pixels
	long along a kerb's run, in steps of @p scale pixels, since stock roads draw doubled normal zoom pixels at 2x and 4x."""
	found = np.zeros(classes.shape, bool)
	height, width = classes.shape
	pad = 6 * scale
	for kerb in KERBS:
		is_kerb = np.pad(classes == kerb, pad)
		for step_x, step_y in KERB_STEPS:
			dx, dy = step_x * scale, step_y * scale
			for gap in (1, 2):
				# Two kerb steps behind, so the inside of a kerb's corner, as at a stock junction's mouth, is no hole.
				before = is_kerb[pad - dy : pad - dy + height, pad - dx : pad - dx + width]
				before &= is_kerb[pad - 2 * dy : pad - 2 * dy + height, pad - 2 * dx : pad - 2 * dx + width]
				after = is_kerb[pad + gap * dy : pad + gap * dy + height, pad + gap * dx : pad + gap * dx + width]
				hole = before & after & (classes != kerb) & (classes > 0)
				if gap == 2:
					following = classes[np.clip(np.arange(height) + dy, 0, height - 1)][:, np.clip(np.arange(width) + dx, 0, width - 1)]
					hole &= following != kerb
				found |= hole
	ys, xs = np.nonzero(found)
	return list(zip(xs.tolist(), ys.tolist()))


def labelled(work: Path, rects: dict[str, tuple[int, ...]]) -> None:
	"""The class counts of each layout and zoom, and seams_<layout>_<zoom>.png marking each counted pixel."""
	totals: dict[str, int] = {}
	for name, rect in rects.items():
		row = [name]
		for zoom, per_pixel in VIRTUAL_PER_PIXEL.items():
			index, palette = picture(work / "screenshot" / f"{name}_{zoom}.png")
			classes = classes_of(index)
			origin = shot_origin(rect)
			scale = VIRTUAL_PER_PIXEL["normal"] // per_pixel
			found = []
			for a, b in segments(rect, 0.0):
				found += class_seams(classes, vertex_pixel(*a, origin, per_pixel), vertex_pixel(*b, origin, per_pixel), scale)
			found = sorted(set(found))
			holes = kerb_holes(classes, scale)
			row.append(f"{zoom} seams {len(found)} holes {len(holes)}")
			if not name.startswith("stock"):
				totals[f"{zoom} seams"] = totals.get(f"{zoom} seams", 0) + len(found)
				totals[f"{zoom} holes"] = totals.get(f"{zoom} holes", 0) + len(holes)
			if found or holes:
				rgb = palette[index].astype(np.uint8)
				for x, y in found:
					rgb[y, x] = (255, 0, 255)
				for x, y in holes:
					rgb[y, x] = (0, 255, 255)
				Image.fromarray(rgb).save(work / "screenshot" / f"seams_{name}_{zoom}.png")
		print("  ".join(row))
	print("total", "  ".join(f"{key} {value}" for key, value in totals.items()))


def main() -> None:
	work = Path(sys.argv[1])
	layout_json = subprocess.run([sys.executable, str(HERE / "join_layout.py"), "json"], capture_output=True, text=True, check=True)
	rects = {name: tuple(rect) for name, rect in json.loads(layout_json.stdout).items()}
	if sys.argv[2:] == ["labels"]:
		labelled(work, rects)
		return
	stock_longest = max(longest_run(*picture(work / "screenshot" / f"{name}_4x.png")) for name in rects if name.startswith("stock"))
	print(f"stock 4x longest run {stock_longest}")
	totals: dict[str, int] = {}
	marks = []
	gap_marks = []
	for name, rect in rects.items():
		row = [name]
		for zoom, per_pixel in VIRTUAL_PER_PIXEL.items():
			index, palette = picture(work / "screenshot" / f"{name}_{zoom}.png")
			origin = shot_origin(rect)
			counts = []
			for offset in (0.0, 0.5):
				found = []
				for a, b in segments(rect, offset):
					start = vertex_pixel(*a, origin, per_pixel)
					end = vertex_pixel(*b, origin, per_pixel)
					found += seam_pixels(index, palette, start, end)
				counts.append(len(found))
				if offset == 0.0:
					marks.append((name, zoom, found))
			row.append(f"{zoom} seams {counts[0]} floor {counts[1]}")
			if not name.startswith("stock"):
				totals[zoom] = totals.get(zoom, 0) + counts[0]
			# Grass grain has greys of its own, which fill the smaller zooms with gaps on stock roads too.
			gaps = ground_gaps(index, palette) if zoom == "4x" else []
			gap_marks.append((name, zoom, gaps))
			if zoom == "4x":
				runs = flat_runs(index, palette, stock_longest)
				row.append(f"flat {runs} gaps {len(gaps)}")
				if not name.startswith("stock"):
					totals["flat"] = totals.get("flat", 0) + runs
					totals["gaps"] = totals.get("gaps", 0) + len(gaps)
		print("  ".join(row))
	print("total", "  ".join(f"{key} {value}" for key, value in totals.items()))
	for (name, zoom, found), (_, _, gaps) in zip(marks, gap_marks):
		if not found and not gaps:
			continue
		index, palette = picture(work / "screenshot" / f"{name}_{zoom}.png")
		rgb = palette[index].astype(np.uint8)
		for x, y in found:
			rgb[y, x] = (255, 0, 255)
		for x, y in gaps:
			rgb[y, x] = (0, 255, 255)
		Image.fromarray(rgb).save(work / "screenshot" / f"seams_{name}_{zoom}.png")


if __name__ == "__main__":
	main()
