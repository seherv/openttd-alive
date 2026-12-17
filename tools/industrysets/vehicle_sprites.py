# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Cuts a picked Gemini redraw of a vehicle mockup into 1x road vehicle sprites: `INDSETS_WORK=<dir> uv run vehicle_sprites.py <name> [picture] [scale]`.

Reads art/<name>/gemini_picked.png (its source option's for a cut-only option), or the named picture there, and writes
beside it <option>_sprites.png (each vehicle's
eight views in a row, in the game's order N to NW, the three it mirrors flipped from their partners), sprites.json with
each sprite's place, size and offset on the sheet, and preview_3x.png. <option> is the folder's last part. The preview shows the new sprites, each new
semitrailer coupled behind the tractor on the straight road views, then the mockup's `beside` vehicles from earlier cuts
and the vanilla MPS Regal Bus. Needs grfcodec.
"""
import colorsys
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import page
from gemini_cut import (
	OPENGFX, dehalo, downsample, drop_isolated, fit_grid, grain, grain_steps, grow, is_background, nearest, opengfx_tiles, owners, save,
	from_lab, smooth, to_lab, toned,
)
from vehicles import (
	BEHIND, BLUE, COMPANY_GREEN, DIRECTIONS, DRAWN, HEADING, LENGTHS, MIRRORED, MOCKUP, MOCKUPS, SIZE, TRACTOR, TRAILERS, VANILLA_PLACE,
	VehicleMockup,
)

ART = Path(__file__).resolve().parent.parent.parent / "art"
PALETTE_SHEET = ART / "bugfarm" / "bugfarm_sprites.png"
COMPANY_FIRST = 198
# Every static colour. The company ramp is left to the body test, 215 to 226 are pink placeholders, 227 up animated.
SLOTS = [*range(1, 198), *range(206, 215)]
# The DOS palette's greens, which only body paint can take.
GREEN_SLOTS = [*range(80, 104), *range(206, 210)]
# The DOS palette's gray ramp, light to the top, that a white part's body paint takes by its company ramp step.
WHITE_RAMP = np.array([9, 10, 11, 12, 13, 14, 15, 15], np.uint8)
# How far past its mockup view Gemini's drawing of a view can reach. Its short food truck's side view stands 6 pixels taller.
REACH = 6
# How much bluer than its red and green a pixel is when it is background seen through a slat gap, and the dark it takes.
GAP_BLUE = 60
# How much redder than its green a pixel at least as blue as red is when it is background blended into a red light.
PURPLE_RED = 50
INSIDE = 3
# The vehicles with background blended into them, in slat gaps or the SUV's back edge. Only these get the gap rule,
# since glass can be as blue.
BLENDED = {"stock_truck", "suv"}
CELL = 40
# The DOS palette's neutral grays, dark to light.
GRAY_RAMP = list(range(1, 16))
# How light and how near gray a pixel is to quantise onto the gray ramp alone, in Lab.
PALE_LIGHTNESS = 70
PALE_CHROMA = 12
VANILLA_BUS = 3284
# The company ramp as company colour red (recolour sprite 779) shows it, so the preview's paint stands apart from the ground.
PREVIEW_COMPANY = np.array([179, 180, 181, 182, 183, 164, 165, 166], np.uint8)
PREVIEW_GROUND = 4


def is_body(scene: np.ndarray) -> np.ndarray:
	"""Gemini's green body paint, which the game repaints in the owner's colour: a green or yellow green, not gray or black."""
	flat = scene.reshape(-1, 3) / 255
	hsv = np.array([colorsys.rgb_to_hsv(*pixel) for pixel in flat]).reshape(scene.shape)
	hue = hsv[..., 0] * 360
	return (hue >= 62) & (hue <= 170) & (hsv[..., 1] > 0.2) & (hsv[..., 2] > 0.15)


def is_window(indices: np.ndarray, palette: np.ndarray) -> np.ndarray:
	"""Gemini's glass, a static blue such as slot 129, which no white part has."""
	rgb = palette[indices] / 255
	top = rgb.max(-1)
	saturation = np.where(top > 0, (top - rgb.min(-1)) / np.maximum(top, 1e-9), 0)
	return (rgb[..., 2] == top) & (rgb[..., 2] > rgb[..., 0]) & (saturation > 0.35)


def static_slots(palette: np.ndarray) -> list[int]:
	"""The static colours a pixel can take, less the saturated blues, which only Gemini's tint of dark gaps reaches."""
	out = []
	for slot in SLOTS:
		hue, saturation, _ = colorsys.rgb_to_hsv(*(palette[slot] / 255))
		if 200 <= hue * 360 <= 260 and saturation > 0.6:
			continue
		out.append(slot)
	return out


def quantise(scene: np.ndarray, mask: np.ndarray, palette: np.ndarray, white: np.ndarray, cab: np.ndarray, gaps: bool,
	match_base_set: bool = False) -> np.ndarray:
	"""Body paint onto the company ramp by its lightness, the rest onto static colours, so no green stays static.

	Body paint is a green pixel, or one whose nearest static colour is a green, such as a panel's dull edge. On a white
	part, unless it sits beside glass near the cab, it takes the gray ramp step for that lightness instead, as does
	paint Gemini drew next to a white part away from any cab, such as a reefer's bottom edge.

	Args:
		scene: The picture at game size, as float RGB.
		mask: The pixels of one view.
		palette: The DOS palette the slots count in.
		white: The pixels of the view's white parts.
		cab: Where a white pixel beside glass can be a cab pillar.
		gaps: Whether the view has see-through slat gaps, whose blurred background becomes the dark inside.
		match_base_set: Whether the static and gray picks read the scene's `toned` colours. The pale and body tests and
			the company step keep its own light, so they cover the same pixels and the ramp keeps its top shades.

	Returns:
		Palette indices for the masked pixels, 0 elsewhere.
	"""
	lab = to_lab(scene)
	picked = np.clip(from_lab(toned(lab)), 0, 255) if match_base_set else scene
	out = np.zeros(mask.shape, np.uint8)
	out[mask] = nearest(picked[mask], palette, static_slots(palette))
	# A light near-gray pixel, such as a white roof, stays on the gray ramp, since its nearest slot can be a warm or lilac white.
	pale = mask & (lab[..., 0] > PALE_LIGHTNESS) & (np.hypot(lab[..., 1], lab[..., 2]) < PALE_CHROMA)
	out[pale] = nearest(picked[pale], palette, GRAY_RAMP)
	if gaps:
		# Background Gemini blurred into the gaps between slats, which the nearest colour reads as lilac.
		# A red light beside it blends to purple instead.
		red, green, blue = np.moveaxis(scene, -1, 0)
		purple = (blue >= red) & (red - green > PURPLE_RED)
		gap = mask & (purple | (blue - np.maximum(red, green) > GAP_BLUE))
		out[gap] = INSIDE
	body = mask & (is_body(scene) | np.isin(out, GREEN_SLOTS))
	ramp_lightness = to_lab(np.array(COMPANY_GREEN, float))[:, 0]
	body_lightness = to_lab(scene[body])[:, 0]
	steps = np.zeros(mask.shape, np.intp)
	steps[body] = np.abs(body_lightness[:, None] - ramp_lightness[None, :]).argmin(1)
	out[body] = COMPANY_FIRST + steps[body]
	# Gemini can draw a windscreen higher than the mockup, so a white pixel beside glass is a cab pillar.
	glass = mask & ~body & is_window(out, palette)
	pillar = np.zeros_like(glass)
	pillar[:, 1:] |= glass[:, :-1]
	pillar[:, :-1] |= glass[:, 1:]
	paint = body & (white | (grow(white, REACH) & ~cab)) & ~(pillar & cab)
	out[paint] = WHITE_RAMP[steps[paint]]
	return out


def white_parts(drawn: np.ndarray, white: np.ndarray) -> np.ndarray:
	"""A view's white parts spread to the pixels Gemini drew past the mockup. Each such pixel takes the nearer of white and the rest."""
	other = drawn & ~white
	white = white.copy()
	for _ in range(REACH):
		free = ~(white | other)
		white_step = grow(white) & free
		other_step = grow(other) & free
		white |= white_step & ~other_step
		other |= other_step
	return white


# Each turn view's forward sign per axis. The engine draws it back by half the shortening (RoadVehicle::UpdateDeltaXY), so the cut moves it forward.
TURN_FORWARD = {"N": (-1, -1), "E": (-1, 1), "S": (1, 1)}


def calibration() -> dict[str, tuple[int, int]]:
	"""Where each view's frame origin sits from the vehicle's position in game: the bus mockup placed as the vanilla bus stands."""
	out = {}
	for direction in DRAWN:
		ys, xs = np.nonzero(np.asarray(MOCKUP.layer("bus", direction))[..., 3])
		dx, dy = MOCKUP.origin("bus", direction)
		middle, bottom = VANILLA_PLACE[direction]
		width = int(xs.max() - xs.min() + 1)
		out[direction] = (middle - (int(xs.min()) + width // 2 - dx), bottom - (int(ys.max()) + 1 - dy))
	return out


def placed(mockup: VehicleMockup, vehicle: str, direction: str, corner: tuple[int, int], origins: dict[str, tuple[int, int]]) -> tuple[int, int]:
	"""A sprite's offset from its scene corner: its frame origin where the bus mockup's stands, front kept for a shortened vehicle.

	Args:
		mockup: The mockup the sprite was cut from.
		vehicle: The vehicle drawn.
		direction: The drawn view.
		corner: The sprite's top left pixel in the scene.
		origins: Each view's frame origin from the vehicle's position, from calibration.

	Returns:
		The sprite's x and y offset.
	"""
	dx, dy = mockup.origin(vehicle, direction)
	cx, cy = origins[direction]
	xrel, yrel = cx + corner[0] - dx, cy + corner[1] - dy
	if direction not in TURN_FORWARD:
		return xrel, yrel
	half_shorten = (8 - LENGTHS.get(vehicle, 8)) // 2
	wx, wy = (half_shorten * sign for sign in TURN_FORWARD[direction])
	return xrel + 2 * (wy - wx), yrel + wx + wy


def drift(mine: np.ndarray, layer: np.ndarray) -> tuple[int, int]:
	"""How far Gemini moved a view from the mockup's: its middle column and bottom row against the mockup view's."""
	def middle_bottom(mask: np.ndarray) -> tuple[int, int]:
		ys, xs = np.nonzero(mask)
		return (int(xs.min()) + int(xs.max())) // 2, int(ys.max())
	(gx, gy), (mx, my) = middle_bottom(mine), middle_bottom(layer)
	return gx - mx, gy - my


def vanilla_bus(work: Path) -> list[tuple[np.ndarray, int, int]]:
	"""The MPS Regal Bus's eight views from the system OpenGFX, each with its offset, from the NFO opengfx_tiles decoded."""
	opengfx_tiles(work)
	out = work / "opengfx"
	rows = {}
	for line in (out / "sprites" / f"{OPENGFX.stem}.nfo").read_text(encoding="latin-1").splitlines():
		fields = line.split()
		if len(fields) >= 9 and fields[0].isdigit() and VANILLA_BUS <= int(fields[0]) < VANILLA_BUS + 8:
			rows[int(fields[0])] = fields
	views = []
	for number in range(VANILLA_BUS, VANILLA_BUS + 8):
		fields = rows[number]
		x, y, width, height, xrel, yrel = map(int, fields[3:9])
		sheet = np.asarray(Image.open(out / fields[1]))
		views.append((sheet[y:y + height, x:x + width], xrel, yrel))
	return views


def cut_before(folder: str, vehicle: str) -> list[tuple[np.ndarray, int, int]]:
	"""A vehicle another cut wrote, its eight views and offsets read back from that folder's sheet and sprites.json."""
	art = ART / folder
	sheet = np.asarray(Image.open(art / f"{Path(folder).name}_sprites.png"))
	places = json.loads((art / "sprites.json").read_text())[vehicle]
	return [(sheet[y:y + height, x:x + width], xrel, yrel) for x, y, width, height, xrel, yrel in places]


Sprite = tuple[np.ndarray, int, int]


def coupled(tractor: list[Sprite], trailer: list[Sprite]) -> list[list[Sprite]]:
	"""A trailer's eight cells behind the tractor: on the straight road views the tractor's length behind it, the farther
	part drawn first as the game sorts them, and on the turn views the trailer alone, since a turn splits them."""
	cells = []
	for d, direction in enumerate(DIRECTIONS):
		if direction not in BEHIND:
			cells.append([trailer[d]])
			continue
		sprite, xrel, yrel = trailer[d]
		bx, by = BEHIND[direction]
		behind = (sprite, xrel + bx * LENGTHS[TRACTOR], yrel + by * LENGTHS[TRACTOR])
		tractor_nearer = sum(HEADING[MIRRORED.get(direction, direction)]) > 0
		cells.append([behind, tractor[d]] if tractor_nearer else [tractor[d], behind])
	return cells


def preview(rows: list[list[list[Sprite]]], ground: np.ndarray) -> np.ndarray:
	"""Each row's eight cells on flat tiles, each sprite's vehicle position at the tile's middle, all ground drawn first."""
	canvas = np.full((CELL * len(rows) + 8, CELL * 8 + 32), PREVIEW_GROUND, np.uint8)
	middles = [(36 + d * CELL, 24 + r * CELL) for r in range(len(rows)) for d in range(8)]
	for cx, cy in middles:
		tile = canvas[cy - 15:cy - 15 + ground.shape[0], cx - 31:cx - 31 + ground.shape[1]]
		tile[ground != 0] = ground[ground != 0]
	for (cx, cy), cell in zip(middles, [cell for cells in rows for cell in cells]):
		for sprite, xrel, yrel in cell:
			target = canvas[cy + yrel:cy + yrel + sprite.shape[0], cx + xrel:cx + xrel + sprite.shape[1]]
			target[sprite != 0] = sprite[sprite != 0]
	company = (canvas >= COMPANY_FIRST) & (canvas < COMPANY_FIRST + 8)
	canvas[company] = PREVIEW_COMPANY[canvas[company] - COMPANY_FIRST]
	return canvas


def main() -> None:
	mockups = {mockup.name: mockup for mockup in MOCKUPS}
	if len(sys.argv) < 2 or sys.argv[1] not in mockups:
		raise SystemExit(f"usage: vehicle_sprites.py <{' | '.join(mockups)}> [picture] [scale]")
	mockup = mockups[sys.argv[1]]
	art = ART / mockup.name
	source_art = ART / (mockup.source or mockup.name)
	picture = art / sys.argv[2] if len(sys.argv) > 2 else source_art / "gemini_picked.png"
	palette = np.array(Image.open(PALETTE_SHEET).getpalette()[:768]).reshape(256, 3)
	size = (SIZE[1], SIZE[0])

	grid_x, grid_y = fit_grid(picture, size)
	scene_raw = downsample(picture, grid_x, grid_y, size)
	background = is_background(scene_raw)
	scene = smooth(dehalo(scene_raw, background))
	views = mockup.views()
	# The guide's views share the split, so its pixels go to no vehicle, but are never cut.
	split = views + mockup.guide_views()
	layers = [np.asarray(mockup.layer(*view))[..., 3] > 0 for view in split]
	if (sum(layer.astype(int) for layer in layers) > 1).any():
		raise SystemExit("two mockup views overlap, so the cut cannot tell their pixels apart")
	# What is drawn follows the mockup Gemini saw. Today's layers only split it into views, so an edit that moves a view breaks the cut.
	reference = source_art / "reference_mockup.png"
	seen = np.asarray(Image.open(reference).convert("RGB")) if reference.exists() else np.asarray(mockup.scene())
	seen_drawn = (seen != BLUE).any(2)
	# Keyed (n, 0), since owners reads a key's sum as its depth, which no longer matters once nothing overlaps.
	seen_owner = owners(seen_drawn, {(n, 0): layer for n, layer in enumerate(layers)})
	masks = {(n, 0): seen_owner == n for n in range(len(split))}
	owner = owners(~background, masks)
	for n in range(len(split)):
		far = (owner == n) & ~grow(masks[n, 0], REACH)
		if far.any():
			print(f"{split[n][0]} {split[n][1]}: dropped {int(far.sum())} pixels over {REACH} from the view")
		owner[far] = -1

	origins = calibration()
	# Steps land only on colours quantise outputs. The company ramp is outside them, so it grains along itself alone.
	reachable = [slot for slot in static_slots(palette) if slot not in GREEN_SLOTS]
	steps = grain_steps(palette, reachable)
	drawn: dict[tuple[str, str], Sprite] = {}
	for n, (vehicle, direction) in enumerate(views):
		mine = drop_isolated(owner == n)
		shift = drift(mine, layers[n])
		if shift != (0, 0):
			print(f"{vehicle} {direction}: Gemini's middle and bottom lie {shift} pixels off the mockup's")
		# Pixels the other part of a semi covers when coupled, which the game draws this nearer part over.
		mine &= ~(np.asarray(mockup.hidden(vehicle, direction)) > 0)
		white = white_parts(layers[n], np.asarray(mockup.white_layer(vehicle, direction)) > 0)
		# Near the mockup's body paint that stays company colour, since a fridge unit beside a white box is no cab.
		layer_rgb = np.asarray(mockup.layer(vehicle, direction))[..., :3].astype(np.int64)
		paint_keys = [r << 16 | g << 8 | b for r, g, b in COMPANY_GREEN]
		layer_keys = layer_rgb[..., 0] << 16 | layer_rgb[..., 1] << 8 | layer_rgb[..., 2]
		cab = grow(np.isin(layer_keys, paint_keys) & layers[n] & ~white, 2)
		indices = grain(quantise(scene, mine, palette, white, cab, vehicle in BLENDED), palette, SLOTS, steps=steps)
		ys, xs = np.nonzero(mine)
		sprite = indices[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
		drawn[vehicle, direction] = (sprite, *placed(mockup, vehicle, direction, (int(xs.min()), int(ys.min())), origins))
	for vehicle in mockup.vehicles:
		for direction, source in MIRRORED.items():
			sprite, xrel, yrel = drawn[vehicle, source]
			sprite_mirror = sprite[:, ::-1].copy()
			xrel_mirror = -(xrel + sprite.shape[1])
			drawn[vehicle, direction] = (sprite_mirror, xrel_mirror, yrel)

	sheet = np.zeros((10 + CELL * len(mockup.vehicles), 10 + CELL * 8), np.uint8)
	places: dict[str, list[list[int]]] = {}
	for r, vehicle in enumerate(mockup.vehicles):
		places[vehicle] = []
		for d, direction in enumerate(DIRECTIONS):
			sprite, xrel, yrel = drawn[vehicle, direction]
			x, y = 10 + CELL * d, 10 + CELL * r
			sheet[y:y + sprite.shape[0], x:x + sprite.shape[1]] = sprite
			places[vehicle].append([x, y, sprite.shape[1], sprite.shape[0], xrel, yrel])
			company = int(((sprite >= COMPANY_FIRST) & (sprite < COMPANY_FIRST + 8)).sum())
			print(f"{vehicle} {direction}: {sprite.shape[1]}x{sprite.shape[0]} offset ({xrel}, {yrel}), {company} of {int((sprite != 0).sum())} pixels company colour")
	print(f"grid x {grid_x[0]:.2f} + {grid_x[1]:.3f} n, y {grid_y[0]:.2f} + {grid_y[1]:.3f} n")
	save(sheet, palette, art / f"{Path(mockup.name).name}_sprites.png")
	(art / "sprites.json").write_text(json.dumps(places, indent=1) + "\n")

	ground = opengfx_tiles(page.WORK)["concrete"]
	views_of = {vehicle: [drawn[vehicle, direction] for direction in DIRECTIONS] for vehicle in mockup.vehicles}
	rows = [[[view] for view in views_of[vehicle]] for vehicle in mockup.vehicles]
	trailers = [vehicle for vehicle in mockup.vehicles if vehicle in TRAILERS]
	if trailers:
		tractor_folder = next(other.name for other in MOCKUPS if TRACTOR in other.vehicles)
		tractor = views_of[TRACTOR] if TRACTOR in views_of else cut_before(tractor_folder, TRACTOR)
		rows += [coupled(tractor, views_of[trailer]) for trailer in trailers]
	rows += [[[view] for view in cut_before(folder, vehicle)] for folder, vehicle in mockup.beside]
	rows.append([[view] for view in vanilla_bus(page.WORK)])
	scale = int(sys.argv[3]) if len(sys.argv) > 3 else 3
	save(preview(rows, ground), palette, art / f"preview_{scale}x.png", scale)
	if not reference.exists():
		mockup.scene().save(reference)


if __name__ == "__main__":
	main()
