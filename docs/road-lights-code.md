# Road lights: state, posts and hold lines

The peeps code reference for traffic lights (state, posts, hold lines, front reach), split from
[walk-zones-lights.md](walk-zones-lights.md). The room, planning and test-count rules are in
[road-lights-room.md](road-lights-room.md).

## Traffic lights (DESIGN.md Traffic lights)

- `_road_lights` (road_light.cpp, saved in `RLIT`) holds each lit tile's state in absolute `_scaled_tick_counter` ticks.
  `CanHaveRoadLights` is the only shape test, and every reader treats a tile failing it as unlit. A road change drops
  each light within two edges that fails it or `RoadLightNeighbourError` in the same command
  (`RoadLightNeighboursChanged`, from `HalfPieceNeighboursChanged`), redrawing every tile beside it, since a broken
  scene no longer finds the tiles holding its posts. `OnTick_RoadLights` drops the rest at a staggered check.
- The tick steps only `_awake_lights`, and `RebuildRoadLightIndex` wakes every light, so a joining client's awake set differs. No game state or checksum may depend on it. A new change to light state needs a wake and a digest, XORed since the step order is not fixed.
- Posts: `ArmPostOf` places each arm's post and `RoadLightPostSpots` (the night glow) reads it, so a new spot moves
  both. A post standing on another tile (a scene's joint arm on a plain straight or single piece A) is drawn by that
  tile through `DrawRoadLightHeldPosts`. A post on a piece arm is a `PiecePost` drawn with a diagonal head
  (`PiecePostSprite`). A lamp change needs no extra redraw there, since marking a piece tile dirty marks the road
  tiles beside it.
- Every lit arm stops mid-tile on the tile A beside J, at the line just before its crosswalk (`SceneHoldLine`), a stock
  arm included (`StockArm`): its crosswalk lies at J's edge, or would, so the line is the held front's reach plus half a
  unit into A. Where A cannot carry a line mid-tile (`SceneArmAcross` finds no plain straight or lone piece leading on:
  a junction, bend, pair, stop, depot, crossing, bridge or tunnel head, any tram track but a straight through, or a lit
  tile such as a zebra), the arm holds at J's own edge, A's far edge as its vehicles drive, and `RoadLightStopAt` gives
  that stop. Neighbour rules and `WaysIn` read a stock arm at J's edge (`MapArm`), so a line on A refuses no light. The
  frame step asks the light when the front's next point crosses it (`SceneHoldLineCrossed`), on entering the tile when a
  lane meets it at the edge, or before a turn round on the hold tile while any of the turn, or of the way back until the
  front faces its lane (`SceneLineLaneFacing`), crosses it (`SceneTurnAsk`). A tram's loop at its track end asks as a
  U-turn before it starts, one onto a stub beside J at its line for the round trip, holding J till it is back out. While
  it waits, nothing from off the stub goes out onto its arm and the road past the track end waits up to the blocked
  backstop (`TramBoundForStub`). Back out it waits out a walk turn, or a Clear with others inside. A refused front
  stands still. The line is measured along the road from J's edge: the crosswalk's near bar (`PieceCrosswalkSpot` plus
  3) plus the held model's drawn reach (`FrontReach`) and half a unit, so it reads only the map, sets and vehicle
  positions. Fronts stand on their last drive point short of the line, at most 1.41 units back on a piece lane. A plain
  straight across a V takes no crosswalk but stops where one would lie. Beyond a mixed tile's piece a plain straight
  that holds the crosswalk past the bend by its layout (`HoldsBentStraightCrosswalk`, snow aside, so the
  line stays put; road works on B unbend it a while) holds before it (bar 8.63, post 7 units in), else at bar 5 and post
  4. A red line brakes by drive table frames (`FramesToSceneLine`), as a stock red light.
- A zebra's arm holds on the zebra itself (`ZebraArm`, `on_box`), its line the near bar (`ZebraNearBar`: 9.5 units in on
  a straight, 8.63 on a bent one's far side, read by the road, not the ground) plus reach plus the gap. `PlaceArmLine`
  places it, the one rule a lit arm's `SceneArmHeld` uses with the zebra as hold tile: on the zebra where the longest
  line plus one drive step fits, else onto the tile before, else at the zebra's edge (`EdgeArm`). A held tail stands on
  the tile before in both cases, so the zebra holds at its edge unless `SceneArmAcross` takes that tile and it is plain
  unlit road. A line in the hold tile's last step needs the tile before, or a model finds no spot (`SceneLineSpot`),
  never crosses its line and reads as waiting at the edge while it drives through. A bent zebra's mixed side holds at
  the edge: its tile before is a junction. `RoadLightStopFor` lets a front short of a line on the zebra drive on to
  stand at it. `HeldAtEdge` tells an edge hold from a hold on the zebra, and `HeldByZebraLine` keeps a part on the zebra
  heading in out of `TileMoves`, `AnyVehicleInside` and the fault counts until it is past the line, so a walk turn
  starts with fronts waiting on the zebra and a front past its line when it starts drives on through. The room rule
  reads a zebra's arm as it holds (`RoomArm`), from its line on the zebra.
- Held distance ([design](design/roads-junction-crosswalks-and-traffic-lights.md)): every bar sits where the held lane
  meets the paint at 2x (`SceneBarUnits`), so the drawn gap from a held front's ground to the first stripe is the code
  gap (the badge's offset from the art is 0 on our sets). The paint sits off the generator's bands. Every generated
  ground sprite shifts half a unit toward x's low end (`junction_sprites.tile_points`), which moves a lane's paint 0.5
  per unit of x run (0.5 along x, 0 along y, 0.35 on a piece). Stripes start 0.26 inside a plain band, 0.15 inside the
  bent band and 0.17 inside a V's bar along a piece drawn up the screen. J's edge reads the lane along J's straight:
  -0.76 heading NE, -0.26 SE or NW, 0.24 SW. A V's far arm crosses a straight's lanes askew, so its bar is per lane
  (`VStraightLaneBar`), its fronts held 0 to 0.5 before J's edge, and a piece's bar no deeper than -2.31. Only the
  mixed tile's bar at 5 has no paint to follow. Our models stand 0.5 to 1.26 before the paint on a straight arm and 0.52
  to 1.82 on any arm, both road sides: windows 1.0 and 1.41 wide, the drive points' own step. An unbadged model stands
  up to a step further back (`armspread` counts badged models only).
- `FrontReach` reads the front part's `peeps_reach` badge ([sets-vehicles.md](sets-vehicles.md)) for the facing it holds
  in (`HoldFacing`), so each model stands the same gap before its bar (`SceneLineFor`). A model with no badge holds by
  `UNBADGED_FRONT_REACH`: 4 units facing NE or NW, 5.5 facing SE or SW (a body sits a unit south of its point), 5.66
  facing N or S and 6.02 facing E or W on a piece, kept as is, since our sets badge every model. Unbadged Road Hog
  models read so in tests: its lorries `overbar`, and its trams, drawn 4.5 or 5 units facing SW, stand 1 to 2 units
  before a bar, a 1.5-unit `armspread`. Badged, a gap lands between 0.5 and 1.5 units on both, the bar's place on its
  tile only shifting it in that band. No front is held inside its turn: the turn zone (`SceneTurnedUnits`, a bit per
  half unit, 64 bits) walks the drive tables of the tile before and the hold tile from an entry up to 90 degrees off,
  marking each frame whose facing differs from the drawn road's heading at that point (`HoldFacing` of the tile's piece
  or straight), so a front facing along a diagonal piece is not turning, and a turn round on the hold tile asks instead.
  A turn back at a lit arm's tile edge (`reverse_ctr`, kept till the turn starts) waits for the next tile unless the
  whole vehicle fits between the turn and the parts queued heading in (`SceneTurnFits`, `TurnBackFits`; a zebra's line
  keeps the old turns), so no tail blocks an edge waiter's U-turn. A vehicle at a stop reads its facing through
  `PartTrackdir` in `SceneLineBehindTurn`, and the cached stop turn needs `TurnBackFits` too; one refused clears its
  cache, so a van plans again from the next tile. On any road tile, a drive-through stop too, a part reaching the tile
  the part ahead still turns on drives to the edge that turn starts at, and a part turned back after the part ahead left
  its tile takes the way leading to the tile that part came from, else the way nearest it (`FollowPreviousRoadVehicle`,
  `TurnedBackWayFromMap`, trams too), where the stock table sent it round a curve the tile lacks and the game aborted.
  When a light comes on (`CmdBuildRoadLights`, the only place one does), `LetInTurnUnderFreshLight` sets
  `RVF_SCENE_LINE_LET_IN` on each front turning round on a held stretch tile (a reversing trackdir) whose rest of turn
  or way back crosses the line (`TurnCrossesSceneLine`), and enters it through `OnRoadLightEntered`. Such a turner
  counts as inside from then on, short of the line too, so the light holds its way, the walk turn waits for it and the
  fault counts see its moves. Past the hold tile's last point it marks buckets only where no tile before follows. A line
  whose stand window (the line and one drive step behind it) meets the zone, or that falls past the hold tile's lane,
  moves onto the tile before, by the reach facing there, where a braking front finds it. With no tile before, the arm is
  refused instead. The arm's shape checks every model's line, from the shortest reach loaded to the longest, so a
  shorter line in the zone also needs the tile before (`ShorterLineTurned`). A piece arm's lanes leave the hold tile at
  different points (`SceneHoldLine::hold_end` the nearer, `hold_far` the farther, 8.48 and 12.72 units on a chord), so a
  line between them lies on the hold tile in one lane and on the tile before in the other: `SceneLineOnBefore` reads
  past `hold_far`, and a front let in on the tile before keeps its let-in onto the hold tile while it left the tile
  before past its line (`SceneLineLetInCarriesOn`). Every model on an arm stands the same gap past its reach
  (`SceneHoldLine::gap`, `SceneLineGap`): the least, from half a unit up in tenths, at which each model that can drive
  the arm has a spot (by the road and tram types of the hold tile and tile before, the table `BuildRoadTypeRooms` fills
  for the room need too, so a road arm never waits as far back as a tram needs; every loaded model where no engine
  drives those types), clear of the turn zone and a drive step short of the stretch's far end, else the 0.5 margin where
  no gap fits every model. Measured per arm kind (`peeps_lights armgaps`, both road sides), fronts stand 0.5 to 1 unit
  from the bar on a straight and 0.7 to 1.6 on a piece, the tile before a piece or a bent arm, all within a drive step
  of the straight's gap, whether the line lies on the hold tile or the tile before. `peeps_lights frames <x> <y>` prints
  each scene arm's line, turn zone and drive frames. The room checks with no vehicle in hand use the farthest line of
  the models that can drive the arm (`SceneHoldLine::line`), so every client builds the same arms; the shaping that
  moves a line onto the tile before still reads every loaded model, so an arm can keep its tile before while that line
  lies on the hold tile. `tools/roadset/front_reach.py` measures the reach from each set's 1x sheet, with a shortened
  part drawn back by half its shortening. The test count `overbar` reads each held front's own sprite bounds the same
  way (`DrawnFrontReach`, facing N the ground front under the roof, `FrontUpHeight`, less a lay-by bay's or a peel's
  shift across the lane), so a badge out of step with its art shows as a front over its bar. It counts a front not let
  in that stands or meets red, and `overbarfronts` how many it read. A front still turning, 45 degrees off its lane,
  counts by its reach times 0.71 along the lane, one 90 degrees off by none. `turnheld` counts the fronts standing
  within one drive step behind their own line still facing off their lane, of `turnheldfronts` read there. `armspread`
  is the widest spread of held fronts' bar gaps on one arm and lane, and `armsover` counts arms spread past one drive
  step (1 unit, 1.41 on a piece lane). `edgebar` counts, on an arm held at J's own edge (one whose A carries no line), a
  front under red whose drawn front passes the edge, where a stock crosswalk's near bar lies (`CountEdgeHeldOverBar`).
  `crosslit` and `crossunlit` count ticks a standing front, of `crossfronts`, has a part or its tail (the last part's
  bounding box end) on a drawn crosswalk other than the one of the junction that part faces
  (`CountStandsOverCrosswalks`): a scene arm's from J's edge to its bar along the held stretch, a stock one 5 units from
  the edge, a zebra's 5 around its signs. Parts on a bridge or in a tunnel do not count. `stopload` lines give loading
  ticks per moved-back stop and length, with the front behind the line or the tail off it (`CountStopLoad`). `planbreak`
  counts let-in fronts driving another move than granted (`CountGrantedPlanStep`), `planremap` those whose road or light
  changed.
