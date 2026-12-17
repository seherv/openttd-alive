# Carrying a motorway side on (2026-12-12)

One motorway side dragged in two steps, a straight then a diagonal or the other way round, is one road. The user
dragged a straight from a to b and a diagonal from b to c and got "takes no junctions" on b, since the second drag's
first piece fell on the first drag's last tile (user, 2026-12-12). Read before changing how a motorway drag treats its
first or last tile. The pieces' own rules are in [roads-diagonal-motorway.md](roads-diagonal-motorway.md).

## Rule

A drag that starts or ends on the last tile of the side it carries on from joins that side. Which way it joins
depends on where the drag goes from that tile.

- Skip: the drag goes on along the old side. The tile stays as it is, and the drag's next tile bends out of it.
- Take: the drag turns off where the old side comes in. The drag's own shape takes the tile's place at no cost, so the
  side turns one tile sooner.

| Drag | Its end tile holds | Skip when | Take when |
|---|---|---|---|
| Diagonal | A straight | The straight runs along the edge toward the drag's next tile | The straight comes in across the piece's other edge and stops open on this tile |
| Straight | A lone piece | The piece stops open toward the drag | The side comes in from behind along the drag and the piece's other edge is open |

- A one-tile diagonal click on a straight's last tile is a take. A click beside or on a side has one way to run, so
  it takes that way whichever half of the tile was clicked. A drag still runs the way it is dragged.
- The same holds at the drag's far end, so a diagonal can end on the first tile of a straight that leads away, and a
  straight on the first piece of a diagonal.
- A take is the tile owner's alone and waits for road works on the tile to end. The new shape runs the way the drag
  does, as any motorway side.
- A drag that stops right after a take gives the straight back (`TakenStraight`, `RestoreTakenStraight`): the drag
  notes each end tile it takes as it stood. When the drag is done, a taken tile whose piece nothing meets on the run's
  side goes back, so no straight is left turned toward nothing. Only road meets it, never tram track. A one-tile
  click keeps its take.

## Still refused

- A drag that turns back on the side it starts from, by its own `STR_ERROR_MOTORWAY_DIAGONAL_*` text.
- A diagonal that starts in the middle of a straight, since that is a split, which stays on straights.
- A drag against the old side's way.
- A take off an end that ordinary road meets, since the end is a ramp's or a road join.
- Every refusal in [roads-diagonal-motorway.md](roads-diagonal-motorway.md) Refusals, checked on the tiles the drag
  does lay. A take's piece passes `DiagonalMotorwayPieceError` with only the tile's own straight left out.

## Code

- A diagonal drag: `DiagonalMotorwayDragEnd` (road_cmd.cpp) gives `Lay`, `Skip` or `Take` for the run's first and
  last tile from `IsMotorwayStraightAlong` and `IsMotorwayStraightEnd` (motorway.cpp). `CmdBuildDiagonalRoad` leaves a
  skipped tile out and hands `takes_straight` to `BuildRoadHalfPiece`, which lays the piece in place of the straight.
- A straight drag: `StraightDragPieceEndJoin` (motorway.cpp) gives `Skip` or `Take` in `PlanMotorway`. A take is a
  `MotorwayStep::Reshape`, and `ReshapeMotorwayTile` drops the tile's pieces before it writes the straight.
- Ordinary road skips and takes the same way on a drag of 2 or more tiles, read by `DiagonalRoadDragEnd` from
  `RoadHalfPieceDragSkipsEnd` and `RoadHalfPieceDragTakesEnd` ([design/diagonal-junctions.md](design/diagonal-junctions.md)).
  Its take also holds on a town's street and on road nobody owns, and `TakenStraightWay` hands a one-way straight's
  way to the piece. A one-tile click there lays its piece as any other.

## Test

`tools/roadset/diagonal_show/motorway.sh` lays 14 join cases beside its blocks (`joins` in `motorway_scene.py`): a
skip and a take from a straight's end, a straight from a diagonal's last piece both ways, a diagonal ending on a
straight's first tile, a straight ending on a diagonal's first piece, a one-tile take by each half, and the refused
turn back, mid-straight start, drag against the way, end that ordinary road meets and take whose next piece is
refused. It compares each case's tiles with
`scene/joins.txt`. The two main blocks drag their first side as one road, straight then diagonal then straight.
