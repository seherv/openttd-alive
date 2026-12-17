# Diagonal piece ends

Code reference for how a piece end is read from the map and turned into a sprite and a drive lane. Read before
changing `GetRoadPieceEnds`, a caller of it, or the strip order in `tools/roadset/strip_spills.py`.

## End kinds

- `GetRoadPieceEnds(t, track)` (`road_cmd.cpp`) gives each end of a piece one `RoadPieceEnd` (`road_map.h`), first edge
  then second as `ROAD_HALF_PIECE_EDGES`. Every reader takes the kind from it: drawing, spills, kerb tips, feathers,
  bends, crosswalk signs, the drive tables and `peeps_diagroad ends`.
- One "runs on" rule: `RoadHalfPieceRunsOnAcross(t, track, side)` is true when the tile across `side` holds the
  parallel piece opposite `track`. `RoadHalfPieceContinuesAcross(t, side)` asks it for any piece meeting `side`, and
  only a V tile's joint tells the two apart.
- The kinds, in order:
  - `RunOn`: runs on into the parallel piece across its edge.
  - `Diagonal`: meets a piece across that draws diagonal to the edge, or ends a line that goes on at neither end (a
    pair off a junction with no run on either side).
  - `Taper`: fits no other kind while the other end runs on, opens or caps, so it ends square as a stock corner does.
  - `Open`: nothing meets the edge, so the strip stops short with an end kerb (`HalfPieceEndOpen`).
  - `IntoStraight`, `IntoV`: spreads its bend across the edge into a plain straight or a right-angle piece
    (`RoadHalfPieceSpreadAcross`).
  - `Capped`, `CappedThrough`: a junction tile's joint end, through when a piece runs on across the joint.
  - `StockCorner`: a lone piece or lone pair, which draws and drives the stock corner.
- An end takes the first kind that fits. A `Taper` needs the other end settled, so an end that fits none waits
  for a second pass: `Taper` if the other end is `RunOn`, `Open`, `Capped` or `CappedThrough`, else `Diagonal`.
- `GetRoadPieceDriveEnd` maps a kind to the drive tables' `RoadPieceDriveEnd`: `RunOn` and `CappedThrough` drive
  diagonal, `StockCorner` square, `Open` the cut-back lane, `IntoStraight` and `IntoV` their spread, and `Diagonal`,
  `Taper` and `Capped` the fallback, which eases onto the stock lane at the edge. A van on a taper keeps to the drawn
  band at every point, both drive sides and ways.

## Strip table

- `tools/roadset/half_piece_tables.py` writes `src/table/road_piece_strips.h`. `RoadPieceStrip(t, track)` reads
  `_road_piece_strips[first kind][second kind][track - TRACK_UPPER]`, a strip index, or `ROAD_PIECE_NO_STRIP` for a pair
  of kinds the map never makes (it asserts).
- A strip indexes every per-strip table in strip order: `_road_piece_bands`, `_road_casts`,
  `SPR_ROAD_PAVED_STRIPS`, `SPR_ROAD_SLOPED_STRIPS` and `_road_piece_strip_sprites`.
- `_road_piece_strip_sprites[strip]` is `{family, place}`. `RoadPieceSprite(strip, paved)` is
  `_road_piece_families[family] + (paved ? _road_piece_family_sprites[family] : 0) + place`, since each family block
  holds its grass sprites, then the same count paved.
- Families: 0 pieces (16), 1 V ends (8), 2 square tapers (8), 3 open ends (40), 4 junction pieces (16), 5 junction
  pieces that spread (8).
- The strip order is `strip_spills.strip_ends()`, each strip a track and two drawn end shapes. The kind to shape map is
  `PIECE_END_SHAPES` with `drawn_shapes` in `half_piece_tables.py`: a V or a straight end draws the other end diagonal
  unless it is open or capped. Part 2's renderer writes the same header.
- Strips 6, 9, 12 and 15 (a square end at both edges) have no kind pair that reaches them, since `GetRoadPieceEnds`
  never yields `Taper` at both ends.
