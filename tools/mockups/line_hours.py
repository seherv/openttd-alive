"""Mockup sheets of a line's peak, off-peak and low-traffic hours on its board (docs/design/timetable-periods.md).

Usage: uv run --no-project --isolated --python 3.12 --with pillow python tools/mockups/line_hours.py <clean 1920x1200 map shot> <out dir>
The whole window around the board is drawn by line_layout.py.
"""
import sys
from collections.abc import Callable
from dataclasses import dataclass, replace
from enum import IntEnum
from functools import partial
from pathlib import Path

import game_window
import line_day
import line_pages
import line_window
from game_window import BLACK, CAPTION_HEIGHT, REPO_ROOT, WHITE, Align, Box, Colour, Theme, text_width
from line_day import ENOUGH, DayState
from line_pages import AXIS_HEIGHT, BOARD_HEIGHT, GUI_175_TEXT, MARGIN, PAGE_HOURS, PAGER_HEIGHT, SHEET_WIDTH, WINDOW_WIDTH, Page, draw_bar_page, draw_poster_page, tallest_of
from line_window import SLATE, SLATE_BAND, End, LineCanvas, Problem, clock, load_icons, tinted
from PIL import Image, ImageFont

LINE_BLUE: Colour = (28, 68, 144)
LINE_BLUE_LIGHT: Colour = (56, 112, 192)
COMPANY_GREEN: Colour = (84, 132, 20)
HOUR_INK: Colour = (190, 192, 190)
FIRST_HOUR = 5
LAST_HOUR = 23
LAST_FESTIVE_HOUR = FIRST_HOUR + 23
MORNING = Page(5, 10)
FESTIVE_PAGE = Page(23, LAST_FESTIVE_HOUR)
DAY_PAGES = (MORNING, Page(11, 16), Page(17, 23))
FESTIVE_EVENING = Page(17, 22)
FESTIVE_PAGES = (MORNING, Page(11, 16), FESTIVE_EVENING, FESTIVE_PAGE)
TURN_WIDTH = 18
GREY_COMPANY = 8
TABLE_BAND = 10
RULE_LIFT = 34
COMPANY_COLUMNS = 2
SHOT_HEIGHT = 1200
DAY_RIDERS = {5: 24, 6: 70, 7: 190, 8: 210, 9: 90, 10: 60, 11: 55, 12: 70, 13: 150, 14: 160, 15: 80, 16: 75, 17: 120, 18: 140, 19: 95, 20: 60, 21: 40, 22: 45, 23: 20}
FESTIVE_RIDERS = {**DAY_RIDERS, 5: 40, 6: 40, 7: 30, 8: 30, 9: 40, 13: 75, 14: 75, 17: 100, 18: 120, 19: 230, 20: 260, 21: 270, 22: 280, 23: 290, 24: 300, 25: 290, 26: 260, 27: 230, 28: 190}
DAY_PEAK = frozenset({7, 8, 13, 14, 17, 18})
DAY_LOW = frozenset({5, 20, 23})
FESTIVE_PEAK = frozenset(range(19, 29))
FESTIVE_LOW = frozenset({6, 7, 8, 9})
OUTWARD_SHARE = {5: 0.6, 6: 0.65, 7: 0.7, 8: 0.65, 9: 0.5, 10: 0.5}


class Level(IntEnum):
	LOW = 0
	OFF_PEAK = 1
	PEAK = 2


LEVELS = (Level.PEAK, Level.OFF_PEAK, Level.LOW)
NAMES = {Level.PEAK: "Peak", Level.OFF_PEAK: "Off-peak", Level.LOW: "Low traffic"}
PACES = {Level.PEAK: 10, Level.OFF_PEAK: 20, Level.LOW: 40}
PAINTED = frozenset({9, 10})


def level_of(hour: int, festive: bool) -> Level:
	if hour in (FESTIVE_PEAK if festive else DAY_PEAK):
		return Level.PEAK
	return Level.LOW if hour in (FESTIVE_LOW if festive else DAY_LOW) else Level.OFF_PEAK


def riders_of(hour: int, outward: bool, festive: bool) -> float:
	share = OUTWARD_SHARE.get(hour, 0.4)
	return (FESTIVE_RIDERS if festive else DAY_RIDERS)[hour] * (share if outward else 1 - share)


def end_of(name: str, shift: int, outward: bool, left_behind: dict[int, int], festive: bool) -> End:
	minute, runs = clock(FIRST_HOUR) + shift, []
	while minute < clock((LAST_FESTIVE_HOUR if festive else LAST_HOUR) + 1):
		runs.append(minute)
		minute += PACES[level_of(minute // 60, festive)]
	departures: dict[int, int | None] = {}
	for minute in runs:
		in_hour = sum(1 for other in runs if other // 60 == minute // 60)
		departures[minute] = round(riders_of(minute // 60, outward, festive) / in_hour * (0.7 + (minute * 7 % 11) / 18))
	return End(name, departures, left_behind)


def day_state(festive: bool = False) -> DayState:
	ends = [end_of("La Ribera", 0, True, {} if festive else {clock(8, 20): 9}, festive), end_of("Calle Nueva", 10, False, {}, festive)]
	problems = [
		Problem("late", "", "31 a day miss a shift at Hospital, no run in by 06:00", "Set hours"),
		Problem("left_behind", "", "9 left behind at La Ribera 08:20, most want 08:00 to 09:00", "Run more often"),
		Problem("late", "", "Calle Nueva 08:30 left 12 min late, long loading", "Show"),
	]
	line = replace(ENOUGH.line, title="Puerto de la Merced bus", number=3, nouns="buses", picture="bus", vehicles=8, needed=8, problems=problems, selected=None,
		ends=ends, on_legs=[(0, False), (2, True), (4, False), (5, True)])
	return replace(ENOUGH, line=line, selected_minute=None, now=clock(21, 14) if festive else clock(8, 24))


def brightness(colour: Colour) -> float:
	red, green, blue = colour
	return 0.3 * red + 0.59 * green + 0.11 * blue


@dataclass(frozen=True)
class Shade:
	"""A dark ground in a company's hue: as bright and as strong for every company.

	Args:
		light: Its brightness, 0 to 255.
		strength: How far apart its strongest and weakest channels stand, 0 for a plain grey. A grey company has no hue to
			show it, so there it lifts the brightness.
	"""
	light: int
	strength: int

	def of(self, company: Colour, lift: int = 0) -> Colour:
		grey = brightness(company)
		lean = [channel - grey for channel in company]
		spread = max(lean) - min(lean)
		if spread <= GREY_COMPANY:
			level = self.light + lift + self.strength // 8
			return level, level, level
		red, green, blue = (max(round(self.light + lift + offset * self.strength / spread), 0) for offset in lean)
		return red, green, blue


GROUND = {Level.PEAK: Shade(68, 76), Level.OFF_PEAK: Shade(46, 46), Level.LOW: Shade(38, 0)}


def fill_ground(canvas: LineCanvas, box: Box, shade: Shade, company: Colour, lift: int = 0) -> None:
	canvas.draw.rectangle((box.x, box.y, box.right - 1, box.bottom - 1), fill=shade.of(company, lift))


@dataclass(frozen=True)
class Look:
	"""What the board shows and whose colour its hours stand on.

	Args:
		company: The colour of the peak and off-peak hours.
		table: The timetable instead of the bars.
		festive: A festival's day: round the clock, its peak after midnight, so it has a fourth page.
		page: The hours on the board.
		typed: The player set every departure, so the hours have no periods.
		painted: The hours whose period the player set.
	"""
	company: Colour = COMPANY_GREEN
	table: bool = False
	festive: bool = False
	page: Page = MORNING
	typed: bool = False
	painted: frozenset[int] = PAINTED


def draw_pencil(canvas: LineCanvas, box: Box) -> None:
	"""Says that the player set this, so riders no longer move it."""
	canvas.icon("pencil_white", box, Align.END)


def draw_turn_arrow(canvas: LineCanvas, box: Box, right: bool) -> None:
	canvas.panel(box)
	middle_x, middle_y = box.x + box.width // 2, box.y + box.height // 2
	for step in range(4):
		x = middle_x + 1 - step if right else middle_x - 2 + step
		canvas.draw.line((x, middle_y - step, x, middle_y + step), fill=BLACK)


def draw_pager(canvas: LineCanvas, box: Box, state: DayState, look: Look) -> None:
	"""A button a page with its departures small, and no colour for the periods: closer bars already say peak."""
	draw_turn_arrow(canvas, Box(box.x, box.y, TURN_WIDTH, box.height), right=False)
	draw_turn_arrow(canvas, Box(box.right - TURN_WIDTH, box.y, TURN_WIDTH, box.height), right=True)
	days = Box(box.x + TURN_WIDTH, box.y, box.width - 2 * TURN_WIDTH, box.height)
	tallest = tallest_of(state)
	pages = FESTIVE_PAGES if look.festive else DAY_PAGES
	for index, page in enumerate(pages):
		left = days.x + index * days.width // len(pages)
		button = Box(left, days.y, days.x + (index + 1) * days.width // len(pages) - left, days.height)
		current = page == look.page
		canvas.panel(button, pressed=current, fill=SLATE if current else None)
		canvas.text(Box(button.x + 8, button.y, 90, button.height), f"{page.first:02} to {(page.last + 1) % 24:02}", WHITE if current else BLACK)
		hours = range(page.first, page.last + 1)
		pitch = (button.width - 100) // len(hours)
		well = Box(button.x + 92, button.y + 3, pitch * len(hours) + 1, button.height - 6)
		canvas.draw.rectangle((well.x, well.y, well.right - 1, well.bottom - 1), fill=SLATE)
		for hour in hours:
			x = well.x + (hour - page.first) * pitch
			canvas.draw.line((x, well.y, x, well.bottom - 1), fill=SLATE_BAND)
		for end_index, end in enumerate(state.line.ends):
			for minute, riders in end.departures.items():
				if page.holds(minute):
					x = well.x + 2 + round((minute / 60 - page.first) * pitch) + end_index * 2
					top = well.bottom - max(2, round((riders or 0) / tallest * (well.height - 2)))
					canvas.draw.rectangle((x, top, x + 1, well.bottom - 1), fill=LINE_BLUE_LIGHT)


def draw_hour_grounds(canvas: LineCanvas, plot: Box, state: DayState, page: Page, pitch: int, look: Look, inside: Box) -> None:
	"""The board's hours on their period's ground, each with its number and a rule where it starts. The first and the last reach the board's edge."""
	for offset in range(PAGE_HOURS):
		hour = page.first + offset
		column = Box(plot.x + offset * pitch, plot.y, pitch, plot.height)
		left = column.x if offset else inside.x
		right = column.right if offset < PAGE_HOURS - 1 else inside.right
		shade = GROUND[level_of(hour, look.festive)]
		fill_ground(canvas, Box(left, inside.y, right - left, inside.height), shade, look.company)
		if offset:
			canvas.draw.line((column.x, inside.y, column.x, inside.bottom - 1), fill=shade.of(look.company, RULE_LIFT))
		x = canvas.text(Box(column.x + 6, column.y, pitch, AXIS_HEIGHT - 2), f"{hour % 24:02}", WHITE if hour == state.now // 60 else HOUR_INK)
		if hour in look.painted:
			draw_pencil(canvas, Box(x, column.y, 20, AXIS_HEIGHT - 2))


def draw_row_ground(canvas: LineCanvas, row: Box, hour: int, banded: bool, look: Look) -> None:
	fill_ground(canvas, row, GROUND[level_of(hour, look.festive)], look.company, TABLE_BAND if banded else 0)


def draw_board(canvas: LineCanvas, box: Box, state: DayState, look: Look) -> None:
	if look.table and look.typed:
		draw_poster_page(canvas, box, state, look.page)
		return
	if look.table:
		draw_poster_page(canvas, box, state, look.page, row_ground=partial(draw_row_ground, look=look))
		return
	if look.typed:
		draw_bar_page(canvas, box, state, look.page)
		return
	draw_bar_page(canvas, box, state, look.page, hours=partial(draw_hour_grounds, look=look, inside=box.inset(1, 1)))


def use_colours(company: Colour, line: Colour, line_light: Colour) -> None:
	"""The kit's line is rose and its caption orange, which is the warning colour here."""
	theme = line_window.GREY
	line_window.GREY = Theme(theme.face, theme.pressed, theme.light, theme.dark, company)
	for module in (line_window, line_day, line_pages):
		module.LINE = line
		module.LINE_LIGHT = line_light
	line_pages.FAINT = HOUR_INK


@dataclass(frozen=True)
class Colours:
	"""A company's colour and one of its lines, both from the game's palette."""
	company: Colour
	line: Colour
	line_light: Colour


COMPANIES = (
	Colours((28, 68, 140), (196, 0, 0), (252, 100, 88)),
	Colours((196, 0, 0), (28, 68, 140), (72, 152, 216)),
	Colours((252, 156, 0), (104, 76, 196), (160, 136, 252)),
	Colours((116, 116, 116), (0, 72, 184), (56, 144, 232)),
	Colours((84, 132, 20), (84, 132, 20), (124, 200, 76)),
)


def draw_companies(canvas: LineCanvas, window: Box) -> int:
	"""The morning's first hours, bars beside the timetable, in other companies' colours."""
	width = (window.width - MARGIN) // COMPANY_COLUMNS
	whole = Box(0, 0, 2 * width, BOARD_HEIGHT)
	y = window.y
	for colours in COMPANIES:
		use_colours(colours.company, colours.line, colours.line_light)
		local = LineCanvas(canvas.image, canvas.icons)
		looks = {"Bars": Look(colours.company), "Timetable": Look(colours.company, table=True)}
		for index, (name, look) in enumerate(looks.items()):
			x = window.x + index * (width + MARGIN // 2)
			local.caption(Box(x, y, width, CAPTION_HEIGHT), name, resizable=False)
			board = Image.new("RGB", (whole.width, whole.height))
			draw_board(LineCanvas(board, canvas.icons), whole, day_state(), look)
			canvas.image.paste(board.crop((0, 0, width, BOARD_HEIGHT)), (x, y + CAPTION_HEIGHT))
		y += CAPTION_HEIGHT + BOARD_HEIGHT + MARGIN // 2
	return y - MARGIN // 2


type Sheet = Callable[[LineCanvas, Box], int]


def draw_sheets(map_shot: Path, out_dir: Path, sheets: dict[str, Sheet]) -> None:
	game_window.FONT = ImageFont.truetype(REPO_ROOT / "jgrpp/media/baseset/OpenTTD-Sans.ttf", GUI_175_TEXT)
	icons = load_icons(Path(__file__).parent / "icons")
	icons["pencil_white"] = tinted(icons["pencil"], WHITE)
	shot = Image.open(map_shot).convert("RGB").crop((0, 0, SHEET_WIDTH, SHOT_HEIGHT))
	ground = Image.new("RGB", (SHEET_WIDTH, 2 * SHOT_HEIGHT))
	for y in (0, SHOT_HEIGHT):
		ground.paste(shot, (0, y))
	for name, draw in sheets.items():
		use_colours(COMPANY_GREEN, LINE_BLUE, LINE_BLUE_LIGHT)
		image = ground.copy()
		bottom = draw(LineCanvas(image, icons), Box(MARGIN, MARGIN, WINDOW_WIDTH, 0))
		image.crop((0, 0, SHEET_WIDTH, bottom + MARGIN)).save(out_dir / f"{name}.png")


def main() -> None:
	map_shot, out_dir = (Path(argument) for argument in sys.argv[1:3])
	draw_sheets(map_shot, out_dir, {"hours-companies": draw_companies})


if __name__ == "__main__":
	main()
