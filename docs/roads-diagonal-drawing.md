# Diagonal road drawing

Code reference for how diagonal road pieces draw, split from [roads-diagonal.md](roads-diagonal.md): sprite slots, the
roadside, strip spills, details and redraws. How a piece's ends bend into a straight or stop is in
[roads-diagonal-bend.md](roads-diagonal-bend.md). Read before changing a piece's sprites or `DrawRoadHalfPieces`.

## Drawing

`DrawRoadHalfPieces` draws the roadside's ground, the foundation, each piece's sprite at the height of the middle of
its half, then the street lights or trees. It draws no crosswalks, lay-bys or lights.

- Curve: `half_piece_curve.py` holds the end shape (`CONTROL` 6 with both ends alike, `LANE` 2, `DRIVE_SHIFT` 0.6).
  Its `__main__` checks the lanes against the stock tables. `road_scene.py` paints every run sprite (pieces, tapers, V,
  spread, open and capped ends, their strips, spills and kerb tips) from one distance field per road: `d` out from
  the asphalt edge, an open end's `END_KERB - along` folded in by max, joint and cap as clips. Classes come from
  the road's `Profile` (asphalt half width, kerb or bare edge, verge width): asphalt to 0, kerb to `END_KERB`,
  pavement to `END_APRON` more. Rows read OpenGFX's straight at 8 plus the asphalt half width plus `d`, columns
  along `road_x`, or across where the open end owns `d`, so the end kerb and its apron fall out of the same rows. A
  kerb's shade comes from the field's gradient (`lit_weight`), so a taper or end kerb needs no shade patch. The shade
  keeps to the kerb's inner `KERB_LINE` 0.5, and its outer half draws pavement rows, as the stock straight's kerb does
  (user, 2026-12-01: shaded a unit wide it read as a second grey band in the sidewalk). At normal zoom the line is
  0.75, since half a unit is under a pixel on a kerb along the screen's rows.
  `half_piece_sprites.py` keeps the centrelines and sampling helpers.
- Grain: 4x sprites are painted at 2x and scaled, so a kerb along the screen's rows would run flat for its source
  streak's length. `kerb_grain` steps each kerb pixel one grey up or down, seeded by the 1x pixel its tile point falls
  in, as OpenGFX's scaled kerbs vary block by block. Pieces, caps, bent stretches, junction kerbs and end kerb tips
  take it, never the asphalt, a tip keyed on the tile that draws it (on a slope its blocks run 1 to 3 rows). An apron
  inside the kerbs folds into the side pavement's 1.5 unit band by depth (`strip_pavement`), so it keeps the
  pavement's grain instead of one source row.
- Slots in `road_lights.grf`, from `SPR_ROAD_LIGHTS_BASE`, up to 446:
  - 392 to 395: the Road N-S and E-W icons and cursors (`art/road_diagonal/icons/`, cut by `diagonal_icons.py`).
  - 396 to 411: grass pieces (`SPR_ROAD_HALF_PIECES`). 412 to 427: paved pieces, the same 16 in the same order.
  - 428 to 446: `SPR_ROAD_PAVED_GROUND`, OpenGFX's grass ground recoloured to pavement, one per
    `SlopeToSpriteOffset`, only under a lone piece's or pair's stock corners. Slots from 479: roads-diagonal-junctions.md.
- A roadside's 16 pieces: first each track's piece with both ends diagonal, from `TRACK_UPPER`, then per track its
  three ends in `END_COMBOS` order: first end diagonal and second square, first square and second diagonal, both
  square. A piece's first and second edges are `PIECE_EDGES` (`ROAD_HALF_PIECE_EDGES` in C++): upper NE then NW, lower
  SE then SW, left SW then NW, right NE then SE. The bend art redraws combos 0 and 1 as spread ends and drops combo 2
  ([Bend across the joint](roads-diagonal-bend.md)). `RoadPieceSprite` picks through the strip table by the end kinds
  ([Piece end kinds](roads-diagonal-ends.md)): a V end its V slot, a spread end combo 0 or 1, a piece running on
  at one end only its taper, else `base + track`. A square end beside a piece that meets
  that edge draws run-on, since the two 45° cuts meet flush, but beside a lone piece or pair the taper, as they draw
  stock corners.
- Each piece sprite is a ground overlay offset as a tile's ground sprite, carrying road pixels only, drawn with
  `DrawGroundSpriteAt` at the half's height after the ground.
- Roadside, read as `DrawRoadBits` reads it, and set by `TileLoop_Road` from the town zone as on any road tile:
  - Snow or desert (`DrawRoadAsSnowOrDesert`): the snow ground and the grass pieces. The asphalt of OpenGFX's snow
    straight road differs from the grass road's only in grain, so pieces need no snow set.
  - Grass: grass ground and grass pieces. Barren: the same, with `PALETTE_TO_BARE_LAND` on the ground. Road works
    never start on a piece tile.
  - Paved, street lights and trees: grass ground, all paved pieces' strips (`SPR_ROAD_PAVED_STRIPS`), then the
    pieces. Pavement runs 2.5 units past a kerb as on a stock straight, then grass (user, 2026-11-19), bent halves too.
- The strip spills past a run's tile corners, which lie 5.66 units from its centreline, into the tile across
  (the verge layer of [roads-diagonal-casts.md](roads-diagonal-casts.md), for its 8 neighbours). That tile draws
  the spill over its ground: clear, trees, house, road or level crossing on an unpaved roadside, motorway and peel
  tiles under their lanes, and plain rail under its fences, skipping a corner a corner track covers. A depot's apron
  is paved and takes none. Stations, industries, objects and coast take none, since their own ground meets the strip
  as it meets any road. A paved straight takes no spills, except one with bent halves: it takes spills from neighbours
  beside or across a bent edge, since a bend's cast lays grass past its bent strip where a pair partner's strip crosses the
  inner corner. A neighbour beside the edge can spill on the stock half too, pavement over pavement. The bend layer
  draws before the verges on every roadside. A sloped piece tile draws its strip sloped (`SPR_ROAD_SLOPED_STRIPS`). Spills
  and sloped strips clip to the receiving ground's outline alone, as a flat strip clips to the stock tile, so from 2x
  up no grass pixel shows where two tiles' strips meet. A spill exists where it draws on any of the 19 slopes, and two
  share a sprite only where they match on all 19, since a slope maps a pixel to other tile points than flat ground does.
  A spill on a corner tile, across a vertex from its run tile, lies on the ground of the two run tiles beside that
  vertex carried on into it, not on its own (`side_ground`). On its own ground it kinked the outer edge in a V at each
  vertex of a run beside a raised vertex line, where those run tiles lift or drop their strips.
  `strip_spills.py` checks every run for missing pixels.
- Details (`DrawRoadDetails`, shared with `DrawRoadBits`, with its full detail, bridge and transparency checks):
  `RoadDetailLayout` gives a single piece its own lamp and trees on the strip (`_road_piece_lamps`, `_trees`), a pair
  one lamp (0x57E) at (8, 8) in its median, past the nose on a joined cap (`_road_pair_cap_lamps`), none on a
  cap whose asphalt covers that spot (`_road_pair_cap_lampless`, which `half_piece_tables.py` writes from
  `pair_caps.py` `cap_lampless`, so a painter change moves it too), and a junction tile those of its two roads still
  on the strip (roads-diagonal-junctions.md). `StreetLampSpots`
  reads the same layout for the night glow.
- A lone piece (`IsLoneRoadHalfPieceTile`: one piece, running on at neither end, with every end but a junction's joint
  meeting road, or none, or beside a straight on a mixed tile) is the stock corner, or the stock T on a mixed tile. A
  single piece with one end nothing meets is no lone piece: that end draws as a run's open end, as at every run
  length, and its other end diagonal into a piece, else square (an `Open` and `Taper` strip). A V tile's piece
  takes its open far end. A piece open at both ends stays the stock corner: two end caps, each 5.5 back, leave no
  asphalt on its 11.31 unit chord, and it is the first piece a player drags, so it must show as road. A mixed tile
  whose piece runs on at neither end stays the stock T, since the open far end drawn over its straight smudged.
- A flat lone piece draws through `DrawRoadBits`, so it takes the stock corner, roadside, lamps, trees and the motorway
  peel bend. A sloped one draws sloped ground and the stock corner clipped to its half at the half's height.
- A lone pair draws each stock corner and its road type overlay clipped to its own half by a SubSprite
  (`DrawHalfPieceStockCorner`), relative to the sprite origin so every zoom follows: at 1x upper keeps rows 0 to 14
  and lower 15 on, left columns 0 to 31 and right 32 on (`bend_seams.py` `clip_keep`). Its median lamp (0x57E) stands
  off the road at (3, 13) for upper and lower, (13, 13) for left and right. A pair with diagonal ends keeps (8, 8),
  its foot on a kerb.
- Any marked tile redraws the piece tiles beside it, and a marked piece tile its 4 road neighbours, through the hook in
  `MarkTileDirtyByTile`, so every command that marks its tile refreshes the ends beside it. `HalfPieceNeighboursChanged`
  marks every road neighbour, which reaches a V partner two tiles off too.
