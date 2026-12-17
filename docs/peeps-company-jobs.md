# Peeps code: company jobs

The peeps code reference for the jobs a company's own buildings give, split from [peeps-code.md](peeps-code.md). The
design is [company-jobs.md](design/company-jobs.md). Depots, HQs, stations, airports and docks are built.

## Depots (DESIGN.md Company jobs, Depots)

- `src/peeps/peep_depot.cpp`. Road, tram, rail and ship depots only (`IsPeepDepot`). `GetDepotIndex` asserts on a
  hangar, so check the depot's vehicle type before calling it.
- Mechanics only, on day shifts: 2 plus 1 for every 5 vehicles based there (`DEPOT_BASE_MECHANICS`,
  `DEPOT_VEHICLES_PER_MECHANIC`).
- `PeepWorld::depots` holds each depot's last recount (jobs, vehicles) and its service credit, `depot_bases` the last
  depot each primary vehicle was built in or entered, and `depot_refusals` each vehicle's last refused visit. All are
  saved, so a client that joins holds what the server does.
- Each depot is a `PeepBuilding` at `Depot::xy`, registered with `RegisterIndustryWorkplace(..., store = true)`, so it
  hires through `workplace_blocks` as store staff do.
- `UpdateDepotJobs` runs at each peep midnight, after `UpdateCrews`, and at the link check after a Depots mark (At
  once below): one pass over vehicles (`CountBasedVehicles`), one over depots. Its digest, credits and the refusal
  count included, goes into the tick digest.
- A line vehicle is based at the depots of its line's `depot_drives`, split by index. A vehicle the line code stopped in
  a depot (`LineVehicleWaitsInDepot`) counts, and a vehicle the player stopped does not. A vehicle standing in a
  depot with no line base is based there, which catches fronts made in a depot without `CmdBuildVehicle`.
- Hooks: `OnPeepVehicleBased` from `VehicleEnterDepot`, `CmdBuildVehicle`, `CmdMoveRailVehicle` and
  `CmdSellRailWagon` (a train split off in a depot), `OnPeepVehicleDeleted` from `Vehicle::PreDestructor` for every
  part, and `OnPeepDepotRemoved` from `~Depot`, which ends every job at once and is skipped while the pool cleans.
- An engine joined behind another keeps its base until the next recount drops it. Load keeps it too, so a client that
  joins between recounts holds the same bases.
- `AddPeepJobsAcceptance`, called from `AddAcceptedCargo_Rail`, `_Road`, `_Water` and `_Object` (the HQ), makes the tile
  accept peeps from map state alone, as an industry tile does.
- Walks: `ClassifyWalkTile` makes rail and ship depots buildings. A ship depot is one place over both its tiles, keyed
  by its north tile (`PlaceTiles`, `GetWalkPlace`).
- `PeepJobsByTown` and `PlaceTown` take a depot's town from `Depot::town`, since a depot tile's town index is not its town.
- Load: `AfterLoadDepotJobs` re-registers each depot's workplace and drops only what the server cannot hold.
- The depot window's workers line (`WID_D_WORKERS`, hidden for hangars) reads `PeepDepotWorkers` and draws through
  `DrawPeepStaff`. Its tooltip gives the visits serviced as a reduced fraction of the shift's filled duties over its
  duties (`PeepStaffView::now`). Locals are workers with a walk to work (`PeepCommuteWalk`).

## Short depots

- `VehicleEnterDepot` calls `OnPeepDepotVisit` before `VehicleServiceInDepot`. A visit adds the filled share
  (`DepotServiceCredit` through `PeepSiteShare`, in 1/65536 parts, `DEPOT_CREDIT_FULL`) to the depot's credit, and
  services only when the credit reaches a whole one, which then drops by one. Every visit counts, order and line visits
  too, and the credit is the depot's, so vehicles share it.
- A refused visit records the vehicle and date in `depot_refusals`. `VehicleServiceInDepot`, the one path that services
  in a depot, returns early while the vehicle holds a refusal, so a later call during the same stay services nothing.
  Its next visit decides again.
- A refused vehicle stays due, so it wears twice as fast (`AddVehicleWear`). A refusal records whether the vehicle
  `NeedsServicing` (due, a pending template replacement or a critical breakdown). One that did holds back
  `NeedsAutomaticServicing` for one service interval from its date (`RefusalHoldsSeek`), so the vehicle does not turn
  straight back to the depot that refused it.
- A depot not counted yet, until the link check after its build, services every visit, as fully staffed, and is
  absent from `depots`, so a save keeps it so. One with no workers services nothing. Without peeps (`populated` false) every
  visit services.
- `OnPeepDepotVisit` sends an aircraft to `PeepHangarServices`, the same credit kept on its airport's count.
- `UpdateDepotJobs` drops refusals of vehicles that left the depot and no longer hold their seek.

## Stations, airports and docks (DESIGN.md Company jobs, Stations)

- `src/peeps/peep_station.cpp`. `PeepWorld::stations` holds each counted station's workplace tile, jobs, posts,
  heads, hangar mechanics, facilities, based aircraft and hangar credit. `aircraft_bases` holds the airport each
  aircraft was last built in or entered. Both saved.
- `UpdateStationJobs` runs at each peep midnight after `UpdateHqJobs`, and at the link check after a Stations mark.
  `ServedStations` walks the order lists once: a
  company station counts while a running vehicle's implicit or stopping goto order names it. It joins those vehicles'
  line windows (`LinePeepHours`), all day for one with no line, into `PeepWorld::station_hours`, saved
  with the rosters and dropped with the station, since a new one may take its index. Hangar mechanics add the hours of the aircraft based there.
- Posts from `CountStationFacilities` and `FacilityPosts`: `PLATFORM_POSTS` a platform track, a road stop tile past
  the first, `DOCK_POSTS` a dock, `STAND_POSTS` a stand, and an airport's tower and fire crew or a heliport's posts
  (`CountAirportPosts`). A classic airport's stands are its machine's terminals and helipads, and a heliport is any
  airport on `AT_HELIPORT`'s machine, NewGRF ones included. A modular airport's stands are its stand pieces, and its
  tower and fire crew come with its first terminal, 1 controller more for each runway of `MODULAR_RUNWAY_MIN_LENGTH`
  tiles or more past the first. Its hangar pieces employ nobody, since the hangar accessors hold none.
- Heads (`TrafficHeads`) count the last whole peep day of `PeepWorld::station_traffic` by its rates, each part
  rounded up. `NotePeepStationHandled`, from each load and unload step of `LoadUnloadVehicle`, adds to today's:
  passengers in tenths by vehicle kind (air, road, other), and freight and mail in kilograms through
  `WeightOfNUnits` (air, other). A lone road stop with nothing else (`IsLoneRoadStop`) takes no heads, freight
  included. Only a served station takes heads. The midnight count first turns today into the last day
  (`RollStationTraffic`) and drops a station that handled nothing in either. Saved and dropped with the
  station. The window's figures round up as the heads do and leave out a lone stop's traffic, so any traffic that
  hires shows.
- `StationRoster` is `PeepPostRoster(hours, posts, heads + mechanics)` over those hours (Rosters below), and the
  station's jobs are its team. A hangar adds `DEPOT_BASE_MECHANICS` plus 1 per `DEPOT_VEHICLES_PER_MECHANIC`
  aircraft based there (`CountBasedAircraft`: the line's hangars, else the hangar it stands in, else its last), so an
  airport with no orders keeps its 2 mechanics.
- The workplace is a store `PeepBuilding` at `StationWalkTile`, kept until that tile leaves the station
  (`OnPeepStationTilesChanged`, from `DeleteStationIfEmpty` and each tile of `RemoveFromRailBaseStation`, moves it
  and lets the staff go, queuing the new tile to hire). Jobs at 0 drop the count, but a staffed station keeps it
  until its held days let the staff go (At once below). `OnPeepStationRemoved` from `~Station` ends every job at
  once. The midnight pass also drops a station gone neutral or off its tile, on every side alike.
- `PeepStationStaffShare` (65536ths) is the site's share now, worked out at each use from saved state
  (`PeepSiteShare`: the roster's, or workers over jobs, rounded up, at a site with no roster yet), never cached,
  since workers come in at any tick and a cache a joining client rebuilds would differ. An uncounted station reads 1.
  `MarkStationStaffDirty` redraws the staff line on each hire, leave and count, and each peep minute.
- `PeepStaffedLoadTicks` stretches each loading slice's wait in `LoadUnloadVehicle` by 1 / (0.5 + share / 2), so
  a load amount of 1 slows as much as any. `PeepHangarServices`, and `PeepHelipadServices` for a helicopter serviced
  on a helipad, add the share to the station's hangar credit.
- `PeepJobsByTown` and `PlaceTown` count a station's jobs in `Station::town`. `AddAcceptedCargo_Station` makes the
  workplace tile accept peeps. Staff riding to their own station arrive as they alight (`peep_trip.cpp`).
- Station window line `WID_SV_STAFF` reads `PeepStationStaff`, drawn by `DrawPeepStaff`. Its tooltip gives the speed,
  the jobs, the facilities, the last day's passengers and tonnes, the locals and those who ride in.
- Load: `AfterLoadStationJobs` drops counts and traffic whose station or tile went, then re-registers the rest.

## Rosters (DESIGN.md Transport staff rebalance, Shifts)

- `src/peeps/peep_roster.cpp`, keyed by workplace tile in `PeepWorld::rosters`, saved. Stations, airports, docks
  and depots take one; HQs keep weekday office hours with none. A caller gives the hours, the duties and the team
  (`SetPeepRoster`). `ClosePeepRoster` goes with `CloseCompanySite`.
- Hours: `AddPeepHours` joins windows from the earliest opening to the latest close on a day from 04:00, all day once
  they span it. `PeepShiftsOf` splits them into the fewest equal shifts of at most 9.5 hours; all day runs 06/14/22.
- `PeepPostRoster(hours, posts, heads)`: one duty per post a shift, a team of 7/5 of those duties rounded up once plus
  the headcount, and floor(5/7 of the team) duties a day, the headcount's going over the shifts earliest first. A
  depot is `PeepPostRoster(hours, 0, jobs)` over its based vehicles' line windows, all day for one with no line.
- Rota: `seats` are slots, at least the team and 7/5 of the duties. Slot s sits at a place round the rota and works
  duty (place + d x duties + phase) mod slots on roster day d when that is below the duty count, else rests. Duties sort
  latest start first, so with slots past the duties a worker moves to later ones, and rests 2 to 4 days in any 7 for any
  slot count. The place (`SeatPlace`) is the slot's rank by its bits read lowest first, so any run of slots, such as
  the empty ones a growing team adds at the end, falls evenly over the shifts, and older slots keep their order.
- A hire takes the empty slot farthest round the rota from the taken ones (`SpreadSlot`), so a short team rests on
  different days and leaves no shift empty. A leave empties its slot. A new roster seats the site's workers in index
  order. `FitWorkers` lets the highest slots go first.
- A change to the hours, duties or slots runs from `ChangeDay`: the first roster day that opens past now plus 4 hours
  (`ROSTER_PLAN_TICKS`, how early a worker plans), plus 8 for drivers (peeps-drivers.md Vans), by the new rota and by
  the one it replaces there, and past the day under way, so no worker has planned by the days it takes. `SwitchPhase`
  turns the new rota so the fewest workers get a first duty within 11 hours of their last or work more than 5 days
  running, by the week before, and then so the most keep the duty that day already gave them. A move of the opening can
  still leave a few short rests. `live_from` holds that day and `kept` the earlier rotas, each with its first day;
  `RotaOn` and `RosterDay` read the rota a tick falls in, and `PrunePeepRotas` drops a kept rota hourly a week after its
  days end. A new roster runs from today. A change rewakes the workers waiting at home for their next duty
  (`RewakeWaiting`), and each seat keeps the duty its worker set out for.
- A line's window change takes its next day; that switch in `OnTick_Lines` marks Depots and Stations for a recount.
- Commute (`DepartForDuty` in `peep_trip.cpp`): a worker wakes 4 hours before its duty (`NextRosterWake`), a driver
  earlier by its relief lead and a long van round, pins it in its seat and leaves by its lead: a walk plus 10 minutes,
  the latest boarding that gets in on time (`LatestBoarding`, up to the 4 hours before), or the employer drive when none
  does. `LatestPeepRouteBoarding` searches back over the stops of each planned route. A run counts only where the line
  calls at them one straight after the other, as a packet boards, and has a vehicle for it (`LineCoveredDepartures`).
  Riders stay aboard where a loop's run ends and the next begins. Each change takes 10 minutes, and a vehicle of no line
  counts as twice its ride plus 45 minutes. The earliest route that makes it sets the lead. Where the drive would take
  over 4 hours too, the worker skips (`SkipDuty`). `PeepSeat::bad_shifts` counts shifts in a row skipped, missed by
  coming home too late from the last one, given up on the way (`GiveUpDuty`) or started over an hour late
  (`CountDutyArrival`), and at 5 the next `DepartForDuty` quits (`QuitOutOfReach`, which adds to the quit news, as any
  skipped day does through `SkipWorkDay`). `FindLineDutyWay` is that choice for anyone, and `FindDutyWay` tries the
  worker's own car over it. A driver keeps the estimate, since it goes by van. It goes home at the duty's end, which
  `StartShift` wakes it for, with no lunch however late it got in.
- `ShiftsOutOfReach` keeps a peep from a job none of whose shifts (`PeepSiteShifts`) it can get to, and
  `PeepAnyShiftServed` gives the industry window its cause. Rules: [design/shift-rides.md](design/shift-rides.md).
- A rest day (`PeepRestsAt`) plans a free day 1 to 3 hours after the roster day opens. Outings and visits of a roster
  worker end 3 hours before its next duty (`TicksUntilHomeTime`), and one home only after its duty started misses it
  (`roster_missed`) and plans for the next.
- `PeepRosterNow` counts the duties under way and those filled, or the latest to start when none is, and
  `PeepRosterShare` is its share. `DutyFilled` reads the seat by the time: before the duty a worker holds it, under way
  that worker is `AtWork` at the seat's place, after it `came_start` names it. `StartShift` sets it when its
  worker comes in during the duty. One in early wakes at the start to set it, so the seat's last ended duty stays
  counted until then. A driver in early counts at the start, from a wake `DriverStaysOn` brings forward to it.
  `EndedDutyFilled` reads an ended driver duty as filled when its own vehicle seat came, or when the drivers who came at
  that start outnumber the given-up and standby duties of that start ranked before it, vehicle duties first. A duty a
  standby covered reads filled. A seat keeps its last duty past its end until `HoldPeepDuty` plans the next. A duty
  missed by coming home late is held as given up. A driver whose vehicle is gone drops its duty.
- `PeepRosterShifts` gives each shift's filled duties today for the staff line, which draws each shift's start and
  share a wide gap apart, or the shares alone when they do not fit.
- `PeepRostersOff` in `peeps_check` finds a seat whose peep does not work there, a seat count off the workers, a
  roster with no site or misshaped, or bad station hours. `peeps_info` gives the on time, late, driven, unserved, rest day and missed counts.

## Company HQ (DESIGN.md Company jobs, Company HQ)

- `src/peeps/peep_hq.cpp`. `PeepWorld::hqs` holds each company's HQ tile, jobs and running vehicles, saved.
- `UpdateHqJobs` runs at each peep midnight after `UpdateDepotJobs`, and at the link check after an Hqs mark: 10
  office staff plus 1 for every 10 running vehicles (`IsRunningVehicle`), on day shifts, a store workplace at the HQ's
  north tile. Its digest mixes into the tick digest. Short changes nothing.
- `OnPeepHqRemoved` from `ReallyClearObjectTile` ends every job at once: a move, a bankruptcy or a merger
  (`ChangeTileOwner_Object` clears the HQ). `UpdateHqJobs` also drops an entry whose company or `location_of_HQ`
  changed, on every side alike. A new or moved HQ hires at the next link check.
- `TileLoop_Object` makes no passengers at an HQ, and its mail only while `PeepHqStaffed`, as a house with residents.
  `PeepJobsByTown` and `PlaceTown` take the HQ's town from `Object::town`.
- Walks: an HQ is one place over its 2x2 tiles, keyed by its north tile (`PlaceTiles`, `GetWalkPlace`).
- The company window line (`WID_C_DESC_HQ_STAFF`, in a selection shown while `PeepHasHq`) reads `PeepHqWorkers`.
- Load: `AfterLoadHqJobs` drops HQs that no longer stand, then re-registers the rest.

## At once (DESIGN.md Company jobs, At once)

- `MarkPeepCompanyJobs` sets a kind (Depots, Hqs, Stations) in `PeepWorld::company_marks` from every command or loop
  path that changes what a count reads: depot, station and HQ builds and removals, vehicle builds, sales, starts,
  stops and new bases, order edits through `AnnounceService` and `DecloneOrder`, implicit orders, line windows, line
  depots and vehicles leaving a line, mergers. A new count source needs a mark.
- `PeepMarksFrozen` holds marks off for the whole load, `AfterLoadGame` included, since load rebuilds what marks
  track. Marks and `company_hires` are saved, so a client that joins between a mark and its check matches.
- `StepCompanyJobs` runs each 32-tick link check after `StepCommutePass`: it recounts the marked kinds
  (`Update*Jobs(false)`), then `HireForCompanySites`. Its digest takes the marks, the counts and the queue's length.
  The peep midnight clears the marks and recounts all three kinds.
- Every count goes through `SetCompanyJobs`, which queues the tile in `company_hires` when a shift grew and has an open
  job. `HireForCompanySites` hires job seekers only, from the homes within `PEEP_WALK_TILES` of the sites, then those
  near the nearest stops of their reach groups (`HireNearOpenings`, up to `NEW_INDUSTRY_HOMES`). `HireNearNewLinks`
  hires for the short company sites a new link reaches too (`group_jobs`). Both go through `HireFromHomes`, where a
  seeker with no industry in a walk takes the workplace it walks to first.
- Held jobs: `PeepWorld::company_held` keeps each site's `PeepHeldJobs`, each shift's highest count of each of the last
  `COMPANY_HELD_DAYS` peep days, today first, saved. Each count notes into today, recounts and the midnight
  count alike. The midnight count first starts a new day, then `FitWorkers` lets go the highest-index workers, or
  a roster's highest slots, past each shift's highest held day, so a drop that holds lets its staff go at the third
  midnight. A roster site holds its team as one day count, since its workers turn through every shift.
- Hiring fills only to today's count: `OpenJobs` counts each shift's open jobs apart, so kept day staff never hide an
  open night job. A count that rises back inside the window fills from the kept staff with no hire.
- Staff past today's count fill at most a full share: `PeepSiteShare` and the hangar and helipad credit cap at
  full. `AfterLoadPeeps` keeps them on a joining client, and `peeps_check` counts a site over capacity
  only past its held day.
- `CloseCompanySite` (a removed depot, HQ or station, or a station's moved tile) drops the held jobs and ends every
  job at once. A moved tile starts a fresh count, which queues the hire.
- `AfterLoadHeldJobs` drops held jobs of sites no longer counted. A site the save holds none for holds its count,
  or its staff when more, for 3 days. `PeepHeldJobsOff` in `peeps_check` finds a stray entry, one below today's count,
  or a counted site without one.
- `PeepWorkplaceStaff` counts `starting` workers apart, and as leaving the workers of the soonest midnight that lets
  any go, with `leave_days` to it. `DrawPeepStaff` adds "N not started yet" while any start, and `PeepStaffTooltip`
  appends "N leave in D days" to each staff tooltip.
- `peeps_info` gives the link check's company cost peak and the midnight one.

## Checks

- `PeepDepotsOff`, `PeepHqsOff` and `PeepStationsOff` in `peeps_check`, the depots, HQs and stations lines in
  `peeps_info`, `peeps_depots` and `peeps_stations` ([test-commands.md](test-commands.md)).
