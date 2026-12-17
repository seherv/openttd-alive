"""Writes the fishing crews scene's heightmap: one open sea with the town's pocket on its south shore.

The plateau stands at height 3 and the sea at 0, so each shore is a ramp of slopes and its lowest row takes a dock. The
town's pocket at height 2 borders the sea, so the grocery that buys the catch stands by the dock its trawlers drop it
at (FishCrews/main.nut). Run with tools/ on PYTHONPATH.
"""

import argparse
from pathlib import Path
import zlib

from scene_map import POCKET, PLATEAU, SIZE, grey_for, png_chunk

# Tile rectangles (x from, x to, y from, y to), inclusive. FishCrews/main.nut places its grounds and docks on them.
SEA = (20, 140, 20, 110)
TOWN = (64, 100, 111, 140)


def height_at(x: int, y: int, open_sea: bool) -> int:
    if SEA[0] <= x <= SEA[1] and (0 if open_sea else SEA[2]) <= y <= SEA[3]:
        return 0
    if TOWN[0] <= x <= TOWN[1] and TOWN[2] <= y <= TOWN[3]:
        return POCKET
    return PLATEAU


def sea_map(open_sea: bool) -> bytes:
    """An 8-bit grey PNG. The game's default rotation mirrors x, so pixel column c is tile x SIZE - 1 - c."""
    rows = bytearray()
    for y in range(SIZE):
        rows.append(0)
        for column in range(SIZE):
            height = height_at(SIZE - 1 - column, y, open_sea)
            rows.append(0 if height == 0 else grey_for(height))
    header = SIZE.to_bytes(4, "big") * 2 + bytes([8, 0, 0, 0, 0])
    chunks = png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + png_chunk(b"IEND", b"")
    return b"\x89PNG\r\n\x1a\n" + chunks


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out", type=Path)
    # The industry regions count only water that reaches the map's edge as sea, so only an open sea tests their rules.
    parser.add_argument("--open", action="store_true", help="run the sea out to the map's north edge")
    args = parser.parse_args()
    args.out.write_bytes(sea_map(args.open))


if __name__ == "__main__":
    main()
