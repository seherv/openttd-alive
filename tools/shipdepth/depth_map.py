"""Writes the ship depth scene's heightmap: the ship pace sea map with a terrace one level above the sea on its east shore.

The terrace is where ShipDepth builds its lock up from the sea and the canal behind it. Run with tools/ and tools/shippace/
on PYTHONPATH.
"""

import argparse
from pathlib import Path
import zlib

from scene_map import SIZE, grey_for, png_chunk
from sea_map import height_at as sea_height_at
from sea_map import inside

# Tile rectangle (x from, x to, y from, y to), inclusive, at height 1 off the sea's east shore.
TERRACE = (141, 152, 43, 51)
TERRACE_HEIGHT = 1


def height_at(x: int, y: int) -> int:
    if inside(TERRACE, x, y):
        return TERRACE_HEIGHT
    return sea_height_at(x, y)


def depth_map() -> bytes:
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
    args.out.write_bytes(depth_map())


if __name__ == "__main__":
    main()
