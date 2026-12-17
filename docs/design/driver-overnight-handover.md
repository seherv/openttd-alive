# Driver overnight handover

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Read before changing where a driver's shift ends away from its base, or how a line vehicle waits the night at a stop.

## Agreed (user, 2026-11-17)

Drivers stayed aboard all night far from base, since only the base depot let one off: "picking up drivers like a
normal real world job". A vehicle left waiting outside its service window ends its driver's shift where it stands. The
driver walks home, or a van's home round collects them. The vehicle stands empty overnight, and the morning driver
walks or rides a van to it, as to a relief stop. The code for the relief stop and the home round moves them, with no
second way.

## Built (2026-11-17)

Hashes 0e1e1f5c9a 68b7882d66 8d762d9048 7372ccfe47 bfaf7125c7 on `peeps`, save version 93. The code is in [peeps-drivers.md](../peeps-drivers.md) Crews on vehicles.

- Riders: a line vehicle that waits at its terminus more than an hour for a departure after its window shuts lets its
  riders off on arrival, as a bus at the end of its last run, and boards nobody until an hour before the departure.
  Before, lines 0 and 2 waited the night loaded, with 6 to 12 riders aboard, since their depot trip did not fit.
- Handover: the driver past its duty on such a vehicle goes home from the stop when drivers for the whole next crew
  are set to come (their own, not away, or standbys covering them) and the stop is the relief stop, within the
  drivers' 48 tiles of the base, or near a road vans reach. The vehicle shows the usual "waiting for driver" line, and
  leaves late on the departure it holds when its driver comes late. Vehicles running in their window keep their
  driver.

## Measured on the standing save

Peep days 2 to 4, baseline (`peeps` at afb3e55175) against the build before the council rebase, run one after the
other 7 times. The machine ran at a load average near 100, so tick times swing up to 2.5 times between runs of one
binary. Code the change does not touch (the power pass) slowed by the same ratio, so the gaps are noise.

| Measure | Baseline | Build |
|---|---|---|
| Vehicles out of base with a driver aboard at 02:00 / 04:00 | 15 / 11 | 7 / 3 |
| Riders aboard a vehicle at a stop at 02:00 | 6 to 12 | 0 |
| Morning duties 3 h or more late | 0 | 0 |
| Drivers kept on 3 h or more past their duty | 73 | 49 |
| Crewed vehicles waiting for a driver, 05:00 to 09:00 | 17.8% | 20.3% |
| Vans out at the busiest hour | 36, 37 | 36, 37 |
| Peep cost at day ends, us a tick | 33.9 to 24.2 | 33.4 to 24.5 |

- 24 handovers in 3 nights, 18 morning drivers on time and 6 late. The late ones are vehicles 147 and 149 at stop 206,
  their relief stop, 79 to 161 minutes, as late as the baseline's reliefs there, since their van comes then.
- The vehicles still out at 04:00 drive late runs or head for a depot outside their window.
- The build rebased on the council and fuel commits, with the whole-crew check, counts the same in every row.

## Defaults (agreed by the user, 2026-11-19)

- A vehicle waits the night when its held departure is over an hour off and its window shuts before then, even while
  the window is still open. Its doors open again an hour before the departure, when a vehicle idling in a depot sets off,
  once its driver is aboard.
- The handover runs at the driver's duty-end check, every 10 minutes, and only if the whole next crew is set to come.
- When the next driver can no longer come and no cover is free, the vehicle waits at the stop for the duty after,
  since nobody aboard drives it on. A short crew with a driver aboard sets off and runs its line until its base
  depot holds it. Sending that driver to the relief stop instead made one morning duty 209 minutes late in a test.
- Freight aboard a vehicle waiting the night is unloaded at the terminus, as on an empty run to a depot.
- The counts of drivers home from a stop on foot and by van include reliefs at relief stops.

## Fixes (2026-11-17)

Hashes 3a3cb980b5 06728266d2 8ea817ec11 fd039ec7e4 on `peeps`, no save change.

- Riders: a vehicle whose night wait begins after its arrival, when an edit or a loaded save moves its held departure,
  lets its riders off as the arrival does, at its next load round.
- Doors: an order edit sets the doors of the line's vehicles at once, shut for one waiting the night or about to idle,
  where `CmdModifyOrder` opened them until the line's next minute.
- Far stops: vans must find a road joining the stop and the base both ways, searched from the stop first, so a stop on
  an island fails at once. From base 201,687 on the standing save, 6 places up to about 600 tiles of road away took
  9 us to 6.5 ms. One 1100 tiles away fails at the search's bound in 9.7 ms, as a van's leg there would. The
  16 handover checks in a 2-month run took 65 to 513 us each, all joined.
- Nobody aboard: a vehicle with no driver never runs. It waits at the stop it reached for the next duty's driver, its
  doors shut from its arrival and its riders off, and its window reads "No driver can reach its base" in red when its
  base hires nobody. Vehicle 145 (line 40) ran with nobody aboard since its base hires nobody and only its base depot,
  which it never visits, held it. It now waits at stop 204 for the whole run.
- Late driver: doors shut while nobody was aboard open for one more load round once a driver boards, as do those of
  one left for the night whose driver comes after its departure. A morning driver made 150 minutes late boarded
  vehicle 0 at 06:39, and it left a minute later and carried 13 riders by 07:00, instead of leaving with none.

| Measure, standing save | Before | After |
|---|---|---|
| Riders aboard vehicles at stops, first night 00:00 to 04:00 | 4 to 12 | 0 |
| Riders aboard vehicles at stops at 02:00, days 2 to 4 | 0 | 0 |
| Vehicles out of base with a driver aboard at 02:00 / 04:00 | 7.0 / 3.0 | 7.7 / 2.3 |
| Crewed vehicles waiting for a driver, 05:00 to 09:00 | 20.3% | 21.9% |
| Handovers, morning drivers on time / late | 24, 18 / 6 | 24, 16 / 8 |
| Morning duties 3 h or more late | 0 | 2 |
| Vehicles parked with nobody aboard in 2 months | 0 | 55 |
| Doors opened for a driver boarding in 2 months | 0 | 40 |

- 53 of the 55 parks are vehicles the save left out with nobody aboard, crewed at their stops the first morning.
  The other two lost their driver to a job change on the way and took their next duty on time.
- The 2 late duties are vehicles 15 and 11 (line 2) at stop 59, 77 tiles from their base, 291 to 305 minutes late.
  The extra load rounds shift the run's timing, so the earlier runs had no such morning. On day 2, driver 48710 was
  away, and the standby picked at 02:00 to cover was out on an outing, waiting at a station near 335,936 for a ride
  home that came at 07:30. It booked its van at 08:10.

## Fixes (2026-11-19)

Hashes 5afebddd88 623c518fde on `peeps`, no save change. Peep days 2 to 4 on the standing save, before (`peeps` at d9cea653a5) and after.

- Long van rounds: a van round runs from the base to the driver's home and on to its vehicle, timed to arrive 30
  minutes early with 30 minutes spare. When it takes more than 3 h, the driver wakes, books its van and comes home
  from an outing earlier by the whole hours past 3 h, at most 6 (peeps-drivers.md Vans). Base 1013,60's drivers live
  21 to 27 tiles north, 124 to 134 tiles of road away, and their round took 5.6 to 5.9 h. The wake and home time also
  come earlier by the relief lead: before, a relief driver's van plan tick could fall before it woke. A driver roster
  takes a rota change from 12 h ahead, not 4.
- Handover replan: a handover, or a vehicle left at a stop with nobody aboard, makes the next duty's drivers at home
  plan again for its stop, since one planned hours ahead can hold a van booked to the relief stop.
- Covers out late: a driver out on an outing, not yet walking home, is out late for a duty when stranded. In the small
  hours it is out late when the duty starts before 07:00 plus the time it needs home, since it can wait for the first
  ride of the morning. Otherwise it is out late an hour past that home time. A standby out late is picked to cover only
  when no other can, and loses the pin once the driver that gave the duty up waits at home, or once another can while
  that driver is still away or out late. A pinned cover's outing ends by the pin's home time. A driver asking to go away
  is refused when only such a standby can take its duties in the next 24 h, and the overnight handover keeps the driver
  aboard when the next driver is out late. A driver out late for its own duty gives it up only to a standby that is not,
  else keeps it.
- Cost: the van round search runs only when the bounds of the extra lead leave an answer open, and stops at the
  longest leg a lead can count.
- Night sync: the night sync, a server and a joining client from a save at 02:05 of day 2 with vehicles parked, 3 months
  at day length 20, ran 76 minutes to the end on `peeps` before the change, with server and client matching. It is
  slow, not hung: the run stopped at over an hour had logged its months and was closing.

Paired runs of the 2-month play test with reload, both under the same load from other builds:

| Measure, standing save | Before | After |
|---|---|---|
| Vehicles 147, 149, 158 (line 41) at stop 206, morning drivers late | 76 to 165 min | 0 to 19 min |
| Drivers boarding a vehicle left at a stop, on time / late | 18 / 2 | 20 / 0 |
| Crewed vehicles waiting for a driver, 05:00 to 09:00 | 22.0% | 16.2% |
| Vehicles out of base with a driver aboard at 02:00 / 04:00 | 7.3 / 2.3 | 7.7 / 4.0 |
| Drivers kept on 3 h or more past their duty | 52 | 50 |
| Covers sent | 66 | 81 |
| Vans out at the busiest hour | 36, 38 | 37, 35 |
| Peep cost at day ends, us a tick | 38.9 to 27.9 | 39.4 to 28.7 |

- Rebased on `peeps` at 8074de6fee, with its faster vehicles and vans, line 41's morning drivers board 0 to 11 minutes
  late and 13.2% of crewed vehicles wait for a driver from 05:00 to 09:00.
- From a save at 01:05 on the day 48710 went away, the standby out on an outing covered its 05:30 duty on vehicle 15
  (line 2) 304 minutes late. Now 48710 stays and boards at stop 59 at 05:16.
- The extra vehicles out at 04:00 hold morning drivers who came early: 119 at stop 192, and 147 or 158 at stop 206
  from 03:43 for a 06:00 duty. A driver to a vehicle left at its relief stop still sets off by the relief lead.
- The log lines for drivers in at their base 3 h or more after their duty's start went from 7 to 13. The 6 more are
  relieved drivers walking back to their base before their duty's end, which the count takes for a late start: 5 of
  line 41, which now drives on time, and a cover of vehicle 77.
- Agreed (user, 2026-11-19): the extra lead counts whole hours past 3 h, at most 6, timed for a lone round, per driver, so
  drivers of one time and door with different extras ride separate vans. A standby out late ranks last rather than
  never covering. A van leg
  past the longest a lead counts is timed at that longest, and a home cut off from the base by its Manhattan distance,
  as the van round times it. Every driver roster takes rota changes 12 h ahead. Hiring still picks drivers within 48
  tiles of the base, since the earlier plan covers a far home.

## Fixes (2026-11-19, aboard drivers and stranded vehicles)

Hashes 6a95dde3ec 8a8536ba92 211b0cda37 on `peeps`, no save change. Paired runs of the 2-month play test with reload
on the standing save, before (`peeps` at 40d1760ce0) and after.

- Riders aboard: the ledger lists a trip's riders oldest first. The newest, as many as wait at stations, count as
  waiting, and the rest as aboard (`PeepAboardHomeTicks`). One aboard is home by its whole ride plus the
  walk if that is sooner than the out-late rule's time, so only one truly late counts. `peeps_drivers out` lists the
  drivers out. Of 1018 drivers out in hourly samples, 35 rode aboard and 2 of those read late.
- Walkers on their way: `ReplanNextDrivers` sends every next driver that planned another place to the new one. At home
  or walking to its van stop, it plans again from home (`TurnVanWalkerBack`). Waiting at its van stop, it walks home to
  plan. Riding, it goes on from its stop to the new place. In a van or on foot, it goes to the old place and walks on.
  One due in the same tick replans once the tick's due peeps have moved. 145 replans in 2 months.
- Drivers leaving a vehicle mid-run: the midnight fit (`FitDrivers`), a home removed or a resident displaced
  (`MoveOut`), a base change and a base closing take a driver off. A job switch, a skipped day and an unreachable
  driver let go all happen at home.
  The midnight fit now keeps a driver aboard until a later midnight finds it off. One whose home goes keeps its job
  and seat until it gets off, then leaves the map. A base change sends its first duties and a closing base drops its
  crews. The last three leave a roster slot empty: each hour, the empty slots of the next duty of a
  vehicle left at a stop with nobody aboard take covers through `MatchCovers`, after the needs of drivers away.
- A vehicle only a hire could crew: one with nobody aboard whose base is short after hiring (`driver_unreachable`),
  with nobody coming for its next duty and no standby of that day seated, drives on empty, doors shut, until its base
  depot holds it (`DrivesOnEmpty`). One already parked drives on at its next minute check. A driver whose home went
  no longer counts as coming.

| Measure, standing save | Before | After |
|---|---|---|
| Covers sent: owner away / out late / riding late | 69 / 9 / 2 | 71 / 18 / 3 |
| Vehicles parked with nobody aboard, unparked by a rider read late | 53, 0 | 51, 0 |
| Vehicle-hours at a stop with nobody aboard and a base that hires nobody | 152 | 0 |
| Crewed vehicles waiting for a driver, 05:00 to 09:00 | 13.3% | 13.5% |
| Drivers kept on 3 h or more past their duty | 14 | 13 |
| Handovers | 19 | 19 |
| Peep cost at day ends, us a tick, paired runs | 89.7 to 47.8 | 84.4 to 45.1 |

- The 152 vehicle-hours are vehicles 141 and 145 at stops 202 and 204, empty for the whole run. Both drive on now.
- From the night save at 02:05 on day 2, with the next drivers of vehicles 105 and 119 cut: driver 206612, let go at
  home, left vehicle 110's 06:00 duty empty. The hourly pass sent standby 57858, which boarded at 05:50.
- The out-late covers went from 9 to 18, since the runs differ from the first replan on. Their drivers show no link to the
  new replans.
- Night sync: 3 months from the night save, server and joined client match and pass their checks, 4582 s. The build
  differs from the merged one only by a console help string.
- Agreed (user, 2026-11-19): an aboard rider is timed by its whole ride plus the walk, an upper bound, and read aboard by its
  rank. A walker in a van or on foot goes on to the old place, then walks on. A driver aboard let go at midnight stays
  until a later midnight finds it off. A driver whose home goes keeps its job until off, then leaves the map. A
  stranded vehicle's empty slot takes a cover after the needs of drivers away, and a standby already on its shift at
  the base is not sent. A vehicle that only a hire could crew, judged by a short base and no standby seated that day,
  drives on empty to its base depot at once rather than wait for a hire. A base change still takes its drivers off and
  relies on its first duties.
