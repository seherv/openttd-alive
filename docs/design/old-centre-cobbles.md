# Old centre cobbles

Streets in a town's old centre are drawn cobbled, so a player sees the old centre at a glance. This is look A,
picked by the user in [Seeing the old centre](council-wishes.md). The zone is saved: 7x7 tiles from 1,000
residents and 9x9 from 5,000. Kerbs, pavements and crosswalk bars stay OpenGFX pixels. Only the asphalt between
the kerbs changes, and it loses its lane dashes.

The look is granite fans (Bogenpflaster), drawn as road ground sprites at normal zoom alone. We dropped photo
textures and a native 2x cut (2026-11-19). Both drew far more detail than the OpenGFX pavement beside them.

## Method

- `tools/roadset/cobble_sprites.py`, run from `tools/roadset/`:
  - `guide`: a 2560x1440 sheet of the 15 flat ground sprites, each the real OpenGFX sprite at 2x, every pixel
    drawn 4 wide, with the stone layout drawn into the carriageway. `guide.json` keeps where each cell sits,
    since the pick keeps that layout. The stored sheet has 2 more cells, straights with a sett row at both
    ends, which `cut` skips.
  - `guide-diagonal`: `guide_diagonal.png`, a second sheet of the 20 diagonal sprites the setts are laid on (each
    run-on piece, bent half and V end) at 2x, painted as the straights' cells. Their boxes join `guide.json` under a
    `diagonal:` prefix.
  - `draw N`: N Seedream redraws of the sheet as OpenTTD pixel art. `pick N` keeps one as `picked.png`. With
    `--diagonal`, both work on `guide_diagonal.png`, its pulls and `picked_diagonal.png`.
  - `cut`: registers each cell of the pick on the guide and takes it down to normal zoom, one sprite pixel per 8x8
    pick block. `cut --diagonal` cuts `picked_diagonal.png` into `sprites_diagonal.npz` (The diagonal cut).
  - `figures`: prints the figures below for the pavement, the asphalt and the cobbles.
  - `preview <shots> <out>`: puts the cut sprites into the carriageway pixels of game shots, doubled at 2x and 4x as
    the game doubles a sprite with no zoomed-in art. `--source guide` previews the code layout instead.
- Art in `art/old_centre/cobbles/granite_fans_v2/`: `guide.png` with `guide.json`, `picked.png`, the cut
  `sprites.png`, and its boxes and offsets in `sprites.json`. For diagonals `guide_diagonal.png`,
  `picked_diagonal.png`, the cut `sprites_diagonal.npz`, and `sprites_diagonal.png`, its 20 cells drawn, to look at.
- Shots: town 0 (Puerto de la Merced) on `tools/testbase/standing.sav` with a 9x9 centre from
  `peeps_council centre 0 296 516 4` (tiles 292,512 to 300,520), by day, names off. `screenshot big` runs at
  `gui.zoom_min` 1 and 0 for 2x and 4x, in separate runs, since a screenshot sees the last zoom set. The preview
  keeps every pixel a house, lamp or vehicle covers.

## The cut

- Each block's pick pixels split into stone and joint (darker than the block median by `JOINT_DROP`), averaged
  apart. A pixel's lightness is its stone, pulled toward its joint by the dark share times `sett_joint`.
- Contrast around `TARGET_LIGHTNESS` (39 L*, between palette greys 5 and 6), then quantised to greys 2 to 9
  with a little lightness noise (`DITHER`) and OpenGFX grain. The street takes greys 4 to 6.
- Arcs come from the layout, not the pick. Every second row joint (`ARC_EVERY`) at normal zoom is a one pixel
  line darkened by `arc_drop`, as are the joints between the gutter rows and the fans and between the two
  fans. Only these, since darkening every row joint stripes the street.
- Tints: a sett whose pick stones on the tile lean pink or blue keeps that tint, and `WARM_SHARE` (3 in 10) of the
  other setts, picked by a hash of the sett id, turn rust brown. A tinted sett keeps its tint on the carriageway
  pixels it covers at least 60%, and only with at least 3 of them, so it is a whole stone or none.
- Zone edge: on an arm leaving the zone, OpenGFX's asphalt covers whole setts, each with a chance falling from 1 at
  the tile edge to 0 at `FEATHER_DEPTH` (7 units) in, by the sett's mean distance. The asphalt breaks up into the
  cobbles over half a tile instead of ending on a straight line. Lane dash pixels in the patches take asphalt greys.
  A side arm, one that crosses the middle square's fans as a T's lone arm does, takes its own overlay. A sett that
  any ground sharing an overlay lays differently stays cobbles, so the asphalt never cuts a stone in half.

## The diagonal cut

- `cut --diagonal` registers the 20 cells of `picked_diagonal.png` under the straights' guide match and drift checks,
  and keeps per cell each normal zoom pixel's lightness without arc lines, its tint, and its sett key: the sett id
  with its run, upper and lower one run, left and right another, since a run's two tiles lay one grid. A sett split by
  a tile edge has one key in both sprites.
- Each sett's tint is settled once, from its pick colour over all cells, so a split sett is rust brown on both sides
  or on neither.
- `grf` draws every diagonal sprite from it (`art_painted`). A pixel a cut cell lays with the same sett takes that
  cell's lightness and tint. Each sett takes its tone averaged over all cells, so a sett split by a tile edge has one
  tone on both sides. A pixel no cell lays with its sett borrows a donor sett's detail, picked by key, around the
  sett's own tone. Tapered and spread pieces draw most of their pixels this way: the taper lays the band again, so
  `piece * square square` matches few cell pixels. Arc lines follow each sprite's own layout. Kerbs, crosswalk bars
  and feathers are untouched.
- Diagonal setts cover fewer whole pixels. Their arcs cross the pixel grid at another angle. So the straights'
  settings drew them lighter, flatter and greyer. The cut matches the cut straights' figures instead, measured on
  the cells as `grf` draws them: the rust brown share whose pixels come closest (0.3, as on the straights), then the
  lightness offset and contrast factor whose cells come closest to the straights' mean L* and step (-0.5 L*, x1.6).
  The diagonal cells then measure 36.9 L*, step 4.63 and 22% rust brown, against the straights' 36.8, 4.61 and 22%.

## Figures

Measured at normal zoom on the 15 flat sprites: L* is the mean lightness, shades are slots covering 1% of
pixels or more, the step is the mean L* difference between neighbouring pixels, and differ is the share of
neighbours on another slot. Pavement is OpenGFX's beside the kerbs. Asphalt is the carriageway's greys under 9,
which leaves out the dashes and their halo along with the lightest asphalt grey.

| ground | L* | shades | step L* | differ |
|---|---|---|---|---|
| pavement | 45.9 | 4 | 4.13 | 0.53 |
| asphalt | 33.8 | 6 | 4.28 | 0.52 |
| the native 2x cut | | 6 | 8.85 | 0.73 |
| cobbles | 36.8 | 6 | 5.62 | 0.64 |

## Strength and lightness

The user picked the stronger of two cuts (2026-11-19): arc lines 8 L* deep (`ARC_DROP`), joints pulled darker
(`SETT_JOINT` 0.4) and contrast 0.24, so the arcs read at 2x and 4x. A softer cut at the pavement's figures showed the
arcs only faintly.

A dark grey street (a mean of 28) read too close to the asphalt, so the user asked for a brighter, redder street
(2026-11-19). It now sits at 37, between the asphalt's 34 and the pavement's 46, and its rust brown setts set it
apart from both. A grey street at the pavement's lightness reads as pavement. Warm setts on 45% of the street read as
brick, 30% as a mixed stone street.

## Look choices

- Arc size: 2 arcs across the carriageway, between gutter rows, so each arc is about 3.25 tile units wide (7 px at
  1x). 10 rows of setts a tile, 1.6 units deep. The count must be even, since setts stagger every other row.
- Arcs follow the street axis and bulge along travel. The row period divides the tile and every tile has the same
  arcs across, so fans meet across tile edges with no break.
- Gutter rows: one straight row of setts along each kerb, 1.25 units wide. They frame the fans.
- Junction layout: the middle square takes the through street's axis (a T its through pair, a cross and a corner
  the X axis). Side arms carry their own fans and end on the middle's gutter row, which runs across their mouths.
  Where the middle's axis meets a kerb with no arm, a row closes the fans.
- Colour: mid grey, low contrast, with about 3 setts in 10 rust brown (palette 114 to 117). The guide also makes about
  one sett in 20 bluish, cut to the blue-greys (16 to 21).
- Rust brown, picked by the user (2026-11-19) over 3 other mixes on town 0. The house bricks' own ramp (124 to 127)
  read as loose bricks. Rose and khaki granite came closer to the asphalt, and porphyry with violet grey (130 to 133)
  read blue.

## Cost

4 Seedream pulls cost 0.072 USD, pull 2 picked. With the first round's photo textures, 0.162 USD in all. The 1x cut
came from the same pick at no cost. The diagonal round (2026-11-22): 4 pulls of `guide_diagonal.png` for 0.072 USD.
They matched 0.89 to 0.92 on average. Pull 3 was picked (0.916, lowest cell 0.88). 0.234 USD in all. `cut` refuses a
cell that matches its guide under 0.75. A good pull scores about 0.93. Since a wrong box matches as well as a right
one, `cut` also refuses a cell whose stored guide differs from the cell drawn again by over 4 per channel
(`GUIDE_DRIFT`).

## Defects not fixed

- At normal zoom the fans read as texture, not arcs, since a 7 px arc has too few pixels.
- The DOS palette's greys are neutral, so the street's warmth comes only from its rust brown setts.

## Engine facts

- Ground at normal zoom alone is enough. The sprite cache doubles a sprite to the zoom-in levels it lacks
  (`ResizeSpriteIn`, `jgrpp/src/spritecache.cpp:221`), as it does OpenGFX. `light_sprites.py` `write_grf` takes
  an item with zoom 1 only, as the plain junctions in road_lights.grf already ship.
- Paved town road ground is always the base sprites from `SPR_ROAD_PAVED_STRAIGHT_Y` (1313) on, by road bits:
  `GetRoadGroundSprite` (`jgrpp/src/road_cmd.cpp:2568`). Overlay road types draw their ground over it in
  `DrawRoadOverlays`, so the asphalt stays under any road type sprite.
- A NewGRF Action 5/A replacement of the base sprites is global, as the road set does for the plain junctions
  1315-1319. Road type variable 0x44 (`jgrpp/src/newgrf_roadtype.cpp:90`) gives the closest town's `HouseZone`,
  not our zone. No NewGRF can therefore draw cobbles only inside the old centre (also docs/sets-road.md).
- `DrawRoadBits` (`jgrpp/src/road_cmd.cpp:3218`) knows a ground set by `ROAD_GROUNDS` (:3034, paved, grass,
  cobbles). It draws the junction crosswalks for that set (`DrawJunctionCrosswalks`, :3065) and zebras by set
  (`DrawRoadLightGround`, :3266). A lay-by lead asserts a straight ground (:3268). Motorway tiles leave earlier
  through `DrawMotorwayTile` (:3232).
- `InOldCentre(tile)` (`jgrpp/src/peeps/peep_zone.cpp:123`) is a saved bit per tile, cheap to read while drawing.
- Diagonal roads: `DrawRoadHalfPieces` (road_cmd.cpp:3405) draws grass or snow ground and then a half piece
  from road_lights.grf at the half's height, and returns before crosswalks and lights. Its paved pieces are
  resampled from OpenGFX's straight road by `half_piece_sprites.py` (docs/roads-diagonal-drawing.md).

## The engine step

Merged into peeps as jgrpp e8b8227594.

- When `InOldCentre(tile)` holds and the tile's ground is the paved town road (no overlay road type, no snow, desert or
  grass roadside), `DrawRoadBits` swaps the paved ground for the cobbles (`CobbledRoadGround`). `ROAD_GROUNDS` gains
  them as set 2 (`COBBLES_GROUND_SET`), so crosswalks and zebras pick them up. The lay-by lead assert widens to the
  set.
- `DrawCobbleBorders` draws a border overlay, the zone edge's asphalt patches, on each arm whose neighbour tile is
  outside the zone, over the ground and under the crosswalks.
- No save change and no game state. The zone is already saved, and draw time chooses the look. Adding or dropping an
  old centre marks its tiles and the ring around them dirty, since the edge tiles of an old centre beside it draw
  border overlays that depend on it.
- The sprites ship in their own `cobbles.grf` (at `SPR_COBBLES_BASE`, after `SPR_DEPOT_ART_BASE`'s chain), loaded
  after coverage_marks.grf, since diagonal roads grew road_lights.grf. `light_sprites.py` writes it with road_lights.grf
  (`cobble_sprites.cobble_items` from the cut, then the casts' cobbled twins) and sets `COBBLES_SPRITE_COUNT`:
  - 19 grounds in `GetRoadSpriteOffset` order, normal zoom only. The 4 slopes shear the cut straight up the slope onto
    OpenGFX's own sloped sprite, so the kerbs match the asphalt neighbours.
  - 16 border overlays: 4 flat by `DiagDirection`, 4 flat for a side arm, then for each inclined slope its raised
    arm and its low arm. A sloped tile needs 2 per slope, since each arm sits at another height. `CobbleMiddleAxis`
    mirrors the tool's `middle_axis` to tell a side arm.
  - 16 crosswalks in `JunctionCrosswalkSprite` order and 6 zebras (X, Y, the 4 slopes), painted on the cobbles
    with the setts' grain at every zoom, as the paved ones are.
  - 2 no-trucks signs, X and Y, at every zoom ([council-first-wishes.md](council-first-wishes.md) Trucks off the
    old centre).
  - 2 no-trucks plates, X and Y, at every zoom, hung on a lit junction's light post (same section).
  - 200 diagonal sprites at `SPR_COBBLES_DIAGONAL`, one per paved road_lights.grf sprite in the order of
    `COBBLED_DIAGONAL_BLOCKS` (pieces, V and square ends, junctions, open ends, crosswalks),
    which `DiagonalRoadSprite` maps. Each keeps its paved sprite's kerbs, and the setts follow the run of
    `cobble_diag_preview.py`'s layout A, eased into a straight's fans at a spread end. Crosswalks keep the bars alone.
    The setts come from the diagonal cut (The diagonal cut).
  - 24 feathers at `SPR_COBBLES_PIECE_FEATHERS`, 8 a block: a piece's ragged edge running on (2 per track), a
    piece's end spread into a straight, and its end spread into a V.
  - The cobbled twins of the road casts at `SPR_COBBLES_CASTS`, one per sprite of the first
    `ROAD_CAST_COBBLED_SPRITES` in `SPR_ROAD_CASTS`, normal zoom only: a cobbled junction's, bend's or pair cap's
    cut on the tiles round it, its asphalt laid with setts by the scene's own roads
    ([../roads-diagonal-casts.md](../roads-diagonal-casts.md) Table and sprites).
- Drive-through road stops and lay-bys draw the cobbles too, through `CobbledRoadGround` and `DrawCobbleBorders` in
  `DrawTile_Station`, since old centres hold bus stops. A lay-by's widening and tapers draw over them as cut. Custom
  bridge heads and road waypoints draw them through `DrawRoadBits`.
- Diagonal roads (diagonal roads step 5e, [diagonal-roads.md](diagonal-roads.md)): `DiagonalRoadCobbled` cobbles a
  paved piece tile in the zone, and `CobbledRoadGround` stops refusing them. These draw from the cobbled
  sprites: pieces, pair caps, piece junctions and their halves, piece crosswalks, and a zone straight's bent half.
  A piece whose end runs on or spreads across an edge into a tile outside the zone draws a feather there, on a slope
  and on a junction tile too (under its overlay), and so does a bent half whose piece tile is outside. An arm under a
  bent half takes a border overlay when the piece tile is outside the zone, and an arm under a junction half takes it
  over the half.
- The old centre never changes the crosswalk layout walkers and lights read: a cobbled tile takes the same piece
  crosswalks, spills and bent straight crosswalks as a paved one, drawn from the cobbled copies.
- Still asphalt in an old centre: level crossings, road depots, road yards, plain bridge ramps, tunnel portals,
  overlay road types, tram-only tiles, motorways and their peel roads. A zone tile beside one of those gets no border
  overlay, since it only marks the zone's edge.
- Every way in carries the no-trucks sign, diagonal entries too ([council-first-wishes.md](council-first-wishes.md)
  Trucks off the old centre).
