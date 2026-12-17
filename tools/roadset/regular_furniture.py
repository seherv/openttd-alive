"""Stop furniture drawn regular from Gemini's pictures, and the checks that a cut piece is.

Gemini shades one face of a box unevenly, wobbles its outline and draws one copy of a part lighter than the next. A cut
that maps its pixels one by one gave a two-tone roof, shapeless bollards and shed backs and a jagged dotted line (user,
2026-12-02). So each sketched box keeps its sketched outline, and each face is drawn in one colour, the median over
every picture of that face, with Gemini's own drawing kept only on the faces that carry a picture or a door. A face
without a picture takes a lit top row and a dark bottom row, a roof a lit front rim, so a box of flat faces reads as a
box (user, 2026-12-02). The lay-by cut (bay_sprites.py) and the yard cut (yard_sprites.py) both draw their furniture
through here and run the checks on every piece.
"""
import functools
from collections.abc import Callable, Hashable, Iterable
from dataclasses import dataclass

import numpy as np

from junction_sprites import nearest, to_lab

LIGHTNESS = np.array([0.299, 0.587, 0.114])
# The Lab distance from its face's colour past which a mark Gemini drew on a marks face stays: a shed front's door and
# window, never the yellow of its corrugation.
MARK_DISTANCE = 30.0
# The share of a face's pixels nearest its sketched colour that its median takes, so a bollard's black stripes, a
# shed's grime and a roof's dark outline leave the yellow and the red as Gemini drew them.
NEAREST_SHARE = 0.5
# The largest lightness step grain takes on a flat face. The palette's yellow ramp jumps 25 between neighbours, which
# turned a shed wall to noise.
GRAIN_JUMP = 20.0
# Supersampling of the sketch raster, and the share of a pixel a box must cover to own it.
OVER = 8
COVER = 0.5
# The least a thin box must cover of a pixel in a row or column it crosses for that pixel to be its, so a corner
# grazing a row adds no pixel.
THIN = 0.25
# check: the most a face's two halves, or one face's copies over the pictures, may differ in median lightness.
TWO_TONE = 18.0
SIBLING_SPREAD = 14.0
# check: the share of a flat face's pixels that may sit off its colour and the grain's step either side of it.
OFF_SHARE = 0.04
# The least pixels a face's column needs to take edge rows. A wall keeps a row between its lit top and dark bottom, a
# roof one behind its lit rim.
WALL_EDGE = 3
ROOF_EDGE = 2

Point = tuple[float, float]


@dataclass(frozen=True)
class Solid:
	"""A sketched box at a paint zoom: its faces the view shows (name and corners in strip pixels) and their sketched
	colours, the part it is drawn in, and the key that pools its faces' colours with its copies in every picture.

	A picture face keeps all of Gemini's shading round the pooled colour (glass with the bench behind, a poster,
	flowers, a sign), a marks face only what sits MARK_DISTANCE off it (a door, a window). Every other face is flat.
	A box a tile split cut holds the shown faces of the box's parts on the other tiles in @p rivals, and the faces of
	the box before the split in @p whole, which its edge rows are found on.
	"""

	faces: tuple[tuple[str, tuple[Point, ...]], ...]
	sketched: tuple[tuple[int, int, int], ...]
	part: str
	key: Hashable
	picture: frozenset[str] = frozenset()
	marks: frozenset[str] = frozenset()
	rivals: tuple[tuple[tuple[Point, ...], ...], ...] = ()
	whole: tuple[tuple[str, tuple[Point, ...]], ...] = ()

	def drawn(self, face: str) -> bool:
		"""Whether @p face carries Gemini's drawing rather than one colour."""
		return face in self.picture or face in self.marks


@dataclass(frozen=True)
class Raster:
	"""Which solid and face owns each pixel, -1 where none does."""

	solid: np.ndarray
	face: np.ndarray

	@property
	def mask(self) -> np.ndarray:
		return self.solid >= 0


def coverage(polygons: Iterable[tuple[Point, ...]], left: int, top: int, width: int, height: int) -> np.ndarray:
	"""The share of each pixel of the box at (@p left, @p top) that the convex @p polygons cover together, from OVER
	by OVER samples at subpixel centres. PIL's polygon fill takes its edge pixels too, which made every box a quarter
	pixel fatter on each side and a 2 pixel post 3 wide."""
	offsets = (np.arange(OVER) + 0.5) / OVER
	xs = left + (np.arange(width)[:, None] + offsets).ravel()
	ys = top + (np.arange(height)[:, None] + offsets).ravel()
	px, py = np.meshgrid(xs, ys)
	inside = np.zeros(px.shape, bool)
	for points in polygons:
		corners = np.array(points, float)
		following = np.roll(corners, -1, axis=0)
		edges = following - corners
		# A face seen edge on has no inside, and its sides' signs would all read zero.
		if abs((corners[:, 0] * following[:, 1] - corners[:, 1] * following[:, 0]).sum()) < 1e-9:
			continue
		sides = edges[:, 0, None, None] * (py - corners[:, 1, None, None]) - edges[:, 1, None, None] * (px - corners[:, 0, None, None])
		inside |= (sides >= 0).all(0) | (sides <= 0).all(0)
	return inside.reshape(height, OVER, width, OVER).mean((1, 3))


def raster(solids: list[Solid], shape: tuple[int, int]) -> Raster:
	"""Each pixel's solid and face, @p solids painted back to front: a solid owns the pixels it covers at least
	COVER of, and in a row or column it crosses without covering COVER of any pixel, the pixel it covers most, so a
	thin post stays whole. Within a solid the face covering most of the pixel owns it.

	A cut box decides its pixels whole, so the tile split leaves no hole where neither part covers COVER: each goes
	to the part covering most of it, and where a rival part takes it this part still hides what lies behind.
	"""
	owner = np.full(shape, -1, np.int32)
	face_of = np.full(shape, -1, np.int32)
	for n, solid in enumerate(solids):
		own = [points for _, points in solid.faces]
		every = own + [points for rival in solid.rivals for points in rival]
		xs = [x for points in every for x, _ in points]
		ys = [y for points in every for _, y in points]
		left, top = max(int(np.floor(min(xs))), 0), max(int(np.floor(min(ys))), 0)
		right, bottom = min(int(np.ceil(max(xs))), shape[1]), min(int(np.ceil(max(ys))), shape[0])
		if right <= left or bottom <= top:
			continue
		width, height = right - left, bottom - top
		whole = coverage(every, left, top, width, height)
		taken = whole >= COVER
		for line in (whole, whole.T):
			view = taken if line is whole else taken.T
			for k in range(line.shape[0]):
				if not view[k].any() and line[k].max() >= THIN:
					view[k, line[k].argmax()] = True
		region = (slice(top, bottom), slice(left, right))
		if solid.rivals:
			owner[region][taken] = -1
			face_of[region][taken] = -1
			share = coverage(own, left, top, width, height)
			rival_share = np.max([coverage(rival, left, top, width, height) for rival in solid.rivals], axis=0)
			taken &= (share > 0) & (share >= rival_share)
		per_face = np.stack([coverage([points], left, top, width, height) for points in own])
		owner[region][taken] = n
		face_of[region][taken] = per_face.argmax(0)[taken]
	return Raster(owner, face_of)


def face_medians(fine: np.ndarray, drawn: np.ndarray, sketch: Raster, solids: list[Solid]) -> dict[tuple[Hashable, str], np.ndarray]:
	"""One picture's colour of each face key: the median of the NEAREST_SHARE of its faces' pixels nearest the sketched
	colour in Lab, taken from the inner pixels Gemini drew on, else from every pixel Gemini drew on, else from all of
	them, since an edge pixel blends with what stands beside it. The pixels are read in @p fine, the picture at a whole
	multiple of the raster's size, since at the paint zoom a bollard's stripes already blend to olive."""
	scale = fine.shape[0] // sketch.solid.shape[0]
	samples: dict[tuple[Hashable, str], list[np.ndarray]] = {}
	sketched: dict[tuple[Hashable, str], tuple[int, int, int]] = {}
	for n, solid in enumerate(solids):
		for f, (name, _) in enumerate(solid.faces):
			at = (sketch.solid == n) & (sketch.face == f)
			if not at.any():
				continue
			key = (solid.key, name)
			sketched[key] = solid.sketched[f]
			padded = np.pad(at, 1)
			inner = at & padded[:-2, 1:-1] & padded[2:, 1:-1] & padded[1:-1, :-2] & padded[1:-1, 2:]
			for chosen in (inner & drawn, at & drawn, at):
				if chosen.sum() >= 3 or chosen is at:
					break
			samples.setdefault(key, []).append(fine[np.kron(chosen, np.ones((scale, scale), bool))])
	medians = {}
	for key, chosen in samples.items():
		pixels = np.concatenate(chosen)
		distance = np.linalg.norm(to_lab(pixels) - to_lab(np.array([sketched[key]], float)), axis=-1)
		nearest_pixels = pixels[distance <= np.quantile(distance, NEAREST_SHARE)]
		medians[key] = np.median(nearest_pixels, axis=0)
	return medians


def pooled(medians: Iterable[dict[tuple[Hashable, str], np.ndarray]]) -> dict[tuple[Hashable, str], np.ndarray]:
	"""Each face key's colour in every picture: the median of its pictures' medians."""
	gathered: dict[tuple[Hashable, str], list[np.ndarray]] = {}
	for picture in medians:
		for key, colour in picture.items():
			gathered.setdefault(key, []).append(colour)
	return {key: np.median(np.stack(colours), axis=0) for key, colours in gathered.items()}


def regular_colours(gemini: np.ndarray, drawn: np.ndarray, sketch: Raster, solids: list[Solid], medians: dict, targets: dict, palette: np.ndarray, part_slots: dict[str, list[int]]) -> np.ndarray:
	"""Palette indices of every sketched pixel: its face's pooled colour, plus on a picture face Gemini's step from its
	own picture's colour, and on a marks face that step where it passes MARK_DISTANCE.

	Args:
		gemini: the picture at the paint zoom, RGB.
		drawn: where Gemini changed the picture from the bare reference.
		sketch: the raster of @p solids.
		solids: the piece's boxes, back to front.
		medians: face_medians of this picture.
		targets: pooled over every picture of the look or kind.
		palette: the game palette, RGB.
		part_slots: the slots each part maps to.

	Returns:
		The indices, 0 off the sketch.
	"""
	colours = np.zeros(gemini.shape, float)
	parts = np.full(sketch.solid.shape, "", object)
	for n, solid in enumerate(solids):
		for f, (name, _) in enumerate(solid.faces):
			at = (sketch.solid == n) & (sketch.face == f)
			if not at.any():
				continue
			key = (solid.key, name)
			target = targets[key]
			colours[at] = target
			parts[at] = solid.part
			median = medians.get(key)
			if not solid.drawn(name) or median is None:
				continue
			step = gemini - median
			if name in solid.picture:
				kept = at
			else:
				distance = np.linalg.norm(to_lab(gemini) - to_lab(median[None, :]), axis=-1)
				# A grey door over the grey pavement of the bare reference counts as undrawn, so drawn is no test here.
				kept = at & (distance >= MARK_DISTANCE)
			colours[kept] = np.clip(target + step[kept], 0, 255)
	indices = np.zeros(sketch.solid.shape, np.uint8)
	for part in {solid.part for solid in solids}:
		at = parts == part
		if at.any():
			indices[at] = nearest(colours[at], palette, part_slots[part])
	return indices


def face_slots(solids: list[Solid], targets: dict, palette: np.ndarray, part_slots: dict[str, list[int]], recolour: Callable[[np.ndarray, np.ndarray], np.ndarray]) -> dict[tuple[Hashable, str], int]:
	"""The slot each face's pooled colour takes before grain, after @p recolour (the company colour). A picture face
	keeps Gemini's shading round its colour, so it has none."""
	slots = {}
	for solid in solids:
		for name, _ in solid.faces:
			key = (solid.key, name)
			# A face no picture shows, a bollard's top under its cap, shows in no piece either.
			if key in slots or key not in targets or name in solid.picture:
				continue
			slot = nearest(targets[key][None, :], palette, part_slots[solid.part])
			slots[key] = int(recolour(slot.astype(np.uint8), palette)[0])
	return slots


def distinct_faces(indices: np.ndarray, sketch: Raster, solids: list[Solid], targets: dict, slots: dict[tuple[Hashable, str], int], ramps: dict[str, tuple[np.ndarray, np.ndarray]]) -> tuple[np.ndarray, dict[tuple[Hashable, str], int]]:
	"""@p indices with each box's faces the sketch shades TWO_TONE apart on different slots: where the palette put two
	on one (@p slots, from face_slots), the one Gemini drew darker steps down its part's ramp, so a crate reads as a
	box, not a blob. It decides from the pooled colours alone, so every copy of a box steps the same face, whether or
	not a piece shows its lighter face or keeps a door on it. A marks face steps its plain pixels, never its marks.

	Returns:
		The indices, and @p slots with each stepped face's new slot.
	"""
	out = indices.copy()
	stepped = dict(slots)
	for n, solid in enumerate(solids):
		faces = [(float(targets[(solid.key, name)] @ LIGHTNESS), float(np.array(solid.sketched[f]) @ LIGHTNESS), f, name, slots[(solid.key, name)]) for f, (name, _) in enumerate(solid.faces) if (solid.key, name) in slots]
		faces.sort(key=lambda face: -face[0])
		lighter: list[tuple[float, int]] = []
		for _, shade, f, name, slot in faces:
			darker = ramps[solid.part][0][slot]
			if darker and any(slot == above and abs(shade - above_shade) >= TWO_TONE for above_shade, above in lighter):
				out[(sketch.solid == n) & (sketch.face == f) & (indices == slot)] = darker
				slot = int(darker)
				stepped[(solid.key, name)] = slot
			lighter.append((shade, slot))
	return out, stepped


@functools.cache
def edge_pixels(faces: tuple[tuple[str, tuple[Point, ...]], ...], shape: tuple[int, int]) -> dict[str, tuple[np.ndarray, np.ndarray]]:
	"""The flat indices of each face's lit and dark rows in a box of @p faces rastered alone, cached by the box, since
	every piece of a yard draws the same boxes."""
	alone = raster([Solid(faces, (), "", None)], shape)
	edges = {}
	for f, (name, _) in enumerate(faces):
		at = (alone.solid == 0) & (alone.face == f)
		padded = np.pad(at, ((1, 1), (0, 0)))
		top_row = at & ~padded[:-2]
		bottom_row = at & ~padded[2:]
		height = at.sum(axis=0)
		if name == "top":
			lit, dark = bottom_row & (height >= ROOF_EDGE), np.zeros(shape, bool)
		else:
			lit, dark = top_row & (height >= WALL_EDGE), bottom_row & (height >= WALL_EDGE)
		edges[name] = (np.flatnonzero(lit), np.flatnonzero(dark))
	return edges


def edge_rows(solid: Solid, shape: tuple[int, int]) -> dict[str, tuple[np.ndarray, np.ndarray]]:
	"""Each face's lit and dark rows: a wall's top pixel in each column and its bottom pixel, a roof's bottom pixel in
	each column, its front rim. They are found on the whole box alone, so neither a box in front nor a tile split adds
	an edge."""
	edges = {}
	for name, picks in edge_pixels(solid.whole or solid.faces, shape).items():
		masks = []
		for flat in picks:
			mask = np.zeros(shape, bool)
			mask.flat[flat] = True
			masks.append(mask)
		edges[name] = (masks[0], masks[1])
	return edges


def shade_edges(indices: np.ndarray, sketch: Raster, solids: list[Solid], slots: dict[tuple[Hashable, str], int], ramps: dict[str, tuple[np.ndarray, np.ndarray]]) -> np.ndarray:
	"""@p indices with each face but a picture's edge rows (edge_rows) in its slot one step along its part's ramp.

	The lit rows go lighter and the dark rows darker. A row takes the stepped slot over the grain under it, so every
	copy of a face shows the same row, and a marks face keeps its marks.

	Args:
		indices: The grained furniture.
		sketch: Which solid and face owns each pixel.
		solids: The sketched boxes.
		slots: Each face's slot after distinct_faces, none for a picture face.
		ramps: Each part's next darker and lighter slot.

	Returns:
		The furniture with its edge rows drawn.
	"""
	out = indices.copy()
	for n, solid in enumerate(solids):
		darker, lighter = ramps[solid.part]
		edges = edge_rows(solid, indices.shape)
		for f, (name, _) in enumerate(solid.faces):
			slot = slots.get((solid.key, name))
			if slot is None:
				continue
			plain = (sketch.solid == n) & (sketch.face == f) & np.isin(indices, [slot, darker[slot], lighter[slot]])
			for rows, step in zip(edges[name], (lighter, darker)):
				out[plain & rows] = int(step[slot]) or slot
	return out


def ramp_steps(palette: np.ndarray, slots: list[int]) -> tuple[np.ndarray, np.ndarray]:
	"""The next darker and lighter slot of each of @p slots by lightness, 0 past the ramp's ends, as grain takes them."""
	order = sorted(slots, key=lambda slot: float(palette[slot] @ LIGHTNESS))
	darker, lighter = np.zeros(256, np.int64), np.zeros(256, np.int64)
	for k, slot in enumerate(order):
		darker[slot] = order[k - 1] if k else 0
		lighter[slot] = order[k + 1] if k + 1 < len(order) else 0
	return darker, lighter


def gentle(palette: np.ndarray, steps: tuple[np.ndarray, np.ndarray]) -> tuple[np.ndarray, np.ndarray]:
	"""@p steps without the ones past GRAIN_JUMP in lightness, so grain on a coarse ramp stays a slight dither."""
	lightness = palette @ LIGHTNESS
	slots = np.arange(256)
	return tuple(np.where(np.abs(lightness[step] - lightness[slots]) <= GRAIN_JUMP, step, 0) for step in steps)


def outline_problems(name: str, indices: np.ndarray, sketch: Raster, allowed: np.ndarray | None = None) -> list[str]:
	"""Pixels drawn off the sketch (past @p allowed, a fence's mesh) and sketched pixels left clear."""
	opaque = indices != 0
	extra = opaque & ~sketch.mask & (~allowed if allowed is not None else True)
	holes = sketch.mask & ~opaque
	problems = []
	if extra.any():
		problems.append(f"{name}: {int(extra.sum())} pixels outside the sketched boxes")
	if holes.any():
		problems.append(f"{name}: {int(holes.sum())} sketched pixels left clear")
	return problems


def face_problems(name: str, indices: np.ndarray, sketch: Raster, solids: list[Solid], palette: np.ndarray, ramps: dict[str, tuple[np.ndarray, np.ndarray]]) -> list[str]:
	"""Flat faces in two tones, with pixels off their colour and its grain steps or edge rows off one ramp step from
	their colour (@p ramps), and boxes whose faces the sketch shades apart but that came out in one colour, which reads
	as a blob. A picture or marks face carries Gemini's drawing, so none applies.

	A face is two-tone when the medians of its halves either side of its long middle differ past TWO_TONE. Both
	tests read a face without its edge rows.
	"""
	problems = []
	lightness = palette[indices] @ LIGHTNESS
	for n, solid in enumerate(solids):
		modes: list[tuple[float, int]] = []
		edges = edge_rows(solid, indices.shape)
		for f, (face_name, _) in enumerate(solid.faces):
			face = (sketch.solid == n) & (sketch.face == f) & (indices != 0)
			lit, dark = edges[face_name]
			at = face & ~lit & ~dark
			count = int(at.sum())
			if count < 4 or solid.drawn(face_name):
				continue
			label = f"{name} {solid.part} {solid.key} {face_name}"
			ys, xs = np.nonzero(at)
			values = lightness[at]
			long_axis = xs if np.ptp(xs) >= np.ptp(ys) else ys
			middle = np.median(long_axis)
			low, high = values[long_axis < middle], values[long_axis > middle]
			if count >= 12 and len(low) >= 4 and len(high) >= 4 and abs(np.median(low) - np.median(high)) > TWO_TONE:
				problems.append(f"{label}: two tones, halves at {np.median(low):.0f} and {np.median(high):.0f}")
			darker, lighter = gentle(palette, ramps[solid.part])
			slots = indices[at]
			mode = int(np.bincount(slots).argmax())
			modes.append((float(np.array(solid.sketched[f]) @ LIGHTNESS), mode))
			grained = np.array([mode, darker[mode], lighter[mode]])
			on = np.isin(slots, grained)
			if (~on).mean() > OFF_SHARE:
				problems.append(f"{label}: {int((~on).sum())} of {count} pixels off its colour {mode} and its grain")
			ramp_darker, ramp_lighter = ramps[solid.part]
			for rows, step, word in ((lit, ramp_lighter, "lit"), (dark, ramp_darker, "dark")):
				values = indices[face & rows]
				expected = int(step[mode]) or mode
				off = values != expected
				if off.any():
					problems.append(f"{label}: {int(off.sum())} of {values.size} {word} edge pixels off {expected}, one step from its colour {mode}")
		for k, (shade, mode) in enumerate(modes):
			if any(mode == other and abs(shade - other_shade) >= TWO_TONE for other_shade, other in modes[:k]):
				problems.append(f"{name} {solid.part} {solid.key}: faces the sketch shades apart in one colour {mode}")
				break
	return problems


def sibling_problems(samples: dict[tuple[Hashable, str], list[tuple[str, float]]]) -> list[str]:
	"""Face keys whose copies over the pieces differ in median lightness past SIBLING_SPREAD."""
	problems = []
	for key, values in samples.items():
		lightness = [value for _, value in values]
		if len(lightness) > 1 and np.ptp(lightness) > SIBLING_SPREAD:
			darkest = min(values, key=lambda v: v[1])
			lightest = max(values, key=lambda v: v[1])
			problems.append(f"{key}: copies from {darkest[1]:.0f} ({darkest[0]}) to {lightest[1]:.0f} ({lightest[0]})")
	return problems


def face_samples(name: str, indices: np.ndarray, sketch: Raster, solids: list[Solid], palette: np.ndarray, into: dict) -> None:
	"""Adds each flat face's median lightness in this piece without its edge rows to @p into, keyed by face key, for
	sibling_problems."""
	lightness = palette[indices] @ LIGHTNESS
	for n, solid in enumerate(solids):
		edges = edge_rows(solid, indices.shape)
		for f, (face_name, _) in enumerate(solid.faces):
			if solid.drawn(face_name):
				continue
			lit, dark = edges[face_name]
			at = (sketch.solid == n) & (sketch.face == f) & (indices != 0) & ~lit & ~dark
			if at.sum() >= 4:
				into.setdefault((solid.key, face_name), []).append((name, float(np.median(lightness[at]))))


def dot_problems(name: str, painted: np.ndarray, centres: list[tuple[int, int]]) -> list[str]:
	"""A dotted line's problems: a sketched dot with no paint on its centre pixel, dots run together, paint joined to
	no dot, dots of different sizes, or uneven steps between neighbours. @p centres are the sketched dots' centre pixels in order
	along the line, the ones on the piece only."""
	from scipy import ndimage

	problems = []
	labels, count = ndimage.label(painted, structure=np.ones((3, 3)))
	if not centres:
		if count:
			problems.append(f"{name}: {count} dots where the sketch has none")
		return problems
	missing = [c for c in centres if not painted[c[1], c[0]]]
	if missing:
		problems.append(f"{name}: {len(missing)} of {len(centres)} sketched dots unpainted")
	owners = [int(labels[y, x]) for x, y in centres if painted[y, x]]
	owned = set(owners)
	if len(owned) < len(owners):
		problems.append(f"{name}: {len(owners) - len(owned)} dots run into their neighbours")
	stray = set(range(1, count + 1)) - owned
	if stray:
		problems.append(f"{name}: {len(stray)} painted marks off the sketched dots")
	sizes = sorted({int((labels == k).sum()) for k in owned})
	if len(sizes) > 1 and sizes[-1] - sizes[0] > 1:
		problems.append(f"{name}: dots from {sizes[0]} to {sizes[-1]} pixels")
	steps = {(b[0] - a[0], b[1] - a[1]) for a, b in zip(centres, centres[1:])}
	if len(steps) > 1:
		problems.append(f"{name}: uneven dot steps {sorted(steps)}")
	return problems
