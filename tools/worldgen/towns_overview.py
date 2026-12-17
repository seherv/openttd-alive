# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Draw a map's planned towns over its shaded relief, to judge town placement by eye.

Reads a maps.sh run dir: the heightmap and minimap shots of one seed and the `Planned town` log lines. Town houses and
roads come from the minimap shot. Each town gets a ring by tier (city, town, village) and its residents in thousands.
Prints the tiers' counts and residents.
"""

import argparse
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from relief import levels, render  # noqa: E402

TIER_RING = {"city": ((150, 30, 120), 14), "town": ((200, 90, 20), 9), "village": ((40, 40, 40), 5)}
TOWN_LINE = re.compile(r"Planned town \d+: (\w+) (\w+) at (\d+),(\d+), (\d+) of (\d+) residents")
FONT = "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("seed")
    parser.add_argument("out", type=Path)
    args = parser.parse_args()

    heights = levels(args.run_dir / "shots" / f"h{args.seed}.png")
    picture = Image.fromarray(render(heights, heights.max(), heights == 0))
    minimap = np.asarray(Image.open(args.run_dir / "shots" / f"m{args.seed}.png").convert("RGB"))
    log = (args.run_dir / f"run{args.seed}.log").read_text(errors="replace")
    towns = [m.groups() for m in TOWN_LINE.finditer(log)]
    width = heights.shape[1]

    # Both shots draw tile x from the right, so a tile's column is the map's last x less its own.
    if towns:
        _, _, x, y, *_ = towns[0]
        town_colour = minimap[int(y), width - 1 - int(x)]
        built = np.all(minimap == town_colour, axis=-1)
        pixels = np.asarray(picture).copy()
        pixels[built] = (120, 20, 30)
        picture = Image.fromarray(pixels)

    draw = ImageDraw.Draw(picture)
    font = ImageFont.truetype(FONT, 11)
    totals: dict[str, list[int]] = {}
    for tier, kind, x, y, residents, target in towns:
        col, row = width - 1 - int(x), int(y)
        colour, radius = TIER_RING[tier]
        draw.ellipse((col - radius, row - radius, col + radius, row + radius), outline=colour, width=2)
        label = f"{int(residents) / 1000:.1f}k {kind}" if tier != "village" else f"{int(residents)}"
        draw.text((col + radius + 2, row - 6), label, fill=(20, 20, 20), font=font, stroke_width=2, stroke_fill=(240, 240, 230))
        totals.setdefault(tier, []).append(int(residents))
    picture.save(args.out)
    for tier, residents in totals.items():
        print(f"{tier}: {len(residents)}, {sum(residents)} residents, {min(residents)} to {max(residents)}")


if __name__ == "__main__":
    main()
