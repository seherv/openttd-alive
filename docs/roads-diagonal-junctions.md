# Diagonal road junctions

Code reference for junctions on a diagonal, step 4a of [design/diagonal-junctions.md](design/diagonal-junctions.md):
the map rule, commands, track status and drive paths. Pieces, ends and drawing are in
[roads-diagonal.md](roads-diagonal.md). Read before changing a path that can meet a junction tile.

## Map

- No new map bits and no save bump. A junction tile is a normal road tile whose road bits and piece mask read as one.
- A mixed tile (`IsRoadHalfPieceMixedTile`) holds one piece and the whole `ROAD_X` or `ROAD_Y` straight sharing an
  edge with it. A V tile (`IsRoadHalfPieceVTile`) holds two pieces at a right angle (`TracksOverlap`). Every other mix
  is refused. `IsRoadHalfPieceJunctionTile` is either. `GetRoadHalfPieceStraight` gives the mixed tile's straight.
- The joint (`GetRoadHalfPieceJoint`) is the edge both elements share. A junction spans its tile and the tile across the
  joint: a straight ending on a diagonal, a diagonal ending on a straight, a straight crossing a diagonal (two mixed
  tiles), a diagonal T (a V tile beside one piece) and two diagonals crossing (two V tiles).
- `IsRoadHalfPiecePairTile` is true only for upper with lower or left with right, so a V tile is never a carriageway.

## Commands

- A piece joins a flat, two-way, plain straight, or a single piece at a right angle (`BuildRoadHalfPiece`). Whoever
  owns the road, as stock lets anyone add road bits: a company's diagonal into a town street, a town's straight off a
  company's diagonal, a second company's road onto the first's. A straight drag onto a single-piece tile lays the whole
  straight (`BuildRoadHalfPieceStraight`): a half bit, from a drag's end or a town's road, asks for all of it. A piece
  laid on a drag's half-bit end takes the whole straight the same way.
- The straight takes the asked road type as stock `CmdBuildRoad` does: it keeps the tile's type where that carries the
  asked one, converts the tile at the stock cost where the asked type carries the tile's and a diagonal takes it, and is
  refused otherwise. Our sets have no such pair (Road and Street carry each other), so the conversion path is untested.
- `RoadHalfPieceJunctionError` holds the shared refusals: slopes, road works, tram, a non-diagonal road type, one-way
  road, a company's one-way piece run ([roads-diagonal-oneway.md](roads-diagonal-oneway.md)), a carriageway piece, and any
  edge neighbour that is a pair tile (a junction on a dual carriageway waits for diagonal motorways).
- Removal (`RemoveRoadHalfPieces`) goes by far edge. Asking for a far edge takes up only the straight or piece that
  reaches it. Asking for the joint edge alone takes up the straight on a mixed tile and both pieces on a V tile. The
  bulldozer clears the tile.
- Cost, refund and infrastructure count the road bits added or freed, so the joint bit two elements share is paid once.
- Terraforming under a junction tile is refused. Lights and zebras are refused on every piece tile but a junction
  tile: a lone two-way mixed tile lights as the stock T it draws, a scene (`IsRoadHalfPieceSceneTile`) lights when
  `GetRoadLightArms` finds each arm's hold tile (`CanHaveRoadLights`). One-ways are refused by `CmdBuildRoad`, and a
  drive-through stop by the stock straight-road rule.
- A lit scene's arms are keyed by J's own edges, so they keep their order round the joint point and the stock phases,
  waits and `MovesConflict` read them unchanged. A mixed J's joint arm holds on A and its piece's far arm on B, a V's
  joint arm on A and its far arms on the tiles across them, each mid-tile just before its crosswalk (`SceneHoldLine`),
  or on the tile before where the line lies past that tile's road ([road-lights-room.md](road-lights-room.md)). Each
  tile held on must hold a plain straight or one lone piece. A V's far arm across a plain straight holds there before
  the band, which meets J's edge on the near lane, so that straight is J's: a zebra on it is refused, its walkers press
  J's light and cross on J's walk turn, and a light built or removed on or beside it drops J's light in the same
  command.
- A two-tile box, two scene tiles whose joints face each other (two mixed tiles: a straight crossing a diagonal; two V
  tiles: two diagonals crossing), lights as one light keyed on its lower `TileIndex` (`LightKeyTile`), built from
  either tile, the other counted inside. Its 4 outer arms take slots round the box (`BoxArms`), sorted by angle from
  the joint point as NE, SE, SW, NW lie round a tile and turned so the most keep their own edge's slot, so opposite
  arms stay opposite. A `RoadLightStop` keeps the slot apart from the heading a vehicle crosses the line on. A part
  that came over the joint counts in by its front's saved slot (`RVF_BOX_IN_SLOT`), else by either of the other tile's
  arms, and its way out reads the parts ahead and the front's path cache across the joint (`BoxWayOut`).
  A lit scene that a laid piece turns into a box keeps its light when it keys the box, else drops it in that command.
  A light kept while its box forms or splits rebuilds the light index, so the server reads the tiles as a joining
  client does. The build and stand checks (flat, owner) run on both box tiles.
- A light on A is refused with `STR_ERROR_ROAD_LIGHTS_ON_JUNCTION_TILE`, on the tile before with
  `STR_ERROR_ROAD_LIGHTS_ON_HELD_ARM` (vehicles queue there), not moved to J, since a straight between two scenes is
  held on by both. A build is refused too when it would make a lit tile within 3 tiles fall by the drop rule
  (`MakesLightFall`), as two scenes sharing one tile before would. A lit scene keeps its piece crosswalks and draws posts in place of its
  street lamps: the mixed J's straight far arm a stock post on J a unit nearer the far edge (`FarArmPost`, where the
  piece's kerb cuts past the corner), the joint arm and the piece's far arm one on a plain straight A or B at its
  crosswalk's middle (`StraightArmPost`), drawn by A or B through `DrawRoadLightHeldPosts`, and the lamp or tree
  beside it gives way. A V's far arms and an arm held on one piece take a post with a diagonal head
  (`V_FAR_ARM_POSTS` on J a unit past the crosswalk, `JOINT_PIECE_POSTS` on A and `BEYOND_PIECE_POSTS` on B at the
  crosswalk), on the pavement inside the piece's bend, since the kerb right of the vehicles coming in lies off the
  tile past the outer corner. A scene with an arm that finds no post takes no light (`ArmsHavePosts`).
  `tools/roadset/light_post_spots.py` checks every such post's foot is on its tile's pavement, A's piece turned
  against J's included.
- A parallel pair is refused on a tile beside a junction tile, as a junction is beside a pair.

## Shape across the joint

- The art spans the junction tile and the tile across the joint (A), so `RoadJunctionShapeError` checks a changed tile
  and its four neighbours against the shapes it draws. Across the joint lies nothing, a flat plain straight of the
  joint's axis or its half at the joint, as a drag's end leaves it (only beyond a mixed tile), pieces that each carry
  on one of the junction's, or a junction tile of the same kind whose joint is the same edge. Its road type draws like
  the junction's (`RoadTypesDrawAlike`: equal, or Road and Street, which draw and power alike; Motorway matches only
  itself), and each tile keeps the type it was built with. No two junction tiles meet across an edge that is the joint
  of neither.
- Both build orders run it: `BuildRoadHalfPiece`, `BuildRoadHalfPieceStraight` and stock `CmdBuildRoad` on a normal
  road tile, with the tile's shape after the change. So a third road at a joint, a straight of another type or tram on
  A, and two junction tiles across a non-joint edge are refused with `STR_ERROR_ROAD_DIAGONAL_JUNCTION_SHAPE`.
- `CheckRoadJunctionTakesFeature` refuses on A, bare or holding road, any stop, a depot, a bridge head or tunnel mouth
  facing the joint, and a level crossing in either build order (`station_cmd.cpp`, `rail_cmd.cpp`,
  `tunnelbridge_cmd.cpp`, `CmdBuildRoad`, `CmdBuildRoadDepot`). `CmdConvertRoad` refuses to convert a junction tile or
  A to a type that draws unlike its partner's (`RoadJunctionPartners`), even with both in the area, since a later
  check may skip the partner. Our sets have no such type, so this is untested. Terraforming A is refused
  (`TerraformTile_Road`), as autoslope would put it on a foundation.
- A one-way A is allowed: the junction tile stays two-way, and the arrows draw at A's middle, clear of the junction's cut.
- Towns put no road works on A (`IsRoadJunctionAcross`); a piece tile takes none anyway.
- Removing A's road stays allowed. The junction tile then draws as its own road bits give, a lone mixed tile as the
  stock T.

## Track status and driving

- Track status on a junction tile is `_road_trackbits[bits]`, the stock set for its road bits, so it offers the
  junction's extra track: 135 degrees on a mixed tile, 90 on a V tile. `IsRoadHalfPieceJunctionTurn` tests a track:
  one the tile has, linking the elements' far edges, never the joint.
- A piece end at a junction joint is `CappedThrough` in `GetRoadPieceEnds` when a piece at that edge runs on across the
  joint (`RoadHalfPieceContinuesAcross` takes every piece meeting it, so on a V tile both joint ends are through when
  either runs on), else `Capped`. The drive tables read through as `Diagonal` and capped as the fallback. A V bend never starts or
  ends on a junction tile.
- The straight on a mixed tile drives the stock tables. A piece drives its lane as on any piece tile.
- The extra track drives `_junction_mixed_turns` or `_junction_v_turns` (`JunctionTurnDriveData`), indexed by side,
  piece or joint, way and the far end kinds.
- A turn back at the joint (`JointTurnDriveData`) starts where the vehicle's lane ends, for each element on both drive
  sides. Its table holds two segments of `HALF_PIECE_TABLE_FRAMES`: on a mixed tile the stock straight's turn back then
  the piece's, on a V tile the two pieces' in track order. The trackdir the vehicle came on picks the segment at the
  turn's start (`JointTurnStartFrame`), and its saved frame keeps it through ticks, loads and joining clients, so no
  vehicle state is added. Leaving, it takes only its own element's trackdirs (`JointTurnLeaveTrackdirs`), so the turn
  ends on the lane it started from. `ReseatRoadVehiclesOnHalfPieces` keeps a part within its segment. A part in the
  straight's turn back on a mixed tile that turns lone keeps its frames, since segment 0 copies the stock turn back.
- Changing a tile beside a piece tile or a plain straight reseats the vehicles on every tile whose drive reads that
  edge (`HalfPieceNeighboursChanged`, the list in [roads-diagonal-driving.md](roads-diagonal-driving.md)), so a part mid-turn never
  jumps.
- On a lone mixed tile the piece runs on at neither end. The tile drives and costs as the stock T it draws, stock
  crosswalks included (`JunctionGroundArms`).
- Crosswalks round the joint (`PieceCrosswalks`) start where the corner beside their arm clears: 4.36 units from the
  joint past a 135 degree corner, 6 past a right angle, 13.27 past 45. So a mixed tile's straight takes the stock T's
  at its far edge, the straight or lone piece across its joint one 4.5 units in, and its piece's arm one 2 units into
  the piece beyond, since its own chord is 11.3 long. A V's pieces and a lone piece across a V take one 6 units along
  the chord. The joint half never takes one. Each opens the walk arm of the tile that draws it.
- A piece crosswalk crosses an edge at 45 degrees, so the tile across draws the part past it from the spill slot. One
  is dropped when its spill tile is snowy, sloped, lit, under works, tram or not leading back across, and on a
  motorway arm (the follow off the junction tile starts a step out).
- A piece that stops open at its far end (`HalfPieceEndOpen`) takes no crosswalk: its asphalt ends before the stripes
  would, and nobody crosses a stub. The junction's other arms keep theirs, as a stock T with a one-tile arm does.
- A lone piece two junctions claim takes one crosswalk: the one across a joint wins over one beyond a piece, and two
  across or two beyond take none, since they would overlap.
- A plain straight a mixed scene's piece bends into (B) takes the stock crosswalk past the bend, 5.625 to 8.625 units
  in from its edge with the mixed tile (`StraightBeyond`, `BentStraightCrosswalkArm`), since the bend spreads 5.6 units
  in, up to 0.5 off its axis. It counts as a crosswalk beyond a piece, so one across a joint on B wins. B bent into at
  both ends, by any piece, takes none: the stock middle clears both bends, and the art past one would cut the other's
  dashes.
- A tile that draws a crosswalk or a zebra draws no one-way arrows (`DrawsCrossing`), straight or piece, so the arrows
  stay on the tiles either side.
- Nobody overtakes on a junction tile.
- Speed: in the realistic model the extra track caps speed at 7/8 of the stock corner speed for 90 degrees and 5/8 for
  135 (`JunctionTurnAngle` in `GetCurrentMaxSpeed`). The original model loses speed twice as fast on 135.
- YAPF (`yapf_road.cpp`): a V turn costs a tile plus the curve penalty, a mixed turn a corner tile plus twice the
  curve penalty.
- Followers skip the piece shortcut on junction tiles, and `peeps_roadruns` samples no straight, turn, joint
  reversal or straight's turn back at its far end there as a piece position.
- `CountJointTurnJumps` checks every segment of the turn back tables: its first frame one step from its lane's last
  point, its last frame on the start of the lane back. `peeps_uturns` prints the tables checked, the jumps found there,
  the turns back driven by element, those whose first frame jumped and the steps over a unit on piece tiles
  (`jointturns,...`).

## Drawing

- Each junction is one scene owned by its junction tile J, painted once over J and the 8 tiles round it, so every tile
  draws from the same field and the halves meet with no step. `tools/roadset/diagonal_junctions.py` holds the scene,
  J's cut and the casts' painter ([roads-diagonal-casts.md](roads-diagonal-casts.md)).
- Look (user, 2026-11-19): each road is a band 4.5 units either side of its centreline. The corner between two arms is
  rounded by a circle tangent to both kerbs, radius 1.5 on a 90 degree corner, 2 on 45 and 6 on 135. A kerb's shade
  comes from the gradient of the scene's field, bands and fillets alike (`scene_outward`). Each road keeps the line
  its own tile's sprite draws: a piece carrying on is A's parallel piece past the joint's edge, and a straight wraps
  every tile. A lone band keeps its own rows. The box, every point no lone band's cross-section reaches (where bands
  overlap, the fillets, a mouth), draws lanes as a straight does (user, 2026-12-01: OpenGFX's crossroads middle
  over a whole box read as pasty wear, where a straight keeps one tone). Within `FLANK_DEPTH` 3 of a drawn kerb it
  takes the straight's dark edge rows by depth from that kerb. Past that it draws the light centre stripe of the
  nearest centreline, reading that road's own rows, an open stub's left out. Off every stripe it draws the flat mix
  (`flat_middle`): the stock rows `MIDDLE_DEPTHS` 1.75 to 2.75 deep, one draw of row and column per `MIDDLE_CELL` 0.75
  pixel cell keyed on the scene's frame, so every tile that draws it agrees, and no row's grain stripes it or bends
  (user, 2026-11-26: bent rows and seams read as worn). The stock's centre rows lighten round each dash, so a centre
  row along a dash the scene drops (`dash_drawn`, the dash rule taken at the dash's centre) reads a column drawn per
  cell from `BARE_SPAN`, the stock columns clear of that patch, in a lone band's own rows too. A road's dash is dropped where it would
  fall on a road it stops at.
- Each tile draws its own sprites as if the junction were not there (`plain`: each road alone, strips first, then the
  roads in the tile's draw order, the straight, then an upper or lower piece, then a left or right one, `draw_rank`), then
  the scene where it differs from them (`changed`, exact equality): J from its own slot after its pieces and
  straight, every other tile as a Road layer cast. On a mixed tile the base is the stock straight and the piece,
  capped square across its heading at the joint when it stops there. On a V tile it is the grass ground, the paved
  strips and both pieces. `plain` keeps a piece stopping at the joint to J's side of the joint's edge: its cap's
  corner crosses the edge, where J's sprite stops at the tile's rim and A's own piece shows. The cut always draws
  within `JOINT_RIM` of that edge, since a sprite's rim pixel can have its point on the other tile's side, where
  `plain` paints the other tile's road. The case is `RoadJunctionScene`: by `JunctionKind`, whether the first element (the piece on
  a mixed tile, the upper or lower piece on a V tile) and the second carry on across.
- A piece whose far end no road meets stops open there, as a run's open end does, and the junction has a scene of its
  own for it (`Element.open`, `JunctionPieceFarEndOpen`): the piece is painted with its open cap in the scene and in
  `plain`, as the game draws it under the cut, so the cut holds no asphalt past the cap. Its half on J shades as the
  box and carries no dashes, an end kerb closes it, a fillet stops at that kerb, and a corner whose fillet would start
  past the stub's reach (`OPEN_REACH`, the 45 degree one on a mixed tile) gets none. A mixed tile's piece stops open
  only while it carries on across the joint, since one that does neither is lone. Each V piece can, alone or both.
- A run that stops open one piece past the joint, at A's far edge, is in the scene the same way (`Element.open_across`,
  `JunctionPieceAcrossEndOpen`), so J and the junction tile across a crossing's joint paint one picture and neither
  cast repaints the other's stub as a road running on.
- Scenes 48 to 95 are the mixed tiles' with an open end (`3 * (4 * track + 2 * joint end + (straight stops at the
  joint)) + ends - 1`, ends 1 the far one, 2 the one across, 3 both). 96 to 223 are the V tiles', 32 a joint: by kind
  from 0, 15, 22 and 29, then `4 * across + far - 1`, far the open far ends (1 the upper or lower piece's, 2 the left
  or right one's, 3 both) and across the runs stopping past the joint, counted the same way among the pieces that
  carry on (`v_open_states`).
- A plain straight across a junction stands no tree in that half (`MarkRoadStraightJunctionHalves`). Its lamps stay
  on the middle line. A lone mixed tile draws the stock T and owns no scene.
- A cobbled J draws the same cut with the cobble fill over its classes (`cobble_sprites.py`), and its casts their
  cobbled twins ([roads-diagonal-casts.md](roads-diagonal-casts.md)). J's class cut covers the pixels the colour cut
  changes (`changed`), since the box differs from a road in colour alone: a class cut of its own left the box out, and
  the cobbled J kept the grey asphalt there.
- A junction tile stands the lamps and trees of its two roads that still lie on the strip, so each road's row carries
  on across the junction as on a stock T tile.
- Slots in `road_lights.grf`, each block split by roadside grass then paved but the piece crosswalks,
  `ROAD_LIGHTS_SPRITE_COUNT` 24169:
  - 479 to 510 `SPR_ROAD_JUNCTION_PIECE`: capped pieces, `base + 16 * paved + 8 * (far end square) + 2 * track +
    joint end`.
  - 511 to 574 `SPR_ROAD_JUNCTION_MIXED`: `base + 32 * paved + 8 * track + 4 * joint end + kind`.
  - 575 to 606 `SPR_ROAD_JUNCTION_V`: `base + 16 * paved + 4 * joint + kind`.
  - 607 to 622 `SPR_ROAD_JUNCTION_PIECE_SPREAD`: a capped piece whose far end spreads its bend into a straight, as the
    side street's far end does, `base + 8 * paved + 2 * track + joint end`.
  - 623 to 718 `SPR_ROAD_PAVED_STRIPS`: the paved pavement strip of each piece sprite, by strip ([roads-diagonal-ends.md](roads-diagonal-ends.md)) (16 pieces,
    8 V ends, 8 square tapers, 40 open ends by their other end, 16 capped, 8 capped and spread).
  - 719 to 846 `SPR_ROAD_SLOPED_STRIPS`: strip index 0 to 63 on its corner-up slope, then on its three-corner slope.
  - 847 to 858 the one-way arrows ([roads-diagonal-oneway.md](roads-diagonal-oneway.md)), 859 to 938 the open ends
    ([roads-diagonal-bend.md](roads-diagonal-bend.md)).
  - 1103 to 1454 `SPR_ROAD_JUNCTION_OPEN`: the cuts of the scenes with an open end, `base + 176 * paved + scene -
    48`. Its paved half has cobbled twins, the last block of `COBBLED_DIAGONAL_BLOCKS`.
  - 939 to 1042 `SPR_ROAD_PIECE_CROSSWALKS`, paved then grass, 52 each (`PieceCrosswalkSprite`): 4 straights across a
    mixed tile's joint by arm, then 8 pieces each across a joint, beyond a mixed tile's piece and on a V
    (`2 * track + (arm is the piece's second edge)`), then the same 24 pieces' spills.
  - 1043 to 1082 `SPR_ROAD_LIGHT_DIAGONAL_POSTS`: light posts with diagonal heads ([sets-road.md](sets-road.md)).
  - 1083 to 1094 `SPR_ROAD_STRAIGHT_ARROWS`: one-way arrows on a straight ([sets-road.md](sets-road.md)).
  - 1095 to 1102 `SPR_ROAD_BENT_STRAIGHT_CROSSWALKS`: B's crosswalk and zebra past the bend, paved then grass, by arm.
  - From 1455 `SPR_ROAD_CASTS`, last since the generator sets its size: each distinct cast of a scene onto a tile
    beside its own, on 19 receiving slopes (flat, 14 sloped, 4 steep, in `_slope_to_sprite_offset` order), or flat
    alone onto A, which is always flat ([roads-diagonal-casts.md](roads-diagonal-casts.md)). `table/sprites.h` asserts each block's end.
- Cuts carry road pixels only, so snow and barren draw the grass ones. A J with no changed pixels holds a clear 1x1
  sprite.
- The joint check ([roads-diagonal-casts.md](roads-diagonal-casts.md) Joint check) runs on every junction scene.
  `light_post_spots.py` reads post feet against the scene's classes (`scene_kinds`) and `bend_seams.py` against its
  asphalt (`asphalt_clearance`).

## Generator

- `tools/roadset/half_piece_tables.py` adds the `straight` and `v` far kinds to lanes that end at the fallback, and
  builds each turn as the arriving lane, a Bezier and the leaving lane (`junction_turn`, up to `JUNCTION_FRAMES`).
- `joint_checks` drives every lane and turn out of each joint into every one in across it and fails on a hop over 2
  units, so no pair jumps at a joint.

## Tests

- `LIGHTS=1 junctions.sh` lights every driven junction tile, presses each light every 500 ticks, keeps buses
  driving through, and fails on a conflict, a vehicle stopped inside, a backstop or a vehicle inside on a walk turn.
  It reads the zones against a fresh flood after the lights go in and after they come out with buses waiting.
- `tools/roadset/diagonal_show/junctions.sh <dir> <binary>` lays every junction kind for X and Y straights, pieces
  first with a bus between each pair of arms (`JunctionShow`), and again straights first, which must read the same.
  Month 2 takes up and lays again each element of the second set, then bulldozes the tile. A row of refused cases
  follows, each tile checked unchanged, then rows whose results `expect.txt` checks: owners (a company piece onto a
  town straight, a town straight onto a company piece, and the AI as a second company laying a straight across the
  first's piece), the asked road type (the same, Road onto Street pieces staying Street, motorway onto Road refused,
  each costing what the same drag onto a stock half road does), a Road drag across a Street diagonal (built, each tile
  keeping its type, costing what one across a Road diagonal does), a pair beside a junction, and across the joint a
  stop, a level crossing, tram, raising and lowering the land, a third road, two junction tiles across a non-joint
  edge, a Street V tile converted to Road alone (allowed), on bare A a level crossing laid by road over rail or onto
  tram, a stop and a depot facing the junction, and A's road removed whole or by half.
- The AI turns each bus back up to 6 times on a junction tile, and the run fails unless turns back at a joint were
  driven on the straight, a piece and a V tile with no jump, and the tables hold none.
- As a bus reaches a line's last piece, the AI builds or removes a stop on the straight that piece bends into, and the
  run fails unless some changed and no part stepped over a unit on a piece tile (`piecejumps` in `peeps_uturns`), but
  for the hop a re-seat leaves a part near the edge, at most one per change (`hops`, lane changes' too).
- It also fails on a failed build, a stuck bus, a bus with under 3 trips, a part outside its half or with no drive
  state, `peeps_check` or `check_caches`.
