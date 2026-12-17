"""Draws mock windows in the game's own look, so a layout can be judged at game scale before any C++.

Sizes and colours are measured from a 1920x1200 shot of the brown windows at the automatic interface scale.
"""
from dataclasses import dataclass
from enum import Enum
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

type Colour = tuple[int, int, int]

REPO_ROOT = Path(__file__).resolve().parents[2]
FONT = ImageFont.truetype(REPO_ROOT / "jgrpp/media/baseset/OpenTTD-Sans.ttf", 16)

FACE: Colour = (152, 132, 92)
PRESSED: Colour = (184, 160, 120)
LIGHT: Colour = (212, 188, 148)
DARK: Colour = (104, 80, 44)
BLACK: Colour = (16, 16, 16)
WHITE: Colour = (252, 252, 252)
ORANGE: Colour = (252, 176, 48)

CAPTION_HEIGHT = 22
CONTROL_HEIGHT = 18
ROW_HEIGHT = 15
PAD = 4
INDENT = 20
SCROLLBAR_WIDTH = 21


class Align(Enum):
	START = "start"
	CENTRE = "centre"
	END = "end"


@dataclass(frozen=True)
class Theme:
	"""One window colour's shades, and what its title bar is painted with."""
	face: Colour
	pressed: Colour
	light: Colour
	dark: Colour
	title: Colour


BROWN = Theme(FACE, PRESSED, LIGHT, DARK, FACE)


@dataclass(frozen=True)
class Box:
	x: int
	y: int
	width: int
	height: int

	@property
	def right(self) -> int:
		return self.x + self.width

	@property
	def bottom(self) -> int:
		return self.y + self.height

	def inset(self, horizontal: int, vertical: int = 0) -> "Box":
		return Box(self.x + horizontal, self.y + vertical, self.width - 2 * horizontal, self.height - 2 * vertical)


def text_width(text: str) -> int:
	return round(FONT.getlength(text))


def shortened(text: str, width: int) -> str:
	"""The text, cut with three dots when it is wider than the room, as the game cuts a string."""
	if text_width(text) <= width:
		return text
	while text and text_width(text + "...") > width:
		text = text[:-1]
	return text.rstrip() + "..."


class Canvas:
	"""An image with the game's panel, button, dropdown, scrollbar and text shapes."""

	def __init__(self, image: Image.Image, theme: Theme = BROWN) -> None:
		self.image = image
		self.theme = theme
		self.draw = ImageDraw.Draw(image)
		self.draw.fontmode = "1"

	def text(self, box: Box, text: str, colour: Colour = BLACK, align: Align = Align.START) -> int:
		"""Draw one line centred on the box's height and return the x where it ends."""
		shown = shortened(text, box.width)
		width = text_width(shown)
		offset = {Align.START: 0, Align.CENTRE: (box.width - width) // 2, Align.END: box.width - width}[align]
		x = box.x + offset
		baseline = box.y + (box.height + 11) // 2
		if colour != BLACK:
			self.draw.text((x + 1, baseline + 1), shown, font=FONT, fill=BLACK, anchor="ls")
		self.draw.text((x, baseline), shown, font=FONT, fill=colour, anchor="ls")
		return x + width

	def figures(self, box: Box, parts: list[str]) -> int:
		"""Draw parts in turn, black then orange, as the game sets a label and its figure."""
		x = box.x
		for index, part in enumerate(parts):
			colour = ORANGE if index % 2 else BLACK
			x = self.text(Box(x, box.y, box.right - x, box.height), part, colour)
		return x

	def panel(self, box: Box, pressed: bool = False, fill: Colour | None = None) -> None:
		theme = self.theme
		top_left, bottom_right = (theme.dark, theme.light) if pressed else (theme.light, theme.dark)
		self.draw.rectangle((box.x, box.y, box.right - 1, box.bottom - 1), fill=fill or (theme.pressed if pressed else theme.face))
		self.draw.line((box.x, box.bottom - 1, box.x, box.y, box.right - 1, box.y), fill=top_left)
		self.draw.line((box.x + 1, box.bottom - 1, box.right - 1, box.bottom - 1, box.right - 1, box.y + 1), fill=bottom_right)

	def button(self, box: Box, label: str, pressed: bool = False) -> None:
		self.panel(box, pressed)
		self.text(box.inset(PAD), label, WHITE if pressed else BLACK, Align.CENTRE)

	def arrow(self, centre_x: int, centre_y: int, down: bool) -> None:
		for step in range(4):
			y = centre_y + (1 - step if down else step - 2)
			self.draw.line((centre_x - step, y, centre_x + step, y), fill=BLACK)

	def swatch(self, x: int, box: Box, colour: Colour) -> int:
		"""Draw a problem's colour as the missed rides legend does and return the x its name starts at."""
		top = box.y + (box.height - 9) // 2
		self.draw.rectangle((x, top, x + 17, top + 8), fill=BLACK)
		self.draw.rectangle((x + 1, top + 1, x + 16, top + 7), fill=colour)
		return x + 25

	def dropdown(self, box: Box, label: str, colour: Colour | None = None) -> None:
		self.panel(Box(box.x, box.y, box.width - 20, box.height))
		self.panel(Box(box.right - 20, box.y, 20, box.height))
		self.arrow(box.right - 10, box.y + box.height // 2, down=True)
		start = box.x + PAD + 2
		if colour is not None:
			start = self.swatch(start, box, colour)
		self.text(Box(start, box.y, box.right - 24 - start, box.height), label)

	def scrollbar(self, box: Box, start: float, share: float) -> None:
		"""A scrollbar whose thumb starts at and covers the given shares of the list."""
		self.panel(Box(box.x, box.y, box.width, 18))
		self.panel(Box(box.x, box.bottom - 18, box.width, 18))
		self.arrow(box.x + box.width // 2, box.y + 9, down=False)
		self.arrow(box.x + box.width // 2, box.bottom - 9, down=True)
		track = Box(box.x, box.y + 18, box.width, box.height - 36)
		for y in range(track.y, track.bottom):
			for x in range(track.x, track.right):
				self.image.putpixel((x, y), self.theme.pressed if (x + y) % 2 else self.theme.dark)
		self.panel(Box(track.x, track.y + round(track.height * start), track.width, max(round(track.height * share), 12)))

	def caption(self, window: Box, title: str, resizable: bool) -> None:
		"""The title bar: close, the title, shade, size when the window has one, and pin."""
		buttons = 3 if resizable else 2
		self.panel(Box(window.x, window.y, 19, CAPTION_HEIGHT))
		self.cross(window.x + 9, window.y + 11)
		title_box = Box(window.x + 19, window.y, window.width - 19 - 20 * buttons, CAPTION_HEIGHT)
		self.panel(title_box, fill=self.theme.title)
		self.text(title_box.inset(PAD), title, WHITE, Align.CENTRE)
		for index in range(buttons):
			button_box = Box(window.right - 20 * (buttons - index), window.y, 20, CAPTION_HEIGHT)
			self.panel(button_box)
			self.caption_glyph(button_box, index if resizable else index * 2)

	def cross(self, centre_x: int, centre_y: int) -> None:
		for step in range(-3, 4):
			self.draw.line((centre_x + step, centre_y + step, centre_x + step + 1, centre_y + step), fill=BLACK)
			self.draw.line((centre_x + step, centre_y - step, centre_x + step + 1, centre_y - step), fill=BLACK)

	def caption_glyph(self, box: Box, kind: int) -> None:
		x, y = box.x + box.width // 2, box.y + box.height // 2
		if kind == 0:
			self.draw.line((x - 4, y - 4, x + 4, y - 4), fill=BLACK)
			self.arrow(x, y + 1, down=False)
		elif kind == 1:
			self.draw.rectangle((x - 2, y - 2, x + 2, y + 2), fill=BLACK)
		else:
			self.draw.line((x - 4, y + 4, x, y), fill=BLACK)
			self.draw.polygon([(x - 2, y - 2), (x + 2, y - 5), (x + 5, y - 2), (x + 2, y + 2)], fill=BLACK)

	def resize_corner(self, window: Box) -> None:
		for step in (3, 6, 9, 12):
			self.draw.line((window.right - 2 - step, window.bottom - 3, window.right - 3, window.bottom - 2 - step), fill=BLACK)
