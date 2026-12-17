# Freight reach of a stop: blueprint

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

How the parts of [freight-stop-reach.md](freight-stop-reach.md) fit, written before the build (2026-12-01). The design
page says what was agreed. This page says which part owns each rule and each place two parts meet. Code that needs a
change to this page waits for the change. Paths are under `jgrpp/src` unless they name a set or `tools/`. The first
critic round (2026-12-01) moved P3 to the reached set, widened the join filter and the supply test, split the founding
check in two and gave the survey a need per supplier. The second round found three of the same kinds again, so those
three moved to the structure: the six build commands reach P3 and P4 through two calls the compiler checks, a part
names its industry by tile, not by ID, and the survey splits each taker's need among the suppliers that can serve it.

## Terms

- A reaching tile is a station tile whose catchment radius is not `CA_NONE`, so every stop tile but an airport's
  airside pieces, buoys and waypoints.
- A station reaches an industry tile when the tile lies within 1 tile (8 neighbours) of one of its reaching tiles.
  `CA_INDUSTRY = 1` is the one constant. Houses and every other tile keep the stock square of `CA_*` round each
  reaching tile, so mail is unchanged.
- The reached set of a station is every industry it reaches, producers included, read as the industries whose
  `stations_near` holds the station. `Station::industries_near` is not it: `AddIndustryToDeliver` keeps only industries
  that accept cargo (`station.cpp:456`), so it never holds a mine, a farm or a greenhouse.
- Two industries trade cargo c when one lists c among its outputs and the other among its inputs. The crew cargo
  (`PeepCargo()`) and mail never count.
- An industry serves c at a station when it is in the reached set and its side of c is on there (`IsPeepTakerOff` for
  an input, `IsPeepSupplierOff` for an output).
- The ring of an industry is every tile within 1 of its tiles that is not its own, gaps inside a sparse layout
  included. Stores have no ring. A ring owner is a tile of a non-store industry. A ring blocker is a house, any
  industry tile (stores included) or an object other than owned land and a footpath (town passages are
  `OBJECT_FOOTPATH`).

## Cases

The Cases section (rows R1 to R15, T1 to T22, F1 to F14, the town edge note and the Left out list) is on
[freight-stop-reach-cases.md](freight-stop-reach-cases.md). The rules below cite its row ids.

## Parts

- P1 Reach (`station.cpp`). Owns which industry tiles a station or a footprint reaches.
  `StationReachesIndustryTile(st, tile)` scans the 3x3 round the tile for reaching tiles of `st`.
  `FootprintReachesIndustryTile(area, reaches, tile)` tests `area.Expand(CA_INDUSTRY)`, and reaches nothing when
  `reaches` is false, as for an airside piece kind. `ForAllStationsReachingIndustry(ind,
  fn)` walks `ForAllStationsAroundTiles` over the industry's own tiles with the first test. `ReachedIndustries(st)`
  returns the reached set.
- P2 Supply switch (`peeps/peep_orders.cpp`). `PeepWorld::suppliers_off`, a set of (station, cargo, industry) beside
  `takers_off`, with `IsPeepSupplierOff`, and `IndustryFeedsStation(ind, cargo, st)`, true when the station is in the
  industry's `stations_near` and the supplier side is on. Owns whether an industry's cargo enters a station.
- P3 Built for (`Station::built_for`, `peeps/peep_orders.cpp`). The industry a stop was built for, and
  `SettleStopTrades(st, added, part_for)`, the one function that sets the starting switches when a station's reached
  set grows. `ResolvePartFor(area, reaches, for_tile)` turns a build command's tile into the part's built-for. A bus
  stop is built for no industry.
- P4 Join finder (`FindJoiningBaseStation`, `station_cmd.cpp`). Owns whether a new part joins a nearby station.
- P5 Founding checks (`CreateNewIndustryHelper`, `industry_cmd.cpp`). Owns the ring, the gap and the water side for
  a new industry or store.
- P6 Ring keepers. Houses through `CanBuildHouseHere` (`town_cmd.cpp`), which every house path calls per tile.
  Objects at their placing paths: `CmdBuildObject` (player objects, company HQ, owned land, random objects at
  generation), the lighthouse (`object_cmd.cpp:1200`) and the transmitter (`object_cmd.cpp:1311`). Not inside
  `BuildObject`, which also places town passages (`peeps/peep_town.cpp:1284`) and owned land.
- P7 Regions (`worldgen/industry_regions.cpp`). Owns where a type may stand: the greenhouse's town edge and the
  water side.
- P8 Store sites (`FindStoreSite`, `peeps/peep_town.cpp`). Owns the shopping street order.
- P9 Survey (`PeepLinkedSurvey`, `peeps/peep_linked.cpp`). Owns which suppliers can serve each taker and how the
  taker's need splits among them.
- P10 Views: the build preview's look, the coverage view, the station highlight, the zoning overlay, the station
  window and the build tool hover. Step 2, after a UI pass.
- P11 PeepsAI (`tools/ai/PeepsAI/stops.nut`). Places freight stops within 1.

## Joins

Each join names its owner, then why both sides agree by construction.

- Station lists, acceptance, output, industries founded later (P1). `RecomputeCatchment`, `GetAcceptanceAroundStation`
  and `RemeasureIndustriesToDeliver` test `StationReachesIndustryTile` on each industry tile, so a load's remeasure
  finds the distances a recompute finds (R14). `PopulateStationsNearby` and the cache check's industry comparison both
  walk `ForAllStationsReachingIndustry` (R15). The bitmap stays the full square for houses, and a tile that turns into
  an industry later is still tested by P1 (R9, R10).
- Build preview, script API (P1). `GetAcceptanceAroundTiles` and `GetProductionAroundTiles` hand their area before the
  expand to `AcceptanceOfTiles` and `ProductionOfTiles`, which call `FootprintReachesIndustryTile` on industry tiles.
  `FillIndustryCatchment` caps the industry part at `CA_INDUSTRY`. The build window and the scripts share these. The
  preview of an airside piece passes `reaches` false, as its command does (R11).
- Preview against built stop (P1). Both are "within `CA_INDUSTRY` of a reaching tile", one constant, and R11 compares
  them.
- Every reader of "this industry's cargo enters this station" (P2). `IndustryFeedsStation` is the one test.
  `StationTakesGoods` gains the `Source` and calls it for an industry source, so `MoveGoodsToStation`,
  `AnyStationTakesGoods` and the survey's supply pass go through it. Freight on call's `ProducerStores`, the loading
  status's `FindProducers` and the window's `GetCatchmentSupplyMask` call it in place of their `stations_near` test
  (T18).
- Delivery split, freight on call, survey takers, station window (existing switch). `IsPeepTakerOff`, unchanged.
- New station, new part, industry founded later (P3). `SettleStopTrades` has two callers.
  `Station::AfterStationTileSetChange(true, type, part_for)`, which all six build commands call once their tiles are
  placed (rail station, road stop, dock, dock piece, airport piece, classic airport), takes `ReachedIndustries` before
  its `RecomputeCatchment` and after it, and passes the difference. Industry founding passes the new industry to each
  station in its `stations_near`, by station index. `RecomputeCatchment` never settles, so load, a catchment setting
  change and every cache check leave the switches alone (T15).
- A part's built-for against the join and the settle (P3). Each build command calls `ResolvePartFor` once and hands
  the result to `FindJoiningStation` and `AfterStationTileSetChange`. Neither takes a default, so the compiler lists
  every build command that must pass it, and no seventh command can skip it.
- Built-for against join, name, window (P3). `built_for` is written by the build commands and the window's command
  only. A new station takes the part's built-for, and a joining part sets it only when the station has none. A
  station that loses its last part (grey sign) drops `built_for` and its switches in `DeleteStationIfEmpty`, so a
  part that brings it back is built for its own industry (T24). The window's command changes `built_for` alone,
  never a switch. The join finder, `GenerateStationName` and the window
  read it.
- Built-for against closing (P3). The Industry destructor clears `built_for` on every station naming it by a scan of
  all stations, since a T10 station is no longer in its `stations_near` (T9).
- Auto join against built for (P4). The filter sits in `FindJoiningBaseStation`, which every build command's join
  goes through. It skips a nearby station that serves, switched on, any industry other than the part's built-for X
  that trades a cargo with X (T6, T13, T14). It passes the station built for X (T19), the station under the new
  tiles (T20), and a distant join, which names its station.
- Founding against standing buildings (P5 and P6). Two predicates on one pair of tile tests, ring owner and ring
  blocker. `InIndustryRing(tile)` finds a ring owner of another industry among the 8 neighbours.
  `RingHoldsBlocker(layout)` finds a ring blocker on a tile within 1 of the layout, not its own. P5 refuses a site
  when a layout tile is `InIndustryRing` (F2, F1 seen from the standing side) or, for a non-store type,
  `RingHoldsBlocker` (F1). P6 refuses a building on a tile that is `InIndustryRing`. I3 scans with the same blocker
  test.
- Gap against store sites (P5). `FindStoreSite` probes through `BuildTownStore` and so through the helper. It holds no
  gap rule of its own.
- Water side, town edge (P7). The region rule decides. The greenhouse's NML location check goes, so one rule places
  it. With a council site the town edge reads as plains outside every town core, as `PlainsNearTown` reads as plains
  there, since the council's ring lies past its own town's edge (F12).

## Data

- P1 needs the station's own tiles and their radius (map), the tile's type. Count: an industry tile at Chebyshev
  distance d from the nearest reaching tile has 2 states (d 1 reached, else not), from 1 value, d. Houses keep d up
  to the tile's `CA_*`. The radius 0 of airside pieces is the second value, so 2 values for 2 outcomes. The reached
  set needs nothing new, it is the `stations_near` membership P1 already builds.
- P2 needs (station, cargo, industry) per off entry, 5 bytes as `takers_off`. For a traded cargo c between supplier
  A and buyer B at one stop, 4 states (A on or off, B on or off), from 2 switch bits. All 4 are valid: the default
  sets one of the middle two, the player may set the rest, and T8 says what both on does.
- P3 needs `built_for` (an `IndustryID`, saved by `SLE_CONDVAR_X` in `sl/station_sl.cpp` under a new
  `XSLFI_PEEPS` version), the station's reached set before and after the command, each industry's input and output
  lists, and both switch sets. Shown states: for X (X in the reached set), for X but X out of reach (T10, shown as
  nothing), none. Value plus reached-set membership gives 3.
- The six build commands gain a `for_tile`, the tile of the industry the player built for (the GUI's nearest reached
  industry), invalid from scripts. A tile, not an `IndustryID`, since a client's command can run after the industry
  closed and its ID went to a new one, and the tile names whatever stands there when the command runs.
  `ResolvePartFor` takes the industry on `for_tile` when the part's reaching tiles reach it, else the lowest index they
  reach, else none (T11, T16). An airside piece kind reaches nothing, so it resolves to none. The window's command
  takes a tile the same way.
- `SettleStopTrades` per added industry N and cargo c. "Already serves" reads only the reached set before the build
  and the batch members settled ahead of N, never a member not yet settled or its stale entry, since a new member sits
  in `stations_near` with no entry and would read as on. Order: the station's `built_for` when it is in the batch,
  then the part's built-for, then by industry index, so every client settles alike (T5).
  - The station's `built_for` wins. Its side of each cargo goes on, and the other side goes off at this station for
    every industry it trades that cargo with, standing members included (T19). So a stop reads "for X" only while X
    loads or takes there.
  - Any other N: its side of c starts off when the station already serves, switched on, an industry that trades c with
    N, else on. 2 states from 1 test. It sets on as well as off, so a stale entry from an earlier visit is overwritten.
- P2 saves `suppliers_off` as `takers_off` is saved, in a block of its own in the PEEP chunk under the new
  `XSLFI_PEEPS` version, with the count header and the corruption check of `sl/peep_sl.cpp:1282`, so a joining client
  gets every switch (T21).
- P4 needs the new part's built-for X, resolved as above before the join, each nearby station's reached set and
  switches, and the station under the new tiles, which it passes.
- P5 needs the layout tiles, the spec's input and output lists, the map, the region bits, and who founds:
  `creation_type` plus a new `chosen_tile` flag, true only for a company's funding in `CmdBuildIndustry` (not
  prospecting, not the council). Two map tests per site, `InIndustryRing` on each layout tile and `RingHoldsBlocker`
  for a non-store type. The gap maps 7 founders to 2 states (apply, skip), from the flag and the editor test.
- P6 needs `InIndustryRing` on the tile it builds on, its only map read.
- P7 needs a new region bit, `IRB_TOWN_CORE`, the diamond of 16 round each town centre, drawn as `IRB_NEAR_TOWN` is
  with `TOWN_REACH` 24. Town edge is near town, not core, plains. With a council site it is plains, not core.
  Fallback as plains near town: town edge, then plains near town, then plains, then anywhere. The water side is a
  per-type flag on the rule, read at founding against the ring tiles. Generation levels a water-side type's footprint
  only, with no `industry_platform` border, since a shore slope always lies between a flat border and the sea.
- P8 needs the town's store tiles within 2 of a candidate site and a road tile within 1 of both, read from the map.
- P9 needs, per network, each taker's need and the stations where it takes, and per supplier the stations it feeds
  there (`IndustryFeedsStation`). Cargo skips only its first station on the way (`economy.cpp:1172` skips only the
  source industry), so a supplier can serve a taker unless the taker takes only at the one station the supplier
  feeds on that network (T8). A supplier off at the taker's stop and feeding another stop on the network can serve it
  (T17).
- Each taker's need splits among the suppliers that can serve it, by what each can make, and a supplier's rate is the
  sum of its parts, capped at what it can make (T22). With every supplier able to serve every taker this equals
  today's network share, so only the T8 case changes. A network with houses still takes all a supplier makes. Cost:
  takers times suppliers on each network, a few hundred steps a pass.

## Invariants

- I1: every station in a non-neutral industry's `stations_near` has a reaching tile within 1 of one of the industry's
  tiles. Check: a scan in `peeps_check`, logged each month.
- I2: `Station::industries_near` holds the accepting members of the reached set and no other, at distances measured
  over reached tiles. Check: the stock cache check, routed through P1 (R15).
- I3: no ring blocker stands in a ring, outside the editor. Check: a scan in `peeps_check` with the blocker test.
- I4: after generation, no supplier of c stands within 2 tiles of a buyer of c, and every sand pit, refinery and oil
  well has a shore or water in its ring. Check: a scan after generation on seeds 1, 7 and 11 at 1024, and each type's
  placed count against the main build's on the same seeds.
- I5: switch entries and `built_for` name live stations and industries. Check: the load check, and the cleanups. The
  station cleanup clears its entries. The industry destructor clears its entries and every `built_for` naming it.
- I6: switches change only inside commands and industry founding, on every client in index order, never in
  `RecomputeCatchment`. Check: the sync test and T15.

## Skeleton

- Step 1, every rule crudely through the real game, no new UI: P1 in all its callers, P2 with all its readers, P3 with
  the build command field (the GUI passes the nearest reached industry), P4, P5, P6, P7, P8, P9, the save version and
  the scans for I1 and I3. One test per row of R, T and F through test console commands, and the generation scan for
  I4. The coverage view and the station highlight still draw the full square until step 2.
- Step 2, after a UI pass with previews: the build tool's hover ("For X" by the cursor and the industry outlined),
  the preview's look, the coverage view, the station highlight and the zoning overlay drawing the 1-tile reach of
  industries beside the mail square, and the station window (for X, also serves, supplier rows beside taker rows, a
  control to change `built_for`).
- Step 3: PeepsAI stops within 1, a standing save rebuild, a train to town station to van round test, docs and
  features.html.
