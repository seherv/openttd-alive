# Road set: motorway art, peels and their shows

Shared build rules are in [sets.md](sets.md). The road types, junctions, lay-bys, yards and light posts are in
[sets-road.md](sets-road.md).

- `motorway_show/run.sh <dir> <binary>` lays each motorway side by hand with `peeps_motorway`: an L with a bend, a
  tunnel and a bridge a side, the sides parting round a gap, a slip that splits off one side past a ramp and merges
  back, a gantry waypoint on each axis, and a strip per axis that climbs to a bridge head and down to a ramp. The
  `MotorwayShow` AI joins roads at the ramps, bridges a road over and runs
  buses ramp to ramp, one per gantry ordered through it, logging wrong-way moves and each ramp, bend, parting, slip,
  bridge, tunnel and gantry pass. A test patch below checks each refusal, merges, splits, removal and a waypoint's build
  and removal, and `peeps_motorway info` prints each tile's kind, flow and median edges.
  The motorway looks Gemini repainted live in `art/motorway/`.
- `diamond_show/run.sh <dir> <binary>` builds two diamond interchanges on a straight motorway pair, on the original
  acceleration model, each crossing road one console drag that bridges both sides. Diamond 1's slips are road dragged
  up to the kerb into ramps, then made one-way in one drag over the ramp. Diamond 2's are 2 tiles of motorway off a
  split or into a merge, joined by two-way road. Between the diamonds, break drags check each bridge or refusal: over a
  single carriageway, onto a junction or a house, too long at `max_bridge_length = 3`, ending on the motorway, and
  one-way over a ramp with and without its slip. The `DiamondShow` AI runs buses end to end and to each crossing road,
  plus a pair per side at
  diamond 1 where a through bus follows an exiting one, and logs wrong-way moves, each exit and entry used, and speeds
  per tile through each exit (`DIAM speed`). It fails on an unexpected bridge or refusal, a shift-drag estimate
  that differs from the cost, a wrong-way or stuck bus, an unused slip, or a failed `check_caches` or `peeps_check`.
- Motorway art (DESIGN.md Highways): `motorway_tiles.py` picks each tile's pieces from its neighbours as the engine
  will (lanes, then each long edge as median half or shoulder, ramps, tapers, ends, bend arcs) and holds the `SHEETS`
  that draw every piece. `motorway_mockup.py <sheet> <count> [--size 2K]` sends a sheet's guide to Gemini into
  `art/motorway/<sheet>/try_<n>.png`, `motorway_sprites.py` cuts the picked try (`CUT`, 0) into `art/motorway/cut_0/`,
  and `motorway_scene.py` lays it out as motorway_show's L in `mockup_0.png` and `contact.png`. `LATER_SHEETS` add
  only pieces the first sheets lack, from the try `PICKS` names, except that every sloped straight comes from the
  `SLOPE_SHEETS` (`hills_x`, `hills_y`), and the cut adds road speckle and paint wear as junction_sprites.py does. A
  long edge's rails and edge line come from the sketch, not Gemini's pixels, which wander by a pixel along a tile and
  stepped at every join: `sketched_rails` lays whole rows per screen column (`column_beam`, `column_posts`),
  `column_line` the line, in `EDGE_LINE_SLOT`. Lane dashes are drawn in code as well (`dashed`), and the median keeps
  only Gemini's shrubs, in `GRASS_GREENS` with the tile's ground round them
  ([roads-diagonal-motorway-look.md](roads-diagonal-motorway-look.md) X3, X13, X14). Decks have no see-through holes,
  and a median before a bridge head takes the plain median's hedge. `PIECE_PICKS` cuts a named piece from another
  sheet's try: the Y ramps from `straight_y`'s second, which has no zebra stripes, and the X shoulders before a road
  at the low end from `straight_x`'s second, since the first drew a slip curving off there.
- Peels ([design](design/motorway-interchanges.md)): a slip peels when its first tile is a flat bend turning alongside
  and it runs straight alongside for 3 more tiles (`peel_end`; the engine also wants a road slip one-way). J and the 2
  lanes after it must be flat plain straights (no road end, bridge, tunnel or slope, no ramp on the lanes), no peel
  tile may hold a waypoint, and a motorway slip runs on past its fourth tile into no road end or bridge. Two peels
  drawing on the same tile edge both meet square on, while peels on opposite edges may share lane tiles. The engine's
  copy is `MotorwayPeelAt` in motorway.cpp, which also wants a road slip's straights one-way with the carriageway's flow
  and ordinary road with no tram or lights. The ramp or merge tile J and the 2 carriageway tiles after it take a
  `LongPeel` band in place of that edge's,
  `<peel|mpeel>_<edge>_<out>_lane<k>`, and the 4 slip tiles a whole-tile `LongPeel`, `..._slip<k>` (`mpeel` for a
  motorway slip). The slip's outer rail swings out in one smooth S over the first 3 tiles (`TAPER_LENGTH`), a painted
  hatched gore ends in a nose, and a road slip fades into OpenGFX's road pixel for pixel, with no centre line, being
  one-way (`road_handover`). `long_peel_paint`
  sketches them and `motorway_sprites.py`'s `long_peel_cuts` cuts them into cut_0 from that sketch with a plain
  straight's texture (`shipped_lift`), since no Gemini sheet draws them. Their rails and lines take a plain edge's
  raster and slots, so they meet the straight's with no jog.
  `motorway_scene.py --long-peel` draws both axes' diamonds as the engine will pick them in
  `art/motorway/long_peel.png` and its 2x.
- `peel_show/run.sh <dir> <binary>` saves `save/peel.sav`, per axis a road and a motorway diamond that peel and
  controls that must not, for `ui_shot.sh` with `peeps_vehshot` lines.
- `ramp_show/run.sh <dir> <binary>` builds every row of the ramp tool's page ([ui/ramp-tool.md](ui/ramp-tool.md)) and
  checks it. `ramp_show/drive.sh <dir> <binary>` has the `RampDrive` AI run 2 buses along each of 16 motorway strips,
  whose 3 or 4 interchanges nothing but the motorway joins. A strip fails on a refused ramp, a stop the buses skip or
  a bus that stands on one tile for 3 days. It takes 20 s.
- `motorway_grf.py [checkout]` ships the cut as `media/baseset/motorway.grf` in a jgrpp checkout (default `jgrpp/`) at
  `SPR_MOTORWAY_BASE`, its `slots()` in the order
  `SPR_MOTORWAY_*` and `DrawMotorwayTile` in motorway.cpp index, so a new piece changes all three. The engine picks each
  tile's pieces as `tile_pieces` does: a band or lanes with two end features at once, which no piece draws, take the plain
  one, and a tunnel mouth keeps the road type's look while the tile before it narrows as before a bridge head.
- A flat straight's end that no motorway, diagonal piece, ordinary road or bridge takes on is a dead end
  (`IsMotorwayDeadEnd`, K14 in [roads-diagonal-motorway-look.md](roads-diagonal-motorway-look.md)). `paint()` stands
  an end rail `DEAD_RAIL` (0.5) in from the tile's end, each edge drawing its half in the straight's own rail
  raster, stops the asphalt behind it as a piece's cap does, turns the edge lines along one line `DEAD_LINE` in and
  drops the dash beside it. No sheet draws a dead end: `cut()` cuts each of `dead_end_pieces()` from the art spot of
  the piece without it, so the ground matches the straight's. A dead end's pieces come with each feature the other
  end can hold (`dead_end_lanes`, `dead_end_bands`), since a carriageway one tile longer than its partner ends on a
  tile whose median closes at the other end. An end stays open where its tile's pieces have no dead end: on a slope,
  on a ramp or merge tile, on a tile a peel's lane piece draws an edge of, and on a joint tile, which a diagonal
  piece's cut draws. Only the joint tile's end is queued (TODO.md). The other three stay open, not queued
  (user, 2026-12-01).
  A slope keeps only a ramp taper or a bridge narrowing, at one end. One-way arrows lie on every 4th tile as one of
  motorway.grf's sprites at the tile's middle with an arrow per lane, level, sloped or on a bridge head's deck. A
  tunnel mouth's or a two-way ramp, merge or split tile's arrows go to the nearest one-way tile that can take
  them (`DrawsMotorwayArrow`).
- `motorway_pieces.py` paints the diagonal cuts a strip at a time (`strip_cells`), one strip a worker of
  `WORKERS` (8). A `CutPainter` reuses what several cuts read alike: each tile's field and dashes across a
  strip's jobs, its rail runs across slopes and Blocks, each tile's rail samples per side, and each rail
  layer whose inputs match one already laid. A Block scene takes each pixel's nearest line point from the last
  one on the same point, and rail fills are kept by a hash of their polygons (`COVERS`). The output is byte for
  byte what one paint per cut gives. Cells keep each slope and zoom as its own zlib bytes (`packed_layer`).
- `kept` keeps each strip's cells (`strip_cells`) and pair slots (`pair_slots`) in `tools/roadset/cells_cache/`
  (git-ignored, about 60 MB) under a hash of `motorway_pieces.py`'s local imports, the cut art and the palettes
  (`CELLS_INPUTS`), so `motorway_grf.py`, the cut check and each of their workers make each once. A probe that
  patches `motorway_pieces` calls `painted_cells` and `grouped_slots`, or its results land under the unpatched hash.
- Painting every strip's cells takes about 3.5 minutes at 8 workers.
- `motorway_cut_check.py` checks a strip a worker: its cells, then its border Blocks with one `CutPainter`, and
  hands the cells back for the group checks, which run in the same pool after the partner search builds each group
  (`partner_groups`). Caches keyed by a Block keep a few entries, so a worker stays near 440 MB. With cells
  painted the full check takes 11 minutes at 8 workers. Alone, one strip spends 28 s on its Blocks and 10 s on its
  groups. The partner search reads most strips' pair slots, 8 s each to work out, so without `kept` every worker
  made them again and the check took 45 minutes.
- A diagonal piece's arrows are `piece_arrows.py`'s `motorway_piece_arrows`: 8 sprites at
  `SPR_MOTORWAY_PIECE_ARROWS`, a track's two ways, the ordinary one-way piece's arrow on the middle of each of the
  carriageway's two lanes, 2.5 units either side of the half's middle. `DrawsMotorwayPieceArrow` puts them on every
  4th piece of a run across the screen and every 6th of one down it, by map coordinate, about 128 and 96 pixels
  apart at 1x beside a straight's 143, and only on a piece that runs plain to both edges. A piece that bends into a
  straight, a capped end and a lone pad take none, so a run under 6 pieces can show none (user asked for arrows on
  diagonals, 2026-12-12).
- `motorway_arrows.py` draws the 24 arrow sprites in code into `art/motorway/arrows/`, which `motorway_grf.py` ships
  last: `arrow_shape.py`'s arrow and paint, the diagonal pieces' too, laid on each level or sloped tile's plane and on
  each bridge head's deck, at 1x and 2x, the 4x the 2x doubled. Each arrow sits on its lane's middle, read from the
  painted far edge line and lane line, a road tile's on cut_0's slopes sheet and a head's on its deck piece. The near
  lane is taken as wide as the far one, since the guardrail hides the near edge line on many tiles and a head's front
  railing on the ramps rising toward the camera. A head's deck lanes are about 0.6 as wide as the road's, so its arrows
  narrow by as much. A search moves a tile's two arrows along together, and each across by under a pixel, to where their
  white and grey pixels follow the shape most closely with their centre on the middle. The tool fails on an arrow whose
  pixels sit over 0.05 px off it. A road slot's middles average the sheet's tiles that draw it, so on a lone or parted
  carriageway, whose lines sit a little elsewhere, an arrow sits up to 0.23 px off its own tile's lines at 1x. The
  bridge's own front railing stands in front of a head's deck, so it hides the arrow pixels under it, and the tool fails
  when it hides over a fifth of a head's arrows.
