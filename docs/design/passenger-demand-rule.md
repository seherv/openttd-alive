# Passenger trips that follow the lines

Asked 2026-12-12: the user wants passengers to work like the freight demand rule
([where-a-need-goes-blueprint.md](where-a-need-goes-blueprint.md)), where setting a truck's orders creates the need
at once, and wants towns with stops to stop reading as underserved.

## The case

San Juan del Goy, about 750 residents. First read: Needs met 33%, Work "282 rides skipped, no station near
Túnido-Mota and 1 other town". The user then ran line 1 (Plaza Mayor to Túnido-Mota Hospital) and line 2 (a
Túnido-Mota loop past its school). Days later: Needs met 67%, Work "95 rides skipped, no route Plaza Mayor to
Mercado", Missed rides no stop near 117, no route 186. The user read it as a matter of time.

## What the save shows (traced 2026-12-12 on the user's autosave of 2020-04-24)

The misses held level over 3 peep days, so waiting does not clear them. Of 86 peeps skipping trips:

- 39 workers on a plant's 06:00 shift: household goods factory 28, coal mine 9, bakery 2. `PlantDutyWay` has a
  worker leave its shift's start minus walks, twice the leg and 45 minutes of slack. For the 57-minute ride from
  Plaza Mayor to Mercado that is about 02:50, while Plaza Mayor's first bus comes at 05:00 and line 0 runs from 06:00,
  the default window. So the shift rule ([industry-shifts.md](industry-shifts.md)) has them skip, and
  `SkipPlantDuty` notes it as NoRoute with the ride it found. The route exists all day.
- 32 kids to Colegio de Túnido-Mota and 9 students to Mota de los Mochuelos' university. From Matadero the ride goes
  round the town loop and over both Túnido-Mota lines, past the outing limit both ways (`ClassRunFits`), and
  `GoSchool` notes that as NoRoute too. From Plaza Mayor the run fits.
- `PlanClassRun` times the run by its planned route when one exists, else by the straight line at the untimed pace.
  So the plan counts the Matadero kids while no route exists, the next plan routes them, the run no longer fits,
  the count drops and the route goes. The route comes and goes every few peep hours.
- No stop near 117: homes around 740-752,876-884 have no stop in walk. That one is real.

So the trips fail on the hour and the ride's length, while the town window names a missing route, which gives the
player nothing to act on.

## Fixes (agreed 2026-12-13, built 2026-12-13)

- A. Name the real cause. Three miss kinds join "no route" and "no ride back": "no ride by shift start" for a duty
  whose board stop has no service when the worker must leave, "no ride home after shift" for one with no service home
  when it ends, and "ride too long" for a class run past the outing limit. A miss keeps no time, so the labels name
  the two stops, not the hour. The missed rides legend has a row for each new group.
- B. Time a plant duty by the line timetable. When one running line calls at the board stop and later at the alight
  stop in one run, the worker takes its latest run that arrives 10 minutes before the start, less the walk in,
  boarded no earlier than the old estimate boards. Lineless vehicles, rides with a change and rides past a loop's
  start keep the estimate. The ride home stays on station hours. A timetabled run counts even when no vehicle is free
  to drive it, as the station hours always did.
- C. A new line's window opens at 05:00, from 06:00. Saved lines keep theirs. Its close is in [shift-rides.md](shift-rides.md).
- D. A class run fits by the quickest way over the links with capacity, timed the way a route over them is timed, routed
  or not. The plan and the trip read the same number, so a count no longer drops once the planner routes the demand
  a slower way. With no ride there but links between the stops tried, the trip reads "ride too long" when that
  quickest way is over the limit, else "no route". The council's train item counts "ride too long" as it counted
  these misses before.

### On the user's save (3 peep days from the autosave of 2020-04-24)

- The 06:00-shift misses read "no ride by shift start, Plaza Mayor to Mercado". Line 0 runs Plaza Mayor to Mercado the
  long way round the loop, 1 hour 34 minutes, so a 04:00 window still arrives at 05:42, too late. Opening the line at
  03:00 dropped those misses from 114 to 5.
- The Matadero kids read "ride too long" every day and no longer flip to "no route".

## Earlier options for the kids

Before the trace, the kids looked like the whole case. They are 41 of the 86, so these still apply to them:

1. Count only what the lines reach (picked first). Kids and students take the nearest school the lines reach, as
   workers take jobs, and keep it until 5 missed days in a row. A trip toward a place no line reaches counts
   nothing, family visits included, and shows as riders waiting for a line. Cost: an unserved town reads full Needs
   met and grows like a served one. Reverses the 2026-10-31 call.
2. Lines first, nearest as fallback (the freight twin). Kids go to a school the lines reach first, else the nearest,
   and the miss counts as now.
3. Village schools. A small school from about 300 residents, so kids walk, as most Spanish villages have one. Cost:
   a school house tile through the Gemini art pipeline, and students and family miss as now.

With fix A the kids' row will read "ride too long from Matadero", which already tells the player what to build, so
these options matter less than before.
