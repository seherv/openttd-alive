# Passenger waits on "as often as possible" lines

Open again since 2026-12-17, nothing is being built. It began (user, 2026-12-16) when two new buses sat in the depot
while about 200 people waited at an airport stop.

## What happened

- The line had 2 buses and a lap of 4 h 25 min, so its timetable had one bus each way every 4.5 hours.
- Two buses joined later that day. The timetable for 4 buses (every 2 h 15 min) starts the next morning, since a
  timetable change waits for the next day ([timetables-and-routes.md](timetables-and-routes.md)).
- `SignUpVehicle` gives a joining bus the first free departure of today's timetable. Those were the 19:30 and 19:45, which
  the old buses would have made. The old buses went to the depot until 06:00, so the day gained no run.
- The line window had offered Buy for the people left behind, and buying changed nothing that day.
- Played on, 4 buses brought the town from about 820 people waiting to 80 to 260 by the second day.
- On call ([freight-departures-on-call.md](freight-departures-on-call.md)) is freight only and played no part.
- 117 of the 181 at the stop waited for the plane, which stood nearly 4 hours for its crew. That is a driver matter.

## Extra runs (agreed, user, 2026-12-16)

The user wants new buses to fill the gaps of their first day with no planned run dropped, and as the default on "as
often as possible" lines an idle bus goes out when people wait. Both are one rule, shaped below. The parts marked
(default) are my picks.

- An idle passenger vehicle goes out as an extra run when all of these hold:
  - Someone at a stop on its way waits for that stop's next call (default). How long they have waited does not matter,
    since the spacing already keeps runs apart.
  - The last run on its way left as long ago as the spacing the whole fleet gives, so it never runs right behind
    another (default).
  - It is inside the line's hours. No extras at night (user, 2026-12-16).
  - Every planned run that had a vehicle still has one, leaving no more than 5 minutes later than it would have.
- Idle means it is in its depot, or at its end stop with its next planned run over an hour off.
- People waiting at the far end count too, when the vehicle could come straight back with them as the next extra.
- A vehicle that holds a later planned run trades it for an extra when another can make that run, so a bus bought at
  noon adds runs rather than takes them.
- Example, one way with a lap of 4 h 25 min, planned 10:30, 15:00 and 19:30, a second bus bought at noon: extras leave
  at 12:45, 17:15 and 21:45. Those are the next day's times.
- Every kind of vehicle (default). Headway and Times lines send no extras, since their player chose the times.
- The line window lists an extra run among the departures with its riders, marked as extra (look not drawn yet).
- A vehicle has a driver for all of its line's hours ([../peeps-drivers.md](../peeps-drivers.md)), so an extra inside
  them costs fuel and wear only.

Whether lines should open earlier for the first shift is its own question: [shift-rides.md](shift-rides.md).

## Open: a timetable by riders, as real operators make it (2026-12-17)

The user asked for a step back: what do real buses do, do they not run more often around busy hours? They do:

- The timetable differs by time of day. Each period's frequency comes from the riders at the line's busiest point, with
  a least frequency kept in quiet hours (TCRP Report 165 chapter 3, MIT 1.258 lecture 12).
- Buses for a factory are timed to its shift starts and ends.
- Buses that stand idle at noon are normal, since the fleet is bought for the rush. The control room doesn't send one
  each time a stop fills. A spare goes out for a crowd they expect or a full bus, as a planned extra run.

"As often as possible" spaces its runs evenly all day, whatever the riders do. On the San Juan save, day 3 to 9:

- San Juan to Túnido-Mota (2 buses of 40, every 75 minutes): the 06:15 leaves with about 5 people while 20 to 59 stay
  behind around 07:30 to 08:45. The other way, 0 to 3 ride before 10:00, then three full buses in a row.
- San Juan loop (1 bus each way, a round of 2 h 40): for the 06:00, 14:00 and 22:00 starts at Mercado the last bus
  that gets in on time leaves over 4 hours before. Three rounds are exactly 8 hours, so runs an hour earlier serve all
  three, which is the fix the line window's Set hours finds.

Ways to go:

1. My pick, the game draws tomorrow's timetable from the riders. Same buses and about as many runs, moved to when people
   travel and to shift starts, with a longest gap in quiet hours. A bus that joins today gets new runs in the rest of
   today by the same rule, with no planned run moved. This takes in the gap filling below.
2. The player sets busy hours on a line, with a spacing inside and outside them.
3. Even runs stay, and a new bus only fills today's gaps (below).

To settle in the blueprint of 1: riders counted by the hour they reach the stop, since riders per run follow the old
timetable. How much better a new table must be before it replaces the old one, since workers plan on it. The longest
gap, as rounds of 2 to 5 hours leave a long hole behind a bunched rush.

The user picked 1 with a manual override, as hours painted peak, off-peak, low traffic and night:
[timetable-periods.md](timetable-periods.md).

## Fill the gaps in today's timetable instead (2026-12-16)

The blueprint below failed its second critique, with 8 of the first round's 12 findings still standing. Extras from a
depot never settle on a time, a bus without a driver blocks the others, and a bus waiting in its stop hides the people
it should go for. All three come from deciding each extra alone, every few seconds, by a forecast of which vehicle
makes which planned run. So it goes back to the user with a simpler way, which is my pick:

- When a vehicle joins a Fleet line that carries passengers, the rest of today's timetable gets more runs. In each gap
  between planned runs go as many as the whole fleet's spacing allows, spread evenly, then on to closing. No planned run
  moves or goes. Vehicles parked for a later run sign up again (`SignUpVehicle`) and take the first free one.
- Claims, drivers, hours, the window, saves and workers' trip plans read today's timetable already, so nothing else
  learns a new kind of run, and a worker can plan on an added one.
- The example above comes out the same: 12:45, 17:15 and 21:45.
- It runs whether or not people wait, as the next day's timetable does. That is the change from what was agreed.
- A bus that breaks down mid-day still leaves its planned run to the next free one, as now.

## Blueprint

### Cases

Axes: the line's shape, where the idle vehicle stands, why it is idle, the hour, who waits, its crew.

| # | Case | What happens |
|---|---|---|
| 1 | Loop one way, 1 bus at 10:30, 15:00, 19:30, a second bought at noon | Extras 12:45, 17:15, 21:45, all three planned runs still made |
| 2 | Loop both ways, 2 buses a way, 2 bought at 14:00 (the user's airport line) | Each way gets its own extras, spaced for 2 buses a way |
| 3 | There and back, a bus added at noon | Extras from the end it stands at, then a planned run or an extra back |
| 4 | There and back, people wait only at the far end | It goes, since it can come back as an extra there |
| 5 | Idle bus in its depot, its planned run hours off | It starts now, the extra's time is its drive to the stop |
| 6 | Bus at its end stop, next planned run over an hour off | It holds the extra in the stop and never drives to the depot first |
| 7 | Bus waiting in the stop because the depot trip does not fit | Same as 6 |
| 8 | Two idle buses, one planned at 15:00, one at 19:30 | The 19:30 one goes, so the 15:00 is never left without a bus |
| 9 | Two idle buses, no planned run near | One goes, the other a spacing later |
| 10 | The first idle bus cannot start (no crew, stopped, broken order) | The next one is asked in the same pass |
| 11 | One bus only, next planned run before it could be back | No extra |
| 12 | A planned run that has a bus is due within half the spacing | No extra, the planned run takes them |
| 13 | A planned run no bus can make is due within half the spacing | The extra goes |
| 14 | Full fleet on its own timetable, all on time | No extra, since the gaps are already the fleet's spacing |
| 15 | A bus broke down and its planned run never left | An idle one goes once the gap reaches the spacing |
| 16 | A bus of unknown position (lost, sent elsewhere by its owner, stopped) | It covers no planned run, so the rest are kept for the others |
| 17 | Bus about to run empty to the other end for a planned run there | An extra with riders to that end goes instead when it is due and gets there in time |
| 18 | Last hour of the line's window | An extra leaves up to the closing minute, as a planned run does |
| 19 | After closing, people waiting | No extra |
| 20 | Nobody waits, or only for the other way of a loop | No extra |
| 21 | An extra's bus is held in the stop past its time (a queue, long loading) | It keeps the extra and leaves once loaded |
| 22 | As 21, and a planned run leaves within half a spacing by then | The extra is dropped and decided again from now |
| 23 | Two lines share stops and both have idle buses | Each follows its own spacing, as their planned runs do |
| 24 | Timetable edited while an extra is held | The extra still runs, it is in no timetable |
| 25 | The owner stops the bus, or sells it, while it holds an extra | The extra goes, as a held run does |
| 26 | Save and load with an extra held, under way and already run | Same runs after the load |
| 27 | A day with extras in the window's day view | Each shows once with its riders, and yesterday's stay a day |
| 28 | The next shift's driver waits at the depot while the bus goes out as an extra | The relief plan is made again, as for a planned run |

Left out: Headway and Times lines (their player chose the times), freight and mail lines (freight runs on call or by
its timetable), a line with under 2 stops, a vehicle that carries no passengers.

### Parts

- **Departure** (`LineDeparture`): gains `extra`. A held, running or past run says by itself whether it was extra.
- **Spacing** (`LineFleetIntervals`, split out of `LineGeneratedDepartures`): the interval between runs of each end for
  the fleet as it is now. The generator lays its departures by it.
- **Cover** (`LineCover`, shared with `RunTimetable`): plays vehicles against planned departures. In: each vehicle's end,
  when it is free there and what it holds, and the departures from now to tomorrow's opening plus a full lap. Out: which
  vehicle makes each and when it leaves. A vehicle that holds a run makes that run next, the others follow the claim and
  the empty run rules, up to 30 minutes late. A vehicle stopped by its owner, lost or off its orders is left out.
- **Extra plan** (new file `peep_line_extra.cpp`): `PlanExtras(line, now, arriving)`, the only place that decides. For
  each way it takes the time of the last run, asks for the spacing and the waits, and offers the run to the idle vehicles
  in turn until one takes it.
  - Turn: in the depot or the stop, the one with no hold first, then the latest hold, then the lowest id.
  - Time: now plus what it needs (the drive from the depot, or the turnaround in the stop), not before the last run plus
    the spacing, rounded up to 5 minutes. The last run is the latest of the real leaving times in `taken` and the extras
    held on that way.
  - From a depot the extra is given only when it is time to leave, so none is ever held in a depot. In the stop it may be
    held up to 60 minutes ahead, like a planned run.
  - None when a planned run that the cover says will be made leaves within half the spacing, before or after.
  - Cover without the extra and with it: every run made without it must be made with it, at most 5 minutes later.
- **Depot start** (split out of `TickDepotVehicle`): starts a vehicle in its depot and says whether it did. A planned run
  and an extra both go through it, so crew, orders and the depot's own checks are the same.
- **Waits**: `CargoAvailableViaCount` at each call of the run for its next call, as `LeftBehind` counts them.
- **Window**: shows extras from what was run or is held, and the vehicle's status says it is on an extra run.

Callers of the plan: the line pass (`OnTick_Lines`, every 64 ticks a line), and `LineClaimDeparture` right after an
arriving vehicle claimed and before it runs empty or drives to the depot. The plan counts the arriving one as standing
at its end.

### Joins

| Where they meet | Owner | Why both agree |
|---|---|---|
| Extra and planned run at the same minute | `LineDeparture::operator==` | `extra` is part of the value, so one never blocks the other |
| Extra's spacing and tomorrow's timetable | `LineFleetIntervals` | The generator lays tomorrow's runs by the same interval |
| Line pass and arrival | `PlanExtras` | One function over the whole line, whoever calls it. The turn never depends on the caller |
| Extra and the planned hold it lets go | Cover | The let-go run counts as made only when the cover gives it to another vehicle |
| Cover and needs N | `LineCover` | One helper, started from an empty fleet or from where the vehicles are |
| Cover and the real claims | `LineClaimDeparture`'s order | The cover follows it. A run the cover gets wrong is at worst late, and the log line shows it (checked in rows 1 to 4) |
| Rider's way and the run's way | Next call of `LineRunCalls` | On a loop both ways the next stop tells the ways apart, any later stop would not |
| Window list and what runs | `held`, `taken` | The list reads extras only from these, never works them out |
| Timetable edit and a held extra | `DropStaleHolds` | It skips extras, the only holds not in a timetable |
| Extra and the late marks | `RecordTaken` | An extra gets no late cause, since it promised no time |

### Data

| Part | States it must tell apart | What carries them |
|---|---|---|
| Departure | planned or extra, 2 | `extra`, 2 |
| A row in the window | to come, left, left late, stayed in, each planned, and to come or left for an extra, 6 | `held`, `taken`, `extra`, `stayed_in`, `cause`, enough |
| Idle vehicle | in depot, waiting in the stop, arriving, not idle, 4 | `LineIdle::InDepot`, loading at its end with a hold over 60 min off, the `arriving` argument |
| Vehicle in the cover | its end, when it is free there, the run it holds, or left out | `HeadingTerminus`, `LineArrivalEstimate`, `held`, no estimate means left out |
| Crew | aboard, due at a time, none | `GetPeepCrewWait`, read only |
| Waits | per stop and next stop | packets by next stop |

Saved: `extra` per departure, `XSLFI_PEEPS` 9. An older save reads it as planned.

Station boards show planned runs and leave extras out, and a worker's trip plan reads planned runs only.

### Invariants

| What holds | Check |
|---|---|
| No planned run is lost to an extra | Rows 1 to 4 and 8 run with extras on and off, planned runs made compared from the log lines |
| No extra outside the hours, on another mode or on call | The same script, over the log lines |
| On one way an extra leaves at least a spacing after the last run | The same script |
| One vehicle holds an extra, none of them in a depot, none on a line on call | `peeps_check` |
| Waits drop | San Juan save, two buses bought at 14:00, people waiting at 20:00 with extras on and off |
| Server and client agree | `regress.sh`, with `extra` in the tick digest |
| It costs no time a player sees | `regress.sh` bench, and the pass timed on the San Juan save |

The rules over a day are checked from log lines, since the state keeps only the last runs and not the spacing that held
when each one left.

### Skeleton

1. `extra` on the departure with its save, digest, `DropStaleHolds` and `RecordTaken`, the spacing and cover helpers,
   the plan and both callers, `peeps_line extras [on|off]` as a test switch, a log line per decision and the
   `peeps_check` rules. Run every row above from a script before anything else.
2. The window: the row, its mark and the status. One screenshot to the user.
3. Docs, standing tests, review.

### Answers to the critic's first round

Rows 4, 8, 10, 13, 16, 17, 21, 22, 27 and 28 came from it. Patience, a push past nearby planned runs and a rule for
joining vehicles went, each replaced by the spacing, a later pass and the cover.
