# Walk zones

The peeps code reference for walk zones, walks with no stop, back houses and walk passages, split from
[peeps-code.md](peeps-code.md), which holds the other subsystems. Road lights are in
[road-lights-code.md](road-lights-code.md) and [road-lights-room.md](road-lights-room.md).

## Walk zones (DESIGN.md Walk zones)

- `peep_walk.{h,cpp}`: zones are game state, flooded only from passenger parts (bus stops, docks and oil rigs reach 6
  walked tiles, rail and airports 10). Railways, motorways and water cut them, level crossings, road bridges and
  crosswalks join them. Peeps board and get off, and passenger acceptance and the Supplies line read, only by zones.
  Mail and freight keep the catchment square.
- Map setters (`SetTileType`, `SetTileHeight`, the `road_map.h` setters, bridge head road bits, road lights) mark a
  tile only while `_walk_zone_marking` is on: the game loop's state section, a command's exec run and a console line
  typed or run at game start (`RunConsoleCmd` in `console.cpp`), never a test run or `CheckCaches`. `StepWalkZones`
  floods the marked tiles' stations at the start of each tick, `ProcessWalkMarks` after each top-level exec and each
  console line that marked, and a daily pass floods each station once a peep day (IDs equal to the tick mod 43200).
- A new map read the flood depends on needs a setter mark, else its zones stay stale up to a peep day, and
  `peeps_check` and `check_caches` report them. `ToggleSnowOrDesert` marks, since snow takes a junction's crosswalks.
  A NewGRF reload marks nothing: the daily pass puts the zones right, and `ForgetWalkPairs` empties the pair cache.
- A sunk tunnel portal ([city-transit.md](design/city-transit.md) Sunk tunnels) takes no mark of its own: its
  `MakeRailTunnel` marks through `SetTileType`, the flood reads every rail tunnel head as blocked, and the sunk bit
  adds no read.
- A junction has no crosswalk on an arm whose plain road leads to a motorway tile or ramp within 16 tiles, a bridge or
  tunnel one step (`JunctionCrosswalkArms`). So `ProcessWalkMarks` and `FlushWalkPairMarks` add the junctions each
  marked tile's road leads back to (`AddJunctionsLeadingTo`), after the write, and redraw them. Every tile between is
  unchanged or marked itself, so the follow back finds the junction for the map before the write too.
- Junctions with diagonal pieces take crosswalks round the joint on the tiles beside them too
  ([roads-diagonal-junctions.md](roads-diagonal-junctions.md)), so `AddJunctionsLeadingTo` also adds each marked
  tile's neighbours with pieces, the tiles round them, and a neighbouring straight across the marked tile's edge. A road
  bridge or tunnel head also follows the road under its first span, which reaches it from behind (the bridged block of
  `tools/walkzone_show/diagonal.sh`). No other road tile holds one. Drawing skips the crosswalk search on a road tile
  with no pieces on it or beside it.
- The block index and the digest are derived and rebuilt on load. The digest feeds the state checksum.
- Each reach floods apart from 0 (`FloodWalkQuarters`), every part's tiles open to all, and a tile keeps the shortest
  walk of the reaches that get there within their own, so zone tiles match one flood and a mixed stop's bus part reads
  its own distances. `ForEachWalkStep` is the one step rule, for the flood and for `TraceWalkZoneWay`.
- Diagonal pieces (DESIGN.md Diagonal roads): a lone piece's corner bits and a junction tile's T or crossroads bits
  already split its quarters by side, so a paved run is walked along each kerb and never crossed, and a junction tile
  rounds each corner. A paved pair closes its two median quarters (`WalkTile::closed_quarters`, no step in or out),
  so walkers keep to its outer kerbs. A bent half changes no walk. On a lone piece the two quarters beside its corner
  quarter step to each other in one half tile (`WalkTile::piece_corner`), so a walk along a run takes 3 half tiles a
  tile, about 6% over its map length, and a step on a lit tile that way crosses no arm. `WalkPlaceHalves` estimates
  max(dx, dy, 3(dx + dy) / 4) quarters and keeps each node no lower than the bucket it searches, and `BoxWalkHalves`
  matches it (`tools/walkzone_show/diagonal.sh` checks each case and a 10 and 20 tile run's kerb walk).
- Walks between a stop and a place: `BeginRide`, and `Walk` given the station, take the zone's half tiles to the place's
  nearest tile (`WalkZoneNearestTile`, which `WalkZoneReachesPlace` shares) at `PEEP_WALK_TICKS_PER_TILE` / 2 each, and
  the straight walk where the zone misses the other end. A peep at a station (`at`) walks on only where its zone reaches
  the target (`WalksTo`, `WalksOnTo` counts what that changed), straight at a station with no zone or for a target on
  a station tile (a guest's bed, a tour's destination), which no other stop's zone holds. A new walk decision at a
  station passes it.
- Their light presses trace one shortest way over the quarters (`TraceWalkZoneWay`), searched only where walked halves
  plus the tile's zone halves stay within the zone's total, in a fixed step order, since presses are game state.
  `ZoneWalkLitCrossings` keeps a lit tile where a step within it crosses one of its road arms, and a lit scene's J
  where a step crosses the road on the A or B tile one of its arms holds on. Walks from no stop keep
  `PressRoadLightsAlongWalk`'s L, which presses a scene only by J's own tile.
- `FloodWalkZoneFrom(box, starts)` floods from (tile, reach) starts. A built station passes its passenger parts and its
  rect as the box, which sets the saved zone's area. The build preview's flood (`FloodWalkZonePreview`, cached in
  viewport.cpp) is client-only and read only by drawing and the build window's text. A marked tile in its box drops it.

## Walks with no stop (DESIGN.md Roads and town streets, slice 3)

- Every walk decision with no stop at either end goes through `PlaceWalkHalves(site, from, to, tiles)`
  (`peep_walkpair.{h,cpp}`): the walk graph's half tiles, within `PEEP_WALK_TILES` (10) to work, on outings and tours,
  `SHOP_WALK_TILES` (20) for food, goods and clinic trips. A place counts from its nearest tile, a station from any of its
  tiles. Walk times take the halves at `PEEP_WALK_TICKS_PER_TILE` / 2 each, and a decision passes them on to `Walk`.
- `WalkPlaceHalves` (peep_walk.cpp) is an A* from the start place's tiles, opened as the flood opens a stop, to the
  first quarter of an end tile. Buildings are nodes as in the zone: reached from a quarter beside, they go on only into
  a back house at 2 half tiles, and a back house start crosses out the same way. Both use the zone's back-house test
  (Back houses below), so `peeps_walkpairs sided` finds no building where they differ.
- The cache keys a pair by both places (`GetWalkPlace`) and searches from the lower key. An entry holds while no tile of
  the 16x16 blocks holding the box of tiles its search read (`WalkPlaceHalves`' `read_box`, set on every return) changed
  its `WalkTileSignature` and neither place's station took a `MarkWalkStation`. It splits over 256 maps, each swept at
  its own cap, so a rehash or a sweep never stalls one tick. Marks queue once the blocks exist, compared at the next lookup or `ProcessWalkMarks` in signed blocks. The cache has
  no daily backstop, so a new map read a walk depends on needs a setter mark and a signature bit. Not saved: it empties
  at the first tick after a load, so its answers never depend on lookup order.
- Searches of the workplace, industry and store blocks go through `ForWalkBlockTiles`, which reaches from the home's
  place box by the limit (a third further in x plus y, for a walk along a diagonal kerb), a diagonal step and
  `PlaceAnchorReach`, the largest layout of the stores, or of the other
  industries for the industry blocks, so a place's nearest tile decides. A wider reach only costs prefiltered lookups.
  The blocks are `PeepBlockTiles` (peep_world.h): per block row one sorted array with block offsets, so a scan reads a
  row's blocks as one span, its columns narrowed by the row's gap to the home box. The `PlaceWalkHalves` and
  `PlaceWalkFloor` overloads that take a `WalkPlace` let a scan reuse the home's place.
- A walk to a station goes to `StationWalkTile`, its sign's tile only when the sign stands on the station, since
  removing a part can leave the sign on a road or a house.
- The link graph job reads `walk_pairs` (LGRJ, no version bump), the node pairs `FindWalkingPairs` joins at spawn from
  each node's `StationWalkTile`, in place of a straight test.
- A worker keeps how it gets to work in `Peep::commute` (walk half tiles, `PEEP_COMMUTE_RIDE`, or unset): set by
  `KeepCommute` when it takes a job, checked again at each departure, reset by `LoseJob`. Readers go through
  `PeepCommuteWalk`, which looks an unset answer up without keeping it. A new path that changes `Peep::work` keeps or
  resets it.
- A broken walk is a kept walk whose departure check fails. The peep rides if a ride back exists, else looks for a job
  it can walk to or ride both ways (`TakeJob(index, true)`), else skips the day, counted under broken walks in
  `peeps_info`. A peep near its job (`PlaceWalkNear`) with no walk or ride looks again on each later day it skips.
- `FindWalkGroceries` is the one nearest-grocery-by-walk rule for `GoShop`, `HasGroceryInWalk` and
  `CountGroceryShoppers`: it looks groceries up in order of `PlaceWalkFloor` and stops once none left can beat the best.
- Job and outing picks (`FindWalkingWorkplace`) draw among the near places and look up only the drawn one, drawing
  again without it on no walk, which picks as evenly as looking up all.
- `StartVisit` looks the walk home up only when home time is nearer than the visit plus the longest walk at that range
  and `HOME_MARGIN_TICKS`, since no earlier visit can be cut. A change to the cut or the margin moves that bound too.
- `peeps_walkpairs verify on` checks every cache hit against a fresh search. `walk` maps one pair, `census` counts the
  refused walks from every home, `kept` checks the kept commutes against fresh lookups, `sided` compares the zone's
  halves to a building with the graph's, and `backs` counts houses with a street front, back houses with a way in and
  those with none.

## Back houses (DESIGN.md Stranded houses)

- A street front is a walkable road (no motorway, no depot), level crossing, drive-through stop, road bridge head or
  `OBJECT_FOOTPATH` beside a place across an open edge. `PlaceHasStreetFront` judges a whole place: a place with a front
  is entered only from the street, a back house also from a reached building beside at +2 half tiles, shorter wins.
  The zone flood and `WalkPlaceHalves` share the test, and `WalkTileSignature` carries a street bit (bit 14) for it.
- A front change moves a whole place, so `MarkedWalkTilesWithFronts` adds every tile of a building beside a marked
  tile, and a zone whose box holds any part floods again.
- `PlotHasWayIn` (peep_walk.cpp): a plot faces a front, or reaches one over open land within 2 x `WAY_IN_OPEN_TILES`
  (3) half tiles, stepping on quarters as the walk graph does (`ForEachWalkStep`), so a way in round a corner counts.
  `PlotKeepsNeighbourWaysIn(plot, cleared)` refuses a plot that takes the last way in of a back house within
  `WAY_IN_OPEN_TILES` + 1 tiles, since a corner step crosses two tiles, past one the plot overlaps and with `cleared`
  read as built on. Both read only the map. A backyard
  (`IsWalkHouse` false) counts as open land, never as a building or a street front.
- Callers: `TownPlotKeepsWaysIn` (town_cmd.cpp, the one check in `TryBuildTownHouse` after `TryLayTownPassage`, with
  `_town_renewed_area` as cleared, empty for a backyard's renewal, and a refusal lays a backyard), the multi-tile house loop, and `FindStoreSite` for every engine-placed store.
  `TownActionBuildStatue` and industries placed at map creation do not check.

## Walk passages (DESIGN.md Walk passages)

- A footpath plot is `OBJECT_FOOTPATH` (object_type.h), an original object only towns lay: owner `OWNER_TOWN`,
  `Object::town` set, 1x1, its `view` the axis walkers cross it along. `ClassifyWalkTile` reads it as clear land, and no
  road or vehicle code sees it. A player clears it as a town house, at the original park's cost and rating
  (`CheckRemoveTownBuilding`). Deleting a town removes its footpaths.
- `WalkPassageGain` (peep_walk.cpp) is the one rule: a line of one or two plots with walkable tiles at both ends, one a
  street, no footpath within 1 tile, and a walk round over the walk graph within 12 tiles at least 4 tiles longer than
  through, the plots read as buildings. Where no walk round gets there, an end that is no street must reach one, so no
  footpath leads nowhere. `WalkPassageOpen` (the ends and `WALK_PASSAGE_SPACING`, 2) runs before the flood.
- Only plain 1x1 houses go, as for stores (`IsPlainHouse`: no church, stadium, park or hotel), asked as `OWNER_TOWN` so
  `CanDeleteHouse` honours protected houses. `IsStartPassagePlot` skips backyards, which walkers already cross.
- `LayTownPassagesAtStart` (peep_town.cpp) lays a new game's from `PopulatePeeps`, after the stores and before peeps move
  in: per town, best gain first, each line weighed again when it comes up, since a footpath shortens the walks round its
  neighbours.
- `TryBuildTownHouse` asks `TryLayTownPassage` for growth and renewal alike. It lays the line through the plot that saves
  most, taking the plot after or before it when that is free land or a finished 1x1 house past its minimum life, cleared
  by `ClearTownHouse`. About 5 us a try, and towns held by sites or materials rarely try.
- `TownLayoutAllowsHouseHere` refuses a house on a footpath's end (`IsWalkPassageEnd`), so growth never closes a passage.
- `peeps_walkpairs passages` runs the start pass on a loaded map, clearing the houses it picks with their residents. The
  census counts footpath plots, a town's census lists them, and `peeps_walkpairs` times the growth test.
