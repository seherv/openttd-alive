# Diagonal roads

Code reference for diagonal road pieces, steps 1 to 3 of [design/diagonal-roads.md](design/diagonal-roads.md): the
map bits, commands and tool. Read before changing a road path that can meet a piece. The rest is in sibling pages:

- [roads-diagonal-driving.md](roads-diagonal-driving.md): how vehicles drive pieces (track status, map ends, drive
  tables, the reseat on a piece end change, braking, YAPF costs, followers, queueing and overtaking).
- [roads-diagonal-junctions.md](roads-diagonal-junctions.md): junction tiles, a piece beside a straight or a second
  piece. Read before changing a path that can meet a junction tile.
- [roads-diagonal-ends.md](roads-diagonal-ends.md): each piece end's kind and the generated strip table. Read before
  changing `GetRoadPieceEnds`, its callers or the strip order.
- [roads-diagonal-oneway.md](roads-diagonal-oneway.md): one-way runs.
- [roads-diagonal-drawing.md](roads-diagonal-drawing.md): sprite slots, roadside, strip spills, lamps and trees,
  redraws. Read before changing `DrawRoadHalfPieces`.
- [roads-diagonal-casts.md](roads-diagonal-casts.md): the cast pass, how a tile draws its neighbours' diagonal road
  scenes. Read before changing `DrawRoadCasts`, a tile type that calls it, or `road_casts.py`.
- [roads-diagonal-bend.md](roads-diagonal-bend.md): the bend across the joint, square tapers, open ends, pair caps and
  their sprite slots. Read before changing `bend_sprites.py` or a piece's end.
- [roads-diagonal-rings.md](roads-diagonal-rings.md): how towns lay diagonal rings and boulevards. Read before
  changing `town_skeleton.cpp`'s ring code.
- [roads-diagonal-dead-pieces.md](roads-diagonal-dead-pieces.md): how the game takes up a piece that leads
  nowhere on a junction tile. Read before changing a path that lays or removes a piece there, or a town's stub.
- [roads-diagonal-motorway-joins.md](roads-diagonal-motorway-joins.md): how a motorway drag carries on a side it
  starts or ends on. Read before changing how a motorway drag treats its first or last tile.
- [roads-diagonal-tests.md](roads-diagonal-tests.md): `peeps_diagroad` and the `diagonal_show` scene scripts.

## Map

- A piece is a half-tile road on a normal road tile, on one of rail's half-tile tracks: `TRACK_UPPER`, `TRACK_LOWER`,
  `TRACK_LEFT` or `TRACK_RIGHT`. A tile holds one piece or a parallel pair (upper and lower, or left and right).
- The mask lives in m8 bits 0..3 of a normal road tile (`road_map.h`): `GetRoadHalfPieces` returns it as `TrackBits`,
  `HasRoadHalfPieces` and `IsRoadHalfPieceTile` test it, `SetRoadHalfPieces` writes it and marks the walk tile.
- A tile without the mask is an ordinary road tile, so a save without peeps loads with none.
- A piece's road bits are the two edges it meets (`RoadHalfPiecesToRoadBits`): upper `ROAD_N`, lower `ROAD_S`, left
  `ROAD_W`, right `ROAD_E`. A pair is `ROAD_ALL`, which code that reads only road bits takes for a crossroads.
- So a reader that treats road bits as a junction, a straight or a kerb skips piece tiles: promenade roads
  (`HasRoadPieces`), junction crosswalks (`JunctionGroundArms`) and straight walker kerbs (`IsCrowdKerbTile`, and
  `KerbAxes` but on a junction tile), whose figures and crowds keep to a piece's kerb instead (docs/peeps-roads.md). Van
  stops skip only junction tiles with pieces (`IsRoadHalfPieceJunctionTile`), since vans halt on runs and pairs. New readers of that kind check `HasRoadHalfPieces` too.
- `GetRoadGridBits` is a tile's X or Y road without its pieces, for readers of straights: zone road runs
  (`ZoneRoadRun`) and the census's runs. A drive-through stop refuses any piece tile. A zone's front counts a lone
  piece only where it meets the edge toward the zone, and a district main road walk (`WalkMainRoad`) crosses a pair on
  the carriageway it entered by. Readers of one edge at a time (yards, `RoadMeetsNeighbour`) read pieces truthfully.
- The road runs census walks each chain of pieces as one diagonal run on its own line, and reads a lone piece that
  draws as a stock corner as a corner (`peep_roadruns_console.cpp`, [test-commands.md](test-commands.md)).
- `RoadHalfPiecesMeeting` maps road bits back to every piece that meets one of their edges.
- m8 bits 4..5 hold a lone piece run's way (`GetRoadHalfPieceWay`), a `DisallowedRoadDirections` as
  a straight's: `DRD_SOUTHBOUND` leaves the piece's trackdirs 8 to 13, `DRD_NORTHBOUND` leaves 0 to 5. On a pair
  `GetRoadHalfPieceWay` gives none: an ordinary pair holds zero and drives by the driver's side, a motorway pair its stored way (`GetRoadHalfPiecePairWay`, [roads-diagonal-motorway.md](roads-diagonal-motorway.md)).
- The word "diagonal" in OpenTTD names (`IsDiagonalTrack`, `DiagDirection`) means the X and Y axes. Piece helpers say
  half piece or half tile instead, and never pass the mask through those.
- `GetHalfTileRun` (`half_tile_run.cpp`) walks a drag's run of half-tile tracks from start to end tile. Modular
  airports share it for diagonal runways and taxiways.

## Commands

- `CmdBuildDiagonalRoad(end, start, roadtype, track, remove, one_way, back)` lays or takes up the run from `start`,
  whose piece lies on `track`, to `end`. An end off that run refuses the whole drag ("drag along one diagonal line").
  With `one_way` it also toggles each tile's way, and `back` turns a one-tile click's way ([roads-diagonal-oneway.md](roads-diagonal-oneway.md)).
- Build stops at the first refused tile and keeps what it laid. A piece already there is skipped. Remove skips refused
  tiles and goes on.
- A run the company cannot pay for in full is refused whole with the cash it needs, as a straight drag is. The
  command is `CMD_NO_TEST`, so it runs its own test first and compares that cost with the company's money. A tile laid
  or taken up can let on a tile that test refused, so each tile is paid for as it goes too, and the drag stops at the
  first it cannot pay for.
- A piece costs and refunds what the road bits it meets cost (`RoadBuildCost`, `RoadClearCost`). A levelled foundation
  adds `Price::BuildFoundation`.
- Street, Road and Motorway lay pieces (`CanLayRoadHalfPieces`). Tram is refused with its own error. Motorway pieces
  have their own rules ([roads-diagonal-motorway.md](roads-diagonal-motorway.md)).
- A piece goes on bare land or beside a parallel piece of the same owner. Any other road or tram on the tile, or a
  crossing piece, is refused.
- Every change to a tile's mask runs `EnsureNoVehicleOnGround`, since step 2 picks the drive table from the mask.
- `CmdBuildRoad` on a piece tile is refused ("a diagonal road is in the way"), or "can't be one-way" for a one-way
  change. A Road drag whose bits the pieces already cover passes as already built, so a straight road or an AI's
  `BuildRoad` can be laid up to a piece's open edge.
- Plain road removal on a piece tile takes each whole piece that meets a removed edge (`RemoveRoadHalfPieces`). The
  bulldozer takes all of a tile's pieces.
- Refused on a piece tile: stops and depots (by the stock rules for corners and crossroads), level crossings, traffic
  lights but on a lone two-way mixed tile ([roads-diagonal-junctions.md](roads-diagonal-junctions.md)), conversion to
  Motorway or tram, and a town's road.
- A drag whose end lies on the map's void edge row is refused whole with the generic error, as a rail drag there is.

## Slopes

- `GetRoadHalfFoundation` (`rail_cmd.cpp`) reads rail's slope tables: flat when every piece's half lies level, a
  levelled foundation when that levels them, refused on steep slopes and for a piece across a one-corner slope.
- Rail's half-tile and steep foundations are not used, since a road tile draws one ground under all its pieces.
- Terraforming under pieces (`TerraformTile_Road`) keeps them while each piece's three corners keep their height, as
  rail does for a half-tile track. The bare half's ground may move.


## Tool

- The road toolbar mirrors rail's: Road N-S, Road X, Road E-W, Road Y, Autoroad. Road N-S and E-W lay runs as rail's
  NS and EW tools do (`DDSP_PLACE_ROAD_RAILDIRS`).
- On Street, Road and Motorway, Autoroad drags as autorail does (`HT_RAIL`, `VPM_RAILDIRS`). A diagonal drag lays a
  run, an X or Y drag lays straight road with road's half-tile ends, or a motorway side with its arrow outline. Tram
  keeps the old autoroad.
- Road N-S, E-W and Autoroad set `HT_TILE_BORDER`, so their hover and drag draw a whole tile border on each tile, as
  the other road tools do, not rail's track highlight (user, 2026-12-01). Airport runs do too, rail runs keep it.
- A held drag on Street, Road, Motorway or a tramway shows what it will build, faded, inside those borders
  ([ui/road-drag-ghost.md](ui/road-drag-ghost.md)).
- The tram toolbars lack Road N-S and E-W. With the
  one-way button down they set a run one way ([roads-diagonal-oneway.md](roads-diagonal-oneway.md)).
- Ctrl or the remove button turns all five into removal.
- Hotkeys follow rail's: 1 N-S, 2 X, 3 E-W, 4 Y, 5 Autoroad, 6 demolish, 7 depot, 8 waypoint, 9 bus stop, 0 truck
  stop, O one-way. Tram keeps the same keys for the tools it has.
- A game writes every hotkey to `hotkeys.cfg` on exit, so an install that ran an older build keeps the old road keys,
  which clash with the new ones. So each player's `[roadtoolbar]` and `[tramtoolbar]` sections go once, at the first
  play/ freeze with the new toolbar, since a build with the old one writes its keys back on exit (user's OK,
  2026-11-19). The friend deletes theirs on that freeze's Windows zip.
