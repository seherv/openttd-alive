# Drivers and vans build order

Current rules: [Vehicles and drivers](../systems/vehicles.md). This page records how they were decided.

Read before changing how drivers or vans were built, or to see the defaults picked in each step and the measurements
that closed it. The rounds and what was agreed are in [drivers-and-vans.md](drivers-and-vans.md), the windows B and C
in [drivers-van-windows.md](drivers-van-windows.md), the fixes after the merge in
[drivers-round-2-fixes.md](drivers-round-2-fixes.md).

## Build order (agreed 2026-11-16)

1. The van in the engine: a crew minibus engine of our own, never for sale, driven by the game through a stop list,
   kept out of every list, count, cost and command, and its two windows. A test command sends one on a route.
2. Drivers: counts per vehicle, standby, hiring at once, relief stops, the first driver walking in while vans do not
   exist yet, and the status line.
   Starts on the roster core (shift split, 7/5 rota, saved shift and slot, timed commutes, held counts), the first
   commit of the transport staff rebalance, with the window and the commute place and time given by the caller.
   Built 2026-11-17 on branch `drivers` ([peeps-drivers.md](../peeps-drivers.md)). Defaults picked in the build,
   for review:
   - Reach is 48 tiles Manhattan from both the relief stop and the base, with no road check yet.
   - Standbys are ceil(5% of vehicle duties) duties, each on the base's own shifts, with no vehicle.
   - New duties start on the next roster day, as the roster core sets them. Until then a vehicle new to its base's
     roster takes those duties as first duties: drivers at home with no duty of their own within the rota's 11 h
     rest gap, hired for it or not, are pinned to it at the count and come in by the timed commute, so a bus bought
     at 15:00 on a 05-23 line gets today's 14-23 duty and waits only for that driver's way in. A grown crew gets its
     extra seats the same way. Changed hours wait for the next roster day, the day keeping the old hours.
   - A late driver still goes and its vehicle waits, rather than missing the duty. It follows its vehicle on foot
     when the vehicle has left.
   - Crew counts round up. Only running vehicles count. Only a newly created crew counts as fresh, so a line's
     morning start from its depot keeps standby cover.
   - A save from before drivers has no crews, so each vehicle is held at its next depot visit until crewed.
   - A driver let go mid-route leaves its vehicle short until the next driver boards.
   - Only its base depot holds a short vehicle. One short at another depot drives on, since nobody is sent there.
     One with nobody aboard never runs. It waits at the stop it reached, doors shut and riders off, until the next
     duty's driver comes there ([driver-overnight-handover.md](driver-overnight-handover.md) Fixes).
   - A vehicle its owner stops lets its driver off at the duty's end, and a restarted one waits as a new one does.
   - Hiring takes homes within reach of the base and every vehicle's relief stop, since the rota rotates each driver
     through all of them. A base whose stops lie more than 96 tiles apart can hire nobody and shows red.
3. Rounds: vans planned and timed per depot, the van crew, home rounds, walking after a cut, the bus view following
   the van, the depot window marks.
   Built 2026-11-17 on branch `drivers` and merged with step 4, all but the bus view and the depot marks, which the UI step builds on
   `GetPeepCrewWait` ([peeps-drivers.md](../peeps-drivers.md) Vans, [peeps-vans.md](../peeps-vans.md)). Defaults
   picked in the build, for review:
   - A leg is timed at 120 ticks plus 38 a road tile, turns charged as road tiles as YAPF charges them. Vans drive a
     median 33 a tile, and at 38 a tile 120 ticks is the least allowance that kept every round on the standing save
     on time. Rounds come a median 17 minutes early, none past target (26 tiles an hour had them a median 59 minutes
     early).
   - A round is planned 3 h before its arrive-by on a 30 minute step, home rounds on a 10 minute step. A late duty
     plans a van leaving the next tick, so a bus bought mid-afternoon reads "van due" almost at once.
   - Rounds group by the van's door at the place, so places sharing a door share vans.
   - The door is the nearest road tile a van halts on within 10 walk tiles, plain road before a stop's bay, since the
     vehicle the van serves can hold the bay for hours at a full buyer or a shut door. A road end never is one.
   - A van keeps its lane within 3 tiles of its next stop, and a depot it turns in mid-round does not end the round.
   - The van crew counts as extra roster drivers. The van's driver is a name only, the lowest-index driver of the base
     at home off duty.
   - An airport base is served from the nearest road. A driver the planner refuses goes its own way: a walk, a
     service, else on foot.
   - A crew's need is recounted when wagons are moved, sold or refitted by hand. A refit by order or an auto-refit at a
     station keeps it, so a plane switching passengers and mail each leg keeps one crew size.
   - A line idles its vehicles stopped in the depot, so a short crew's status shows ahead of "Stopped" there.
   The bus view and the depot marks, B and C in [drivers-van-windows.md](drivers-van-windows.md), built 2026-11-17 on branch `drivers-ui`
   ([peeps-drivers.md](../peeps-drivers.md) Vehicle and depot windows). Defaults picked in the build, for review:
   - The label reads "Van for Ana Weber" until the van picks her up, "Van with Ana Weber" after.
   - A click on the label or on bare ground in the view centres the main view on the van, and a double click follows
     it. A click on the van itself opens the van's window, as everywhere on the map. Kept (user, 2026-11-17).
   - The depot mark is the map's walker facing out, in the company's colours. Its time is black, orange when the
     driver walks in, "--:--" when unknown and red "--:--" when nobody can reach the depot. The marks have no tooltip.
   - Depot rows grow by the wait line only while some vehicle there waits. Hangars get the drivers line too.
   - "Vans out" counts every van out from the base, home rounds and other vehicles' drivers included.
   - The vehicle window's status bar is as wide as its longest wait wording, which widens every vehicle window a little.
4. Measure on the standing save, bench, sync test for 16 months, review, merge.
   Steps 3 and 4 merged into `peeps` 2026-11-17, ending at f0940f0b9c. Measured on the standing save over 4 peep days:
   - Vehicles waiting for a driver: 3 to 10% of the 97 crewed in day hours, 0 to 8% leaving out the bases nobody
     can reach, the most at 06:00. At night 35 to 84%, mostly line vehicles parked until their window opens.
   - Most vans out at once: 59, at 15:00. Planning: 44 to 58 plans a peep day in 5 to 6 ms, about 500 legs and 45,000
     A* states, largest plan 1.2 ms.
   - Tick time: about 64 µs a tick against 58 for the `peeps` tip without the feature (+9%). The bench ran 7.5 s
     against stock 3.4 s, 2.2 times, where it was about 1.8 times before.
   - The 16-month sync test at day length 2 ran a whole peep day: 122 reliefs, 27 standby covers and 246 home rounds,
     server and client matching, the depot and bus windows reading right on the client.
   - Receiving hours: freight on call keeps its crew in the depot with no "Waiting for driver", and a departure that
     would find the door shut stays in, so no vehicle is held by its crew and a door at once.
   Fixed in the merge, from the review and the tests:
   - A vehicle waiting at its relief stop, at a shut door or a full buyer, changes drivers there during the wait.
   - A vehicle moved to another base lets the old base's drivers off. A front engine moved onto another train drops
     its crew. A line vehicle idling in a line depot that is not its base keeps its driver. A hangar the gate does not
     hold shows no wait.
   Open for the user's review:
   - A driver on holiday whose duty starts at a relief stop or in the afternoon has no cover, since a standby boards
     only in the depot at its shift's start, so the driver before works on, up to 16 to 18 h. A: a free standby goes
     to the relief stop of a duty whose driver is away (my pick). B: a holiday only when the standby's shift covers
     the driver's duties. C: keep it, as a late relief. The user leans to A and asked whether B fits with it
     (2026-11-17). They fix different gaps: a base has one standby per 20 duties, each on one shift, so a small depot's
     standby works only the first shift. New pick, A and B merged as spare drivers work: a standby takes the away
     driver's own duty on those days, at its hours and place, and a holiday is booked only when one is free for all of
     them. Built 2026-11-17 on branch `drivers` ([peeps-drivers.md](../peeps-drivers.md) Driver days). On the
     standing save, July to September had 35, 30 and 9 duties away, every one covered. Before, a standby covered 15
     duties a month. Holidays booked fell from 115 and 110 to 75, 65 and 15, and 39, 32 and 7 holidays or family trips
     were refused for want of a standby. Duties whose driver came 3 h or more late went from 25 and 20 to 29 and 21,
     and drivers kept on 3 h or more from 91 and 119 to 77 and 110. The late ones are rota duties at the van loop
     spots, not holidays. A save made mid-holiday loads with 0 crews off. Agreed (user, 2026-11-19): a cover is sent 24 h
     ahead, and a tour set off within 4 nights of a drawn day counts as the holiday when a base weighs how long its
     driver stays away.
   - Drivers stayed aboard all night far from base: built as the overnight handover, see
     [driver-overnight-handover.md](driver-overnight-handover.md).
   - Vans drove 3 h loops for legs of 2 to 4 tiles at two spots of the standing map (308,961 and 968,995), since a van
     turned only at a dead end. Agreed (user, 2026-11-17) and built: a company van turns at a junction, in the drive and
     the planner alike, and player road vehicles keep the stock rule. Neither loop came from a missing junction turn. At
     308,961 the depot at 308,963 and the stop sit on roads joined only 175 tiles round. At 968,995 the van halts on a
     plain road one tile past a junction, facing away from its next stop, and drives on about 4 h to the next junction
     ahead. With turns, its rounds stop at 968,999 instead and the leg drives in about 30 minutes.
   - Built 2026-11-17 on branch `vanplan`, defaults for review: a van halted at a plain road stop turns there when its
     next stop is behind, planned and driven alike (a leg that drove 4119 ticks now drives 561). Legs follow one-way
     roads and bay mouths, and a drop-off nobody gets out at is driven through. A driver whose walk to the place is
     shorter than its walk to the van plus the ride walks, so the 308,961 loop is gone: 149 drivers walk over 4 peep
     days on the standing save. The other option was a pick-up the van reaches soonest, counting the walk to it.
   - A demolished airport's roster stays until the next link check, while a load drops it at once. Checked
     2026-11-17, and it does not: removing the last airport tile runs `DeleteStationIfEmpty`, which closes the site, its roster
     and its drivers base at once in the command, and a depot closes them in `OnPeepDepotRemoved`. A small airport
     built and cleared on the standing save, saved and loaded, printed the same stations, bases and `peeps_check`.
