# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Draw and count the industry regions a `peeps_regions` dump holds (regions.sh writes them).

Each dump prefix gives `<prefix>.bits` (region bits per tile, two bytes each, one in older dumps) and `<prefix>.txt` (industries and station
rings). The picture puts tile x across and y down, so it is the game's map turned 45 degrees: land by region, the
coast and islands tinted, and a square per industry coloured by the region its type belongs in. Prints per type how
many industries there are and how many stand in their type's region. Also prints the island crews against the mainland
ones.
"""

import argparse
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

LAND, HILLS, HILLSIDE, PLAINS, NEAR_TOWN, COAST, RIVER, ISLAND, TOWN_CORE = (1 << i for i in range(9))

GROUND = {
    "water": (70, 110, 160),
    "mountain tops": (150, 144, 140),
    "hillsides": (150, 118, 88),
    "plains": (140, 170, 96),
    "rough lowland": (178, 172, 128),
}
COAST_TINT = (224, 204, 150)
ISLAND_TINT = (196, 150, 206)
MARKS = {
    "hills": (24, 24, 24),
    "hillsides": (20, 96, 44),
    "plains": (240, 208, 40),
    "low banks": (240, 132, 32),
    "island": (220, 36, 36),
    "coast": (204, 40, 204),
    "plains near a town": (248, 248, 248),
    "town edge": (120, 230, 120),
    "any": (60, 216, 228),
}


def in_region(bits: int, region: str) -> bool:
    match region:
        case "any":
            return True
        case "hills":
            return bool(bits & HILLS)
        case "hillsides":
            return bool(bits & HILLSIDE)
        case "plains":
            return bool(bits & PLAINS)
        case "plains near a town":
            return bits & (PLAINS | NEAR_TOWN) == PLAINS | NEAR_TOWN
        case "town edge":
            return bits & (PLAINS | NEAR_TOWN | TOWN_CORE) == PLAINS | NEAR_TOWN
        case "low banks":
            return bool(bits & LAND) and not bits & HILLS and bool(bits & (RIVER | COAST))
        case "coast":
            return bool(bits & COAST)
        case "island":
            return bool(bits & ISLAND)
    raise ValueError(region)


def read_dump(prefix: Path) -> tuple[np.ndarray, list[dict], list[tuple[int, int, int, int]]]:
    lines = (prefix.with_suffix(".txt")).read_text().splitlines()
    w, h = (int(v) for v in lines[0].split()[1:3])
    bits_path = prefix.with_suffix(".bits")
    tile_bytes = bits_path.stat().st_size // (w * h)
    bits = np.fromfile(bits_path, dtype=np.uint8 if tile_bytes == 1 else "<u2").reshape(h, w)
    industries = []
    rings = []
    for line in lines[1:]:
        kind, rest = line.split(" ", 1)
        if kind == "ring":
            rings.append(tuple(int(v) for v in rest.split()))
            continue
        head, name, rule, placed, tile_bits, island, jobs, daily = rest.split("|")
        _, x, y, ind_type = head.split()
        industries.append({
            "x": int(x), "y": int(y), "type": int(ind_type), "name": name, "rule": rule, "placed": placed,
            "bits": int(tile_bits), "island": island == "1", "jobs": int(jobs), "daily": int(daily),
        })
    return bits, industries, rings


def draw(bits: np.ndarray, industries: list[dict], rings: list[tuple[int, int, int, int]], out: Path, scale: int) -> None:
    land = (bits & LAND) != 0
    colour = np.empty(bits.shape + (3,), dtype=np.float32)
    colour[:] = GROUND["water"]
    colour[land] = GROUND["rough lowland"]
    colour[land & ((bits & PLAINS) != 0)] = GROUND["plains"]
    colour[(bits & HILLS) != 0] = GROUND["mountain tops"]
    colour[(bits & HILLSIDE) != 0] = GROUND["hillsides"]
    coast = (bits & COAST) != 0
    colour[coast] = colour[coast] * 0.55 + np.array(COAST_TINT) * 0.45
    island = (bits & ISLAND) != 0
    colour[island] = colour[island] * 0.5 + np.array(ISLAND_TINT) * 0.5
    image = Image.fromarray(colour.astype(np.uint8)).resize((bits.shape[1] * scale, bits.shape[0] * scale), Image.NEAREST)

    pen = ImageDraw.Draw(image)
    half = 3 * scale
    for ind in industries:
        cx, cy = (ind["x"] + 1) * scale, (ind["y"] + 1) * scale
        pen.rectangle((cx - half, cy - half, cx + half, cy + half), fill=MARKS[ind["rule"]], outline=(0, 0, 0))
    for x, y, w, h in rings:
        pen.rectangle((x * scale, y * scale, (x + w) * scale - 1, (y + h) * scale - 1), outline=(255, 64, 64), width=scale)

    legend_rows = [(name, GROUND[name], False) for name in GROUND] + [("coast tint", COAST_TINT, False), ("island tint", ISLAND_TINT, False)]
    legend_rows += [(f"industry for {name}", rgb, True) for name, rgb in MARKS.items()]
    row_h = 16
    legend = Image.new("RGB", (image.width, row_h * ((len(legend_rows) + 2) // 3) + 8), (38, 40, 44))
    pen = ImageDraw.Draw(legend)
    col_w = image.width // 3
    for i, (name, rgb, mark) in enumerate(legend_rows):
        x, y = 8 + (i % 3) * col_w, 4 + (i // 3) * row_h
        box = (x + 2, y + 2, x + 10, y + 10) if mark else (x, y, x + 12, y + 12)
        pen.rectangle(box, fill=rgb, outline=(0, 0, 0) if mark else None)
        pen.text((x + 18, y), name, fill=(220, 220, 214))
    sheet = Image.new("RGB", (image.width, image.height + legend.height))
    sheet.paste(image, (0, 0))
    sheet.paste(legend, (0, image.height))
    sheet.save(out)


def report(prefix: Path, industries: list[dict]) -> None:
    by_type: dict[str, list[dict]] = defaultdict(list)
    for ind in industries:
        by_type[ind["name"]].append(ind)
    print(f"{prefix.name}: {len(industries)} industries")
    for name, inds in sorted(by_type.items(), key=lambda item: item[1][0]["type"]):
        rule = inds[0]["placed"]
        inside = sum(in_region(ind["bits"], rule) for ind in inds)
        hills = sum(bool(ind["bits"] & HILLS) for ind in inds)
        plains = sum(bool(ind["bits"] & PLAINS) for ind in inds)
        coast = sum(bool(ind["bits"] & COAST) for ind in inds)
        island = sum(bool(ind["bits"] & ISLAND) for ind in inds)
        print(f"  {name:<26} {len(inds):>3}, {inside:>3} in {rule:<18} hills {hills:>3} plains {plains:>3} coast {coast:>3} island {island:>3}")
    for name, inds in by_type.items():
        on_island = [ind for ind in inds if ind["island"]]
        mainland = [ind for ind in inds if not ind["island"] and ind["jobs"] > 0]
        if not on_island or not mainland:
            continue
        for label, group in (("island", on_island), ("mainland", mainland)):
            jobs = sum(ind["jobs"] for ind in group) / len(group)
            daily = sum(ind["daily"] for ind in group) / len(group)
            print(f"  {name} {label}: {len(group)}, {jobs:.1f} jobs, {daily:.1f} units a peep day, {daily / max(jobs, 1):.2f} a job")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefixes", nargs="+", type=Path, help="dump prefixes, as given to peeps_regions")
    parser.add_argument("--out", type=Path, help="picture of the first dump")
    parser.add_argument("--scale", type=int, default=1)
    args = parser.parse_args()
    for i, prefix in enumerate(args.prefixes):
        bits, industries, rings = read_dump(prefix)
        report(prefix, industries)
        if i == 0 and args.out:
            draw(bits, industries, rings, args.out, args.scale)


if __name__ == "__main__":
    main()
