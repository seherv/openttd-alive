# Line plans, days and needs N

How a line's departures are made (plans, periods, typed times), the day they run on, the riders they are drawn from, the
fleet they need and the leg times behind all of it. Cases, joins and the rules of the generator and the drawing are in
the blueprint, [design/line-periods.md](design/line-periods.md). The line object, orders and windows are in
[lines-code.md](lines-code.md), claims and depot idling in [lines-departures.md](lines-departures.md). Read this before
changing a generated departure, a line day, `LineVehiclesNeeded` or a leg time.

## Files

In `jgrpp/src/peeps/`:

- `peep_line_plan.{h,cpp}`: `MakeDepartures` (periods, legs and fleet in, runs out), `RunFleet` (which runs a fleet
  takes), `DrawPeriods` (riders an hour in, periods and frequencies out). No game state, so `peeps_plan` tests it alone
  (`peep_line_plan_cases.cpp`).
- `peep_line_service.{h,cpp}`: the plans, what they are made for, the kind of each day, the running day and the turn to
  the next one.
- `peep_line_riders.cpp`: the count of riders by hour, the records by kind of day and the plans drawn from them.
- The commands, the leg times and `OnTick_Lines` stay in `peep_line.cpp`.

## Plans and days

- `Line::plans` holds a `LinePlan` for each of `LineDays` (Weekdays, Weekend, Festival). A freight line runs the first
  every day (`PlansRun`), with one frequency: its generator reads every hour as a peak.
- `every` is what a period should run at, `fitted` what it runs at with the vehicles the line has. Both use 0
  (`LINE_EVERY_VEHICLE`) for every vehicle, shown as "max". Frequencies nobody set that take more vehicles than the line
  has turn to 0 in `fitted`, the busiest first (`DayOfPlan`). One set by hand stays, and its runs without a vehicle are
  orange.
- `takes` is the vehicles one period's frequency takes by itself, `vehicles` what the whole day takes.
  `LineVehiclesNeeded` is the most any of `PlansRun` takes, so needs N can be over every count of the day on show.
- `LineTimetableMode` is only how scripts and old saves see a plan (`LinePlanMode`): Times when typed, Headway when all
  three frequencies are set by hand to one number, else Fleet.
- `TimetableOfDay` is the one way to a day's departures. `today` and `yesterday` are copies from when they began, a later
  day is the plan of its kind, and each ends where the next day begins (`LineRunsKept` cuts as many runs at both ends).
- An edit (`LinePlansChanged`) changes the plan, so it runs from the next day of its kind. Today starts again at once
  only on a line with no vehicles, on a day with no run, after a change of route, or when the clock jumps.
- `LinePlan::edited` is the sign of an edit not running yet (`LineEditWaits`). The day that begins on the plan clears it.
- `CheckLinePlans` runs every 256 ticks, staggered by line. It makes the plans again when `LineMadeFor` differs: longer
  legs, legs shorter by more than 2 minutes, other vehicles, or others in service. The legs and the fleet are saved, so a
  joining client makes nothing the server did not.
- Each run carries a `LineRunMark`. `MarkRuns` plays three like days with the vehicles in service, and what none of them
  takes in the middle one is `NoVehicle`. A festival run outside the hours of the other plans is `NoDrivers`, since
  festival hours hire nobody (`LinePeepHours`). `LineCoveredDepartures` gives workers only the taken ones. The claims and
  the boards see them all.

## Riders

- `OnLineRidersBoarded` (from `OnPeepCargoPickedUp`) counts people as they get on, in the hour they wanted to leave
  (`HourWanted`). Those who get on at an end stop wait in `LineVehicle::boarding` until the vehicle leaves
  (`CountLineBoarding`), since it can still put them off.
- `CountLineRun` adds a finished run's riders and its fullest load, which give the share of riders aboard at once.
- `TickLineRiders` closes yesterday 12 hours into the new day, or 5 hours before the next one: the record of its kind
  moves half way to the day (`AddDay`), its runs go to `kept_runs` for the window, and its plan is drawn again.
- `DrawPlan` leaves what is set by hand (`hours_by_hand`, `every_by_hand`) and changes nothing while the old periods are
  about as good (`DrawingPays`). `RedrawLinePlan` runs when the player gives an hour or a frequency back to the riders.
- `LineRiderGap` is the time between two runs averaged over the riders by the hour they come. The limit on ways round
  reads it through `FindLineHopHeadways`.

## Leg times

- `LineMadeFor::legs` is whole minutes from each end until the vehicle can leave the next one: `LineLegBudget` (below)
  plus the turn at the end. Before any run the leg goes by distance, at the fastest vehicle's speed, or at a usual one on
  a line with no vehicle (`LineLegGuess`).
- Track waits: a train standing still on a run outside a stop counts the tick in `LineVehicle::track_wait`
  (`CountTrackWait`), unless loading, on a timetabled wait, broken down, stopped or in a depot. At the far end the ride
  splits into run, averaged 3 to 1 per leg (`leg_ticks`), and wait, kept as the leg's last 3 (`wait_ticks`).
  `LineLegTicks`, the run plus the leg's middle wait, serves empty runs, the board and arrival estimates.
  `LineLegBudget` spaces the departures: a there-and-back line plans both legs with the second longest of all 6 waits,
  since a single-track meeting holds whichever train comes second and a shift of the far end's runs moves it to the
  other leg. The second longest leaves out one held run. Only trains count.
- Stop times: `OnLineVehicleAtStop` averages the run from the terminus to each stop on the way into
  `Line::stop_ticks`, 3 to 1 like the leg, waits left out. `LineRunCalls` scales them to the leg for the departure
  boards, arrival estimates and the shift planner. A stop no run has reached yet goes by its distance between the
  measured ones. By distance alone loop stops were 5 to 23 minutes off, and riders missed changes. An order edit clears
  them.
