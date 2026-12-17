"""Build road_lights.grf, which jgrpp loads at a fixed sprite base: the zebra's stripes and signs, the toolbar icon and cursor, the junction crosswalks, the lay-bys and the light posts.

`uv run --with pillow --with numpy --with scipy light_sprites.py` writes jgrpp/media/baseset/road_lights/ (sheets and nfo),
through grfcodec jgrpp/media/baseset/road_lights.grf, and src/table/road_casts.h, or `--jgrpp <dir>`'s for a
worktree. It writes cobbles.grf there too: cobble_sprites.py's sprites, then the casts' cobbled twins. The sprite order must match SPR_ROAD_LIGHTS_* in that checkout's table/sprites.h up to the casts, which
come last: the generator sizes them and writes ROAD_LIGHTS_SPRITE_COUNT there.
The zebra's stripes are the junction crosswalks' Gemini paint (junction_sprites.crosswalk_overlay), moved to the middle
of a straight road and, for a road up a slope, sheared onto it, once for paved roads and once for grass ones. The signs
are cut from Gemini's picture by zebra_sign.py into art/zebra_sign/. The junction crosswalks, one a junction's arm,
paved junctions then grass ones, are junction_sprites.py's junction_crosswalks. The lay-bys are bay_sprites.py's cut of
each stop type's look in BAYS, or of `--bus-bays <look>` and `--truck-bays <look>`, which go into the `--grf <path>` a
scratch build loads. The icon and cursor are light_posts.py's cut of the shipped post's front view, and the posts
light_views.py's cut of it turned to each arm. The yard pieces are yard_sprites.py's cut, in YARD_PIECES order for
each kind and facing (YardPiece in road_yard.cpp). The diagonal road tools and pieces are half_piece_sprites.py's: the
tools, then per roadside, grass and paved, the pieces with both ends diagonal and each track's pieces with a spread or
square end, then the paved ground of each slope.
Then come bend_sprites.py's V ends, the square end tapers, the junctions, the sloped strips,
piece_arrows.py's one-way arrows on a lone piece, the open ends of a run, then piece_crosswalks.py's crosswalks round a
junction on a diagonal, the posts on a diagonal, straight_arrows.py's
one-way arrows on a straight, the crosswalks past a bend on a straight, the junction cuts where a piece stops open,
yard_sprites.py's yard lane floors by kind, facing and place, and last road_casts.py's casts, whose count
the generator decides.
Every sprite carries native 2x and 4x sprites. `--preview <png>` also draws every normal zoom sprite at 4 times size.
"""
import argparse
import json
import multiprocessing
import os
import re
import time
from collections.abc import Callable
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image

from bay_sprites import LOOKS as BAY_LOOKS
from bay_sprites import bay_sprites
from cobble_sprites import cobble_items, palette_flat
from bend_sprites import bend_sprites, open_ends, square_ends
from diagonal_junctions import CLOSED_CASES, MIXED_CASES, junction_cases, junction_sprites, open_junction_sprites
import half_piece_sprites
from half_piece_sprites import ROADSIDES, paved_grounds
from road_scene import half_pieces
from half_piece_sprites import tools as half_piece_tools
from grf_sheets import CLEAR, SLOPES, ZEBRA_NEAR, Zoomed, cropped, shear_to_slope, write_grf
from junction_sprites import PALETTE_SOURCE, ZOOMS, crosswalk_overlay, junction_crosswalks
from light_posts import SHIPPED as SHIPPED_POSTS
from light_posts import STATES
from piece_arrows import piece_arrows
from piece_crosswalks import bent_straight_crosswalks, piece_crosswalks
from sign_art import load_signs
from straight_arrows import straight_arrows
from road_joints import cap_joint, bend_joint, junction_joint, strip_joint, taper_joint
from road_casts import (JUNCTION_VARIANTS, CastTable, bend_rows, cap_rows, cast_header, cast_layout, junction_rows, scene_casts,
	scene_count)
from strip_spills import sloped_strips, strip_lines

ROOT = Path(__file__).resolve().parents[2]
SIGN_DIR = ROOT / "art/zebra_sign"
POSTS_DIR = ROOT / "art/traffic_lights"
YARD_DIR = ROOT / "art/deep_bays"
# The lay-by look road_lights.grf ships for each stop type.
BAYS = {"bus": "bus_red_floor", "truck": "truck_hatched"}

# The yard pieces of one kind and facing, kinds and facings in the engine's order: each layer's left side, outer then
# inner, each by place along the bay, then the right side alike, then the head.
YARD_KINDS = ("bus", "truck")
YARD_FACINGS = ("ne", "se", "sw", "nw")
YARD_PLACES = ("single", "entry", "middle", "head")
YARD_PIECES = [
	f"{layer}/{side}"
	for layer in ("ground", "furniture")
	for side in [f"{role}/{variant}/{place}" for role in ("left", "right") for variant in ("outer", "inner") for place in YARD_PLACES] + ["head/all/head"]
]

def cut_sprites(stem: str) -> list[Zoomed]:
	"""Every sprite of a cut in the shipped post's folder, from its sheets and its json of places and offsets."""
	folder = POSTS_DIR / SHIPPED_POSTS
	layout = json.loads((folder / f"{stem}.json").read_text())
	sheets = {zoom: Image.open(folder / (f"{stem}.png" if zoom == 1 else f"{stem}_{zoom}x.png")) for zoom in ZOOMS}
	result = []
	for n in range(len(layout)):
		zoomed = {}
		for zoom in ZOOMS:
			left, top, width, height, xoffs, yoffs = layout[str(n)][str(zoom)]
			zoomed[zoom] = (sheets[zoom].crop((left, top, left + width, top + height)), xoffs, yoffs)
		result.append(zoomed)
	return result


def icon_and_cursor() -> list[Zoomed]:
	"""The toolbar icon and the cursor, the front view's green post with its hot spot at the foot, as light_posts.py cut them."""
	front = cut_sprites("sprites")
	return [front[len(STATES)], front[STATES.index(("green", False))]]


def zebra_flat(axis: str, ground: str) -> Zoomed:
	"""The junction crosswalk's Gemini bars across the middle of a flat straight road of @p ground on @p axis, at every zoom."""
	return {zoom: cropped(crosswalk_overlay(axis, ZEBRA_NEAR, zoom, ground), -31 * zoom, 0) for zoom in ZOOMS}


def zebra_slopes(ground: str) -> list[Zoomed]:
	"""The zebra on a straight road of @p ground up each inclined slope, NE to NW."""
	result = []
	for road_axis, slope_axis, edge in SLOPES:
		zoomed = {}
		for zoom in ZOOMS:
			flat = crosswalk_overlay(road_axis, ZEBRA_NEAR, zoom, ground)
			zoomed[zoom] = shear_to_slope(flat, zoom, slope_axis, edge)
		result.append(zoomed)
	return result


def zebra_signs() -> list[Zoomed]:
	"""The blue zebra signs on their posts for an X and a Y road, as zebra_sign.py cut them from Gemini's picture."""
	return load_signs(SIGN_DIR)


def crosswalks() -> list[Zoomed]:
	"""Each junction's crosswalk on each of its arms, in junction_crosswalks' order, which SPR_ROAD_JUNCTION_CROSSWALKS counts."""
	by_zoom = {zoom: junction_crosswalks(zoom) for zoom in ZOOMS}
	return [{zoom: by_zoom[zoom][n][2] for zoom in ZOOMS} for n in range(len(by_zoom[1]))]


def zebras(ground: str) -> list[Zoomed]:
	"""A zebra's stripes on a road of @p ground in sprite order: X, Y, then up each slope, NE to NW."""
	return [zebra_flat("x", ground), zebra_flat("y", ground), *zebra_slopes(ground)]


def yard_absent(kind: str, piece: str) -> bool:
	"""Whether a yard piece has nothing to draw, as YardPieceDrawn in road_yard.cpp skips it: a bus yard has nothing on
	an island's left half nor across its head."""
	layer, role, variant, _ = piece.split("/")
	return kind == "bus" and layer == "furniture" and (role, variant) in (("left", "inner"), ("head", "all"))


def yards() -> list[Zoomed]:
	"""Every yard piece as yard_sprites.py cut it, a clear pixel where yard_absent says the engine draws nothing."""
	layout = json.loads((YARD_DIR / "yard_sprites.json").read_text())
	sheets = {zoom: Image.open(YARD_DIR / ("yard_sprites.png" if zoom == 1 else f"yard_sprites_{zoom}x.png")) for zoom in ZOOMS}
	result = []
	for kind in YARD_KINDS:
		for facing in YARD_FACINGS:
			for piece in YARD_PIECES:
				name = f"{kind}/{facing}/{piece}"
				if yard_absent(kind, piece) != (name not in layout):
					raise SystemExit(f"{name} is {'missing' if name not in layout else 'cut'}, where yard_absent says otherwise")
				zoomed = {}
				for zoom in ZOOMS:
					if name not in layout:
						zoomed[zoom] = (Image.new("P", (1, 1), CLEAR), 0, 0)
						continue
					left, top, width, height, xoffs, yoffs = layout[name][str(zoom)]
					zoomed[zoom] = (sheets[zoom].crop((left, top, left + width, top + height)), xoffs, yoffs)
				result.append(zoomed)
	return result


def yard_floors() -> list[Zoomed]:
	"""Each yard lane's floor as yard_sprites.py cut it, by kind, facing and place, as SPR_YARD_FLOORS counts them."""
	layout = json.loads((YARD_DIR / "yard_sprites.json").read_text())
	sheets = {zoom: Image.open(YARD_DIR / ("yard_sprites.png" if zoom == 1 else f"yard_sprites_{zoom}x.png")) for zoom in ZOOMS}
	result = []
	for kind in YARD_KINDS:
		for facing in YARD_FACINGS:
			for place in YARD_PLACES:
				spans = layout[f"{kind}/{facing}/floor/{place}"]
				zoomed = {}
				for zoom in ZOOMS:
					left, top, width, height, xoffs, yoffs = spans[str(zoom)]
					zoomed[zoom] = (sheets[zoom].crop((left, top, left + width, top + height)), xoffs, yoffs)
				result.append(zoomed)
	return result


# The sprite families in grf order before the casts, each a function and its arguments, built side by side and
# gathered in this order.
Family = tuple[Callable[..., list[Zoomed]], tuple[str | int, ...]]
# A worker's peak memory with headroom: the pool takes no more workers than free memory holds.
WORKER_MB = 400
MAX_WORKERS = 16


def families(bays: dict[str, str]) -> list[Family]:
	return [
		(zebras, ("paved",)),
		(zebra_signs, ()),
		(icon_and_cursor, ()),
		(crosswalks, ()),
		(bay_sprites, (bays["bus"],)),
		(zebras, ("grass",)),
		(cut_sprites, ("views",)),
		(bay_sprites, (bays["truck"],)),
		(yards, ()),
		(half_piece_tools, ()),
		*((half_pieces, (roadside,)) for roadside in ROADSIDES),
		(paved_grounds, ()),
		(bend_sprites, ()),
		*((square_ends, (roadside,)) for roadside in ROADSIDES),
		(junction_sprites, ()),
		(sloped_strips, ()),
		(piece_arrows, ()),
		*((open_ends, (roadside,)) for roadside in ROADSIDES),
		(piece_crosswalks, ()),
		(cut_sprites, ("diagonal_views",)),
		(straight_arrows, ()),
		(bent_straight_crosswalks, ()),
		(open_junction_sprites, ()),
		(yard_floors, ()),
	]


def build_family(family: Family) -> tuple[list[Zoomed], float]:
	function, args = family
	start = time.monotonic()
	return function(*args), time.monotonic() - start


def pool_size() -> int:
	"""Workers for the cores other work leaves idle and the memory free now, at most MAX_WORKERS."""
	cpus = os.cpu_count() or 1
	free_cores = int(cpus - os.getloadavg()[0])
	meminfo = Path("/proc/meminfo").read_text()
	available_kb = int(re.search(r"MemAvailable:\s+(\d+)", meminfo).group(1))
	free_memory = available_kb // 1024 // WORKER_MB
	return max(1, min(MAX_WORKERS, free_cores, free_memory))


def sprites(bays: dict[str, str]) -> tuple[list[Zoomed], CastTable, list[Zoomed]]:
	"""Every sprite in grf order, the casts last since the generator decides their count, the cast table, and the
	casts' cobbled twins, cobbles.grf's last block."""
	work = families(bays)
	scenes = range(scene_count())
	workers = pool_size()
	print(f"{len(work)} sprite families and {len(scenes)} scenes' casts on {workers} workers", flush=True)
	start = time.monotonic()
	with ProcessPoolExecutor(workers, mp_context=multiprocessing.get_context("fork")) as pool:
		# The casts are most of the work, so they queue first.
		cast_futures = [pool.submit(scene_casts, index) for index in scenes]
		futures = [pool.submit(build_family, family) for family in work]
		items = []
		for (function, args), future in zip(work, futures):
			family_items, seconds = future.result()
			print(f"{seconds:6.0f} s  {function.__name__}{args}", flush=True)
			items.extend(family_items)
		casts = [future.result() for future in cast_futures]
	table, cast_items, cobbled_casts = cast_layout(casts)
	print(f"{time.monotonic() - start:6.0f} s  all, {table[0]} cast sprites, {table[2]} with a cobbled twin", flush=True)
	return items + cast_items, table, cobbled_casts


# The cast table and the cast sprites the joint check's forked workers read. Passed with each task, they were pickled
# once a scene, which took longer than the check.
_joint_casts: tuple[CastTable, list[Zoomed]] | None = None


def joint_task(check: Callable[..., dict[int, int]], *args: int | Zoomed) -> dict[int, int]:
	"""@p check of one scene, its own arguments @p args followed by the cast table and sprites joint_check left."""
	assert _joint_casts is not None
	return check(*args, *_joint_casts)


def junction_cut_slot(slots: dict[str, int], variant: int, case: int) -> int:
	"""Where junction @p case's cut on J lies for roadside @p variant: a block of each roadside's cuts for the mixed
	tiles, the V tiles and the junctions with an open far end."""
	blocks = (("mixed", 0, MIXED_CASES), ("v", MIXED_CASES, CLOSED_CASES), ("open", CLOSED_CASES, len(junction_cases())))
	block, first, end = next(block for block in blocks if case < block[2])
	return slots[block] + variant * (end - first) + case - first


def joint_check(items: list[Zoomed], slots: dict[str, int], cast_table: CastTable) -> None:
	"""Stops the build where a strip, junction, bend or pair cap scene's cuts, drawn as the game does, differ from the scene painted
	once (road_joints.py)."""
	global _joint_casts
	_joint_casts = (cast_table, items[len(items) - cast_table[0]:])
	strips = len(strip_lines())
	cases = len(junction_cases())
	start = time.monotonic()
	with ProcessPoolExecutor(pool_size(), mp_context=multiprocessing.get_context("fork")) as pool:
		futures = [pool.submit(joint_task, strip_joint, index, items[slots["strips"] + index]) for index in range(strips)]
		for variant in range(len(JUNCTION_VARIANTS)):
			for case in range(cases):
				own = items[junction_cut_slot(slots, variant, case)]
				futures.append(pool.submit(joint_task, junction_joint, strips + variant * cases + case, own))
		bends_end = strips + junction_rows() + bend_rows()
		futures += [pool.submit(joint_task, bend_joint, index) for index in range(strips + junction_rows(), bends_end)]
		caps_end = bends_end + cap_rows()
		futures += [pool.submit(joint_task, cap_joint, index) for index in range(bends_end, caps_end)]
		futures += [pool.submit(joint_task, taper_joint, index) for index in range(caps_end, scene_count())]
		results = [future.result() for future in futures]
	failing = [(index, result) for index, result in enumerate(results) if any(result.values())]
	for index, result in failing:
		print(f"scene {index} joint differs: " + ", ".join(f"{count} px at {zoom}x" for zoom, count in result.items()))
	print(f"{time.monotonic() - start:6.0f} s  joint check, {len(results)} scenes, {len(failing)} differ", flush=True)
	if failing:
		raise SystemExit("a scene's cuts differ from the scene painted once")


CASTS_SLOT = r"SPR_ROAD_CASTS\s*=\s*SPR_ROAD_LIGHTS_BASE \+ (\d+);"
STRIPS_SLOT = r"SPR_ROAD_PAVED_STRIPS\s*=\s*SPR_ROAD_LIGHTS_BASE \+ (\d+);"
MIXED_SLOT = r"SPR_ROAD_JUNCTION_MIXED\s*=\s*SPR_ROAD_LIGHTS_BASE \+ (\d+);"
V_SLOT = r"SPR_ROAD_JUNCTION_V\s*=\s*SPR_ROAD_LIGHTS_BASE \+ (\d+);"
OPEN_SLOT = r"SPR_ROAD_JUNCTION_OPEN\s*=\s*SPR_ROAD_LIGHTS_BASE \+ (\d+);"
COUNT_SLOT = r"(ROAD_LIGHTS_SPRITE_COUNT\s*=\s*)(\d+);"
COBBLE_CASTS_SLOT = r"SPR_COBBLES_CASTS\s*=\s*SPR_COBBLES_BASE \+ (\d+);"
COBBLES_COUNT_SLOT = r"(COBBLES_SPRITE_COUNT\s*=\s*)(\d+);"


def slot(pattern: str, sprites_h: str) -> int:
	match = re.search(pattern, sprites_h)
	if match is None:
		raise SystemExit(f"sprites.h has no slot matching {pattern}")
	return int(match.group(1))


def write_if_changed(path: Path, text: str) -> None:
	"""Leave an unchanged header's time alone, since sprites.h rebuilds most of jgrpp."""
	if not path.exists() or path.read_text() != text:
		path.write_text(text)


def with_sprite_count(sprites_h: str, pattern: str, count: int) -> str:
	"""@p sprites_h with the count @p pattern matches set to @p count: the casts come last in road_lights.grf and
	cobbles.grf, and the generator sizes them."""
	if re.search(pattern, sprites_h) is None:
		raise SystemExit(f"sprites.h has no count matching {pattern}")
	return re.sub(pattern, rf"\g<1>{count};", sprites_h)


def write_cobbles(cobbled_casts: list[Zoomed], sprites_h: str, baseset: Path) -> str:
	"""cobbles.grf in @p baseset, cobble_sprites.py's sprites then the casts' cobbled twins, and @p sprites_h with its
	COBBLES_SPRITE_COUNT."""
	items = cobble_items()
	if len(items) != slot(COBBLE_CASTS_SLOT, sprites_h):
		raise SystemExit(f"{len(items)} cobble sprites before the casts against SPR_COBBLES_CASTS {slot(COBBLE_CASTS_SLOT, sprites_h)}: fix the slots in sprites.h")
	items += cobbled_casts
	write_grf(items, palette_flat(), baseset / "cobbles.grf", baseset / "cobbles", stem="cobbles", writer="light_sprites.py")
	print(baseset / "cobbles.grf", len(items), "sprites", flush=True)
	return with_sprite_count(sprites_h, COBBLES_COUNT_SLOT, len(items))


def preview(items: list[Zoomed], palette: list[int], out: Path) -> None:
	gap = 4
	normal = [item[1] for item in items]
	width = sum(image.width for image, _, _ in normal) + gap * (len(normal) + 1)
	height = max(image.height for image, _, _ in normal) + 2 * gap
	canvas = Image.new("P", (width, height), 3)
	canvas.putpalette(palette)
	x = gap
	for image, _, _ in normal:
		canvas.paste(image, (x, gap), image.point(lambda i: 255 if i else 0, "1"))
		x += image.width + gap
	canvas.resize((width * 4, height * 4), Image.Resampling.NEAREST).convert("RGB").save(out)


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--preview", type=Path, help="png to draw every normal zoom sprite into at 4 times size")
	parser.add_argument("--bus-bays", choices=sorted(BAY_LOOKS), default=BAYS["bus"], help="the bus lay-by look")
	parser.add_argument("--truck-bays", choices=sorted(BAY_LOOKS), default=BAYS["truck"], help="the truck lay-by look")
	parser.add_argument("--jgrpp", type=Path, default=ROOT / "jgrpp", help="the jgrpp checkout whose sprites.h sets the slots and whose baseset ships the grf")
	parser.add_argument("--grf", type=Path, help="where the grf goes, a scratch build's baseset for a look not shipped")
	parser.add_argument("--labels", action="store_true", help="paint each road pixel's class for join_check.sh, into a scratch --grf")
	args = parser.parse_args()
	os.nice(10)
	bays = {"bus": args.bus_bays, "truck": args.truck_bays}
	baseset = args.jgrpp / "media/baseset"
	grf_shipped = baseset / "road_lights.grf"
	grf = args.grf or grf_shipped
	shipped = grf.resolve() == grf_shipped.resolve()
	if shipped and bays != BAYS:
		raise SystemExit("that look is not what ships: give a scratch --grf")
	# A build copies a grf into its baseset only when the source changes, so labels there would stay for later runs.
	if args.labels and grf.resolve().parent.name == "baseset":
		raise SystemExit("labels never go into a baseset: give a scratch --grf")
	half_piece_sprites.LABELS_EVERYWHERE = args.labels
	palette = Image.open(PALETTE_SOURCE).getpalette()
	if palette is None:
		raise SystemExit(f"{PALETTE_SOURCE} has no palette")
	sprites_h_path = args.jgrpp / "src/table/sprites.h"
	sprites_h = sprites_h_path.read_text()
	items, cast_table, cobbled_casts = sprites(bays)
	before_casts = len(items) - cast_table[0]
	if before_casts != slot(CASTS_SLOT, sprites_h):
		raise SystemExit(f"{before_casts} sprites before the casts against SPR_ROAD_CASTS {slot(CASTS_SLOT, sprites_h)} in {args.jgrpp}: fix the slots in sprites.h")
	slots = {"strips": slot(STRIPS_SLOT, sprites_h), "mixed": slot(MIXED_SLOT, sprites_h), "v": slot(V_SLOT, sprites_h),
		"open": slot(OPEN_SLOT, sprites_h)}
	joint_check(items, slots, cast_table)
	write_grf(items, palette, grf, baseset / "road_lights" if shipped else grf.with_suffix(""))
	if shipped:
		sprites_h = write_cobbles(cobbled_casts, sprites_h, baseset)
		write_if_changed(sprites_h_path, with_sprite_count(sprites_h, COUNT_SLOT, len(items)))
		write_if_changed(args.jgrpp / "src/table/road_casts.h", cast_header(cast_table))
	if args.preview:
		preview(items, palette, args.preview)


if __name__ == "__main__":
	main()
