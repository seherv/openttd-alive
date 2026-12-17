# Diagonal motorways

Motorway sides on half-tile pieces (DESIGN.md Diagonal roads, step 7). Pieces themselves are in
[roads-diagonal.md](roads-diagonal.md), their one-way runs in [roads-diagonal-oneway.md](roads-diagonal-oneway.md)
and the straight motorway in [sets-motorway.md](sets-motorway.md). A side dragged on from the last tile of a
straight or a diagonal is in [roads-diagonal-motorway-joins.md](roads-diagonal-motorway-joins.md). Read before
changing a motorway check that can meet a piece.

## Sides and bends

- Motorway lays pieces with Road N-S, E-W and Autoroad (`CanLayRoadHalfPieces` in road.h). Each side is laid on its
  own, as on a straight, and runs the way it is dragged. The one-way button is refused (`STR_ERROR_MOTORWAY_ONE_WAY_FIXED`).
- A lone piece stores its way in the tile's way bits (`RoadHalfPieceWayAlong`), so the save needs no new bit. A pair
  stores its upper or left piece's way in the same bits, the other piece running the opposite way
  (`RoadHalfPiecePairTrackdirs`). Taking one piece of a pair stores the kept piece's way.
- The two sides form a pair only when the new side runs the driver's side of the tile and the old one already does.
- Median layouts follow from where the second side is laid: on the same tiles, a pair with 2 units of strip between,
  or on the next row of tiles, a tile row apart with 14 units. No drag lays both sides.
- A bend is a straight side's end meeting a piece's edge. The straight must be a plain one-tile-wide straight whose
  flow runs on into the piece's way (`MotorwayFlow`). A straight can end at a lone piece's bare half, since the other
  side's piece checks its way when laid.
- A piece meets another piece only as the next one of its own run (the opposite half on the next tile, never on a
  junction tile) going the same way (`DiagonalMotorwayRunsOn`).
- A grid bend's arm, ramp, merge or split never meets a piece. A motorway drag across a piece tile is a merge.

## Refusals

Each has its own `STR_ERROR_MOTORWAY_DIAGONAL_*` text.

- One check holds each refusal whichever is built first: `RoadJunctionShapeError` (road_cmd.cpp), which every road,
  tram, depot, stop, waypoint, bridge, tunnel and crossing build passes through (`CheckRoadJunctionTakesFeature` with
  its `RoadTileFeature`). `DiagonalMotorwayShapeError` judges a changed tile by what faces each edge that meets a
  piece (`MeetsDiagonalMotorway`), and `DiagonalMotorwayPieceError` judges a new motorway piece by what faces it from
  the tile and each edge neighbour. Both give the text by `DiagonalMotorwayMeetError`.
- Refused at a piece's edge: level crossings, depots, stops, gantries, bridge and tunnel heads, tram, ordinary road (a
  ramp), a junction or a piece at a right angle (a turn), a straight with 3 bits (a merge or a ramp, by its side
  road), and a run or straight against its way. Only what opens toward the piece counts. A non-motorway piece already
  on the tile is mixed.
- A joint (a straight ending at a piece's edge) is a bend: no gantry, ramp, merge or split on its straight tile, and
  no ramp or motorway bridge or tunnel head on the 2 tiles back (`MotorwayJointError`, the ramp check in
  `MotorwayRampError`). A ramp on the joint tile itself needs straight motorway either side, so only the piece-first
  order meets it. The same clearance keeps a peel's lanes (its ramp tile and the 2 after) off the joint tile.
- A run of one piece from straight to straight is refused (`STR_ERROR_MOTORWAY_DIAGONAL_SHORT`): its strip draws a
  bend at one end only, so it has room for one joint. `DiagonalMotorwayPieceError` counts the straights a new piece
  meets, and `StraightIntoDiagonalError` refuses a straight ending at a piece whose other end meets one
  (`MeetsStraightAtOtherEnd`).
- A joint straight lies on flat land (`STR_ERROR_MOTORWAY_DIAGONAL_JOINT_SLOPE`), since the piece's cut copies the flat
  straight's art and a copy resampled onto a slope kinks where it meets the straight behind. A straight of one tile
  bent into at both ends, a jog, is refused (`STR_ERROR_MOTORWAY_DIAGONAL_JOG`): its two bends meet with no art between
  them and draw the inner rail doubled. Both are in `MotorwayJointError`, which the piece check and
  `StraightIntoDiagonalError` call, so each holds in both build orders. Terraforming under a joint straight is refused
  (`TerraformTile_Road`), even a change a levelled foundation would keep at the same height.
- `StraightIntoDiagonalError` and `PlanMotorwayTile` (motorway.cpp) judge a straight drag that meets or crosses a
  piece. `MotorwayRoadMeetError` leaves edges toward a piece to the shape check. `MotorwayJoinError` refuses road or
  tram added to a piece tile. A road or tram drag runs the shape check on every tile first
  (`DiagonalMotorwayAddError`), so one that meets a piece is refused whole rather than built up to the tile before
  it.
- A third carriageway beside a pair is refused (`STR_ERROR_MOTORWAY_DIAGONAL_THIRD`): a piece has two lines beside it,
  through its tile's other track and through the facing neighbour, and only one may hold a piece
  (`AddsThirdMotorwaySide`, for the new piece and each piece beside it). The open diagonal end facing a bend whose bend
  partner lies on the far side was one: the bend draws its pair with that partner, so the end could only draw lone
  over the bend's asphalt. With the partner on the end's side the end lies on the partner's joint straight, a junction.
  A piece on the bend's own tile with the partner on the far side is refused first by the pair tile's driver's side.
  A run dragged into a third side stops at the refused piece and keeps the pieces before it.
- Two partner pieces, on a pair tile or facing across a corner, that bend out of straights across opposite edges are
  refused (`STR_ERROR_MOTORWAY_DIAGONAL_APART`, `PartsMotorwaySides`, on the piece or the straight laid last): the
  sides touch on that tile or corner and part both ways. With the bend partner of one piece beside, the other piece
  runs on into that partner, so the bend draws its pair with the partner and the piece could only draw lone over its
  asphalt.
- No vehicle turns across a motorway's median: `PairCapIndex` gives no cap on a motorway pair, so its open end is a
  dead end where a vehicle halts, as at a lone piece's, and no cap draws. The shape stays allowed, since a pair is
  one-sided at its end while the second side is laid piece by piece.
- A road side change in game turns no motorway way, since every side stores its own. A pair laid before its way was
  stored holds zero there and runs by the driver's side, as an ordinary road's pair does.

## Look

- Pieces draw the straight motorway's look from one cross-section, lone or paired
  ([roads-diagonal-motorway-look.md](roads-diagonal-motorway-look.md)), cut into tile sprites by
  `tools/roadset/motorway_pieces.py`.
- A pair has no grass: one guardrail on the midline, drawn by its lower or right piece. Its sides share every other
  tile, so a piece whose partner sits on the facing diagonal neighbour draws as a pair too, its median side flipped.
  A bend's bend partner is the piece on the same track a tile over (`GetMotorwayBendPartner`, stubs below), so both
  draw as a pair. Where a bend's rail runs on the midline it lies over the other side's diagonal piece on its tile,
  so the lower or right piece still draws that stretch once, posts and all. A tile row apart keeps the grass median,
  a rail each side. A lone carriageway's median is its traffic's off side, from its way and the road side.
- A piece's median rail stands halfway to a partner's centre line whether a partner is there or not (X8), so a pair's
  two median rails meet on the midline and the partner changes only who draws it. Past a partner's cap or where it
  bends away, the rail runs on unchanged.
- One decision says whether two pieces pair, for both at once (`pairing`). It takes the two sides sorted, each as its
  strip, its median toward the other and whether it is a bend drawn with its own bend partner. The pair holds where
  each free side's median from the other stays outside the midline beside it, so both draw as a pair or both lone. The
  earlier piece of a pair leaves the midline rail to the later, so a pair that only one side drew lost its rail and
  overlapped its asphalt. `lopsided_slots` checks the tables before `motorway_grf.py` writes them: no pair the game
  can lay has a slot on one side and none on the other.
- The midline rail is shared only with a partner whose cut draws it, the pair's lower or right piece or the bend
  partner a tile over. A bend with no bend partner takes its partner's shape, so it draws its whole midline rail.
- A bend partner is the piece a tile over on the same track whose row is this one's or its kin (`bend_kin`, the strip
  with the far end's diagonal and open swapped), so a stub beside its bend or another stub draws as a pair while a
  bend pair is laid piece by piece. Its partner shape says whether that partner is a bend (64) or a stub (65). The engine
  (`GetMotorwayBendPartner`) and `pairing` read the same `_motorway_piece_kin` and `_motorway_piece_bend_shape`
  tables, so every bend slot is reachable.
- The pieces spill up to 1.8 units onto tiles round them, so each piece owns cuts on its own tile and the 8 round
  it, cut where its run's tile edges cross the centreline, and its last tile's cut runs to the line's end.
  `motorway_grf.py` appends them to motorway.grf at `SPR_MOTORWAY_PIECE_CASTS` and writes
  `table/motorway_piece_casts.h` (rows by `RoadPieceStrip`, then a lone piece's four by track, 176 variants, each
  row's reach and joint tile) and `table/motorway_sprite_count.h`. A variant is the median side, lone or pair (4), times a slot (11), times the
  joint straight's edge kinds (4). A partner shape is the partner piece's row and whether it bends with no bend
  partner, or a bend partner a tile over, bend or stub (66 shapes). `MotorwayPartnerShape` reads it from the pair
  tile or the facing tile, and `_motorway_piece_slot` gives its slot per row and side, 0xFF for a shape that cannot
  lie beside, which draws lone. A slot groups the shapes whose cuts read the same thing (`cut_signature`,
  `pair_slots`): the median rail and edge and the median points it leaves (`left_interval`) within `SLOT_REACH`
  of the tile, byte for byte with no rounding, so every shape of a slot paints the same pixels. At most 11 per row
  and side. A lone piece takes slot 0. A neighbour tile is painted once per set of offsets it reads
  (`cut_signature`), so slots that differ only far off share its sprites.
- A tile's one piece with no road at either end (`IsLoneMotorwayPiece`) draws a carriageway one piece long with a
  cap at each end, from its own row (`MOTORWAY_PIECE_LONE_ROW` plus its track), where a road's draws the stock
  corner. Two such pieces on one tile draw as a pair one piece long. A lone tile with a piece that meets a road
  still draws stock corners. The lone rows have a reach as every row has, so `TakesRoadCast` keeps trees and houses
  off the tiles the pad's rails cover, which a stock corner's tile never did.
- The joint: a straight that a piece's row names as its joint tile draws no lanes or edges of its own
  (`IsMotorwayJoint`). The piece's cut on it copies the straight's art up to the joint line and paints past it, as
  the look page's Joints says.
- A cut copies the edges of the straight it meets: `MotorwayJointBands` reads which long edges of the joint straight
  are medians (`IsMotorwayMedianEdge`), so a lone carriageway's straight (two shoulders) and a straight a tile row
  from its partner each take their own art. An edge facing the other side's piece, where that side bends a tile
  sooner, takes the kind of the straight's tile behind, so the copy runs on from it.
- In the engine `DrawRoadHalfPieceMotorway` draws a motorway piece tile, `DrawMotorwayPieceCasts` the cuts from
  round it, in the Road cast phase, or after the art on a motorway straight, bend or slip. A grid motorway tile that
  `DrawMotorwayTile` turns down takes them in the Road phase too. Motorway owners cast no ordinary road scenes, and a
  motorway straight draws no bend scene. A strip with an end the motorway does not lay (a junction, a cap) draws as
  Road pieces. A cut skips the side of a tile whose corner a corner rail track covers.
- `TakesRoadCast` reads each row's reach: the tiles round a piece its owned line, short of an open end's cap, comes
  within 8.25 units of (the straight art's rail stands at 8.04, and a joint's rail bends from it), so tree and house
  rules never read the art.
- Slopes: a cut lies on the ground it is drawn over. Each neighbour cut comes once per slope (`SlopeToSpriteOffset`
  order, steep ones included), each pixel raised by the ground under it (`piece_points` inverts the projection per
  screen column), so a sloped neighbour carries the shoulder and rail unbroken. The cut on the joint straight and on
  the piece's own tile comes flat alone, since both lie flat.
- A rail stands at a tile edge's height within `rail_hold` (1.25 units and a pixel) of that edge and eases back to
  the ground over as much again (`held`), so it sits up to 1 px off a sloped tile's ground there. A cut knows only
  its own tile's slope. The edge's height is the one thing both tiles share, so each cut places its neighbour's rail
  near their edge as the neighbour does.
- A motorway piece tile lies flat (`STR_ERROR_MOTORWAY_DIAGONAL_FLAT`): the outer rail stands 1.84 units onto the bare
  half, so a raised or lowered bare corner lifted it 1 px on the own tile and the 3 tiles sharing that corner ramped it
  4 px over a tile. The piece build refuses a sloped tile and `TerraformTile_Road` refuses any change under a motorway
  piece, so each order holds.
- The cut check (`motorway_cut_check.py [strips]`, run by hand) lays every strip's cuts on the 3x3 tiles round its
  piece in the game's draw order (row x+y, then column y-x, each tile's ground clearing what came before). The
  result must equal the strip painted once on that block (`paint_piece` with a `Block`), 0 px apart, with the rails
  laid in draw order and in reverse, which proves no two cuts of a piece draw one pixel. It covers every variant on
  flat land and on the neighbour slopes `border_blocks` gives (each border corner or edge raised or lowered, each
  block corner's tile steep or with its two side corners up), and skips a block that slopes the joint tile or the
  tile the run goes on to past a diagonal end, both flat in the game. A slot's cut must equal the strip beside each
  partner shape the slot holds. On the block the joint art lies on its tile's ground, so a later tile's ground
  clears its spill as in the game.
- A second check takes each pair group on flat land (`check_group`): a bend and its pair partner a tile over, for each
  pair of joint bands with both straights' facing edges medians, and a run and its partner on the pair tile or the
  facing one, for every pair of joint bands that hold a joint's median edge toward the partner only on a bend drawn
  with its bend partner (`median_band`), as `MotorwayJointBands` sets them. A run beside a bend pair comes with both
  bend pieces (`pair_members`), and a member of a checked strip that was never painted fails the check, so a far slot
  of 0xFF cannot drop its group. Its reference is the game's stack: on each tile, in the order the game draws that
  tile's rails (`draw_key`: the tile's own pieces, then its neighbours' casts by `DIRECTIONS`, each owner's by track),
  every piece painted whole, kept on the tile's share. The pieces' cuts laid in that order must equal it. Every pixel
  two pieces' whole rails both draw must take one colour (`colour_clashes`), so any order stacks alike.
- The midline check (`midline_holes`) takes every median rail point a piece leaves on its kept stretch and finds it
  on a rail another piece of the group draws, as `piece_rails` lays it, else the point counts as not drawn. For
  each piece that leaves points and each drawer under them it cuts one hole in that drawer's rails under the middle
  of those points, which the count must find. The check prints how many it planted and found.
- Rails draw over all ground. Each cut is two sprites, its ground (asphalt, paint, grass) and its rails, and
  `DrawMotorwayPieceCut` draws the rails with `DrawOverGroundSpriteAt`. That queues them in the viewport's over-ground
  list, drawn after every tile's ground and before the sorted sprites, so a later tile's ground never wipes them and
  vehicles, trees, houses, lights, gantries, signs and foundations draw over them. On a tile whose foundation is
  already drawn the rails draw as its children, so a tile draws every piece's ground before any rail. The tile cursor
  is queued after the rails (`selection_sprites`), so it shows over them as over a straight's, and zoning marks are
  sorted sprites drawn over both.
- Inside one piece a rail belongs to the tile under it. Each piece lays its rails once in its own frame
  (`piece_rails`), with a vertex wherever a rail crosses a tile edge or a line where the hold or its easing ends
  (`subdivided`), so every cut places a stretch between the same vertices. A cut reads only the stretches within
  `rail_hold` of its tile (`read_rails`), places them on its own slope, and decides once from their union whether a
  pixel is rail. Which tile draws it goes by where its centre, standing at the rail's middle height, falls over the
  ground (`tile_share`): each screen column's bounds are the rows of the column's two tile edge points, whose heights
  the neighbours share, half open, so the cuts round a point split the screen with no gap or overlap. The joint
  art's rail pixels fill what no rail covers, laid alike on every cut round the joint (`joint_rails`).
- Each piece runs its rails `RAIL_OVERLAP` past its own arc and takes their colours from the rails `RAIL_REACH`
  past it (`rail_keeps`, `rail_layer`), so where the next piece draws on along one curve both colour its pixels
  alike, the beam over a post and a beam's top row included, and the order they draw in never shows. A run takes one
  segment past each end of its stretch, so a rail that another piece draws on from there meets it.
- Across pieces one piece draws each stretch of median rail two share. `draws_midline` names the midline's drawer
  from the shapes: the pair's lower or right piece, or beside a bend partner the next piece of the leading run,
  where a stub leads both draw. A piece that does not draw it leaves its median rail where it lies within `ON_RAIL`
  (1/16 unit, a quarter pixel at 4x) of the rail a drawer of its group (`pair_group`) covers, at least
  `RAIL_OVERLAP` inside that rail's ends (`left_interval`). It reads the drawer's rail from the same function and
  inputs the drawer's own cut uses (`median_cover`, `edge_offsets`), so a run beside a bend pair leaves the bend's
  real rail and draws on from the fork. The drawer's far band, which the partner shape does not carry, must not move
  that rail, asserted there (`far_band_free`).
- A pixel two pieces draw takes one piece's look, since facing is set per piece and an upper and lower pair's midline
  is one's front rail and the other's back. A piece follows each group piece that does not see it back, and a partner
  that does and draws the midline where it does not, else the one of the two that ranks later by tile and track
  (`look_sources`, `ranks_later`). Its median rail within `ON_RAIL` of a source's reach takes that source's facing
  (`median_facing`), and the source's median and end rails, in the source's frame and post grid, colour what they
  cover, with the source's own sources in turn (`borrowed_rails`). Each source's end-on cells win only over its own
  walls, so the source's look covers the follower's cells as well, and a shared stretch, fork or T shows one colour in
  either order.
- A bend pair's two straights face each other across a median edge, since the pair tile between them runs its two
  pieces opposite ways. The game never lays a bend pair with a facing edge that is not a median. A bend's cut reads its
  partner's median rail with that edge's band bit set (`facing_band`). The partner's far edge leaves that rail where it
  is.
- Placed points snap to 1/1024 px so a canvas moved by whole pixels rasterizes the same, and a cut's canvas reaches
  4 columns past the side corners so a post at a corner draws whole.
- Foundations: a neighbour's cut lies on the land under the tile's foundation, not on its top
  (`DrawMotorwayPieceCasts`), so the shoulder and rail run on unbroken past rail or road on a levelled foundation
  and the foundation wall stands behind them as the step. Drawn on the top, the cut sat 8 px up and the wall broke
  the rail. A piece itself never sits on a foundation, since its tile lies flat. The foundation stands 1 px over the
  rail at its corner, its wall in front of the rail there, which is true occlusion.

## Test

- `tools/roadset/diagonal_show/motorway.sh <dir> <binary>` lays `motorway_scene.py`'s two blocks: an upright stretch
  on LEFT and RIGHT pieces whose sides pair, and a level one on UPPER and LOWER pieces a tile row apart. Each bends
  from straights along X at one end and Y at the other. Next to them the bare corner raised in both orders, every
  refusal case in both build orders, the joint cases (a sloped joint straight, a corner lowered under a flat one),
  and a gantry and a drive-through stop on a run's corner tile. A one-tile `peeps_motorway` drag takes its direction
  as `ne|se|sw|nw`, south west if not given. The join cases are in
  [roads-diagonal-motorway-joins.md](roads-diagonal-motorway-joins.md) Test. Before any bus exists it turns the road side left and back, with
  `peeps_motorway ways` before and after. The `MotorwayDiagShow` AI runs 3 buses per block between stops on road
  loops past each end.
- A side ending open on a pair tile where its traffic arrives must read `cap,-1,turns,0` in `peeps_diagroad ends`.
- It fails on a case result other than expected, a join case whose tiles differ, a motorway trackdir the road side change turns, under 4 trips per
  bus, a stuck or lost bus, a cap or turn at the open pair, a part against the way (`roadruns oneway`), a jump, a
  part off its half or off the drawn asphalt, or `peeps_check` and `check_caches`. It saves `save/motorway.sav` for
  `bend_shots.sh` with `SHOT_SAVE=motorway`.
