# Diagonal drawing rewrite

Picked by the user on 2026-11-22, after an architecture review of the diagonal roads code. The look of diagonal roads
took about 80 fix commits at tile joins (kerbs, pavement rows, run ends, caps, arrows, grass gaps, cobbles). The
map model (m8 pieces, way bits, joints) is sound. The drawing model is not.

## What the review found

- A piece end is described by `RoadHalfPieceEnd`, which has 5 values where drawing needs about 8 kinds. About 8
  predicates rebuild the missing ones at each call site, and three different "runs on" rules exist. The sprite index
  offsets in `HalfPieceIndex` and `JunctionPieceIndex` are kept by hand against the generators' emit order.
- One road band is painted by four scripts in `tools/roadset/`: `half_piece_sprites.py`, `diagonal_junctions.py`,
  `pair_caps.py` and `strip_spills.py`. Their joins agree only through patches: a kerb shade flip copied into two
  files, the junction drawn as an overlay of changed pixels (with tolerance, slack and ease constants and phantom kerb
  removal), the caps' warped frame and blend strip, and a 944-line seam checker.
- Six ways to draw onto a neighbour tile (bent halves, junction halves, strip spills, kerb tips, cobble borders, held
  light posts), each with its own hook in about 8 tile types.
- The 45° junction gore is drawn at radius 1, not the user's pick of 2 (Look feedback in
  [diagonal-roads.md](diagonal-roads.md)). It was cut to hide a pavement knob and only the code page recorded it.

## Picked

"Rewrite": one renderer draws every diagonal sprite from one road scene per neighbour layout, cut per tile, so both
sides of a joint sample the same shape. The look rules of [diagonal-roads.md](diagonal-roads.md) stay as they are.

## Plan

1. After step 7 merges, a pure refactor with no change in the look: one end kind per piece end computed once, one
   overlay pass in fixed layers for drawing onto a neighbour tile, and the small fixes (the hard-coded crosswalk
   offsets in `piece_crosswalks.py`, the dead branch in `half_piece_curve.py`, a misplaced comment in `road_cmd.cpp`).
   Every scene in `tools/roadset/diagonal_show/` draws the same pixels before and after. Also checks whether a van
   leaves the drawn lane on a tapered end (`vans.sh`, `van_reach.sh`).
2. The renderer: one signed-distance road scene replaces the four painters and writes the sprite index table the game
   reads. The motorway look on pieces is built in it, and the 45° gore goes back to radius 2. Every diagonal sprite
   repaints, and the user gets one look check.

Each part carries the rule from 2026-11-22: after a second failed fix or a second defect in the same part, stop and
change the design before the next build.

## Progress

- Part 1 is done on `draw` and `drawp`: the end kinds, the strip table and the small fixes
  ([../roads-diagonal-ends.md](../roads-diagonal-ends.md)), 0 pixels different. A van on a taper stays on the drawn
  band. Its overlay pass moved to part 2.
- Part 2, first run (2026-11-23): `tools/roadset/road_scene.py` paints the run families (pieces, tapers, V and spread
  ends, open and capped ends, strips, sloped strips, spills, kerb tips) from one distance field, with an edge profile
  per road. Junctions, bent halves, pair caps and cobbles still use their old painters, so the branch shows visible
  joins where they meet ported pieces and cannot merge yet.
- The 45° gore knob at radius 2 comes from the gore's pavement tongue crossing onto a third tile that draws none of
  the junction. The cast pass below fixes it, not the radius.
- Part 2, second run (2026-11-23): the cast pass runs for the families the new painter draws
  ([../roads-diagonal-casts.md](../roads-diagonal-casts.md)). `tools/roadset/road_casts.py` writes `_road_casts`
  and `SPR_ROAD_CASTS` (166 casts), and one `DrawRoadCasts(ti, phase)` replaces the strip spill and end kerb tip hooks
  at every tile type, with 0 pixels different in every scene. Bent halves, junction halves, cobble borders and held
  posts keep their own hooks.
- Part 2, third run (2026-11-25): a taper is a kerb curve turning into the stock arm (`taper_band` in
  `half_piece_sprites.py`, [../roads-diagonal-bend.md](../roads-diagonal-bend.md)), so `pair_caps.kerb_check` passes
  and the grf builds with every check. But `taper_band` is a kerb distance, not an across coordinate, and callers read
  it as across: `bend_sprites.py`'s join check fails 160 of 296 runs at square ends, and the asphalt rows step by up to
  0.24 units across the square edge. `nearest_indices` queries a KD tree, byte for byte the brute-force result (strip
  check 10 minutes, the brute force over 67 on a loaded PC). The joint check ([../roads-diagonal-casts.md](../roads-diagonal-casts.md) Joint
  check) passes on all 96 strip scenes, once an open end's kerb cast stopped at its run-on edge like the verge.
- Part 2, fourth run (2026-11-25): the taper is a signed across u ([../roads-diagonal-bend.md](../roads-diagonal-bend.md)
  square end), easing in from the run-on edge as well as the square edge, since the paved kerb crosses the run-on
  edge 0.22 units from the corner. Only the band tapers: a dash on u's S line broke, so dashes keep the run-on line.
  `bend_seams.py` carries a pixel to a boundary along its road's across, and its join check passes all 296 runs with
  nothing skipped.
- Part 2, fifth run (2026-11-25): junctions draw through the cast pass
  ([../roads-diagonal-junctions.md](../roads-diagonal-junctions.md) Drawing). One field paints each junction's roads
  and fillets, and every tile within one of J, J included, draws the scene where it differs from its own roads drawn
  alone. J keeps its base pieces, since its pieces carry any of the 96 strips and a full cut by far ends would take 240
  sprites a roadside. The overlay and its tolerance constants, the across blocks and both junction halves hooks went.
  The 45 degree gore's tongue is cast onto the third tile, so its knob is gone at radius 2.
- Part 2, sixth run (2026-11-25): junctions proven. A cast onto A is flat only (5217 cast sprites, 6821 before), and
  grfcodec reads 64-sprite sheets. Bends and caps scenes 0 pixels different, every other difference lies on a
  junction. The gore's tongue draws whole across the third tile with no knob, kerbs run on across the joins, vans 0
  failures. Snow draws the grass cuts, and cobbled casts onto A still use the paved rows.
- Part 2, seventh run (2026-11-25): bends draw through the cast pass. The piece tile owns the bend scene, and its cut
  on the straight is a cast in a first Bend layer of the Ground phase, so other runs' verges lie over the grass it lays
  ([../roads-diagonal-casts.md](../roads-diagonal-casts.md)). The stock straight stands in only where the scene's
  colour equals the straight painted alone and the stock draws the same class there, since at 2x the painted kerb
  edge misses the scaled stock's. `DrawRoadStraightBentHalves`, the straight half painter and the 24 bent half sprites
  went, and the cobble set's 8 bent halves and 8 feathers with them; a cobbled straight draws the paved bend cast.
  The joint check passes all 216 scenes and `bend_seams.py` 0 flagged runs.
- Part 2, eighth run (2026-11-25): the Kerb layer is one rule for every scene, the scene's kerb class where it
  differs from the roads drawn alone, cut by the joint. Pair caps draw through the cast pass: the pair tile owns a cap
  scene, one field of both roads with the nose and fillet and no frame or blend strip, cast on its own tile (a 9th
  direction) and the 8 round it ([../roads-diagonal-bend.md](../roads-diagonal-bend.md)). A one-sided cap is keyed
  by the partner's whole drawing, 25 kinds a pair end, since a cut keyed by the far end alone missed other partner
  drawings by up to 1500 px. `SPR_ROAD_PAIR_CAP`, the cobbled cap sprites and `kerb_check` went. The joint check
  passes all 416 scenes, `bend_seams.py` 0 flagged runs, vans 0 failures; cap casts take `SPR_ROAD_CASTS` from 4928
  to 11730 sprites.
- Part 2, ninth run (2026-11-26): cobbled casts. Each cast with asphalt on a paved scene has a cobbled twin at
  `SPR_COBBLES_CASTS`, painted from its own scene's roads (`cobble_sprites.cobbled_cast`), and the dedup keys on the
  paved and cobbled sprite together: 12034 casts, 2948 with a twin, cobbles.grf 285 to 3233 sprites (88 KB to 420 KB).
  Against the eighth run's shots only `cobbles` and `cobbles_lit` change (530 px each, setts where the casts drew
  asphalt); joint check 416 scenes, `bend_seams.py` 0 flagged runs, vans 0 failures, regress 4 months ok. The look
  sheets for the user's check found two defects, left for the review: a V partner's cap draws a slab past the stub's
  outer edge (a poke-out, already in the eighth run), and at 1x a grass one-sided join keeps the running
  carriageway's edge shade 1 to 2 px, since `cap_distance` keeps the road's own d at its vanished inner edge.
- Part 2, tenth run (2026-11-26): the review's and the look check's fixes. A cap's end kerb and nose stop at the cap
  gap, so a V partner's far leg no longer draws a slab past the stub. A cap scene paints from the union field of its
  roads and fillets. Cobbled carriageways fill OpenGFX's asphalt specks, so no dash fragment shows on setts. A
  junction's cast onto A carries every slope, and a kerb tip's toward is the corner where the tip lies. Marks draw
  after the one-way arrows. Every tile type a scene reaches draws the casts, water kept out. A tile under a scene's
  road takes no tree or house. Casts: 10485 sprites, 1965 with a cobbled twin. The joint check passes all 416
  scenes. The one-sided join's 1 px edge band at the fillet's tangent points is left as a look question.
- Part 2, eleventh run (2026-11-26): draw cost. The tenth run drew a full 1920x1200 redraw 2x slower than before the
  rewrite at z2 and 3.5x at z4, since every tile read its 9 neighbours each phase. A halo bitmap
  ([../roads-diagonal-casts.md](../roads-diagonal-casts.md) Who draws them) skips tiles far from any piece. Three runs
  each, ms a redraw: before the rewrite z2 0.88-0.95, z3 1.13-1.26, z4 4.09-4.73; now z2 0.68-1.01, z3 0.81-1.04, z4
  2.91-2.97. Every scene shot 0 px against the tenth run.
- Part 2, twelfth fix (2026-11-26): a second review found a road drag asserting, since its exec cleared trees under
  a new scene's road that its test pass had priced as trees, and other paths (a roadside change, worldgen trees) left
  trees there. Clearing them was a write on other tiles. Trees under a scene's road now stay in the map and draw none.

## The cast pass

- Every diagonal drawing is a scene owned by one tile O: a run's strip, a junction (its J tile's roads, the stock
  straight's band included), or a pair cap. A cut is the scene's field sampled at tile T's pixel points, T within one
  tile of O.
- Each tile T draws through one `DrawRoadCasts(ti, phase)` that asks itself and its 8 neighbours. A generated
  `_road_casts[scene][direction][layer]` gives a cast index or 0, and the sprite adds T's slope offset, as spills do now. Cuts
  are deduplicated by pixels, so empty and repeated cuts cost nothing.
- Layers, bottom to top: cobble borders of T's plain arms, cast verge (pavement, aprons), cast road (asphalt, kerb,
  dashes, own scene first), cobble borders of junction arms. Then T's marks (crosswalks, arrows, light bases). Then
  cast kerb tips, so a kerb stays above the marks, and held light posts. Every tile type that draws spills or tips
  today calls the two phase groups instead and keeps its own clip.
- Spills, kerb tips, bent halves and junction halves all become casts. J draws its scene where it differs from its
  own pieces, by exact equality, so the overlay's tolerance constants went.
- The joint check composites every cut of a scene and diffs it against the scene painted once, 0 px. `bend_seams.py`
  keeps what it cannot see: generated pixels judged against the ideal line and against stock pixels at a boundary.

## Steps left (agent minutes)

The rewrite merged on 2026-11-26 after two reviews. At a one-sided pair cap the user picked the U-turn bulb over a
square end and a turning bay (2026-11-26): a pair's sides are one-way, so without it a bus that drives in is stuck, as
on a one-way straight, where a two-way straight's dead end lets it turn. The bulb merged the same day, with 17 cap kinds
a pair end. The motorway profile moves to the step 7 rebase, where motorway pieces can be laid and shot in game, and its
look goes to the user with the median question.

Cobble borders stay stock-tile art: `DrawCobbleBordersAt` and `SPR_COBBLES_BORDER` draw an asphalt patch on a cobbled
stock tile's arm where the street leaves the old centre, on tiles that often have no diagonal, so the stock tile owns
them and no scene carries them.

Motorway profile: diagonal pieces of Motorway are refused today (`IsRoadHalfPieceType` in `road.h`,
[../roads-diagonal.md](../roads-diagonal.md)). The renderer's profiles are `road_scene.PROFILES` (paved, grass, snow:
band half width, edge class, end kerb, apron); the motorway look is in [../sets-motorway.md](../sets-motorway.md)
(`motorway_sprites.py`, `motorway_tiles.py`). The step adds a motorway profile drawn through the same scenes, strips
and casts, and needs one decision first: whether it also lets Motorway lay pieces (a diagonal motorway is a pair, its
carriageways one way each), or only draws the look for a later step to enable.
