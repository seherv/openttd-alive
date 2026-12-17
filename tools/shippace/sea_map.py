"""Writes the ship pace scene's heightmap: a sea with an island, an inlet and a lake apart from it, docks placed by ShipPace.

The plateau stands at height 3 and the sea at 0, so each shore is a ramp of slopes and its lowest row takes a dock. The
town's pocket at height 2 sits in the far corner as on the road scenes (scene_map.py). Run with tools/ on PYTHONPATH.
"""

import argparse
from pathlib import Path
import zlib

from scene_map import POCKET, POCKET_FROM, POCKET_MARGIN, PLATEAU, SIZE, grey_for, png_chunk

# Tile rectangles (x from, x to, y from, y to), inclusive. ShipPace/main.nut places its docks on these.
SEA = (20, 140, 20, 120)
ISLAND = (70, 90, 70, 95)
INLET = (40, 45, 120, 150)
# Nine plateau rows from the sea, so a station can hold a dock on each water within the station spread of 12.
LAKE = (118, 140, 130, 142)


def inside(rect: tuple[int, int, int, int], x: int, y: int) -> bool:
    return rect[0] <= x <= rect[1] and rect[2] <= y <= rect[3]


def height_at(x: int, y: int) -> int:
    pocket_to = SIZE - 1 - POCKET_MARGIN
    if POCKET_FROM <= x <= pocket_to and POCKET_FROM <= y <= pocket_to:
        return POCKET
    if inside(ISLAND, x, y):
        return PLATEAU
    if inside(SEA, x, y) or inside(INLET, x, y) or inside(LAKE, x, y):
        return 0
    return PLATEAU


def sea_map() -> bytes:
    """An 8-bit grey PNG. The game's default rotation mirrors x, so pixel column c is tile x SIZE - 1 - c."""
    rows = bytearray()
    for y in range(SIZE):
        rows.append(0)
        for column in range(SIZE):
            height = height_at(SIZE - 1 - column, y)
            rows.append(0 if height == 0 else grey_for(height))
    header = SIZE.to_bytes(4, "big") * 2 + bytes([8, 0, 0, 0, 0])
    chunks = png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + png_chunk(b"IEND", b"")
    return b"\x89PNG\r\n\x1a\n" + chunks


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.write_bytes(sea_map())


if __name__ == "__main__":
    main()
