# Peeps code: walkers, lay-bys, yards and U-turns

The peeps code reference for walkers on the map, road lay-bys, yards and road U-turns, split from
[peeps-code.md](peeps-code.md), which holds the other subsystems. The rules a new code path must keep. Read a
subsystem's section before changing its code. The design behind each lives in the DESIGN.md section named.

## Walkers (DESIGN.md Walkers on the map)

- `peep_walker.cpp` draws walks on this client only. Game code may call only its `Note*` hooks, which return at once
  unless this client draws, and nothing in it may touch game state or a game random.
- `UpdateWalkers` runs from `UpdateWindows` before the dirty blocks draw, so it never runs headless, and
  `ViewportAddWalkers` adds the figures in the classic viewport path. A new way to start a walk needs a `Note*` call.
- `peep_view.cpp` (peep window, follow, waiting peeps) and `peep_names.cpp` only read game state. A riding peep's
  vehicle or stop is a guess from the ledger order, refreshed every 150 ms while following, so it may lag a boarding.
- Van drivers: `NoteWalkerVanStep` draws a step between a door or kerb and the van's side door over the van's halt,
  which `GetIn` makes at least a minute. The game has already put the driver in the van or home, so a step stays live
  while its peep is `InVan` or `Home` (`IsWalkLive`). `NoteWalkerFromVan` starts a walk set down by a van at its side
  door, and `NoteWalkerVanWait` stands a driver waiting at a stop. The van's side is where the `RoadVehicle` stood
  when the walk was noted (`VanSideOf`), 3 units off its middle, 2 on a diagonal. There is none in a depot, on a
  bridge or in a tunnel, or more than a tile from where the walk starts, and a step with none is not drawn. Riders
  getting in or out of one van in one tick move 2 units along it in turn (`VAN_SIDE_SHIFTS`), so none hides another. A
  door step starts on the stop's edge toward the home, straight across from the side door, or mid-edge for a home
  ahead of or behind the van (`HouseDoorPoint`). A waiting figure keeps the point where its walk ended (`_van_spots`),
  else the end of a walk from home, else the kerb corner nearest home, so walk, wait and step meet at one point. Van
  walks sample first, ahead of every other walk, and a van event in view resamples once 100 ms have passed since the
  last sample (`WALKER_RESAMPLE_FLOOR`).
- People waiting at a bus stop stand on the side their bus stops at (`SampleCrowds`). `NoteWalkerBus` notes each bus
  that loads by its kerb, its station and its next one in `_bus_kerbs`, kept on this client alone for 3 peep days. With
  none seen yet, `KerbsToward` goes by where the next stop lies along the road. Every `CrowdSpot` names the kerbs it is
  on. The order in which spots fill: the kerb by the stop, open ground beside it, the kerb further along, ground across
  another road, then the other side. One who found their own side full crosses once it has room. `peeps_walkers kerbs`
  prints both counts, for stops in view only, since no other stop has figures.
- A festival crowd starts through `NoteWalkerSit` in `StartVisit`, only for strollers and guests staying in the town,
  since a rider must keep its time to get home. `SampleSits` stands a sit at a festival centre on `FestivalPlaces`: the
  kerbs of road tiles within 4 tiles and the ground round the centre, mixed, nearest first.
- On a piece tile `KeepToPieceKerb` moves a figure's points onto the kerb line 6 units off the nearest piece, on its
  quarter's side, so a walk follows the diagonal across tile joins. A junction tile keeps its straight kerbs and only
  pulls a point off the carriageway. `AddPieceKerbSpots` gives a lone piece's pavement crowd spots facing the road.
- A step round a piece's corner ties with a step through the tile beside it, so `KeepToKerbLine` moves a point between
  two piece points on one kerb line onto that line, only onto the tile's corner. `PointAlong` rounds a
  figure between points on one diagonal along it, since rounding each axis put a figure a unit off the kerb line.

## Lay-bys (DESIGN.md Bus bays, Road stops that hold more)

- A drive-through stop beside a drawn crosswalk loads behind it, at `DriveThroughStopFrame`, read by the stop, its
  lay-by and the stop cap alike (docs/road-lights-room.md).
- `IsLayByTile` is the one test for the art, the shift and the rules: a drive-through bus or truck stop with default graphics on a road. Trams and NewGRF stops get none. Building or removing a stop redraws its road neighbours (`MarkLayByNeighboursDirty`).
- `RoadVehicle::layby_station` names the station whose lay-by the front stands in and `layby_wait` the ticks it has
  waited to pull out, both saved. `EnterLayBy` sets them at each place a vehicle begins loading at a
  road stop, only when the whole vehicle fits, and `PullOutOfLayBy` clears them, both feeding the checksum. A new path
  that begins loading at a road stop calls `EnterLayBy`.
- Passing: `FindClosestBlockingRoadVeh` skips a vehicle whose front has `layby_station` set unless the searcher calls there (`LayByCaller`, one `ShouldStopAtStation` per station per search). `HasExitRoom` and YAPF ask `CallsAtLayBy` the same question.
- Pulling out: `RoadVehController` holds a front in a lay-by until `LayByGapClear` finds its lane clear beside and 16 units behind, or `LAYBY_GIVE_WAY_TICKS` pass. A caller held up behind another in a stop loads where it stands, mid-tile or at a tile edge (`LoadBehindBlocker`).
- `UpdateBayShift` stores the shift and reruns `UpdateDeltaXY`, whose `ShiftLayByBounds` moves the sprite and the box it
  sorts by, so clicks and dirty rects follow the drawn vehicle and a vehicle passing in the lane sorts in front of it or
  behind it. The box keeps 2 units clear of each tile edge, where the furniture's boxes are, since overlapping boxes
  sort by their middles.
- Drawing only: headless games never run it, and no game state may read `bay_shift` or `bay_tile`. `_layby_stats` is not saved and no game state reads it.

## Yards (DESIGN.md Road stops that hold more)

- `road_yard.{h,cpp}`. A yard is a run of drive-through bus or truck stop tiles with default graphics, `IsRoadYardTile`
  (m7 bit 5), opening onto the street toward `GetRoadYardFacing` (m7 bits 6-7). `CmdBuildRoadStop` builds one for every
  default bay-stop request, from the GUI, AIs and game scripts; NewGRF bay stops stay stock bay stops.
- A bay is one column of yard tiles of one stop and facing, up to `YARD_MAX_DEPTH` deep. `GetYardTilePlace` gives a
  tile's depth position, facing and whether its bay is the rightmost or leftmost looking in, each read at draw time
  from the bay's entry tile's neighbour, so no map bit marks the yard's edges.
- `YardLayout` draws a yard tile from `SPR_YARDS` (the road_lights.grf pieces, docs/sets-road.md Yards): each platform and
  each side's furniture is a parent sprite on its own box, the furniture above the platform and company coloured.
  A vehicle's box reaches the head's last unit, so the head's ground sorts below ground level and its bollards past
  the vehicle's box, in the next tile where the head is nearest the viewer. The stop window's facing buttons draw a
  1-tile yard through `DrawYardPicture`, which needs `DrawCommonTileSeqInGUI` to honour each sprite's `offset`.
- The head is a dead end for every builder: `YardHeadMeetError` refuses a piece leading into a head from beyond in
  `CmdBuildRoad` (again after a slope makes a half piece whole), `CmdBuildLongRoad`, level crossings built either way,
  depots, drive-through stops, bridge heads and tunnel mouths. `CheckYardArea` refuses a head meeting ground-level road
  or a stop (`RoadLeadsToward`, which skips a bridge or tunnel passing over or under it), a bay opening onto another
  yard, and a bay deeper than 4. No one-way and no trams on yard tiles.
- Scripts see a yard as a bay stop: `ScriptRoad::GetRoadStationFrontTile` is the tile toward its facing, and
  `IsDriveThroughRoadStationTile` is false.
- A yard is no lay-by, and `IsDriveThroughRoadStopContinuation` never joins a yard run to a lay-by or a yard of another
  facing. Removing a yard tile drops its road.
- Vehicles: a front heading in never enters a yard tile another vehicle stands on, short of one heading out, nor one
  whose next tile has a part within 7 units of its near edge, which would stop the front mid-tile (`YardTileTaken`).
  So the queue stands a tile apart and each caller waits at a tile edge, where it loads once wholly on yard tiles. Once
  loaded it ends its order there (`HoldAtYardEdge`), since a stock order ends only as the vehicle moves, and a held
  vehicle that does not call turns there. A caller held mid-tile never loads, as it could not turn there. A light's
  `HasExitRoom` gives no room into a taken yard tile. One heading in turns where its order advances with no YAPF
  weighing (`IsYardInbound` in `CheckRoadVehTurnAtStop`). `_yard_stats` is
  not saved and no game state reads it.
- Walk zones read no yard bits, so a yard walks as any drive-through stop and needs no marks of its own.

## Road U-turns (DESIGN.md U-turns)

- A Turn around (`reverse_ctr`) skips collisions till its turn starts (stock's till its next tile), but the turn's
  first frame meets others (`RoadVehFindCloseTo` `turn_start`), or two turn on one spot.
- Two fronts can still share one spot at a turn in place: stock's direction filter (`FindClosestBlockingRoadVeh`) skips
  a vehicle facing another way, so a turning front and one driving on overlap. Left as stock (decided 2026-11-22).
- `CheckRoadVehTurnAtStop` caches a turn as a reversing trackdir on the vehicle's own tile, which the pathfinder never
  caches, so the saved path cache carries it. A vehicle turning on a stop tile leaves its lane's occupancy count but
  joins the other lane's only at the next stop tile, and `check_caches` accepts this.
- A company van whose way on lies behind it turns on a junction `IsPeepVanTurnTile` allows, as a small van does in
  town. A YAPF road node with `turn_in` set crosses the junction on that trackdir, reverses at its far edge and comes
  back on its own trackdir. It costs `PeepVanTurnCost`, 2 tiles: crossing it again and the turn. Segments end before
  a junction, so the turn node joins where the van enters it, and `ChooseRoadTrack` offers it on the tile ahead too.
  The path cache holds the turn as three entries on the junction tile: the way in, the reversing trackdir and the way
  back. When the 16 entries cannot hold all three, the cache leaves the turn out whole, since a van that only crosses
  the junction does not turn.
- A van halted at a stop on a junction weighs turning there once its next stop is set (`CheckPeepVanTurnAtStop`).
  After the turn it can leave by any side, so `CheckReverse` adds every way out as a start of its own.
  `peeps_van trace on` prints a `vanturn` line for each turn, a dead end's included, and `vancost` counts those on
  plain road (`IsPeepVanStopTurnTile`).

## Blocked backstop

- Stock `blocked_ctr` lets a vehicle drive through the one ahead after 1480 ticks blocked (`RoadVehFindCloseTo`). A
  front a light refuses gets `RVF_LIGHT_HELD` (rvflags bit 6, saved) and keeps its count, 0 for one that drove up, so
  one blocked at its line by a front of another reach counts on each time it is let in. Each vehicle queued behind it
  with no part on or heading onto a lit tile and not let in at a scene line (`HeldInLightQueue`, `ClearOfLitTiles`)
  gets the bit too, its count capped at `STUCK_INSIDE_TICKS` 90, so it still reads as blocked and parked to breakdowns,
  the counts and the light, but none drives through a held front: the light's own backstop moves it
  (docs/road-lights-room.md). One stopped by its owner, broken down or crashed is not held, one on a level crossing
  drives through to clear the rails, and a jam inside J still breaks.
- A light refuses an overtaker until its overtake ends, which on a bend it never does, so no overtake starts for a held
  front, one behind a held vehicle, or one whose run to the timeout or 1 tile past it meets a lit tile, or meets a turn
  3 tiles from one (`OvertakeNearsLight`). On pieces or off the axes the box ahead of the vehicle, a tile past the run,
  stands in for both walks. On a two-way bend within 3 tiles of a light, or refused by a light, an overtake ends only
  once every part is off the pieces on plain road with its frame in its own lane, and no vehicle stands there short of
  one stopped, broken down or crashed (`OvertakeEndsClear`). Till then it drives on overtaking or stays refused. The
  stock timeout still ends one on a straight without looking.
- A front bound for a full bay or yard (`RoadLightAnswer::awaits_bay`) is refused without the bit, since the backstop
  keeps the room check there: its queue passes it after the stock 1480 ticks, as behind one waiting at a full stop, and
  each vehicle that passes asks the light at the line for its own move. The ask's own room walk tells it (`ExitRoom`):
  a full bay or taken yard is the nearest stop on its way out, or stands right behind the vehicles queued for it.
- The bit is the answer of the front's last step: `RoadVehController` clears it each tick before any early return, a
  step sets it only where the light refuses or a held front blocks, and a tick with no step keeps it. So every other
  wait (a yard, a barred crossing, a turn place, loading) leaves it clear with no clear site of its own.
