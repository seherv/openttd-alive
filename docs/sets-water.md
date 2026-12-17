# Water art

The tidal flats overlay for water depth step 5a ([design/water-depth.md](design/water-depth.md) Round 1, look B). A
water tile with a sand corner (under 2 m, `WATER_SAND_DEPTH`) draws one of these sprites over its shaded water. Tools
live in `tools/water/`, art in `art/water/flats/`. `uv run tools/water/flats_grf.py [--jgrpp <dir>]` builds them into
`media/baseset/water_flats.grf`, which the engine loads at `SPR_WATER_FLATS_BASE`
([water-depth-code.md](water-depth-code.md) Look).

## What it is

- 15 corner masks (bit 1 north, 2 east, 4 south, 8 west of the tile's diamond, set when that corner shows sand)
  times 8 variants, 64x31 at normal zoom like the stock flat water sprite, offsets (-31, 0), with alternatives for 2x
  and 4x zoom (see Zoomed in).
- Sand pixels are opaque warm slots 35, 36, 118, 119 and 37 that meet the stock beach line (118, 119, 167). Every
  other pixel is index 0, so the animated water shows between them. No half alpha. The grey-green slots 29, 30 and 57
  read as white frost on dark water at normal zoom.
- The sand share runs bilinear from the corners (`PEAK` 0.11 at four sand corners, `FADE_POWER` thinning it), so it
  fades from sand corners toward deeper ones, and a shared edge gets the same share on both tiles. A full tile reads as
  sandy water, not solid sand.
- Sand pixels go where a blue noise threshold mask on the 128x64 pattern (void and cluster, `BLUE_SIGMA`) is under the
  share, so sand spreads as even grains with no clumps ([design/water-depth.md](design/water-depth.md) Round 2). A
  grain is a pair of pixels side by side (`GRAIN_WIDTH`, the ground being squashed 2:1) in one colour, since single
  pixels lost their colour at normal zoom.
- Variants: every sprite is a window on one 128x64 ground pattern that repeats over the screen. A tile at (x, y) shows
  the window at (32 (y - x), 16 (x + y)) mod the period, so its sand continues into each neighbour's for any pair
  of masks. The engine picks `variant_of(x, y)` in `flats_art.py`, a function of (x + y) and (x - y) mod 4. The pattern
  repeats every 4 tiles. The first try with 2 variants (period 64x32) showed its lattice on a wide flat.

## Zoomed in

- The stock water and land around the sand have normal zoom sprites only. At 2x and 4x zoom each of their pixels shows
  as a 2x2 or 4x4 square. A 2 px grain scaled up the same way read as a 4x2 dash or an 8x4 bar.
- The 2x and 4x sprites draw each grain as a speck one normal zoom pixel big, the size of the pixels around it. The
  specks come from a speck sheet at normal zoom size (`art/water/flats_specks/`), scaled by 2 and 4 into the zi2 and
  zi4 alternatives (`water_flats_2x.png`, `water_flats_4x.png`). They cover the same diamond as the water.
- Specks are the grains under twice the share, one pixel each. The sand area then matches normal zoom, and every grain
  seen at normal zoom keeps a speck in its place with its colour. A speck takes its grain's left pixel on even rows and
  its right pixel on odd rows, so two grains side by side never make touching specks. The masks, variants and pattern
  window stay the same, so sand still runs across tile joins.

## Rerun

- `OPENROUTER_KEY_FILE=~/.openrouter_key uv run tools/water/flats_draw.py <count> <work dir>` draws Seedream pictures
  of wet rippled sand (0.018 USD each). Copy the pick to `art/water/flats/sand.png`. The first draw's pick is `sand_1`.
- `uv run tools/water/flats_art.py [picture]` cuts it: the middle blended with a half shifted copy so it wraps,
  squashed 2:1 to the screen ground, its lightness ranks set to slots by the shares in `SAND_RAMP`, darkest first,
  then `gemini_cut.grain` over the wrapped picture with the narrow flat test the port art uses. The picture gives
  each grain its colour, the blue noise mask its place. It writes `sprites.png`, `sprites.json` and `preview_2x.png`
  into both `art/water/flats/` and `art/water/flats_specks/`.
- `uv run tools/water/flats_preview.py <shot.png> <depth.npy> <heights.png> <tile x> <tile y> <out dir>` composites the
  sprites onto a headless shot with its depth map, beside the old speckle stand-in. A shot's water pixels each map to
  their tile's sprite pixel by the tile's north corner on screen.
