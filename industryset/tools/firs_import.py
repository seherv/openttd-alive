# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx"]
# ///
"""Writes src/firs/<industry>.pnml from FIRS's own industry definitions at the commit the Makefile pins.

Each file holds the sprite sets, sprite layouts, tiles and tile layouts of one FIRS industry whose art this set uses. Run with
`uv run tools/firs_import.py` from industryset/. The industry items themselves, with our cargos, live in src/industries.pnml.
"""
import re
import sys
import types
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Any

import httpx
from site_layouts import CALM, PIECES, ROWS, YARD_GROUNDS, YARDS, Cells, Yard, cells_of, check_sites

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "src" / "firs"
COMMIT = re.search(r"^FIRS_COMMIT := (\w+)", (ROOT / "Makefile").read_text(), re.M).group(1)
SOURCE_URL = f"https://raw.githubusercontent.com/andythenorth/firs/{COMMIT}/src/industries"

# The set's industry, its FIRS art source, where its tiles sit when the art leaves it up to the terrain, and its first tile
# ID. A save keeps tiles by ID, so the IDs never move. An industry that outgrows its block fails the run.
SOURCES: list[tuple[str, str, str, int]] = [
	("arable_farm", "arable_farm", "GROUNDSPRITE_NORMAL", 0),
	("mixed_farm", "farm", "GROUNDSPRITE_NORMAL", 5),
	("dairy_farm", "dairy_farm", "GROUNDSPRITE_NORMAL", 13),
	("fishing_grounds", "fishing_grounds", "GROUNDSPRITE_WATER", 21),
	("bakery", "grain_mill", "GROUNDSPRITE_NORMAL", 25),
	("dairy", "dairy", "GROUNDSPRITE_NORMAL", 29),
	("abattoir", "stockyard", "GROUNDSPRITE_NORMAL", 37),
	("oil_wells", "oil_wells", "GROUNDSPRITE_NORMAL", 49),
	("oil_refinery", "oil_refinery", "GROUNDSPRITE_NORMAL", 51),
	("coal_mine", "coal_mine", "GROUNDSPRITE_NORMAL", 56),
	("power_station", "power_plant", "GROUNDSPRITE_NORMAL", 62),
	("forest", "forest", "GROUNDSPRITE_NORMAL", 66),
	("iron_ore_mine", "iron_ore_mine", "GROUNDSPRITE_NORMAL", 70),
	("steel_mill", "integrated_steel_mill", "GROUNDSPRITE_NORMAL", 81),
	("sand_pit", "quarry", "GROUNDSPRITE_NORMAL", 92),
	("glass_works", "glass_works", "GROUNDSPRITE_NORMAL", 110),
	("textile_mill", "textile_mill", "GROUNDSPRITE_NORMAL", 114),
	("plastics_plant", "polymer_products_plant", "GROUNDSPRITE_NORMAL", 120),
	("furniture_factory", "furniture_factory", "GROUNDSPRITE_NORMAL", 130),
	("household_goods_factory", "appliance_factory", "GROUNDSPRITE_NORMAL", 136),
	("pharma_lab", "chemical_complex", "GROUNDSPRITE_NORMAL", 143),
]
# Tiles of the set's own art take IDs from here up, in their .pnml files.
OWN_TILES = 200
# FIRS's stand-ins in layouts: "clear" is a water check tile, and 24 is the default oil rig tile, which builds the
# neutral station ships load at.
SPECIAL_TILES = {"spritelayout_null_water": "clear", "spritelayout_null_station": "24"}

# FIRS's base set sprite names, as its Sprite class maps them.
SPRITE_NAMES = {"GROUNDTILE_MUD_TRACKS": 2022, "GROUNDTILE_SLABS": 1420}
# Fence sprites and bounding boxes per tile edge, as FIRS draws them. The temp register says whether the edge shows one.
FENCES = {
	"ne": (1302, 0, (0, 0), (1, 16)),
	"nw": (1301, 1, (0, 0), (16, 1)),
	"se": (1301, 2, (0, 16), (16, 1)),
	"sw": (1302, 3, (16, 0), (1, 16)),
}
# FIRS's industry colour schemes this set uses, from its global_constants.py. Elton is its muted default, which the set's own
# art takes too. Colours repeat to weight them.
COLOUR_SCHEMES = {
	"elton": ["DARK_BLUE", "DARK_BLUE", "PALE_GREEN", "PALE_GREEN", "PINK", "PINK", "LIGHT_BLUE", "LIGHT_BLUE", "MAUVE", "PURPLE", "BROWN", "GREY"],
	"hendrix": ["DARK_BLUE", "PALE_GREEN", "PINK", "YELLOW", "RED", "LIGHT_BLUE", "GREEN", "DARK_GREEN", "BLUE", "MAUVE", "PURPLE", "BROWN", "GREY"],
	"haddaway": ["DARK_BLUE", "PALE_GREEN", "PINK", "RED", "LIGHT_BLUE", "DARK_GREEN", "BLUE", "MAUVE", "PURPLE", "BROWN", "GREY"],
	"whitney": ["DARK_BLUE", "PALE_GREEN", "PINK", "YELLOW", "LIGHT_BLUE", "BLUE", "MAUVE", "BROWN", "GREY"],
}
# Tree spots on a flat tile, from FIRS's slope aware trees for slope 0.
TREE_SPOTS = {
	4: [(2, 2), (2, 9), (9, 2), (9, 9)],
	9: [(0, 0), (0, 5), (0, 11), (5, 0), (5, 5), (5, 11), (11, 0), (11, 5), (11, 11)],
}


@dataclass
class Sprite:
	sprite_number: Any
	xoffset: int = 0
	yoffset: int = 0
	zoffset: int = 0
	xextent: int = 16
	yextent: int = 16
	zextent: int = 16
	always_draw: bool = False


@dataclass
class Spriteset:
	index: int
	sprites: list = field(default_factory=list)
	type: str = ""
	xoffset: int = 0
	yoffset: int = 0
	zoffset: int = 0
	xextent: int = 16
	yextent: int = 16
	zextent: int = 32
	always_draw: bool = False


@dataclass
class Trees:
	ground: int
	trees: list[int]
	tile: str


class Recorder:
	"""Stands in for FIRS's Industry classes and keeps what an industry file declares."""

	def __init__(self, **kwargs: Any) -> None:
		self.properties = kwargs
		self.tiles: dict[str, dict] = {}
		self.spritesets: list[Spriteset] = []
		self.spritelayouts: dict[str, dict] = {}
		self.layouts: list[list[tuple]] = []

	def enable_in_economy(self, *args: Any, **kwargs: Any) -> None:
		pass

	def add_tile(self, id: str, **kwargs: Any) -> None:
		self.tiles[id] = kwargs

	def add_sprite(self, sprite_number: Any, **kwargs: Any) -> Sprite:
		kwargs.pop("sprite_number_snow", None)
		return Sprite(sprite_number, **kwargs)

	def add_smoke_sprite(self, **kwargs: Any) -> None:
		return None

	def add_spriteset(self, **kwargs: Any) -> Spriteset:
		for unused in ("animation_rate", "custom_sprite_selector", "num_sprites_to_autofill"):
			kwargs.pop(unused, None)
		spriteset = Spriteset(len(self.spritesets), **kwargs)
		self.spritesets.append(spriteset)
		return spriteset

	def add_spritelayout(self, id: str, **kwargs: Any) -> None:
		self.spritelayouts[id] = kwargs

	def add_magic_spritelayout(self, type: str, base_id: str, tile: str, config: dict, **kwargs: Any) -> None:
		assert type == "slope_aware_trees", type
		self.spritelayouts[base_id] = {"trees": Trees(config["ground_sprite"], config["trees_default"], tile), "tile": tile}

	def add_industry_layout(self, id: str, layout: list[tuple], **kwargs: Any) -> None:
		self.layouts.append(layout)

	def add_industry_outpost_layout(self, *args: Any, **kwargs: Any) -> None:
		pass

	def add_multi_tile_object(self, **kwargs: Any) -> None:
		pass


def load(firs_id: str) -> Recorder:
	"""Runs one FIRS industry file against the recorder, with FIRS's industry module swapped out."""
	module = types.ModuleType("industry.industry")
	for name in ("IndustrySecondary", "IndustryTertiary", "IndustryPrimaryExtractive", "IndustryPrimaryOrganic", "IndustryPrimaryNoSupplies"):
		setattr(module, name, Recorder)
	module.TileLocationChecks = lambda **kwargs: kwargs
	sys.modules["industry"] = types.ModuleType("industry")
	sys.modules["industry.industry"] = module
	source = httpx.get(f"{SOURCE_URL}/{firs_id}.py", timeout=30).raise_for_status().text
	scope: dict[str, Any] = {}
	exec(compile(source, f"{firs_id}.py", "exec"), scope)
	return scope["industry"]


def sprite_number(value: Any) -> str:
	"""A base set sprite as NML. Animated ones stay expressions of animation_frame, which is 0 on the set's unanimated tiles."""
	return str(SPRITE_NAMES.get(value, value))


class Writer:
	def __init__(self, our_id: str, firs_id: str, terrain: str, industry: Recorder, first_tile: int) -> None:
		self.our_id = our_id
		self.firs_id = firs_id
		self.terrain = terrain
		self.industry = industry
		self.first_tile = first_tile
		self.lines: list[str] = []
		self.used_spritesets: set[int] = set()

	def spriteset_name(self, spriteset: Spriteset) -> str:
		if spriteset.type:
			return spriteset.type if spriteset.type.startswith("calm_") else f"firs_ground_{spriteset.type}"
		self.used_spritesets.add(spriteset.index)
		return f"{self.our_id}_s{spriteset.index}"

	def sprite(self, item: Sprite | Spriteset) -> str:
		if isinstance(item, Spriteset):
			return self.spriteset_name(item)
		return sprite_number(item.sprite_number)

	def ground(self, layout: dict) -> str:
		if layout.get("terrain_aware_ground") or layout.get("ground_sprite") is None:
			return self.terrain
		return self.sprite(layout["ground_sprite"])

	def building(self, item: Sprite | Spriteset) -> list[str]:
		always = " always_draw: 1;" if item.always_draw else ""
		return [
			f"\tbuilding {{ sprite: {self.sprite(item)}; xoffset: {item.xoffset}; yoffset: {item.yoffset}; zoffset: {item.zoffset};"
			f" xextent: {item.xextent}; yextent: {item.yextent}; zextent: {item.zextent};{always}"
			" hide_sprite: construction_state < 3; recolour_mode: RECOLOUR_REMAP; palette: PALETTE_USE_DEFAULT; }",
		]

	def fence(self, edge: str) -> list[str]:
		sprite, register, (x, y), (xextent, yextent) = FENCES[edge]
		return [
			f"\tbuilding {{ sprite: {sprite}; hide_sprite: !LOAD_TEMP({register}); xoffset: {x}; yoffset: {y}; zoffset: 0;"
			f" xextent: {xextent}; yextent: {yextent}; zextent: 6; recolour_mode: RECOLOUR_REMAP; palette: PALETTE_USE_DEFAULT; }}",
		]

	def trees(self, trees: Trees) -> list[str]:
		lines = []
		for (x, y), tree in zip(TREE_SPOTS[len(trees.trees)], trees.trees):
			lines.append(f"\tbuilding {{ sprite: {tree}; xoffset: {x}; yoffset: {y}; xextent: 4; yextent: 4; zextent: 32; }}")
		return lines

	def spritelayout(self, name: str, layout: dict) -> list[str]:
		if "trees" in layout:
			return [f"spritelayout {name} {{", f"\tground {{ sprite: {layout['trees'].ground}; }}", *self.trees(layout["trees"]), "}"]
		lines = [f"spritelayout {name} {{", f"\tground {{ sprite: {self.ground(layout)}; }}"]
		overlay = layout.get("ground_overlay")
		if overlay is not None:
			lines.append(
				f"\tchildsprite {{ sprite: {self.sprite(overlay)}; recolour_mode: RECOLOUR_REMAP; palette: PALETTE_USE_DEFAULT; always_draw: 1; }}"
			)
		fences = layout.get("fences", [])
		for edge in ("ne", "nw"):
			if edge in fences:
				lines += self.fence(edge)
		for item in layout["building_sprites"]:
			lines += self.building(item)
		for edge in ("se", "sw"):
			if edge in fences:
				lines += self.fence(edge)
		return lines + ["}"]

	def tile_names(self, layouts: list[list[tuple]]) -> dict[str, str]:
		"""The names the set's tiles take, by FIRS's own name, for the sprite layouts @p layouts use."""
		used = [entry[-1] for layout in layouts for entry in layout]
		return {firs_name: f"{self.our_id}_{number}" for number, firs_name in enumerate(self.industry.spritelayouts, 1) if firs_name in used}

	def tiles(self, names: dict[str, str]) -> list[str]:
		lines: list[str] = []
		for number, (firs_name, name) in enumerate(names.items()):
			lines += self.spritelayout(name, self.industry.spritelayouts[firs_name])
			lines.append(f"INDUSTRY_TILE({name}, {self.first_tile + number}, {self.our_id.upper()}_ACCEPTS)")
		return lines

	def layouts(self, sites: list[Cells]) -> list[str]:
		"""The type's tile layouts, each cell the NML name of its tile, and the define listing them."""
		lines: list[str] = []
		for number, site in enumerate(sites, 1):
			lines.append(f"tilelayout {self.our_id}_layout_{number} {{")
			lines += [f"\t{x}, {y}: {tile};" for (x, y), tile in site.items()]
			lines.append("}")
		layout_names = ", ".join(f"{self.our_id}_layout_{number}" for number in range(1, len(sites) + 1))
		return lines + [f"#define {self.our_id.upper()}_LAYOUTS [{layout_names}]"]

	def firs_sites(self, names: dict[str, str]) -> list[Cells]:
		"""The sites FIRS lays out itself."""
		sites: list[Cells] = []
		for number, layout in enumerate(self.industry.layouts, 1):
			site: Cells = {}
			for entry in layout:
				x, y, firs_name = entry[0], entry[1], entry[-1]
				if firs_name in SPECIAL_TILES:
					site[x, y] = SPECIAL_TILES[firs_name]
				elif firs_name in names:
					site[x, y] = f"{names[firs_name]}_tile"
				else:
					raise ValueError(f"{self.firs_id} layout {number} names {firs_name}, which is neither a sprite layout nor a known stand-in")
			sites.append(site)
		return sites

	def bare_yard(self) -> dict:
		"""A yard's tile with no piece on it, fenced as the type's first tile is."""
		first = next(iter(self.industry.spritelayouts.values()))
		ground = Spriteset(0, type=YARD_GROUNDS[self.our_id])
		return {"ground_sprite": ground, "fences": first.get("fences", []), "building_sprites": []}

	def yard(self, size: int, yard: Yard) -> list[str]:
		"""One size of a site drawn off the grid: its sprite layouts and the switch that picks one by the tile's place in the site."""
		numbers = dict(enumerate(self.industry.spritelayouts.values(), 1))
		bare = self.bare_yard()
		lines: list[str] = []
		picks: dict[tuple[int, int], str] = {}
		for piece, x, y, dx, dy in yard.puts:
			for down, right, number in PIECES.get(self.our_id, {}).get(piece, ((0, 0, piece),)):
				at = (x + down, y + right)
				if at in picks or at not in yard.cells():
					raise SystemExit(f"{self.our_id} size {size}: {piece} at {at} is off the site or over another piece")
				base = numbers[int(number)]
				moved = [replace(item, xoffset=item.xoffset + dx, yoffset=item.yoffset + dy) for item in base["building_sprites"]]
				# A steel mill's hall has its own floor.
				floor = base.get("ground_sprite")
				own_floor = isinstance(floor, Spriteset) and not floor.type
				picks[at] = f"{self.our_id}_{size}_{at[0]}_{at[1]}"
				lines += self.spritelayout(picks[at], {**bare, "building_sprites": moved} | ({"ground_sprite": floor} if own_floor else {}))
		lines.append(f"switch (FEAT_INDUSTRYTILES, SELF, {self.our_id}_size_{size}, relative_pos) {{")
		lines += [f"\trelative_coord({x}, {y}): {name};" for (x, y), name in picks.items()]
		return lines + [f"\t{self.our_id}_bare;", "}"]

	def yards(self, sizes: tuple[Yard, ...]) -> list[str]:
		"""The code of a type drawn off the grid. One tile ID serves every site, and picks its picture by the site's size and the tile's place in it."""
		lines = self.spritelayout(f"{self.our_id}_bare", self.bare_yard())
		for size, yard in enumerate(sizes, 1):
			lines += self.yard(size, yard)
		lines.append(f"switch (FEAT_INDUSTRYTILES, PARENT, {self.our_id}_site, layout_num) {{")
		lines += [f"\t{size}: {self.our_id}_size_{size};" for size in range(1, len(sizes) + 1)]
		lines += [f"\t{self.our_id}_bare;", "}", f"INDUSTRY_TILE({self.our_id}_site, {self.first_tile}, {self.our_id.upper()}_ACCEPTS)"]
		return lines + self.layouts([{at: f"{self.our_id}_site_tile" for at in yard.cells()} for yard in sizes])

	def write(self) -> int:
		"""Writes the file and returns its tile count."""
		if self.our_id in YARDS:
			body = self.yards(YARDS[self.our_id])
			count = 1
		else:
			names = self.tile_names(self.industry.layouts)
			body = self.tiles(names)
			count = len(names)
			if self.our_id in ROWS:
				sites = [{at: f"{self.our_id}_{cell}_tile" for at, cell in cells_of(rows).items()} for rows in ROWS[self.our_id]]
			else:
				sites = self.firs_sites(names)
			body += self.layouts(sites)
		scheme = self.industry.properties["colour_scheme_name"].split("_")[-1]
		body.append(f"#define {self.our_id.upper()}_COLOURS colours_{scheme}")

		folder = f"calm/{CALM[self.our_id]}" if self.our_id in CALM else "firs"
		sheet = f"build/{folder}/industries/{self.firs_id}.png"
		spritesets = []
		for index in sorted(self.used_spritesets):
			x, y, w, h, xoffs, yoffs = self.industry.spritesets[index].sprites[0]
			spritesets.append(f"spriteset({self.our_id}_s{index}, \"{sheet}\") {{ [{x}, {y}, {w}, {h}, {xoffs}, {yoffs}, ANIM] }}")
		header = [f"// Generated by tools/firs_import.py from FIRS {self.firs_id} at {COMMIT[:7]}, rerun it instead of editing."]
		(OUT / f"{self.our_id}.pnml").write_text("\n".join(header + spritesets + body) + "\n")
		return count


def write_colour_schemes() -> None:
	"""One switch per scheme. It picks by town and industry type as FIRS does, so a town's industries of a type match."""
	lines = [f"// Generated by tools/firs_import.py from FIRS's colour schemes at {COMMIT[:7]}, rerun it instead of editing."]
	for name, colours in COLOUR_SCHEMES.items():
		lines.append(f"switch (FEAT_INDUSTRIES, PARENT, colours_{name}, offset, [(town_index + offset) % {len(colours)}]) {{")
		lines += [f"\t{number}: return COLOUR_{colour};" for number, colour in enumerate(colours)]
		lines.append("}")
	(OUT / "colours.pnml").write_text("\n".join(lines) + "\n")


def main() -> None:
	check_sites()
	OUT.mkdir(exist_ok=True)
	write_colour_schemes()
	limits = [first for *_, first in SOURCES[1:]] + [OWN_TILES]
	for (our_id, firs_id, terrain, first_tile), limit in zip(SOURCES, limits):
		industry = load(firs_id)
		tiles = Writer(our_id, firs_id, terrain, industry, first_tile).write()
		if first_tile + tiles > limit:
			raise SystemExit(f"{our_id} needs {tiles} tiles from ID {first_tile}, past the next block at {limit}")
		properties = {key: industry.properties.get(key) for key in ("map_colour", "prob_map_gen", "prob_in_game", "fund_cost_multiplier")}
		print(f"{our_id:24} {tiles:2} tiles  {properties}")


if __name__ == "__main__":
	main()
