# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""Game scale check of the port art, composed from the cut sprites as the game draws them (docs/sets-ports.md).

  INDSETS_WORK=<dir> uv run port_scene.py <out.png>

Four small ports on OpenGFX grass and water, one per front: a 3-tile quay with cranes behind its middle tile, silos
and a tank farm or the passenger terminal at its ends, and a 2-tile pier off its far end with the terminal at its root.
It writes the picture at normal zoom over the same at 2x, in dark blue and red company colours side by side.
"""
import functools
import os
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
os.environ["AIRPORT_ART"] = str(HERE.parent.parent / "art" / "ports")
sys.path.insert(0, str(HERE.parent / "airport"))
sys.path.insert(0, str(HERE.parent / "industrysets"))

import gemini_cut  # noqa: E402
from airport_art import Sprite, load, palette  # noqa: E402
from airport_scene import Scene, grass, in_company_colours, two_zooms  # noqa: E402

Tile = tuple[int, int]
# Each front's step from the piece to its quay, and along the quay.
STEPS = {"ne": ((-1, 0), (0, 1)), "se": ((0, 1), (1, 0)), "sw": ((1, 0), (0, 1)), "nw": ((0, -1), (1, 0))}
# A quay's water side is its piece's front.
PIER_AXIS = {"ne": "x", "sw": "x", "se": "y", "nw": "y"}


@functools.cache
def water() -> Sprite:
	return gemini_cut.opengfx_sprites(Path(os.environ["INDSETS_WORK"]), {"4061": "water"})["water"], -31, 0


def add(a: Tile, b: Tile, k: int = 1) -> Tile:
	return a[0] + k * b[0], a[1] + k * b[1]


def lowered(sprite: Sprite, by: int = 8) -> Sprite:
	cell, xoffs, yoffs = sprite
	return cell, xoffs, yoffs + by


def port(scene: Scene, base: Tile, front: str, sprites: dict[str, Sprite]) -> None:
	"""One port at @p base: land a level over the water, its quay row, the pieces behind the quay and a pier."""
	out, run = STEPS[front]
	axis = PIER_AXIS[front]
	land: dict[Tile, Sprite] = {}
	sea: set[Tile] = set()
	for k in range(-1, 5):
		for d in range(-3, 4):
			tile = add(add(base, run, k), out, d)
			if d < 0:
				land[tile] = grass()
			else:
				sea.add(tile)
	kinds = ("silos", "cranes", "tanks")
	pieces: dict[Tile, Sprite] = {}
	for k in range(3):
		quay = add(add(base, run, k), out, 0)
		land[quay] = sprites[f"quay_{front}"]
		sea.discard(quay)
		piece = add(quay, out, -1)
		land[piece] = sprites["port_ground"]
		pieces[piece] = sprites[f"{kinds[k]}_{front}"]
	root = add(add(base, run, 4), out, 0)
	land[root] = sprites[f"pier_ground_{axis}"]
	sea.discard(root)
	terminal = add(root, out, -1)
	land[terminal] = sprites["port_ground"]
	pieces[terminal] = sprites[f"terminal_{front}"]
	for tile in sea:
		scene.ground(tile, lowered(water()))
	for tile, sprite in land.items():
		scene.ground(tile, sprite)
		# The game's foundation shows a land tile's drop to the water, which the scene draws as quay wall.
		for side, step in (("se", (0, 1)), ("sw", (1, 0))):
			if add(tile, step) in sea:
				scene.piece(tile, sprites[f"wall_{side}"], lift=0.6)
	for tile, sprite in pieces.items():
		scene.piece(tile, sprite)
	for d in (1, 2):
		scene.piece(add(root, out, d), lowered(sprites[f"pier_{axis}"]))
	# The tip's end face shows only where the pier runs on toward the camera.
	if front in ("se", "sw"):
		scene.piece(add(root, out, 2), lowered(sprites[f"pier_end_{axis}"]), lift=0.1)


def scene() -> np.ndarray:
	sprites: dict[str, Sprite] = {}
	for name in ("decks", *(f"{sheet}_{front}" for sheet in ("front", "crane") for front in ("ne", "se", "sw", "nw"))):
		sprites |= load(name)
	picture = Scene()
	for n, front in enumerate(("ne", "se", "sw", "nw")):
		port(picture, (12 * (n % 2), 12 * (n // 2)), front, sprites)
	return picture.render()


if __name__ == "__main__":
	canvas = in_company_colours(scene())
	gemini_cut.save(two_zooms(canvas), palette(), Path(sys.argv[1]))
