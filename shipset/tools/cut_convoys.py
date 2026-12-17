# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow", "numpy"]
# ///
"""Puts the push convoys together from Unsinkable Sam's push barge: `uv run cut_convoys.py <Sam checkout>`.

The checkout is github.com/andythenorth/unsinkable-sam at a37a999 (GPL v2), whose 128 px push barge sheet has a pusher
at the rear of one flat lighter in 8 views. Each view's lighter is rebuilt from its bow end, one slice of its middle
repeated, and the bow end of the opposite view as its stern, so it can be cut into two lighters a row. The 4-lighter
convoy puts two rows side by side with the pusher between them. The hull sprite draws every lighter empty, and each
hold gets one sprite a view a cargo with its load on its own lighter's visible deck, drawn as a stacked layer.
"""
import json
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "art" / "ships"
SHEET = "push_convoy_sprites.png"
SAM_SHEET = Path("src/graphics/hulls/push_barge_house_rear_128px_gen_3.png")
DIRECTIONS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
# Each view's cell in Sam's first row, whose waterline guides are the smallest.
CELLS = [(20, 48), (56, 154), (186, 322), (326, 424), (460, 488), (496, 594), (626, 762), (766, 864)]
ROW = (0, 110)
GUIDES = (226, 244)
MARGIN = 255
# One screen step toward the bow, and a normal across the beam that grows toward the bow by STEP a step.
AXIS = {"N": (0, -1), "NE": (2, -1), "E": (1, 0), "SE": (2, 1), "S": (0, 1), "SW": (-2, 1), "W": (-1, 0), "NW": (-2, -1)}
NORMAL = {"N": (0, -1), "NE": (1, -2), "E": (1, 0), "SE": (1, 2), "S": (0, 1), "SW": (-1, 2), "W": (-1, 0), "NW": (-1, -2)}
# One lighter's beam on screen toward starboard, from the N view's 20 px, so each hold keeps its side as the ship turns.
BEAM = {"N": (20, 0), "NE": (14, 7), "E": (0, 10), "SE": (-14, 7), "S": (-20, 0), "SW": (-14, -7), "W": (0, -10),
	"NW": (14, -7)}
PUSHER_NEAR = {"N", "NE", "NW"}
PUSHER_FAR = {"S", "SE", "SW"}
DECK = 32
LIGHTER_COLOURS = {1, 2, 3, 4, 32, 53, 60, 70, 72, 74, 104, 105, 123, 136, 137, 138, 139, 140}
# The body slice sits this many steps behind where the bow end starts to round off.
BODY_BACK = 1
GAP_STEPS = 1
# Cargo loads as palette ramps from shadow to light, OpenTTD DOS palette.
LOADS = {
	"COAL": (1, 2, 3, 5, 6),
	"IORE": (112, 113, 114, 125, 76),
	"SAND": (111, 37, 38, 39, 39),
	"GRAI": (63, 64, 65, 65, 196),
	"BEAN": (34, 56, 57, 58, 59),
	"SLOP": (26, 27, 28, 29, 30),
}
CONVOYS = {"push_convoy_2": 1, "push_convoy_4": 2}


@dataclass
class Piece:
	"""A picture in canvas coordinates, its own colour index per pixel and 0 where it is clear."""
	pixels: np.ndarray
	x: int
	y: int


def views(checkout: Path) -> list[np.ndarray]:
	sheet = np.array(Image.open(checkout / SAM_SHEET))
	out = []
	for x0, x1 in CELLS:
		cell = sheet[ROW[0]:ROW[1], x0:x1].copy()
		cell[np.isin(cell, (*GUIDES, MARGIN))] = 0
		out.append(cell)
	return out


def f_of(direction: str, shape: tuple[int, int]) -> np.ndarray:
	nx, ny = NORMAL[direction]
	ys, xs = np.indices(shape)
	return xs * nx + ys * ny


def period(direction: str) -> int:
	ax, ay = AXIS[direction]
	nx, ny = NORMAL[direction]
	return ax * nx + ay * ny


def shifted(pixels: np.ndarray, dx: int, dy: int) -> np.ndarray:
	out = np.zeros_like(pixels)
	h, w = pixels.shape
	if abs(dx) >= w or abs(dy) >= h:
		return out
	src = pixels[max(0, -dy):h - max(0, dy), max(0, -dx):w - max(0, dx)]
	out[max(0, dy):max(0, dy) + src.shape[0], max(0, dx):max(0, dx) + src.shape[1]] = src
	return out


def deck_rows(view: np.ndarray, direction: str) -> tuple[np.ndarray, int, int]:
	"""The deck's f values, the first f of the bow end and the period."""
	f = f_of(direction, view.shape)
	deck = view == DECK
	return f, int(f[deck].max()), period(direction)


def bow_piece(view: np.ndarray, direction: str) -> tuple[np.ndarray, int]:
	"""The lighter from its body slice to the bow, and the f where that slice starts."""
	f, bow, step = deck_rows(view, direction)
	deck_f = f[view == DECK]
	# The bow end rounds off where a slice holds less deck than the middle.
	counts = {value: int((deck_f == value).sum()) for value in np.unique(deck_f)}
	middle = np.median(list(counts.values()))
	start = bow
	while counts.get(start - 1, 0) and counts[start] < middle:
		start -= 1
	band = start - BODY_BACK * step
	piece = np.where(f >= band, view, 0)
	return piece, band


def band_of(piece: np.ndarray, direction: str, band: int) -> np.ndarray:
	f = f_of(direction, piece.shape)
	return np.where((f >= band) & (f < band + period(direction)), piece, 0)


def matched(a: np.ndarray, b: np.ndarray) -> int:
	both = (a != 0) & (b != 0)
	return int((a[both] == b[both]).sum()) - int((a[both] != b[both]).sum()) * 2


def opposite_offset(mine: np.ndarray, theirs: np.ndarray) -> tuple[int, int]:
	"""The shift that lays the opposite view's body slice on this view's, the same slice seen from the other end."""
	mx, my, _, _ = bbox(mine)
	tx, ty, _, _ = bbox(theirs)
	best, at = -10 ** 9, (0, 0)
	for dy in range(my - ty - 3, my - ty + 4):
		for dx in range(mx - tx - 3, mx - tx + 4):
			score = matched(mine, shifted(theirs, dx, dy))
			if score > best:
				best, at = score, (dx, dy)
	return at


@dataclass
class Ends:
	"""A view's lighter ends and body slice, from Sam's view and the opposite one."""
	direction: str
	bow: np.ndarray
	slice_: np.ndarray
	stern: np.ndarray


def ends(view: np.ndarray, direction: str, other: np.ndarray) -> Ends:
	opposite = DIRECTIONS[(DIRECTIONS.index(direction) + 4) % 8]
	bow, band = bow_piece(view, direction)
	stern_bow, stern_band = bow_piece(other, opposite)
	slice_ = band_of(view, direction, band)
	dx, dy = opposite_offset(slice_, band_of(stern_bow, opposite, stern_band))
	return Ends(direction, bow, slice_, shifted(stern_bow, dx, dy))


def lighter(parts: Ends, steps: int) -> np.ndarray:
	"""One lighter, its bow where Sam's is, `steps` slices long between its two ends."""
	ax, ay = AXIS[parts.direction]
	out = shifted(parts.stern, -ax * steps, -ay * steps)
	for k in range(steps, 0, -1):
		body = shifted(parts.slice_, -ax * k, -ay * k)
		out = np.where(body != 0, body, out)
	return np.where(parts.bow != 0, parts.bow, out)


def fitted_steps(view: np.ndarray, parts: Ends) -> int:
	"""Sam's lighter length in slices, where the rebuilt lighter's stern matches Sam's own stern best."""
	best, at = -10 ** 9, 1
	for steps in range(4, 140):
		built = lighter(parts, steps)
		score = matched(built, view) - int(((built != 0) & (view == 0)).sum()) * 2
		if score > best:
			best, at = score, steps
	return at


def pusher(view: np.ndarray, direction: str, full: np.ndarray) -> np.ndarray:
	"""Sam's pixels the rebuilt lighter does not explain, behind the lighter's middle."""
	f = f_of(direction, view.shape)
	deck_f = f[full == DECK]
	behind = f < (int(deck_f.min()) + int(deck_f.max())) // 2
	other = (full == 0) | ((view != full) & ~np.isin(view, list(LIGHTER_COLOURS)))
	if direction in PUSHER_FAR:
		other = full == 0
	return np.where(behind & other & (view != 0), view, 0)


def erode(mask: np.ndarray, times: int) -> np.ndarray:
	for _ in range(times):
		mask = mask & np.roll(mask, 1, 0) & np.roll(mask, -1, 0) & np.roll(mask, 1, 1) & np.roll(mask, -1, 1)
	return mask


def load_pixels(deck: np.ndarray, footprint: np.ndarray, label: str, seed: int) -> np.ndarray:
	"""A heap of cargo on the visible deck, lighter toward its ridge and raised a pixel there, with OpenGFX's grain."""
	ramp = LOADS[label]
	rng = np.random.default_rng(seed)
	heap = erode(deck, 1)
	out = np.zeros(deck.shape, dtype=np.uint8)
	levels = [heap, erode(deck, 2), erode(deck, 3), erode(deck, 4)]
	for level, mask in enumerate(levels):
		out[mask] = ramp[min(level + 1, len(ramp) - 1)]
	ridge = shifted(np.where(erode(deck, 3), 1, 0).astype(np.uint8), 0, -1).astype(bool) & footprint
	out[ridge & (out == 0)] = ramp[2]
	out[shifted(erode(deck, 3).astype(np.uint8), 0, -1).astype(bool) & footprint] = ramp[3]
	grain = rng.random(deck.shape)
	lit = out != 0
	ramp_index = {value: n for n, value in enumerate(ramp)}
	for n, value in enumerate(ramp):
		at = lit & (out == value)
		darker = at & (grain < 0.12)
		lighter_ = at & (grain > 0.9)
		out[darker] = ramp[max(0, n - 1)]
		out[lighter_] = ramp[min(len(ramp) - 1, n + 1)]
	assert all(value in ramp_index for value in np.unique(out[lit]))
	return out


def compose(pieces: list[np.ndarray]) -> np.ndarray:
	out = np.zeros_like(pieces[0])
	for piece in pieces:
		out = np.where(piece != 0, piece, out)
	return out


def canvas(view: np.ndarray, pad: int) -> np.ndarray:
	return np.pad(view, pad)


@dataclass
class Built:
	hull: np.ndarray
	loads: dict[int, dict[str, np.ndarray]]


def half_share(parts: Ends, steps: int) -> float:
	"""The share of Sam's body slices one of two lighters keeps, from the side view where nothing hides a gap."""
	ax, ay = AXIS[parts.direction]
	for half in range(steps, 0, -1):
		front = lighter(parts, half)
		back = steps - half - GAP_STEPS
		rear = shifted(front, -ax * back, -ay * back)
		if not ((front != 0) & (rear != 0)).any():
			return half / steps
	raise ValueError("no lighter fits twice in Sam's")


def convoy(view: np.ndarray, parts: Ends, steps: int, share: float, rows: int) -> Built:
	"""A convoy in one view, its holds numbered from the front vehicle, the leading lighter of the first row."""
	direction = parts.direction
	full = lighter(parts, steps)
	tug = pusher(view, direction, full)
	half = round(steps * share)
	front = lighter(parts, half)
	ax, ay = AXIS[direction]
	back = steps - half
	rear = shifted(front, -ax * back, -ay * back)
	bx, by = BEAM[direction]
	offsets = [(0, 0)] if rows == 1 else [(-bx // 2, -by // 2), (bx - bx // 2, by - by // 2)]
	row_pieces = []
	holds = []
	for ox, oy in offsets:
		lead, trail = shifted(front, ox, oy), shifted(rear, ox, oy)
		holds += [lead, trail]
		row_pieces.append((oy, [trail, lead] if direction not in PUSHER_NEAR else [lead, trail]))
	row_pieces = [row for _, row in sorted(row_pieces, key=lambda item: item[0])]
	order: list[np.ndarray] = []
	for row in row_pieces:
		order += row
	if direction in PUSHER_FAR:
		order = [tug] + order
	elif direction in ("E", "W") and rows == 2:
		order = row_pieces[0] + [tug] + row_pieces[1]
	else:
		order = order + [tug]
	hull = compose(order)
	loads: dict[int, dict[str, np.ndarray]] = {}
	for number, hold in enumerate(holds, 1):
		visible = (hull == hold) & (hold != 0)
		footprint = visible.copy()
		deck = visible & (hold == DECK)
		loads[number] = {label: load_pixels(deck, footprint, label, number * 101 + DIRECTIONS.index(direction))
			for label in LOADS}
	return Built(hull, loads)


def bbox(pixels: np.ndarray) -> tuple[int, int, int, int]:
	ys, xs = np.nonzero(pixels)
	return int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1


def anchors(sprites: dict) -> list[tuple[float, int]]:
	"""Where the Duisburg barge's hull centre and waterline sit from its origin, so a convoy sits where it would."""
	sheet = np.array(Image.open(ART / "ships_sprites.png"))
	out = []
	for x, y, w, h, xrel, yrel in sprites["big_barge"]["states"]["still_empty"]:
		x0, y0, x1, y1 = bbox(sheet[y:y + h, x:x + w])
		out.append(((x0 + x1) / 2 + xrel, y1 + yrel))
	return out


class Packer:
	"""Rows of sprites on one sheet, left to right."""

	def __init__(self) -> None:
		self.width = 1000
		self.placed: list[tuple[int, int, np.ndarray]] = []
		self.x, self.y, self.row = 10, 10, 0

	def add(self, pixels: np.ndarray) -> tuple[int, int]:
		h, w = pixels.shape
		if self.x + w + 10 > self.width:
			self.x, self.y, self.row = 10, self.y + self.row + 10, 0
		at = (self.x, self.y)
		self.placed.append((self.x, self.y, pixels))
		self.x += w + 10
		self.row = max(self.row, h)
		return at

	def image(self, palette: list[int]) -> Image.Image:
		height = self.y + self.row + 10
		sheet = np.zeros((height, self.width), dtype=np.uint8)
		for x, y, pixels in self.placed:
			sheet[y:y + pixels.shape[0], x:x + pixels.shape[1]] = pixels
		out = Image.fromarray(sheet, "P")
		out.putpalette(palette)
		return out


def sprite_row(packer: Packer, pixels: np.ndarray, origin: tuple[float, int]) -> list[int]:
	"""Cuts the pixels to their box and returns its sheet row with the offsets from `origin` in canvas pixels."""
	x0, y0, x1, y1 = bbox(pixels)
	x, y = packer.add(pixels[y0:y1, x0:x1])
	return [x, y, x1 - x0, y1 - y0, round(x0 - origin[0]), y0 - origin[1]]


def main() -> None:
	checkout = Path(sys.argv[1])
	cells = [canvas(view, 40) for view in views(checkout)]
	sprites = json.loads((ART / "sprites.json").read_text())
	barge = anchors(sprites)
	parts = [ends(cells[n], direction, cells[(n + 4) % 8]) for n, direction in enumerate(DIRECTIONS)]
	steps = {}
	for n, direction in enumerate(DIRECTIONS):
		if direction in PUSHER_NEAR:
			continue
		steps[direction] = fitted_steps(cells[n], parts[n])
	for direction in PUSHER_NEAR:
		steps[direction] = steps[DIRECTIONS[(DIRECTIONS.index(direction) + 4) % 8]]
	share = half_share(parts[DIRECTIONS.index("E")], steps["E"])
	print("lighter slices", steps, "share", share)
	packer = Packer()
	entries = {}
	for key, rows in CONVOYS.items():
		entry = {"sheet": SHEET, "hull": [], "loads": {}}
		for n, direction in enumerate(DIRECTIONS):
			built = convoy(cells[n], parts[n], steps[direction], share, rows)
			x0, y0, x1, y1 = bbox(built.hull)
			origin = ((x0 + x1) / 2 - barge[n][0], y1 - barge[n][1])
			entry["hull"].append(sprite_row(packer, built.hull, origin))
			for hold, looks in built.loads.items():
				for label, pixels in looks.items():
					entry["loads"].setdefault(str(hold), {}).setdefault(label, []).append(
						sprite_row(packer, pixels, origin) if pixels.any() else [0, 0, 1, 1, 0, 0])
			if direction == "W":
				entry["purchase"] = sprite_row(packer, built.hull, ((x0 + x1) / 2, (y0 + y1) // 2))
		entries[key] = entry
	palette = Image.open(ART / "ships_sprites.png").getpalette()
	packer.image(palette).save(ART / SHEET, optimize=True)
	sprites.update(entries)
	(ART / "sprites.json").write_text(json.dumps(sprites, indent=1) + "\n")


if __name__ == "__main__":
	main()
