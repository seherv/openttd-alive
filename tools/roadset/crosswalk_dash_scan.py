# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Checks the crosswalks piece_crosswalks.py draws on a plain straight against the straight's centre dash.

Each straight crosswalk is composed over OpenGFX's straight road of its ground and axis as the game draws it, at every
zoom: a dash beside a crosswalk must be whole or gone, and no dash pixel may show between its bars. `uv run
crosswalk_dash_scan.py` prints each composed tile's cut dashes and dash pixels in the band, and fails on any.
The crosswalks past a bend are composed over each half bent at their arm too, where no paint may fall off the road.
"""
import numpy as np

from junction_sprites import CROSSWALK_DEPTH, GROUNDS, WHITE, lane_dashes, ogfx_sprites, scaled, tile_points
from piece_crosswalks import BENT_ARMS, STRAIGHT_ARMS, bent_grounds, bent_straight_crosswalks, ground_sprites, zoomed_dashes


def composed_faults(straight: np.ndarray, overlay: np.ndarray, xoffs: int, yoffs: int, zoom: int, axis: str, near: float) -> tuple[int, int]:
	"""Cut dashes and dash white pixels left between the bars of @p overlay drawn over @p straight at @p zoom."""
	canvas = np.zeros((31 * zoom, 64 * zoom), np.uint8)
	left, top = xoffs + 31 * zoom, yoffs
	canvas[top:top + overlay.shape[0], left:left + overlay.shape[1]] = overlay
	covered = canvas != 0
	xs, ys = tile_points(zoom)
	along = xs if axis == "x" else ys
	band = (along >= near) & (along < near + CROSSWALK_DEPTH)
	cut = 0
	between = 0
	for dash in lane_dashes(straight):
		mask = scaled(dash, zoom)
		hidden = (mask & covered).sum()
		if 0 < hidden < mask.sum():
			cut += 1
		white = mask & scaled(straight == WHITE, zoom)
		between += int((white & ~covered & band).sum())
	return cut, between

# OpenGFX's asphalt speckle, darker than ROAD_GREYS, which a bent half moves by a pixel.
ASPHALT_DARK_GRAIN = 16


def overlay_canvas(overlay: np.ndarray, xoffs: int, yoffs: int, zoom: int) -> np.ndarray:
	canvas = np.zeros((31 * zoom, 64 * zoom), np.uint8)
	left, top = xoffs + 31 * zoom, yoffs
	canvas[top:top + overlay.shape[0], left:left + overlay.shape[1]] = overlay
	return canvas


def bent_faults(ground_pixels: np.ndarray, stock: np.ndarray, canvas: np.ndarray, zoom: int, axis: str, near: float) -> tuple[int, int, int]:
	"""Cut dashes, dash white left between the bars and paint off the road of a crosswalk past a bend over
	@p ground_pixels, the straight with its bent half at @p zoom: paint over a pixel the bend changed to one the
	@p stock straight shows nowhere under the paint, nor its asphalt's dark grain, so a kerb or the ground."""
	covered = canvas != 0
	xs, ys = tile_points(zoom)
	along = xs if axis == "x" else ys
	band = (along >= near) & (along < near + CROSSWALK_DEPTH)
	white = ground_pixels == WHITE
	cut = sum(1 for dash in zoomed_dashes(ground_pixels, zoom) if 0 < (dash & white & covered).sum() < (dash & white).sum())
	between = int((white & ~covered & band).sum())
	road = np.union1d(np.unique(stock[covered]), [ASPHALT_DARK_GRAIN])
	off_road = int((covered & (ground_pixels != stock) & ~np.isin(ground_pixels, road)).sum())
	return cut, between, off_road


def scan() -> int:
	ogfx = ogfx_sprites()
	faults = 0
	for index, (ground, straight_y) in enumerate(GROUNDS.items()):
		sprites = ground_sprites(index, ground)
		for arm, (axis, near) in enumerate(STRAIGHT_ARMS):
			straight = np.asarray(ogfx[straight_y + 1 if axis == "x" else straight_y][0])
			for zoom, (image, xoffs, yoffs) in sorted(sprites[arm].items()):
				cut, between = composed_faults(straight, np.asarray(image), xoffs, yoffs, zoom, axis, near)
				faults += cut + between
				print(f"{ground} arm {arm} {zoom}x: {cut} cut dashes, {between} dash pixels between bars")
	bent = bent_straight_crosswalks()
	for index, ground in enumerate(GROUNDS):
		for arm, (axis, near) in enumerate(BENT_ARMS):
			straight_y = GROUNDS[ground]
			for zoom, (image, xoffs, yoffs) in sorted(bent[4 * index + arm].items()):
				stock = scaled(np.asarray(ogfx[straight_y + 1 if axis == "x" else straight_y][0]), zoom)
				canvas = overlay_canvas(np.asarray(image), xoffs, yoffs, zoom)
				for piece, ground_pixels in enumerate(bent_grounds(arm, ground, zoom)):
					cut, between, off_road = bent_faults(ground_pixels, stock, canvas, zoom, axis, near)
					faults += cut + between + off_road
					print(f"{ground} bent arm {arm} piece {piece} {zoom}x: {cut} cut dashes, {between} dash pixels between bars, {off_road} off the road")
	return faults


if __name__ == "__main__":
	total = scan()
	print(f"{total} faults")
	raise SystemExit(1 if total else 0)
