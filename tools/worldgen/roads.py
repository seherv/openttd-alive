# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Draw one town's roads by type from a maps.sh run, to judge rings, main roads and strips at tile scale.

Reads `shots/roads<seed>.txt` (the `peeps_roadtypes list` dump) and the minimap shot for the ground and houses. Tile x
runs across and y down, so the picture is the game's map turned 45 degrees. Streets are grey, main roads orange,
company roads white, and each tile's road bits are drawn as arms from its middle. A diagonal piece is one stroke
between the two edges it meets, so a run of pieces draws as a diagonal line and a stair as a jog. Green strips from
`shots/regions<seed>.txt` (the `peeps_regions` dump) are outlined in green.
"""

import argparse
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

ROAD_COLOUR = {"STRT": (150, 150, 150), "ROAD": (235, 140, 30)}
OTHER_ROAD = (250, 250, 250)
STRIP_OUTLINE = (60, 220, 90)
# Road bits by arm: NW is -y, SW is +x, SE is +y, NE is -x.
ARMS = {1: (0, -1), 2: (1, 0), 4: (0, 1), 8: (-1, 0)}
# Piece track bits (upper, lower, left, right) by the two edges each meets, as unit offsets from the tile's middle.
PIECE_EDGES = {4: ((0, -1), (-1, 0)), 8: ((0, 1), (1, 0)), 16: ((0, -1), (1, 0)), 32: ((0, 1), (-1, 0))}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("seed")
    parser.add_argument("x", type=int, help="the town's tile x")
    parser.add_argument("y", type=int)
    parser.add_argument("out", type=Path)
    parser.add_argument("--reach", type=int, default=64, help="tiles shown each way from the town")
    parser.add_argument("--scale", type=int, default=5, help="pixels per tile")
    args = parser.parse_args()

    minimap = np.asarray(Image.open(args.run_dir / "shots" / f"m{args.seed}.png").convert("RGB"))
    width = minimap.shape[1]
    x0, y0 = args.x - args.reach, args.y - args.reach
    size = 2 * args.reach + 1
    # The minimap draws tile x from the right.
    ground = np.zeros((size, size, 3), dtype=np.uint8)
    for row in range(size):
        y = y0 + row
        if not 0 <= y < minimap.shape[0]:
            continue
        for col in range(size):
            x = x0 + col
            if 0 <= x < width:
                ground[row, col] = minimap[y, width - 1 - x]
    dimmed = (ground.astype(np.float32) * 0.55).astype(np.uint8)
    picture = Image.fromarray(dimmed).resize((size * args.scale, size * args.scale), Image.NEAREST)
    draw = ImageDraw.Draw(picture)
    half = args.scale // 2
    for line in (args.run_dir / "shots" / f"roads{args.seed}.txt").read_text().splitlines():
        if not line.startswith("roadtile,"):
            continue
        _, x, y, label, owner, bits, _, pieces = line.split(",")
        col, row = int(x) - x0, int(y) - y0
        if not (0 <= col < size and 0 <= row < size):
            continue
        colour = ROAD_COLOUR.get(label, OTHER_ROAD) if owner != "company" else OTHER_ROAD
        cx, cy = col * args.scale + half, row * args.scale + half
        if int(pieces):
            for track, ((ax, ay), (bx, by)) in PIECE_EDGES.items():
                if int(pieces) & track:
                    draw.line((cx + ax * half, cy + ay * half, cx + bx * half, cy + by * half), fill=colour, width=3)
            continue
        draw.rectangle((cx - 1, cy - 1, cx + 1, cy + 1), fill=colour)
        for bit, (dx, dy) in ARMS.items():
            if int(bits) & bit:
                draw.line((cx, cy, cx + dx * half, cy + dy * half), fill=colour, width=3)
    regions = args.run_dir / "shots" / f"regions{args.seed}.txt"
    for line in regions.read_text().splitlines() if regions.exists() else []:
        if not line.startswith("strip "):
            continue
        _, _, x, y, w, h, _ = line.split()
        left, top = (int(x) - x0) * args.scale, (int(y) - y0) * args.scale
        right, bottom = left + int(w) * args.scale - 1, top + int(h) * args.scale - 1
        draw.rectangle((left, top, right, bottom), outline=STRIP_OUTLINE)
    picture.save(args.out)


if __name__ == "__main__":
    main()
