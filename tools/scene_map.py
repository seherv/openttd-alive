"""Writes the road test scenes' heightmap, so no world generation change moves land, water or the town under them.

The map is dry and flat at PLATEAU, except a pocket at POCKET in the far corner, the one place a town fits under
`max_town_heightlevel` (testlib.sh scene_map). Stdlib only, so every test script runs it with plain python3.
"""

import argparse
import struct
import zlib
from pathlib import Path

# heightmap.cpp: grey p > 0 stands at 1 + (p - 1) * heightmap_height / 255, so these greys give heights 3 and 2 at 15.
HEIGHTMAP_HEIGHT = 15
PLATEAU = 3
POCKET = 2
# No scene reaches 216 on both axes, and towns keep 12 tiles from the edge, so the town stands 20 tiles from any scene.
SIZE = 256
POCKET_FROM = 216
POCKET_MARGIN = 12


def grey_for(height: int) -> int:
    """The smallest grey the game reads as @p height."""
    return 1 + -(-(height - 1) * 255 // HEIGHTMAP_HEIGHT)


def png_chunk(kind: bytes, data: bytes) -> bytes:
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))


def scene_map(size: int = SIZE) -> bytes:
    """An 8-bit grey PNG for a size by size map. The game's default rotation mirrors x, so pixel column c is tile x
    size - 1 - c and the pocket sits at high tile x and y."""
    grey_plateau = grey_for(PLATEAU)
    grey_pocket = grey_for(POCKET)
    pocket_to = size - 1 - POCKET_MARGIN
    rows = bytearray()
    for y in range(size):
        rows.append(0)
        for column in range(size):
            x = size - 1 - column
            in_pocket = POCKET_FROM <= x <= pocket_to and POCKET_FROM <= y <= pocket_to
            rows.append(grey_pocket if in_pocket else grey_plateau)
    header = struct.pack(">IIBBBBB", size, size, 8, 0, 0, 0, 0)
    chunks = png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + png_chunk(b"IEND", b"")
    return b"\x89PNG\r\n\x1a\n" + chunks


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out", type=Path)
    parser.add_argument("--size", type=int, default=SIZE, help="tiles to a side")
    args = parser.parse_args()
    args.out.write_bytes(scene_map(args.size))


if __name__ == "__main__":
    main()
