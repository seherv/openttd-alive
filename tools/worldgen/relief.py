# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "pillow"]
# ///
"""Render a heightmap screenshot as a shaded relief map, to judge ranges, passes, plains and valleys by eye.

The game's heightmap screenshot scales each tile's level by 256 / (peak + 1), so the peak comes back from the greys
used. Water is blue, land runs green to brown to grey with height, and a light from the north west shades the slopes.
Prints a line of level shares per input: water, plains (level 1 to 4), hills and mountains. `--water` paints water from
the topography shot maps.sh keeps beside each heightmap (`t<seed>.png` for `h<seed>.png`), so streams above sea level
show too.
"""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image

STOPS = [
    (0.00, (92, 140, 82)),
    (0.15, (128, 160, 92)),
    (0.35, (176, 168, 110)),
    (0.60, (150, 118, 88)),
    (0.85, (140, 136, 132)),
    (1.00, (220, 220, 216)),
]
WATER = np.array([70, 110, 160], dtype=np.float32)
# The topography shot's colour for every water tile, sea and river alike.
TOPO_WATER = (28, 68, 140)


def levels(path: Path) -> np.ndarray:
    raw = np.asarray(Image.open(path).convert("L"), dtype=np.int32)
    seen = set(np.unique(raw).tolist())
    top = max(seen)
    # Grey is floor(256 * level / (peak + 1)), so neighbouring peaks share a top grey and only the full set tells them apart.
    for peak in range(1, 256):
        greys = [256 * level // (peak + 1) for level in range(peak + 1)]
        if greys[-1] == top and seen <= set(greys):
            return np.searchsorted(greys, raw).astype(np.float32)
    raise SystemExit(f"{path}: greys fit no peak, not a heightmap screenshot")


def colour_ramp(t: np.ndarray) -> np.ndarray:
    out = np.zeros(t.shape + (3,), dtype=np.float32)
    for (t0, c0), (t1, c1) in zip(STOPS, STOPS[1:]):
        inside = (t >= t0) & (t <= t1)
        f = ((t - t0) / (t1 - t0))[inside][:, None]
        out[inside] = np.array(c0) * (1 - f) + np.array(c1) * f
    return out


def render(h: np.ndarray, peak_scale: float, water: np.ndarray) -> np.ndarray:
    gy, gx = np.gradient(h)
    shade = np.clip(1.0 + (gx + gy) * 0.35, 0.45, 1.5)
    colour = colour_ramp(np.clip(h / peak_scale, 0, 1)) * shade[..., None]
    colour[water] = WATER
    return np.clip(colour, 0, 255).astype(np.uint8)


def topography_water(heightmap: Path, shape: tuple[int, ...]) -> np.ndarray:
    topo_path = heightmap.with_name("t" + heightmap.name.removeprefix("h"))
    topo = np.asarray(Image.open(topo_path).convert("RGB"))
    if topo.shape[:2] != shape:
        raise SystemExit(f"{topo_path}: {topo.shape[:2]} differs from the heightmap's {shape}")
    return np.all(topo == TOPO_WATER, axis=-1)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("heightmaps", type=Path, nargs="+")
    parser.add_argument("--peak", type=float, default=0, help="level drawn white, default each map's own peak")
    parser.add_argument("--shrink", type=int, default=1, help="divide the picture's size by this")
    parser.add_argument("--water", action="store_true", help="paint water from the topography shot beside each heightmap")
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    for path in args.heightmaps:
        h = levels(path)
        peak = args.peak or h.max()
        water = topography_water(path, h.shape) if args.water else h == 0
        picture = Image.fromarray(render(h, peak, water))
        if args.shrink > 1:
            picture = picture.resize((picture.width // args.shrink, picture.height // args.shrink), Image.Resampling.BOX)
        picture.save(args.out_dir / f"{path.parent.parent.name}_{path.stem}.png")
        land = h > 0
        n = h.size
        print(
            f"{path.stem}: peak {int(h.max())}, water {np.sum(~land) / n:.0%}, level 1-4 {np.sum(land & (h <= 4)) / n:.0%},"
            f" 5-{int(peak * 0.45)} {np.sum((h > 4) & (h <= peak * 0.45)) / n:.0%}, higher {np.sum(h > peak * 0.45) / n:.0%}"
        )


if __name__ == "__main__":
    main()
