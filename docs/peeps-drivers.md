# Drivers

Code reference for the drivers of company vehicles (DESIGN.md Drivers and company vans,
[design page](design/drivers-and-vans.md), steps 2 and 3 in [build order](design/drivers-build-order.md)). Read before changing `peeps/peep_driver.cpp`, a vehicle's
start gate, or a path that boards, swaps or drops a crew. Drivers sit on the shift rosters
([peeps-company-jobs.md](peeps-company-jobs.md) Rosters) under their own key, and company vans
([peeps-vans.md](peeps-vans.md)) take them to their duties and home.

## Bases and rosters

- A base is a company site (`IsPeepDriverBase`: a depot, or an airport's staff tile for aircraft), keyed `{tile,
  PeepStaff::Drivers}` beside the site staff's `{tile, PeepStaff::Site}` roster. `CountDriverBases` takes the running
  vehicles `CountBasedVehicles` and `CountBasedAircraft` count, in index order.
- `SetDriverRoster`: each vehicle's hours are its line's window (`LinePeepHours`), else `PEEP_ALL_DAY` (06, 14, 22).
  `PeepShiftsOf` splits them into the fewest equal duties of at most 9.5 h, each repeated `need` times and tagged with the
  vehicle. A line's first duty starts at the base's place, the others at the relief stop. Standbys are `CeilDiv(vehicle
  duties, 20)` duties at the base with no vehicle. The team is `CeilDiv(7 x vehicle duties, 5)` plus the standbys and
  the van crew (`PeepVanCrew`), so a 05-23 bus is 2 duties and 3 drivers.
- `UpdateDriverRosters` runs from `StepCompanyJobs` when depots, stations or drivers are marked, and at each peep
  midnight. It sets every roster, notes the team in `driver_held` (the company jobs rule: keep the highest of 3 days),
  lets drivers past the kept count go at midnight (`FitDrivers`, highest slots first, one aboard only at a later
  midnight that finds it off), and hires when short. A base with
  no vehicles keeps its drivers while its held days do, then closes. New duties on a roster take effect from the next
  roster day, as the core sets them, and the roster calls name their key (`SiteKey`, `DriversKey` in peep_internal.h).
- First duties: `SendFirstDuties` runs after hiring for each counted vehicle. `PeepVehicleDutiesBeforeLive` (the core,
  read only) lays the vehicle's duties of the current rota on the roster days before it runs, ending after now. It
  leaves out one the day's old rota runs at the same times, so a grown crew gets only its extra seats, and one that
  overlaps an old duty at other times, so a day whose hours changed keeps the old hours. Each duty short of drivers pins a seat (start, end, vehicle, `DriverDutyPlace`) and
  wakes its driver, who goes by the timed commute as to its own duty, dropping the outing it planned. `FirstDutySlot`
  picks one at home whatever it planned, with no live pin, in reach, not on holiday today, with no rota duty of its own
  within the 11 h rest gap (`PeepDutiesNear`, not counting a gone vehicle's duty), nearest home first. A bus bought at
  15:00 on a 05-23 line gets today's 14-23 duty. Logged `driver,first duty,...` at `misc=3`, counted in `drivers:`.
  Retried only at a marked link check or midnight, and a driver back from one first duty can take another of the next
  day.
- Crew sizes (`PeepCrewNeed`, rounded up): road vehicles and freight trains 1, plane 2 + 1 per 50 seats, passenger train
  1 + 1 per 200 seats past 200, ship 2 + 1 per 100 passengers or 1,000 t. Wagons moved, sold or refitted call
  `OnPeepVehicleSeatsChanged`, which marks a recount when the need changed, so a grown crew gets its extra seat as a
  first duty the same day. A refit by order or an auto-refit at a station keeps the count, since it repeats each trip.

## Hiring

- `HireDrivers` takes houses within 48 tiles (Manhattan) of the base only, where the vans start, since a van drives
  them to any relief stop, nearest the base first: job seekers first, then house, store and company
  workers at home on days, never an industry crew, a night worker, a tourist or a family guest. `AssignDriver` drops the
  old job (`LoseJob`), sets `driver` and takes a seat.
- A base still short after the scan is marked `driver_unreachable` and hires again only at midnight, or when one of its
  drivers loses the job. The vehicle status line then reads "No driver can reach this depot", which means too few
  peeps who can take the job live within 48 tiles. A driver the vans cannot reach still comes on its own (Vans below).
- `LoseDriverJob` takes the driver off its vehicle and seat, logs `driver,lost` at `misc=3` and marks
  `PeepCompanyMark::Drivers`, so the next link check hires in its place. A team often shares the house nearest the stop,
  so a rebuilt house empties the base at once and a new team is hired at the next link check.
- `DepartForDuty` lets a driver go whose home lies past 48 tiles of the duty's roster place, or who is test-cut
  (`LetUnreachableDriverGo`), and marks a recount so a reachable one is hired.

## Crews on vehicles

- `PeepWorld::vehicle_crews` holds per vehicle its need, base, relief station, the drivers aboard (sorted), the last
  relief stop visit, the gap between visits and `fresh` (started with nobody aboard). `driver_aboard` maps a driver to
  its vehicle and is rebuilt on load from the crews.
- The crew check: each vehicle type's controller returns early while `PeepVehicleWaitsForCrew` says the crew is short, after
  the unbunching checks. Only the base holds a vehicle, and the stop its crew left it at (below): one short in another
  depot drives on short, since nobody is sent there. Once a minute in its base it calls `CrewAt` there, full or not, so
  a vehicle with no relief stop changes drivers at its depot. Each type's `Tick` counts no `running_ticks` while
  `PeepVehicleHeldForCrew` (the same test, read-only) holds, so the wait costs no running cost and no wear.
- `CrewAt(place)`: drivers of the base `AtWork` at that place, in index order, whose seat names this vehicle, board
  while the crew is short. Otherwise each relieves one aboard: a standby or one of another vehicle first, else the
  predecessor whose duty ends by the newcomer's start once now plus the relief lead reaches that end. The lead is half
  the gap between relief stop visits, at most 2 h, so the visit nearest the end changes, and 0 for a vehicle with no
  line, which changes at the first visit after. A relief logs `driver,relief,...` at `misc=3`.
- In a depot, standbys fill a vehicle that is short once its current duty has started, as many as it lacks, never a
  fresh vehicle, which waits for its own driver. A late driver who comes in relieves the standby.
- `OnPeepVehicleAtStop` (from `BeginLoading`) runs `CrewAt` at the relief station. A driver waiting at the relief stop
  also runs it each `DRIVER_CHECK_TICKS` while its vehicle loads there, so a vehicle held at a shut door or a full
  buyer changes drivers during the wait. `OnPeepVehicleStarted` makes a crew, fresh only when new, so a line's morning
  start from its depot keeps standby cover. `OnPeepVehicleReplaced` moves the crew and its duties to the new vehicle,
  and a deleted vehicle drops it, as does a front engine moved onto another train (`OnPeepFrontEngineGone`).
- Overnight handover (docs/design/driver-overnight-handover.md): `LineVehicleWaitsTheNight` is a line vehicle
  loading at its terminus with its held departure over `LINE_IDLE_TICKS` off and its window shut before then. At the
  arrival `LineClaimDeparture` sets the current order to no load, so `LineVehicleUnloadsAll` lets its riders off.
  `SetDoorsForNight` on the line minute shuts the doors of one whose wait begins later and opens them an hour before
  the departure, once a driver is aboard. `PutOffRiders` (economy.cpp, each load round) then stages the riders still
  aboard off as a transfer, freight staying, and returns their reservations. An order edit sets the doors again in
  `SettleLineEdit`, since `CmdModifyOrder` copies the row's load type into the current order.
- When `NextDriverComes` (drivers for the whole next crew: their own, not away nor out late nor with its home gone, or
  standbys covering them) and the terminus is the relief stop, within `DRIVER_REACH_TILES` of the base or reached by vans, `HandOverForNight`,
  from the aboard check of a driver past its duty, lets the driver off at that terminus and saves the stop in
  `crew.parked`. `PeepVanReaches` finds road near the stop and the base and a road joining them both ways. It searches
  from the stop first, so a stop cut off from the base fails at once. The driver goes home through the usual home trip,
  walking or on a van's home round. `DriverDutyPlace` sends the next duty's driver to the parked stop.
- `PeepVehicleWaitsForCrewAtStop` blocks `HandleLoading` past the door wait while the vehicle stands at `crew.parked`
  short of drivers, so it leaves late on the departure it holds. A vehicle with nobody aboard parks at the stop it
  reached, so no vehicle runs empty. One that only a hire could crew drives on empty instead until its base depot holds
  it, so it never blocks a stop (`DrivesOnEmpty`): its base is short after hiring (`driver_unreachable`), nobody comes
  for its next duty and no standby of that duty's day is seated. Each minute it runs
  `CrewAt` there (`CrewParked`, which counts `parked_on_time` and `parked_late`). It unparks one with a driver aboard
  when `NextDriverComes` turns false, which then drives on short until its base holds it. An empty one waits on for a
  cover, and drives on empty once only a hire could crew it.
  `PeepVehicleEmptyAtStop` keeps the doors of any vehicle at a stop with nobody aboard shut from its arrival and its
  riders off (`PutOffRiders`). A driver can board on its own arrival, outside the check, so when the check lets a
  vehicle go, `OpenDoorsForCrew` (economy.cpp) opens doors that neither an empty crew nor its line
  (`LineVehicleDoorsShut`) keep shut, from its row's load type, and runs one more load round, so riders board before it
  leaves. Its window shows the base's crew wait. Arriving at another stop clears `parked`, which is saved.
- A vehicle whose base changes at a roster count lets the old base's drivers off where it stands, since load drops a
  driver aboard a vehicle of another base.

## Driver days

- `DepartForDuty` sends a driver to `DriverDutyPlace`: the base when its vehicle stands there, else the stop it was
  left at for the night, else its relief stop while crewed, else the roster place, leaving earlier by the relief lead, and looks again when it sets out on a duty
  planned earlier. A late driver still goes (no late miss), and the employer lift never carries one.
- A duty whose vehicle has nothing to crew (`DriverVehicleGone`: sold, stopped or moved base, while the old rota still
  lists it) drops its pin, and the driver stays home, looking hourly until the duty ends, so a restarted vehicle gets it.
- `DriverStaysOn` keeps a driver at work: aboard until its duty ends, then on until relieved, its vehicle is put away in
  its base depot, or its owner stops it anywhere. A vehicle waiting in a depot not its base keeps its driver aboard,
  since nobody else is sent there. `CrewOfSeat` reads a duty's vehicle only while its crew is of the driver's
  base, since a vehicle index freed today can name another vehicle before the next roster day. Off the vehicle it waits
  where its vehicle meets it and walks after it when it moved.
- With vans, a driver rides one (Vans below). Without the crew van in the vehicle set (`PeepVansRun`), or refused by
  the planner, it walks within a walk, else rides a service, else walks all the way, timed on the walk `Walk` takes.
- Holiday cover: each hour, after the queued van trips, `CoverAwayDrivers` gives up the next duty, within 24 h, of each
  driver away (a stay, a tour or a family trip, not aboard), its first live vehicle duty, and pins to each, at its
  hours, vehicle and place, the standby of that roster day `MatchCovers` pairs it with. That matching runs augmenting
  paths. It takes the needs of drivers away first, then each empty slot of the next duty of a vehicle left at a stop with
  nobody aboard, less those its spare covers fill, then those of drivers out late, each earliest first. An earlier need
  keeps its standby over a
  later one. Each need tries its standbys in `CoverRank` order, one standby duty per need, and a standby covering several needs keeps the rest gap between them. The pass waits for a matched standby not yet free until 3 h before the duty
  (`COVER_WAIT_TICKS`). A need left unmatched, or still waiting then, takes a free standby whose driver no need was
  matched to (`CoverPeep`). A pinned cover out late for its duty, while that duty's driver is still away or out late,
  goes in last as a need. The pass swaps it for the standby the matching gives it, if one is free and not out late.
  Free means at home on `Work`, or out on an outing it comes home from (`CoverReady`), with no live plan but that day's
  standby duty (`CoverFree`). `CoverRank` puts standbys out late (`DriverOverruns`) last, then those at home before
  those out, then by distance from home to the duty's place.
  Out late means stranded, or out and not yet walking home, a rider home included, and too late for the duty
  (`PeepHomeTooLate`). The ledger lists a trip's riders oldest first, and the newest, as many as wait at stations, count
  as waiting, the rest as aboard (`PeepAboardHomeTicks`): one aboard is home by its whole ride plus the walk, if that is sooner. In the small
  hours, too late means the duty starts before 07:00 plus the time it needs home, as for one waiting at a station for
  the first ride of the morning. Otherwise it means still out an hour past that time. A driver out late for its own duty
  gives it up only to a standby that is not, else keeps it. A pinned cover's outing ends by the pin's home time too.
  `StandbyFits`: in reach, its standby duty not begun, no other cover that day, no live vehicle duty given up in its
  seat, which a pin would drop, and the rest gap kept from its other
  duties and the vehicle duty its seat last held. The standby's own standby duty is off that day (`DriverCoveredToday`),
  and a standby duty given up marks the day covered. A duty's empty slot gets no cover, but a cover left filling one
  stays. A driver back early from away or from its outing stays home, unless no cover holds its duty, and drops a duty
  given up that the rota no longer gives it (`DriverTakesBack`).
- `DropLostCovers` drops a cover pin whose standby went away or got stranded, or is out late while the driver that gave
  the duty up is home (`CoverOutrun`), whose duty the rota no
  longer lists, or, after a rota change, whose duty has more covers than drivers who gave it up or clashes with the
  cover's own duties. It wakes the driver whose duty it was, if that driver waits at home on `Work`. A cover on its way,
  a van booked for it included, keeps its pin.
- A driver goes away only when its leaving adds no duty, on the days it works, that no standby takes. The check runs
  the hourly pass's `MatchCovers` over each duty of a driver away, its own duties and the covers it holds included,
  and each duty given up by a driver now back home, so a holiday it books is one the pass covers.
  It matches twice, as if the driver went and as if it stayed,
  and counts the duties left over each time (`DriverMayGoAway`, `PeepAwayUntil`). A standby out late counts only for
  duties 24 h or more away. A driver books its summer holiday at a wake at home on its drawn day, before the tour
  departures close at 10:00 (`PlanDriverHoliday`). `NextRosterWake` adds a wake at 06:00 on the drawn day, for one no
  duty wakes before. A family trip is refused the same way. The crew wait line never names a driver away or one that
  gave its duty up.

## Vans

- A driver woken for a duty queues a `PeepDriverTrip` (`QueuePeepDriverTrip`): its base, the duty's place and the
  duty start less the relief lead as arrive-by. It wakes at `PeepVanPlanTick`, 3 h before the arrive-by on a 30 minute
  step, so the drivers of a time plan together. `PlanQueuedDriverTrips`, last in the peep tick, plans the queue in one
  call and sends each driver no van took its own way (`OnDriverVanRefused`). A late duty plans a van leaving the next
  tick.
- Long rounds: `PeepVanExtraLead` times a lone round out, from the van start by the driver's pick-up to the door, and
  adds the whole hours by which it, 30 minutes early and a 30 minute spare, overruns 3 h, at most 6 h
  (`DRIVER_PLAN_EXTRA_MOST_TICKS`). The van plan tick comes that much earlier, so drivers of one time and door with
  different extras get vans of their own. The roster wake (`RosterPlanAhead`) and the home time on an outing come
  earlier by it plus the relief lead (`DriverPlanExtra`). A driver roster takes a rota change from the first day
  opening past now plus 12 h. A handover, or a vehicle left at a stop with nobody aboard, sends the next duty's
  drivers that planned it for another place there (`ReplanNextDrivers`). One at home plans again, a van booked
  included, and so does one walking to its van stop, turned back home (`TurnVanWalkerBack`). One waiting at its van stop
  walks home to plan, one riding goes on to the new place from its stop, and one in a van or on foot goes on to the old
  place and walks on from there. One due this tick waits until the tick's due peeps have moved.
- Home: a driver whose duty ended and who is off its vehicle waits at the place for the next 10 minute home step
  (`PeepVanHomeTick`, `WaitForVanHome`) and asks for a round home then. One refused walks home, and so does one set
  down after its duty ended. A driver let go while booked leaves its van lists and goes back to its own day at its next
  wake, and one let go earlier in the tick its trip was queued is not planned. A driver whose home goes while it drives
  (`MoveOut`) keeps its job and seat until it gets off, then leaves the map.
- After a cut, riders walk on. A driver the van misses keeps its job (`SendOn`). One at home that cannot walk to the
  van's next stop goes its own way at once (`OnDriverVanRefused`): a walk, a ride, or at worst a straight walk timed by
  `FindDutyWay`, about 2 hours from 48 tiles. One set down with no walk (`SendVanPeepOn`) walks in a straight line on
  to its duty, or home on a round home, as `LeavePlace` sends a driver with no ride, since a strand would hold it off
  its duties for days. Nothing remembers the miss, so the next day's van tries that stop again.
- The van crew: each van out counts into its base's peak (`van_peaks`, rolled at midnight by `RollPeepVanPeaks`), and
  `PeepVanCrew` is the most vans out at once over today and yesterday. They join the team as extra roster drivers and
  are never late, since the van does not wait. The depot staff tooltip and `peeps_depots` show them. The van window's
  caption names its driver, the lowest-index driver of the base at home and off duty, a name only.

## Status line and checks

- `GetPeepCrewWait(v)` (peep.h) feeds every place that shows a vehicle short in its base depot: `state` (`Due`,
  `Unreachable`, `Unknown`), `driver`, `town`, `home`, what the driver does now (`doing`), why it is not at the vehicle
  (`delay`), the time that goes with that or 0 (`due`), `late` once its shift is under way, `van` and the pick-up.
- The bar reads "Waiting for driver, " and `PeepDriverDelayText`: "next shift 14:00", "van leaves HH:MM", "van due by
  HH:MM", "on foot, due HH:MM", "walking in, due HH:MM" after a cut, "boarding", or with no time known "late, still at
  home" (or out, away, stranded), "late, on the way" and "van running late". "Nobody free yet" stands for a vehicle with
  no driver to name (`Unknown`). It is orange when `PeepDriverDelayed`: the shift is under way, the van failed the driver
  or runs late. Red says "No driver can reach this depot", or "No driver can reach its base" for one parked at a stop.
  Its tooltip is the plain start/stop hint, or the loading reasons. A line vehicle or a freight vehicle waits stopped in
  the depot (`VehicleWaitsInDepot`), so the crew wait shows ahead of Stopped there.
- A shown time is never past. The van's is its planned arrival, which real rounds beat by 15 to 25 minutes (median), so
  it reads "by". Of several drivers due the soonest shows, and a shift sooner by the rota goes before one whose driver
  already holds a later duty, with the first of its drivers who is not aboard, away or without a home. A line vehicle on
  call whose crew is at work at the base shows no wait (`CrewWaitsOnCall`).
- `PeepVehicleShifts(v)` lists a vehicle's shifts for a day from the one under way: the rota's, those before a new
  rota's first day, duties held that neither lists, and drivers aboard past their end. A cover takes the row of the
  driver it replaces. Read only, for the Drivers window and `peeps_drivers veh`.
- The digest mixes each drivers' roster, the held days, the unreachable marks and every crew. `peeps_check` counts crews
  and drivers that disagree (`PeepDriversOff`), and `peeps_info` prints a `drivers:` line, with duties whose driver
  came 3 h or more late, drivers kept on 3 h or more, holidays, trips refused, duties away and covered.
- Save: `PEEP` ([peeps-save.md](peeps-save.md)). `peeps_drivers` inspects a vehicle's crew and makes drivers late or
  unreachable ([test-commands.md](test-commands.md)).

## Vehicle and depot windows

- `ShownPeepCrewWait(v)` (vehicle_gui.h) is the wait both windows show: none for a vehicle stopped by hand, where one
  that waits in the depot (`VehicleWaitsInDepot`) is not.
- While a vehicle waits, its window's view shows its driver (`FindDriverView`, checked each second): the van out for
  them, labelled "Van for <driver>" until pick-up and "Van with <driver>" after, else their house, labelled with what
  they do ("Carmen Martín Gutiérrez, at home"). It turns back to the vehicle once the driver is at work or boards, and
  at once when the van is deleted (`OnVehicleViewVanDeleted` from the vehicle's `PreDestructor`, since a command can
  delete it with no game tick before the next draw). Nothing is saved: a window opened after a load finds both again.
- A click on the label, or on bare ground in the view, centres the main view on the van or the house, and a double click
  follows the van. A click on the van itself opens the van's window, as on the map.
- The Drivers button under the details button opens `PeepDriversWindow` (`peep_driver_gui.cpp`), one row a shift: hours,
  driver, home town, what they do now. The arrow and white mark the shift under way, orange a driver that shift lacks,
  "Nobody yet" a shift without one, "Until relieved" a driver kept on. A click opens the driver's window, a Ctrl+click
  centres the main view on their home. Rebuilt each second.
- The start/stop bar's minimum width fits its longest crew-wait wording at 99:99, so no wait state cuts it or resizes
  the window. The viewport fills the width this adds.
- The details window's crew line under Profit (`GetPeepCrewView`, shown for a vehicle with a crew record): "Driver:
  <name> from <town>, until HH:MM", "Crew: <name> and N more, until HH:MM", "until relieved" past the duty's end. Short
  in its base depot it names the driver due and where it is ("in the van", "picked up at home", "picked up at <stop>"),
  or why not yet in the bar's wording, or "none, no driver can reach <base>". Short on the road it reads "short until
  the next stop". A crew of several leads with "1 of 2". Redrawn each second.
- The depot window marks each waiting vehicle with the map's walker beside its unit number, in the company colours
  while its driver is on time, orange when `PeepDriverDelayed`, red when none can reach the depot. Every row keeps
  room for the mark, so nothing moves when one starts waiting. Hovering the vehicle names the driver, their town and the
  bar's wording ("Paula Álvarez Marín from Villahormiga, van due by 16:17"), or that nobody can reach it.
- The staff line ends with "2 waiting, 3 vans out", blank while neither. The vans count all vans out from the depot's
  drivers' base (`PeepDepotVansOut`, `PeepVansOut`), home rounds and other vehicles' drivers included. A hangar has
  no staff line, since its staff come with its airport, so its waits take the right end of its fuel line
  ([peeps-fuel.md](peeps-fuel.md) Tanks).
