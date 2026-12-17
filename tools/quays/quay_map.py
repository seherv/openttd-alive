"""Writes the quay scene's heightmap: a sea at height 0 below a plateau at height 3, on which run.sh digs a canal and a river.

The sea's north shore falls one height a row, so its row y=19 holds inclined tiles falling to flat water at y=20: the
quays and the pier stand there (run.sh). The town's pocket sits in the far corner as on the road scenes (scene_map.py).
Run with tools/ on PYTHONPATH.
"""

import argparse
import zlib
from pathlib import Path

from scene_map import (
    PLATEAU,
    POCKET,
    POCKET_FROM,
    POCKET_MARGIN,
    SIZE,
    grey_for,
    png_chunk,
)

# Tile corners (x from, x to, y from, y to), inclusive, at height 0.
SEA = (20, 90, 20, 60)


def height_at(x: int, y: int) -> int:
    pocket_to = SIZE - 1 - POCKET_MARGIN
    if POCKET_FROM <= x <= pocket_to and POCKET_FROM <= y <= pocket_to:
        return POCKET
    if SEA[0] <= x <= SEA[1] and SEA[2] <= y <= SEA[3]:
        return 0
    return PLATEAU


def quay_map() -> bytes:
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
    args.out.write_bytes(quay_map())


if __name__ == "__main__":
    main()
