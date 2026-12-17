"""Writes the console lines for town_junctions.sh: step 6 previews of a town's diagonal main road (DESIGN.md Diagonal
roads, step 6). Two copies of one level run with four side streets and a crossing, the side streets at 45 degrees in
one and as the 90 degree stub on a V tile in the other, then a staircase of corners, treads of three and a piece run
on the same line. Houses fill the free tiles beside every road.

Usage: town_junctions_scene.py <out dir>. Writes build.txt (console lines) and views.txt (name x y per block centre).
"""

import sys
from pathlib import Path

Tile = tuple[int, int]
STEPS = 12
ARM = 4
NEIGHBOURS = ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1))


def d(*args: object) -> str:
	return "peeps_diagroad " + " ".join(str(a) for a in args)


def t(*args: object) -> str:
	return "peeps_motorway try " + " ".join(str(a) for a in args)


class Block:
	"""A level road from x0 y0: an X lead-in from NE, a run whose upper tiles U_k = (x0 + k, y0 - k) and lower tiles
	L_k = (x0 + k, y0 - k - 1) alternate, and a Y lead-out to NW from U_STEPS."""

	def __init__(self, x0: int, y0: int) -> None:
		self.x0, self.y0 = x0, y0
		self.lines: list[str] = []
		self.roads: set[Tile] = set()

	def upper(self, k: int) -> Tile:
		return (self.x0 + k, self.y0 - k)

	def lower(self, k: int) -> Tile:
		return (self.x0 + k, self.y0 - k - 1)

	def drag(self, a: Tile, b: Tile, kind: str = "road") -> None:
		self.lines.append(t(kind, *a, *b))
		for x in range(min(a[0], b[0]), max(a[0], b[0]) + 1):
			for y in range(min(a[1], b[1]), max(a[1], b[1]) + 1):
				self.roads.add((x, y))

	def leads(self) -> None:
		"""Each lead's drag reaches onto the run's end tile, since a drag lays only the inward half of its end tiles and
		so would leave the tile beside the run a dead end."""
		self.drag((self.x0 - 4, self.y0), (self.x0, self.y0))
		end = self.upper(STEPS)
		self.drag(end, (end[0], end[1] - 4))

	def run(self) -> None:
		self.lines.append(d("build", *self.upper(0), *self.upper(STEPS), "upper"))
		for k in range(STEPS + 1):
			self.roads.add(self.upper(k))
			if k < STEPS:
				self.roads.add(self.lower(k))

	def piece(self, tile: Tile, track: str) -> None:
		self.lines.append(d("build", *tile, *tile, track))

	def houses(self, roads: set[Tile]) -> list[str]:
		"""A house on each free tile beside this block's roads that hides none of @p roads, every block's: the view looks
		from the south, so a tall house hides the tiles up to 2 behind it on x and y."""
		spots = {(x + dx, y + dy) for x, y in self.roads for dx, dy in NEIGHBOURS} - roads
		clear = sorted(spot for spot in spots if not any((spot[0] - dx, spot[1] - dy) in roads for dx in range(3) for dy in range(3)))
		return [t("house", x, y) for x, y in clear]


def junction_block(x0: int, y0: int, stub: bool) -> Block:
	"""Side streets at U_2 (Y from SE), L_3 (X from NE), L_8 (Y from NW) and U_10 (X from SW), each heading away from
	the X crossing at the joint between U_6 and L_5, so no two streets meet. A 45 degree street runs on through its
	junction tile to the joint; a stub's last tile is a piece square to the run on the run's tile, a V tile, with the
	straight beyond."""
	block = Block(x0, y0)
	block.leads()
	block.run()
	x, y = block.upper(2)
	if stub:
		block.piece((x, y), "right")
		block.drag((x, y + 1), (x, y + ARM))
	else:
		block.drag((x, y), (x, y + ARM))
	x, y = block.lower(3)
	if stub:
		block.piece((x, y), "right")
		block.drag((x - 1, y), (x - ARM, y))
	else:
		block.drag((x, y), (x - ARM, y))
	x, y = block.lower(8)
	if stub:
		block.piece((x, y), "left")
		block.drag((x, y - 1), (x, y - ARM))
	else:
		block.drag((x, y), (x, y - ARM))
	x, y = block.upper(10)
	if stub:
		block.piece((x, y), "left")
		block.drag((x + 1, y), (x + ARM, y))
	else:
		block.drag((x, y), (x + ARM, y))
	x, y = block.upper(6)
	block.drag((x + ARM, y), (x - 1 - ARM, y))
	return block


def staircase_block(x0: int, y0: int, tread: int) -> Block:
	"""The run's line laid as road corners, in treads of @p tread tiles: +x then -y, one script drag per tread so the
	tiles where treads meet hold a corner."""
	block = Block(x0, y0)
	block.leads()
	at = (x0, y0)
	end = block.upper(STEPS)
	axis = -1
	while at != end:
		if axis == 1:
			nxt = (min(at[0] + tread, end[0]), at[1])
		else:
			nxt = (at[0], max(at[1] - tread, end[1]))
		if nxt != at:
			block.drag(at, nxt, "scriptroad")
		at = nxt
		axis = -axis
	return block


def main() -> None:
	out = Path(sys.argv[1])
	blocks = {
		"q1_45": junction_block(60, 90, False),
		"q1_90": junction_block(60, 150, True),
		"q2_stairs": staircase_block(140, 80, 1),
		"q2_treads": staircase_block(146, 86, 3),
	}
	diag = Block(152, 92)
	diag.leads()
	diag.run()
	blocks["q2_diag"] = diag
	lines: list[str] = []
	for block in blocks.values():
		lines += block.lines
	roads = set().union(*(block.roads for block in blocks.values()))
	for block in blocks.values():
		lines += block.houses(roads)
	for block in blocks.values():
		xs = [x for x, _ in block.roads]
		ys = [y for _, y in block.roads]
		lines.append(d("look", min(xs), min(ys), max(xs), max(ys), "lights"))
	(out / "build.txt").write_text("\n".join(lines) + "\n")
	views = [f"{name} {block.upper(STEPS // 2)[0]} {block.upper(STEPS // 2)[1]}" for name, block in blocks.items()]
	(out / "views.txt").write_text("\n".join(views) + "\n")


if __name__ == "__main__":
	main()
