# Service start without a wake-up visit

Current rules: [Industries](../systems/industries.md). This page records how they were decided.

Status: built and merged on jgrpp `peeps` 2026-11-12.

## Agreed (user, 2026-11-12)

- Direction A, orders announce the service. Only a started vehicle's orders announce a stop. A vehicle stopped in a
  depot announces nothing, so no stop collects cargo for a vehicle that is not running.
- Same-day commuters, as proposed under Same-day riders.
- The loading status takes direction 3: [docs/ui/loading-status.md](../ui/loading-status.md).

## The complaint (user, 2026-11-12)

- A vehicle at a stop shows the same "Loading / Unloading" whether cargo is going on or nothing is there to load.
- A coal, ore and steel train has to visit each industry to "wake it up". Set to full load at a running industry with
  workers, it loads nothing until about the third visit.
- Passenger demand takes a long time to show at a new stop, though the peeps around it already have their lives.

## What the code does today

The game learns that a service exists by watching vehicles, three times over.

- Industry to station: `order.selectgoods` (default on, hidden) makes `CanMoveGoodsToStation` (station_cmd.cpp) skip
  a station until a vehicle has tried loading that cargo there. The mark is `GoodsEntry::last_speed`, set in
  `LoadUnloadVehicle` (economy.cpp) by any wagon of that cargo stopping with loading allowed, full or not.
- Links: `LinkRefresher::Run` writes a vehicle's links along its orders only once it loads at a stop or leaves it, so a
  train from a far depot plans nothing until it reaches its first stop.
- Plan: a link graph job spawns every `recalc_interval` and joins `recalc_time` later. The user's cfg has 16 and 64,
  592 and 2368 ticks, about 20 and 79 peep minutes. A graph over 500 nodes takes a multiple.
- Peeps: they ride only where the plan has a route (`FindRide`). The commute pass sees every peep about every 2048 ticks
  and labels linked stations at pass start, so a new link counts after up to two passes, then waits for the next job.
  A commuter decides at shift start, so a route that arrives mid-morning carries commuters from the next morning.
- In all, a new bus line gets its first commuters the next peep morning at best. A peep day is 43200 ticks, about 19
  minutes at 1x.
- Crews: output is yesterday's turnout plus contractors, updated at peep midnight. Workers who cannot reach the job skip
  the day, and contractors arrive after 2 short days (`CONTRACTOR_DELAY_DAYS`).

"The third visit" meant a very long time, not a count (user, 2026-11-12). After the one wake-up visit, output reaches
the stop in lumps every 10.8 peep hours, cut by the rating, so a full load takes days:
[freight-flow-pace.md](freight-flow-pace.md).

## Loading status

`STR_VEHICLE_STATUS_LOADING_UNLOADING` covers every state at a stop, though the game can tell them apart. The states
and how each shows: [docs/ui/loading-status.md](../ui/loading-status.md).

## Same-day riders

- Outings, errands and family visits pick their ride when they set off (`GoOut`), so those leaving after the plan is in
  already use a new stop that day.
- The morning commute decides once (`Depart`). A peep with no ride records the miss, loses happiness, counts a skipped
  day and waits for the next morning.
- Agreed: a commuter whose miss was no route or no way back retries hourly until 13:00. A peep with no stop at home or
  work never retries. What it touches:
  - a late start works a full shift (`DayShiftTicks`), so a noon start gets home about 21:00 and loses its evening out,
  - the morning miss and its happiness loss stay, and a late ride clears `skipped_days`,
  - `CountShift` counts a late shift in full toward the next day's output,
  - the retry wake needs a marker, or `Depart` plans the morning twice and the stats count the day twice,
  - kids keep the rule that one who found no way to school stays home (`NextDeparture`).
- The plan arrives about 2 to 3 peep hours after a service starts (a pass sweep, the job wait, the job), so with a 13:00
  cutoff a line set up by about 10:30 carries commuters that day.

## Directions for the wake-up cluster

- A, orders announce the service (my pick). A stop counts as served once a running vehicle has an order to load there
  with room for that cargo, refit orders included. The industry sends output from its next run, the links exist at
  once, the commute pass relabels the graph when its links change, and the graph's job spawns at the next interval. On
  the map a new mine stop fills before the first train arrives, and that train leaves full at once. A line's riders
  show at their next trip after the job, about 1.5 peep hours. Breaks: a vehicle that never arrives still pulls cargo
  to its stop, which loses rating and old cargo like any neglected stop.
- B, the station announces itself. Turn `selectgoods` off, so every station covering an industry gets its output from
  the day it is built. One default, but a passenger rail station near a mine splits the coal by rating and lets its
  share rot, and passengers keep every lag.
- Both keep the next-morning start for commuters, since people change their routine from the next day.

## Built (jgrpp `announce`, 2026-11-12)

- Direction A with its four parts: stops marked on start and order edits (`AnnounceService`), links written at once,
  the commute pass relabelling mid-pass on a new link, and a graph with a new link moved to the front of the schedule.
- Measured on `ai4sets.sav` at day length 76 with recalc 16/64, one coal plane between a fresh mine and power station.
  Times are landscape ticks (76 game ticks each), so a production run comes every 256.
  - Plane sent to the far stop first: with the announcement the first lump reached the mine stop 24 ticks after the
    start and the plane loaded on its first call. Without, three calls found nothing, the first lump arrived 190 ticks
    after the first call, and it loaded on the fourth.
  - Plane held in its hangar for about 4 peep days after starting: cargo kept arriving, rating 175 rose to 181 in the
    first peep hours, then fell to 165 (wait clock 11 of 255), nothing truncated, and 1867 t waited for the first call.
  - Passenger plane line: links on the start tick, a mid-pass relabel on the same tick, the graph's job spawned 6
    ticks later ahead of 17 queued graphs, first riders 112 ticks after the start.
- The wait for a first lump of up to one production run (10.8 peep hours) is the production clock, left to its own
  build.
- Same-day riders: a commuter whose `Depart` found no route or no way back sleeps an hour as purpose `Retry` (saved in
  the purpose byte from v63) and runs `RetryCommute`, which finds both rides again, until 13:00. The morning's town
  trip count waits for the outcome, so the day counts once. A peep with no stop, a kid or a night shift never retries.
- Measured on `ai4sets.sav` with `peeps_at`, two plane lines between Pinnbridge and Hetbridge whose crossing ends close
  at 02:00 on day 3, and two lines reopening the way:
  - at 08:00, of 7 day workers: 2 retrying at 08:00 and 5 by 09:05, 2 at work by 13:05, the other 5 home as skipped
    once each,
  - at 14:00: 4 retrying until 12:00, all 7 home as skipped at 13:05, nobody riding late, and 3 at work the next day,
  - with every Pinnbridge airport gone: the 4 who left before the line opened skipped and never retried, while the 3
    leaving after it found a stop, retried, and 2 rode late.
  Kids retrying stayed 0 in all three, and `peeps_check` passed.
