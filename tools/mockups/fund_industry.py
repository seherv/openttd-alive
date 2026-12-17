"""Mockup sheet of picking a size in the window that funds an industry, and of its ghost (docs/ui/fund-window.md).

Usage: uv run --python 3.12 --with pillow python tools/mockups/fund_industry.py <shot dir> <out png>

The shot dir holds site0/, site1/ and site2/, each with found_map.png (a founded steel mill of that size) and
bare_map.png (the same view without it), and fund_window.png.
"""
import sys
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

from game_window import BLACK, CAPTION_HEIGHT, CONTROL_HEIGHT, REPO_ROOT, ROW_HEIGHT, WHITE, Align, Box, Canvas, Colour, Theme, text_width

GREEN = Theme(face=(104, 124, 76), pressed=(132, 152, 92), light=(152, 176, 108), dark=(60, 88, 48), title=(104, 124, 76))
GREY = Theme(face=(132, 132, 132), pressed=(168, 168, 168), light=(200, 200, 200), dark=(84, 84, 84), title=(132, 132, 132))
YELLOW: Colour = (252, 248, 128)
ORANGE: Colour = (252, 176, 48)
RED: Colour = (236, 28, 28)
SHEET: Colour = (44, 47, 54)

GHOST_SHARE = 0.6
PLAIN_TILE = (7, 7)
COUNT_FONT = ImageFont.truetype(REPO_ROOT / "jgrpp/media/baseset/OpenTTD-Small.ttf", 12)
TILE_HALF_WIDTH = 32
TILE_HALF_HEIGHT = 16
LIST_ROW = 20
MARGIN = 12
GAP = 16
TITLE_HEIGHT = 26
ICONS = REPO_ROOT / "art/cargo_icons/18"


@dataclass(frozen=True)
class Size:
	name: str
	tiles: str
	tonnes: int
	jobs: int
	price: str


SIZES = (
	Size("Small", "3x3", 6, 150, "€278,320"),
	Size("Middle", "6x4", 12, 300, "€556,640"),
	Size("Giant", "9x8", 40, 990, "€1,837,347"),
)
PICKED = 1

LIST: tuple[tuple[str, int, Colour], ...] = (
	("Pharma Lab", 4, (160, 188, 236)), ("Plastics Plant", 5, (196, 232, 208)), ("Power Station", 9, (216, 64, 48)),
	("Refinery", 6, (72, 88, 132)), ("Steel Mill", 4, (120, 120, 128)), ("Textile Mill", 8, (212, 132, 180)),
)
PICKED_TYPE = "Steel Mill"


class FundWindow:
	"""The fund window at its place on the sheet, drawn from the top down."""

	def __init__(self, image: Image.Image, x: int, y: int, width: int) -> None:
		self.image = image
		self.canvas = Canvas(image, GREEN)
		self.x = x
		self.y = y
		self.width = width

	def icon(self, name: str, x: int, y: int) -> None:
		icon = Image.open(ICONS / f"{name}.png").convert("RGBA")
		self.image.paste(icon, (x, y), icon)

	def head(self) -> int:
		"""The caption and the list, as they are today."""
		self.canvas.caption(Box(self.x, self.y, self.width, 0), "Industry Funding", resizable=True)
		top = self.y + CAPTION_HEIGHT
		height = len(LIST) * LIST_ROW + 2
		list_width = self.width - 20
		self.canvas.panel(Box(self.x, top, list_width, height))
		for index, (name, count, colour) in enumerate(LIST):
			row = Box(self.x + 3, top + 1 + index * LIST_ROW, list_width - 8, LIST_ROW)
			self.canvas.draw.rectangle((row.x, row.y + 6, row.x + 12, row.y + 14), fill=BLACK)
			self.canvas.draw.rectangle((row.x + 1, row.y + 7, row.x + 11, row.y + 13), fill=colour)
			self.canvas.text(Box(row.x + 21, row.y, row.width, LIST_ROW), name, WHITE if name == PICKED_TYPE else ORANGE)
			self.canvas.draw.text((row.right, row.y + 13), str(count), font=COUNT_FONT, fill=BLACK, anchor="rs")
		self.canvas.scrollbar(Box(self.x + list_width, top, 20, height), 0.65, 0.35)
		return top + height

	def line(self, y: int, parts: tuple[str, ...]) -> int:
		x = self.x + 4
		for index, part in enumerate(parts):
			x = self.canvas.text(Box(x, y, self.x + self.width - 4 - x, ROW_HEIGHT), part, YELLOW if index % 2 else BLACK)
		return y + ROW_HEIGHT

	def recipe(self, y: int) -> int:
		"""The recipe strip agreed for this window (docs/ui/industry-window.md)."""
		x = self.x + 5
		self.canvas.panel(Box(x, y, 24, 24), pressed=True)
		self.icon("iron_ore", x + 2, y + 2)
		plus_x = x + 30
		self.canvas.draw.rectangle((plus_x + 4, y + 7, plus_x + 5, y + 16), fill=BLACK)
		self.canvas.draw.rectangle((plus_x, y + 11, plus_x + 9, y + 12), fill=BLACK)
		extra = Box(x + 46, y, 24, 24)
		for step in range(0, 24):
			if step % 5 < 3:
				for point in ((extra.x + step, extra.y), (extra.x + step, extra.bottom - 1), (extra.x, extra.y + step), (extra.right - 1, extra.y + step)):
					self.image.putpixel(point, BLACK)
		self.icon("coal", extra.x + 2, y + 2)
		arrow_x = extra.right + 6
		self.canvas.draw.rectangle((arrow_x, y + 11, arrow_x + 11, y + 12), fill=BLACK)
		for step in range(6):
			self.canvas.draw.line((arrow_x + 11 + step, y + 6 + step, arrow_x + 11 + step, y + 17 - step), fill=BLACK)
		self.icon("steel", arrow_x + 22, y + 2)
		return y + 28

	def foot(self, y: int, fund_on: bool) -> int:
		half = self.width // 2
		self.canvas.button(Box(self.x, y, half, CONTROL_HEIGHT), "Industry Chain")
		self.canvas.button(Box(self.x + half, y, self.width - half, CONTROL_HEIGHT), "Fund", pressed=fund_on)
		return y + CONTROL_HEIGHT


def window_buttons(window: FundWindow) -> int:
	"""A: a row of three size buttons, and the figures of the pressed one."""
	y = window.head()
	third = window.width // 3
	for index, size in enumerate(SIZES):
		left = window.x + index * third
		width = third if index < 2 else window.width - 2 * third
		window.canvas.button(Box(left, y, width, CONTROL_HEIGHT), size.name, pressed=index == PICKED)
	y += CONTROL_HEIGHT
	picked = SIZES[PICKED]
	panel = Box(window.x, y, window.width, 28 + 5 * ROW_HEIGHT + 10)
	window.canvas.panel(panel)
	y = window.recipe(y + 4)
	y = window.line(y, ("Cost: ", picked.price))
	y = window.line(y, ("Site: ", picked.tiles, " tiles"))
	y = window.line(y, ("Works up to ", f"{picked.tonnes} t", " a day"))
	y = window.line(y, ("Jobs: ", str(picked.jobs)))
	window.line(y, ("Works round the clock",))
	return window.foot(panel.bottom, fund_on=True)


def window_table(window: FundWindow) -> int:
	"""B: one row per size, so the three are compared at once."""
	y = window.head()
	rows_height = (len(SIZES) + 1) * (ROW_HEIGHT + 2)
	panel = Box(window.x, y, window.width, 28 + rows_height + ROW_HEIGHT + 14)
	window.canvas.panel(panel)
	y = window.recipe(y + 4)
	y = window.line(y, ("Works round the clock",)) + 4
	ends = (112, 172, 226, window.width - 8)
	for end, title in zip(ends, ("Site", "A day", "Jobs", "Cost"), strict=True):
		window.canvas.text(Box(window.x, y, end, ROW_HEIGHT), title, BLACK, Align.END)
	window.canvas.text(Box(window.x + 8, y, 60, ROW_HEIGHT), "Size", BLACK)
	y += ROW_HEIGHT + 2
	for index, size in enumerate(SIZES):
		row = Box(window.x + 3, y, window.width - 6, ROW_HEIGHT + 2)
		if index == PICKED:
			window.canvas.panel(row, pressed=True)
		name_colour = WHITE if index == PICKED else ORANGE
		figure_colour = WHITE if index == PICKED else YELLOW
		window.canvas.text(Box(window.x + 8, y + 1, 60, ROW_HEIGHT), size.name, name_colour)
		for end, figure in zip(ends, (size.tiles, f"{size.tonnes} t", str(size.jobs), size.price), strict=True):
			window.canvas.text(Box(window.x, y + 1, end, ROW_HEIGHT), figure, figure_colour, Align.END)
		y += ROW_HEIGHT + 2
	return window.foot(panel.bottom, fund_on=True)


def window_today(window: FundWindow) -> int:
	"""C: the window names no size, so the label at the pointer carries it."""
	y = window.head()
	panel = Box(window.x, y, window.width, 28 + 2 * ROW_HEIGHT + 10)
	window.canvas.panel(panel)
	y = window.recipe(y + 4)
	y = window.line(y, ("Cost: ", f"{SIZES[0].price} to {SIZES[2].price}"))
	window.line(y, ("Works round the clock, three sizes",))
	return window.foot(panel.bottom, fund_on=True)


@dataclass(frozen=True)
class Site:
	"""A founded mill in a shot: where its north corner sits and how many tiles it runs each way."""
	top: tuple[int, int]
	across: tuple[int, int]

	def corner(self, x: int, y: int) -> tuple[int, int]:
		return self.top[0] + (y - x) * TILE_HALF_WIDTH, self.top[1] + (x + y) * TILE_HALF_HEIGHT

	def footprint(self, size: tuple[int, int]) -> Image.Image:
		mask = Image.new("L", size, 0)
		width, height = self.across
		corners = [self.corner(0, 0), self.corner(0, height), self.corner(width, height), self.corner(width, 0)]
		ImageDraw.Draw(mask).polygon(corners, fill=255)
		return mask


def mill_mask(found: Image.Image, bare: Image.Image, site: Site) -> Image.Image:
	"""The mill's own pixels: its ground, and everything above it that is not grass a felled tree left."""
	changed = ImageChops.difference(found, bare).convert("L").point(lambda value: 255 if value > 6 else 0)
	red, green, blue = found.split()
	grass = ImageChops.subtract(green, ImageChops.lighter(red, blue)).point(lambda value: 255 if value > 12 else 0)
	above = ImageChops.subtract(changed, grass)
	return ImageChops.lighter(above, site.footprint(found.size))


def ground_tile(found_giant: Image.Image) -> tuple[Image.Image, Image.Image]:
	"""The mill's bare ground tile, cut from a spot of the giant with nothing on it, and its diamond mask."""
	left, top = GIANT.corner(*PLAIN_TILE)
	tile = found_giant.crop((left - TILE_HALF_WIDTH, top, left + TILE_HALF_WIDTH, top + 2 * TILE_HALF_HEIGHT))
	mask = Image.new("L", tile.size, 0)
	for row in range(2 * TILE_HALF_HEIGHT - 1):
		half = 2 * (row if row < TILE_HALF_HEIGHT else 2 * TILE_HALF_HEIGHT - 2 - row) + 2
		ImageDraw.Draw(mask).line((TILE_HALF_WIDTH - half, row, TILE_HALF_WIDTH + half - 1, row), fill=255)
	return tile, mask


def ghosted(found: Image.Image, bare: Image.Image, plain: tuple[Image.Image, Image.Image], site: Site, shift: tuple[int, int] = (0, 0)) -> Image.Image:
	"""The bare map with the mill over it, moved by the given pixels. Ground and buildings fade one after the other, as the game does."""
	tile, tile_mask = plain
	ground = Image.new("RGB", bare.size)
	ground_mask = Image.new("L", bare.size, 0)
	for x in range(site.across[0]):
		for y in range(site.across[1]):
			left, top = site.corner(x, y)
			ground.paste(tile, (left - TILE_HALF_WIDTH, top), tile_mask)
			ground_mask.paste(tile_mask, (left - TILE_HALF_WIDTH, top), tile_mask)
	raised = ImageChops.difference(found, ground).convert("L").point(lambda value: 255 if value > 4 else 0)
	building_mask = ImageChops.multiply(raised, mill_mask(found, bare, site))
	image = bare
	for layer, mask in ((ground, ground_mask), (found, building_mask)):
		moved = Image.new("RGB", bare.size)
		moved.paste(layer, shift)
		moved_mask = Image.new("L", bare.size, 0)
		moved_mask.paste(mask, shift)
		image = Image.composite(moved, image, moved_mask.point(lambda value: round(value * GHOST_SHARE)))
	return image


def tile_border(draw: ImageDraw.ImageDraw, site: Site, x: int, y: int) -> None:
	corners = [site.corner(x, y), site.corner(x, y + 1), site.corner(x + 1, y + 1), site.corner(x + 1, y)]
	draw.line([*corners, corners[0]], fill=RED, width=2)


def pointer(draw: ImageDraw.ImageDraw, x: int, y: int) -> None:
	draw.polygon([(x, y), (x, y + 17), (x + 4, y + 13), (x + 7, y + 19), (x + 10, y + 18), (x + 7, y + 12), (x + 12, y + 12)], fill=WHITE, outline=BLACK)


def label(image: Image.Image, x: int, y: int, lines: tuple[str, ...]) -> None:
	canvas = Canvas(image, GREY)
	width = max(text_width(line) for line in lines) + 12
	box = Box(x, y, width, len(lines) * ROW_HEIGHT + 6)
	canvas.panel(box)
	for index, line in enumerate(lines):
		canvas.text(Box(x + 6, y + 3 + index * ROW_HEIGHT, width, ROW_HEIGHT), line, BLACK)


@dataclass(frozen=True)
class View:
	title: str
	shots: str
	site: Site
	tiles_moved: tuple[int, int]
	blocked: tuple[tuple[int, int], ...]
	lines: tuple[str, ...]
	width: int


VIEW_HEIGHT = 400
GIANT_SHOTS = "site2"
SMALL = Site((960, 551), (3, 3))
MIDDLE = Site((992, 503), (6, 4))
GIANT = Site((960, 455), (9, 8))


def view_image(view: View, shots: Path) -> Image.Image:
	found = Image.open(shots / view.shots / "found_map.png").convert("RGB")
	bare = Image.open(shots / view.shots / "bare_map.png").convert("RGB")
	moved_x, moved_y = view.tiles_moved
	shift = ((moved_y - moved_x) * TILE_HALF_WIDTH, (moved_x + moved_y) * TILE_HALF_HEIGHT)
	plain = ground_tile(Image.open(shots / GIANT_SHOTS / "found_map.png").convert("RGB"))
	image = ghosted(found, bare, plain, view.site, shift)
	moved_site = Site((view.site.top[0] + shift[0], view.site.top[1] + shift[1]), view.site.across)
	draw = ImageDraw.Draw(image)
	for x, y in view.blocked:
		tile_border(draw, moved_site, x, y)
	width, height = view.site.across
	centre_x, centre_y = moved_site.corner(width // 2, height // 2)
	centre_y += TILE_HALF_HEIGHT
	pointer(draw, centre_x, centre_y)
	label(image, centre_x + 18, centre_y + 22, view.lines)
	left = centre_x - view.width // 2
	top = centre_y - VIEW_HEIGHT * 6 // 10
	return image.crop((left, top, left + view.width, top + VIEW_HEIGHT))


VIEWS = (
	View("Small", "site0", SMALL, (0, 0), (), ("Small steel mill", "€278,320"), 440),
	View("Middle", "site1", MIDDLE, (0, 0), (), ("Middle steel mill", "€556,640"), 500),
	View("Giant", "site2", GIANT, (0, 0), (), ("Giant steel mill", "€1,837,347"), 620),
)
REFUSED = View("A spot it can't take", "site2", GIANT, (-4, 0), tuple((x, y) for x in range(3) for y in (6, 7)), ("Giant steel mill", "another industry is in the way"), 586)

KEYS_LABEL = ("Middle steel mill, [ ] for size", "6x4 tiles, 12 t a day, 300 jobs", "€556,640")

type Draw = Callable[[FundWindow], int]

DIRECTIONS: tuple[tuple[str, Draw, int], ...] = (
	("A  Size buttons", window_buttons, 306),
	("B  A row per size (my pick)", window_table, 346),
	("C  Keys at the pointer only", window_today, 306),
)


def main() -> None:
	shots, out = Path(sys.argv[1]), Path(sys.argv[2])
	views_width = sum(view.width for view in VIEWS) + GAP * (len(VIEWS) - 1)
	second_row = MARGIN + TITLE_HEIGHT + VIEW_HEIGHT + GAP
	sheet = Image.new("RGB", (views_width + 2 * MARGIN, second_row + TITLE_HEIGHT + VIEW_HEIGHT + MARGIN), SHEET)
	canvas = Canvas(sheet)
	x = MARGIN
	for title, draw, width in DIRECTIONS:
		canvas.text(Box(x, MARGIN - 4, width + GAP, TITLE_HEIGHT), title, WHITE)
		bottom = draw(FundWindow(sheet, x, MARGIN + TITLE_HEIGHT, width))
		x += width + GAP
	label(sheet, x - GAP - width + 40, bottom + 34, KEYS_LABEL)
	pointer(canvas.draw, x - GAP - width + 22, bottom + 12)
	x = sheet.width - MARGIN - REFUSED.width
	canvas.text(Box(x, MARGIN - 4, REFUSED.width, TITLE_HEIGHT), REFUSED.title, WHITE)
	sheet.paste(view_image(REFUSED, shots), (x, MARGIN + TITLE_HEIGHT))
	x = MARGIN
	for view in VIEWS:
		canvas.text(Box(x, second_row - 4, view.width, TITLE_HEIGHT), f"{view.title}, before the click", WHITE)
		sheet.paste(view_image(view, shots), (x, second_row + TITLE_HEIGHT))
		x += view.width + GAP
	sheet.save(out)


if __name__ == "__main__":
	main()
