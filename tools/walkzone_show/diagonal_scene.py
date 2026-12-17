"""Console lines and checks for diagonal.sh: walk zones on diagonal road pieces (DESIGN.md Diagonal roads, step 5c).

Usage: diagonal_scene.py lines <build | info | change | town> <x> <y>, or diagonal_scene.py check <x> <y> <m1.txt> <m3.txt>.
Each block lays roads, a bus stop and houses round one piece shape. Stops are built in block order, so block n's stop is
station n. A house's want is in or out of its block's saved zone.
"""

import sys
from dataclasses import dataclass, field
from pathlib import Path

Tile = tuple[int, int]
# The bridged block's spot off the scene's corner, which its change lines lay the bridge head from.
BRIDGED_AT = (30, 90)


@dataclass
class Block:
	name: str
	stop: Tile
	roads: list[str] = field(default_factory=list)
	paved: list[tuple[Tile, Tile]] = field(default_factory=list)
	houses: list[tuple[Tile, str]] = field(default_factory=list)
	describe: list[Tile] = field(default_factory=list)
	run: list[Tile] = field(default_factory=list)
	walks: list[tuple[Tile, Tile, float]] = field(default_factory=list)
	# Junction tiles whose 5 by 5 neighbourhood lists its crosswalk arms, and the arms wanted on tiles: RoadBits, NW 1, SW 2, SE 4, NE 8.
	junctions: list[Tile] = field(default_factory=list)
	crosswalks: dict[Tile, int] = field(default_factory=dict)
	after: list[str] = field(default_factory=list)


def d(*args: object) -> str:
	return "peeps_diagroad " + " ".join(str(a) for a in args)


def m(*args: object) -> str:
	return "peeps_motorway try " + " ".join(str(a) for a in args)


def lone_run(name: str, p: int, y: int, paved: bool) -> Block:
	"""A run of 16 pieces from an upper at (p, y + 6) down to a lower at (p - 8, y + 13), ends open, stop off its north side."""
	block = Block(name, (p - 2, y + 4))
	block.roads = [d("build", p, y + 6, p - 8, y + 13, "upper"), m("stub", p - 3, y + 4, p - 1, y + 4)]
	if paved:
		block.paved = [((p - 9, y + 3), (p + 1, y + 14))]
	# North side beside the run, south side across it, beside the end piece and in front of its open end.
	block.houses = [((p - 3, y + 7), "in"), ((p - 2, y + 9), "out" if paved else "in"), ((p + 1, y + 6), "in"), ((p, y + 5), "in")]
	block.run = [(p - i, y + 6 + i) for i in range(8)]
	block.describe = [(p, y + 6), (p - 1, y + 6), (p - 4, y + 10)]
	return block


def pair(name: str, r: int, y: int) -> Block:
	"""Two runs a line apart, pair tiles (r - i, y + 6 + i), stop off the north carriageway, a house across both."""
	block = Block(name, (r - 4, y + 7))
	block.roads = [d("build", r, y + 6, r - 8, y + 13, "upper"), d("build", r, y + 6, r - 7, y + 13, "lower"), m("stub", r - 4, y + 6, r - 4, y + 8)]
	block.paved = [((r - 9, y + 3), (r + 1, y + 15))]
	block.houses = [((r - 6, y + 10), "in"), ((r - 2, y + 10), "out"), ((r - 3, y + 11), "out")]
	block.describe = [(r - 2, y + 8), (r - 3, y + 8), (r - 2, y + 9)]
	return block


def bend(name: str, s: int, y: int) -> Block:
	"""A straight Y road from (s, y) bending into a run at (s, y + 6), stop on the straight."""
	block = Block(name, (s, y + 3))
	block.roads = [d("build", s, y + 6, s - 4, y + 9, "upper"), m("stub", s, y, s, y + 5), m("scriptroad", s, y + 5)]
	block.paved = [((s - 5, y - 1), (s + 1, y + 10))]
	block.houses = [((s - 1, y + 4), "in"), ((s + 1, y + 4), "in"), ((s - 2, y + 6), "in"), ((s, y + 7), "in")]
	block.describe = [(s, y + 5), (s, y + 6)]
	return block


def side_street(name: str, t: int, y: int) -> Block:
	"""A run through (t, y + 6), a straight Y road from it south: the mixed tile (t, y + 6), stop on the stem."""
	block = Block(name, (t, y + 9))
	# The stem leads on to a motorway 7 tiles from the junction tile, so its arm reads as a motorway arm.
	block.roads = [d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t, y + 6, t, y + 12), f"peeps_motorway {t} {y + 13} {t} {y + 16}"]
	block.paved = [((t - 5, y + 1), (t + 5, y + 13))]
	# The stop cuts the stem's lead to the motorway, so the stem takes its crosswalk and the house across the run is in.
	block.houses = [((t - 1, y + 9), "in"), ((t + 1, y + 8), "in"), ((t, y + 4), "in")]
	block.describe = [(t, y + 6), (t, y + 5), (t, y + 7)]
	block.junctions = [(t, y + 6)]
	block.crosswalks = {(t - 1, y + 6): 2, (t, y + 5): 4, (t, y + 6): 4}
	return block


def crossing(name: str, x0: int, y: int) -> Block:
	"""A straight Y road across a run: mixed tiles (x0, y + 6) and (x0, y + 5), stop on the south arm."""
	block = Block(name, (x0, y + 8))
	block.roads = [d("build", x0 + 4, y + 2, x0 - 4, y + 9, "upper"), m("stub", x0, y, x0, y + 12)]
	block.paved = [((x0 - 5, y - 1), (x0 + 5, y + 13))]
	block.houses = [((x0 - 1, y + 9), "in"), ((x0 + 1, y + 8), "in"), ((x0 - 1, y + 4), "in"), ((x0 + 1, y + 3), "in")]
	block.describe = [(x0, y + 6), (x0, y + 5)]
	block.junctions = [(x0, y + 6), (x0, y + 5)]
	block.crosswalks = {(x0 - 1, y + 6): 2, (x0, y + 5): 1, (x0, y + 6): 4, (x0 + 1, y + 5): 8}
	return block


def two_runs(name: str, v: int, y: int) -> Block:
	"""Two runs crossing on V tiles (v, y + 6) and (v, y + 5), stop on a straight in the south-east quarter."""
	block = Block(name, (v - 1, y + 10))
	block.roads = [d("build", v + 4, y + 2, v - 4, y + 9, "upper"), d("build", v + 4, y + 10, v - 4, y + 1, "left"), m("stub", v - 2, y + 10, v, y + 10)]
	block.paved = [((v - 5, y), (v + 5, y + 11))]
	# The houses in the other quarters lie past the stop's reach, so walks from the stop's quarter show the crossings.
	block.houses = [((v, y + 8), "in"), ((v - 2, y + 5), "out"), ((v + 2, y + 6), "out")]
	block.describe = [(v, y + 6), (v, y + 5)]
	block.junctions = [(v, y + 6), (v, y + 5)]
	block.crosswalks = {(v, y + 5): 10, (v, y + 6): 10}
	block.walks = [((v, y + 8), (v + 2, y + 6), 4.0), ((v, y + 8), (v - 2, y + 5), 5.0)]
	return block


def motorway_arm(name: str, s: int, y: int) -> Block:
	"""A straight Y road from a motorway bending into a run at (s, y + 6), and a stem south off the run's mixed tile
	(s - 2, y + 8): the run's arm toward the bend leads to the motorway, so it takes no crosswalk. Stop on the stem."""
	block = Block(name, (s - 2, y + 11))
	block.roads = [d("build", s, y + 6, s - 4, y + 9, "upper"), f"peeps_motorway {s} {y - 4} {s} {y - 1}", m("stub", s, y, s, y + 5), m("scriptroad", s, y + 5),
			m("stub", s - 2, y + 8, s - 2, y + 14)]
	block.paved = [((s - 7, y - 1), (s + 2, y + 15))]
	block.houses = [((s - 3, y + 11), "in"), ((s - 1, y + 11), "in")]
	block.describe = [(s - 2, y + 8)]
	block.junctions = [(s - 2, y + 8)]
	block.crosswalks = {(s - 3, y + 8): 2, (s - 2, y + 8): 4}
	return block


def two_tees(name: str, t: int, y: int) -> Block:
	"""A run with stems south off its mixed tiles (t, y + 6) and (t - 1, y + 7), one tile apart, stop on the first stem."""
	block = Block(name, (t, y + 10))
	block.roads = [d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t, y + 6, t, y + 12), m("stub", t - 1, y + 7, t - 1, y + 12)]
	block.paved = [((t - 5, y + 1), (t + 5, y + 13))]
	block.houses = [((t + 1, y + 9), "in"), ((t, y + 4), "in"), ((t - 2, y + 10), "in")]
	block.describe = [(t, y + 6), (t - 1, y + 7), (t - 1, y + 6)]
	block.junctions = [(t, y + 6), (t - 1, y + 7)]
	# The tile between is the first junction's piece beyond and the second's across its joint: it takes the latter's.
	block.crosswalks = {(t - 2, y + 7): 2, (t - 1, y + 6): 4, (t - 1, y + 7): 4, (t, y + 5): 4, (t, y + 6): 4}
	return block


def sloped(name: str, t: int, y: int) -> Block:
	"""The side street T with no motorway and slopes beside its mixed tile (t, y + 6): the piece beyond it, which then
	takes no crosswalk, and a run tile past the one across its joint."""
	block = Block(name, (t, y + 9))
	block.roads = [d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t, y + 6, t, y + 12)]
	block.paved = [((t - 5, y + 1), (t + 5, y + 13))]
	block.after = [d("raise", t - 1, y + 6, "n"), d("raise", t + 2, y + 6, "n")]
	block.houses = [((t - 1, y + 10), "in"), ((t + 1, y + 9), "in")]
	block.describe = [(t, y + 6)]
	block.junctions = [(t, y + 6)]
	block.crosswalks = {(t, y + 5): 4, (t, y + 6): 4}
	return block


def two_across(name: str, t: int, y: int) -> Block:
	"""A lone piece (t - 1, y + 6) across the joints of two mixed tiles beside it, stems east and south: it takes none."""
	block = Block(name, (t - 1, y + 10))
	block.roads = [d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t - 1, y + 7, t - 1, y + 12), m("stub", t, y + 6, t + 5, y + 6)]
	block.paved = [((t - 5, y + 1), (t + 6, y + 13))]
	block.describe = [(t, y + 6), (t - 1, y + 7), (t - 1, y + 6)]
	block.junctions = [(t, y + 6), (t - 1, y + 7)]
	block.crosswalks = {(t - 2, y + 7): 2, (t - 1, y + 7): 4, (t, y + 5): 4, (t, y + 6): 2}
	return block


def two_beyond(name: str, t: int, y: int) -> Block:
	"""A lone piece (t - 1, y + 6) beyond the pieces of two mixed tiles beside it, whose stems cross at (t, y + 7): it
	takes none."""
	block = Block(name, (t, y + 10))
	block.roads = [d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t, y + 6, t, y + 12), m("stub", t - 1, y + 7, t + 4, y + 7)]
	block.paved = [((t - 5, y + 1), (t + 5, y + 13))]
	block.describe = [(t, y + 6), (t - 1, y + 7), (t - 1, y + 6)]
	block.junctions = [(t, y + 6), (t - 1, y + 7)]
	# The stems' crossroads draws its own crosswalks where the mixed tiles' far ones would meet them.
	block.crosswalks = {(t - 2, y + 7): 2, (t - 1, y + 7): 2, (t, y + 5): 4, (t, y + 6): 4, (t, y + 7): 15}
	return block


def cobbled(name: str, t: int, y: int) -> Block:
	"""The side street T with no motorway in an old centre, whose straights draw on cobbles and its pieces do not."""
	block = Block(name, (t, y + 9))
	# The scene map has one town, 0, with no old centre of its own.
	block.roads = [f"peeps_council centre 0 {t} {y + 6} 6", d("build", t + 4, y + 2, t - 4, y + 9, "upper"), m("stub", t, y + 6, t, y + 12)]
	block.paved = [((t - 5, y + 1), (t + 5, y + 13))]
	block.describe = [(t, y + 6)]
	block.junctions = [(t, y + 6)]
	block.crosswalks = {(t - 1, y + 6): 2, (t, y + 5): 4, (t, y + 6): 4}
	return block


def bridged(name: str, s: int, y: int) -> Block:
	"""The motorway arm T, whose straight Y road bends at (s, y) to a road tile (s + 1, y) and on to a motorway east of it.
	The change puts a road bridge head on that road tile, spanning west over the bend, so the arm then meets the head
	from behind under its first span and takes a crosswalk. Stop on the stem."""
	block = Block(name, (s - 2, y + 11))
	block.roads = [d("build", s, y + 6, s - 4, y + 9, "upper"), f"peeps_motorway {s + 2} {y} {s + 5} {y}", m("road", s, y, s, y + 5), m("road", s, y, s + 1, y),
			m("stub", s - 2, y + 8, s - 2, y + 14)]
	block.paved = [((s - 7, y - 1), (s + 2, y + 15))]
	block.houses = [((s - 3, y + 11), "in"), ((s - 1, y + 11), "in")]
	block.describe = [(s - 2, y + 8), (s, y)]
	block.junctions = [(s - 2, y + 8)]
	block.crosswalks = {(s - 3, y + 8): 2, (s - 2, y + 8): 4}
	return block


def reach_run(name: str, p: int, y: int, pieces: int) -> Block:
	"""A straight Y road from (p, y) with a stop, bending into a paved run of @p pieces at (p, y + 6), houses north of the run at both ends."""
	steps = pieces // 2
	block = Block(name, (p, y + 3))
	block.roads = [d("build", p, y + 6, p - steps, y + 5 + steps, "upper"), m("stub", p, y, p, y + 5), m("scriptroad", p, y + 5)]
	block.paved = [((p - steps - 3, y - 1), (p + 1, y + steps + 7))]
	first = (p - 2, y + 6)
	last = (p - steps - 1, y + 5 + steps)
	block.houses = [(first, "in")]
	block.run = [(p - i, y + 6 + i) for i in range(steps)] + [(p - i - 1, y + 6 + i) for i in range(steps)]
	# Open land beside the run walks as a stair, so the kerb is the shortest way only where it counts as the straight line it is.
	block.walks = [(first, last, (steps - 1) * 2 * 2**0.5)]
	return block


def blocks(x: int, y: int) -> list[Block]:
	return [lone_run("paved", x + 10, y, True), lone_run("country", x + 30, y, False), pair("pair", x + 50, y), bend("bend", x + 70, y),
			side_street("tee", x + 90, y), crossing("cross", x + 110, y), two_runs("runs", x + 130, y), reach_run("reach10", x + 20, y + 30, 10),
			reach_run("reach20", x + 50, y + 30, 20), motorway_arm("mwarm", x + 20, y + 64), two_tees("twotees", x + 50, y + 60),
			sloped("sloped", x + 80, y + 60), two_across("twoacross", x + 110, y + 60), two_beyond("twobeyond", x + 140, y + 60),
			cobbled("cobbled", x + 110, y + 90), bridged("bridged", x + BRIDGED_AT[0], y + BRIDGED_AT[1])]


def build_lines(x: int, y: int) -> list[str]:
	lines = ["setting economy.place_houses 2"]
	for block in blocks(x, y):
		lines += block.roads
		for (x0, y0), (x1, y1) in block.paved:
			lines.append(m("pave", x0, y0, x1, y1))
		lines.append(m("stop", *block.stop))
	for block in blocks(x, y):
		lines += block.after
		lines += [m("house", *tile) for tile, _ in block.houses]
	return lines


def town_lines(x: int, y: int) -> list[str]:
	"""A paved run with a straight crossing it beside the town centre, laid just before the save for diagonal_shot.sh."""
	return [m("clear", 242, 207, 250, 217), d("build", 249, 209, 243, 214, "upper"), m("stub", 246, 207, 246, 216), m("pave", 242, 207, 250, 217),
			d("info", 246, 212), d("info", 245, 212)]


def info_lines(x: int, y: int) -> list[str]:
	lines = []
	for index, block in enumerate(blocks(x, y)):
		lines.append(f"echo block,{block.name},{index}")
		lines += [d("info", *tile) for tile in block.describe]
		lines.append(f"peeps_walkzone {index}")
		lines += [f"peeps_walkzone at {index} {tx} {ty}" for (tx, ty), _ in block.houses]
		lines += [f"peeps_walkzone at {index} {tx} {ty}" for tx, ty in block.run]
		lines += [f"peeps_walkpairs walk {a[0]} {a[1]} {b[0]} {b[1]} 20" for a, b, _ in block.walks]
		lines += [f"peeps_motorway info {tx} {ty}" for tx, ty in scanned(block)]
	lines.append("peeps_crosswalks")
	return lines


def scanned(block: Block) -> list[Tile]:
	return sorted({(jx + dx, jy + dy) for jx, jy in block.junctions for dx in range(-2, 3) for dy in range(-2, 3)})


def change_lines(x: int, y: int) -> list[str]:
	"""A paved run laid through the paved block's zone and taken up, each followed by the zone, in the month the scene is laid."""
	p = x + 10
	tee = blocks(x, y)[4]
	(tx0, ty0), (tx1, ty1) = tee.paved[0]
	bridge_index = len(blocks(x, y)) - 1
	bridge_block = blocks(x, y)[bridge_index]
	s, sy = x + BRIDGED_AT[0], y + BRIDGED_AT[1]
	return ["echo change,laid", d("build", p + 3, y + 2, p - 1, y + 5, "upper"), m("pave", p - 2, y + 1, p + 4, y + 6), "peeps_walkzone 0",
			f"peeps_walkzone at 0 {p + 1} {y + 5}", "echo change,removed", d("remove", p + 3, y + 2, p - 1, y + 5, "upper"), "peeps_walkzone 0",
			# A stem off the paved run makes a junction with crosswalks beside the zone, then goes again.
			"echo change,stem", m("stub", p - 4, y + 10, p - 4, y + 13), m("pave", p - 6, y + 9, p - 2, y + 14), f"peeps_motorway info {p - 4} {y + 10}",
			"peeps_walkzone 0", "echo change,unstem", m("roadremove", p - 4, y + 10, p - 4, y + 13), f"peeps_motorway info {p - 4} {y + 10}", "peeps_walkzone 0",
			"echo change,snow", d("look", tx0, ty0, tx1, ty1, "paved", "snow"), *(f"peeps_motorway info {tx} {ty}" for tx, ty in scanned(tee)), "peeps_walkzone 4",
			# Snow on the tile one V crosswalk spills onto takes that crosswalk alone.
			"echo change,spillsnow", d("look", x + 131, y + 5, x + 131, y + 5, "paved", "snow"), f"peeps_motorway info {x + 130} {y + 5}",
			# A bridge head on the road beside the bend cuts the arm's lead to the motorway from under the first span, then a
			# motorway road where the head stood leads it there again.
			"echo change,bridge", m("roadbridgeforce", s + 1, sy, s - 2, sy), f"peeps_motorway info {s + 1} {sy}",
			*(f"peeps_motorway info {tx} {ty}" for tx, ty in scanned(bridge_block)), f"peeps_walkzone {bridge_index}",
			"echo change,unbridge", m("clear", s + 1, sy), f"peeps_walkzone {bridge_index}", f"peeps_motorway {s + 1} {sy} {s + 2} {sy}", f"peeps_motorway info {s + 1} {sy}",
			*(f"peeps_motorway info {tx} {ty}" for tx, ty in scanned(bridge_block)), f"peeps_walkzone {bridge_index}"]


def check(x: int, y: int, logs: list[Path]) -> int:
	text = [log.read_text(errors="replace").splitlines() for log in logs]
	failed = 0
	for index, block in enumerate(blocks(x, y)):
		for (tx, ty), want in block.houses:
			hit = next((line for line in text[0] if line.startswith(f"walkat,{index},{tx},{ty},")), None)
			got = "missing" if hit is None else ("out" if hit.split(",")[4] == "none" else "in")
			print(f"diagonal: {block.name} house {tx},{ty} {got} want {want}{'' if hit is None else ' ' + hit.split(',', 4)[4]}")
			failed |= got != want
	zone_first = [line.split(",")[7] for line in text[0] if line.startswith("walkzone,0,")]
	if len(zone_first) < 3:
		print(f"diagonal: FAIL paved zone printed {len(zone_first)} times, want 3")
		return 1
	cut = next((line for line in text[0] if line.startswith(f"walkat,0,{x + 11},{y + 5},")), "missing")
	print(f"diagonal: paved zone {zone_first[0]}, with a paved run laid {zone_first[1]} ({cut}), taken up {zone_first[2]}")
	zones_ok = int(zone_first[1].split()[2]) < int(zone_first[0].split()[2]) and cut.split(",")[4:5] == ["none"]
	zones_ok &= zone_first[2] == zone_first[0]
	for index, block in enumerate(blocks(x, y)):
		for (ax, ay), (bx, by), real in block.walks:
			hit = next((line for line in text[0] if line.startswith(f"walkpairs,walk,{ax},{ay},{bx},{by},")), "")
			fields = hit.split(",")
			halves = fields[fields.index("halves") + 1] if "halves" in fields else "missing"
			print(f"diagonal: {block.name} kerb walk {halves} half tiles, real {real:.1f}")
			failed |= not halves.isdigit() or int(halves) > real * 1.1 + 4
		ran = [int(line.split(",")[4]) for line in text[0] if line.startswith(f"walkat,{index},") and line.split(",")[4].isdigit()]
		if block.walks:
			print(f"diagonal: {block.name} zone reaches {len(ran)} of {len(block.run)} run tiles, farthest {max(ran, default=0)} half tiles")
	pair_tile = blocks(x, y)[2].describe[0]
	median = any(line.startswith(f"diagroad,info,{pair_tile[0]},{pair_tile[1]},") and "quarters 6" in line for line in text[0])
	print(f"diagonal: pair median {'closed' if median else 'FAIL open'} on {pair_tile[0]},{pair_tile[1]}")
	failed |= check_crosswalks(x, y, text[0])
	if len(zone_first) < 5 or zone_first[4] != zone_first[0]:
		print(f"diagonal: FAIL paved zone with a stem laid and taken up: {zone_first[3:]}, want {zone_first[0]} after")
		failed = 1
	else:
		print(f"diagonal: paved zone with a stem laid {zone_first[3]}, taken up {zone_first[4]}")
	stale = [line for log in text for line in log if line.startswith("walkstale,")]
	zones_ok &= bool(stale) and all(line.split(",")[2] == "differ 0" for line in stale)
	zones_ok &= not any("saved differs" in line for log in text for line in log if line.startswith("walkzone,"))
	print("diagonal: zones " + ("follow the run and match fresh floods" if zones_ok else "FAIL stale or not following the run"))
	failed |= not zones_ok or not median
	return failed


def crosswalk_arms(lines: list[str]) -> dict[Tile, tuple[int, int]]:
	"""Each listed tile's crosswalk arms and drawn arms, from peeps_motorway info lines."""
	arms = {}
	for line in lines:
		if not line.startswith("motorway,info,"):
			continue
		fields = line.split(",")
		tile = (int(fields[2]), int(fields[3]))
		arms[tile] = (int(fields[fields.index("crosswalks") + 1]), int(fields[fields.index("drawn") + 1]))
	return arms


def check_crosswalks(x: int, y: int, lines: list[str]) -> int:
	"""Prints each junction block's crosswalks, checks them against its wants, the map's crosswalk faults, and the stem
	and snow changes."""
	failed = 0
	change = next((n for n, line in enumerate(lines) if line == "change,laid"), len(lines))
	scene = crosswalk_arms(lines[:change])
	for block in blocks(x, y):
		if not block.junctions:
			continue
		found = {tile: arms for tile, arms in scene.items() if tile in scanned(block) and (arms[0] or arms[1])}
		listed = " ".join(f"{tx},{ty}:{a}/{b}" for (tx, ty), (a, b) in sorted(found.items()))
		wrong = block.crosswalks and {tile: arms[0] for tile, arms in found.items()} != block.crosswalks
		print(f"diagonal: {block.name} crosswalks {listed or 'none'}{' FAIL want ' + str(block.crosswalks) if wrong else ''}")
		failed |= bool(wrong)
	faults = next((line for line in lines if line.startswith("crosswalks,junctions,")), "")
	fields = faults.split(",")
	fault_count = fields[fields.index("faults") + 1] if "faults" in fields else "missing"
	print(f"diagonal: map crosswalk faults {fault_count}")
	failed |= fault_count != "0"
	marks = {line: n for n, line in enumerate(lines) if line.startswith("change,")}
	stem = crosswalk_arms(lines[marks.get("change,stem", 0):marks.get("change,unstem", 0)])
	unstem = crosswalk_arms(lines[marks.get("change,unstem", 0):marks.get("change,snow", 0)])
	snow = crosswalk_arms(lines[marks.get("change,snow", len(lines)):marks.get("change,spillsnow", len(lines))])
	spill_snow = crosswalk_arms(lines[marks.get("change,spillsnow", len(lines)):marks.get("change,bridge", len(lines))])
	bridge_scan = set(scanned(blocks(x, y)[-1]))
	before = {tile: arms[0] for tile, arms in scene.items() if tile in bridge_scan and arms[0]}
	bridged_lines = lines[marks.get("change,bridge", len(lines)):marks.get("change,unbridge", len(lines))]
	bridged = {tile: arms[0] for tile, arms in crosswalk_arms(bridged_lines).items() if tile in bridge_scan and arms[0]}
	unbridged = {tile: arms[0] for tile, arms in crosswalk_arms(lines[marks.get("change,unbridge", len(lines)):]).items() if arms[0]}
	built = any(line.startswith("motorway,try,roadbridgeforce,") and line.endswith(",ok") for line in lines)
	added = {tile: arms for tile, arms in bridged.items() if before.get(tile) != arms}
	kept = all(bridged.get(tile, 0) & arms == arms for tile, arms in before.items())
	head_ok = built and kept and len(added) == 1 and unbridged == before
	print(f"diagonal: bridge head on the arm's road {'adds ' + str(added) + ', motorway again takes it' if head_ok else 'FAIL built ' + str(built) + ' ' + str(before) + ' ' + str(bridged) + ' ' + str(unbridged)}")
	spill_snow_ok = list(spill_snow.values()) == [(8, 8)]
	print(f"diagonal: snow on a V crosswalk's spill tile {'takes that one alone' if spill_snow_ok else 'FAIL ' + str(spill_snow)}")
	stem_ok = any(arms[0] for arms in stem.values()) and not any(arms[0] for arms in unstem.values())
	snow_ok = bool(snow) and not any(arms[0] or arms[1] for arms in snow.values())
	print(f"diagonal: stem crosswalks {'laid and gone' if stem_ok else 'FAIL ' + str(stem) + ' ' + str(unstem)}, snow {'takes them' if snow_ok else 'FAIL leaves some'}")
	return failed | (not stem_ok) | (not snow_ok) | (not spill_snow_ok) | (not head_ok)


def main() -> int:
	if sys.argv[1] == "check":
		return check(int(sys.argv[2]), int(sys.argv[3]), [Path(arg) for arg in sys.argv[4:]])
	makers = {"build": build_lines, "info": info_lines, "change": change_lines, "town": town_lines}
	print("\n".join(makers[sys.argv[2]](int(sys.argv[3]), int(sys.argv[4]))))
	return 0


if __name__ == "__main__":
	sys.exit(main())
