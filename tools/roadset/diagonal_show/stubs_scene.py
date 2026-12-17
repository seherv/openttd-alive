"""Writes the console lines of stubs.sh's scene: every kind of junction whose run stops open beside it.

A mixed tile's piece runs on across the joint beside a straight that ends at the joint (side street) or crosses it
(crossing), for each track and joint end. Its run stops open at the junction tile's far edge (far), one piece past the
joint (across) or both. A V tile's stub is either the branch, capped at the joint beside a through piece, or the piece
across the joint, beside one that turns the line a quarter there, and the through piece's run may stop one piece past
the joint too. Two runs crossing at a joint (x) stop one arm, or all four.

Usage: stubs_scene.py <x> <y> <out dir>. Writes build_lines.txt, expect.txt (x y and the `ends` text the tile must
print), nocross.txt (x y and the RoadBits no crosswalk of the tile may sit on, since a stub takes none) and views.txt
(name x y per case) for a block whose north tile is x y.
"""

import sys
from pathlib import Path

NE, SE, SW, NW = range(4)
OFF = {NE: (-1, 0), SE: (0, 1), SW: (1, 0), NW: (0, -1)}
PIECE_EDGES = {"upper": (NE, NW), "lower": (SE, SW), "left": (SW, NW), "right": (NE, SE)}
OPPOSITE = {"upper": "lower", "lower": "upper", "left": "right", "right": "left"}
TRACKS = ("upper", "lower", "left", "right")
# The track numbers `ends` prints, from TRACK_UPPER.
TRACK_IDS = {"upper": 2, "lower": 3, "left": 4, "right": 5}
Tile = tuple[int, int]


def step(tile: Tile, edge: int, n: int = 1) -> Tile:
	return (tile[0] + n * OFF[edge][0], tile[1] + n * OFF[edge][1])


def other_edge(track: str, edge: int) -> int:
	first, second = PIECE_EDGES[track]
	return second if first == edge else first


def piece(tile: Tile, track: str) -> str:
	return f"peeps_diagroad build {tile[0]} {tile[1]} {tile[0]} {tile[1]} {track}"


def straight(start: Tile, end: Tile) -> str:
	return f"peeps_motorway try stub {start[0]} {start[1]} {end[0]} {end[1]}"


def run_beyond(tile: Tile, track: str, edge: int, pieces: int) -> list[str]:
	"""The run carrying @p track of @p tile on across its @p edge, @p pieces long."""
	lines = []
	for _ in range(pieces):
		tile = step(tile, edge)
		track = OPPOSITE[track]
		lines.append(piece(tile, track))
		edge = other_edge(track, (edge + 2) % 4)
	return lines


# A stub's tile, the `ends` text it must print and the RoadBits its crosswalks must keep off.
Check = tuple[Tile, str, int]


def road_bit(edge: int) -> int:
	return 1 << (3 - edge)


def stub_check(tile: Tile, track: str, joint: int, joint_kind: str, lone: bool = False) -> Check:
	"""The check of stub @p track of @p tile, whose end at @p joint reads @p joint_kind and whose other end is open.
	A @p lone piece draws its crosswalk by either edge, a junction tile's piece by its far one."""
	ends = [joint_kind if edge == joint else "open" for edge in PIECE_EDGES[track]]
	no_crosswalk = road_bit(other_edge(track, joint)) | (road_bit(joint) if lone else 0)
	return tile, f"track,{TRACK_IDS[track]},ends,{ends[0]},{ends[1]}", no_crosswalk


def across_check(j: Tile, track: str, joint: int, lone: bool = True) -> Check:
	"""The check of the piece carrying @p track of @p j on across @p joint, which stops open one piece past it."""
	return stub_check(step(j, joint), OPPOSITE[track], (joint + 2) % 4, "run_on", lone)


def mixed_case(j: Tile, track: str, joint: int, crossing: bool, far_open: bool, across_open: bool) -> tuple[list[str], list[Check]]:
	lines = [piece(j, track), *run_beyond(j, track, joint, 1 if across_open else 2)]
	if not far_open:
		lines += run_beyond(j, track, other_edge(track, joint), 2)
	away = (joint + 2) % 4
	lines.append(straight(step(j, away, 2), step(j, joint, 3) if crossing else j))
	checks = [stub_check(j, track, joint, "run_on")] if far_open else []
	if across_open:
		checks.append(across_check(j, track, joint))
	return lines, checks


def v_case(j: Tile, joint: int, through: str, other: str, branch_stub: bool, across_open: bool) -> tuple[list[str], list[Check]]:
	"""A V tile at @p j: @p through runs on across @p joint, where with @p across_open its run stops one piece on.
	With @p branch_stub it runs on at its far end too and @p other is the stub, else it is the stub and @p other runs
	on at its far end."""
	lines = [piece(j, through), piece(j, other), *run_beyond(j, through, joint, 1 if across_open else 2)]
	kept = through if branch_stub else other
	lines += run_beyond(j, kept, other_edge(kept, joint), 2)
	checks = [stub_check(j, other, joint, "capped_through") if branch_stub else stub_check(j, through, joint, "run_on")]
	if across_open:
		checks.append(across_check(j, through, joint))
	return lines, checks


def x_case(j: Tile, joint: int, open_arms: tuple[bool, bool, bool, bool]) -> tuple[list[str], list[Check]]:
	"""Two runs crossing at @p joint of @p j. @p open_arms is which arms stop open: the far ends on @p j of its upper
	or lower piece and of its left or right one, then the same two runs one piece past the joint."""
	pair = [track for track in TRACKS if joint in PIECE_EDGES[track]]
	a, back = step(j, joint), (joint + 2) % 4
	lines, checks = [], []
	for track, far_open, across_open in zip(pair, open_arms[:2], open_arms[2:]):
		lines += [piece(j, track), piece(a, OPPOSITE[track])]
		if far_open:
			checks.append(stub_check(j, track, joint, "run_on"))
		else:
			lines += run_beyond(j, track, other_edge(track, joint), 2)
		if across_open:
			checks.append(across_check(j, track, joint, lone=False))
		else:
			lines += run_beyond(a, OPPOSITE[track], other_edge(OPPOSITE[track], back), 2)
	return lines, checks


MIXED_STATES = (("far", True, False), ("across", False, True), ("both", True, True))
X_ARMS = (("far_first", (True, False, False, False)), ("far_second", (False, True, False, False)), ("all", (True, True, True, True)))
CELL = 9
COLUMNS = 16


def main() -> None:
	x0, y0, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
	built: list[tuple[str, Tile, list[str], list[Check]]] = []

	def cell() -> Tile:
		index = len(built)
		return (x0 + CELL * (index % COLUMNS) + 4, y0 + CELL * (index // COLUMNS) + 4)

	for track in TRACKS:
		for joint in PIECE_EDGES[track]:
			for crossing in (False, True):
				for state, far_open, across_open in MIXED_STATES:
					j = cell()
					name = f"mixed_{track}_{joint}_{'crossing' if crossing else 'side'}_{state}"
					built.append((name, j, *mixed_case(j, track, joint, crossing, far_open, across_open)))
	for joint in range(4):
		pair = [track for track in TRACKS if joint in PIECE_EDGES[track]]
		for through, other in (pair, pair[::-1]):
			for branch_stub in (True, False):
				for across_open in (False, True):
					j = cell()
					name = f"v_{joint}_{through}_{'branch' if branch_stub else 'across'}{'_short' if across_open else ''}"
					built.append((name, j, *v_case(j, joint, through, other, branch_stub, across_open)))
	for joint in range(4):
		for state, open_arms in X_ARMS:
			j = cell()
			built.append((f"x_{joint}_{state}", j, *x_case(j, joint, open_arms)))
	(out / "build_lines.txt").write_text("".join(line + "\n" for _, _, lines, _ in built for line in lines))
	(out / "expect.txt").write_text("".join(f"{tile[0]} {tile[1]} {want}\n" for _, _, _, checks in built for tile, want, _ in checks))
	(out / "nocross.txt").write_text("".join(f"{tile[0]} {tile[1]} {bits}\n" for _, _, _, checks in built for tile, _, bits in checks))
	(out / "views.txt").write_text("".join(f"{name} {j[0]} {j[1]}\n" for name, j, _, _ in built))


main()
