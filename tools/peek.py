# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Compose what a visual check needs into one small PNG, so the check costs one cheap Read.

Every input gets the same crop and an integer nearest-neighbour zoom, and panels are labelled and laid out in a grid.
`--git REV` puts each file's committed version before it. `--changed` keeps only the regions that differ between a
before and an after, each shown before over after. It prints the output's size and rough token cost.

  uv run tools/peek.py out.png art/trains/trains_sprites.png --git HEAD --changed --zoom 3
  uv run tools/peek.py out.png shots/plain_1.png shots/boxed_1.png --crop 600,300,400,260 --zoom 2
"""

import argparse
import subprocess
from collections import deque
from dataclasses import dataclass
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

BACKGROUND = (43, 47, 54, 255)
LABEL_COLOUR = (220, 222, 226, 255)
GAP = 6
LABEL_H = 14
# Claude downsizes past this long side, and an image costs about one token per 750 pixels.
READ_LONG_SIDE = 1568
PIXELS_PER_TOKEN = 750
# Changed pixels group by cells of this size, so one edited sprite comes out as one region.
CELL = 8
MAX_REGIONS = 24

type Box = tuple[int, int, int, int]


@dataclass
class Panel:
    label: str
    image: Image.Image


def load(path: Path, revision: str | None) -> Image.Image:
    """Read an image from disk, or as committed at a git revision."""
    try:
        if revision is None:
            return Image.open(path).convert("RGBA")
        top = subprocess.run(
            ["git", "-C", str(path.resolve().parent), "rev-parse", "--show-toplevel"],
            capture_output=True, text=True, check=True, timeout=10,
        ).stdout.strip()
        relative = path.resolve().relative_to(top)
        blob = subprocess.run(
            ["git", "-C", top, "show", f"{revision}:{relative}"], capture_output=True, check=True, timeout=10,
        ).stdout
        return Image.open(BytesIO(blob)).convert("RGBA")
    except subprocess.CalledProcessError as error:
        stderr = error.stderr if isinstance(error.stderr, str) else error.stderr.decode()
        raise SystemExit(f"{path} @{revision}: {stderr.strip()}")
    except (OSError, ValueError) as error:
        raise SystemExit(f"{path}: {error}")


def zoomed(image: Image.Image, zoom: int) -> Image.Image:
    if zoom == 1:
        return image
    return image.resize((image.width * zoom, image.height * zoom), Image.Resampling.NEAREST)


def padded_to(image: Image.Image, size: tuple[int, int]) -> Image.Image:
    if image.size == size:
        return image
    canvas = Image.new("RGBA", size, (0, 0, 0, 0))
    canvas.paste(image, (0, 0))
    return canvas


def changed_regions(before: Image.Image, after: Image.Image) -> list[Box]:
    """Boxes around each group of pixels that differ, from a flood fill over CELL-sized cells.

    A sheet that grew counts its new area as changed, since sheets grow by appending rows.
    """
    differs = np.any(np.asarray(before) != np.asarray(after), axis=2)
    rows, cols = -(-after.height // CELL), -(-after.width // CELL)
    padded = np.zeros((rows * CELL, cols * CELL), dtype=bool)
    padded[: after.height, : after.width] = differs
    cells = padded.reshape(rows, CELL, cols, CELL).any(axis=(1, 3))
    seen = np.zeros_like(cells)
    boxes: list[Box] = []
    for row, col in zip(*np.nonzero(cells)):
        if seen[row, col]:
            continue
        seen[row, col] = True
        queue = deque([(row, col)])
        top, left, bottom, right = row, col, row, col
        while queue:
            r, c = queue.popleft()
            top, left, bottom, right = min(top, r), min(left, c), max(bottom, r), max(right, c)
            # Diagonal and one-cell-gap neighbours join, so a sprite with a clean row inside stays whole.
            for dr in range(-2, 3):
                for dc in range(-2, 3):
                    nr, nc = r + dr, c + dc
                    if 0 <= nr < rows and 0 <= nc < cols and cells[nr, nc] and not seen[nr, nc]:
                        seen[nr, nc] = True
                        queue.append((nr, nc))
        right_px = min(int(right + 1) * CELL, after.width)
        bottom_px = min(int(bottom + 1) * CELL, after.height)
        boxes.append((int(left) * CELL, int(top) * CELL, right_px, bottom_px))
    return sorted(merged(boxes), key=lambda box: (box[1], box[0]))


def overlaps(a: Box, b: Box) -> bool:
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def merged(boxes: list[Box]) -> list[Box]:
    """Join boxes that overlap, since two flood fills can interleave inside one sprite."""
    pending = list(boxes)
    done: list[Box] = []
    while pending:
        box = pending.pop()
        overlapping = [other for other in pending + done if overlaps(box, other)]
        if not overlapping:
            done.append(box)
            continue
        for other in overlapping:
            (pending if other in pending else done).remove(other)
        group = [box, *overlapping]
        pending.append((min(b[0] for b in group), min(b[1] for b in group), max(b[2] for b in group), max(b[3] for b in group)))
    return done


def stacked(top: Image.Image, bottom: Image.Image) -> Image.Image:
    sheet = Image.new("RGBA", (max(top.width, bottom.width), top.height + GAP + bottom.height), BACKGROUND)
    sheet.paste(top, (0, 0))
    sheet.paste(bottom, (0, top.height + GAP))
    return sheet


def compose(panels: list[Panel], columns: int, max_width: int) -> Image.Image:
    """Lay panels out left to right with a label above each, wrapping at the column count or the width limit."""
    font = ImageFont.load_default()
    rows: list[list[Panel]] = [[]]
    row_width = 0
    for panel in panels:
        full_row = len(rows[-1]) == columns or (rows[-1] and row_width + GAP + panel.image.width > max_width)
        if full_row:
            rows.append([])
            row_width = 0
        rows[-1].append(panel)
        row_width += panel.image.width + (GAP if len(rows[-1]) > 1 else 0)
    widths = [sum(p.image.width for p in row) + GAP * (len(row) + 1) for row in rows]
    heights = [max(p.image.height for p in row) + LABEL_H + GAP for row in rows]
    sheet = Image.new("RGBA", (max(widths), sum(heights) + GAP), BACKGROUND)
    draw = ImageDraw.Draw(sheet)
    y = GAP
    for row, height in zip(rows, heights):
        x = GAP
        for panel in row:
            draw.text((x, y), panel.label, fill=LABEL_COLOUR, font=font)
            sheet.paste(panel.image, (x, y + LABEL_H))
            x += panel.image.width + GAP
        y += height
    return sheet


def token_cost(image: Image.Image) -> int:
    scale = min(1.0, READ_LONG_SIDE / max(image.size))
    return round(image.width * scale * image.height * scale / PIXELS_PER_TOKEN)


def grown(box: Box, pad: int, size: tuple[int, int]) -> Box:
    return (max(box[0] - pad, 0), max(box[1] - pad, 0), min(box[2] + pad, size[0]), min(box[3] + pad, size[1]))


def region_panel(before: Image.Image, after: Image.Image, box: Box, zoom: int) -> Panel:
    crop_before = zoomed(before.crop(box), zoom)
    crop_after = zoomed(after.crop(box), zoom)
    label = f"{box[0]},{box[1]} {box[2] - box[0]}x{box[3] - box[1]}"
    return Panel(label, stacked(crop_before, crop_after))


def parse_box(text: str) -> Box:
    x, y, w, h = (int(part) for part in text.split(","))
    return (x, y, x + w, y + h)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("out", type=Path)
    parser.add_argument("images", type=Path, nargs="+")
    parser.add_argument("--crop", type=parse_box, help="X,Y,W,H applied to every image")
    parser.add_argument("--zoom", type=int, default=1, help="integer nearest-neighbour zoom")
    parser.add_argument("--git", metavar="REV", help="put each file's version at REV before it")
    parser.add_argument("--changed", action="store_true", help="only the regions that differ, before over after")
    parser.add_argument("--pad", type=int, default=16, help="context pixels around each --changed region")
    parser.add_argument("--labels", help="comma-separated labels, one per image")
    parser.add_argument("--columns", type=int, default=4)
    parser.add_argument("--max-width", type=int, default=READ_LONG_SIDE)
    args = parser.parse_args()

    labels = args.labels.split(",") if args.labels else [path.stem for path in args.images]
    if len(labels) != len(args.images):
        raise SystemExit(f"{len(labels)} labels for {len(args.images)} images")
    panels: list[Panel] = []
    for path, label in zip(args.images, labels):
        if args.git:
            panels.append(Panel(f"{label} @{args.git}", load(path, args.git)))
        panels.append(Panel(label, load(path, None)))
    if args.crop:
        for panel in panels:
            if args.crop[2] > panel.image.width or args.crop[3] > panel.image.height:
                raise SystemExit(f"--crop reaches past {panel.label} ({panel.image.width}x{panel.image.height})")
        panels = [Panel(p.label, p.image.crop(args.crop)) for p in panels]

    if args.changed:
        if len(panels) != 2:
            raise SystemExit("--changed takes one image with --git, or a before and an after")
        size_both = (max(p.image.width for p in panels), max(p.image.height for p in panels))
        before, after = (Panel(p.label, padded_to(p.image, size_both)) for p in panels)
        regions = [grown(box, args.pad, size_both) for box in changed_regions(before.image, after.image)]
        if not regions:
            raise SystemExit(f"no pixel differs between {before.label} and {after.label}")
        changed_area = sum((box[2] - box[0]) * (box[3] - box[1]) for box in regions)
        if changed_area > 0.5 * size_both[0] * size_both[1]:
            print("most of the sheet differs, so sprites probably moved; compare one sprite with --crop instead")
        print(f"{len(regions)} changed regions" + (f", showing the first {MAX_REGIONS}" if len(regions) > MAX_REGIONS else ""))
        panels = [region_panel(before.image, after.image, box, args.zoom) for box in regions[:MAX_REGIONS]]
        print(f"each region: {before.label} above, {after.label} below")
    else:
        panels = [Panel(p.label, zoomed(p.image, args.zoom)) for p in panels]

    sheet = compose(panels, args.columns, args.max_width)
    sheet.save(args.out)
    print(f"{args.out} {sheet.width}x{sheet.height}, about {token_cost(sheet)} tokens to Read")
    long_side = max(sheet.size)
    if long_side > READ_LONG_SIDE:
        print(f"over {READ_LONG_SIDE} px, so a Read shrinks it to {READ_LONG_SIDE / long_side:.0%} and pixels blur; "
              "lower --zoom, narrow --crop or raise --columns")


if __name__ == "__main__":
    main()
