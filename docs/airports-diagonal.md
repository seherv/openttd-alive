# Diagonal airport pieces

Runways and taxiways laid across tiles on half-tile tracks, as autorail lays rail
([design/modular-airports-build.md](design/modular-airports-build.md) step 7). The pieces themselves are in
[airports-code.md](airports-code.md), the mover in [airports-planes.md](airports-planes.md), the look in
[airports-look.md](airports-look.md). Read this before changing a diagonal piece, the run walk or the autorail drag.

## Pieces on the map

- A diagonal piece lies on one half-tile track: `TRACK_UPPER` and `TRACK_LOWER` run east to west on screen,
  `TRACK_LEFT` and `TRACK_RIGHT` north to south. A tile holds one piece, and the other half stays grass.
- Only runways and taxiways go diagonal. Stands, hangars, terminals and fuel farms stay 4-direction.
- m8 bit 8 marks a diagonal piece and bits 10..9 hold its track minus `TRACK_UPPER` (`IsDiagonalAirportPiece`,
  `GetAirportPieceTrack`). Its direction bits stay NE. No save version: no saved field changed.
- A diagonal piece meets the two tile edges its track meets (`AirportPieceHasEdge`), so it joins a neighbour only
  across those, and only when that neighbour meets the shared edge too.
- A run walks like rail (`GetHalfTileRun`): from the start piece's track, each next piece sits on the tile its
  trackdir exits to, on `NextTrackdir`. A drag whose end tile is not on that line is refused, both ways tried.

## Length

- A diagonal piece counts `DIAGONAL_PIECE_TENTHS` (7) tenths of a tile, its centreline running half a tile corner to
  corner. `ModularRunway::Tiles` rounds down, `RunwayPiecesFor` gives the pieces a need takes (`ceil(tiles * 10 / 7)`).
- A runway is a run of one track line. `ModularRunway::track` is the start piece's track, `start` its lower tile.
  `Forward` rolls east or south. `RollHeading` turns a roll into the plane's heading: on a diagonal runway the compass
  point 45 degrees left of the roll, so reversing the roll still turns the plane round.

## Build refusals

- A runway piece meeting a runway of another line edge to edge: `STR_ERROR_AIRPORT_RUNWAY_BENDS`. Join the two with a
  taxiway.
- A diagonal runway over a runway piece on another track, or a runway over a diagonal one:
  `STR_ERROR_AIRPORT_RUNWAYS_CROSS`. Straight runways may cross ([airports-atc.md](airports-atc.md) Runway crossings).
- A diagonal taxiway over a diagonal one of the other track, a taxiway over a diagonal runway, or a diagonal taxiway
  over a straight runway: piece in the way. Planes cross a runway only straight over, so the far side would not join.
- A diagonal runway piece against the side of a straight one, or the reverse: `STR_ERROR_AIRPORT_RUNWAY_BENDS`, since
  the straight piece paves its whole tile and the two would overlap without joining. Two straight ones may still meet
  in a T.
  A diagonal taxiway over a straight one keeps it, since a straight taxiway joins across every edge. A straight one
  over a diagonal one widens it to straight.
- A drag off the map's edge stops at the edge and is refused with the generic error.
- Remove by drag takes the pieces of one track along a diagonal drag (`CmdRemoveAirportPieces` with a track), or
  every piece of the kind in an area, diagonal ones too. A piece under a plane is refused: aircraft in the way.

## Planes

- The mover rolls a plane to the middle of the edge the next piece shares, then on to that piece's middle. It stops
  to turn there when a diagonal piece bends the way, and holds one plane per tile.
- A middle piece of a diagonal runway meets only its run's next pieces, so planes leave the runway at its end pieces
  only, a lander rolling to the far end or turning back. Exits off the middle would need a rule for the grass half.
- Taxi paths pass only edges both pieces meet. A path crosses a straight runway only straight over, from taxiway to
  taxiway, and never crosses a diagonal runway.
- A roll runs from the middle of the piece the plane taxied to, a piece counting `TILE_SIZE` along the heading either
  way. The circuit and the approach line up on the runway's heading, eight compass points.

## Look

- A diagonal piece's layout is the land's ground (`GetAirportLandLayout`). `DrawModularAirportMarks` paves a
  runway's half with `SPR_AIRPORT_ART_RUNWAY_HALF` plus the track, and a taxiway's strip by its ends
  ([airports-look.md](airports-look.md) Taxiway strip), then the paint.
- Runway paint by place, near being the pieces to the closer end: edges on every piece, the threshold on the end
  pieces, the number on the next in, a parallel runway's letter on the one after, centre dashes on the rest. No
  touchdown bars. Numbers read 09 and 27 for the upper and lower lines, 18 and 36 for left and right.
- Taxiway paint: the yellow centreline in two halves, each bending square into a straight neighbour, and a hold line
  at an edge onto a runway the taxiway joins across.
- The windsock stands on the grass half of the runway's second piece.
- Lights: white edge lights half a piece apart along both edges, every other one with a pool, each drawn by the
  piece whose half it falls in, the threshold's green and red rows, green taxiway centre lights and blue edge lights.
  `DIAGONAL_APPROACH_LIGHTS` (4) approach lights run past each end, a piece's length apart, on the tile each falls
  on, the first with a crossbar.
- `IsTaxiArm` asks both pieces for the shared edge, which keeps the old rules for stands, hangars and fuel farms.

## Toolbar

- Runway and taxiway drags snap like autorail but mark whole tiles as the road drags do (`HT_RAIL | HT_TILE_BORDER`,
  `VPM_RAILDIRS`). On mouse up the drawstyle's direction is
  the track: a half-tile one builds a diagonal run from the start tile, X or Y a straight one, a single tile taking
  that axis.
- Remove mode switches the place mode to `HT_RECT` and drags an area (`SetRemove` writes `_thd.place_mode`).
- A runway or taxiway drag's Length tooltip reads runway tiles (`GetAirportDragTiles`), a diagonal piece counting 0.7
  rounded down, so it matches the ticks. Other drags keep autorail's tiles of track.
- Tick labels that would touch are lifted above the one before (`SpreadTickLabels`), spaced as drawn at `Out2x`.
- The runway drag's preview walks the run past the cursor to the longest need, a tick in the middle of the piece each
  need ends on (`SPR_AIRPORT_DIAG_TICK`), and the strips of `ForEachApproachStripTile` past both ends. A diagonal drag
  next to an existing runway does not extend its strips.

## Sprites

- `tools/airport_marks/airport_marks.py` `diagonal_sprites()` draws the paint after the straight sprites in
  `SPR_AIRPORT_DIAG_*` order: edges, centre, threshold, number, letter, hold, tick. The taxiway halves
  (`SPR_AIRPORT_DIAG_TAXI`, by track, edge and whether the neighbour is straight) come last. Each is masked to its
  track's half, the ticks excepted. A mark's frame runs `u` along the heading over the piece (0 to 16) and `v` to its
  right (-8 to 8), the same frame `DiagonalFramePoint` reads in `airport_look.cpp`, rounding half steps down.
- Numbers and letters are a 5 by 7 pixel font (`PIXEL_GLYPHS`), set pixel by pixel upright to the landing pilot on
  one piece, since sampled strokes blurred on a half tile. Zoomed out 2 they use a 3 by 5 font (`SMALL_GLYPHS`) set in
  that zoom's pixels, since the big font halved read as blots.
- `tools/airport/airport_grf.py` cuts the runway paving into four halves by mask (`half_tile`), slots 43 to 46.
