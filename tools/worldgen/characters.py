# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Draw a map's towns by character over its shaded relief, to judge the character shares by eye.

Reads a maps.sh run dir: the heightmap shot of one seed and its `peeps_character list` dump. Each town gets a disc in
its character's colour, sized by residents, and a legend gives each character's count and share.
"""

import argparse
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from relief import levels, render  # noqa: E402

CHARACTER_COLOURS: dict[str, tuple[int, int, int]] = {
    "trade": (214, 48, 39),
    "port": (36, 96, 214),
    "works": (70, 70, 70),
    "resort": (236, 120, 200),
    "country": (250, 238, 190),
    "university": (128, 52, 196),
}
TOWN_LINE = re.compile(r"character,town (\d+),(\d+)x(\d+),(\w+),residents (\d+)")
FONT = "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"


def disc_radius(residents: int) -> int:
    return 4 + min(10, residents // 2000)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("seed")
    parser.add_argument("out", type=Path)
    args = parser.parse_args()

    heights = levels(args.run_dir / "shots" / f"h{args.seed}.png")
    picture = Image.fromarray(render(heights, heights.max(), heights == 0))
    dump = (args.run_dir / "shots" / f"characters{args.seed}.txt").read_text(errors="replace")
    towns = [(int(x), int(y), character, int(residents)) for _, x, y, character, residents in TOWN_LINE.findall(dump)]
    width = heights.shape[1]

    draw = ImageDraw.Draw(picture)
    # Both shots draw tile x from the right, so a tile's column is the map's last x less its own.
    for x, y, character, residents in sorted(towns, key=lambda town: -town[3]):
        col, row = width - 1 - x, y
        radius = disc_radius(residents)
        draw.ellipse((col - radius, row - radius, col + radius, row + radius), fill=CHARACTER_COLOURS[character], outline=(20, 20, 20), width=2)

    font = ImageFont.truetype(FONT, 13)
    counts = {character: sum(1 for town in towns if town[2] == character) for character in CHARACTER_COLOURS}
    total = max(1, len(towns))
    row_height = 20
    legend_box = (8, 8, 210, 16 + row_height * (len(CHARACTER_COLOURS) + 1))
    draw.rectangle(legend_box, fill=(236, 232, 222), outline=(60, 60, 60))
    for index, (character, colour) in enumerate(CHARACTER_COLOURS.items()):
        top = 14 + index * row_height
        draw.ellipse((16, top + 2, 28, top + 14), fill=colour, outline=(20, 20, 20), width=2)
        draw.text((36, top), f"{character}  {counts[character]}  {round(100 * counts[character] / total)}%", fill=(30, 30, 30), font=font)
    draw.text((16, 14 + len(CHARACTER_COLOURS) * row_height), f"{len(towns)} towns", fill=(30, 30, 30), font=font)
    picture.save(args.out)
    for character, count in counts.items():
        print(f"{character}: {count} ({100 * count / total:.0f}%)")


if __name__ == "__main__":
    main()
