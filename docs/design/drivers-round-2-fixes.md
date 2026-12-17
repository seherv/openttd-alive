# Drivers and vans round 2 fixes

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Read before changing the holiday cover, junction turns, the van planner, or the drop-off halt, or to see what the
standing save measured after them. The steps as built are in [drivers-build-order.md](drivers-build-order.md), the
rounds and what was agreed in [drivers-and-vans.md](drivers-and-vans.md).

## Round 2 fixes merged (2026-11-17)

The holiday cover, junction turns and van planner fixes in [drivers-build-order.md](drivers-build-order.md), with the
planner review's leftovers fixed, merged to
`peeps` 2026-11-17. A van leaves a junction stop the way it really drives and halts on its stop on the trackdir the
planner times from. The walk check weighs the round's real ride, and each pass drops the driver furthest over. The
cover check and the hourly pass find a held duty's roster day from its listed times. The drivers roster counts a duty a
standby covers as filled. Measured on the standing save over 4 peep days:
- Waiting for a driver: 3 to 9% of the 97 crewed vehicles in day hours, 0 to 6% without the bases nobody can
  reach. Most vans out at once: 37, at 15:00. Planning: about 100 to 116 plans a peep day in 7 to 10 ms, largest 2 ms.
- Rounds: 0 past target, early a median 19 minutes, 5th percentile 6. No leg ran 30 minutes over its plan. About 200
  drivers walked where a van would take longer, against 149 before.
- Duties whose driver came 3 h or more late: 8, all on the first peep day, against 29 and 21 a month before. Seven are
  vehicles the save left out of their depot with nobody aboard. One is a driver hired at 12:00 for a duty started
  at 06:00 after the household at 648,917 lost its home. The van loop spots have none.
- Tick time matched the `peeps` tip within noise, about 75 µs a tick on both.
- The 16-month sync test matched server and client: 173 reliefs, 3 standby covers, 15 duties away all covered, 26
  holidays, 216 home rounds, 468 van turns and 494 drivers who walked. A 4-month sync test and the play test matched
  again after the review fixes.

Round 2b fixes, merged 2026-11-19:
- Holiday booking: the booking check and the hourly pass pair standbys to duties by one matching. A holiday is booked
  only when the pass covers each duty it frees, out-late rules included. The pass waits for a busy matched standby
  until 3 h before the duty, and swaps a late cover only for a standby the matching leaves free. On the standing save
  the mismatch never showed. Over 8 months, 137 holidays, 113 trips refused and 143 duties away before, against 152,
  111 and 128 after, every duty away covered both times. Of the cover needs the log shows, 7 of 147 were never covered
  before and 6 of 131 after, each for want of a free standby. Vehicle 15 still leaves on time at 05:30.
- Drop-off halt: a drop-off that loses its last rider drops its 1-minute halt from the plan at once, on a van out or a
  planned round. Later stops come forward by it. On the standing save no van drove through an emptied drop-off in 3 peep days, so a test command
  sent 4 riders on foot. Each leg after the emptied drop-off read 30 ticks nearer its plan than before the fix, for
  example 834 ticks early before and 804 after.
- Shift count: a driver duty that has ended counts as filled when a standby covered it. A shift at 05:30 read 0 of 3
  filled once it ended, and reads 2 of 3 after the fix, as it did while it ran. No window shows a drivers base's shifts,
  since the depot tooltip shows its mechanics. The fix shows only in the console `peeps_drivers roster`.
