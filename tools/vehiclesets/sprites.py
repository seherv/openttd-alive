"""Cuts each vehicle's picture out of the depot window and road vehicle list screenshots that scout.py took.

A depot window's matrix is a grid of cells, one column of rows for trains, separated by two pixel lines. Each cell
holds the unit number and flag at its left, then the vehicle. A train row also ends in the consist length. The game
draws primary vehicles by unit number, then a train depot's free wagons newest first, and page.py gives each vehicle
its cell in that order. The road vehicle list holds a row a vehicle in unit number order, each with its unit number,
a profit icon, the picture and a profit line under it.
"""
from collections import Counter
from dataclasses import dataclass

from PIL import Image

Colour = tuple[int, int, int]
# Parts of one vehicle sit closer than this, a train row's length text and stray changes farther off.
PART_GAP = 24
# The list's text column ends this far into a row, and no road vehicle reaches past it.
LIST_SPAN = 600
FLAG_REDS = {(252, 52, 52), (212, 52, 52)}
# A train depot's dashed tile marks repeat every this many rows, so a template row for a cell matches it in phase.
DASH_PERIOD = 6
# The matrix frame's row above the first cell, which a ship or plane drawn unclipped covers, the matrix clipping the rest.
FRAME_ROWS = 1


@dataclass(frozen=True)
class Grid:
	left: int
	top: int
	cell_width: int
	cell_height: int
	columns: int
	panel: Colour


@dataclass(frozen=True)
class Cut:
	image: Image.Image  # RGBA, the background transparent
	top: int  # rows from the cell's top to the picture's top, so pictures of one set line up on a common floor


def runs(flags: list[bool]) -> list[tuple[int, int]]:
	"""Start and end (exclusive) of each run of True."""
	found: list[tuple[int, int]] = []
	start = None
	for k, flag in enumerate([*flags, False]):
		if flag and start is None:
			start = k
		if not flag and start is not None:
			found.append((start, k))
			start = None
	return found


def pitch(starts: list[int]) -> int:
	steps = Counter(b - a for a, b in zip(starts, starts[1:]))
	return steps.most_common(1)[0][0]


def find_grid(image: Image.Image, kind: str) -> Grid:
	"""The depot matrix's cells, read from the lines between them in the window's empty lower part."""
	width, height = image.size
	pixels = image.load()
	sample = Counter(pixels[x, y] for x in range(width // 3, width // 2, 7) for y in range(height // 2, height * 3 // 4, 7))
	panel = sample.most_common(1)[0][0]
	low, high = height // 2, height * 3 // 4
	# The column with the most panel pixels runs clear of the dashed tile marks a train depot draws.
	column = max(range(width // 3, width // 2), key=lambda x: sum(pixels[x, y] == panel for y in range(low, high, 3)))
	line_starts = [a + low for a, _ in runs([pixels[column, y] != panel for y in range(low, high)])]
	cell_height = pitch(line_starts)
	phase = (line_starts[0] + 2) % cell_height
	top = next(y for y in range(20, height) if y % cell_height == phase and pixels[column, y] == panel and pixels[column, y - 1] != panel)
	if kind == "rail":
		left = next(x for x in range(width) if pixels[x, top + 2] == panel)
		return Grid(left, top, width - left, cell_height, 1, panel)
	row = high - (high - top) % cell_height + cell_height // 2
	column_starts = [a for a, _ in runs([pixels[x, row] != panel for x in range(width)])]
	inner = [x for x in column_starts if width // 8 < x < width * 7 // 8]
	cell_width = pitch(inner)
	phase = (inner[0] + 2) % cell_width
	left = next(x for x in range(width) if x % cell_width == phase and pixels[x, row] == panel)
	# Each cell ends in a line, and the scrollbar follows the last one.
	columns = sum(1 for x in column_starts if x > left and (x - left) % cell_width == cell_width - 2)
	return Grid(left, top, cell_width, cell_height, columns, panel)


def cell_box(grid: Grid, index: int) -> tuple[int, int, int, int]:
	row, column = divmod(index, grid.columns)
	x = grid.left + column * grid.cell_width
	y = grid.top + row * grid.cell_height
	return x, y, x + grid.cell_width - 2, y + grid.cell_height - 2


def vehicle_pixel(pixel: Colour, panel: Colour) -> bool:
	"""A pixel no unit number, flag or free wagon text draws: text is black anti-aliased onto the panel, so it never
	shows colour or a grey lighter than the panel, and the flag's red is left out."""
	if pixel in FLAG_REDS:
		return False
	return max(pixel) - min(pixel) > 12 or min(pixel) > max(panel) + 12


def find_header_end(cells: list[Image.Image], panel: Colour) -> int:
	"""The first column of the vehicle pictures. The game draws every picture from the same column, so it is the
	leftmost column where several cells show their first vehicle pixel. A cell after a picture wider than its own
	shows that picture's tail at its left edge, which one cell alone never outvotes."""
	firsts: Counter[int] = Counter()
	for cell in cells:
		pixels = cell.load()
		first = next((x for x in range(cell.width) if any(vehicle_pixel(pixels[x, y], panel) for y in range(cell.height))), None)
		if first is not None:
			firsts[first] += 1
	votes = max(1, len(cells) // 10)
	return min(x for x, count in firsts.items() if count >= votes or count == max(firsts.values()))


def empty_like(image: Image.Image, grid: Grid, box: tuple[int, int, int, int], rows: int, first_empty: int, rows_on_screen: int) -> Image.Image:
	"""The box's columns in the lowest empty rows whose dashed tile marks, which a train depot draws every DASH_PERIOD
	pixel rows from the matrix top, fall as they do in the box."""
	row = (box[1] - grid.top) // grid.cell_height
	phased = [r for r in range(first_empty, rows_on_screen - rows + 1) if (r - row) * grid.cell_height % DASH_PERIOD == 0]
	shift = ((phased[-1] if phased else rows_on_screen - rows) - row) * grid.cell_height
	return image.crop((box[0], box[1] + shift, box[2], box[3] + shift))


def lone_header_end(cell: Image.Image, template: Image.Image) -> int:
	"""The picture column of a depot's only vehicle: the start of the first changed columns 2 or more columns past
	its unit number and flag, which a two digit number ends 2 columns before the picture."""
	pixels = cell.load()
	template_pixels = template.load()
	changed = [any(pixels[x, y] != template_pixels[x, y] for y in range(cell.height)) for x in range(cell.width)]
	groups = runs(changed)
	merged = groups[:1]
	for start, end in groups[1:]:
		if start - merged[-1][1] < 2:
			merged[-1] = (merged[-1][0], end)
		else:
			merged.append((start, end))
	if len(merged) < 2:
		raise SystemExit("a depot's only vehicle shows no picture after its unit number")
	return merged[1][0]


def frame_template(region: Image.Image) -> Image.Image:
	"""The matrix frame rows with no vehicle over them: each row in the colour most of it shows."""
	pixels = region.load()
	template = Image.new("RGB", region.size)
	out = template.load()
	for y in range(region.height):
		colour = Counter(pixels[x, y] for x in range(region.width)).most_common(1)[0][0]
		for x in range(region.width):
			out[x, y] = colour
	return template


def stacked(upper: Image.Image, lower: Image.Image) -> Image.Image:
	joined = Image.new("RGB", (upper.width, upper.height + lower.height))
	joined.paste(upper, (0, 0))
	joined.paste(lower, (0, upper.height))
	return joined


def check_cells(image: Image.Image, grid: Grid, kind: str, count: int, header_end: int, first_empty: int, rows_on_screen: int) -> None:
	"""Fails unless each of the first count cells shows a unit number or free wagon mark left of the pictures and, in
	a train depot, the next cell none, so no vehicle the page expects sits in another cell."""
	for k in [*range(count), *([count] if kind == "rail" else [])]:
		left, top, _, bottom = cell_box(grid, k)
		box = (left, top, left + header_end, bottom)
		header = image.crop(box).tobytes()
		marked = header != empty_like(image, grid, box, 1, first_empty, rows_on_screen).tobytes()
		if marked != (k < count):
			raise SystemExit(f"the {kind} depot shot shows {'no' if k < count else 'a'} vehicle in cell {k + 1}, where {count} were built")


def cut_depot(image: Image.Image, kind: str, count: int) -> list[Cut]:
	"""The pictures of the first count vehicles of a depot screenshot, in the window's order.

	A picture wider than its cell runs on over the next one, so each cut reaches to the next vehicle's picture
	column, or to the end of the row when no vehicle follows in it. Where it overlaps the next cell's unit number and
	flag, only pixels text never draws count. A ship or plane with no vehicle below it also keeps what it draws into
	the empty cell there, and in the first row what it draws over the matrix frame."""
	image = image.convert("RGB")
	grid = find_grid(image, kind)
	rows_on_screen = (image.height - grid.top - 120) // grid.cell_height
	# One row past the vehicles stays out of the templates, so the cell after them can be checked against one.
	first_empty = -(-count // grid.columns) + 1
	if first_empty + 2 > rows_on_screen:
		raise SystemExit(f"the {kind} depot shot shows {rows_on_screen} rows, too few for {count} vehicles and an empty row")
	# A ground vehicle's unit number and flag sit side by side, which the gap rule would take for the picture.
	if count == 1 and kind != "rail":
		box = cell_box(grid, 0)
		header_end = lone_header_end(image.crop(box), empty_like(image, grid, box, 1, first_empty, rows_on_screen))
	else:
		header_end = find_header_end([image.crop(cell_box(grid, k)) for k in range(count)], grid.panel)
	check_cells(image, grid, kind, count, header_end, first_empty, rows_on_screen)
	row_end = grid.left + grid.columns * grid.cell_width - 2
	cuts: list[Cut] = []
	for k in range(count):
		left, top, right, _ = cell_box(grid, k)
		followed = k % grid.columns + 1 < grid.columns and k + 1 < count
		end = right + 2 + header_end if followed else row_end
		rows = 2 if kind != "rail" and k + grid.columns >= count else 1
		box = (left + header_end, top, end, top + rows * grid.cell_height - 2)
		region = image.crop(box)
		template = empty_like(image, grid, box, rows, first_empty, rows_on_screen)
		lift = FRAME_ROWS if kind != "rail" and k < grid.columns else 0
		if lift:
			frame = image.crop((box[0], top - lift, box[2], top))
			region = stacked(frame, region)
			template = stacked(frame_template(frame), template)
		# Past its own cell only pixels text never draws count, unless no vehicle follows to draw text there.
		own_width = right + 2 - box[0] if followed else box[2] - box[0]
		cut = cut_region(region, template, own_width, grid.panel)
		cuts.append(Cut(cut.image, cut.top - lift))
	return cuts


def cut_region(region: Image.Image, template: Image.Image, own_width: int, panel: Colour) -> Cut:
	"""The vehicle in a region: what differs from the same region of an empty part of the window, from the region's
	first part to the last one within PART_GAP of it. Past own_width only pixels text never draws count."""
	width, height = region.size
	pixels = region.load()
	template_pixels = template.load()
	mask: list[list[bool]] = []
	for y in range(height):
		changed = [pixels[x, y] != template_pixels[x, y] for x in range(width)]
		mask.append([changed[x] and (x < own_width or vehicle_pixel(pixels[x, y], panel)) for x in range(width)])
	return picture_of(region, mask)


def picture_of(region: Image.Image, mask: list[list[bool]]) -> Cut:
	"""The masked pixels of a region from its first part to the last one within PART_GAP of it, on transparency."""
	width, height = region.size
	pixels = region.load()
	columns = [any(mask[y][x] for y in range(height)) for x in range(width)]
	parts = runs(columns)
	if not parts:
		return Cut(Image.new("RGBA", (1, 1)), 0)
	start, stop = parts[0]
	for part_start, part_end in parts[1:]:
		if part_start - stop >= PART_GAP:
			break
		stop = part_end
	rows = [y for y in range(height) if any(mask[y][start:stop])]
	first_row, last_row = rows[0], rows[-1] + 1
	picture = Image.new("RGBA", (stop - start, last_row - first_row))
	out = picture.load()
	for y in range(first_row, last_row):
		for x in range(start, stop):
			if mask[y][x]:
				out[x - start, y - first_row] = (*pixels[x, y], 255)
	return Cut(picture, first_row)


@dataclass(frozen=True)
class ListRows:
	left: int  # the first column the game draws pictures in
	first_top: int  # the top of the first row's content
	pitch: int
	visible: int
	panel: Colour


def find_list_rows(image: Image.Image) -> ListRows:
	"""The road vehicle list's rows, from the two pixel lines between them in a column right of every picture."""
	pixels = image.load()
	width, height = image.size
	sample = Counter(pixels[x, y] for x in range(width * 3 // 5, width * 9 // 10, 13) for y in range(height // 4, height * 3 // 4, 13))
	panel = sample.most_common(1)[0][0]
	probe = width * 7 // 10
	lines = runs([pixels[probe, y] != panel for y in range(height)])
	# Row lines are 2 pixels in their own shade, unlike the frame around the list, which is 2 pixels too.
	thin = [start for start, end in lines if end - start == 2]
	line_colour = Counter(pixels[probe, y] for y in thin).most_common(1)[0][0]
	separators = [y for y in thin if pixels[probe, y] == line_colour]
	step = pitch(separators)
	matrix_left = probe
	while pixels[matrix_left - 1, separators[0]] == line_colour:
		matrix_left -= 1
	return ListRows(matrix_left, separators[0] - step + 2, step, len(separators) + 1, panel)


def static_template(rows: list[Image.Image], panel: Colour) -> Image.Image:
	"""What nearly every row shows alike, its icon, profit line and row line, with the panel where rows differ. A
	pixel a few vehicles draw over stays static, so they cannot hide it from the rest."""
	template = Image.new("RGB", rows[0].size)
	out = template.load()
	row_bytes = [row.tobytes() for row in rows]
	width, height = template.size
	needed = len(rows) * 9 // 10
	for y in range(height):
		for x in range(width):
			at = (y * width + x) * 3
			colour, seen = Counter(data[at:at + 3] for data in row_bytes).most_common(1)[0]
			out[x, y] = tuple(colour) if seen >= needed else panel
	return template


def text_left(template: Image.Image, panel: Colour) -> int:
	"""The first column of the profit line, where the game starts the picture: the second group of columns the
	template draws in, after the profit icon."""
	pixels = template.load()
	width, height = template.size
	used = [any(pixels[x, y] != panel for y in range(height)) for x in range(width)]
	groups = runs(used)
	merged = [groups[0]]
	for start, end in groups[1:]:
		if start - merged[-1][1] < 4:
			merged[-1] = (merged[-1][0], end)
		else:
			merged.append((start, end))
	return merged[1][0]


def list_rows(page: Image.Image, count: int, at_start: bool) -> tuple[int, ListRows, list[Image.Image]]:
	"""The index of the first vehicle a list page shows, its layout and its rows."""
	layout = find_list_rows(page)
	shown = min(count, layout.visible)
	rows: list[Image.Image] = []
	for k in range(shown):
		# The game draws from the row line's last pixel row, and the static template takes the line.
		top = layout.first_top - 1 + k * layout.pitch
		rows.append(page.crop((layout.left, top, layout.left + LIST_SPAN, top + layout.pitch - 1)))
	# The first row starts under the list's frame instead of a row line, so its frame pixels take the line's colour.
	if len(rows) > 1:
		first_pixels = rows[0].load()
		frame = Counter(first_pixels[x, 0] for x in range(rows[0].width)).most_common(1)[0][0]
		line_pixels = rows[1].load()
		line = Counter(line_pixels[x, 0] for x in range(rows[1].width)).most_common(1)[0][0]
		for x in range(rows[0].width):
			if first_pixels[x, 0] == frame:
				first_pixels[x, 0] = line
	return (0 if at_start else count - shown), layout, rows


def cut_list(first_page: Image.Image, last_page: Image.Image, count: int) -> list[Cut]:
	"""The pictures of the count road vehicles of the list scrolled to its start and to its end, in unit order. Rows
	both pages show must cut alike, so a page that scrolled short or past fails."""
	pages = [list_rows(first_page.convert("RGB"), count, True), list_rows(last_page.convert("RGB"), count, False)]
	# Both pages' rows together, since the vehicles of one page alone can share a pixel and hide it.
	every_row = [row for _, _, rows in pages for row in rows]
	panel = pages[0][1].panel
	template = static_template(every_row, panel)
	# Under the row line, which spans every column.
	start = text_left(template.crop((0, 1, template.width, template.height)), panel) - 1
	template_part = template.crop((start, 0, template.width, template.height))
	cuts: list[Cut] = []
	for first_shown, _, rows in pages:
		for k, row in enumerate(rows):
			index = first_shown + k
			if index > len(cuts):
				break
			region = row.crop((start, 0, row.width, row.height))
			cut = cut_region(region, template_part, region.width, panel)
			if index == len(cuts):
				cuts.append(cut)
			elif cut.image.tobytes() != cuts[index].image.tobytes() or cut.top != cuts[index].top:
				raise SystemExit(f"the road vehicle list's last page shows another vehicle in row {index + 1} than its first")
	if len(cuts) != count:
		raise SystemExit(f"the road vehicle list shots show {len(cuts)} of {count} vehicles")
	return cuts
