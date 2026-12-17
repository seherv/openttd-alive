# Road lights: room, planning and stops

The peeps code reference for traffic lights (arm cache, held stretch, exit room, stop room, walk turns), split from
[walk-zones-lights.md](walk-zones-lights.md). State, posts and hold lines are in
[road-lights-code.md](road-lights-code.md).

## Traffic lights, continued (DESIGN.md Traffic lights)

- `GetRoadLightArms` and `MakeSceneHoldLine` (outside shaping) read a cache of each lit tile's arms and lines
  (`LookUpRoadLightArms`), lazy and never saved. It must match a fresh build on every client, since drawing and test
  runs warm it on one client only. An entry keeps copies of the `_m` and `_me` words within 3 tiles of the lit tile and
  its box partner, and a lookup whose copies differ from the map rebuilds it. The arms read farther (a motorway followed
  down an arm, corner heights, the neighbours of the tile past a tile before), so the whole cache drops after every
  executed command whose type may write the map (`DropMapCachesAfter` in `command.cpp`) and on every road change,
  command or not, such as road works ending (`HalfPieceNeighboursChanged`). It also drops when a light is built, removed
  or falls, on the light index rebuild a load runs, on a set reload (`BuildRoadTypeRooms`), at the end of world
  generation (town skeletons and the one-way recount write outside commands), after a town skeleton's undo
  (`TileSnapshot::Restore`) and past 4096 entries. A trial that writes the map and puts it back (the room test
  `RoadLightBuildError`, `MakesLightFall`) holds a `RoadLightTrialScope`: lookups inside it build fresh and store
  nothing, so no entry from a trial map outlives the trial. Lookups hand out copies, never references into the cache,
  and a line is stored only if no drop came while it was built. Under `PEEPS_TEST=1` every hit is rebuilt and compared,
  aborting on a difference; `PEEPS_ARMS_CHECK=0` turns that off for timing, and `PEEPS_ARMS_CACHE_LIMIT` lowers the 4096
  cap to force drops mid-lookup.
- The line sits on the hold tile A beside J, or on the tile before it where it lies past A's road (16 units, a piece's
  chord 11.31) for the longest loaded reach: a joint arm on a piece, and with the vehicle set's reaches a mixed tile's
  piece far arm heading any way. A front enters A only past such a line, asked once as it enters. The tiles from the
  line to J are the arm's held stretch (`StretchTiles`), read as A alone was: inside counts, edge waiters, walker
  presses and room ahead. The tile before must hold a plain straight or one lone piece leading on to A
  (`SceneArmAcross`), else the light is refused (`SceneArmTooShort`): a junction, bend, pair, station, depot, crossing,
  bridge head, tram track, dead end or map edge there, or another light on or beside it. A change there drops the light
  in the same command. A front let in on the tile before keeps the leave on A (`SceneLineLetInCarriesOn`) and its
  planned way through J. One entering A unlet asks there, as a piece lane's last point on the tile before projects up to
  2.82 units past its edge.
- A vehicle counts as coming to an arm (`HasVehicleComing`) within 2 tiles of road before its line on every arm: units
  from J's edge on the held stretch of an arm with a line, the 2 tiles beside one holding at J's edge, then whole tiles past it.
  The hold counts it only with no waiter (`ArmCanGo`). A room waiter past 90 ticks keeps its exit in Rest or
  Keep (`ExitPromised`).
- A front past a line no light let it past asks at J's edge instead (`RoadLightStopFor`, from anywhere on the arm's held
  stretch, so one past a line on the tile before brakes for that edge) and counts as outside for conflicts until it
  enters (`WaitsAtSceneEdge`): a piece laid on B turns a lit lone T into a scene round the vehicles waiting at J's edge,
  and the light stays. It stands on the crosswalk, so a walk turn waits for it and the Clear phase lets it in, as a bus
  leaving a bay. The saved `RVF_SCENE_LINE_LET_IN` bit marks a front a line let past until it leaves the tile. On a
  two-tile box the saved `RVF_BOX_IN_SLOT` bits keep the slot the front was let in by until its last part leaves the
  box, and are read only on a box tile of that light. They are cleared on every vehicle within 2 tiles when a box really
  formed, split or turned: a road change on or beside the light's key tile or the tile its joint faces
  (`BoxMayHaveMoved`), or the shape check, finds the map's box side differs from the light's saved `box_side`
  (`BoxPartnerMoved`), which the light index is built from, so a joining client reads the same. A light built clears
  the slots of the vehicles inside it, and a front let in at a line that turns back before any part reaches the box
  clears its own
  (`ForgetRoadVehBoxSlotOffBox`). A box's exit room counts the parts on both its tiles by the slot each leaves by
  (`BoxWayOut`, across the joint for a part whose parts ahead left by the other), and a vehicle's own parts
  never block its ask.
- A refused line ask pushes back the choice `RoadFindPathToDest` popped, so a van keeps its route. At the line
  `PlanSceneWay` runs the pathfinder for J and caches its pick, unless it plans a turn.
- A part on a held tile past the line, of a front the light let past there, heading in behind a front gone on or in the
  turn of a front granted it (`BehindTurnedFront`), counts as inside (`InsidePastSceneHoldLine`), its way out read from
  the parts ahead, else the front's pick, else unknown (crossing every move). `MovesConflict` follows the design page's
  rule, and a waiting arm's move keeps its edge turn and round trip bits (`WaitingMove`). An edge turn, a road vehicle's
  turn back on its held stretch off tram track asked heading in, crosses only U-turns and moves out by its arm
  (`RVF_SCENE_TURN_LET_IN`): a part reads so while it turns, or heads in behind a front that plans or drove it
  (`DrivesEdgeTurn`), until the last part has turned. A part with no known way out takes the way its vehicle's other
  parts from the same arm know, when they agree (`TileMovesInside`), one behind a front gone out its arm
  (`AddMovesThroughBehindFront`). `inside_at_build` holds fronts, so the fault counts leave out every part of a vehicle
  inside when the light came on, `crosslit` too. A light sleeps only with both box tiles empty (`TrySleepRoadLight`). A
  turn at the far edge counts from its ask, so each vehicle counts once until it heads back out, and one whose front
  turned back unasked at J's edge counts only while its tail still heads in. A line asked while a front heading in
  stands past it refuses (`StandsPastSceneHoldLine`), so no follower stops on the crosswalk; behind an edge waiter it
  refuses before any wait bookkeeping. Any part past the line keeps a walk turn waiting (`AnyVehicleInside`), on a stock
  arm one heading out only until its tail clears the bar.
- A vehicle queued at a light (`InRoadLightQueue`: on a lit tile, on A or B, or before a lit edge) keeps a pending
  turn around while it stands, unless stopped or broken down, so turn around frees no jam there.
- `RoadFindPathToDest` asks `RoadLightLetsIn` at each tile edge. A refused vehicle asks again each tick and keeps its
  path cache, a turn included. On a lit tile an owner's turn waits for the next tile. A front asks for the move it will
  drive: at its line a planned turn asks as a U-turn (`PlansSceneTurn`), at a tile edge a turn crossing a line or a
  tram's loop into a held stretch tile does (`SceneTurnAsk`, on `PlanTurnPlace`'s tile). A refused turn waits in its
  cache. A grant locks the move till J (`LockScenePlan`). An owner's turn moves into the cache when the front can drive
  it at that edge (`MayTurnAtEdge`), else it waits for a tile past J. Turn button and overtakes refuse, the cached way
  into J holds, and no turn nor depot is planned behind (`MayTurnOnTile`). The walk start waits for a part turning round
  on a hold tile heading in. `HasExitRoom` counts each tile by the frames driven on it (`RoadWayFrames`), a bay stop
  with no free bay, a busy entrance or a vehicle ahead heading in as no room, and ends the room on a tile another
  light's arm holds on at its stop line (`LitTileHoldsBack`). A lay-by passed is open road, save a vehicle pulling out
  of it (`PullOutOfLayBy`) or a tram calling there, since trams never pull in. Past a green zebra, it needs room past
  the zebra or before its line. It skips parts farther from J than the asking front in its lane on its held stretch
  (`UnitsFromScene`) or junction before (`StandsFartherFromEdge`), and fronts waiting at their line on a zebra
  (`ZebraWaiterBehind`). On a stock arm only parts heading in past its line count as inside, since its crosswalk lies on
  J. Room is the vehicle's length plus a gap, half a tile more for an articulated one whose parts spread on pieces
  (`ExitNeed`). Moving vehicles ahead close up at an unlit junction's edge too. While they fill the
  `EXIT_LOOKAHEAD_TILES` looked along with no stop seen, the look grows 16 frames at a time up to twice that room (from
  a green zebra past it), to find what they close up behind. A dead end for the asking vehicle's own road or tram type,
  a tram's track end on a road going on too, or a tile past a track end, where the turn sweeps to its edge, ends the
  room while a vehicle of that type or another one turning or heading back stands on it. Parts turning back count there
  though they are skipped elsewhere. A tram turning back there into the lane out ends it too (`TramTurnsIntoLane`). A
  front entering a tile where a tram turns back into its lane waits at the edge, as does one leaving J, else it holds
  the tram with its tail in J. It goes on after the blocked backstop.
- Room between lights (`ArmRoomError`, `RoadLightRoomError`, test print `peeps_lights room`): from a lit arm's or a
  zebra's hold line (`RoomArm`), the stretch out to the next light's hold line, the near edge of an unlit junction with
  a light within `EXIT_LOOKAHEAD_TILES` past it (`LightPastJunction`), or a level crossing must hold the longest vehicle
  of every road and tram type on it (`RoadTypeRoom`, filled by `BuildRoadTypeRooms` from every engine of the climate as
  `ExitNeed` counts). A tile counts its frames as `HasExitRoom` does (`TileWayFrames`, the fewest of its road and tram
  types). The walk goes on as far as `LightPastJunction` looks even once the room fits, and a light past a junction is
  measured back too, as the arm beside the junction holds before it. `RoadLightNeighbourError` runs this check last, so a
  tile too close takes no light and the shape check reads the same rule. `RoadLightBuildError(tiles, change)` is the one test
  the build commands share: it tries the raw map writes on `_m` and `_me`, checks every light within `BUILD_FALL_BOX`
  still stands, and restores the tiles, in test and execute runs alike. Called from `CmdBuildRoad` (and its crossing
  case), `BuildRoadHalfPiece`, `BuildRoadHalfPieceStraight`, `CmdConvertRoad`, rail on road and drive-through stops and
  road waypoints (refused outright on a lit zebra), and a bay stop or yard on cleared ground (`CheckFlatLandRoadStop`,
  after the clear's own test); removal skips it, except a drive-through stop's. Town road type changes and
  `ReshapeMotorwayTile` skip it, since every road type shares one need with our sets. A light it would turn dark fails
  with its neighbour error, or `STR_ERROR_ROAD_LIGHTS_WOULD_GO_DARK`.
- Stop room (`AddArmStopRooms`, `LitStopShortfalls`): each drive-through stop run on a lit arm's hold tile, or starting
  within `STOP_RUN_TILES` past plain straight road and other runs from it, must hold the longest vehicle of its kind on its road and tram types
  (`RoadTypeStopLength`, filled by `BuildRoadTypeRooms` from each engine's articulated refit mask). The run is up to
  `STOP_RUN_TILES` in-line tiles of the same station and kind. The room heading in counts from the loading spot
  `DriveThroughStopFrontUnits` reads for the arm's line, heading out from the crosswalk's near bar or J's edge,
  whichever lies farther out (`SceneHoldLine::bar`), over the plain road between, each to the run's far end, plus the
  units a tail's bounding box falls short. A run past other tiles counts only the room heading out, since heading in its
  tail trails on them. At the far end `StopEndLineOn` takes the farther of a junction's lit line and its crosswalk line,
  drawn or not, since paving, road works, a motorway or a light's removal move it with no checked command. Heading in
  on the hold tile the room is the run alone, since removing plain road past the run runs no room check. The motorway
  filter in `PieceCrosswalks` never drops the crosswalk facing a run, since `FollowPlainRoad` from that crosswalk stops
  at the run's stop tile, so `MayHoldCrosswalk` and the drawn arms agree there.
  `RoadLightBuildError` takes each standing light's shortfalls before and after the change and refuses one that grows
  past 0 (`STR_ERROR_ROAD_LIGHTS_STOP_TOO_SHORT`), so a short stop in a save blocks nothing else. `CmdBuildRoadLights`
  refuses a new light with any shortfall. `CmdBuildRoadStop` tries the whole dragged area at once
  (`DriveThroughStopsLightError`), `RemoveGenericRoadStop` and the bulldozer the tiles going
  (`DriveThroughStopsRemoveLightError`, lights may go dark), leaving out tiles the removal skips (another company's,
  or under a vehicle). `peeps_lights` prints `stopneed` and `stoproom` lines.
- A junction no vehicle may wait on, before a lit arm held at J's own edge (`NoWaitTileBefore`): a vehicle waits before
  it (`RoadLightStopBefore`, `RoadLightLetsInBefore` in Rest or Keep). A front on it heading into J is J's mover
  (`MovesInFromBefore`: `TileMoves`, `AnyVehicleInside`, `HasExitRoom`), let in at its edge by J's phase and room and
  held through J (let-in bit, `LetInSceneTile`). A turn back there from heading in, its tail too, is an edge turn on
  that arm (`TurnsOnBefore`). A tail on an unlit junction behind waits as unlit traffic does. No
  level crossing lies there (`RoadLightNeighbourError`). A yard is never an arm's hold tile.
- A drive-through stop on a lit arm, or beside a crosswalk an unlit junction or zebra draws at its edge, loads behind
  the line (`DriveThroughStopLine`): `DriveThroughStopFrame` is the last frame up to the stock 11 whose drive table
  point stays the line's units from the edge, read from the map, so a junction built beside a loading bus leaves it
  standing (`AtDriveThroughStopFrame`). The stop tile holds as a straight. A front let in keeps only its way through J
  or its turn back when its destination changes (`RoadVehicle::SetDestTile`). The backstop reads the saved wait
  (`RoadLightWaited`) and the ask's full bay answer (`ExitRoom::FullBay`).
  YAPF adds `RoadLightPenalty`.
- A walk turn lasts `ROAD_LIGHT_WALK_TICKS` 150, 2 tiles at `PEEP_WALK_TICKS_PER_TILE` 74, so a walker stepping
  in as it began crosses in time. Keep it over a tile's walk.
- `QueuePress` rings 128 buckets of 24 ticks, so a press over 3072 ticks ahead drops. It must pass a shopper's
  20 tile walk (`static_assert` in `peep_trip.cpp`).
- `road_lights.grf` at `SPR_ROAD_LIGHTS_BASE` comes from `tools/roadset/light_sprites.py`. Rerun it, never edit its output.
- Zebra past the bend: a zebra on a plain straight one mixed scene's piece bends into (B) draws its stripes where B's
  crosswalk lies, 5.625 to 8.625 units from the mixed tile, from the same sprites, its signs beside their middle. B
  bent into at both ends, or cobbled, keeps the stock stripes 6.5 units in. It is built beside an unlit scene, which
  then cannot be lit (too close), and refused beside a lit one, whose arm holds on B. Its arms hold on the zebra at
  its bent near bar (`ZebraNearBar`), as a straight zebra's at 9.5.
- `DrawRoadBits` draws crosswalks whether or not our roads set loads. A light change redraws the junctions beside it (`MarkLitTileDirty`), since a sloped zebra's dirty rect misses their edge.
- `RoadLight::awake` is not saved, since a load wakes every light (`RebuildRoadLightIndex`).
- `RoadLight::shown`, `ways_in`, `inside_at_build`, `stopped_ticks`, `refused`, `entries`, `_road_light_stats` `_road_light_test_pressers` and `_road_light_test_relighters` are not saved, and no game state reads them.
