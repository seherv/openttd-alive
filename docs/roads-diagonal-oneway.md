# Diagonal road one way

Code reference for one-way runs of diagonal road pieces, part of step 6 of
[design/diagonal-roads.md](design/diagonal-roads.md) One-way runs. Pieces, commands and drawing are in
[roads-diagonal.md](roads-diagonal.md), junction tiles in [roads-diagonal-junctions.md](roads-diagonal-junctions.md).
Read before changing a piece's way, the drag's toggle or a turn back on a piece.

- A lone run of pieces goes one way as a straight does: drag it with the one-way button down, and each tile's way
  toggles toward the drag's end (`ToggleRoadHalfPieceWay`), with stock cost (none) and ownership. The toggle flips the
  drag's bit as a stock straight's does: the same drag again makes it two-way, and a drag the other way over a one-way
  tile sets both bits, which closes it both ways as on a stock straight. A drag that would bar a way checks for
  vehicles on the tile first. A one-tile click takes its way from the half clicked, as stock `start_half` does (the
  command's `back`).
- A V tile, two pieces turning a corner, is one run with one way. The way is stored against its upper or lower piece
  (`GetRoadHalfPieceWayTrack`), and the other piece runs it on, into the corner on one and out on the other
  (`RoadHalfPieceVWay`). A drag toggles a V only along its upper or lower piece, so dragging each side of a one-way
  ring sets every corner once. A one-tile click on the left or right piece toggles the V's way through the corner
  (`RoadHalfPieceVCounterpart`), refused as on any piece on a crossing, T, mixed or pair tile or another's road.
  `DRD_BOTH` blocks every piece, a V's corner included, and stays a one-way tile.
- A drag that turns a corner on a run, from its last tile, lays a V that continues the run: no junction, so a company
  may turn a one-way run, anyone's, as anyone may join a road onto a stock one-way road's end. The corner keeps the
  run's way, or takes the drag's where it had none. A one-way drag sets the new side as a straight, running on from the
  corner's way even when dragged toward the corner, so the two never meet head on
  (`RoadHalfPieceDragRunsAgainstCorner`). `MakeRoadHalfPieceV` sorts a V laid as a corner, T or crossing for the build
  checks and the drag.
- A drag end the drag leaves alone (`RoadHalfPieceDragSkipsEnd`) lays no corner: the run meets that tile's road
  across the edge. A one-way road there sets the run's way by how it crosses that edge (`RoadFlowAcrossEdge`), the
  start before the end, so the run flows on from it or into it (`RoadHalfPieceDragRunsAgainst`).
- A drag end whose piece takes the place of a straight's last tile (`RoadHalfPieceDragTakesEnd`) sets the run's way
  the same, by how the straight crosses the edge it comes in at. The piece keeps a one-way straight's way
  (`TakenStraightWay`), which a one-way drag does not toggle, and takes the drag's where the straight had none.
  A town's street stays two-way, since a company turns no way on a town's road. The drag does not take a one-way
  straight where the run makes a pair of the next tile or a pair stands on the tile before it, since a pair drives its
  own way.
- A one-way corner's joint leads nowhere unless road beyond meets it, so its pieces' trackdirs into the joint are left
  out: the corner offers its turn alone (`RoadHalfPieceWayTrackdirs`).
- A T is a V whose run goes on past the joint (`IsRoadHalfPieceTTile`): the run keeps the way, still stored as the V's,
  and the branch is two-way (`GetRoadHalfPieceTrackWay` reads it as none). Branch traffic joins the run only its way,
  run traffic turns into the branch where the way leads. Taking up the piece beyond turns the T back into a one-way
  corner, branch included, and is refused while a vehicle is on the T, which could be heading across the joint.
  Laying a piece that makes a lone one-way piece a T's branch drops its way.
- `BuildDiagonalRoad` is `CMD_NO_TEST`: a drag's junction checks read pieces it laid a step earlier, which a test run
  never lays, so test and execute can differ, the money check included (Commands).
- Taking up the piece the way is stored against turns the way onto the piece left. Laying a second piece across a V's
  corner makes a crossing, which holds no way, as a stock crossroads of two one-way roads: both runs stay one way on the
  tiles each side of it, and a drag passes over it.
- A pair is a dual carriageway whose ways come from the pair, so a one-way drag over a pair tile or a carriageway piece
  is refused ("a pair of diagonal roads already runs one way on each side"). Laying a pair is refused with the same
  error on a tile whose piece has a way, a town's included, and beside a lone one-way piece that its other line would
  run on into (`RoadHalfPiecePairMeetsOneWay`), since the pair's ways would turn part of the run against the rest. A
  one-way piece beside it that does not meet it keeps its way.
- A junction, a straight onto a one-way piece or a second piece across it, is refused on a run not owned by a town
  ("one way roads can't have junctions"), an ownerless one included. A town's run takes one from anyone, as a town's
  one-way straight takes a side street (`RoadHalfPieceJunctionError`). The toggle refuses on a mixed or T tile. A
  one-way drag that lays a piece making a junction stops there (`RoadHalfPieceMakesJunction`). A drag that only
  toggles skips such a tile and sets the rest.
- A town lays its pieces owned by `OWNER_TOWN` with the town index set, as stock town roads, so a company cannot toggle
  them. The test console's street lays this way.
- Track status, YAPF, `IsOneWayRoadTile`, overtaking and the cached one-way state read the way: a lone piece with one
  caches as a one-way straight, a junction tile as a normal one. No vehicle turns back on a one-way piece, a junction
  tile's included, while its two-way element can. The vehicle (`MayReverseOnOneWayRoadTile`) and YAPF's `TryReverse`
  read one rule for a one-way junction tile, `GetRoadHalfPieceTurnBackTrackdirs`: the reverse of its own element alone.
- Town growth's guard (`MakesOneWayJunction`) counts a town's one-way piece run as flagged, with no corners to spare.
- `DrawRoadHalfPieceArrow` draws each piece's arrows, on a V both, from `SPR_ROAD_HALF_PIECE_ARROWS`: 12 sprites by
  track from upper, then the way as the base set's one-way arrows count it, from the half's middle, which a run's
  centreline crosses. `tools/roadset/piece_arrows.py` draws them in code: `arrow_shape.py`'s arrow and paint, the
  motorway's, in each lane at 1x and 2x, the 4x the 2x doubled (sets-road.md One-way arrows). An arrow lies flat on the
  ground at the straight's size, the straight's arrow turned onto the piece (user, 2026-11-20): about 11 pixels long and
  a head 3 white rows tall at 1x on the upper and lower pieces, 5 long and 6 wide on the left and right ones. Its head
  sits in a gap between centre dashes, since beside one they merge. A shaft spans whole pixels, so an arrow sits up to
  half a pixel off its lane's middle.
  `DRD_BOTH`'s no-entry signs turn OpenGFX's own X sprite onto the piece. `light_sprites.py` appends them after the
  sloped strips in `road_lights.grf`.
- A lone piece or lone pair draws its arrows on the stock corner it draws, so a one-way piece always shows its way.
