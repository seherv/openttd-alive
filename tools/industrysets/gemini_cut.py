"""Steps shared by the scripts that cut a picked Gemini picture into 1x OpenTTD industry tile sprites.

Gemini redraws a mockup crop as pixel art with soft block edges and a blue halo. These steps read one game pixel per
block, clean the edges, map to the OpenTTD palette and lay the cells out on a FIRS style sheet.
"""
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image

OPENGFX = Path("/usr/share/openttd/baseset/ogfx1_base.grf")
GROUND_H = 31
BLUE = 0
WHITE = 255
COMPANY = range(198, 206)
# Neutral grays, browns, tans, pale yellows and lavender grays. The cool gray ramp (16-23) splits Gemini's near
# neutral roofs into blotches. Also out: the greens, reds, purples and plain blues the art never uses, the company
# colours, and the pink placeholders and animated colours a static sprite must not use.
ART_SLOTS = [*range(1, 16), *range(24, 40), *range(50, 80), *range(104, 136)]
# For ground: the palette has no warm gray near Gemini's concrete, and its nearest tans speckle it like dirt.
NEUTRAL = list(range(1, 16))
# Greens no lighter than OpenGFX grass's top shades, since a brighter lawn or pitch jumps out of the map (user, 2026-11-10).
GRASS_GREENS = [*range(80, 85), *range(88, 92), *range(96, 99)]
# The building cuts' colours: every static colour but the cool gray ramp and the greens outside GRASS_GREENS. The ramp
# splits flat gray roofs into blotches. The dropped greens include mint glass and copper, so a recut of an older store
# changes those.
SLOTS = sorted({*range(1, 16), *range(24, 80), *range(104, 198), *range(210, 215), *GRASS_GREENS})
# The DOS palette's static colour ramps, dark to light, as the palette lays them out. The company ramps (198-205 and
# the second colour's 80-87) are among them, since OpenGFX dithers its company colour pixels along the ramp too.
RAMPS = [
	range(1, 16), range(16, 24), range(24, 32), range(32, 40), range(40, 50), range(50, 53), range(53, 60), range(60, 70),
	range(70, 80), range(80, 88), range(88, 96), range(96, 104), range(104, 112), range(112, 122), range(122, 128),
	range(128, 136), range(136, 144), range(144, 154), range(154, 162), range(162, 170), range(170, 178),
	range(178, 185), range(185, 192), range(192, 198), COMPANY, range(206, 210), range(214, 209, -1),
]


def downsample(picture: Path, grid_x: tuple[float, float], grid_y: tuple[float, float], crop: tuple[int, int]) -> np.ndarray:
	"""One game pixel per Gemini block, the median of its centre so the soft block edges drop out.

	Args:
		picture: Gemini's redraw of a mockup crop.
		grid_x: Centre of the first block column and the block pitch, fitted to the picture's block edges.
		grid_y: The same for rows.
		crop: Rows and columns of game pixels to read.

	Returns:
		The picture at game size, as float RGB.
	"""
	source = np.asarray(Image.open(picture).convert("RGB")).astype(float)
	rows, cols = crop
	out = np.zeros((rows, cols, 3))
	for j in range(rows):
		for i in range(cols):
			cx = round(grid_x[0] + grid_x[1] * i)
			cy = round(grid_y[0] + grid_y[1] * j)
			block = source[max(cy - 2, 0):cy + 3, max(cx - 2, 0):cx + 3].reshape(-1, 3)
			out[j, i] = np.median(block, 0)
	return out


def fit_grid(picture: Path, crop: tuple[int, int]) -> tuple[tuple[float, float], tuple[float, float]]:
	"""Finds Gemini's block grid from the block edges: the pitch and phase whose edge lines collect the most colour change.

	Returns:
		grid_x and grid_y for downsample, each the first block centre and the pitch.
	"""
	source = np.asarray(Image.open(picture).convert("RGB")).astype(float)
	grids = []
	for axis, count in ((1, crop[1]), (0, crop[0])):
		change = np.abs(np.diff(source, axis=axis)).sum(2).sum(1 - axis)
		size = source.shape[axis]
		approx = size / count
		best = (-1.0, 0.0, approx)
		for pitch in np.arange(approx * 0.97, approx * 1.03, 0.002):
			for phase in np.arange(0, pitch, 0.1):
				edges = phase + pitch * np.arange(count + 1) - 0.5
				edges = edges[(edges >= 0) & (edges < len(change) - 1)]
				if not len(edges):
					continue
				score = np.interp(edges, np.arange(len(change)), change).mean()
				if score > best[0]:
					best = (score, phase, pitch)
		_, phase, pitch = best
		# A phase near the pitch is the same edge set as one near 0, minus the first edge.
		if phase > pitch / 2:
			phase -= pitch
		grids.append((phase + pitch / 2 - 0.5, pitch))
	return grids[0], grids[1]


def owners(picture_mask: np.ndarray, tile_masks: dict[tuple[int, int], np.ndarray]) -> np.ndarray:
	"""Which tile each drawn pixel belongs to, as an index into tile_masks, -1 for background.

	A pixel inside the mockup buildings goes to the front-most tile covering it, any other to the nearest building, so
	a part Gemini drew taller or wider still ends up on its own tile. Pixels over 64 px from every building stay -1.
	"""
	tiles = list(tile_masks)
	distance = np.full((len(tiles), *picture_mask.shape), np.inf)
	for n, tile in enumerate(tiles):
		reached = tile_masks[tile].copy()
		step = 0
		while not reached.all() and step < 64:
			distance[n][reached & np.isinf(distance[n])] = step
			reached = grow(reached)
			step += 1
	depth = np.array([sum(tile) for tile in tiles])
	inside = distance == 0
	front = np.where(inside, depth[:, None, None], -1).argmax(0)
	nearest = distance.argmin(0)
	out = np.where(inside.any(0), front, nearest)
	return np.where(picture_mask & np.isfinite(distance).any(0), out, -1)


def is_background(scene: np.ndarray) -> np.ndarray:
	r, g, b = scene[..., 0], scene[..., 1], scene[..., 2]
	return (b > 170) & (r < 80) & (g < 80)


def grow(mask: np.ndarray, steps: int = 1) -> np.ndarray:
	out = mask.copy()
	height, width = mask.shape
	for _ in range(steps):
		# Padded rather than rolled, so a shape at one edge never grows in at the opposite one.
		padded = np.pad(out, 1)
		for dy in (0, 1, 2):
			for dx in (0, 1, 2):
				out |= padded[dy:dy + height, dx:dx + width]
	return out


def drop_isolated(mask: np.ndarray) -> np.ndarray:
	neighbours = sum(np.roll(np.roll(mask, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx)
	return mask & (neighbours > 0)


def smooth(scene: np.ndarray, steps: int = 2, tolerance: float = 20) -> np.ndarray:
	"""Evens out Gemini's colour noise inside flat areas so each ends up on one palette slot. Steps above the tolerance stay sharp."""
	out = scene.copy()
	for _ in range(steps):
		total = np.zeros_like(out)
		count = np.zeros(out.shape[:2])
		for dy in (-1, 0, 1):
			for dx in (-1, 0, 1):
				shifted = np.roll(np.roll(out, dy, 0), dx, 1)
				near = np.abs(shifted - out).sum(2) < tolerance
				total += shifted * near[..., None]
				count += near
		out = total / count[..., None]
	return out


def dehalo(scene: np.ndarray, background: np.ndarray) -> np.ndarray:
	"""Unmix the blue that Gemini's soft edges blended into every pixel touching the background."""
	edge = grow(background) & ~background
	r, g, b = scene[..., 0], scene[..., 1], scene[..., 2]
	alpha = np.clip((b - np.maximum(r, g)) / 255, 0, 0.6)
	unmixed = scene.copy()
	unmixed[..., 2] = (b - 255 * alpha) / (1 - alpha)
	unmixed[..., 0] = r / (1 - alpha)
	unmixed[..., 1] = g / (1 - alpha)
	out = scene.copy()
	out[edge] = np.clip(unmixed[edge], 0, 255)
	return out


def diamond(height: int = GROUND_H) -> np.ndarray:
	"""The game's flat tile at 1x: 4 px wide at the tips, 64 px across the middle row."""
	mask = np.zeros((height, 64), bool)
	for row in range(height):
		half = min(row, height - 1 - row)
		mask[row, 30 - 2 * half:34 + 2 * half] = True
	return mask


def to_lab(rgb: np.ndarray) -> np.ndarray:
	linear = rgb / 255
	linear = np.where(linear > 0.04045, ((linear + 0.055) / 1.055) ** 2.4, linear / 12.92)
	xyz = linear @ np.array([[0.4124, 0.2126, 0.0193], [0.3576, 0.7152, 0.1192], [0.1805, 0.0722, 0.9505]])
	xyz /= np.array([0.9505, 1.0, 1.089])
	f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
	return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def from_lab(lab: np.ndarray) -> np.ndarray:
	"""RGB from to_lab's Lab, unclipped."""
	fy = (lab[..., 0] + 16) / 116
	f = np.stack([fy + lab[..., 1] / 500, fy, fy - lab[..., 2] / 200], -1)
	xyz = np.where(f > 0.206893, f ** 3, (f - 16 / 116) / 7.787) * np.array([0.9505, 1.0, 1.089])
	linear = xyz @ np.linalg.inv(np.array([[0.4124, 0.2126, 0.0193], [0.3576, 0.7152, 0.1192], [0.1805, 0.0722, 0.9505]]))
	linear = np.clip(linear, 0, None)
	return 255 * np.where(linear > 0.0031308, 1.055 * linear ** (1 / 2.4) - 0.055, 12.92 * linear)


def nearest(colours: np.ndarray, palette: np.ndarray, slots: list[int]) -> np.ndarray:
	"""Palette index closest in Lab to each colour, picked from the given slots only."""
	choices = to_lab(palette[slots].astype(float))
	distance = ((to_lab(colours)[:, None, :] - choices[None, :, :]) ** 2).sum(2)
	return np.array(slots)[distance.argmin(1)]


def quantise(scene: np.ndarray, mask: np.ndarray, palette: np.ndarray, slots: list[int] = ART_SLOTS) -> np.ndarray:
	"""Palette indices for the masked pixels, 0 elsewhere. Saturated blue goes to the company colour ramp."""
	out = np.zeros(mask.shape, np.uint8)
	r, b = scene[..., 0], scene[..., 2]
	door = mask & ((b - r) > 50)
	plain = mask & ~door
	out[plain] = nearest(scene[plain], palette, slots)
	out[door] = nearest(scene[door], palette, list(COMPANY))
	return out


def shade_steps(palette: np.ndarray, slots: list[int]) -> tuple[np.ndarray, np.ndarray]:
	"""For each slot, the nearest slot of about the same hue one shade darker and one lighter, 0 where none is close."""
	lab = to_lab(palette.astype(float))
	darker = np.zeros(256, np.uint8)
	lighter = np.zeros(256, np.uint8)
	for index in slots:
		hue_gap = np.hypot(lab[slots, 1] - lab[index, 1], lab[slots, 2] - lab[index, 2])
		lightness_gap = lab[slots, 0] - lab[index, 0]
		near = hue_gap < 12
		below = near & (lightness_gap < -3) & (lightness_gap > -14)
		above = near & (lightness_gap > 3) & (lightness_gap < 14)
		if below.any():
			darker[index] = np.array(slots)[below][np.argmax(lightness_gap[below])]
		if above.any():
			lighter[index] = np.array(slots)[above][np.argmin(lightness_gap[above])]
	return darker, lighter


# OpenGFX's industries and FISH's ships top out near lightness 75 with almost no pure white and keep most paint under
# chroma 45, where Seedream paints white decks and tanks near 100 and containers past 60. The knees press toward that
# range short of clamping to it, so shading above them survives.
TONE_KNEE = 50.0
TONE_SLOPE = 0.55
CHROMA_KNEE = 40.0
CHROMA_SLOPE = 0.6


def toned(lab: np.ndarray) -> np.ndarray:
	"""Lab colours with highlights and loud paint pressed toward the base set's range, mid tones and shadows kept."""
	out = lab.copy()
	lightness = out[..., 0]
	out[..., 0] = np.where(lightness > TONE_KNEE, TONE_KNEE + (lightness - TONE_KNEE) * TONE_SLOPE, lightness)
	chroma = np.hypot(out[..., 1], out[..., 2])
	scale = np.where(chroma > CHROMA_KNEE, (CHROMA_KNEE + (chroma - CHROMA_KNEE) * CHROMA_SLOPE) / np.maximum(chroma, 1e-6), 1.0)
	out[..., 1:] *= scale[..., None]
	return out


GRAIN_SHARE = 0.35
# The share on whites (Lab lightness WHITE_LIGHTNESS and up, chroma under WHITE_CHROMA), since 0.35 read as speckle on
# a large white roof. 90 takes in the light gray 14 (232), which reads white on a roof.
WHITE_GRAIN = 0.2
WHITE_LIGHTNESS = 90.0
WHITE_CHROMA = 15.0
# The neutral and cool gray ramps, which always grain along themselves, since shade_steps moves a light gray to the
# nearest lilac or tinted white and that flecks a roof.
GRAY_RAMPS = [range(1, 16), range(16, 24)]


def ramp_steps(ramp: list[int]) -> tuple[np.ndarray, np.ndarray]:
	"""shade_steps along a ramp listed dark to light, for a ramp whose hue drifts more than shade_steps allows."""
	darker = np.zeros(256, np.uint8)
	lighter = np.zeros(256, np.uint8)
	darker[ramp[1:]] = ramp[:-1]
	lighter[ramp[:-1]] = ramp[1:]
	return darker, lighter


def grain_steps(palette: np.ndarray, slots: list[int]) -> tuple[np.ndarray, np.ndarray]:
	"""shade_steps of slots, the grays on their own ramps, and for any colour left with no step either way, its RAMPS
	neighbours.

	shade_steps finds nothing for the saturated reds, oranges and yellows, whose ramp neighbours sit too far in Lab, nor
	for the company colours and any colour outside slots, so those areas stayed flat. A colour in slots steps only to
	neighbours in slots.
	"""
	darker, lighter = shade_steps(palette, slots)
	allowed = set(slots)
	for ramp in GRAY_RAMPS:
		gray_darker, gray_lighter = ramp_steps([index for index in ramp if index in allowed])
		on_ramp = [index for index in ramp if index in allowed]
		darker[on_ramp] = gray_darker[on_ramp]
		lighter[on_ramp] = gray_lighter[on_ramp]
	for ramp in RAMPS:
		members = list(ramp)
		for n, index in enumerate(members):
			if darker[index] or lighter[index]:
				continue
			usable = [member for member in members if member in allowed] if index in allowed else members
			position = usable.index(index)
			if position > 0:
				darker[index] = usable[position - 1]
			if position < len(usable) - 1:
				lighter[index] = usable[position + 1]
	return darker, lighter


def grain(indices: np.ndarray, palette: np.ndarray, slots: list[int], share: float = GRAIN_SHARE, seed: int = 0,
	steps: tuple[np.ndarray, np.ndarray] | None = None, narrow: bool = False, white_share: float = WHITE_GRAIN) -> np.ndarray:
	"""Swaps a share of each flat area's pixels for the next shade up or down, so it carries the noise of the game's
	own art instead of one smooth slot (user, 2026-11-10). Edges and lines stay as quantised. steps replaces the
	grain_steps of slots. Whites take at most white_share. narrow counts a pixel flat when its four side neighbours
	are drawn and it matches one above or below and one beside it, for parts too narrow to hold a 3x3 block of one
	colour, as on a ship or a container."""
	padded = np.pad(indices, 1, mode="edge")
	height, width = indices.shape
	flat = indices != 0
	if narrow:
		around = np.pad(indices, 1)
		up, down = around[:-2, 1:-1], around[2:, 1:-1]
		left, right = around[1:-1, :-2], around[1:-1, 2:]
		drawn = (up != 0) & (down != 0) & (left != 0) & (right != 0)
		flat &= drawn & ((up == indices) | (down == indices)) & ((left == indices) | (right == indices))
	else:
		for dy in (0, 1, 2):
			for dx in (0, 1, 2):
				flat &= padded[dy:dy + height, dx:dx + width] == indices
	darker, lighter = steps if steps is not None else grain_steps(palette, slots)
	lab = to_lab(palette.astype(float))
	white = (lab[:, 0] >= WHITE_LIGHTNESS) & (np.hypot(lab[:, 1], lab[:, 2]) < WHITE_CHROMA)
	shares = np.where(white, min(share, white_share), share)
	rng = np.random.default_rng(seed)
	swap = flat & (rng.random(indices.shape) < shares[indices])
	coin = rng.random(indices.shape) < 0.5
	toward_first = np.where(coin, darker[indices], lighter[indices])
	toward_second = np.where(coin, lighter[indices], darker[indices])
	# A ramp's end has a step one way only, so the share holds there too.
	toward = np.where(toward_first != 0, toward_first, toward_second)
	out = indices.copy()
	chosen = swap & (toward != 0)
	out[chosen] = toward[chosen]
	return out


# OpenGFX's own shade steps on its gray ramp jump 5.7 to 7.6 in Lab lightness. The cotton modules' yellow (slot 190)
# grained to slot 51, only 3.2 lighter, and read as one flat colour at game size (user, 2026-12-02).
VISIBLE_JUMP = 5.0
# With the narrow test, this share brings our industry sheets' share of alike neighbour pixels to 0.31-0.37, inside
# FIRS's 0.30-0.44 (OpenGFX's industries 0.28). The 3x3 test at 0.35 left them at 0.45-0.71.
VISIBLE_SHARE = 0.5
# The greenhouse's polytunnels kept reading as smooth white at 0.2, and 0.35 reads as film texture at game size.
VISIBLE_WHITE_SHARE = 0.35
# Stores stand among town houses, whose OpenGFX sprites have 0.50 of neighbour pairs alike. These shares bring the store
# sheets from 0.42-0.74 to 0.30-0.52, median 0.42, where the industry shares would leave them grainier than the houses.
STORE_SHARE = 0.35
STORE_WHITE_SHARE = 0.25


def visible_steps(palette: np.ndarray, slots: list[int]) -> tuple[np.ndarray, np.ndarray]:
	"""grain_steps walked on along the same direction until the lightness jump reaches VISIBLE_JUMP, 0 where it never
	does, so grain then steps the other way."""
	lightness = to_lab(palette.astype(float))[:, 0]
	walked_both = []
	for steps in grain_steps(palette, slots):
		walked = np.zeros(256, np.uint8)
		for index in range(256):
			step = int(steps[index])
			# Bounded, since a ramp fallback step may turn back toward a colour already passed.
			for _ in range(8):
				if not step or abs(lightness[step] - lightness[index]) >= VISIBLE_JUMP or not steps[step]:
					break
				step = int(steps[step])
			if step and abs(lightness[step] - lightness[index]) >= VISIBLE_JUMP:
				walked[index] = step
		walked_both.append(walked)
	return walked_both[0], walked_both[1]


def visible_grain(indices: np.ndarray, palette: np.ndarray, slots: list[int], seed: int = 0,
	share: float = VISIBLE_SHARE, white_share: float = VISIBLE_WHITE_SHARE) -> np.ndarray:
	"""grain for building art drawn in 1 and 2 pixel stripes (siding, ribs, roof sheets), which the 3x3 test never
	reaches: the narrow test and steps of at least VISIBLE_JUMP (user, 2026-12-02). Stores pass STORE_SHARE and
	STORE_WHITE_SHARE."""
	steps = visible_steps(palette, slots)
	return grain(indices, palette, slots, share=share, seed=seed, steps=steps, narrow=True, white_share=white_share)


def cut(indices: np.ndarray, left: int, top: int, height: int) -> np.ndarray:
	"""A building cell, 64 wide, ending on picture row top + 31, the tile's bottom tip in the game."""
	bottom = top + 32
	cell = np.zeros((height, 64), np.uint8)
	source = indices[max(bottom - height, 0):bottom, left:left + 64]
	cell[height - source.shape[0]:] = source
	return cell


def tight_height(cell: np.ndarray) -> int:
	"""Rows from the topmost drawn pixel to the bottom, never less than a flat tile."""
	used = np.where(cell.any(1))[0]
	if used.size == 0:
		return GROUND_H
	return max(cell.shape[0] - used[0], GROUND_H)


def sheet_image(ground: list[np.ndarray], buildings: list[np.ndarray], palette: np.ndarray) -> Image.Image:
	"""FIRS sheet layout: ground cells in the row at y=10, building cells in the row at y=60, 70 px apart, white around."""
	width = 10 + 70 * max(len(ground), len(buildings))
	height = 60 + max(c.shape[0] for c in buildings) + 10
	canvas = np.full((height, width), WHITE, np.uint8)
	for n, cell in enumerate(ground):
		canvas[10:10 + cell.shape[0], 10 + 70 * n:74 + 70 * n] = cell
	for n, cell in enumerate(buildings):
		canvas[60:60 + cell.shape[0], 10 + 70 * n:74 + 70 * n] = cell
	image = Image.fromarray(canvas, "P")
	image.putpalette(palette.astype(np.uint8).flatten().tolist())
	return image


def building_cells(sheet: np.ndarray) -> list[np.ndarray]:
	"""Reads the building row back out of a sheet that sheet_image wrote, each cell down to the white below it."""
	cells = []
	left = 10
	while left + 64 <= sheet.shape[1] and sheet[60, left] != WHITE:
		column = sheet[60:, left:left + 64]
		white_rows = np.nonzero((column == WHITE).all(1))[0]
		height = white_rows[0] if len(white_rows) else column.shape[0]
		cells.append(column[:height])
		left += 70
	return cells


def opengfx_sprites(work: Path, wanted: dict[str, str]) -> dict[str, np.ndarray]:
	"""Sprites of the system OpenGFX by number, as palette indices, decoded once with grfcodec into the work folder.

	Args:
		work: The scratch folder that keeps the decode.
		wanted: Each sprite number, as the NFO writes it, and the name to return it under.

	Returns:
		Each named sprite.
	"""
	out = work / "opengfx"
	nfo = out / "sprites" / f"{OPENGFX.stem}.nfo"
	if not nfo.exists():
		out.mkdir(parents=True, exist_ok=True)
		(out / OPENGFX.name).write_bytes(OPENGFX.read_bytes())
		subprocess.run(["grfcodec", "-d", OPENGFX.name, "-p", "1"], cwd=out, check=True, capture_output=True, timeout=300)
	sprites = {}
	for line in nfo.read_text(encoding="latin-1").splitlines():
		fields = line.split()
		if len(fields) < 7 or fields[0] not in wanted:
			continue
		x, y, width, height = map(int, fields[3:7])
		sheet = Image.open(out / fields[1])
		sprites[wanted[fields[0]]] = np.asarray(sheet.crop((x, y, x + width, y + height)))
	return sprites


def opengfx_tiles(work: Path) -> dict[str, np.ndarray]:
	"""Flat grass, concrete, bare land and straight roads from the system OpenGFX."""
	return opengfx_sprites(work, {"3981": "grass", "1420": "concrete", "3924": "bare", "1332": "road_y", "1333": "road_x"})


def compose(ground: dict[tuple[int, int], np.ndarray], buildings: dict[tuple[int, int], np.ndarray], margin: int = 4) -> np.ndarray:
	"""Draws tiles the way the game does, all ground first, then buildings back to front, on a canvas that fits them."""
	tiles = ground.keys() | buildings.keys()
	tallest = max([GROUND_H, *(cell.shape[0] for cell in buildings.values())])
	left = min((x - y) * 32 for x, y in tiles) - margin
	top = min((x + y) * 16 for x, y in tiles) - (tallest - GROUND_H) - margin
	width = max((x - y) * 32 for x, y in tiles) + 64 + margin - left
	height = max((x + y) * 16 for x, y in tiles) + GROUND_H + margin - top
	canvas = np.zeros((height, width), np.uint8)

	def paste(cell: np.ndarray, tile: tuple[int, int]) -> None:
		x, y = tile
		column = (x - y) * 32 - left
		row = (x + y) * 16 + GROUND_H - cell.shape[0] - top
		target = canvas[row:row + cell.shape[0], column:column + cell.shape[1]]
		opaque = cell != BLUE
		target[opaque] = cell[opaque]

	for tile, cell in sorted(ground.items(), key=lambda t: sum(t[0])):
		paste(cell, tile)
	for tile, cell in sorted(buildings.items(), key=lambda t: sum(t[0])):
		paste(cell, tile)
	return canvas


def save(indices: np.ndarray, palette: np.ndarray, path: Path, scale: int = 1) -> None:
	image = Image.fromarray(indices, "P")
	image.putpalette(palette.astype(np.uint8).flatten().tolist())
	image.resize((image.width * scale, image.height * scale), Image.NEAREST).save(path)
