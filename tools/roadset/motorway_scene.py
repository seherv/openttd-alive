# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Lays each cut's motorway pieces out as the motorway_show scene's L, on OpenGFX's grass, for the user to look at.

`uv run motorway_scene.py` draws, for every art/motorway/cut_<n>/, the L of motorway_show/run.sh as two sides laid by
hand: a bend, a ramp on each side of both legs, a merge, a sign gantry on each leg, a bridge pair over an ordinary road,
ordinary road loops at both ends, and a stretch where the far side parts round two tiles and meets the near side again.
Each tile draws the pieces motorway_tiles.tile_pieces picks from its neighbours, over OpenGFX's ground, and each bridge
the base game's sprites round its deck, as the engine will. It writes art/motorway/mockup_<n>.png at normal zoom and
mockup_<n>_2x.png with the steel girder bridge, and contact.png: close-ups of cut_0's bridge heads under the girder
and the wooden bridge, its gantries and its merge beside a plain stretch, and the straight_x sheet's plain stretch and
ramp at 2x before and after the asphalt's weathering. `--sheets` instead draws each sheet's layout from each cut below
that cut's Gemini try, for checking the cut. `--long-peel` instead draws art/motorway/long_peel.png and its 2x: a
diamond of road slips and one of motorway sides peeling off and into both carriageways on each axis, each stepping out
to a crossroads by a road bridge.
"""
import argparse
from dataclasses import dataclass, field

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from junction_sprites import ogfx_sprites, palette_rgb
from motorway_sprites import (
	ART,
	as_sprites,
	at_zoom,
	canonical,
	cut,
	load_cut,
	sheet_try,
	tries,
)
from motorway_tiles import (
	BRIDGE_TYPES,
	CANVAS,
	DECK_LIFT,
	GRASS_SPRITES,
	HEAD_SPRITES,
	LONG_PEEL_TILES,
	MIDDLE_FRONT_SHIFT,
	MIDDLE_LIFT,
	OTHER_AXIS,
	SHEETS,
	TOP,
	BridgeType,
	Gantry,
	Layout,
	Mway,
	Pos,
	Span,
	canvas_origin,
	direction_to,
	draw_order,
	draws_pieces,
	ground_sprite,
	island_box,
	span_pieces,
	tile_pieces,
)

BACKDROP = (40, 44, 52)
Sprites = dict[str, dict[int, tuple[Image.Image, int, int]]]


def scene() -> Layout:
	"""motorway_show's L, laid as two sides by hand, with a parting stretch on its first leg."""
	layout = Layout()
	layout.area(-3, -3, 19, 15)
	layout.spans[(15, 6)] = Span("y")
	layout.spans[(16, 6)] = Span("y")
	far = [(x, 0) for x in range(8)] + [(7, -1), (8, -1), (9, -1), (10, -1)] + [(x, 0) for x in range(10, 17)]
	far += [(16, y) for y in range(1, 13)]
	layout.side(far, heads=(far.index((16, 5)), far.index((16, 7))))
	near = [(15, y) for y in range(12, 0, -1)] + [(x, 1) for x in range(15, -1, -1)]
	near = [p for i, p in enumerate(near) if i == 0 or p != near[i - 1]]
	layout.side(near, heads=(near.index((15, 7)), near.index((15, 5))))
	layout.ramp((3, 0), "nw")
	layout.ramp((12, 1), "se")
	layout.ramp((16, 10), "sw")
	layout.ramp((15, 10), "ne")
	layout.merge((5, 1), "se")
	layout.waypoints |= {(14, 1), (15, 3), (16, 3)}
	layout.road([(0, 1), (-1, 1), (-2, 1), (-2, 0), (-1, 0), (0, 0)])
	layout.road([(15, 12), (15, 13), (15, 14), (16, 14), (16, 13), (16, 12)])
	layout.road([(x, 6) for x in range(12, 20)])
	return layout


@dataclass
class RoadBridges:
	"""Ordinary road bridges over the motorway: each head's direction toward its span, and each span tile's axis."""

	heads: dict[Pos, str] = field(default_factory=dict)
	spans: dict[Pos, str] = field(default_factory=dict)


# The peel preview's carriageways run along this many tiles, its land this far across, and its diamonds, road slips then
# motorway sides, start here. Each slip covers its peel's tiles and one plain tile, then steps a row out and runs on to a
# crossroads.
LONG_LENGTH = 33
PEEL_ACROSS = (-3, 4)
LONG_DIAMONDS = ((1, False), (18, True))
LONG_SLIPS = ((0, 0, -1, 1, True), (14, 0, -1, -1, False), (14, 1, 1, -1, True), (0, 1, 1, 1, False))
LONG_STEP_OUT = LONG_PEEL_TILES + 1


def long_peel_scene(axis: str) -> tuple[Layout, RoadBridges]:
	"""Both carriageways along @p axis with a diamond of road slips and one of motorway sides, each slip peeling off or
	into its carriageway, then stepping a row out to a crossroads by a road bridge."""

	def at(along: int, across: int) -> Pos:
		return (along, across) if axis == "x" else (across, LONG_LENGTH - along)

	layout = Layout()
	xs, ys = zip(at(0, PEEL_ACROSS[0]), at(LONG_LENGTH, PEEL_ACROSS[1]))
	layout.area(min(xs), min(ys), max(xs), max(ys))
	layout.side([at(along, 0) for along in range(LONG_LENGTH + 1)])
	layout.side([at(along, 1) for along in range(LONG_LENGTH, -1, -1)])
	bridges = RoadBridges()
	for start, merge in LONG_DIAMONDS:
		middle = start + 7
		for along, row, kerb, run, leaving in LONG_SLIPS:
			join = at(start + along, row)
			side = direction_to(join, at(start + along, row + kerb))
			slip = [at(start + along + run * k, row + kerb) for k in range(LONG_STEP_OUT + 1)]
			stepped = [at(start + along + run * k, row + 2 * kerb) for k in (LONG_STEP_OUT, LONG_STEP_OUT + 1)]
			crossing = at(middle, row + 2 * kerb)
			if merge:
				layout.merge(join, side, joining=not leaving, path=slip + stepped)
				layout.road([stepped[-1], crossing])
			else:
				layout.ramp(join, side, path=slip + stepped + [crossing])
		layout.road([at(middle, across) for across in range(PEEL_ACROSS[0], PEEL_ACROSS[1] + 1)])
		for head, span in ((at(middle, -1), at(middle, 0)), (at(middle, 2), at(middle, 1))):
			del layout.tiles[head]
			bridges.heads[head] = direction_to(head, span)
			bridges.spans[span] = OTHER_AXIS[axis]
	return layout, bridges


def long_peel_preview(zoom: int, missing: set[str]) -> Image.Image:
	"""The peel scene along x above the same along y, with cut_0's pieces round the peels."""
	scenes = [long_peel_scene(axis) for axis in ("x", "y")]
	return grid([[render(layout, load_cut(0), zoom, missing, road_bridges=bridges)] for layout, bridges in scenes])


def ogfx_at(number: int, zoom: int) -> tuple[Image.Image, int, int]:
	image, xoffs, yoffs = ogfx_sprites()[number]
	if zoom > 1:
		image = image.resize((image.width * zoom, image.height * zoom), Image.Resampling.NEAREST)
	return image, xoffs * zoom, yoffs * zoom


def paste(canvas: Image.Image, sprite: tuple[Image.Image, int, int], corner: tuple[int, int]) -> None:
	image, xoffs, yoffs = sprite
	canvas.paste(image, (corner[0] + xoffs, corner[1] + yoffs), image.point(lambda i: 255 if i else 0, "1"))


def render(
	layout: Layout, pieces: Sprites, zoom: int, missing: set[str], bridge: BridgeType = BRIDGE_TYPES["girder"],
	road_bridges: RoadBridges | None = None,
) -> Image.Image:
	"""The layout drawn as the engine draws it: OpenGFX's ground on every tile, a bridge head's ramp, each motorway
	tile's pieces, then the bridge spans with the deck between the middle's rear and front, then the gantries.

	Args:
		layout: The tiles to draw.
		pieces: A cut's sprites by piece name and zoom.
		zoom: The zoom to draw at.
		missing: Gathers the names of pieces the cut lacks.
		bridge: The bridge type whose heads and middle sprites the spans take.
		road_bridges: Ordinary road bridges over the motorway, drawn as @p bridge.

	Returns:
		The picture on the backdrop colour.
	"""
	left, top, right, bottom = island_box(layout)
	canvas = Image.new("P", ((right - left) * zoom, (bottom - top) * zoom), 0)
	canvas.putpalette([value for colour in palette_rgb() for value in colour])

	def corner(pos: tuple[int, int], lift: int = 0, shift: tuple[int, int] = (0, 0)) -> tuple[int, int]:
		cx, cy = canvas_origin(layout, pos, (left, top))
		return (cx + 31 + shift[0]) * zoom, (cy + TOP - lift + shift[1]) * zoom

	def draw_pieces(names: list[str], at: tuple[int, int]) -> None:
		for name in names:
			if name not in pieces:
				missing.add(name)
				continue
			paste(canvas, pieces[name][zoom], at)

	def ground_names(pos: tuple[int, int]) -> list[str]:
		return [piece.name() for piece in tile_pieces(layout, pos) if not isinstance(piece, Gantry)]

	road_bridges = road_bridges or RoadBridges()
	for pos in draw_order(layout):
		tile = layout.tiles.get(pos)
		head = tile.head if isinstance(tile, Mway) else road_bridges.heads.get(pos)
		if head:
			paste(canvas, ogfx_at(GRASS_SPRITES[None], zoom), corner(pos))
			paste(canvas, ogfx_at(HEAD_SPRITES[head][bridge.head], zoom), corner(pos))
			if isinstance(tile, Mway):
				draw_pieces(ground_names(pos), corner(pos))
			continue
		paste(canvas, ogfx_at(ground_sprite(layout, pos), zoom), corner(pos))
		if draws_pieces(layout, pos):
			draw_pieces(ground_names(pos), corner(pos))
	middles = [(pos, deck.axis, deck.name()) for pos, deck in span_pieces(layout).items()]
	middles += [(pos, axis, None) for pos, axis in road_bridges.spans.items()]
	for pos, axis, deck in sorted(middles, key=lambda item: (item[0][0] + item[0][1], item[0][0])):
		rear, front = bridge.middle_sprites(axis)
		shift = (2 * MIDDLE_FRONT_SHIFT, MIDDLE_FRONT_SHIFT) if axis == "x" else (-2 * MIDDLE_FRONT_SHIFT, MIDDLE_FRONT_SHIFT)
		paste(canvas, ogfx_at(rear, zoom), corner(pos, MIDDLE_LIFT))
		if deck:
			draw_pieces([deck], corner(pos, DECK_LIFT))
		paste(canvas, ogfx_at(front, zoom), corner(pos, MIDDLE_LIFT, shift))
	for pos in sorted(layout.waypoints, key=lambda p: (p[0] + p[1], p[0])):
		draw_pieces([piece.name() for piece in tile_pieces(layout, pos) if isinstance(piece, Gantry)], corner(pos))
	rgb = canvas.convert("RGB")
	background = Image.new("RGB", rgb.size, BACKDROP)
	background.paste(rgb, (0, 0), canvas.point(lambda i: 255 if i else 0, "1"))
	return background


# Spots of the scene, as inclusive tile rectangles (x0, y0, x1, y1).
CLOSE_UPS = {
	"bridge heads, steel girder bridge": (14, 3, 17, 9),
	"bridge heads, wooden bridge": (14, 3, 17, 9),
	"plain stretch": (10, -1, 13, 2),
	"gantries": (13, 0, 17, 4),
	"merge": (3, 0, 7, 4),
}
# Spots of the straight_x sheet's layout, whose plain stretch the scene lacks, for the weathering's before and after.
WEATHERING = {"plain stretch": (0, -1, 2, 2), "ramp": (2, -1, 4, 2)}
CLOSE_ZOOM = 4


def spot_box(layout: Layout, tiles: tuple[int, int, int, int], zoom: int) -> tuple[int, int, int, int]:
	"""The pixel box at @p zoom of the render round a rectangle of tiles."""
	x0, y0, x1, y1 = tiles
	origin = island_box(layout)[:2]
	corners = [canvas_origin(layout, (x, y), origin) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)]
	left = min(cx for cx, _ in corners)
	top = min(cy for _, cy in corners)
	right = max(cx for cx, _ in corners) + CANVAS[0]
	bottom = max(cy for _, cy in corners) + CANVAS[1]
	return left * zoom, top * zoom, right * zoom, bottom * zoom


def label(image: Image.Image, text: str) -> Image.Image:
	out = Image.new("RGB", (image.width, image.height + 22), BACKDROP)
	out.paste(image, (0, 22))
	ImageDraw.Draw(out).text((6, 4), text, fill=(220, 224, 230), font=ImageFont.load_default(14))
	return out


def grid(rows: list[list[Image.Image]]) -> Image.Image:
	width = max(sum(cell.width for cell in row) + 8 * len(row) for row in rows)
	height = sum(max(cell.height for cell in row) + 8 for row in rows)
	sheet = Image.new("RGB", (width, height), BACKDROP)
	y = 0
	for row in rows:
		x = 0
		for cell in row:
			sheet.paste(cell, (x, y))
			x += cell.width + 8
		y += max(cell.height for cell in row) + 8
	return sheet


def contact(layout: Layout, pieces: Sprites, before: Sprites) -> Image.Image:
	"""cut_0's close-ups at CLOSE_ZOOM, then a plain stretch and a ramp at 2x before and after the weathering."""
	missing: set[str] = set()
	girder = render(layout, pieces, CLOSE_ZOOM, missing)
	wood = render(layout, pieces, CLOSE_ZOOM, missing, BRIDGE_TYPES["wood"])
	shots = {name: wood if "wooden" in name else girder for name in CLOSE_UPS}
	cells = [label(shots[name].crop(spot_box(layout, tiles, CLOSE_ZOOM)), name) for name, tiles in CLOSE_UPS.items()]
	straight = SHEETS["straight_x"]()
	after = render(straight, pieces, 2, missing)
	unweathered = render(straight, before, 2, missing)
	weathering = [
		label(shot.crop(spot_box(straight, tiles, 2)), f"{name}, {when}")
		for name, tiles in WEATHERING.items()
		for when, shot in (("before", unweathered), ("after", after))
	]
	return grid([cells[:2], cells[2:], weathering])


def cuts() -> list[int]:
	return sorted(int(path.name.split("_")[1]) for path in ART.glob("cut_[0-9]*") if (path / "pieces.json").exists())


def sheet_checks() -> None:
	"""Each sheet's layout drawn from each cut at 2x below that cut's Gemini try at the same scale, in art/motorway/<sheet>/."""
	for n in cuts():
		pieces = load_cut(n)
		for name, make in SHEETS.items():
			picture = sheet_try(name, n)
			if n >= len(tries(name)) or picture != tries(name)[n]:
				continue
			layout = make()
			missing: set[str] = set()
			drawn = render(layout, pieces, 2, missing)
			gemini = Image.fromarray(at_zoom(canonical(name, picture), 2).astype(np.uint8))
			both = Image.new("RGB", (drawn.width, drawn.height * 2 + 8), BACKDROP)
			both.paste(gemini.crop((0, 0, drawn.width, drawn.height)), (0, 0))
			both.paste(drawn, (0, drawn.height + 8))
			both.save(ART / name / f"cut_check_{n}_2x.png")
			print(f"{name} try {n}: {len(missing)} pieces missing {sorted(missing)[:4]}")


def write_long_peel_preview() -> None:
	missing: set[str] = set()
	long_peel_preview(1, missing).save(ART / "long_peel.png")
	long_peel_preview(2, missing).save(ART / "long_peel_2x.png")
	if missing:
		raise SystemExit(f"cut_0 lacks {sorted(missing)}")


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--sheets", action="store_true")
	parser.add_argument("--long-peel", action="store_true")
	args = parser.parse_args()
	if args.sheets:
		sheet_checks()
		return
	if args.long_peel:
		write_long_peel_preview()
		return
	layout = scene()
	for n in cuts():
		pieces = load_cut(n)
		missing: set[str] = set()
		render(layout, pieces, 1, missing).save(ART / f"mockup_{n}.png")
		render(layout, pieces, 2, missing).save(ART / f"mockup_{n}_2x.png")
		if missing:
			raise SystemExit(f"cut_{n} lacks {sorted(missing)}")
	before = as_sprites(cut(0, weathered=False)[0])
	contact(layout, load_cut(0), before).save(ART / "contact.png")


if __name__ == "__main__":
	main()
