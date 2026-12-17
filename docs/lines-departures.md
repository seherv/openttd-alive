# Line departures and depot idling

Which vehicle takes which departure of a line, and where a vehicle with no departure waits. Code in
`jgrpp/src/peeps/peep_line.cpp`. The line object, orders and windows are in [lines-code.md](lines-code.md), the
plans, days and needs N in [lines-timetable.md](lines-timetable.md), the design in
[design/timetables-and-routes.md](design/timetables-and-routes.md). Read this before changing a claim, the idle state
or a depot send.

## Claims

- Each terminus order has a dispatch schedule. `ProjectSchedules` points it at today's departures, so JGR's timetable,
  dispatch window and departure boards show them. The schedule only displays: the claim decides who leaves.
- `UpdateVehicleTimetable` asks `LineClaimDeparture` at a terminus. It returns the held departure as the slot, with
  slot index -1, so no dispatch record is written. A vehicle off any line gets `nullopt` and the stock path.
- A departure is taken by one vehicle (`IsLineDepartureHeld`): held until it runs, then kept in `Line::taken`, so a
  run already made is never run again. An arrival claims from `LINE_LATE_TICKS` (30 min) back. Only a vehicle out of
  a depot or joining reaches a terminus on a hold. Late, it runs the latest departure already due that is still free
  (`LatestFreeDeparture`), or the next free one when that is nearer, so a hold from last night waits for the first in
  the morning. With neither it holds nothing. The runs it missed are skipped. One that leaves a terminus over 30 min
  early drops its hold. A hold blocks other vehicles until 30 min past its departure or its vehicle's arrival,
  whichever is later, so a stuck or lost one never keeps a run from another late one, and two late ones never claim
  the same run.
- A vehicle its owner stops or sends to a depot to halt or sell gives up its hold, so another takes the departure. A
  start that fails in the depot (a train without power) lets the departure go and tries the next.
- Joining holds the first departure the vehicle can reach by a Manhattan estimate and skips to that terminus. A vehicle
  already loading at that terminus waits there with its lateness set, since no arrival will claim for it.
- Every claim looks ahead to `LineClaimUntil`: two days, or to the end of the next day with a run from that end, up to
  the 7 days whose kind is known. So a vehicle of a line shut all weekend holds Monday's first run.
- Departures no vehicle takes are marked on the plan's runs ([lines-timetable.md](lines-timetable.md) Plans and days).
  `LineCoveredDepartures` leaves them out, so no worker plans a ride on one. A vehicle can still claim one, and the
  boards show them.
- Riders: `OnLineVehicleLoaded` (economy) counts boardings on the vehicle, and its next terminus adds them to the
  `taken` entry of the departure it left on (`CountRiders`), only for a run that left on a hold. `taken` keeps two days
  by age, and all of the line's yesterday. The window shows the last finished day of the tab's kind, from `kept_runs`.
- Empty run: a vehicle with nothing here within the hour and a departure at the other end nobody heading there covers,
  sooner than the next uncovered one here, skips to the other terminus as `EmptyRun` (`EmptyRunDeparture`). One that
  just ran empty never runs back empty, so two ends never trade it. `RunFleet`, behind needs N, makes the same move.

## Idling in a depot

- No departure within `LINE_IDLE_TICKS` (60 min), a depot in reach and a trip that fits: the vehicle goes `Pending`,
  and `PrepareUnload` stages its cargo with no next stop (`LineVehicleUnloadsAll`), so everyone aboard gets off as a
  transfer with their next hop and through riders wait at the stop for the next run. It takes nobody on and leaves
  early. `LineHoldForDepot` keeps it in the stop as `Sending` and `OnTick_Lines` sends it, since a send from inside
  the train controller can reverse a train mid-move. Something aboard that keeps it out (`AboardKeepsOut`: passengers,
  mail, or freight on a line not on call), or a send that finds no depot or no longer fits, keeps it on the line
  (`KeepOnLine`). It gets back the order's load and leave types and waits in the stop for its departure
  there, or with none goes on at once, as one with no depot does. An empty run to a departure at the
  other end takes the freight along. `OnLineVehicleEnterDepot` stops it in the depot, where an autoreplace leaves it
  stopped. The send marks the order `Specific`, so a train parks only in the depot its drive was planned to, never in
  one it turns in on the way, and clears a lost flag left from before (`SendToIdle`).
- Giving way (`GiveWay`, checked each minute): a road vehicle stuck behind one that waits at its end stop reports it
  (`OnLineVehicleHoldsUp`, only for company vehicles and lines with people). After `LINE_HELD_UP_TICKS` (2 min) the
  waiting one, with over 2 x `LINE_PUT_OFF_TICKS` left, puts its riders off (`PutOffRiders`) and goes to the depot for
  the same departure, with no rest there. When that trip no longer fits, the one behind takes the departure if it is of
  the same line and end and holds none (`NextTakesOver`), and the first holds the next it can be back for. Else it stays.
- One whose depot falls out of reach on the way (`PathfinderLost`) cancels the trip and goes to another depot whose
  trip still fits, else back to the line (`TickDepotVehicle`). The same depot never counts, since the search then
  finds a way the vehicle's own path does not and it would get lost again.
- The trip fits (`IdleIfFar`) when both drives, `LINE_DEPOT_MARGIN_TICKS` and a rest of `LINE_DEPOT_REST_TICKS` (30
  min) end before the held departure (`DepotTripFits`). Otherwise the vehicle waits in the stop. A vehicle holding
  nothing always goes. The send searches again and rechecks the fit, since stop and track occupancy can change the
  pick while it unloads.
- The drive is planned by `PlannedDepotDrive` from the line's measured drive from that terminus (`Line::depot_drives`,
  saved): the depot reached (its own tile, a ship's whichever end it entered, or an aircraft's airport, as
  `FindClosestDepot` names it, `DepotDriveTile`), the drive and the vehicle's top speed. It counts only for the depot
  the search finds now. A slower vehicle scales it up by speed, a faster one keeps it, and the plan is never under the
  straight-line estimate. `OnLineVehicleEnterDepot` measures it from `LineVehicle::idle_from`, the terminus the send
  started at, and `idle_since`, and averages it 3 to 1 as the legs are, so one drive behind a breakdown does not keep
  the line out of the depot. A drive to another depot or at another speed replaces it, since an average across speeds
  drifts. An order sync clears it with the legs. Before any measure the estimate counts `LINE_DEPOT_UNMEASURED_FACTOR`
  (3) times, so a first trip happens on a long gap. One memory per terminus, since the two ends can lie 13 and 47 min
  from the same depot.
- `TickDepotVehicle` starts the vehicle at its departure less `DepotLeadTicks`, the planned drive back and the margin
  (`DepotLeaveTick`). One waiting with no hold takes only a departure that far off (`TickDepotVehicle`,
  `SignUpVehicle`), since a nearer one would start it at once and late.
- A depot send outside the road vehicle controller replaces the leave order, so the controller never weighs a turn in
  the stop. `Vehicle::SendToDepot` calls `CheckRoadVehTurnAtStop` for a road vehicle leaving a stop, a player's own
  send included, so a bus whose depot lies behind it turns in the stop. That turn clears a pending Turn around
  (`reverse_ctr`), or the bus would turn twice.
- The depot search agrees with that turn: a road vehicle loading at or leaving a drive-through stop of its last
  station that can turn there (`MayTurnOnTile`) searches both ways (`YapfRoadVehicleFindNearestDepotTwoWay`), the way
  back costing the turn (`StopTurnCost`). So `IdleIfFar` finds a depot behind the bus, and the nearer of the two wins.
  A tram turns into the tile ahead, so it can turn only where that tile allows it (`TramMayTurnInto`).
