"""The join check's layouts and shots: `join_layout.py lines` prints the console lines that lay them, `shots` the
peeps_vehshot lines, `last` the last shot's name, `json` each shot's rectangle for join_seams.py. Stdlib only."""
import json
import sys

ZOOMS = ("normal", "2x", "4x")


def pair(x: int, y: int) -> list[str]:
	"""A pair from (x+10, y+16) toward (x+6, y+19) with straight roads onto both ends, as DiagonalShow lays one."""
	return [
		f"peeps_diagroad build {x + 10} {y + 16} {x + 6} {y + 19} upper",
		f"peeps_diagroad build {x + 10} {y + 16} {x + 7} {y + 20} lower",
		f"peeps_motorway try road {x + 10} {y + 10} {x + 10} {y + 16}",
		f"peeps_motorway try road {x + 10} {y + 16} {x + 11} {y + 16}",
		f"peeps_motorway try road {x + 11} {y + 16} {x + 16} {y + 16}",
		f"peeps_motorway try road {x + 6} {y + 19} {x + 6} {y + 26}",
		f"peeps_motorway try road {x + 7} {y + 20} {x + 6} {y + 20}",
	]


def straight_cap(x: int, y: int) -> list[str]:
	"""Case 1 cap on (x+8, y+18): the pair's upper piece cut beyond it and run on to a straight road."""
	return [
		*pair(x, y),
		f"peeps_diagroad remove {x + 8} {y + 19} {x + 8} {y + 19} upper",
		f"peeps_motorway try road {x + 8} {y + 19} {x + 8} {y + 21}",
		f"peeps_diagroad remove {x + 8} {y + 17} {x + 8} {y + 17} lower",
	]


def v_cap(x: int, y: int) -> list[str]:
	"""The same cap beside a V partner: the upper carriageway turns off left past the cap."""
	return [
		*pair(x, y),
		f"peeps_diagroad remove {x + 8} {y + 19} {x + 8} {y + 19} upper",
		f"peeps_diagroad build {x + 8} {y + 19} {x + 10} {y + 21} left",
		f"peeps_motorway try road {x + 11} {y + 21} {x + 14} {y + 21}",
		f"peeps_diagroad remove {x + 8} {y + 17} {x + 8} {y + 17} lower",
	]


def zebra_cap(x: int, y: int) -> list[str]:
	"""The straight cap with a zebra on its run-on straight, the tile beside the cap."""
	return [*straight_cap(x, y), f"peeps_lights 1 {x + 8} {y + 19}"]


def open_pair(x: int, y: int) -> list[str]:
	"""The pair with no road beyond its far end, so both carriageways end open and their end kerbs cross the edge."""
	return pair(x, y)[:5]


def open_run(x: int, y: int, beside: str) -> list[str]:
	"""A carriageway open at its near edge, across which a straight road ends or a motorway passes (@p beside), so that
	tile draws the end kerb's corner."""
	diagonal = f"peeps_diagroad build {x + 10} {y + 16} {x + 6} {y + 19} upper"
	if beside == "road":
		return [f"peeps_motorway try road {x + 10} {y + 10} {x + 10} {y + 15}", diagonal]
	return [f"peeps_motorway {x + 6} {y + 15} {x + 14} {y + 15}", diagonal]


def short_run(x: int, y: int, steps: int) -> list[str]:
	"""A carriageway from (x+10, y+16) @p steps tiles on, a straight road dragged onto its first tile, as pair() lays
	one, and nothing past its far end."""
	far_x, far_y = x + 10 - steps, y + 16 + steps
	infos = [f"peeps_diagroad info {tx} {ty}" for tx, ty in dict.fromkeys([(x + 10, y + 16), (far_x, far_y)])]
	return [
		f"peeps_diagroad build {x + 10} {y + 16} {far_x} {far_y} upper",
		f"peeps_motorway try road {x + 10} {y + 10} {x + 10} {y + 16}",
		*infos,
	]


def lone_piece(x: int, y: int) -> list[str]:
	"""A lone piece on (x+10, y+16) with nothing past either end."""
	return [f"peeps_diagroad build {x + 10} {y + 16} {x + 10} {y + 16} upper", f"peeps_diagroad info {x + 10} {y + 16}"]


def junction_one(x: int, y: int) -> list[str]:
	"""A mixed junction tile on (x+10, y+16): a straight road through it and a piece whose far end nothing meets."""
	return [
		f"peeps_motorway try road {x + 10} {y + 10} {x + 10} {y + 22}",
		f"peeps_diagroad build {x + 10} {y + 16} {x + 10} {y + 16} upper",
		f"peeps_diagroad info {x + 10} {y + 16}",
	]


def raised_line(vertices: list[tuple[int, int]]) -> list[str]:
	"""Raise each map vertex in @p vertices, through the tile whose south corner it is."""
	return [f"peeps_diagroad raise {vx - 1} {vy - 1} s" for vx, vy in vertices]


def sloped_run(x: int, y: int, raised: tuple[int, ...], track: str) -> list[str]:
	"""A carriageway across vertex lines raised before it is laid, so its pieces stand on the slopes they take:
	along x + y for upper and lower pieces, along x - y for left and right, each line @p raised off the run's own."""
	if track == "upper":
		build = f"peeps_diagroad build {x + 10} {y + 16} {x + 6} {y + 19} upper"
		base = x + y + 26
		lines = [[(vx, base + offset - vx) for vx in range(x + 3, x + 14)] for offset in raised]
		tiles = [(x + 10, y + 16), (x + 9, y + 17), (x + 8, y + 18), (x + 7, y + 19), (x + 9, y + 16), (x + 8, y + 17), (x + 7, y + 18)]
	else:
		build = f"peeps_diagroad build {x + 6} {y + 12} {x + 10} {y + 16} left"
		base = x - y - 6
		lines = [[(vx, vx - base - offset) for vx in range(x + 3, x + 14)] for offset in raised]
		tiles = [(x + 6, y + 12), (x + 7, y + 13), (x + 8, y + 14), (x + 9, y + 15), (x + 7, y + 12), (x + 8, y + 13), (x + 9, y + 14)]
	raises = [line for vertices in lines for line in raised_line(vertices)]
	return [*raises, build, *(f"peeps_diagroad info {tx} {ty}" for tx, ty in tiles)]


def stock(x: int, y: int) -> list[str]:
	"""A stock road crossing and a bend, the reference: its tile edges join as the base set draws them."""
	return [
		f"peeps_motorway try road {x} {y + 4} {x + 8} {y + 4}",
		f"peeps_motorway try road {x + 4} {y} {x + 4} {y + 8}",
		f"peeps_motorway try road {x + 8} {y + 4} {x + 8} {y + 8}",
	]


# name: (lines, (x0, y0, x1, y1)), every counted rectangle's tiles flat at the scene's plateau.
LAYOUTS: dict[str, tuple[list[str], tuple[int, int, int, int]]] = {
	"stock_paved": (stock(30, 62), (30, 62, 38, 70)),
	"stock_grass": (stock(30, 102), (30, 102, 38, 110)),
	"straight_paved": (straight_cap(40, 60), (45, 74, 52, 81)),
	"straight_grass": (straight_cap(40, 100), (45, 114, 52, 121)),
	"v_paved": (v_cap(80, 60), (85, 74, 94, 83)),
	"v_grass": (v_cap(80, 100), (85, 114, 94, 123)),
	"open_paved": (open_pair(110, 60), (113, 74, 122, 81)),
	"open_grass": (open_pair(110, 100), (113, 114, 122, 121)),
}
# Shot for a look but not counted, to keep the counts comparable with the base build's: the slopes also fail
# join_seams.py's flat ground tile map.
LOOK_ONLY: dict[str, tuple[list[str], tuple[int, int, int, int]]] = {
	"tip_road_paved": (open_run(140, 60, "road"), (145, 70, 152, 81)),
	"tip_motorway_paved": (open_run(160, 60, "motorway"), (165, 70, 172, 81)),
	"zebra_paved": (zebra_cap(180, 60), (185, 74, 192, 81)),
	"tip_one_paved": (short_run(140, 20, 0), (145, 30, 152, 41)),
	"tip_two_paved": (short_run(160, 20, 1), (165, 30, 172, 41)),
	"tip_lone_paved": (lone_piece(180, 20), (185, 30, 192, 41)),
	"tip_junction_paved": (junction_one(200, 20), (205, 30, 212, 41)),
	"tip_one_grass": (short_run(220, 20, 0), (225, 30, 232, 41)),
	"slope_upper_paved": (sloped_run(40, 140, (2,), "upper"), (44, 154, 52, 161)),
	"slope_lower_paved": (sloped_run(60, 140, (-1,), "upper"), (64, 154, 72, 161)),
	"slope_both_paved": (sloped_run(80, 140, (0, 1), "upper"), (84, 154, 92, 161)),
	"slope_left_paved": (sloped_run(100, 140, (-1,), "left"), (104, 150, 112, 158)),
	"slope_right_paved": (sloped_run(120, 140, (2,), "left"), (124, 150, 132, 158)),
	"slope_lr_paved": (sloped_run(140, 140, (0, 1), "left"), (144, 150, 152, 158)),
	# A paved pair's junction tile beside grass straights, whose junction halves draw over the spills they take.
	"junction_grass": (pair(130, 100), (134, 108, 146, 122)),
}
LOOKS = ["peeps_diagroad look 140 25 215 48 paved", "peeps_diagroad look 220 25 240 48 grass", "peeps_diagroad look 25 50 200 88 paved", "peeps_diagroad look 25 90 160 130 grass", "peeps_diagroad look 25 135 160 170 paved", "peeps_diagroad look 135 116 140 121 paved"]


def shot_name(name: str, zoom: str) -> str:
	return f"{name}_{zoom}"


def main() -> None:
	what = sys.argv[1]
	if what == "lines":
		for lines, _ in (LAYOUTS | LOOK_ONLY).values():
			print("\n".join(lines))
		print("\n".join(LOOKS))
	elif what == "shots":
		for name, (_, rect) in (LAYOUTS | LOOK_ONLY).items():
			for zoom in ZOOMS:
				print(f"peeps_vehshot {zoom} {' '.join(map(str, rect))} {shot_name(name, zoom)}")
	elif what == "last":
		print(shot_name(list(LOOK_ONLY)[-1], ZOOMS[-1]))
	elif what == "json":
		print(json.dumps({name: rect for name, (_, rect) in LAYOUTS.items()}))


if __name__ == "__main__":
	main()
