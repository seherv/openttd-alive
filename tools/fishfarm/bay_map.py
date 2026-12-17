"""Writes the fish farm scene's heightmap: an open sea to the north with two bays cut south into the land.

Each bay spans 7 columns of corners, so 6 tiles of flat water, since the tiles under its edge columns slope up to the
coast. A layout 6 tiles across then fits, and world generation's rocks on the water still leave each bay a site. Land
stands within 4 tiles of a farm's pens on the bay's far side. The town pocket lies south of the bays and between them,
so wherever the town is founded in it, each farm stands within 24 tiles of it. Run with tools/ on PYTHONPATH.
"""

import argparse
from pathlib import Path
import zlib

from scene_map import POCKET, PLATEAU, SIZE, grey_for, png_chunk

# Tile rectangles (x from, x to, y from, y to), inclusive. FishFarm/main.nut funds a farm in each bay.
SEA = (20, 140, 0, 96)
BAYS = ((70, 76, 97, 110), (82, 88, 97, 110))
# Every corner of the town's pocket lies within 24 tiles of every site a farm fits in either bay.
TOWN = ((73, 81, 112, 117),)


def inside(rect: tuple[int, int, int, int], x: int, y: int) -> bool:
    return rect[0] <= x <= rect[1] and rect[2] <= y <= rect[3]


def height_at(x: int, y: int) -> int:
    if inside(SEA, x, y) or any(inside(bay, x, y) for bay in BAYS):
        return 0
    if any(inside(pocket, x, y) for pocket in TOWN):
        return POCKET
    return PLATEAU


def bay_map() -> bytes:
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
    args.out.write_bytes(bay_map())


if __name__ == "__main__":
    main()
