"""The three sites of each sized industry type, smallest first, as signed off in docs/design/industry-giants.md.

The engine reads an industry's size from its layout number (docs/design/industry-giants-blueprint.md).
"""
from dataclasses import dataclass

Cells = dict[tuple[int, int], str]
# The type's own tile numbers, a dot where the site has no tile.
Rows = tuple[str, ...]
# A piece, the tile of its top corner, and how far its picture moves from there in sixteenths of a tile.
Put = tuple[str, int, int, int, int]


@dataclass(frozen=True)
class Yard:
	"""Open ground with pieces standing on it off the tile grid."""

	deep: int
	wide: int
	puts: tuple[Put, ...]

	def cells(self) -> Cells:
		return {(x, y): "" for x in range(self.deep) for y in range(self.wide)}


ROWS: dict[str, tuple[Rows, Rows, Rows]] = {
	"iron_ore_mine": (
		("10 2 5", "8 7 6"),
		("10 2 5 9", "10 2 5 6", "8 11 1 8", "7 3 4 7"),
		("10 2 5 9 10 2 5 9", "10 2 5 6 10 2 5 6", "8 11 1 8 8 11 1 8", "7 3 4 7 7 3 4 7", "8 8 1 6 8 7 8 8", "1 8 8 7 1 8 8 1", "7 1 6 7 1 7 1 7"),
	),
	"plastics_plant": (
		("10 7 9", "8 6 10", "5 4 3"),
		("2 1 10 7 9", "2 1 8 6 10", "2 1 5 4 3"),
		("2 1 10 7 9 2 1 10 7 9", "2 1 8 6 10 2 1 8 6 10", "2 1 5 4 3 2 1 5 4 3") * 2,
	),
	"dairy": (
		("7 5", "6 4", "8 8"),
		("7 5 7 5", "6 4 6 4", "8 8 3 8", ". 1 2 ."),
		("7 5 7 5 7 5 7 5", "6 4 6 4 6 4 6 4", "8 8 8 8 8 8 8 8", "7 5 7 5 7 5 8 3", "6 4 6 4 6 4 1 2", "8 8 8 8 8 8 8 8"),
	),
	"abattoir": (
		("12 11 12", "8 9 10"),
		("12 12 11 12", "12 8 9 10", ". . . .", "12 5 6 7", "1 2 3 4"),
		(
			"12 12 11 12 12 12 11 12 12 12 11 12",
			"12 8 9 10 12 8 9 10 12 8 9 10",
			"12 12 12 12 12 12 12 12 12 12 12 12",
			"12 5 6 7 12 5 6 7 12 5 6 7",
			"1 2 3 4 1 2 3 4 1 2 3 4",
		),
	),
	"household_goods_factory": (
		("6 2", "7 1", "9 3"),
		("6 6 2", "7 7 1", "6 6 2", "7 7 4", "9 9 3"),
		("6 6 2 6 6 2", "7 7 1 7 7 1", "6 6 2 6 6 2", "7 7 1 7 7 1", "6 6 2 6 6 2", "7 7 4 7 7 4", "9 9 3 9 9 3"),
	),
	"furniture_factory": (
		(". 3", "5 2", "4 1"),
		("3 6", "2 3", "1 2", "5 1", "4 6"),
		("5 3 3 3 3 3 6", "4 2 2 2 2 2 6", "6 1 1 1 1 1 6", "6 6 6 6 6 6 6", "5 3 3 3 3 3 6", "4 2 2 2 2 2 6", "6 1 1 1 1 1 6"),
	),
	"arable_farm": (("3 4",), ("3 4 2", "1 5 ."), ("1 1 2 5 5", "4 4 2 . 3", "1 1 . 5 .")),
	"mixed_farm": (("4 7",), ("4 1 .", "5 3 8"), ("1 2 . 4 .", "1 2 3 7 5", "3 8 6 7 5")),
	"dairy_farm": (("4 1",), ("4 1 2", "5 6 ."), ("1 1 2 . 4", "3 3 8 7 5", "3 3 8 7 6")),
}

# Tiles of one piece as (down, right, tile number). They move together, so their joins hold.
PIECES: dict[str, dict[str, tuple[tuple[int, int, str], ...]]] = {
	"steel_mill": {"furnace": ((0, 0, "3"), (0, 1, "4")), "hall": ((0, 1, "9"), (1, 0, "11"), (1, 1, "10"))},
	"coal_mine": {"pit": ((0, 0, "1"), (0, 1, "2"))},
}

# Percent each yard's colours are pulled toward grey.
CALM = {"steel_mill": 35, "coal_mine": 35, "oil_refinery": 50, "oil_wells": 35}

# The ground under a whole yard, a spriteset of src/tile.pnml.
YARD_GROUNDS = {"steel_mill": "calm_gravel", "coal_mine": "calm_gravel", "oil_refinery": "calm_asphalt", "oil_wells": "calm_gravel"}

YARDS: dict[str, tuple[Yard, Yard, Yard]] = {
	"steel_mill": (
		Yard(3, 3, (("furnace", 0, 0, 0, 0), ("hall", 1, 0, 0, 0), ("2", 2, 2, 0, 0))),
		Yard(6, 4, (
			("furnace", 0, 0, 2, 3), ("8", 1, 3, 4, 0), ("hall", 2, 0, 5, 2), ("7", 3, 3, 4, -3), ("2", 5, 1, 0, 3), ("5", 5, 3, -3, 0),
		)),
		Yard(9, 8, (
			("furnace", 1, 0, 0, 3), ("furnace", 2, 3, 2, -2), ("furnace", 0, 5, 3, 4), ("8", 2, 6, 0, 2), ("8", 3, 6, 3, -2),
			("hall", 4, 0, 4, 2), ("hall", 5, 3, 0, 5), ("hall", 7, 1, -2, 0), ("7", 5, 6, 3, 2), ("2", 8, 4, -2, 3), ("5", 7, 6, -4, 0),
			("6", 8, 6, 0, -5),
		)),
	),
	"coal_mine": (
		Yard(2, 3, (("pit", 0, 0, 0, 0), ("5", 1, 2, -3, 0), ("4", 1, 1, -3, 0))),
		Yard(4, 3, (("pit", 0, 0, 2, 3), ("3", 2, 0, 0, 2), ("4", 2, 2, 0, 0), ("6", 3, 2, -4, 0), ("5", 3, 1, -4, 0))),
		Yard(6, 7, (
			("pit", 0, 0, 3, 2), ("pit", 2, 2, 0, 4), ("pit", 1, 5, 2, -3), ("3", 3, 0, -3, 2), ("3", 3, 5, 4, 0), ("4", 4, 3, 0, 0),
			("5", 4, 4, 0, 0), ("6", 5, 2, -4, 0), ("5", 5, 3, -4, 0), ("6", 5, 4, -4, 0), ("4", 5, 5, -4, 0),
		)),
	),
	"oil_refinery": (
		Yard(2, 3, (("3", 0, 0, 0, 0), ("4", 0, 1, 0, 3), ("1", 1, 1, 0, 3))),
		Yard(4, 6, (
			("3", 0, 1, 0, 0), ("4", 0, 2, 0, 4), ("3", 1, 1, 4, 0), ("2", 0, 5, 3, -3), ("5", 3, 0, -3, 3), ("1", 2, 4, 0, 0),
			("1", 3, 4, -3, 0), ("1", 3, 3, -3, -3),
		)),
		Yard(7, 8, (
			("3", 0, 1, 2, 0), ("4", 0, 2, 2, 4), ("3", 1, 1, 6, 0), ("4", 2, 2, 4, 5), ("3", 1, 4, 0, 3), ("2", 0, 6, 4, 0), ("2", 5, 0, 0, 5),
			("5", 3, 0, 4, 4), ("1", 2, 6, 0, 0), ("1", 3, 6, 3, 0), ("1", 3, 5, 3, -4), ("1", 4, 6, 6, 2), ("1", 5, 3, 0, 4),
			("1", 5, 4, 0, 7), ("1", 6, 3, 0, 1), ("5", 6, 6, -3, 0),
		)),
	),
	"oil_wells": (
		Yard(3, 3, (("1", 0, 1, 0, 0), ("1", 1, 2, 3, 0), ("1", 2, 1, 0, 3), ("2", 1, 0, 0, 0))),
		Yard(4, 5, (
			("1", 0, 1, 0, 3), ("1", 0, 4, 2, 0), ("1", 2, 2, 0, -3), ("1", 3, 4, 0, 0), ("1", 1, 3, 3, 0), ("1", 3, 1, 0, 2), ("2", 2, 0, 0, 0),
		)),
		Yard(7, 8, (
			("1", 0, 1, 2, 0), ("1", 0, 5, 0, 4), ("1", 1, 3, 4, 0), ("1", 2, 6, 0, 0), ("1", 3, 1, 0, 4), ("1", 3, 4, 3, 0), ("1", 4, 7, 0, -4),
			("1", 5, 2, 0, 0), ("1", 5, 5, 4, 0), ("1", 6, 3, -4, 5), ("1", 1, 7, 2, 0), ("1", 2, 2, 0, -3), ("1", 4, 3, 2, 2), ("1", 6, 0, 0, 3),
			("1", 6, 6, 0, -2), ("2", 4, 5, 0, 0), ("2", 1, 0, 0, 0),
		)),
	),
}


def cells_of(rows: Rows) -> Cells:
	return {(x, y): cell for x, row in enumerate(rows) for y, cell in enumerate(row.split()) if cell != "."}


def fits_inside(small: Cells, big: Cells) -> bool:
	"""Whether some shift puts every tile of the small site under a tile of the big one, so an industry can grow over itself."""
	deep, wide = (1 + max(at[axis] for at in big) for axis in (0, 1))
	return any(all((x + down, y + right) in big for x, y in small) for down in range(deep) for right in range(wide))


def check_sites() -> None:
	"""Stops the run when a type that grows has a site its next one cannot stand over."""
	sites: dict[str, list[Cells]] = {kind: [cells_of(rows) for rows in sizes] for kind, sizes in ROWS.items() if not kind.endswith("_farm")}
	sites |= {kind: [yard.cells() for yard in sizes] for kind, sizes in YARDS.items()}
	for kind, (small, middle, giant) in sites.items():
		if not (fits_inside(small, middle) and fits_inside(middle, giant)):
			raise SystemExit(f"{kind}: a site does not fit inside the next size")
