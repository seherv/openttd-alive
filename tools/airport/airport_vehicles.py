# /// script
# requires-python = ">=3.12"
# dependencies = ["httpx", "numpy", "pillow"]
# ///
"""The apron bus and the pushback tug, sketched, drawn and cut by the vehicle set's own tools (docs/sets-airport.md).

  INDSETS_WORK=<dir> OPENROUTER_KEY_FILE=<file> uv run airport_vehicles.py draw <count>
  INDSETS_WORK=<dir> uv run airport_vehicles.py cut [picture under art/airport/vehicles/]

`draw` writes <dir>/gemini/airport/vehicles_<n>.png, with the city bus in the top row as a size guide. `cut` cuts
art/airport/vehicles/gemini_picked.png, or the picture named, into vehicles_sprites.png and sprites.json, 8 views a
vehicle, cut and grained as vehicle_sprites.py cuts the road vehicles.
"""
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS / "industrysets"))

import vehicles  # noqa: E402
from vehicles import (  # noqa: E402
	BUMPER, CHASSIS, HEADLIGHT, ROOF, WINDOW, WINDSCREEN, Face, Part, VehicleMockup, arches, bus_back, bus_front,
	tail_lights, wheels,
)

NAME = "airport/vehicles"
APRON_BUS_WIDTH = 3.2

PROMPT = """Isometric pixel art of three airport vehicles in rows, a single deck city bus, an apron bus and an aircraft pushback tug, each shown in five directions, drawn as vehicle sprites for Transport Tycoon Deluxe and OpenTTD.

The first attached image sets the layout, camera angle and scale. The top row is the city bus, a size guide: draw it as the bus in the second image. The middle row is the apron bus, the bottom row the pushback tug. From left to right each row shows the same vehicle facing straight away from the camera (its back seen), up and to the right, to the right (its right side seen), down and to the right, and straight toward the camera (its front seen). Keep every vehicle where it is, facing the same way, and exactly as long, as wide and as tall as its blocks. The second attached image is our city bus in the same five views. Match its pixel art style, shading and level of detail.

Style:
- The game's isometric view with 2:1 pixel lines, the camera looking down from the south.
- 1990s 8-bit palette pixel art. Each square block in the first image is one pixel of the finished sprite, so keep to that block grid: hard block edges, no anti-aliasing, no gradients, no blur, no detail finer than one block.
- Light from the upper left, so faces turned to the left are lighter than faces turned to the right, and roofs are lightest.
- Flat pure blue background (#0000FF) everywhere outside the vehicles: no road, no ground, no shadows.
- No text, letters, numbers or logos anywhere, and no words on a destination display. No people.

Content:
- Draw exactly three rows of five views each, one vehicle a row, and nothing else: no extra rows, no extra vehicles, no aircraft.
- The apron bus: a modern airside bus that carries passengers between the terminal and a remote aircraft stand, like a Cobus 3000. Exactly as long as the city bus but wider and a little lower, with a very low floor. Its body is bright green with a light gray roof. Big dark windows run along each side almost from the floor to the roof, broken by three wide double glass doors on each side. A big dark windscreen over the whole front and a big dark window over the whole back. Gray bumpers, small pale yellow headlights at the front, red lights at the back, small black tyres.
- The pushback tug: a low heavy airport tractor that pushes aircraft back from the stand, half as long as the bus and much lower. A flat low steel body painted bright green with a heavy gray bumper across the front, and a small driver's cab at the back end with a light gray roof, dark windows all round and a dark windscreen looking forward over the long flat deck. Small pale yellow lights at the front, red lights at the back, four small black tyres.

Paint every body panel in the same bright green, in light and shaded tones of that one green only, because the game repaints it in the owner's colour, as the city bus is. Use green nowhere else, and no blue anywhere except the background, because pure blue becomes transparent in the game. The finished sprites are shown at an eighth of this size, so favour big clear shapes over fine detail."""


def apron_bus() -> list[Part]:
	"""A full tile apron bus, wider and lower than the city bus, glazed nearly floor to roof with three doors a side."""
	half = APRON_BUS_WIDTH / 2
	doors = [Face(side, s, s + 1.2, 0.8, 5.2, WINDSCREEN) for s in (-3.2, -0.6, 2.0) for side in ("left", "right")]
	windows = [Face(side, s0, s1, 2.0, 5.2, WINDOW) for s0, s1 in ((-3.8, -3.3), (-1.9, -0.7), (0.7, 1.9), (3.3, 3.8)) for side in ("left", "right")]
	body = Part(-4, 4, -half, half, 0.6, 5.6, True, ROOF, [
		*windows, *doors, *arches(2.7, -2.7),
		Face("front", -half + 0.2, half - 0.2, 2.0, 5.3, WINDSCREEN), *bus_front(half),
		Face("back", -half + 0.3, half - 0.3, 2.4, 5.2, WINDOW), *bus_back(half),
	])
	chassis = Part(-3.8, 3.8, -half + 0.3, half - 0.3, 0.3, 0.6, False, CHASSIS, under=True)
	return [chassis, *wheels(2.7, -2.7, APRON_BUS_WIDTH), body]


def tug() -> list[Part]:
	"""A half tile pushback tug, a low flat deck with a small cab at the back, centred on its position since the game
	draws it as a prop behind a stand rather than driving it."""
	half = vehicles.WIDTH / 2
	deck = Part(-2, 2, -half, half, 0.5, 1.8, True, None, [
		*arches(1.1, -1.1),
		Face("front", -half + 0.1, half - 0.1, 0.5, 1.1, BUMPER),
		Face("front", -half + 0.1, -half + 0.6, 1.2, 1.6, HEADLIGHT),
		Face("front", half - 0.6, half - 0.1, 1.2, 1.6, HEADLIGHT),
		*tail_lights(1.1, half),
	])
	cab = Part(-1.8, -0.3, -half + 0.2, half - 0.2, 1.8, 3.6, False, ROOF, [
		Face("front", -half + 0.4, half - 0.4, 2.0, 3.3, WINDSCREEN),
		Face("left", -1.6, -0.5, 2.0, 3.3, WINDOW),
		Face("right", -1.6, -0.5, 2.0, 3.3, WINDOW),
		Face("back", -half + 0.4, half - 0.4, 2.0, 3.3, WINDOW),
	])
	return [*wheels(1.1, -1.1, vehicles.WIDTH), deck, cab]


MOCKUP = VehicleMockup(NAME, PROMPT, "vehicle_test/style_city_bus.png", {"apron_bus": apron_bus, "tug": tug}, [("vehicle_test", "bus")], guide=True)


def draw(count: int) -> None:
	import gemini_draw
	gemini_draw.MOCKUPS[NAME] = MOCKUP
	sys.argv = ["gemini_draw.py", NAME, str(count)]
	gemini_draw.main()


def cut(picture: str) -> None:
	import vehicle_sprites
	vehicles.MOCKUPS.append(MOCKUP)
	sys.argv = ["vehicle_sprites.py", NAME, *([picture] if picture else [])]
	vehicle_sprites.main()


def main() -> None:
	command = sys.argv[1] if len(sys.argv) > 1 else ""
	if command == "draw":
		draw(int(sys.argv[2]))
	elif command == "cut":
		cut(sys.argv[2] if len(sys.argv) > 2 else "")
	else:
		raise SystemExit("usage: draw <count> | cut [picture]")


if __name__ == "__main__":
	main()
