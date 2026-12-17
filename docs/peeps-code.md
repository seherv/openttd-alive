# Peeps code by subsystem

The rules a new code path must keep. Read a subsystem's section before changing its code. The design behind each lives in the DESIGN.md section named.

Pages, one per area:
- [peeps-towns.md](peeps-towns.md): town sprawl, houses, commute pass and demand, leisure and tourism, town mood and ratings, People UI and news, needs loop, groceries, ware shelves and sites, stores. Read before changing any of them.
- [peeps-industry.md](peeps-industry.md): workplaces and crews, power, freight share and unload orders. Read before changing them.
- [receiving-hours.md](receiving-hours.md): the hours an industry takes deliveries and the wait at a shut door. Read
  before changing when an industry takes cargo or a vehicle's wait at a stop.
- [peeps-company-jobs.md](peeps-company-jobs.md): jobs at a company's depots (`peep_depot.cpp`). Read before changing them, or a depot's or vehicle's build, entry or removal.
- [peeps-roads.md](peeps-roads.md): walkers on the map, lay-bys, yards, road U-turns. Read before changing them.
- [peeps-council.md](peeps-council.md): town councils, their items, the review and the pay (`peep_council.cpp`). Read before changing them.
- [peeps-errands.md](peeps-errands.md): goods trips, clinic visits, meals out. Read before changing an errand, a goods, medicine or meal shelf, or an eatery.
- [peeps-save.md](peeps-save.md): what each chunk and table saves, the `XSLFI_PEEPS` version rule and the timer wheel. Read before changing a save chunk.
- [walk-zones-lights.md](walk-zones-lights.md): walk zones, walks with no stop, back houses, walk passages. Read before touching `src/peeps/peep_walk.*`.
- [road-lights-code.md](road-lights-code.md) and [road-lights-room.md](road-lights-room.md): traffic lights. Read before touching `src/road_light.*`.
- [rider-ways.md](rider-ways.md): which ways the route planner gives riders. Read before changing `src/linkgraph/mcf.cpp`.
- This page: module map of `src/peeps/`, money and wear, units, windows and status bar, peep trips on cargo packets, cargo destinations.

## Module map of `src/peeps/`

- `peep.cpp` (records, slots, jobs, families, building registry, populate, load, tick), `peep_trip.cpp` (a
  peep's day, rides, job search, cargo hooks), `peep_crew.cpp` (industry crews, stocks, intakes), `peep_depot.cpp` (depot jobs), `peep_mood.cpp` (moods,
  misses, ratings, strandings, People news), `peep_plan.cpp` (commute pass, planner tables, what a gone station or town
  leaves), `peep_home.cpp` (empty homes), `peep_food.cpp` (groceries, shelves, shopping, ware shelves),
  `peep_power.cpp`, `peep_sale.cpp` (a set's off-sale year), `peep_school.cpp` (where kids and students go to class), `peep_festival.cpp` (town festivals), `peep_council.cpp` (town councils), `peep_site.cpp` (building sites), `peep_house.cpp` (house
  roles, store counts), `peep_town.cpp` (sprawl, satellites, hamlets, stores, called from `town_cmd.cpp` through
  `peep_town.h`), `peep_gui.cpp`, `peep_walk.cpp` (walk zones), `peep_walker.cpp` (walkers on the client),
  `peep_view.cpp` (peep window), `peep_route.cpp` (what a trip has ahead, `PlanPeepTrip`), `peep_route_map.cpp` (that
  route on the map), `peep_text.cpp` (words for people that several windows share), `peep_list.cpp` and
  `peep_list_gui.cpp` (People list, [ui/people-follow.md](ui/people-follow.md)), `peep_problems.cpp` (what peeps miss
  as a list and as map marks), `peep_problems_gui.cpp` (Problems window,
  [ui/problems-window.md](ui/problems-window.md)), `peep_missed_gui.cpp` (the map marks, [ui/missed-rides.md](ui/missed-rides.md)),
  `peep_driver_gui.cpp` (Drivers window, driver wait texts and mark, [peeps-drivers.md](peeps-drivers.md)),
  `peep_van.cpp` and `peep_van_gui.cpp` (company vans, [peeps-vans.md](peeps-vans.md)), `peep_names.cpp` (names, and sorting and searching
  them without building each one),
  `peep_line.cpp` (lines), `peep_line_gui.cpp` (line list and window,
  widgets in `widgets/peep_line_widget.h`), `peep_line_board.cpp` (lines on the stop board), and the console files
  `peep_console.cpp`, `peep_test_console.cpp`, `peep_pose_console.cpp`, `peep_line_console.cpp`, registered from
  `IConsoleStdLibRegister`. Also `linkgraph/peep_demand.cpp`, `cargoroute.{h,cpp}`, `road_light.cpp`, `road_bay.cpp`.

## Save

- The save chunks, the `XSLFI_PEEPS` version rule and the timer wheel: [peeps-save.md](peeps-save.md). Read it before changing a save chunk.

## Freight reach

- A stop reaches industries only within 1 tile (`CA_INDUSTRY`), houses and mail keep the square. A reader of a stop's
  industries, or a test placing a stop, uses `industries_near` or `StationReachesIndustryTile`, never `catchment_tiles`
  ([design/freight-stop-reach-blueprint.md](design/freight-stop-reach-blueprint.md)).

## Money and wear (DESIGN.md Money, Vehicle wear)

- `table/pricebase.h` holds medium cost prices, and the test saves use low costs, three quarters of them. `CmdBuildBridge`, the bridge window and `ScriptBridge::GetPrice` each compute a bridge's cost, so change all three.
- `NeedsAutorenewing` compares the wear share with `engine_renew_wear`. `engine_renew_months` is still saved but unused.
- Breakdown, repair and percent interval settings are `static constexpr` at values that keep the breakdown code from running. Scripts read them through `RemovedSettingValue`.

## Units (DESIGN.md Demand model Units, REDESIGN.md Daily figures)

- A cargo whose multiplier is exactly `CARGO_TENTHS_MULTIPLIER` counts tenths (`CargoSpec::CountsTenths`), and
  `UnitsPerBaseUnit` is 10 for it. strings.cpp formats weights and volumes through `DisplayAmount`. Only original
  vehicles scale against `OriginalCargoMultiplier`, so another set's vehicle whose default cargo counts tenths carries a
  tenth of its load.
- Mail counts tenths with a 12.5 kg bag as its unit. `ShowsTenths` is false for a cargo counted in bags, so its windows show whole bags. Mass comes from the cargo's weight through `WeightOfNUnits`, never from 1,000 kg over `UnitsPerBaseUnit`, which would weigh a bag at 100 kg.
- These count through `UnitsPerBaseUnit`: vehicle weight, crew jobs and paces, the station rating's waiting amounts, the
  station list's bars, the rating tooltip. Cargo graphs count every series in tenths once one shows tenths.
  `CargoDisplayAmount` and `CargoAmountOfDisplay` convert for display and for typed figures.
- Window lines show a peep day: `PeepDayOfLastMonth` for a month's history, `PeepDayOfMonth` for a link graph figure per 30 days.
- The industry and station windows size lines for the widest figure yet and call `ReInit` when one passes it, so they only grow.

## Vehicle pace (DESIGN.md Longer peep day, Faster vehicles built)

- `GetAdvanceSpeed` (vehicle_base.h) moves a ground vehicle or ship `VEHICLE_ADVANCE_FACTOR` (2) times the stock
  distance a tick. Aircraft use `GetOldAdvanceSpeed`, stock.
- `SoftSpeedChange` divides a speed change a tick by `VEHICLE_SPEED_UP_DIVISOR` (2) when it speeds up and
  `VEHICLE_BRAKE_DIVISOR` (1) when it brakes, never to zero. Road vehicles brake for bends, limits and bridges by
  `ROAD_BRAKE_DIVISOR` (2). `DoUpdateSpeed` (ground_vehicle.cpp) softens force minus resistance, so a top speed on a
  hill stays. Ships carry the softened change in `subspeed` (`ShipAccelerate`).
- Road braking (roadveh_cmd.cpp): `RoadVehStopCap` caps a road vehicle's speed at `sqrt(braking * distance)` to its
  own stop, a red light, a zebra with walkers, a red road signal or the tail of a queue, braking at
  `RoadVehStopBraking`, 1.5 times its speed-up rate. It looks up to 16 tiles along the path cache, through tunnels and
  bridges and past queue tails inside them, and walks the arms of an uncached junction near its destination
  (`RoadVehBranchStopFrames`), since YAPF trims the cache there. A vehicle loading in a lay-by is passed as the
  controller passes it. `UpdateSpeed` brakes up to twice as hard when a stop shows up closer than that.
- A blocked road vehicle retries a step only once it regains speed. On the original model that is half as often as
  stock, so `RoadBlockedRetries` halves the drive-through backstop (1480 ticks) and a light's stuck-inside wait (90)
  there. On the realistic model the kick-off speed retries each tick, as stock.
- The original acceleration model divides each slope and turn step's speed loss and each downhill step's gain by
  `ORIGINAL_MODEL_LOSS_DIVISOR` (4), so vehicles hold the stock speeds on hills and bends.
- Realistic braking multiplies its distances by `REALISTIC_BRAKING_DISTANCE_SCALE` (train_cmd.cpp), but not a height's
  energy. Its station approach cap of 15 a tile to go divides by it.
- Ship braking (ship_cmd.cpp): `ShipStopCap` caps a ship heading to a station at `sqrt(braking * distance)` to its
  nearest docking tile, braking at `ShipStopBraking`, 1.5 times its speed-up rate, never below a crawl of 16. The
  distance walks the path cache. Near the dock the pathfinder empties it, so `ShipWaterStepsToDock` searches the water
  (A*) for the nearest docking tile, as far as the ship's braking reach.
- A tick count timed at stock pace goes through `DriveTicks` (vehicle_type.h): road vehicles `ROAD_DRIVE_PERCENT` 60,
  trains `TRAIN_DRIVE_PERCENT` 78, ships `SHIP_DRIVE_PERCENT` 52, aircraft stock. Waits and ride limits stay stock
  tick counts.
  A drive from a stop line (`ReachTicks`) and YAPF's light and zebra penalties stay stock.

## Windows and status bar (REDESIGN.md Station window, Status bar)

- The station window's Supplies line reads `GetCatchmentSupplyMask` at each paint, through `BitmapTileIterator`, since a range-for over a `BitmapTileArea` walks its whole bounding rect. Scripts call `GetProductionAroundTiles` without the workplace rule.
- JGR's `date_with_time` is removed, but `time_in_minutes` still times timetables and `{TT_TICKS}` text, which then show another clock than the status bar.

## Peep trips on cargo packets

- `CargoPacket::peep_trip` (board, alight) tags peep passengers, joins the merge key, is saved in CAPA and never
  changes. `PeepWorld::ledger` lists riding peeps per trip oldest first, matched by count. `CargoDelivery` calls
  `OnPeepCargoDelivered`. `CargoRemoval` and `StationCargoList::Truncate` call `OnPeepCargoLost`, which reads the
  `PeepLossScope` each removal site sets. A new removal path needs a scope, or its peeps skip the walk home. Riding
  peeps are off the timer wheel. Peep packets never wait for a plan. `SweepStrayPeeps` takes them from no-route sublists
  every 256 ticks, and `SweepVehiclePeeps` lets them off in depots and past 3 peep days aboard. `RouteUnrouted`, `Stage`
  and `Replan` never send them to a drawn destination or back to where they boarded. An aircraft in flight has `v->tile`
  0, so use `PeepPlace(v)`.

## Cargo destinations

- `CargoPacket` carries destination, route_station and route_id. `GoodsEntryData::routes` (`CargoRouteTable`,
  cargoroute.h) holds routes for cargo made at that station. `planned_via` sums the plan's flow per next hop for the
  GUI, overlay and scripts, never routing. `FlowStat` remains only for the job's flows and old saves. Rules: DESIGN.md.
- Route lookup needs cargo type and station (`RouteNextHop`, `RouteFinder`). `RouteFinder::Pick` draws only routes to a
  station that takes the cargo now. A `RouteFinder` scans the routes once, on first use, so share one across a plan
  install or a consist's `Stage` calls. New cargo never triggers the scan (`Pick(cp, false)`).
- `RideAhead` (cargoroute.h) keeps cargo aboard past a stop its route does not know, after an order edit. It reads the
  vehicle's order rows through `WalkCallsAhead` (peep_line.cpp), the one walk for where cargo aboard can get off, and
  asks `IsLinkDriven` only for cargo that would change vehicles, since that reads every order list.
- `CargoRouteTable::next_id` is saved, or a client numbers routes differently once IDs wrap and desyncs.
- A link graph node's supply counts sixteenths (`LinkGraph::SUPPLY_PARTS`), and so do a freight job's demand,
  capacity and flow (`LinkGraphJob::FlowParts`). Routes hold whole monthly units. A reader that shows supply uses
  `LinkGraph::MonthlySupply` (DESIGN.md Exact destinations).
- A started vehicle announces its service (`AnnounceService`, economy.cpp, DESIGN.md Service start without a wake-up
  visit): each stop its orders load at counts as visited for `order.selectgoods`, and its links are written at once.
  A new path that starts a vehicle or edits a running vehicle's orders calls it, `AnnounceSharedService` for a
  shared list, and one that edits a list in several steps holds an `AnnounceHold` over them, since a half-written
  list would announce links no vehicle drives. A graph that gains a node or link goes to the front of `LinkGraphSchedule` (`Prioritise`), from
  `IncreaseStats` or, for a link made while its job ran, `JoinNext`.
- Directed cargo with no route waits under `StationID::Invalid()`, which `ShiftCargo` skips. Undirected cargo waiting there boards any vehicle.
- A transfer order delivers only cargo bound for its station, and peeps (`VehicleCargoList::Stage`). Undirected
  freight takes a route from there if the plan has one, else gets off to wait under `StationID::Invalid()`.
  On arrival `SendUnroutedFreight` (economy.cpp) moves freight the vehicle itself can deliver to the key of its next
  stop, and `RouteUnrouted` moves back what was left behind.
- A route breaks when a link goes stale (`MarkRoutesBroken`) or a station on it goes (`MarkBrokenVia`). Restricted links are checked at transfer (`GoodsEntry::IsLinkRestricted`).
- No cargo has manual distribution. A manual value from a save, cfg, console or script becomes the default, asymmetric, or a per-cargo override's class mode. A cfg reads only its first `[linkgraph]` section.
