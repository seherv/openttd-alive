# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The port toolbar's seven icons, through the airport icons' stages (docs/sets-ports.md Toolbar icons).

  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run port_icons.py draw <count> <work dir>
  INDSETS_WORK=<dir> uv run port_icons.py guide
  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run port_icons.py refine|restyle <count> <work dir> [...]
  INDSETS_WORK=<dir> uv run port_icons.py check <out dir> <restyle png> [<icon>=<restyle png> ...]
  uv run port_icons.py cut
  INDSETS_WORK=<dir> [OPENROUTER_KEY_FILE=<file>] uv run port_icons.py dredge guide|refine|restyle|check ...

The stages are airport_icons.py's, run with art/ports/icons/ as the folder. `guide` lays the tank farm and terminal
from port_icon_shapes.py's grid layouts, the other shapes there shrunk to 18 pixels, and the crane from a `draw` sheet.
The dredge button came later, so its candidates go through the stages on their own sheet in art/ports/icons/dredge/
and leave the six pieces' pictures alone. `dredge check <out dir> <png>` lines the candidates of <png> up with the six
finished icons and two stock controls. `check`, `cut` and `preview` take all seven.
"""
import os
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "ports")
sys.path.insert(0, str(HERE.parent / "airport"))
sys.path.insert(0, str(HERE.parent / "industrysets"))

import airport_icons as icons  # noqa: E402
from port_icon_shapes import DREDGE_LAYOUTS, LAYOUTS, SHAPES  # noqa: E402
import gemini_cut  # noqa: E402

PIECES = ("quay", "pier", "cranes", "silos", "tanks", "terminal")
ICONS = (*PIECES, "dredge")
PIECE_SLOTS: dict[str, tuple[int, int]] = dict(zip(PIECES, icons.SLOTS.values()))
DREDGE_FOLDER = icons.FOLDER / "dredge"
# The dredge candidates' places on their sheet, the top row of the pieces' grid.
DREDGE_SLOTS: dict[str, tuple[int, int]] = {"dredge_a": (1, 4), "dredge_b": (1, 30), "dredge_c": (1, 56)}
# The candidate blind readers picked and its picture in FOLDER (docs/sets-ports.md Toolbar icons).
DREDGE_PICK: tuple[str, str] = ("dredge_b", "dredge/restyle_a.png")
# Stock controls in the dredge lineup: the dock, which readers scored before, and the lower land icon guide (b) echoes.
CONTROLS: dict[str, str] = {"746": "stock_dock", "695": "stock_lower_land"}
# The `draw` sheet's icon to shrink into the guide for an icon port_icon_shapes.py does not draw: the sheet in FOLDER
# and its place.
SHEET_PICKS: dict[str, tuple[str, int]] = {"cranes": ("sheet_a.png", 2)}
# Each icon's pick in FOLDER, the mix blind readers read best (docs/sets-ports.md Toolbar icons). The tanks keep
# their Seedream redraw, since every Gemini restyle read the tanks as stacked discs or the terminal as a ship.
RESTYLES: dict[str, str] = {"quay": "restyle_a.png", "pier": "restyle_a.png", "cranes": "restyle_a.png",
	"silos": "restyle_e.png", "tanks": "redraw_f.png", "terminal": "redraw_f.png", "dredge": DREDGE_PICK[1]}

SHEET_PROMPT = """The picture shows toolbar icons from a 1990s isometric transport game, enlarged so each pixel is a \
square block. Draw six new toolbar icons for building a modern seaport in exactly that pixel art style and that same \
isometric view from above as the rail, road and depot icons: a one pixel near-black outline round the object's own \
silhouette, light from the upper left with three or four flat shades per surface. No frame, no sky and no scene \
behind: each icon is one object standing alone on the blue. Each object fills a square the way the depot and \
bulldozer icons do. Arrange them in a 3 by 2 grid on a flat pure blue (#0000FF) background, well apart. Every company \
coloured part is magenta (#FF00FF) in light and shade. Glass is teal. No text, letters or numbers. No ships.
1. Quay: a block of light concrete quay with a yellow line along its edge and black bollards, its tall dark wall with \
black rubber fenders dropping into a strip of blue-green sea water in front.
2. Pier: a narrow concrete pier deck on dark steel piles running out over blue-green sea water, yellow edge lines.
3. Cranes: a tall magenta container gantry crane with four legs and a long boom, over a stack of red, yellow and \
green shipping containers.
4. Silos: three tall round grey steel silos with dark rings and cone caps, a magenta covered conveyor sloping \
down from their tops.
5. Tanks: two squat round white oil tanks with a magenta pipe on posts.
6. Terminal: a low modern ferry hall with a big teal glass front and a flat light roof with a magenta band."""

REFINE_PROMPT = """The first picture is a sheet of six toolbar icons for building a modern seaport in a 1990s isometric \
transport game. Each icon is 20 by 20 game pixels and the sheet is enlarged so every game pixel is a 32 by 32 block. \
Redraw the sheet as crisp pixel art in the style of the icons in the second picture. Keep every icon exactly where it \
is and exactly as big, on the same block grid, every block one flat colour, a near-black outline one block wide round \
each icon and round each object inside it, and the same pure blue background. Each icon must read at a glance at 20 \
pixels by one bold shape, so keep shapes chunky and leave out small details: \
1 quay: a block of light concrete quay, a bold yellow line along its edge and a few black bollards, its tall dark \
concrete wall with black fenders dropping to a strip of blue-green water in front, \
2 pier: a narrow light concrete deck on dark steel piles standing in blue-green water, yellow edge lines, \
3 cranes: a tall magenta container gantry crane, its legs, portal and boom bold, over red, yellow and green \
containers, \
4 silos: three tall round grey steel silos with dark rings and cone caps and a magenta conveyor sloping down \
from their tops, 5 tanks: three wide squat white oil storage tanks, each with a flat light grey roof inside a \
bold dark rim, on a sand bund, a magenta pipe on dark posts, 6 terminal: a passenger ferry terminal, a glass hall \
with a teal front and a magenta roof band, a covered teal gangway from it to the side of a white ferry with a dark \
blue hull, a row of dark windows and a red funnel, moored on blue-green water. \
Light from the upper left with two or three flat shades a surface. Magenta is pure #FF00FF in light and shade. Water \
is blue-green, never pure blue. No text, letters or numbers, and no ships but the terminal's ferry."""

RESTYLE_PROMPT = """The first picture is a sheet of six toolbar icons for building a modern seaport, each 20 by 20 game \
pixels, enlarged so every game pixel is a 32 by 32 block. The second picture shows the real toolbar icons of the 1990s \
isometric transport game they must sit beside, enlarged the same way. Redraw the first sheet so each icon looks drawn \
by the same artist for that same toolbar. Keep every icon exactly where it is and exactly as big, on the same block \
grid, every block one colour, on the same pure blue background. A thick near-black outline one block wide runs round \
each icon and each object inside it. Use the reference's warm, earthy palette: warm mid greys for concrete, never \
brown, colours as strong as the reference, never cold blue grey and never washed out. Shade every surface in three \
hard flat steps, a bright top, a mid left face and a dark right face, with light from the upper left. Chunky blocky \
forms with real materials (concrete slabs, painted steel, glass, water). Large surfaces get only a few scattered darker \
or lighter blocks, not noise everywhere. Leave out tiny windows, stripes and specks. Keep each icon as dark as in the \
first picture, never brighter. Not cartoon, not glossy, not smooth gradients, not vector art. Keep what each icon \
shows so it reads at a glance: 1 a concrete quay block with a bold yellow edge line and black bollards, its dark wall \
with black fenders dropping to blue-green water, 2 a narrow concrete pier deck on dark piles over blue-green water, 3 \
a tall magenta gantry crane over coloured containers, 4 three tall round grey steel silos with dark rings and a magenta \
conveyor, 5 three wide squat white oil tanks with flat roofs in bold dark rims on a sand bund and a magenta pipe, 6 \
a glass ferry terminal with a teal front and a magenta roof band, a gangway to a moored white ferry with a red funnel. \
Water is \
blue-green, never pure blue. Parts drawn in magenta stay pure #FF00FF in light and shade. No text."""


DREDGE_REFINE_PROMPT = """The first picture is a sheet of three toolbar icon ideas for a dredging tool in a 1990s \
isometric transport game, along its top row. Each icon is 20 by 20 game pixels and the sheet is enlarged so every game \
pixel is a 32 by 32 block. Redraw the sheet as crisp pixel art in the style of the icons in the second picture. Keep \
every icon exactly where it is and exactly as big, on the same block grid, every block one flat colour, a near-black \
outline one block wide round each icon and round each object inside it, and the same pure blue background. Leave the \
bottom row empty blue. Each icon must read at a glance at 20 pixels by one bold shape, so keep shapes chunky: \
1 a small seagoing hopper dredger seen from above at the same isometric angle, a red hull, its long open hopper \
heaped with sandy brown sand, a white bridge with a magenta roof at the bow, a dark grey suction pipe sloping from her side down into the \
water to a dark drag head, on a patch of blue-green sea with a few light ripples, \
2 a cube of sea water cut open like a cake, light rippled blue-green water on top, deep teal water on its two sides \
and a band of sandy brown sea bed along their foot, a bold orange down arrow beside it like the lower land icon's, \
3 a block of sea water cut open to its sandy bottom, a small red hopper dredger floating on top, her dark suction \
pipe reaching down through the water to the sand. \
Light from the upper left with two or three flat shades a surface. Magenta is pure #FF00FF in light and shade. Water \
is blue-green, never pure blue. No text, letters or numbers."""

DREDGE_RESTYLE_PROMPT = """The first picture is a sheet of three toolbar icons for a dredging tool, along its top \
row, each 20 by 20 game pixels, enlarged so every game pixel is a 32 by 32 block. The second picture shows the real \
toolbar icons of the 1990s isometric transport game they must sit beside, enlarged the same way. Redraw the first \
sheet so each icon looks drawn by the same artist for that same toolbar. Keep every icon exactly where it is and \
exactly as big, on the same block grid, every block one colour, on the same pure blue background, the bottom row \
empty. A thick near-black outline one block wide runs round each icon and each object inside it. Use the reference's \
warm, earthy palette, colours as strong as the reference, never washed out. Shade every surface in three hard flat \
steps with light from the upper left. Chunky blocky forms with real materials (painted steel, sand, sea water). Keep \
each icon as dark as in the first picture, never brighter. Not cartoon, not glossy, not smooth gradients. Keep what \
each icon shows: 1 a hopper dredger with a red hull, sand heaped in her hopper, a white bridge with a magenta roof and a \
dark suction pipe sloping into blue-green water, 2 a cube of sea water cut open to a sandy sea bed with a bold orange \
down arrow beside it, 3 a small red dredger on a block of water cut open to its sandy bottom, her pipe reaching \
the sand. Water is blue-green, never pure blue. Parts drawn in magenta stay pure #FF00FF in light and shade. No text."""

def layout(name: str) -> np.ndarray:
	"""Icon @p name on the icon square: its grid layout, or its code-drawn shape or `draw` sheet pick shrunk and
	outlined."""
	if name in LAYOUTS:
		return LAYOUTS[name]()
	if name in SHAPES:
		picture = SHAPES[name]()
		ys, xs = np.nonzero(~icons.background(picture))
		picture = picture[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
	else:
		sheet, place = SHEET_PICKS[name]
		picture = icons.drawn_icon(icons.FOLDER / sheet, place)
	return icons.outlined(icons.shrunk(picture))


def use_pieces(names: tuple[str, ...]) -> None:
	"""Points the stages at the pieces' sheet in FOLDER, for @p names. The dredge reads at its pick's slot."""
	icons.ICONS = names
	icons.SLOTS = PIECE_SLOTS | {"dredge": DREDGE_SLOTS[DREDGE_PICK[0]]}
	icons.LAYOUTS = {name: (lambda name=name: layout(name)) for name in PIECES}
	icons.FOLDER = icons.ART / "icons"
	icons.REDRAW = icons.FOLDER / "redraw.png"
	icons.REFINE_PROMPT = REFINE_PROMPT
	icons.RESTYLE_PROMPT = RESTYLE_PROMPT


def use_dredge() -> None:
	"""Points the stages at the dredge candidates' sheet in DREDGE_FOLDER."""
	icons.ICONS = tuple(DREDGE_SLOTS)
	icons.SLOTS = DREDGE_SLOTS
	icons.LAYOUTS = DREDGE_LAYOUTS
	icons.FOLDER = DREDGE_FOLDER
	icons.REDRAW = DREDGE_FOLDER / "redraw.png"
	icons.REFINE_PROMPT = DREDGE_REFINE_PROMPT
	icons.RESTYLE_PROMPT = DREDGE_RESTYLE_PROMPT


def dredge_check(out: Path, picture: Path) -> None:
	"""The blind reading sheets for the dredge candidates of @p picture beside the six finished pieces and CONTROLS."""
	use_pieces(PIECES)
	pieces = dict(zip(PIECES, icons.read_back({name: icons.FOLDER / RESTYLES[name] for name in PIECES})))
	use_dredge()
	# Seeded as `cut` grains the dredge, so readers judge the pixels that ship.
	candidate_cells = icons.read_back({name: picture for name in icons.ICONS}, ICONS.index("dredge"))
	candidates = dict(zip(icons.ICONS, candidate_cells))
	controls = gemini_cut.opengfx_sprites(icons.work_folder(), CONTROLS)
	icons.lineup(pieces | candidates | controls, out)


icons.GLASS = icons.ICON_GLASS
icons.RESTYLES = RESTYLES
icons.SHEET_PROMPT = SHEET_PROMPT
use_pieces(ICONS)

if __name__ == "__main__":
	match sys.argv[1:]:
		case ["dredge", "check", out, picture]:
			dredge_check(Path(out), Path(picture))
		case ["dredge", "guide" | "refine" | "restyle" as stage, *rest]:
			use_dredge()
			sys.argv = [sys.argv[0], stage, *rest]
			icons.main()
		case ["dredge", *_]:
			raise SystemExit(__doc__)
		case ["check", out, base, *overrides]:
			# The dredge sits on its own sheet, so it takes its pick unless an override names another.
			pick = f"dredge={icons.FOLDER / DREDGE_PICK[1]}"
			icons.check(icons.picks(base, [pick, *overrides]), Path(out))
		case ["draw" | "guide" | "refine" | "restyle", *_]:
			use_pieces(PIECES)
			icons.main()
		case _:
			icons.main()
