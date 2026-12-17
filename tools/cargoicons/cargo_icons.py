# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow", "scipy"]
# ///
"""Draws the cargo icons: one object per cargo, drawn by Gemini from guides (docs/ui/cargo-icons.md).

  OPENROUTER_KEY_FILE=<file> uv run tools/cargoicons/cargo_icons.py draw <work dir> <cargo> <cargo> <cargo> <cargo>
  uv run tools/cargoicons/cargo_icons.py pick <sheet> <cargo or -> <cargo or -> <cargo or -> <cargo or ->
  uv run tools/cargoicons/cargo_icons.py cut
  uv run tools/cargoicons/cargo_icons.py check <png> <seed>

`draw` has Gemini draw four cargos from their sketches, to <work dir>/<cargos>_<n>.png. `pick` cuts a sheet into its
icons and keeps each as art/cargo_icons/drawn/<cargo>.png. Name the cargos left to right and top to bottom, with - for an
icon to drop. `cut` shrinks each kept icon to every size of SIZES, art/cargo_icons/<size>/<cargo>.png, and lays the
sheets the industry set is built from, industryset/gfx/cargo_icons_<size>.png and cargo_icons.png in the game's own 256
colours. `check` lays the 18 pixel icons out shuffled and numbered, as a row of text shows them on the user's screen, for
a blind read. Costs log to <work dir>/gemini_ledger.jsonl.
"""
import random
import sys
from collections.abc import Callable
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/roadset"))
sys.path.insert(0, str(ROOT / "tools/industrysets"))

import gemini_cut
from junction_sprites import PALETTE_SOURCE, ogfx_sprites

FOLDER = ROOT / "art/cargo_icons"
SIZE = 18
GRID = 48
BLOCK = 28
BLUE = (0, 0, 255)
INK = (16, 16, 16)
CREAM = (240, 232, 208)
FAT = (244, 212, 200)
WOODEN, WOODEN_DARK = (176, 120, 64), (124, 80, 40)
# Where a group's four icons sit on the guide's grid.
SPOTS = ((3, 3), (25, 3), (3, 25), (25, 25))
# 9 fits a line of text at 100% interface scale and 18 a line at 175%. 36 is the recipe strip's size at 175%.
SIZES = (9, 18, 36)
# Picture pixels read for each icon pixel each way.
SAMPLES = 12
# Picture pixels a loose part needs to count as drawn.
SPECK = 150
# How far a pixel leans to the parts that differ from what is round it, so a rib or a stripe is not averaged away.
DETAIL = 1.0
# The least share of a thin part's pixel that must be lit for it to take that colour.
THIN_SHARE = 0.3
WINDOW_FACE = (204, 128, 96)

SET_GFX = ROOT / "industryset/gfx"
# The cargo of each slot of industryset/src/cargos.pnml. No icon stands in slot 10, the valuables the set leaves out.
SLOTS = (
	"passengers", "coal", "mail", "oil", "livestock", "household goods", "grain", "wood", "iron ore", "steel", None, "soybeans", "bugos",
	"milk", "eggs", "wool", "cotton", "vegetables", "fish", "bread", "dairy", "meat", "fuel", "chemicals", "sand", "glass", "textiles",
	"plastics", "rubber", "clothes", "furniture", "medicine", "slop",
)
# The game palette without the clear colour, the company colours (198-205) and the moving colours from 215 up.
STILL_COLOURS = [*range(1, 198), *range(206, 215)]

type Colour = tuple[int, int, int]
type Sketch = Callable[[ImageDraw.ImageDraw], None]


def ball(draw: ImageDraw.ImageDraw, x: int, y: int, size: int, fill: Colour) -> None:
	draw.ellipse((x, y, x + size - 1, y + size - 1), fill=fill)


def bread(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((1, 4, 18, 16), fill=(208, 140, 60))
	draw.ellipse((2, 4, 17, 12), fill=(232, 172, 88))
	for x in (5, 9, 13):
		draw.line((x, 10, x + 2, 5), fill=(252, 224, 160), width=1)


def dairy(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(1, 10), (13, 2), (18, 8)], fill=(252, 224, 120))
	draw.polygon([(1, 10), (18, 8), (18, 16), (1, 18)], fill=(244, 188, 48))
	for x, y, size in ((4, 12, 3), (10, 13, 2), (14, 10, 3)):
		ball(draw, x, y, size, (196, 136, 24))


def meat(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((1, 3, 18, 16), fill=FAT)
	draw.ellipse((3, 5, 16, 14), fill=(200, 52, 48))
	draw.line((6, 12, 13, 6), fill=FAT, width=2)


def vegetables(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(8, 7), (13, 12), (2, 18)], fill=(240, 128, 32))
	draw.ellipse((9, 1, 14, 8), fill=(76, 152, 48))
	draw.ellipse((12, 5, 18, 10), fill=(104, 176, 64))


def milk(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((6, 1, 13, 3), fill=(220, 224, 232))
	draw.rectangle((7, 4, 12, 6), fill=(168, 176, 192))
	draw.polygon([(7, 6), (12, 6), (16, 10), (16, 18), (3, 18), (3, 10)], fill=(192, 200, 212))
	draw.rectangle((5, 9, 7, 17), fill=(240, 244, 248))
	draw.rectangle((14, 10, 16, 18), fill=(132, 140, 160))


def fuel(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((3, 5, 16, 18), fill=(204, 44, 36))
	draw.polygon([(12, 5), (15, 1), (18, 4), (16, 8)], fill=(232, 188, 60))
	draw.rectangle((4, 2, 10, 3), fill=(204, 44, 36))
	draw.rectangle((4, 2, 5, 5), fill=(204, 44, 36))
	draw.line((6, 8, 13, 16), fill=(148, 24, 24), width=2)
	draw.line((13, 8, 6, 16), fill=(148, 24, 24), width=2)


def oil(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((3, 3, 16, 16), fill=(56, 64, 80))
	draw.ellipse((3, 13, 16, 18), fill=(56, 64, 80))
	draw.ellipse((3, 1, 16, 6), fill=(104, 116, 136))
	draw.line((3, 9, 16, 9), fill=(20, 24, 32))
	draw.line((3, 13, 16, 13), fill=(20, 24, 32))
	draw.rectangle((5, 6, 6, 16), fill=(104, 116, 136))


def glass(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(2, 5), (17, 1), (17, 14), (2, 18)], fill=(148, 200, 224))
	draw.line((5, 14, 12, 5), fill=(236, 248, 252), width=2)
	draw.line((11, 13, 15, 7), fill=(236, 248, 252))


def wood(draw: ImageDraw.ImageDraw) -> None:
	for x, y in ((4, 4), (1, 11), (8, 12)):
		draw.line((x + 3, y + 3, x + 9, y - 2), fill=WOODEN_DARK, width=7)
		ball(draw, x, y, 7, (236, 196, 132))
		ball(draw, x + 2, y + 2, 3, (188, 132, 72))


def steel(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(1, 8), (9, 1), (18, 1), (11, 8)], fill=(188, 200, 216))
	draw.polygon([(7, 11), (14, 5), (14, 11), (7, 16)], fill=(92, 104, 128))
	draw.polygon([(11, 15), (18, 8), (18, 11), (11, 18)], fill=(116, 128, 148))
	for box in ((1, 8, 11, 10), (5, 10, 7, 16), (1, 16, 11, 18)):
		draw.rectangle(box, fill=(156, 168, 188))


def textiles(draw: ImageDraw.ImageDraw) -> None:
	for x, y, fill, dark in ((4, 1, (204, 52, 60), (140, 28, 40)), (1, 7, (56, 120, 196), (32, 76, 140)), (4, 13, (236, 184, 56), (180, 124, 24))):
		draw.rectangle((x, y, x + 13, y + 5), fill=fill)
		ball(draw, x + 10, y, 6, dark)
		ball(draw, x + 12, y + 2, 2, CREAM)


def furniture(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((4, 1, 14, 3), fill=WOODEN)
	draw.rectangle((4, 1, 5, 18), fill=WOODEN)
	draw.rectangle((13, 1, 14, 11), fill=WOODEN)
	draw.rectangle((6, 5, 12, 6), fill=WOODEN)
	draw.polygon([(4, 9), (14, 9), (17, 12), (6, 12)], fill=(204, 56, 48))
	draw.rectangle((6, 13, 17, 14), fill=WOODEN_DARK)
	draw.rectangle((6, 13, 7, 18), fill=WOODEN_DARK)
	draw.rectangle((16, 13, 17, 18), fill=WOODEN_DARK)


def grain(draw: ImageDraw.ImageDraw) -> None:
	for x in (3, 10, 16):
		draw.line((10, 14, x, 8), fill=(196, 140, 40), width=2)
	for x, y in ((3, 2), (16, 2), (10, 1)):
		draw.ellipse((x - 2, y, x + 2, y + 9), fill=(240, 188, 64))
	draw.polygon([(8, 12), (12, 12), (14, 18), (6, 18)], fill=(220, 164, 52))
	draw.rectangle((7, 12, 13, 14), fill=(176, 48, 40))


def soybeans(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(1, 14), (5, 7), (13, 2), (18, 1), (17, 7), (11, 14), (4, 18)], fill=(92, 156, 52))
	for x, y in ((3, 11), (7, 7), (12, 3)):
		ball(draw, x, y, 6, (240, 216, 136))


def cotton(draw: ImageDraw.ImageDraw) -> None:
	draw.line((10, 12, 10, 18), fill=(112, 84, 44), width=2)
	draw.polygon([(3, 9), (17, 9), (13, 15), (7, 15)], fill=(136, 92, 48))
	for x, y in ((6, 1), (1, 5), (11, 5), (6, 7)):
		ball(draw, x, y, 8, (248, 248, 244))


def wool(draw: ImageDraw.ImageDraw) -> None:
	ball(draw, 1, 1, 18, (244, 236, 216))
	for step in (0, 5, 10):
		draw.line((step, 1, step + 9, 18), fill=(164, 140, 100))
	draw.polygon([(1, 13), (13, 1), (18, 6), (7, 18)], fill=(244, 236, 216))
	for step in (0, 4):
		draw.line((1 + step, 13 + step, 13 + step, 1 + step), fill=(164, 140, 100))


def livestock(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((1, 4, 18, 9), fill=(60, 48, 44))
	draw.polygon([(5, 3), (14, 3), (15, 11), (13, 16), (6, 16), (4, 11)], fill=(60, 48, 44))
	draw.polygon([(9, 3), (10, 3), (12, 12), (7, 12)], fill=(244, 240, 232))
	draw.ellipse((5, 11, 14, 18), fill=(240, 172, 164))
	draw.rectangle((3, 1, 4, 4), fill=CREAM)
	draw.rectangle((15, 1, 16, 4), fill=CREAM)


def bugos(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((1, 8, 14, 15), fill=(196, 132, 48))
	draw.ellipse((11, 6, 18, 13), fill=(232, 176, 80))
	ball(draw, 15, 8, 2, INK)
	draw.line((3, 18, 4, 5, 10, 12), fill=(152, 92, 32), width=3)
	draw.line((11, 14, 10, 18), fill=(152, 92, 32), width=2)
	draw.line((15, 13, 16, 18), fill=(152, 92, 32), width=2)
	draw.line((15, 6, 12, 1), fill=(152, 92, 32), width=2)


def fish(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(13, 9), (18, 4), (18, 15)], fill=(72, 120, 148))
	draw.ellipse((1, 4, 15, 15), fill=(108, 164, 188))
	draw.ellipse((2, 9, 13, 15), fill=(216, 228, 228))
	draw.rectangle((4, 7, 5, 8), fill=INK)


def eggs(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((7, 1, 18, 14), fill=(244, 240, 228))
	draw.ellipse((1, 5, 12, 18), fill=(216, 148, 100))


def mine_cart(draw: ImageDraw.ImageDraw, load: Colour, glint: Colour) -> None:
	draw.polygon([(2, 8), (5, 3), (9, 1), (14, 3), (17, 8)], fill=load)
	for x, y in ((5, 4), (9, 2), (12, 5)):
		draw.polygon([(x, y), (x + 3, y), (x + 1, y + 3)], fill=glint)
	draw.rectangle((1, 8, 18, 9), fill=(150, 160, 172))
	draw.polygon([(2, 10), (17, 10), (15, 15), (4, 15)], fill=(104, 114, 128))
	for x in (4, 11):
		ball(draw, x, 14, 5, (60, 64, 72))


def coal(draw: ImageDraw.ImageDraw) -> None:
	mine_cart(draw, (44, 46, 54), (150, 158, 174))


def iron_ore(draw: ImageDraw.ImageDraw) -> None:
	mine_cart(draw, (168, 76, 46), (232, 148, 104))


def sand(draw: ImageDraw.ImageDraw) -> None:
	draw.line((15, 1, 11, 10), fill=WOODEN_DARK, width=2)
	draw.polygon([(1, 18), (6, 9), (9, 7), (13, 10), (18, 18)], fill=(236, 200, 112))
	draw.polygon([(10, 8), (13, 10), (18, 18), (12, 18)], fill=(200, 156, 76))


def slop(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(2, 7), (17, 7), (14, 18), (5, 18)], fill=(148, 160, 172))
	draw.ellipse((2, 2, 17, 10), fill=(132, 136, 48))
	ball(draw, 5, 2, 4, (208, 88, 48))
	ball(draw, 11, 3, 4, (220, 188, 88))


def chemicals(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(8, 2), (11, 2), (11, 7), (18, 17), (17, 18), (2, 18), (1, 17), (8, 7)], fill=(212, 232, 228))
	draw.polygon([(6, 11), (13, 11), (17, 17), (2, 17)], fill=(84, 204, 72))
	draw.rectangle((7, 1, 12, 2), fill=(236, 244, 244))


def plastics(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((8, 1, 12, 3), fill=(232, 72, 48))
	draw.polygon([(8, 4), (12, 4), (14, 8), (14, 18), (6, 18), (6, 8)], fill=(120, 212, 160))
	for y in (9, 16):
		draw.line((6, y, 14, y), fill=(60, 148, 104))
	draw.rectangle((6, 11, 14, 14), fill=(248, 244, 232))
	draw.rectangle((7, 6, 8, 17), fill=(220, 252, 232))


def rubber(draw: ImageDraw.ImageDraw) -> None:
	ball(draw, 1, 1, 18, (60, 62, 68))
	ball(draw, 6, 6, 8, (120, 124, 132))
	draw.ellipse((7, 7, 12, 12), fill=(0, 0, 0, 0))


def medicine(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((6, 2, 13, 5), outline=(132, 140, 152))
	draw.rectangle((1, 5, 18, 17), fill=(244, 246, 244))
	draw.rectangle((8, 7, 11, 16), fill=(40, 160, 84))
	draw.rectangle((5, 10, 14, 13), fill=(40, 160, 84))


def passengers(draw: ImageDraw.ImageDraw) -> None:
	draw.ellipse((1, 11, 18, 26), fill=(52, 112, 172))
	draw.polygon([(7, 11), (12, 11), (10, 17)], fill=CREAM)
	ball(draw, 5, 2, 10, (232, 180, 140))
	draw.chord((4, 1, 15, 11), 180, 360, fill=(112, 68, 36))


def mail(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((1, 4, 18, 16), fill=(228, 212, 176))
	draw.polygon([(1, 4), (18, 4), (10, 12), (9, 12)], fill=(252, 248, 236))
	draw.line((1, 4, 9, 12, 10, 12, 18, 4), fill=(120, 96, 64))
	ball(draw, 8, 10, 4, (208, 44, 40))


def household_goods(draw: ImageDraw.ImageDraw) -> None:
	draw.rectangle((1, 8, 18, 10), fill=(60, 64, 72))
	draw.rectangle((3, 6, 16, 17), fill=(212, 68, 52))
	draw.ellipse((3, 3, 16, 9), fill=(236, 124, 100))
	draw.rectangle((8, 1, 11, 3), fill=(60, 64, 72))


def clothes(draw: ImageDraw.ImageDraw) -> None:
	draw.polygon([(6, 2), (13, 2), (18, 6), (16, 10), (14, 8), (14, 18), (5, 18), (5, 8), (3, 10), (1, 6)], fill=(44, 156, 148))
	draw.chord((7, 0, 12, 5), 0, 180, fill=(24, 96, 96))


# Each cargo's object, as the guide's sketch and as the words that go with it.
CARGOS: dict[str, tuple[Sketch, str]] = {
	"bread": (bread, "a fat golden loaf of bread with three slashes"),
	"dairy": (dairy, "a wedge of yellow cheese with holes"),
	"meat": (meat, "a thick raw beef steak, red meat with a wide rim of pale pink-white fat and streaks of fat through it, no bone sticking out"),
	"vegetables": (vegetables, "an orange carrot with bushy green leaves"),
	"milk": (milk, "a steel milk churn with a lid"),
	"fuel": (fuel, "a red jerry can with a yellow spout and an X pressed into its side"),
	"oil": (oil, "one dark blue-black oil drum with two ribs"),
	"glass": (glass, "a tilted pane of pale blue glass with white glints"),
	"wood": (wood, "a stack of three thick logs lying side by side, their pale ringed cut ends at the lower left and their dark barked lengths running back to the upper right"),
	"steel": (steel, "one thick steel I-beam, its I shaped end facing us at the lower left and its length running back to the upper right"),
	"textiles": (textiles, "three rolls of cloth, red, blue and yellow"),
	"furniture": (furniture, "a light oak chair with a plump red seat cushion, thick legs"),
	"grain": (grain, "three big fat ears of golden wheat fanning out with clear gaps between them, their stalks tied with a red band"),
	"soybeans": (soybeans, "a fuzzy green soybean pod split open along its length, three big round pale yellow beans sitting in it"),
	"cotton": (cotton, "a ripe cotton boll, four puffs of white cotton bursting out of a brown husk on a short stem"),
	"wool": (wool, "a perfectly round ball of cream white wool yarn wound from only a few very thick strands, each as wide as a rope, with dark gaps between them, no loose ends sticking out of the circle"),
	"livestock": (livestock, "a cow's head seen from the front, dark brown with a white blaze, a pink muzzle, ears out to the sides and short horns"),
	"bugos": (bugos, "a plump golden brown cricket seen from the side facing right, its body a few bold shapes, one very thick bent hind leg, two stubby front legs, a big round black eye and two short thick feelers, no thin lines anywhere"),
	"fish": (fish, "a plump silver-blue fish seen from the side facing left, with a pale belly"),
	"eggs": (eggs, "two big eggs, a brown one in front of a white one"),
	"coal": (coal, "a steel mine cart on two wheels seen from the side, heaped high with sharp angular chunks of shiny black coal"),
	"iron ore": (iron_ore, "a steel mine cart on two wheels seen from the side, heaped high with sharp angular chunks of rust red iron ore"),
	"sand": (sand, "a heap of yellow sand with a wooden shovel handle stuck in it"),
	"slop": (slop, "a steel bucket brimful of olive green kitchen slops with a few orange and yellow peels on top"),
	"chemicals": (chemicals, "a conical glass laboratory flask half full of bright green liquid"),
	"plastics": (plastics, "a tall slim green see-through plastic water bottle with ribs, a red screw cap, a white label and a bright glint down its side"),
	"rubber": (rubber, "one black rubber tyre standing up facing us, chunky tread round its edge, see-through in the middle"),
	"medicine": (medicine, "a white first aid case with a grey carrying handle and a big green cross"),
	"passengers": (passengers, "a traveller from the chest up facing us, brown hair, a simple light face with two dark eyes and a smile, blue coat with a pale collar"),
	"mail": (mail, "a closed cream envelope seen from the back, its big pale triangular flap standing out with strong dark fold lines, a small red wax seal at the flap's tip"),
	"household goods": (household_goods, "a red enamel cooking pot with its lid on and black handles"),
	"clothes": (clothes, "a teal green T-shirt laid flat"),
}
# The finished icons that show Gemini the set's style.
STYLE = ("milk", "fuel", "oil", "glass")

PROMPT = """The first picture is a rough sketch of a sheet of four small cargo icons for a transport game, on pure blue. The second \
picture is a finished sheet of four other icons of the same set. Draw the first sheet as finished pixel art in exactly the style of \
the second, by the same artist: the same fine block size (about 40 blocks across each icon), the same thin near-black outline right \
round each object, the same light from the upper left, strong colours and gritty real materials with clear highlights and shadows. \
The sketch only sets each object's place, size, pose and colours. Draw the object better than the sketch does.
Each icon is ONE chunky object that fills its square. Keep every icon where it is and as big as it is, with pure blue (#0000FF) \
all round it and nothing touching the sheet's edge. No text, letters or numbers, no shadow on the ground, no glow.
It must be told at a glance when it is shrunk to 20 by 20 pixels, so give it few big shapes with strong contrast between them.
Top left: {0}.
Top right: {1}.
Bottom left: {2}.
Bottom right: {3}."""


def sketched(sketch: Sketch) -> Image.Image:
	"""A guide icon with its outline."""
	icon = Image.new("RGBA", (SIZE, SIZE))
	sketch(ImageDraw.Draw(icon))
	pixels = np.array(icon)
	drawn = pixels[..., 3] > 0
	pixels[gemini_cut.grow(drawn, 1) & ~drawn] = (*INK, 255)
	return Image.fromarray(pixels)


def sheet_of(icons: list[Image.Image]) -> Image.Image:
	"""Four icons on blue, each scaled to fill its place on the block grid."""
	canvas = Image.new("RGB", (GRID * BLOCK, GRID * BLOCK), BLUE)
	for icon, (x, y) in zip(icons, SPOTS):
		scale = SIZE * BLOCK / max(icon.size)
		big = icon.resize((round(icon.width * scale), round(icon.height * scale)), Image.Resampling.NEAREST)
		room_x, room_y = SIZE * BLOCK - big.width, SIZE * BLOCK - big.height
		canvas.paste(big, (x * BLOCK + room_x // 2, y * BLOCK + room_y // 2), big)
	return canvas


def file_name(cargo: str) -> str:
	return f"{cargo.replace(' ', '_')}.png"


def draw(work: Path, cargos: list[str]) -> None:
	import gemini_api

	prompt = PROMPT.format(*(CARGOS[cargo][1] for cargo in cargos))
	guide = sheet_of([sketched(CARGOS[cargo][0]) for cargo in cargos])
	style = sheet_of([Image.open(FOLDER / "drawn" / file_name(cargo)) for cargo in STYLE])
	name = "-".join(cargo.replace(" ", "_") for cargo in cargos)
	number = 1 + sum(1 for _ in work.glob(f"{name}_*.png"))
	try:
		gemini_api.redraw(prompt, [guide, style], work / f"{name}_{number}.png", work / "gemini_ledger.jsonl", "1:1")
	except gemini_api.NoPicture as error:
		print(error)


def pick(sheet: Path, cargos: list[str]) -> None:
	folder = FOLDER / "drawn"
	folder.mkdir(parents=True, exist_ok=True)
	for cargo, icon in zip(cargos, drawn_icons(sheet)):
		if cargo != "-":
			icon.save(folder / file_name(cargo))


def colours() -> np.ndarray:
	return np.array(Image.open(PALETTE_SOURCE).getpalette()[:768]).reshape(-1, 3)


def stock(number: int, sprites: dict) -> Image.Image:
	"""A base set sprite as RGBA, clear where its palette slot is 0."""
	cell = np.array(sprites[number][0])
	alpha = np.where(cell > 0, 255, 0).astype(np.uint8)
	return Image.fromarray(np.dstack([colours()[cell].astype(np.uint8), alpha]))


def drawn_icons(picture: Path) -> list[Image.Image]:
	"""A sheet's four icons as RGBA, each cropped to what is drawn, the blue clear and its glow on the outline taken out."""
	rgb = np.array(Image.open(picture).convert("RGB")).astype(int)
	over_blue = rgb[..., 2] - rgb[..., :2].max(axis=-1)
	background = over_blue > 110
	glow = gemini_cut.grow(background, 4) & (over_blue > 30) & ~background
	rgb[glow] = INK
	pieces, count = ndimage.label(~background)
	sizes = np.bincount(pieces.ravel(), minlength=count + 1)
	half_y, half_x = (side / 2 for side in background.shape)
	# A part that crosses into the next quarter stays with the icon its middle lies in.
	quarter_of_piece = np.full(count + 1, -1)
	for piece, (y, x) in enumerate(ndimage.center_of_mass(~background, pieces, range(1, count + 1)), start=1):
		if sizes[piece] >= SPECK:
			quarter_of_piece[piece] = 2 * (y > half_y) + (x > half_x)
	icons = []
	for quarter in range(4):
		mask = quarter_of_piece[pieces] == quarter
		rows, columns = np.flatnonzero(mask.any(axis=1)), np.flatnonzero(mask.any(axis=0))
		pixels = np.dstack([rgb, np.where(mask, 255, 0)]).astype(np.uint8)
		icons.append(Image.fromarray(pixels[rows[0]:rows[-1] + 1, columns[0]:columns[-1] + 1]))
	return icons


def shrink(icon: Image.Image, size: int) -> np.ndarray:
	"""An icon at `size` pixels as RGBA, in a one pixel outline. Each pixel weighs its part of the picture by how far it
	differs from its surroundings (Weber et al. 2016, detail-preserving downscaling), so thin details survive."""
	scale = size / max(icon.size)
	width, height = (max(1, round(side * scale)) for side in icon.size)
	fine = np.array(icon.resize((width * SAMPLES, height * SAMPLES), Image.Resampling.NEAREST)).astype(float)
	cells = fine.reshape(height, SAMPLES, width, SAMPLES, 4).transpose(0, 2, 1, 3, 4).reshape(height, width, -1, 4)
	covered = cells[..., 3] > 0
	share = covered.mean(axis=-1)
	total = np.maximum(covered.sum(axis=-1), 1)[..., None]
	average = (cells[..., :3] * covered[..., None]).sum(axis=2) / total

	padded = np.pad(np.dstack([average * share[..., None], share]), ((1, 1), (1, 1), (0, 0)))
	kernel = {0: 2, 1: 1, -1: 1}
	blurred = sum(
		np.roll(padded, (y, x), (0, 1)) * kernel[y] * kernel[x] for y in kernel for x in kernel
	)[1:-1, 1:-1]
	around = blurred[..., :3] / np.maximum(blurred[..., 3:], 1e-6)

	weight = (np.linalg.norm(cells[..., :3] - around[:, :, None], axis=-1) ** DETAIL + 1e-3) * covered
	colour = (cells[..., :3] * weight[..., None]).sum(axis=2) / np.maximum(weight.sum(axis=-1), 1e-6)[..., None]

	drawn = share >= 0.5
	edge = drawn & gemini_cut.grow(~np.pad(drawn, 1), 1)[1:-1, 1:-1]
	# A part too thin to hold anything between its outlines keeps its own colour, or it would turn solid black.
	lit = covered & (cells[..., :3].max(axis=-1) > 70)
	thin = edge & ~gemini_cut.grow(drawn & ~edge, 1) & (lit.mean(axis=-1) > THIN_SHARE)
	lit_colour = (cells[..., :3] * lit[..., None]).sum(axis=2) / np.maximum(lit.sum(axis=-1), 1)[..., None]
	colour[edge] = INK
	colour[thin] = lit_colour[thin]
	cell = np.zeros((size, size, 4), np.uint8)
	top, left = (size - height) // 2, (size - width) // 2
	cell[top:top + height, left:left + width] = np.dstack([colour.round(), np.where(drawn, 255, 0)])
	cell[cell[..., 3] == 0] = 0
	return cell


def in_game_colours(sheet: Image.Image) -> Image.Image:
	"""A sheet in the nearest colours of the game palette, for a game that cannot show the full ones."""
	pixels = np.array(sheet).astype(int)
	distance = ((pixels[..., None, :3] - colours()[STILL_COLOURS]) ** 2).sum(axis=-1)
	numbers = np.where(pixels[..., 3] > 0, np.array(STILL_COLOURS)[distance.argmin(axis=-1)], 0).astype(np.uint8)
	image = Image.fromarray(numbers)
	image.putpalette(colours().astype(np.uint8).tobytes())
	return image


def cut() -> None:
	for size in SIZES:
		folder = FOLDER / str(size)
		folder.mkdir(parents=True, exist_ok=True)
		for cargo in CARGOS:
			Image.fromarray(shrink(Image.open(FOLDER / "drawn" / file_name(cargo)), size)).save(folder / file_name(cargo))
		sheet = Image.new("RGBA", (len(SLOTS) * size, size))
		for slot, cargo in enumerate(SLOTS):
			if cargo is not None:
				sheet.paste(Image.open(folder / file_name(cargo)), (slot * size, 0))
		sheet.save(SET_GFX / f"cargo_icons_{size}.png")
		if size == SIZE:
			in_game_colours(sheet).save(SET_GFX / "cargo_icons.png")


def check(path: Path, seed: int) -> None:
	"""The icons shuffled with two stock toolbar ones, numbered, at 18 pixels."""
	sprites = ogfx_sprites()
	pictures = {"stock dynamite": stock(703, sprites), "stock trees": stock(742, sprites)}
	for cargo in CARGOS:
		pictures[cargo] = Image.open(FOLDER / str(SIZE) / file_name(cargo))
	names = list(pictures)
	random.Random(seed).shuffle(names)
	font = ImageFont.load_default(14)
	columns = 17
	sheet = Image.new("RGB", (columns * 44, -(-len(names) // columns) * 56), WINDOW_FACE)
	pen = ImageDraw.Draw(sheet)
	for n, name in enumerate(names):
		x, y = n % columns * 44, n // columns * 56
		pen.text((x + 14, y + 2), str(n + 1), fill=INK, font=font)
		sheet.paste(pictures[name], (x + 12, y + 24), pictures[name])
	sheet.save(path)
	print(names)


if __name__ == "__main__":
	match sys.argv[1:]:
		case ["draw", work, *cargos] if len(cargos) == len(SPOTS) and set(cargos) <= set(CARGOS):
			draw(Path(work), cargos)
		case ["pick", picture, *cargos] if len(cargos) == len(SPOTS) and set(cargos) <= {*CARGOS, "-"}:
			pick(Path(picture), cargos)
		case ["cut"]:
			cut()
		case ["check", out, seed] if seed.isdigit():
			check(Path(out), int(seed))
		case _:
			raise SystemExit(__doc__)
