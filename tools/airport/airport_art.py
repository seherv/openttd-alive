# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Generated art for the modular airport: guides, drawings, polish and the cut into sprites (docs/sets-airport.md).

  uv run airport_art.py guide
  OPENROUTER_KEY_FILE=<file> uv run airport_art.py draw <sheet|all> <count> <work dir>
  uv run airport_art.py pick <sheet> <picture>
  OPENROUTER_KEY_FILE=<file> uv run airport_art.py polish <sheet> <tries> <work dir>
  uv run airport_art.py check <sheet> <drawing> <polished picture>
  uv run airport_art.py cut

`guide` writes each sheet's art/airport/<sheet>/mockup.png. `draw` sends a sheet's mockup at 8x with the quarter
style picture to DRAW_MODEL and writes <work dir>/airport/<sheet>_<n>.png. A sheet with a master also sends that
master's pick mirrored, cropped to a piece when its `Master` names one, so its sides match. `all` draws every building sheet without
a master.
`pick` copies a drawing to art/airport/<sheet>/picked.png. `polish` is an optional step for a sheet that needs it.
POLISH_MODEL redraws the pick with richer surfaces until a try keeps its outline, magenta and colours. `polish` copies
that try to polished.png, which the cut takes over the pick. A sheet with a master also sends the master's polish
mirrored, so the master is polished first. `check` runs those tests on any pair. `cut` cuts every
building sheet together, so each material takes one tone on all of them. It writes art/airport/<sheet>/sprites.png and sprites.json, each
sprite's place on the sheet and its offsets from its tile's north corner at ground, and preview_2x.png. AIRPORT_ART
names another folder for art/airport, for trials that leave the picks alone.
"""
import json
import os
import shutil
from dataclasses import dataclass
from enum import IntEnum
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS / "industrysets"))

import gemini_api  # noqa: E402
import gemini_cut  # noqa: E402
import quarter_tiles  # noqa: E402
from airport_pieces import BUILDING_PROMPT, POLISH_MATCH, POLISH_PROMPT, SCALE, SHEETS, STAND_SIDES, Frame, Master, Piece, Sheet  # noqa: E402

ROOT = TOOLS.parent
ART = Path(os.environ.get("AIRPORT_ART", ROOT / "art" / "airport"))
# Seedream draws the buildings, since it keeps to the guide's outlines where Gemini overdraws by a fifth or more.
# Gemini can polish a pick, adding shading, plank lines and reflections. The paving is code-drawn (airport_paving.py).
DRAW_MODEL = gemini_api.SEEDREAM
POLISH_MODEL = gemini_api.GEMINI
STYLE = ROOT / "art" / "quarters" / "by_age" / "try_1.png"
# The style picture's concrete warehouse alone, a house roof in its corner blanked, since Gemini copies whatever it is shown.
STYLE_CROP = (170, 10, 1360, 580)
STYLE_BLANK = (570, 420, 1190, 570)
PALETTE_SHEET = ROOT / "art" / "bugfarm" / "bugfarm_sprites.png"
# How far below its guide shape a piece keeps Gemini's pixels, so a drawn shadow or ground strip drops out.
BOTTOM_REACH = 2
# The room kept round a master's piece when it is cropped, as a share of the piece's width.
MASTER_MARGIN = 0.08
# Loose bits of a neighbour's outline smaller than this many pixels are dropped from a cut piece.
SPECK = 6
# Glass, the sea green ramp, used by nothing else on a building, so the engine can light it at night by slot.
GLASS = list(range(96, 104))
COMPANY = list(gemini_cut.COMPANY)
# Every other slot a building can use: dark greys for lines and wheels, creams, tans, yellows, oranges, browns, brick
# reds and the grass greens outside the glass ramp. Out: the light greys, which belong to pale neutrals alone, the
# bright reds and pinks, which turned clay roofs candy pink and white ones peach, and the blues, purples, placeholders
# and animated colours.
BUILDING_SLOTS = [*range(1, 10), *range(24, 40), *range(50, 80), *(set(gemini_cut.GRASS_GREENS) - set(GLASS)), *range(104, 128), *range(192, 198)]
# White steel and other pale neutral surfaces, dark to light: the light greys under the warm white and pure white.
# Mapped by lightness and grained along this ramp, so a lit roof mixes the two whites and a shaded slope steps one
# light grey down. The cream ramp 35 to 39 here made every roof read as sand.
WHITES = [10, 11, 12, 13, 14, 169, 15]
# Pale neutral surfaces under MATCH_BASE_SET: the grays that hold toned lightness 50 to 77.5, so a lit face and its
# shade stay two or three slots apart. On WHITES both clamped to slot 10.
BASE_GREYS = [7, 8, 9, 10, 11, 12]
# Lab hues (degrees) and least chroma of glass: teal and sea green to cyan. Bluer greys stay plain material.
GLASS_HUES = (150.0, 255.0)
GLASS_CHROMA = 10.0
# Dark plum company shade: Lab lightness under this, chroma over this, hue in this range. Pure blue sits at 306, so its
# blend into a dark edge stays out. Plum fainter than COMPANY_DARK_ALONE counts only within COMPANY_DARK_REACH pixels
# of bright magenta, since away from it that is mostly a grey with a purple cast.
COMPANY_DARK_LIGHTNESS = 45.0
COMPANY_DARK_CHROMA = 12.0
COMPANY_DARK_ALONE = 25.0
COMPANY_DARK_REACH = 2
COMPANY_DARK_HUES = (312.0, 355.0)
# Least chroma of a warm material (creams, ochres, wood, brick), and its hues.
WARM_CHROMA = 15.0
WARM_HUES = (20.0, 110.0)
# Neutral surfaces lighter than this are white steel and its shade, mapped onto WHITES. Darker neutrals are lines.
NEUTRAL_FLOOR = 50.0
# How much of a sheet's lightness gap to the shared tone is closed. Part of the gap is the sheet's mix of lit and
# shaded faces, not a different tone.
LIGHTNESS_SHARE = 0.5
# Fewer pixels of a material than this on a sheet leave it out of the shared tone and unshifted.
TONE_MIN_PIXELS = 40
# The most a material's hue may move in Lab a and b. A sheet whose warm parts are ochre where the others' are clay
# roofs would otherwise turn salmon: matching nudges a tone, never recolours a material.
TONE_HUE_LIMIT = 6.0
# Tone pieces toward the base set's range (gemini_cut.toned), pale neutrals onto BASE_GREYS, and grain with the narrow
# flat test. The port pieces turn it on.
MATCH_BASE_SET = False
# A polish is refused when its background strays from pure blue on more than 5% of the drawing's, when its outline
# overlaps the drawing's less than this, or when its magenta area changes size beyond these bounds or moves.
POLISH_BLUE = 0.95
POLISH_OVERLAP = 0.95
POLISH_COMPANY_SHARE = (0.85, 1.15)
POLISH_COMPANY_PLACE = 0.8
# A drawing with magenta on less of its shape than this has too little for the share and place to mean anything.
POLISH_COMPANY_LEAST = 0.01
# Or, at half game scale, when more than POLISH_CHANGED of the pixels not magenta in the drawing move more than a Lab
# step that recolours a part (a green tower, pink roofs, a container painted magenta), or more than POLISH_GREYED
# of them lose their colour (a sand pad gone concrete). The tests above cover the drawing's magenta, since shading
# it is what a crane polish is for.
POLISH_COLOUR_STEP = 25.0
POLISH_CHANGED = 0.10
POLISH_GREY_CHROMA = 8.0
POLISH_GREYED = 0.03
# The least share of company colour and of glass a jet bridge's pixels need, below which the cut warns.
BRIDGE_LEAST = 0.05
# Steps along a terminal's row, in game units, at which a pixel hidden by its bridge or tower is looked up on its own wall.
FILL_STEPS = [step for k in range(1, 9) for step in (2 * k, -2 * k)]

Sprite = tuple[np.ndarray, int, int]


def palette() -> np.ndarray:
	colours = Image.open(PALETTE_SHEET).getpalette()
	if colours is None:
		raise SystemExit(f"{PALETTE_SHEET} has no palette")
	return np.array(colours[:768]).reshape(256, 3)


def mockup_path(sheet: str) -> Path:
	return ART / sheet / "mockup.png"


def guide_all() -> None:
	for name, sheet in SHEETS.items():
		folder = ART / name
		folder.mkdir(parents=True, exist_ok=True)
		sheet.scene().save(mockup_path(name))


def style() -> Image.Image:
	picture = Image.open(STYLE).convert("RGB").crop(STYLE_CROP)
	ImageDraw.Draw(picture).rectangle(STYLE_BLANK, fill=(0, 0, 255))
	return picture


def source_picture(name: str) -> Path:
	"""The picture a sheet is cut from: its polish when it has one, else its pick."""
	polished = ART / name / "polished.png"
	return polished if polished.exists() else ART / name / "picked.png"


def master_picture(master: Master) -> Image.Image:
	"""The master sheet's pick, cropped to its piece's guide box with a margin when it names one, mirrored."""
	source = source_picture(master.sheet)
	if not source.exists():
		raise SystemExit(f"pick {master.sheet} first, its pick is this sheet's master")
	picture = Image.open(source).convert("RGB")
	if master.piece is not None:
		sheet = SHEETS[master.sheet]
		piece = next((piece for piece in sheet.pieces if piece.name == master.piece), None)
		box = sheet.layer(piece).getbbox() if piece is not None else None
		if box is None:
			raise SystemExit(f"{master.piece} draws nothing on {master.sheet}'s guide")
		scale = picture.width / sheet.size[0]
		left, top, right, bottom = (edge * scale for edge in box)
		margin = MASTER_MARGIN * (right - left)
		picture = picture.crop((round(left - margin), round(top - margin), round(right + margin), round(bottom + margin)))
	return ImageOps.mirror(picture)


def sheet_names(name: str) -> list[str]:
	"""The sheet named, or for "all" every building sheet drawn without a master, since the others draw from their
	master's pick, which must be picked first."""
	if name == "all":
		return [sheet for sheet in SHEETS if SHEETS[sheet].master is None]
	if name not in SHEETS:
		raise SystemExit(f"no sheet {name}, nor all")
	return [name]


def next_free(folder: Path, stem: str) -> int:
	taken = [int(path.stem.rsplit("_", 1)[1]) for path in folder.glob(f"{stem}_[0-9]*.png")]
	return max(taken, default=-1) + 1


def draw(name: str, count: int, work: Path) -> None:
	"""Draws count tries of the sheet from its guide to <work>/airport/<sheet>_<n>.png."""
	sheet = SHEETS[name]
	mockup = sheet.scene()
	reference = mockup.resize((mockup.width * SCALE, mockup.height * SCALE), Image.Resampling.NEAREST)
	prompt = BUILDING_PROMPT.format(subject=sheet.subject, pieces=sheet.text)
	images = [reference, style()]
	if sheet.master is not None:
		prompt += "\n\n" + sheet.master.text
		images.append(master_picture(sheet.master))
	out = work / "airport"
	first = next_free(out, name)
	guide = np.any(masks(sheet), 0)
	for n in range(first, first + count):
		try:
			picture = gemini_api.redraw(prompt, images, out / f"{name}_{n}.png", work / "gemini_ledger.jsonl",
				sheet.aspect, "2K", DRAW_MODEL)
		except gemini_api.NoPicture as refusal:
			print(f"  {refusal}")
			continue
		drawn = ~background(scaled(picture, (guide.shape[1], guide.shape[0])))
		print(f"  overlap with the guide {(guide & drawn).sum() / (guide | drawn).sum():.3f}, area {drawn.sum() / guide.sum():.2f}")


def pick(name: str, picture: Path) -> None:
	"""Takes a drawing as the sheet's source and drops any polish of the one before."""
	shutil.copy(picture, ART / name / "picked.png")
	(ART / name / "polished.png").unlink(missing_ok=True)


def background(rgb: np.ndarray) -> np.ndarray:
	return (rgb[..., 2] > 150) & (rgb[..., 0] < 90) & (rgb[..., 1] < 90)


def magenta(rgb: np.ndarray) -> np.ndarray:
	"""Company paint: bright magenta by its channels, and its dark plum shades by Lab hue. The channel test misses
	those, and the cut then turned them into dark specks along company edges."""
	r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
	bright = (r - g > 60) & (b - g > 60) & (r > 0.55 * b)
	lab = gemini_cut.to_lab(rgb)
	chroma = np.hypot(lab[..., 1], lab[..., 2])
	hue = np.degrees(np.arctan2(lab[..., 2], lab[..., 1])) % 360
	dark = (lab[..., 0] < COMPANY_DARK_LIGHTNESS) & (chroma > COMPANY_DARK_CHROMA) & (hue > COMPANY_DARK_HUES[0]) & (hue < COMPANY_DARK_HUES[1])
	near_bright = gemini_cut.grow(bright, COMPANY_DARK_REACH)
	return bright | (dark & ((chroma > COMPANY_DARK_ALONE) | near_bright))


def scaled(picture: Path, size: tuple[int, int]) -> np.ndarray:
	return np.asarray(Image.open(picture).convert("RGB").resize(size, Image.Resampling.BOX)).astype(float)


def polish_faults(sheet: Sheet, source: Path, polished: Path) -> list[str]:
	"""What a polished picture broke of its drawing, empty when it can stand in for it. The thresholds sit between the
	pictures judged good and bad in the trial (docs/sets-airport.md Polish checks)."""
	big = (sheet.size[0] * 2, sheet.size[1] * 2)
	before, after = scaled(source, big), scaled(polished, big)
	faults = []
	blue_kept = (np.abs(after - (0, 0, 255)).max(2) <= 40)[background(before)].mean()
	if not blue_kept >= POLISH_BLUE:
		faults.append(f"background off pure blue on {1 - blue_kept:.0%}")
	shape_before, shape_after = ~background(before), ~background(after)
	overlap = (shape_before & shape_after).sum() / (shape_before | shape_after).sum()
	if overlap < POLISH_OVERLAP:
		faults.append(f"outline overlap {overlap:.3f}")
	company_before, company_after = magenta(before), magenta(after)
	company_least = POLISH_COMPANY_LEAST * shape_before.sum()
	if company_before.sum() < company_least and company_after.sum() >= company_least:
		faults.append("magenta added")
	if company_before.sum() >= company_least:
		share = company_after.sum() / company_before.sum()
		place = (company_before & company_after).sum() / (company_before | company_after).sum()
		if not POLISH_COMPANY_SHARE[0] <= share <= POLISH_COMPANY_SHARE[1] or place < POLISH_COMPANY_PLACE:
			faults.append(f"magenta area {share:.2f} of the drawing's, {place:.2f} in place")
	small = (sheet.size[0] // 2, sheet.size[1] // 2)
	before, after = scaled(source, small), scaled(polished, small)
	drawn = ~background(before) & ~background(after) & ~magenta(before)
	lab_before, lab_after = gemini_cut.to_lab(before[drawn]), gemini_cut.to_lab(after[drawn])
	changed = (np.linalg.norm(lab_after - lab_before, axis=1) > POLISH_COLOUR_STEP).mean()
	if changed > POLISH_CHANGED:
		faults.append(f"colour changed on {changed:.0%}")
	greyed = ((np.hypot(*lab_before[:, 1:].T) >= WARM_CHROMA) & (np.hypot(*lab_after[:, 1:].T) < POLISH_GREY_CHROMA)).mean()
	if greyed > POLISH_GREYED:
		faults.append(f"colour gone grey on {greyed:.0%}")
	return faults


def polish(name: str, tries: int, work: Path) -> None:
	"""Polishes the sheet's pick until a try passes polish_faults, at most tries times, and takes the first that passes
	as its polished.png. A sheet with a master also sends the master's polish mirrored, so polish the master first."""
	sheet = SHEETS[name]
	source = ART / name / "picked.png"
	prompt = POLISH_PROMPT
	images = [Image.open(source).convert("RGB"), style()]
	if sheet.master is not None:
		if not (ART / sheet.master.sheet / "polished.png").exists():
			raise SystemExit(f"{name}: polish {sheet.master.sheet} first, its polish is this sheet's match")
		prompt += "\n\n" + POLISH_MATCH
		images.append(master_picture(sheet.master))
	out = work / "airport"
	first = next_free(out, f"{name}_polish")
	for n in range(first, first + tries):
		polished = out / f"{name}_polish_{n}.png"
		try:
			gemini_api.redraw(prompt, images, polished, work / "gemini_ledger.jsonl", sheet.aspect, "2K", POLISH_MODEL)
		except gemini_api.NoPicture as error:
			print(f"{name}: try {n} refused: {error}")
			continue
		faults = polish_faults(sheet, source, polished)
		if not faults:
			shutil.copy(polished, ART / name / "polished.png")
			print(f"{name}: took {polished.name}")
			return
		print(f"{name}: {polished.name} refused: {', '.join(faults)}")
	raise SystemExit(f"{name}: no polish passed in {tries} tries, the cut keeps what it had")


def masks(sheet: Sheet) -> list[np.ndarray]:
	return [np.asarray(sheet.layer(piece))[..., 3] > 0 for piece in sheet.pieces]


def groups(sheet: Sheet) -> dict[str, list[int]]:
	"""Each group's pieces, as indices into the sheet's piece list."""
	out: dict[str, list[int]] = {}
	for n, piece in enumerate(sheet.pieces):
		out.setdefault(piece.group, []).append(n)
	return out


def registered(sheet: Sheet, piece_masks: list[np.ndarray]) -> tuple[np.ndarray, dict[str, tuple[quarter_tiles.Grid, quarter_tiles.Grid]]]:
	"""The picked picture's pixels and each group's sampling grid on it."""
	picture = source_picture(sheet.name)
	source = np.asarray(Image.open(picture).convert("RGB")).astype(float)
	grids = gemini_cut.fit_grid(picture, (sheet.size[1], sheet.size[0]))
	by_group = groups(sheet)
	group_masks = [np.any([piece_masks[n] for n in members], 0) for members in by_group.values()]
	fitted = quarter_tiles.register(~quarter_tiles.bluish(source), grids, group_masks)
	return source, dict(zip(by_group, fitted))


class Material(IntEnum):
	"""What a building pixel is made of, for the cut's slot choice and the tone matching across sheets."""

	OTHER = 0
	NEUTRAL = 1
	WARM = 2
	COMPANY = 3
	GLASS = 4


@dataclass
class Group:
	"""A group's pixels sampled on its registered grid: Lab colours, which are drawn, and their materials."""

	members: list[int]
	mask: np.ndarray
	lab: np.ndarray
	drawn: np.ndarray
	material: np.ndarray


@dataclass
class Sampled:
	"""A building sheet's picked picture sampled per group, before the tones are matched and the palette is chosen."""

	sheet: Sheet
	piece_masks: list[np.ndarray]
	groups: dict[str, Group]


Tones = dict[Material, np.ndarray]


def materials(rgb: np.ndarray, lab: np.ndarray) -> np.ndarray:
	"""Each pixel's material: magenta is company colour, teal to cyan glass, then pale neutrals and warm hues."""
	chroma = np.hypot(lab[..., 1], lab[..., 2])
	hue = np.degrees(np.arctan2(lab[..., 2], lab[..., 1])) % 360
	company = magenta(rgb)
	glass = ~company & (chroma > GLASS_CHROMA) & (hue >= GLASS_HUES[0]) & (hue <= GLASS_HUES[1])
	plain = ~company & ~glass
	out = np.full(rgb.shape[:2], Material.OTHER, np.uint8)
	out[plain & (chroma < WARM_CHROMA) & (lab[..., 0] >= NEUTRAL_FLOOR)] = Material.NEUTRAL
	out[plain & (chroma >= WARM_CHROMA) & (hue >= WARM_HUES[0]) & (hue < WARM_HUES[1])] = Material.WARM
	out[company] = Material.COMPANY
	out[glass] = Material.GLASS
	return out


def sample_group(source: np.ndarray, grids: tuple[quarter_tiles.Grid, quarter_tiles.Grid], sheet: Sheet, members: list[int], mask: np.ndarray) -> Group:
	raw = quarter_tiles.sample(source, *grids, (sheet.size[1], sheet.size[0]))
	background = quarter_tiles.bluish(raw) | ~gemini_cut.grow(mask, quarter_tiles.REACH)
	background |= ~quarter_tiles.touching(~background, mask)
	background |= below(mask)
	clean = gemini_cut.smooth(gemini_cut.dehalo(raw, background))
	lab = gemini_cut.to_lab(clean)
	return Group(members, mask, lab, ~background, materials(clean, lab))


def sample_sheet(sheet: Sheet) -> Sampled:
	piece_masks = masks(sheet)
	source, grids = registered(sheet, piece_masks)
	out = {}
	for group, members in groups(sheet).items():
		group_mask = np.any([piece_masks[n] for n in members], 0)
		out[group] = sample_group(source, grids[group], sheet, members, group_mask)
	return Sampled(sheet, piece_masks, out)


def sheet_tones(sampled: Sampled) -> Tones:
	"""Each material's mean Lab colour on the sheet, for the materials it shows enough of."""
	out = {}
	for material in Material:
		if material == Material.OTHER:
			continue
		pixels = [group.lab[group.drawn & (group.material == material)] for group in sampled.groups.values()]
		joined = np.concatenate(pixels)
		if len(joined) >= TONE_MIN_PIXELS:
			out[material] = joined.mean(0)
	return out


def shared_tones(sheets: list[Tones]) -> Tones:
	"""Each material's tone across sheets, every sheet counted once whatever its size."""
	out = {}
	for material in Material:
		means = [tones[material] for tones in sheets if material in tones]
		if means:
			out[material] = np.mean(means, 0)
	return out


def matched(group: Group, own: Tones, shared: Tones) -> np.ndarray:
	"""The group's Lab colours with each material moved from the sheet's tone to the shared one."""
	lab = group.lab.copy()
	for material, tone in own.items():
		shift = shared[material] - tone
		shift[0] *= LIGHTNESS_SHARE
		shift[1:] = np.clip(shift[1:], -TONE_HUE_LIMIT, TONE_HUE_LIMIT)
		lab[group.material == material] += shift
	return lab


def by_lightness(lightness: np.ndarray, colours: np.ndarray, ramp: list[int]) -> np.ndarray:
	"""The ramp slot nearest each lightness, so a keyed part keeps its light and shade on the ramp."""
	ramp_lightness = gemini_cut.to_lab(colours[ramp].astype(float))[:, 0]
	return np.array(ramp, np.uint8)[np.abs(lightness[:, None] - ramp_lightness[None, :]).argmin(1)]


def group_pixels(group: Group, own: Tones, shared: Tones, colours: np.ndarray) -> np.ndarray:
	"""The group in palette indices, 0 off it: company colour, glass and white each by lightness on their own ramp, the
	rest on BUILDING_SLOTS. Each part is grained apart, so grain never steps a pixel out of its part's slots.

	Under MATCH_BASE_SET white and the rest read toned colours and white maps onto BASE_GREYS. Company colour and
	glass keep the picture's light, since their ramps already hold the base set's range."""
	lab = matched(group, own, shared)
	lab_toned = gemini_cut.toned(lab) if MATCH_BASE_SET else lab
	ramps = {Material.COMPANY: COMPANY, Material.GLASS: GLASS, Material.NEUTRAL: BASE_GREYS if MATCH_BASE_SET else WHITES}
	shares = {} if MATCH_BASE_SET else {Material.NEUTRAL: gemini_cut.WHITE_GRAIN}
	out = np.zeros(group.drawn.shape, np.uint8)
	plain = group.drawn.copy()
	for seed, (material, ramp) in enumerate(ramps.items()):
		part = group.drawn & (group.material == material)
		plain &= ~part
		indices = np.zeros_like(out)
		lightness = lab_toned[part, 0] if material == Material.NEUTRAL else lab[part, 0]
		indices[part] = by_lightness(lightness, colours, ramp)
		share = shares.get(material, gemini_cut.GRAIN_SHARE)
		steps = gemini_cut.ramp_steps(ramp)
		out[part] = gemini_cut.grain(indices, colours, ramp, share, seed, steps, narrow=MATCH_BASE_SET)[part]
	indices = np.zeros_like(out)
	indices[plain] = gemini_cut.nearest(np.clip(gemini_cut.from_lab(lab_toned[plain]), 0, 255), colours, BUILDING_SLOTS)
	out[plain] = gemini_cut.grain(indices, colours, BUILDING_SLOTS, seed=len(ramps), narrow=MATCH_BASE_SET)[plain]
	return out


def below(mask: np.ndarray) -> np.ndarray:
	"""Pixels lower than the guide shape's bottom in their column, or in a column it misses."""
	grown = gemini_cut.grow(mask, BOTTOM_REACH)
	rows = np.arange(mask.shape[0])[:, None]
	bottom = np.where(grown.any(0), grown.shape[0] - 1 - np.argmax(grown[::-1], 0), -1)
	return rows > bottom[None, :]


def owners(drawn: np.ndarray, piece_masks: list[np.ndarray], depths: list[float]) -> np.ndarray:
	"""Which piece each drawn pixel belongs to, -1 for none: inside the guide shapes the front-most piece covering it,
	else the nearest shape, as gemini_cut.owners does for tiles."""
	distance = np.full((len(piece_masks), *drawn.shape), np.inf)
	for n, mask in enumerate(piece_masks):
		reached = mask.copy()
		for step in range(64):
			distance[n][reached & np.isinf(distance[n])] = step
			if reached.all():
				break
			reached = gemini_cut.grow(reached)
	inside = distance == 0
	front = np.where(inside, np.array(depths)[:, None, None], -np.inf).argmax(0)
	nearest = distance.argmin(0)
	out = np.where(inside.any(0), front, nearest)
	return np.where(drawn & np.isfinite(distance).any(0), out, -1)


def row_shift(piece: Piece, step: float) -> tuple[int, int]:
	"""The screen shift of a step along a terminal's row."""
	side = piece.name.split("_")[1]
	along_x = Frame(side, piece.tile).along_x
	return (-2 * round(step), round(step)) if along_x else (2 * round(step), round(step))


def fill_hidden(indices: np.ndarray, owner: np.ndarray, n: int, mask: np.ndarray, piece: Piece) -> np.ndarray:
	"""A terminal tile's pixels with those its bridge or tower hides taken from its own wall or roof further along the
	row, so the tile stands whole without them."""
	mine = owner == n
	out = np.where(mine, indices, 0)
	hidden = mask & ~mine
	for step in FILL_STEPS:
		dx, dy = row_shift(piece, step)
		source_mine = np.roll(np.roll(mine, dy, 0), dx, 1)
		source = np.roll(np.roll(out, dy, 0), dx, 1)
		take = hidden & source_mine & (out == 0)
		out[take] = source[take]
		hidden &= ~take
	return out


def despeckle(indices: np.ndarray) -> np.ndarray:
	"""Clears each 8-connected run of drawn pixels smaller than SPECK."""
	out = indices.copy()
	seen = np.zeros(indices.shape, bool)
	height, width = indices.shape
	for start in zip(*np.nonzero(indices)):
		if seen[start]:
			continue
		seen[start] = True
		run, stack = [start], [start]
		while stack:
			y, x = stack.pop()
			for ny in range(max(y - 1, 0), min(y + 2, height)):
				for nx in range(max(x - 1, 0), min(x + 2, width)):
					if indices[ny, nx] and not seen[ny, nx]:
						seen[ny, nx] = True
						run.append((ny, nx))
						stack.append((ny, nx))
		if len(run) < SPECK:
			out[tuple(np.array(run).T)] = 0
	return out


def sprite(indices_raw: np.ndarray, corner: tuple[float, float]) -> Sprite:
	"""The drawn pixels' bounding box, specks dropped, and its offsets from the tile's north corner."""
	indices = despeckle(indices_raw)
	ys, xs = np.nonzero(indices)
	if len(ys) == 0:
		raise SystemExit("a piece cut to nothing, so the picture missed its guide shape")
	top, left = ys.min(), xs.min()
	cell = indices[top:ys.max() + 1, left:xs.max() + 1]
	return cell, int(left - corner[0]), int(top - corner[1])


def cut_buildings(sampled: Sampled, own: Tones, shared: Tones, colours: np.ndarray) -> dict[str, Sprite]:
	sheet, piece_masks = sampled.sheet, sampled.piece_masks
	out: dict[str, Sprite] = {}
	for group in sampled.groups.values():
		members = group.members
		indices = group_pixels(group, own, shared, colours)
		claims = [gemini_cut.grow(piece_masks[n], sheet.pieces[n].reach) for n in members]
		owner = owners(indices != 0, claims, [sheet.pieces[n].depth for n in members])
		for k, n in enumerate(members):
			piece = sheet.pieces[n]
			if piece.name.startswith("terminal_"):
				pixels = fill_hidden(indices, owner, k, piece_masks[n], piece)
			else:
				pixels = np.where(owner == k, indices, 0)
			out[piece.name] = sprite(pixels, sheet.corner(piece.tile))
	return out


def terminal_cells(cut: dict[str, Sprite]) -> dict[str, Sprite]:
	"""The shipped terminal pieces of a terminal sheet: per stand side the middle tile, the end tile nearer the camera,
	the tower on that end and the middle tile's jet bridge."""
	out = {}
	for side in STAND_SIDES:
		if f"terminal_{side}_1" not in cut:
			continue
		out[f"terminal_{side}"] = cut[f"terminal_{side}_1"]
		out[f"terminal_end_{side}"] = cut[f"terminal_{side}_2"]
		out[f"tower_{side}"] = cut[f"tower_{side}"]
		out[f"jet_bridge_{side}"] = cut[f"jet_bridge_{side}_1"]
	return out


def write_sheet(name: str, sprites: dict[str, Sprite], colours: np.ndarray) -> None:
	"""The cut sprites side by side on one sheet, with their places and offsets in sprites.json."""
	gap = 4
	width = sum(cell.shape[1] for cell, _, _ in sprites.values()) + gap * (len(sprites) + 1)
	height = max(cell.shape[0] for cell, _, _ in sprites.values()) + 2 * gap
	canvas = np.zeros((height, width), np.uint8)
	layout = {}
	x = gap
	for piece, (cell, xoffs, yoffs) in sprites.items():
		canvas[gap:gap + cell.shape[0], x:x + cell.shape[1]] = cell
		layout[piece] = [x, gap, cell.shape[1], cell.shape[0], xoffs, yoffs]
		x += cell.shape[1] + gap
	gemini_cut.save(canvas, colours, ART / name / "sprites.png")
	(ART / name / "sprites.json").write_text(json.dumps(layout, indent=1) + "\n")
	gemini_cut.save(canvas, colours, ART / name / "preview_2x.png", 2)


def load(name: str) -> dict[str, Sprite]:
	"""A sheet's cut sprites, as palette indices with their offsets."""
	folder = ART / name
	sheet = np.asarray(Image.open(folder / "sprites.png"))
	layout = json.loads((folder / "sprites.json").read_text())
	return {piece: (sheet[y:y + h, x:x + w], xoffs, yoffs) for piece, (x, y, w, h, xoffs, yoffs) in layout.items()}


def report(name: str, sprites: dict[str, Sprite], colours: np.ndarray) -> None:
	"""Prints each sprite's size, offsets and share of company colour and glass, then writes the sheet."""
	for piece, (cell, xoffs, yoffs) in sprites.items():
		drawn = max(int((cell != 0).sum()), 1)
		company = np.isin(cell, COMPANY).sum() / drawn
		glass = np.isin(cell, GLASS).sum() / drawn
		print(f"{piece}: {cell.shape[1]}x{cell.shape[0]} at ({xoffs}, {yoffs}), company {company:.0%}, glass {glass:.0%}")
		if piece.startswith("jet_bridge") and (company < BRIDGE_LEAST or glass < BRIDGE_LEAST):
			print(f"  warning: {piece} is not both company coloured and glazed, so it reads as a plain box")
	write_sheet(name, sprites, colours)


def cut_all_buildings() -> None:
	"""Cuts every building sheet, each material moved to one tone shared by all of them, since each sheet is a separate
	picture whose tones differ a little."""
	colours = palette()
	sampled = {name: sample_sheet(sheet) for name, sheet in SHEETS.items()}
	own = {name: sheet_tones(sheet) for name, sheet in sampled.items()}
	shared = shared_tones(list(own.values()))
	for name, tones in own.items():
		gaps = {material.name.lower(): shared[material] - tone for material, tone in tones.items()}
		print(f"{name} tone gaps to the shared tone in Lab: " + ", ".join(f"{material} {l:+.0f} {a:+.0f} {b:+.0f}" for material, (l, a, b) in gaps.items()))
	for name, sheet in sampled.items():
		sprites = cut_buildings(sheet, own[name], shared, colours)
		if name.startswith("terminal"):
			sprites = terminal_cells(sprites)
		if sheet.sheet.ships:
			sprites = {piece: sprites[piece] for piece in sheet.sheet.ships}
		print(name)
		report(name, sprites, colours)


def main() -> None:
	command = sys.argv[1] if len(sys.argv) > 1 else ""
	if command == "guide":
		guide_all()
	elif command == "draw":
		for name in sheet_names(sys.argv[2]):
			draw(name, int(sys.argv[3]), Path(sys.argv[4]))
		if sys.argv[2] == "all":
			followers = [name for name, sheet in SHEETS.items() if sheet.master is not None]
			print(f"Pick these, then draw {', '.join(followers)}, which copy their picks.")
	elif command == "polish" and sys.argv[2] in SHEETS:
		polish(sys.argv[2], int(sys.argv[3]), Path(sys.argv[4]))
	elif command == "check":
		faults = polish_faults(SHEETS[sys.argv[2]], Path(sys.argv[3]), Path(sys.argv[4]))
		print(", ".join(faults) or "passes")
	elif command == "pick":
		pick(sys.argv[2], Path(sys.argv[3]))
	elif command == "cut" and len(sys.argv) == 2:
		cut_all_buildings()
	else:
		raise SystemExit("usage: guide, draw <sheet|all> <count> <work dir>, pick <sheet> <picture>, polish <sheet> <tries> <work dir>, check <sheet> <drawing> <polish>, cut")


if __name__ == "__main__":
	main()
