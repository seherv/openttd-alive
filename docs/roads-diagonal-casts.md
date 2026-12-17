# Diagonal road casts

How a tile draws the parts of its neighbours' diagonal roads that fall on it. Design:
[design/diagonal-drawing-rewrite.md](design/diagonal-drawing-rewrite.md), The cast pass.

## Model

- A scene is one diagonal drawing owned by one tile: a piece's strip, by its strip index
  ([roads-diagonal-ends.md](roads-diagonal-ends.md)), on a paved run tile that is no lone piece or lone pair
  (`CastsRoadScenes`), or a junction on its flat J tile of either roadside (`OwnsRoadJunctionScene`, row
  `96 + 224 * paved + RoadJunctionScene`, [roads-diagonal-junctions.md](roads-diagonal-junctions.md) Drawing), or a
  bend: a piece end spreading into a straight, owned by the piece tile (`RoadBendScene`, row `544 + 8 * ground +
  2 * straight's edge from NE + (piece is left or right)`, ground grass, paved, then snow or desert; barren draws grass
  with `PALETTE_TO_BARE_LAND` unless snow covers it, road works on grass draw grass), or a pair cap, owned by the pair tile (`RoadPairCapScene`, rows after the bends,
  `PAIR_CAP_SCENES` per roadside, [roads-diagonal-bend.md](roads-diagonal-bend.md)), or a square end's taper into a
  plain stock road tile, owned by the piece tile (`RoadTaperScene`, rows after the caps, 8 square ends per kind, a
  straight then a corner arm, per the stock tile's ground as a bend takes it, then per the piece's far end, run on or
  open, barren on grass alone
  (`RoadScenePalette`), `road_tapers.py`). A cast is the scene's cut on a tile beside its owner, one of 8 directions,
  or for a cap or a taper also on its own tile, the 9th `ROAD_CAST_DIRECTIONS` entry (`CAST_DIRECTIONS` in
  `road_casts.py`), drawn at the tile's middle height.
- Each cast belongs to a layer, and each layer to a phase. Layers, bottom to top (`RoadCastLayer`):
  - Bend: a bend's cut on the straight it spreads into (`tools/roadset/road_bends.py`), always flat. The scene is the
    bent band over the ground inside the half at the joint edge (`half_depth`). The stock straight shows where the
    scene's colour equals the straight painted alone and the stock draws that point as the same class; the cut is the
    rest, since at 2x the painted straight's kerb edge misses the scaled stock's by a pixel. It draws first, so other
    runs' verges, a pair partner's strip crossing the bent half, lie over the grass it lays past its bent strip. The
    straight finds its bends itself (`GetRoadStraightBends`).
  - Verge: a run's paved strip between its two edges, since past them the next tile on the run draws its own. It is
    the old strip spill: the strip past a run's tile corner on the tile across it, and an open end's apron. A
    one-sided cap's pavement off the pair tile goes here too, since its scene draws the ending carriageway's strip.
  - Road: a junction's or cap's scene where it differs from the tile's own roads drawn alone, on A and the third tiles
    or on the cap's own tile and the tiles round it, and a taper's on the stock tile's quarter at the shared corner
    and on its piece where the joined band differs from the eased strip. Off the pair tile a one-sided cap's road layer
    leaves out its pavement.
  - Kerb: every scene's kerb cut, cast the same way: the scene's kerb class where it differs from the roads drawn
    alone, cut by the joint at the strip's edges, since past its run-on edge the next piece draws its own kerb.
- Phases (`RoadCastPhase`): Ground draws after the receiving tile's ground, Road after its own pieces, caps or stock
  road (on a tile with no road, right after Ground), Marks after its crosswalks and one-way arrows, a lone piece's too,
  so a kerb across them stays on top. `ROAD_CAST_LAYER_PHASES` maps each
  layer to its phase.
- Within a phase the order is layer, then direction in `ROAD_CAST_DIRECTIONS` order, then the owner's tracks.

## Table and sprites

- `tools/roadset/road_casts.py` builds every scene's casts (`scene_casts`, one worker per scene in
  `light_sprites.py`) and writes `table/road_casts.h`: `_road_casts[scene][direction][layer]` is a `RoadCast`, the
  cast's first sprite plus one in `SPR_ROAD_CASTS` (0 for none), whether it is sloped, and its toward offset.
- A scene projects the same few centrelines onto the same tile pixels at every slope, layer and neighbour, so
  `half_piece_sprites.py` caches `piece_line` and its builders (their arrays read-only) and keeps each worker's KD
  trees and `nearest_indices` answers, keyed by the arrays' bytes. The joint check's workers read the casts from the
  fork, not from each task. On 8 workers the casts take about 4 minutes and the joint check 1.5. Most of what is left
  is `nearest_indices` on pixels the memo has not seen.
- A cast onto a neighbour has a sprite for each of the 19 slopes in `SlopeToSpriteOffset` order, a junction's onto A
  too, since A can hold a sloped half or bare raised land. A bend's lies only on a flat straight and a cap's on its own
  tile at the tile's middle height, so both are flat alone, as are a taper's onto a corner arm and its own tile; a
  taper's onto a straight is sloped. Casts alike on all their slopes share their sprites, whatever scene or layer makes them, so the count (`ROAD_CAST_SPRITES`) is the
  generator's, and the block comes last in road_lights.grf.
- Cobbled twins: a paved scene's road or bend cast with asphalt has a twin in cobbles.grf at `SPR_COBBLES_CASTS`, at
  the same place in its block, normal zoom alone. The scene's painter (`scene_surface`, `bend_surface`) takes a
  `cobbles` hook that lays the cut's asphalt with setts by the scene's own roads (`cobble_sprites.cobbled_cast`,
  shifted to the receiving tile), so the setts run on across each tile join. Dedup keys the paved and cobbled sprites
  together, and the casts with a twin come first, so `ROAD_CAST_COBBLED_SPRITES` counts a prefix. `DrawRoadCasts`
  draws the twin where `DiagonalRoadCobbled` holds for the owner, or for a bend for the straight it lies on.
  `light_sprites.py` writes cobbles.grf too (`cobble_sprites.cobble_items`, then the twins) and sets
  `COBBLES_SPRITE_COUNT`.
- `grf_sheets.py` `write_grf` writes sheets of 64 sprites: grfcodec decodes a sheet from its top for each sprite,
  so one sheet of 5000 sprites took 4 minutes and 64-sprite sheets take seconds, byte for byte the same grf.
- A cast's toward offset is the receiving tile's corner it lies at, as a step from that tile's middle, and an edge
  offset means either corner of that edge. A verge cast's points back at the scene's tile. A kerb cast's is the corner
  where the open end's tip lies, the strip tile's vertex nearest the cap (`road_casts.py` `tip_corner`), so a corner
  track's ballast hides the tip only when it covers that corner (`CastMeetsTrack`).

## Joint check

- `tools/roadset/road_joints.py`: a `Scene` paints each layer at any tile's points and lists its `Cut`s. The check
  places every cut on its tile on flat ground, layer by layer, and diffs it against the scene painted once over its
  own tile and the 8 around it, at 1x, 2x and 4x. 0 pixels different is the pass.
- `light_sprites.py` runs it on every strip, junction, bend, cap and taper scene after the casts are cut and stops the build on a difference, before
  writing the grf. A new kind of scene joins as a `Scene` of its own paint and cuts.
- The scene paints from the same field and the same cut at the run edges as the casts, so the check catches crop,
  offset, dedup and table index errors only. A gap or double where a cast stops and the next piece takes over, a wrong
  toward offset and the 18 sloped variants pass it. The next run tile's own sprite is not in the scene yet.

## Who draws them

- Every tile type that can lie beside a run calls `DrawRoadCasts(ti, phase, tracks, sides)` for every phase, each at
  its own place: road tiles, road waypoints and custom bridge heads in `DrawRoadBits` (Ground on an unpaved roadside
  or a paved straight's bent sides only, `sides`); motorway and peel tiles under their lanes, a gantry's too; plain
  rail and level crossings under their rails, skipping each corner a corner track's ballast covers (`tracks`, read
  against the toward offset); stations by their ground, an airport's marks between Road and Marks.
- A tile with no road of its own draws all three phases at once (`DrawAllRoadCasts`) right after its ground and under
  its buildings: clear land, trees, houses under their NewGRF yard and path sprites, road and rail depots, industries,
  objects, tunnel mouths and bridge heads.
- Water takes no casts, since pavement on water reads as a pier: water tiles, a tree or bridge head on a shore, a
  half-water rail tile, buoys, docks, oil rigs, and industry and object tiles on water.
- A tile that takes a scene's Road layer gets no new tree or house (`TakesRoadCast`, the scene lookup `DrawRoadCasts`
  reads): trees are never planted, added or spread there, and a town builds no house there. Trees already there, from
  worldgen, a roadside or snow change or a road built beside them, stay in the map and draw none (`DrawTile_Trees`).
  A road change writes no other tile, since a drag's test pass would not price it. A house already there stays and
  draws over the cast.
- `_half_piece_halo` (`road_map.h`) holds a bit a tile, set on the 3x3 round a tile whenever `SetRoadHalfPieces` writes
  pieces, reset by `AllocateMap` and rebuilt from the map by `AfterLoadGame`, never cleared otherwise. `DrawRoadCasts`
  returns at a clear bit. Only drawing reads it: not saved, and `TakesRoadCast` keeps its full scan.
- A new kind of scene joins as rows of `_road_casts` after the caps and a draw in `DrawRoadCasts` by its owner; a new layer as one `RoadCastLayer` value, its phase and its `CAST_LAYERS` name in
  `road_casts.py`.
