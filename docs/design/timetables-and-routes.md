# Lines and timetables

Raised 2026-10-19 (user): timetables should be a choice the player makes on purpose, not a toy. A peep day is long enough
to schedule, a vehicle should drive a round of stops and then wait, and a vehicle in its depot pays no running cost and
wears none. Wanted beside it: a line (A to B and back) or a loop (A, B, C, A) that works better than shared orders.
Shaped and agreed 2026-10-29 (user): "i definitely think of lines as objects vehicles sign up to", with a dedicated
window, Simutrans-like.

## The model (agreed 2026-10-29)

- A line is an object: name, number, colour, stop list, timetable. Vehicles sign up to it and leave it. It is built on
  JGR's shared orders plus scheduled dispatch, so the order and dispatch code stays the engine and the line is the
  face on it.
- The timetable is a list of departures per peep day from each terminus (a there-and-back line has two lists, a loop
  one). Nothing is scheduled per vehicle. A vehicle that reaches a terminus takes the next departure nobody holds.
- A vehicle with no departure to take within the hour drives to the nearest depot it can reach and waits there at no
  running cost. No line names a depot. A new depot nearer the terminus is used the next time a vehicle idles.
- Peeps plan only on departures a vehicle can cover. An uncovered departure is drawn hollow and promises nothing.
- "Needs N" is computed by simulating the assignment over a day with the round trip time, never by a formula alone.
  A there-and-back line with a morning departure at each end needs one vehicle per end as its floor (user: "i have a
  promise in both town A and B that they have a morning bus"). The line itself has no minimum.
- The timetable wraps midnight, so a 20:00 departure arriving at 03:00 is normal. A service window (default 05:00 to
  00:00, [shift-rides.md](shift-rides.md)) limits when a vehicle may leave a terminus. A line keeps its window when saved.
- First day of a new line: each vehicle leaves its depot and claims the first unclaimed departure at the terminus it
  reaches first, so half a fleet bought at one depot drives empty to the far end once, then the line is in balance.
  The window says "3 coaches moving into position" meanwhile.
- Scale: a peep day is about 6.75 game days. At day length 28 a 130 km/h coach covers roughly a thousand tiles a peep
  day, so 300 tiles is a 6 to 8 hour ride.

## The window (direction A plus B, user 2026-10-29)

Reworked 2026-11-03 around the orders window: [../ui/lines-and-orders.md](../ui/lines-and-orders.md) overrides this section
where they differ.

One window per line with four zones. The line is also drawn on the map in its colour (B), a broken leg in red.

- Header: number, colour swatch, name, vehicle count and "needs N".
- Status strip: one row per problem, the fix on the row as a button, sorted by riders lost first, three rows and a
  count for the rest. "All departures covered, 412 riders yesterday" when nothing is wrong, since an empty strip would
  read as unchecked. Rows come from what the game already knows:
  - Coverage: which departure nobody can take, the depot nearest that terminus to buy at. The button opens that depot's
    buy window with the line preselected. No depot in reach of a terminus: the button is the depot build tool.
  - Demand, from the peep planner: "80 left behind at Ashby 06:00" with add a departure, "nobody boards at Hill Road
    all week" with remove the stop.
  - Route: a stop unreachable from the one before, a one-way street the return cannot use. The button scrolls there.
  - Running: yesterday's lateness per departure with the cause seen (loading 40 min, stuck at a lay-by), lost or old
    vehicles.
- Route zone: the stop list. Shape toggle there-and-back or loop. There-and-back shows one list with out and back
  columns and "edit return separately" for a return that differs. Loop shows a ring, with flip and duplicate reversed.
- Timetable zone: two columns, one per terminus (one for a loop), and a mode control:
  - Fleet (default): type nothing. The vehicles space themselves over the round trip, the columns show the computed
    times in grey, the service window is the only knob. One bus on a 14 hour round trip reads Ashby 06:00, Lenford
    13:20.
  - Headway: one interval, applied at both ends.
  - Times: typed departures. Mirror, on by default for there-and-back, applies one list to both ends for symmetric
    service. Mirror off types each column, for a workers' coach out at 06:00 and back at 17:00.
  - "Copy to times" fills the Times columns from the Fleet schedule, to start from what the fleet does and move a few
    departures by hand.
- Vehicles zone: each vehicle with its state in words: loading at Ashby, driving to Lenford arriving 13:20, waiting at
  Lenford East until 14:00. Add from a depot, remove, click to jump.

## Also in (user, 2026-10-29: "all the cheaps and mediums")

- Riders per departure: yesterday's boardings beside each time in the timetable zone.
- Changes take effect tomorrow: a timetable edit applies from the next day's first departure, today's promises stay
  kept, so no peep mid-plan is stranded by an edit.
- The stop board: a departures tab in the station window, every line calling there with its next times and colour.
- Line livery: vehicles on a line take the line colour as their second company colour, matching the map drawing.
- Night lines: a service window preset of 22:00 to 06:00 and a moon mark in the line list, for shift workers.
- Demand hints: the demand row says when riders want to leave, "most Ashby to Lenford riders want 06:30 to 07:30".
- Replace fleet by line: one button swaps every vehicle on a line for a newer model through autoreplace by group,
  since a line maps to a group.

Left for later (TODO): timed connections, a line waiting at a station for another line's arrival with peeps planning
the change. Needs the planner to read two timetables and dispatch to hold vehicles.

## Build

Four agent steps after day and night and walkers: 1 the line object on shared orders and dispatch, saved, with the
assignment, needs N, next-day effect and livery, 2 the window's header, route and timetable zones with riders per
departure and the map drawing, 3 the status strip with the buy button and demand hints, the vehicles zone, replace
fleet and the night preset, 4 peeps planning only on covered departures, and the stop board.

## Built (step 1, 2026-10-30)

The line object, assignment, depot idling, needs N, next-day edits and the `LINE` save, on branch `lines`. Code rules
are in [../lines-code.md](../lines-code.md), the test command `peeps_line` in
[../test-commands.md](../test-commands.md). Tuning: a vehicle may leave up to 30 min late, idles with no departure
within 60 min, and leaves its depot its last drive plus 20 min early.

Measured on the standing save at day length 2, with a 2-hour headway line both ways, 06:00 to 20:00, over 52 peep
hours: 32 departures taken, all 0 min late, and 8 missed. The misses: the first 06:00, which no vehicle could reach on
the first day, and vehicles reaching the far terminus 43 to 107 min late, since the drive from the depot to the stop
took 23 min once and 161 min another time, queueing behind RoadRunner's mail truck loading in its drive-through
truck stop at 215,714 on the route. Needs N said 4 at setup from the
speed estimate (a 150-min leg with turnaround, a 240-min cycle at a 2-hour headway, so 4 by hand) and 6 once the legs
were measured at 226 and 194 min. An edit at 10:09 showed from the next day's 06:00. A save loaded mid-day printed the
same lines and kept taking departures 0 min late.

Open points and the picks for them are in [../lines-code.md](../lines-code.md) and
[../lines-timetable.md](../lines-timetable.md) Open points.

## Built (step 2, 2026-10-30)

The line list and the line window on branch `lines`, plus the map drawing and the empty run. The group window's Lines
button opens the list of the company's lines of that type: badge, name, vehicle count and needs N per row, New line
and Delete. New line opens the line window, where Add stops picks stations on the map and Add vehicles picks vehicles
on the map, in a depot or in a vehicle list. A vehicle dragged onto a line's group in the group window joins it.

- Header: the number on the line colour, which opens the colour list (other lines' colours greyed), name, vehicle
  count, "needs N" in orange when short, Rename.
- Route zone: shape toggle, the stops with minutes from the first stop out and back, a loop's closing row, Flip and
  Duplicate reversed on a loop. "Edit return separately" is left out: Mirror off in Times covers a different return.
- Timetable zone: Fleet, Headway and Times, the service window, the mode's own buttons (Copy to times, Every N min,
  Mirror), one column per terminus headed by its station over a rule in the line colour, times grey when computed or
  outside the window, yesterday's riders beside each time, and "from tomorrow" while an edit waits. Mirror off brings
  back the second end's own times, or starts them from the first end's.
- Fleet over a whole day, or on a round trip longer than a day, spaces departures evenly, as many as the vehicles
  cover, so it never leaves a night gap or an empty table.
- A bare vehicles zone: each vehicle with its state in words and its next departure, Add vehicles and Remove vehicle.
- Map: while a line's window is open, its legs draw from stop to stop in its colour, a broken leg dashed red.
  The user kept these calls 2026-10-30: only open windows' lines draw, legs run straight from stop to stop, and lines
  open from the group window, with no line button in the vehicle window.
- Empty run: a vehicle with nothing at its end within the hour runs empty to the other end when a departure there
  nobody covers comes sooner, so an uneven there-and-back timetable no longer strands vehicles.

## Built (steps 3 and 4, 2026-10-30)

The status strip, the vehicles zone, replace fleet, night lines and the stop board on branch `lines`. Code rules are
in [../lines-code.md](../lines-code.md) Windows, the test commands `peeps_line status`, `fix`, `buy`, `replace`,
`board` and `play` in [../test-commands.md](../test-commands.md).

- Status strip: one row per problem with its fix button, severe rows first, then by riders lost, three rows and
  "+N more". Nothing wrong reads "All departures covered, N riders yesterday", and on a line with no passengers only
  "All departures covered", its times with no riders beside them. A line with fewer than two stops reads
  "Pick two stops to run the line", one with no vehicles "No vehicles run the line yet".
  - Coverage: "Meburg Central 12:00 and 1 more have no vehicle", Buy opens the buy window of the depot
    nearest that terminus within 64 tiles with the line in its caption, and the bought vehicle joins the line. No depot
    in reach: the button opens the depot build tool.
  - Demand: 10 or more left behind at a departure get "add a departure", halfway to the next one, in Times mode, and
    Buy in Fleet or Headway. The hint names the busiest hour when it holds half the riders: "190 left behind at
    Dreningworth Valley 10:00, most want 06:00 to 07:00". The added departure stays inside
    the service window. A stop nobody boarded at for 7 peep days gets "remove the stop", on passenger lines only.
  - Route: a stop the line's vehicles cannot use, or a lost vehicle, with a button that scrolls there.
  - Running: a departure 5 min or more late in the last 24 peep hours with its cause ("Meburg Central 12:00 left 16
    min late, long loading", or "late arrival"), and old vehicles with Replace fleet.
- Vehicles zone: each vehicle's state in words, a click opens its window and Ctrl+click jumps the main view to it, as
  in the game's vehicle lists (user, 2026-10-31). Add from a depot opens the buy
  window at the depot nearest the first stop.
- Replace fleet sets autoreplace by the line's group to the newest model for each model on it, wagons included, so
  vehicles swap at their next depot visit. A loco bought for a line waits in its depot until it has wagons.
- Night lines: a 22:00 to 06:00 window preset, and a moon beside a line in the list whose window covers 02:00 but not
  12:00.
- The user kept the step 3 defaults 2026-10-31, the 64-tile depot reach and the 22:00 to 06:00 night among them.
- Stop board: the station's departures window lists each line calling there at its timetable times, with a line
  badge in the line colour. Only covered runs show, so the board promises what the planner does.
- Covered-only planning (step 4) holds: peeps board real vehicles and the link graph sees only real runs, so an
  uncovered departure carries no promise. Only passengers count as riders, so a mail line shows none.

Measured on a 2-month fixture at day length 2 with four lines: the strip showed the coverage, left-behind, late and
no-vehicle rows above, `fix 2 0` opened the buy window at the depot at 212,655, and the vehicle bought there joined
line 2 holding 10:30. A Night Coach run at day length 28 read "All departures covered, 66 riders yesterday". Breaking
inputs printed errors, never crashed: a fix on a row that does not exist, an unknown line, a buy with no window, a
replace with no newer model.
