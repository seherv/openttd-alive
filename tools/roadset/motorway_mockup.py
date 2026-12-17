# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Sends Gemini a small motorway with every piece sketched at its exact tile shape, for motorway_sprites.py to cut.

`INDSETS_WORK=<dir> uv run motorway_mockup.py <sheet> <count> [--size 2K|1K]` draws the sheet's layout from
motorway_tiles.SHEETS over OpenGFX's ground on blue, saves it as art/motorway/<sheet>/reference.png with the island's
place in sheet.json, sends it with art/motorway/look_green_arrows.png as the style and saves try_<n>.png beside it. A
sheet with bridges, gantries or merges also sends a crop of cut_0's mockup, so the new pieces match the ones cut. A
count of 0 writes only the reference. The key comes from ~/.openrouter_key, costs go to <dir>/gemini_ledger.jsonl, and
a request is refused once this round's tries pass ROUND_BUDGET or gemini_api's credit check refuses it.
"""
import argparse
import json
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from junction_sprites import ogfx_sprites, palette_rgb
from motorway_tiles import (
	ART,
	BRIDGE_TYPES,
	CANVAS,
	DECK_LIFT,
	GANTRY_CANVAS,
	HEAD_SPRITES,
	LATER_SHEETS,
	MIDDLE_FRONT_SHIFT,
	MIDDLE_LIFT,
	SHEETS,
	SUPER,
	TOP,
	Gantry,
	Layout,
	Mway,
	Piece,
	Ramp,
	canvas_origin,
	draw_order,
	draws_pieces,
	gantry_origin,
	gantry_shape,
	ground_sprite,
	head_railing,
	island_box,
	paint,
	rail_shapes,
	shrub_ellipse,
	span_pieces,
	tile_pieces,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "industrysets"))
import gemini_api

KEY_FILE = Path.home() / ".openrouter_key"
# One round of tries stops past this, in USD.
ROUND_BUDGET = 0.65
PREFIX = "mway_d_"
STYLE = ART / "look_green_arrows.png"
# The cut_0 mockup's west leg at 2x: a ramp and plain stretches, with only a corner of the merge below.
CUT_STYLE = ART / "mockup_0_2x.png"
CUT_STYLE_TILES = (0, -1, 4, 2)
SKETCH_BRIDGE = BRIDGE_TYPES["girder"]

BLUE = (0, 0, 255)
SIZES = {"1K": (1376, 768), "2K": (2752, 1536)}
FILL = 0.94
SKETCH_DARK = (44, 44, 48)
SKETCH_ORDINARY = (86, 86, 88)
SKETCH_LINE = (240, 240, 234)
SKETCH_RAIL = (226, 230, 234)
SKETCH_POST = (112, 116, 122)
SKETCH_SHRUB = (34, 78, 32)
SKETCH_SHRUB_LIT = (62, 112, 50)
SKETCH_GANTRY = {"steel": (150, 156, 164), "sign": (0, 72, 184), "back_of_sign": (112, 118, 126), "arrow": (246, 246, 246)}

PROMPT = (
	"Image 1 is a sketch of a motorway from the video game OpenTTD, seen from above in the game's 2:1 isometric view, "
	"on a plain blue background. It is laid on exact square tiles of the game, so every line in it must stay where it "
	"is. Traffic drives on the right, in continental Europe. Each carriageway is one way with two lanes. Redraw the "
	"sketch as clean, detailed pixel art in the style and colours of image 2, the motorway look that was picked: "
	"dark asphalt carriageways with a fine grain, a white dashed line between the two lanes, solid white edge lines, "
	"hard shoulders, bright steel guardrails on short posts exactly along the light grey lines of the sketch, and a "
	"grass median with low dark green shrubs where the sketch has dark green blobs. Broad dashed white lines mark the "
	"slip lanes at the ramps, and where the sketch fades the dark asphalt into the lighter grey of the ordinary roads, "
	"fade it gradually in the same way. {detail} Keep every carriageway, line, guardrail, ramp, ordinary road and "
	"grass tile exactly where the sketch has it, at the same size and place in the picture, with the same view angle "
	"and the plain flat blue background around the land. Keep the ordinary roads and the grass in OpenTTD's own look. "
	"Add nothing else: no road, ramp, junction, bridge or water the sketch lacks, and no one-way arrows, vehicles, "
	"people, trees, buildings, shadows, text or borders. Draw at full resolution with crisp edges, not as chunky "
	"pixel blocks."
)
FEATURES_PROMPT = (
	"Image 3 is a crop of motorway tiles already cut from earlier pictures in this look: match its asphalt tone and "
	"grain, white lines, guardrails and median exactly. "
)
FEATURES_DETAIL = (
	"Each carriageway crosses an ordinary road on its own steel girder bridge: keep the bridge's red-brown steel "
	"girders, ramps and railings as the sketch has them, and on its deck and ramps draw the same dark asphalt, white "
	"lines and steel guardrails along both edges. On the tile before each bridge the guardrails, lines and asphalt "
	"narrow onto the bridge, and the grass median ends with a short guardrail closing across it between the two "
	"bridges. Two overhead sign gantries of grey steel each span one carriageway on two posts outside the guardrails, "
	"with two blue continental motorway signs hanging from the beam, one over each lane, each with a white border and "
	"a white downward arrow, and no text, letters or numbers. One gantry is seen from behind, showing the plain grey "
	"backs of its signs. Another two-lane motorway carriageway meets the near carriageway square on at a merge and one "
	"leaves the far carriageway square on at a split, its dark asphalt running straight into the shoulder with no fade "
	"to ordinary road, and broad dashed white lines along the slip lane beside it. Those two side carriageways are "
	"motorway too, dark asphalt with hard shoulders, edge lines and guardrails, never grey ordinary road. Every "
	"carriageway runs on to the edge of the land in dark asphalt, with no fade or end. Keep the grass median with its "
	"shrubs between the two main carriageways exactly where the sketch has it, and put no shrubs outside the guardrails."
)
HILLS_DETAIL = (
	"Both carriageways run over a row of small ridges and dips, the asphalt, lines and guardrails following each slope "
	"evenly with no step or kink. On a hilltop and in a dip an ordinary road joins each carriageway at a ramp, where the "
	"guardrail ends on the slope before and after the ramp and broad dashed white lines mark the slip lane. Twice both "
	"carriageways cross an ordinary road on short steel girder bridges, one on a plateau and one in a dip: keep the "
	"bridges' red-brown girders, ramps and railings as the sketch has them, with the same dark asphalt, white lines and "
	"steel guardrails along both edges of each deck. On the slope before each bridge the guardrails, lines and asphalt "
	"narrow onto the bridge, and the grass median ends with a short guardrail closing across it. Every guardrail runs "
	"straight along its light grey sketch line: no hooks, curls or loose ends. Keep the grass median with its shrubs "
	"between the two carriageways exactly where the sketch has it, and put no shrubs outside the guardrails."
)
DETAILS = {
	"straight_x": "Each carriageway has a ramp in the middle where an ordinary road joins it, and ends in an ordinary road at both ends.",
	"straight_y": "Each carriageway has a ramp in the middle where an ordinary road joins it, and ends in an ordinary road at both ends.",
	"parting_x": "Twice one carriageway leaves the other to pass round a grass patch and comes back, so the median ends there and the guardrail swings out to the shoulder.",
	"parting_y": "Twice one carriageway leaves the other to pass round a grass patch and comes back, so the median ends there and the guardrail swings out to the shoulder.",
	"corners": "Both carriageways run round a square block, turning at four corners, with guardrails following each curve.",
	"slopes": "Both carriageways climb over a small hill and down again, on two sides of the picture.",
	"features_x": FEATURES_DETAIL,
	"features_y": FEATURES_DETAIL,
	"hills_x": HILLS_DETAIL,
	"hills_y": HILLS_DETAIL,
}


def palette_image(indices: np.ndarray) -> Image.Image:
	image = Image.fromarray(indices.astype(np.uint8), "P")
	image.putpalette([value for colour in palette_rgb() for value in colour])
	return image


def paste_ogfx(indices: np.ndarray, number: int, corner: tuple[int, int]) -> None:
	"""Paste an OpenGFX sprite into a sketch at normal zoom.

	Args:
		indices: The sketch's palette indices.
		number: The OpenGFX sprite.
		corner: The tile corner its offsets count from.
	"""
	image, xoffs, yoffs = ogfx_sprites()[number]
	sprite = np.asarray(image)
	at_x, at_y = corner[0] + xoffs, corner[1] + yoffs
	region = indices[at_y:at_y + sprite.shape[0], at_x:at_x + sprite.shape[1]]
	np.copyto(region, sprite, where=sprite != 0)


def ground_island(layout: Layout) -> tuple[np.ndarray, tuple[int, int]]:
	"""OpenGFX's ground of every tile at normal zoom as palette indices, each bridge head's girder bridge ramp on it, and
	the island's origin in map screen pixels."""
	left, top, right, bottom = island_box(layout)
	indices = np.zeros((bottom - top, right - left), np.uint8)
	for pos in draw_order(layout):
		cx, cy = canvas_origin(layout, pos, (left, top))
		corner = (cx + 31, cy + TOP)
		paste_ogfx(indices, ground_sprite(layout, pos), corner)
		tile = layout.tiles.get(pos)
		if isinstance(tile, Mway) and tile.head:
			paste_ogfx(indices, HEAD_SPRITES[tile.head][SKETCH_BRIDGE.head], corner)
	return indices, (left, top)


def sketch_tile(layout: Layout, pos: tuple[int, int], zoom: int) -> Image.Image:
	"""One motorway tile's ground sketch at @p zoom on a clear canvas: its pieces' asphalt and lines, then shrubs, then
	rails, all kept off a bridge head's front railing."""
	pieces = [piece for piece in tile_pieces(layout, pos) if not isinstance(piece, Gantry)]
	sketch = sketch_pieces(pieces, zoom)
	ramps = [piece for piece in pieces if isinstance(piece, Ramp)]
	if not ramps:
		return sketch
	alpha = np.asarray(sketch.getchannel("A")).copy()
	alpha[head_railing(ramps[0].direction, zoom)] = 0
	sketch.putalpha(Image.fromarray(alpha))
	return sketch


def sketch_gantry(pieces: list[Gantry], zoom: int) -> Image.Image:
	"""A waypoint's gantry at @p zoom on its clear canvas, its parts back to front."""
	big = Image.new("RGBA", (GANTRY_CANVAS[0] * zoom * SUPER, GANTRY_CANVAS[1] * zoom * SUPER), (0, 0, 0, 0))
	draw = ImageDraw.Draw(big)
	for piece in pieces:
		for kind, polygon in gantry_shape(piece, zoom).polygons:
			draw.polygon([(px * SUPER, py * SUPER) for px, py in polygon], fill=SKETCH_GANTRY[kind] + (255,))
	return big.resize((GANTRY_CANVAS[0] * zoom, GANTRY_CANVAS[1] * zoom), Image.Resampling.BOX)


def sketch_pieces(pieces: list[Piece], zoom: int) -> Image.Image:
	width, height = CANVAS[0] * zoom, CANVAS[1] * zoom
	rgba = np.zeros((height, width, 4), np.uint8)
	dark, ordinary = np.array(SKETCH_DARK, float), np.array(SKETCH_ORDINARY, float)
	for piece in pieces:
		shape = paint(piece, zoom)
		colour = dark + (ordinary - dark) * shape.tone[..., None]
		rgba[shape.asphalt, :3] = colour[shape.asphalt].astype(np.uint8)
		rgba[shape.asphalt, 3] = 255
		rgba[shape.lines, :3] = SKETCH_LINE
	big = Image.new("RGBA", (width * SUPER, height * SUPER), (0, 0, 0, 0))
	draw = ImageDraw.Draw(big)
	for piece in pieces:
		for shrub in sorted(paint(piece, zoom).shrubs, key=lambda s: s.x + s.y):
			left, top, right, bottom = (v * SUPER for v in shrub_ellipse(shrub, zoom))
			draw.ellipse((left, top, right, bottom), fill=SKETCH_SHRUB + (255,))
			draw.ellipse((left + (right - left) * 0.2, top + (bottom - top) * 0.1, right - (right - left) * 0.35, top + (bottom - top) * 0.5), fill=SKETCH_SHRUB_LIT + (255,))
	for piece in pieces:
		for rail in paint(piece, zoom).rails:
			beams, posts = rail_shapes(rail, zoom)
			for post in posts:
				draw.polygon([(px * SUPER, py * SUPER) for px, py in post], fill=SKETCH_POST + (255,))
			for beam in beams:
				draw.polygon([(px * SUPER, py * SUPER) for px, py in beam], fill=SKETCH_RAIL + (255,))
	shapes = big.resize((width, height), Image.Resampling.BOX)
	ground = Image.fromarray(rgba, "RGBA")
	return Image.alpha_composite(ground, shapes)


def smoothed(indices: np.ndarray, zoom: int) -> Image.Image:
	"""OpenGFX pixels as palette indices scaled up by @p zoom, smoothed as the ground is, transparent where an index is 0."""
	picture = palette_image(indices).convert("RGB")
	size = (picture.width * zoom, picture.height * zoom)
	smooth = picture.resize(size, Image.Resampling.BICUBIC).filter(ImageFilter.GaussianBlur(zoom / 3)).convert("RGBA")
	smooth.putalpha(Image.fromarray(indices != 0).resize(size, Image.Resampling.NEAREST).convert("L").point(lambda v: 255 if v else 0))
	return smooth


def guide(layout: Layout, zoom: int) -> Image.Image:
	"""The layout at @p zoom: OpenGFX's ground smoothed up, every motorway tile's sketch sharp on it, then each bridge
	span's girders round its deck and each waypoint's gantry, blue round it all."""
	indices, origin = ground_island(layout)
	land = smoothed(indices, zoom)
	canvas = Image.new("RGBA", land.size, BLUE + (255,))
	canvas = Image.alpha_composite(canvas, land)

	def lay(picture: Image.Image, at: tuple[int, int]) -> None:
		nonlocal canvas
		layer = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
		layer.paste(picture, (at[0] * zoom, at[1] * zoom))
		canvas = Image.alpha_composite(canvas, layer)

	def lay_ogfx(number: int, corner: tuple[int, int]) -> None:
		image, xoffs, yoffs = ogfx_sprites()[number]
		lay(smoothed(np.asarray(image), zoom), (corner[0] + xoffs, corner[1] + yoffs))

	for pos in draw_order(layout):
		if draws_pieces(layout, pos):
			lay(sketch_tile(layout, pos, zoom), canvas_origin(layout, pos, origin))
	for pos, deck in sorted(span_pieces(layout).items(), key=lambda item: (item[0][0] + item[0][1], item[0][0])):
		cx, cy = canvas_origin(layout, pos, origin)
		corner = (cx + 31, cy + TOP)
		rear, front = SKETCH_BRIDGE.middle_sprites(deck.axis)
		lay_ogfx(rear, (corner[0], corner[1] - MIDDLE_LIFT))
		lay(sketch_pieces([deck], zoom), (cx, cy - DECK_LIFT))
		shift = MIDDLE_FRONT_SHIFT
		front_corner = (corner[0] + 2 * shift, corner[1] + shift) if deck.axis == "x" else (corner[0] - 2 * shift, corner[1] + shift)
		lay_ogfx(front, (front_corner[0], front_corner[1] - MIDDLE_LIFT))
	for pos in sorted(layout.waypoints, key=lambda p: (p[0] + p[1], p[0])):
		gantry = [piece for piece in tile_pieces(layout, pos) if isinstance(piece, Gantry)]
		lay(sketch_gantry(gantry, zoom), gantry_origin(layout, pos, origin))
	return canvas.convert("RGB")


def cut_style() -> Image.Image:
	"""A crop of the cut_0 mockup at 2x, for Gemini to match the new pieces to the cut ones."""
	from motorway_scene import scene, spot_box

	return Image.open(CUT_STYLE).convert("RGB").crop(spot_box(scene(), CUT_STYLE_TILES, 2))


def reference(name: str, size: str) -> tuple[Image.Image, dict]:
	"""The sheet's guide fitted into Gemini's picture size on blue, and where the island lies in it."""
	layout = SHEETS[name]()
	left, top, right, bottom = island_box(layout)
	island = (right - left, bottom - top)
	frame = SIZES[size]
	scale = min(FILL * frame[0] / island[0], FILL * frame[1] / island[1])
	zoom = int(np.ceil(scale))
	picture = guide(layout, zoom)
	fitted = picture.resize((round(island[0] * scale), round(island[1] * scale)), Image.Resampling.LANCZOS)
	canvas = Image.new("RGB", frame, BLUE)
	at = ((frame[0] - fitted.width) // 2, (frame[1] - fitted.height) // 2)
	canvas.paste(fitted, at)
	return canvas, {"size": list(frame), "box": [at[0], at[1], fitted.width, fitted.height], "island": list(island), "origin": [left, top]}


def round_spent(ledger: Path) -> float:
	if not ledger.exists():
		return 0.0
	rows = [json.loads(line) for line in ledger.read_text().splitlines()]
	return sum(row["cost"] for row in rows if row["out"].startswith(PREFIX))


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("sheet", choices=sorted(SHEETS))
	parser.add_argument("count", type=int)
	parser.add_argument("--size", choices=sorted(SIZES), default="2K")
	args = parser.parse_args()
	folder = ART / args.sheet
	folder.mkdir(parents=True, exist_ok=True)
	picture, placement = reference(args.sheet, args.size)
	picture.save(folder / "reference.png")
	(folder / "sheet.json").write_text(json.dumps(placement, indent=1) + "\n")
	if args.count == 0:
		return
	work = Path(os.environ["INDSETS_WORK"])
	ledger = work / "gemini_ledger.jsonl"
	os.environ["OPENROUTER_KEY_FILE"] = str(KEY_FILE)
	images = [picture, Image.open(STYLE).convert("RGB")]
	prompt = PROMPT.format(detail=DETAILS[args.sheet])
	if args.sheet in LATER_SHEETS:
		images.append(cut_style())
		prompt = prompt + " " + FEATURES_PROMPT
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in folder.glob("try_[0-9]*.png")]
	first = max(taken, default=-1) + 1
	for n in range(first, first + args.count):
		spent = round_spent(ledger)
		if spent + gemini_api.FALLBACK_COST_USD[args.size] > ROUND_BUDGET:
			raise SystemExit(f"stopped: this round spent {spent:.2f} USD")
		out = gemini_api.redraw(prompt, images, work / "gemini" / f"{PREFIX}{args.sheet}_{n}.png", ledger, "16:9", args.size)
		Image.open(out).save(folder / f"try_{n}.png")
		print(f"round spent {round_spent(ledger):.3f} USD")


if __name__ == "__main__":
	main()
