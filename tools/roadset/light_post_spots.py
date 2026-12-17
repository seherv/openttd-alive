"""Checks that every light post a lit junction scene stands (DESIGN.md Diagonal roads) has its foot on the pavement of
the tile that draws it, clear of asphalt, kerb and crosswalk, for every scene kind and driving side.

The spots mirror road_light.cpp's FarArmPost and StraightArmPost: a mixed tile's straight far arm takes a post on J,
its joint arm one on the plain straight across (A) and its piece far arm one on a plain straight beyond (B). Its
PiecePost tables give a V tile's far arms posts on J, a joint arm one on the single piece across (A), parallel to J's
or not, and a mixed tile's piece far arm one on the single piece beyond (B), with diagonal heads. Each foot is the lowest pixels of the post's vehicle sprite and
of its walk-only sprite (views.json, diagonal_views.json), and every pixel within FOOT_RADIUS of it must be pavement in
the scene diagonal_junctions renders for that tile.
`uv run --with numpy --with pillow --with scipy light_post_spots.py` prints each post that misses and exits 1 if any does.
"""
import json
import sys
from functools import cache

import numpy as np
from PIL import Image

from diagonal_junctions import PAVEMENT, MIXED_NAMES, STRAIGHT_AXIS, Element, Junction, mixed, scene_kinds, v_tile
from half_piece_curve import EDGE_PIECES, PARALLEL, PIECE_EDGES
from half_piece_sprites import TRACKS
from junction_sprites import tile_points
from light_posts import ART, SHIPPED

NE, SE, SW, NW = range(4)
ARM_NAMES = ("ne", "se", "sw", "nw")
# A post's foot must sit this far inside the pavement, in tile units, so its pole never touches a kerb.
FOOT_RADIUS = 0.5
# MIXED_KINDS whose tile across the joint is a plain straight: the straight carries on and the piece does not.
STRAIGHT_ACROSS_KIND = 2
# MIXED_KINDS whose tile across the joint holds the piece alone: the piece carries on and the straight does not.
PIECE_ACROSS_KIND = 1
V_NAMES = ("crossing", "upper or lower on", "left or right on", "ends")

# road_light.cpp V_FAR_ARM_POSTS, JOINT_PIECE_POSTS and BEYOND_PIECE_POSTS: per piece by its end at the joint or, beyond,
# at the scene, spot, facing, right kerb.
V_FAR_ARM_POSTS = {
	"upper": (((11, 6), 3, True), ((6, 11), 1, False)), "lower": (((10, 5), 3, False), ((5, 9), 1, True)),
	"left": (((5, 6), 0, False), ((9, 11), 2, True)), "right": (((11, 9), 2, False), ((6, 4), 0, True)),
}
JOINT_PIECE_POSTS = {
	"upper": (((9, 8), 3, True), ((9, 9), 1, False)), "lower": (((8, 7), 3, False), ((7, 7), 1, True)),
	"left": (((7, 8), 0, False), ((7, 9), 2, True)), "right": (((9, 7), 2, False), ((9, 7), 0, True)),
}
BEYOND_PIECE_POSTS = {
	"upper": (((7, 10), 3, True), ((11, 7), 1, False)), "lower": (((6, 9), 3, False), ((9, 5), 1, True)),
	"left": (((9, 10), 0, False), ((5, 7), 2, True)), "right": (((7, 5), 2, False), ((11, 9), 0, True)),
}


def light_post_of(arm: int, right: bool) -> tuple[int, int]:
	"""road_light.cpp LightPostOf: the stock post's spot for @p arm, right of the vehicles coming in where @p right."""
	spots = {NE: ((1, 1), (1, 14)), NW: ((14, 1), (1, 1)), SW: ((14, 14), (14, 1)), SE: ((1, 14), (14, 14))}
	return spots[arm][0 if right else 1]


def far_arm_post(arm: int, right: bool) -> tuple[int, int]:
	"""road_light.cpp FarArmPost: a mixed tile's straight far arm post, a unit nearer the far edge than the stock one."""
	x, y = light_post_of(arm, right)
	step = {NE: (-1, 0), SE: (0, 1), SW: (1, 0), NW: (0, -1)}[arm]
	return x + step[0], y + step[1]


def straight_arm_post(arm: int, right: bool, inward: int) -> tuple[int, int]:
	"""road_light.cpp StraightArmPost: an arm's post on the plain straight across it, @p inward units from the scene."""
	stock = light_post_of(arm, right)
	along = 16 - inward if arm in (NE, NW) else inward
	return (along, stock[1]) if arm in (NE, SW) else (stock[0], along)


def lone_piece(track: str, edge: int) -> Junction:
	"""A single piece on the tile across J's @p edge, as tile A renders it: J's @p track carried on, with no corners."""
	return Junction(edge, (Element(track=track, across=True),))


def lone_straight(edge: int) -> Junction:
	"""A plain straight on the tile across J's @p edge, as tile A renders it."""
	return Junction(edge, (Element(axis=STRAIGHT_AXIS[edge], across=True),))


@cache
def post_foot(arm: int, right: bool, way_in: bool, stem: str = "views") -> tuple[float, float]:
	"""Where the post of @p arm (a facing in diagonal_views) meets the ground, its vehicle post where @p way_in, else its
	walk post, in tile units from the point it is drawn at, as bend_seams.foot reads a stock sprite (road_light.cpp
	LightPostSprite and PiecePostSprite)."""
	index = ((0 if right else 4) + arm) * 4 if way_in else 32 + (arm + (1 if right else 3)) % 4 * 2
	x, y, width, height, xoffs, yoffs = json.loads((ART / SHIPPED / f"{stem}.json").read_text())[str(index)]["1"]
	pixels = np.array(Image.open(ART / SHIPPED / f"{stem}.png"))[y:y + height, x:x + width]
	rows, columns = np.nonzero(pixels)
	bottom = rows.max()
	screen_x = xoffs + columns[rows == bottom].mean() + 0.5
	screen_y = yoffs + bottom + 0.5
	return (screen_y - screen_x / 2) / 2, (screen_y + screen_x / 2) / 2


def misses(junction_tile: str, junction, spot: tuple[int, int], arm: int, right: bool, stem: str) -> str | None:
	"""Why the post at @p spot on @p junction_tile of @p junction stands off its tile's pavement, or None."""
	if not (0 <= spot[0] <= 15 and 0 <= spot[1] <= 15):
		return "box off the tile"
	zoom = 2
	x, y = tile_points(zoom)
	kind = scene_kinds(junction, junction_tile, zoom)
	for way_in in (True, False):
		offset = post_foot(arm, right, way_in, stem)
		foot = np.array([spot[0] + offset[0], spot[1] + offset[1]])
		kinds = kind[np.hypot(x - foot[0], y - foot[1]) <= FOOT_RADIUS]
		if not (kinds == PAVEMENT).all():
			post = "vehicle" if way_in else "walk"
			touched = sorted(set(int(k) for k in kinds) - {PAVEMENT})
			return f"{post} post foot {foot.round(2)} touches {touched} (0 ground, 1 asphalt, 2 kerb)"
	return None


def posts() -> list[tuple[str, str, object, tuple[int, int], int, bool, str]]:
	"""Every scene post: its name, the tile drawing it, the scene, its spot, its arm or facing, its kerb or driving side
	and its sheet."""
	found = []
	for right in (True, False):
		side = "right" if right else "left"
		for track in TRACKS:
			for end in (0, 1):
				joint = PIECE_EDGES[track][end]
				for kind in (1, 2):
					junction = mixed(track, joint, kind)
					name = f"mixed {track} end {end} {MIXED_NAMES[kind]} {side}"
					far = joint ^ 2
					found.append((f"{name} far arm {ARM_NAMES[far]}", "J", junction, far_arm_post(far, right), far, right, "views"))
					if kind == STRAIGHT_ACROSS_KIND:
						found.append((f"{name} joint arm {ARM_NAMES[joint]}", "A", junction, straight_arm_post(joint, right, 6), joint, right, "views"))
				far = PIECE_EDGES[track][1 - end]
				found.append((f"piece {track} far arm {ARM_NAMES[far]} {side} beyond on straight", "A", lone_straight(far), straight_arm_post(far, right, 4), far, right, "views"))
	for track in TRACKS:
		for end in (0, 1):
			joint = PIECE_EDGES[track][end]
			spot, facing, right_kerb = V_FAR_ARM_POSTS[track][end]
			for kind in range(4):
				found.append((f"v {V_NAMES[kind]} {track} end {end} far arm", "J", v_tile(joint, kind), spot, facing, right_kerb, "diagonal_views"))
			across = PARALLEL[track]
			spot, facing, right_kerb = JOINT_PIECE_POSTS[across][PIECE_EDGES[across].index(joint ^ 2)]
			on = 1 if track == EDGE_PIECES[joint][0] else 2
			for name, junction in ((f"mixed {track} end {end} {MIXED_NAMES[PIECE_ACROSS_KIND]}", mixed(track, joint, PIECE_ACROSS_KIND)), (f"v {V_NAMES[on]} {track} end {end}", v_tile(joint, on))):
				found.append((f"{name} joint arm on piece {across}", "A", junction, spot, facing, right_kerb, "diagonal_views"))
			# A piece across the joint turned off J's: its post by its own end at the joint, on its lone piece.
			turned = next(piece for piece in EDGE_PIECES[joint ^ 2] if piece != across)
			spot, facing, right_kerb = JOINT_PIECE_POSTS[turned][PIECE_EDGES[turned].index(joint ^ 2)]
			carried = next(piece for piece, parallel in PARALLEL.items() if parallel == turned)
			found.append((f"{track} end {end} joint arm on turned piece {turned}", "A", lone_piece(carried, joint), spot, facing, right_kerb, "diagonal_views"))
			# A mixed tile's piece far arm: the post on the single piece beyond its far end, by that piece's end at J.
			far = PIECE_EDGES[track][1 - end]
			beyond = PARALLEL[track]
			spot, facing, right_kerb = BEYOND_PIECE_POSTS[beyond][PIECE_EDGES[beyond].index(far ^ 2)]
			found.append((f"mixed {track} end {end} far arm on piece {beyond}", "A", lone_piece(track, far), spot, facing, right_kerb, "diagonal_views"))
	return found


def main() -> None:
	problems = 0
	checked = 0
	for name, tile, junction, spot, arm, right, stem in posts():
		checked += 1
		reason = misses(tile, junction, spot, arm, right, stem)
		if reason is None:
			continue
		problems += 1
		print(f"{name}: post {spot} on {tile}: {reason}")
	print(f"{checked} posts checked, {problems} off the pavement")
	sys.exit(1 if problems else 0)


if __name__ == "__main__":
	main()
