# Company vans

Code reference for company vans, the road vehicles the game drives by itself (DESIGN.md Drivers and company vans,
[design page](design/drivers-and-vans.md)). Read before changing `peeps/peep_van.cpp`, `peep_van_gui.cpp` or any
engine path that skips a van. Step 1 built the van and its windows, step 3 the riders and planned rounds. Drivers'
duties feed the rounds ([peeps-drivers.md](peeps-drivers.md) Vans).

## The van

- A van is a `RoadVehicle` with `VehicleFlag::CompanyVan` (`IsCompanyVan()`). Its route lives on the peeps side, in
  `PeepWorld::vans` by vehicle index: the stops (tile, kind, peeps, label, due time), the current stop, the halt
  countdown, the ticks driven toward the current stop, the minutes waited there, the riders, the round's place and
  target, and `gone`.
- The engine is item 18 of the vehicle set (`OAI\x04`), the crew minibus, `NO_CLIMATE` so it is never sold.
  `PeepVanEngine` finds it by GRF ID and local id, and without the set no van spawns.
- `SpawnPeepVan` builds the vehicle as `CmdBuildRoadVehicle` would, without the command: no unit number, no cost, no
  group, no count. It starts in a road depot of its company or on a plain road tile, and appends a last `Depot` stop
  at the start tile. A depot start rolls out as any vehicle does. A road start needs straight road and no road vehicle
  on the tile, and `PlaceRoadVehicleOnRoad` (`roadveh_cmd.cpp`) puts it on the first straight trackdir.
- Gotcha: `SpawnPeepVan` calls `CargoChanged` under both acceleration models, as `CmdBuildRoadVehicle` does. Before
  jgrpp 3e9328a87d, both build sites called it only under the realistic model. `RoadVehicle::GetCurrentMaxSpeed` caps speed
  by `gcache.cached_max_track_speed`, which only `CargoChanged` fills, and company vans never pass
  `CmdStartStopVehicle`. So under the original model a van stood at speed 0 in its depot's exit and held the buses
  behind it until it gave up, after a peep day. `check_caches` now recomputes road vehicles' ground caches as a load
  does.
- Stops are pick-ups and drop-offs on plain road tiles with 2 road bits or more, a diagonal piece run or a pair
  included, or drive-through stops with road, since the one `Depot` stop is the end the spawn adds. A junction tile
  with pieces is never a stop (DESIGN.md Diagonal roads). A road end holds no track a van stands on, so the pathfinder finds
  no way to it. A label is at most 255 bytes.
- `RoadVehController` runs `StepPeepVan` in place of orders, loading and waiting. A van halts `PEEP_TICKS_PER_MINUTE`
  ticks at each stop, past the middle of its drive path on a straight or a piece (`PeepVanHaltFrame`), behind the line
  before a lit arm or crosswalk as a stop's loading spot (`DriveThroughStopLine`), or anywhere on a bend, with speed 0,
  so it blocks its lane and the traffic behind queues. At a stop with a line on the tile before it, a lit junction or
  a junction with a crosswalk, it halts on that tile at the last frame short of the line instead (`PeepVanHaltsBefore`),
  when that tile is plain road a van may stop on with such a frame. A van past that spot halts on the stop itself.
  Within 3 tiles of its next stop it never overtakes (`PeepVanKeepsLane`), since a van
  mid-overtake cannot halt and drives past.
- It drives through stations: its `current_order` is `OT_NOTHING` with `ONSF_NO_STOP_AT_ANY_STATION`, and the
  order-removal sweeps only touch `OT_GOTO_*` and `OT_LEAVESTATION` orders, which a van never holds.
- The end: entering a road depot calls `OnPeepVanEnteredDepot` from `VehicleEnterDepot`. Its end stop's depot ends the
  round. Any other depot only turns it, as YAPF may send a road vehicle in to reverse. A van whose depot is gone, or
  that started on a road, vanishes when it stands on its end tile.

## Riders

- A rider is in state `InVan`, off the wheel like `Riding`, with purpose `Van` and the round's place, or its home, as `target`. It
  counts as away: never home, walking or stranded. `peeps_info` counts it as "in a company van".
- Purpose `Van` marks a booked driver in any state on the way: `Home` waiting at its door or to walk, `Walking` to its
  stop, `AtWork` waiting at a stop or at the place, `InVan` aboard. `OnTrip` holds `Van`, so hiring, new jobs and
  school runs skip it. The load check refuses `Van` in any other state and `InVan` without `Van`.
- A pick-up stop lists the peeps it takes. At the halt it boards those waiting at the stop or at home beside it, and
  calls a booked driver still at home or walking. The van then waits for walkers, up to 10 walk tiles plus 10 minutes
  past its halt, and boards anyone set down at the stop meanwhile. Each driver getting in keeps the van there at least
  a minute (`GetIn`), so the figure's step reaches it. It does not wait for a driver riding in on a late van, which
  may queue behind it in the lane. A driver missed walks on to the round's place. When the round home leaves the
  place, a driver still on its way out goes home alone: a late rider gets put down at the place and walks home, and
  one still walking to or waiting at a pick-up for a late van turns home. No later home round books it.
- A driver whose duty moves to another place before its van picks it up (`ReplanNextDrivers`, peeps-drivers.md Vans)
  leaves its round. One walking to its pick-up turns back home as far as it walked out (`TurnVanWalkerBack`), and one
  waiting there walks home. Both plan again from home. One in the van, or walking to the old place, goes on there and
  then walks to the new one.
- A drop-off lists the peeps it puts down. One dropped at the round's place waits there `AtWork`, purpose `Work`, until a
  home round books it, else heads home after 8 hours. One dropped beside home arrives home, else walks home.
- `FindVanBooking` finds a peep's stop: out vans first, from their current stop, then planned rounds. A peep that wakes
  or arrives with no booking goes back to its own day (`ReleaseVanPeep`).

## Rounds

- `PlanPeepVanRounds(trips)` takes `PeepDriverTrip`s {peep, depot, place, arrive-by or finish, home}. Trips sharing a
  depot, door (the van's stop at the place, `FindVanDoor`: plain road at or near the place before a stop's own bay, which the vehicle the van serves can hold for hours) and direction group when within 30 minutes of the group's
  first. Places that share a door share vans, so two vans never trail each other to one stop. Each van takes 8, and vans are not
  limited.
- A trip out needs the peep at home and free (not booked, touring or visiting family). A home trip needs the peep
  waiting at the place, or booked to it and on no other home round.
- Pick-up tile: a road tile beside home a van halts on, else the nearest one within 10 tiles the driver can walk to
  (`VanWalkTicks`), else the driver is unreachable and logged. Walking drivers wake at the stop's due time less the
  walk and 5 minutes.
- A driver whose walk between home and the place, within 10 walk tiles, is shorter than its walk to the pick-up plus
  the planned ride walks instead (`WalkBeatsRide`, `walk` in the `vanplan` line, `vanwalk` in the trace). The ride
  search stops once it is past the walk. A home beside a road that joins the place's road only a long way round, as at
  308,962 on the standing save (175 road tiles for 2), walks.
- Out, the farthest first and on toward the place. Home, the nearest first. Equal tiles merge into one stop.
- Timing plans each leg at 110% of its drive at the limits of its roads and bridges, plus 120 ticks on the realistic
  road model and 270 on the original one (`VanLegTicks`, `VanLegAllowance`), and a minute a halt. A
  round out reaches the place 30 minutes before the earliest arrive-by, and leaves its start the planned drive before
  that. A round home is at the place at the latest finish. A place that is the depot needs no drop-off stop, and its
  home round boards everyone at the start.
- Start: the depot when a road depot, else the nearest straight plain road within 8 tiles of it that a van drives out
  of (`VanLeavesBase`: its road leads past 24 road and Manhattan tiles back to the depot). A road piece left inside an
  airport or a yard was once the start, so vans stood there and every driver of the base walked from home.
- `PeepWorld::van_rounds` holds rounds by leave time. `StepPeepVanRounds`, first in the peep tick, sends out each due
  round through `SpawnPeepVan`. A round whose start tile holds a road vehicle, or that boards drivers still riding or
  walking to it, waits a minute at a time, up to 10 walk tiles plus 10 minutes past its target, then misses them as a
  pick-up would. A round that cannot go out is cancelled: its drivers walk on, as after a cut. A round whose drivers
  all went some other way sends no van. Trips out are planned before trips home, so one call can book a driver both ways.
- Leg length: `VanCourse::RoadTo` runs an A* over road trackdirs, bridges and tunnels from where the van halted at the
  last stop, the tile before it behind a line there (`HaltBefore`), with no vehicle, entering tiles as YAPF's road
  follower does: one-way roads, bay and depot mouths, tunnel and bridge ends and
  infrastructure sharing. It tracks the way the van faces. A van turns round at a dead end, where the road ahead leads
  nowhere it can enter. It also turns on a junction tile (`IsPeepVanTurnTile`: 3 or 4 road bits on plain two-way road,
  unless the road is lit, a motorway or under road works, a junction tile with pieces counted by its road bits), and
  at the plain road stop it halted on (`IsPeepVanStopTurnTile`, the same rule with 2 road bits or more), on a T's stem,
  a bend or a two-way piece run too, by the piece's turn back (`CanTurnBack`, as `FindVanJunctionTurn` turns). A
  pair's carriageway and a one-way run never turn it, so it never turns across a median. A stop behind the van costs
  the way to the nearest such tile, plus 2 tiles for the turn. YAPF allows the turn on the same tiles at the same cost
  (docs/peeps-roads.md Road U-turns), and `CheckPeepVanTurnAtStop` asks it as the van leaves a stop, so the timed leg is
  the driven one. Past 32768 settled tile and way states, the leg counts its Manhattan distance on 50 km/h streets, or
  the least drive the search left it if that is less (`VanFarDrive`), and so does one only a turn the search does not
  model reaches, such as a pair's cap. A stop no road links to at all (`VanCourse::Links`) drives no road but keeps its
  halt, and the next leg is timed from the stop before, since the van skips it (Cuts).
- Costs in that search are driving time, as in YAPF
  ([routes-by-driving-time.md](design/routes-by-driving-time.md)): `RoadTo`, its cap and its bound count 1/16 ticks at
  each tile's road and bridge limit (`TileDrive`), up to the crew van's top speed. An any-way search (`Links`,
  `VanLeavesBase`) only asks whether a road exists, and counts tiles.
- Cost on the standing save over 4 peep days with 3 PeepsAI companies, realistic model, on a busy PC: 343 plans, about
  110 ms of planning in all, 2,666 legs and 330,000 A* states. The largest plan took 5 to 9 ms and the largest leg
  settled 10,033 states, a 463 tile drive between stops 25 tiles apart, a third of the cap. Nothing is cached.
  `peeps_van rounds` prints the `vancost` line.
- Measured over 4 peep days with `peeps_van trace on`, in minutes before the round's target:

  | Save, road model | Arrivals | Median | 95% under | Past target |
  |---|---|---|---|---|
  | Standing, realistic | 306 | 5 | 12 | 4 |
  | Standing, original | 222 | 8 | 18 | 5 |
  | A played save, realistic | 169 | 5 | 10 | 0 |
  | A played save, original | 127 | 7 | 14 | 0 |

  Under 2% of legs ran longer than planned. On each model the 4 rounds over 30 minutes late queued behind one AI truck
  that loaded across the van's stop tile. At 32 ticks a road tile, as before, a 463 tile leg on fast road was planned at
  14,936 ticks and driven in 5,996, and its round came nearly 10 hours early.
- A long drive takes 95% of the time at the limits, so the 110% brings a 463 tile leg 35 minutes early. The percent
  covers short legs, where bends, lights and traffic weigh more.
- Trace: `vantrip` lists each trip planned with its door. `vanarrive` names the van, the place, the arrival, target and arrive-by clock times and how early. `vanleg`
  gives each leg's stop, its tiles Manhattan, ticks driven and ticks late against the stop's due time, and
  `vanplanleg` each planned leg's drive at the limits and planned ticks.

## Cuts

- No path to a stop skips it (`OnPeepVanNoPath`): a pick-up's drivers walk on, a drop-off's riders get out where the
  van stands and walk, and the van drives on. Only no path to its end gives the van up. YAPF runs only where the road
  forks, so the van also asks `VanCourse::Links` from where it stands (`CheckVanLeg`) on each leg's first tick, at each
  turn and in each depot it turns in, and skips stop after stop until one is linked. Links ignores the van's heading
  and counts road works open, since a van turns round on any road in time: only no road at all, never a search out of
  states, is no path. A skip onto the end depot the van stands in ends its round there. A van drives through a drop-off
  where nobody aboard gets out, without halting, and so leaves it facing the way the planner timed. Empty with no pick-up ahead, it
  heads for its end. Once a drop-off's last rider is gone (got out early, walked, missed or dropped its pick-up),
  `RetimeStops` takes its 1-minute halt out of the plan and brings each later stop's due forward by it, on a van out and
  on a planned round alike. A drop-off on the tile of the stop before has no halt planned and brings nothing forward.
- A van that gives up, or loses its vehicle, puts its riders down where it stands. Each walks on as a walker, to the
  place on a round out, home on a round home. Drivers it had not picked up walk from home or their stop.
- Walks within 20 tiles go by the walk graph, longer ones straight. A rider with no walk within 20 tiles, or one over a
  day, cannot walk: it is counted (`could not walk` in `peeps_van rounds`), logged with `vannowalk`, and goes back to
  its own day from where it stands. One walking from home to its stop turns back and walks home. One walking to a
  home round's stop finishes that walk and then walks home.
- A peep leaves every van and round list (`ForgetVanPeep`) as soon as it is booked on none: its purpose leaves `Van`,
  or the game frees it (`FreePeep`). Load refuses a list naming a free peep, and a reused index must never inherit a
  booking.

## Deletion

- A vehicle may delete only itself inside its own tick. `RetirePeepVan` marks a van `gone`, and its next tick deletes
  it. No path to its end (`HandlePathfindingResult`), flooding and entering its depot all retire it this way.
- `PreDestructor` calls `OnPeepVanDeleted`, which puts the riders down at the van's tile, erases the state and closes
  the van's windows.
- Bankruptcy and merger: `ChangeOwnershipOfCompanyItems` calls `DeleteCompanyVans` first, outside any tick. It also
  cancels the company's planned rounds.
- A failed pathfinder result skips the stop at once. A depot the van turns in is not its end, so the round goes on. A long route past YAPF's node limit counts as no path.
- A van also gives up after a peep day driving toward one stop, a last guard for one that never turns or meets a fork.

## Kept out of the game's view

- `IsCompanyBuildableVehicleType(const Vehicle *)` is false for a van. Every command, the script checks and the
  station rating loop go through it, so a command on a van fails and scripts never see it. Engine and infrastructure
  code that needs every road vehicle keeps the type overload.
- `IsEngineCountable` is false, so group statistics never count it. Vehicle lists, the depot window and its totals,
  `ScriptVehicleList` and its group filters, the network company stats skip it explicitly.
- `IsBasedVehicle` and `IsRunningVehicle` (`peep_depot.cpp`) skip it, so HQ, depot and station staff never count it.
- Free: no running cost, breakdowns, servicing, ageing, autoreplace or news (`OnNewDay`, `OnPeriodic`, the age
  loops). A train never crashes into it (`RoadVehCheckTrainCrash`), and UFOs pass it by.
- Clicking a van opens `ShowPeepVanWindow`, also from the viewport, so ctrl-click never starts or stops it.
  `VehicleClicked` refuses it, so no vehicle pick (orders, a story page button) gets its ID.

## Windows

- Both windows have classes of their own (`PeepVan`, `PeepVanRoute`) by the van's index, since vehicle window code casts
  every `VehicleView` and `VehicleOrders` window to a vehicle window.
- `PeepVanWindow`: caption "Company van", a viewport following the van, a status line ("Picking
  up", "Dropping off at", "Back to" and the stop's first peep and how many more, its label, the station on it, the
  depot or the town nearest a road end) that does nothing on click, and a Route button.
- The peep window shows a rider "In the company van to" its drop-off, links the van and follows it.
- `PeepVanRouteWindow`: read-only rows, number, kind and label, an arrow and white text on the
  current stop.

## Save and sync

- `PEEP` saves the vans, then the planned rounds ([peeps-save.md](peeps-save.md)). Load refuses
  a route that does not end in its one `Depot` stop, a round with a depot stop or unsorted leave times, and a rider
  whose state is not `InVan`. It makes each label a valid string, since a server's save reaches clients.
  `AfterLoadPeepVans` drops state whose vehicle did not load, and refuses one that held riders.
- `PeepVansDigest` feeds the tick digest with the vans, their riders and the planned rounds. Vans and rounds are made
  only in game ticks or test commands run on every side.
- Test command `peeps_van` ([test-commands.md](test-commands.md)). Van tests run on standing.sav, which loads the
  vehicle set, from a personal dir without the user's installed copy, whose md5 may match the save's and so load the
  set without the crew minibus.

## Crew boats

- `peeps/peep_crewboat.cpp`: free company ships that carry a platform's crew change (DESIGN.md Sea industries, Crew
  boats). They reuse `VehicleFlag::CompanyVan`, so everything above that keeps a van out of the game's view keeps a
  crew boat out too. Each site that casts a van to `RoadVehicle` checks the type first.
- Engine: the ship set's item 29 (`OAI\x06`), never on sale. With the set missing, no platform has a base.
- Base: `FindPeepCrewBoatBase` picks the ship depot nearest the platform within 64 tiles whose company has a dock
  in reach too, then that company's dock nearest the platform. A tie goes to the lower depot index. The depot, the
  crew dock and the platform's dock all lie on one water body (`TilesShareWater` in `ship_berth.cpp`).
- Run: `SpawnPeepCrewBoat` builds it in the depot as `CmdBuildShip` would, with no command, cost or unit number. It
  sails four legs, to the crew dock, the platform's dock, the crew dock again and its depot, and lies 10 peep minutes
  at each stop. It has no order list. A dock leg sets a go-to-station order and the depot leg a go-to-depot order, so
  it takes a berth, brakes and anchors like any ship, and the game's own depot entry ends it.
- `Ship::Tick` calls `StepPeepCrewBoat` before `ShipController`, which skips orders and loading for it. On mooring,
  `MoorShip` calls `OnPeepCrewBoatMoored` instead of loading, and the boat drops its berth when its halt ends.
- `DispatchPeepCrewBoats` sends one at 09:00 for each platform with a change due, a hungry one's crew included, and none out, only from the base
  whose dock the crew walked to, found at midnight. At the crew dock it
  boards the waiting joiners and waits on, a minute at a time, while more walk or ride there, until 11:00. At the
  platform the joiners get off and the leavers board. At the crew dock again the leavers head home. Riders past its
  seats wait for the next day's boat. `OnNewDay` and `OnPeriodic` skip it, so it never ages, breaks down or costs
  anything.
- Break inputs: when a stop is gone, the boat skips that leg. When the crew dock is gone on the way back, it puts in at
  the company's other dock nearest the boat. With no path to a stop, it skips that leg too. A depot gone, sold or with
  no path home retires the boat where it is, and so does a run still out at 20:00, such as one
  kept off its berth by a stopped ship. A crew boat with no seat counts as no crew boat. Bankruptcy and merger delete the company's boats
  (`DeleteCompanyCrewBoats`).
- Save: `PEEP`, after the sent homes, the boats then the platforms' rotas, food owed, hunger day and field. `PeepCrewBoatsDigest` covers both in
  the tick digest. Freeing a peep takes it off its boat (`ForgetCrewBoatRider`). Test command `peeps_crewboat <industry> [send]` prints the base and sails a boat.

## Fish farm workboats

- `peeps/peep_workboat.cpp`: each fish farm's own workboat, which takes its crew from the shore base to the pens and
  back (DESIGN.md Sea industries). It is a `VehicleFlag::CompanyVan` ship owned by `OWNER_NONE`, so a van's
  exclusions keep it out of the game's view and company command checks refuse it. A click on it opens the farm's
  window. Engine: the ship set's item 32, never on sale.
- `SpawnWorkboats` builds one each hour for each farm with none whose landing (`PeepFishFarmLandingTile`, the water by
  the shore base) has a mooring at the pens. It has no depot.
- Day: at the landing it boards the crew waiting ashore from 06:45 and sails when full, when nobody else is on the
  way, or at 07:30. A go-to-station order takes it to the farm's station. There it moors only on
  `WorkboatMooringTile` (`IsShipStopTile`, `ShipMayMoor`). That is the docking tile beside the pens or dock on the
  landing's water nearest the station sign, else the next one with no company ship loading on it.
- It never claims or waits for the farm's one berth (`BerthOrderStation` skips it). While the farm has a workboat,
  no company ship stops on the landing or counts it as a way to the berth, so company ships load without waiting on
  it. The crew starts its shift, and after 10 peep minutes the boat goes back empty. At 15:45 it sails out again,
  and at 16:00 it takes the crew off. It reaches the landing with no order or berth, and the riders end their shift
  and go home.
- `out` and `back` count crew taken to the pens and brought off since the boat was built. Crew sent home from the
  pens, or a freed peep that was at the pens or riding home, counts as back, so the two add up.
- Break inputs: with no path to the pens in the morning, the boat puts the crew aboard back ashore and searches no
  more that morning. It lies ashore until 07:30 (`halt`), the crew there goes home uncounted, and contractors cover the shifts.
  A workboat that retires on the way back passes the rest of that wait on to the next one. In the evening, the crew
  at the pens goes home at once, counted back. With no path back, or the farm's dock or landing gone, the boat
  retires. Its crew goes home and the vehicle deletes itself on its next tick. A crew still out at 20:00 comes in by
  a standby vessel.
- Save: `PEEP`, after the platforms: farm, vehicle, leg, halt, counts, riders and crew at the pens.
  `PeepWorkboatsDigest` covers them in the tick digest. Test command `peeps_fishfarm`.

## Pilot boats and tugs

- `peeps/peep_portboat.cpp`: free company ships that bring a big ship in from anchor (docs/ports-code.md Pilots and
  tugs). Engines: the ship set's items 30 (pilot boat) and 31 (tug), never on sale. `peeps/peep_companyship.cpp`
  holds what they share with crew boats: `PeepShipSetEngine`, `SpawnPeepCompanyShip` and `PeepCompanyShipAction`.
  `SpawnPeepCompanyShip` builds one in a depot as `CmdBuildShip` would, with no command, cost or unit number.
  `PeepCompanyShipAction` is what each boat's step tells `Ship::Tick`.
- `Ship::Tick` sends a port boat to `StepPeepPortBoat` and a crew boat to `StepPeepCrewBoat`. Both skip orders,
  loading, ageing and costs as a van does. `NoPath`, depot entry and deletion dispatch by `IsPeepPortBoat`.
- A port boat sails out on a go-to-station order with no berth, then glides beside its ship with no order, and goes
  home on a go-to-depot order. Bankruptcy and merger delete the company's port boats (`DeleteCompanyPortBoats`).
- Save: `PEEP`, after the crew boats. `PeepPortBoatsDigest` covers the escorts and boats in the tick digest.
