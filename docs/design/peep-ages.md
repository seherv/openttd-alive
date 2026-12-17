# Peep ages: kids and retirees

Current rules: [Town life](../systems/town-life.md). This page records how they were decided.

Agreed 2026-10-30 (user), with the walkers' step 3 ([walkers.md](walkers.md)). Kids and students with school runs and
retirees taking leisure trips were accepted ideas earlier ([town-needs-vehicle-wear-and-fuel.md](town-needs-vehicle-wear-and-fuel.md)).

## Why

- Every peep was a working-age adult, so nobody but workers and the jobless went out in the morning, and school runs
  had nobody to carry.
- Almost half the peeps on a new map had no job. A real town has only about 45% of its residents in work, since the rest
  are kids and retirees, so our missing ages showed up as jobless adults.

## Decided

- About 1 in 6 residents is a kid and about 1 in 5 is retired. The rest are working age.
- A kid has no job and goes to school on school days, walking at 8 and home at 15, often with a parent. Schools are the
  town's `School` stores (built at 2,500 and 5,000 residents).
- A retiree has no job and spends the day on strolls, shopping, visits and leisure trips.
- Kids and retirees never count as jobless.
- Ages change the save, so the standing test saves get rebuilt.

## Built

- `Peep::age` (`PeepAge`, 2 bits beside the habit, saved from v47): MoveIn draws 17 in 100 kids and 20 retired
  (Eurostat 2023, EU population under 18 and 65 and over). Only adults seek work, at the same 50% of all residents as
  before, and only adults are night owls. An older save loads every peep as an adult, and only new residents get ages.
- School runs (`GoSchool`, the `School` purpose): a kid leaves between 7:30 and 7:55 for the nearest `School` store of
  the home town (`PeepSchoolFor`), on foot within the walk to work range, else by a ride there and back, counted by the
  commute pass like a commute. A kid with no school in town, or no way there and back, stays home, and the latter misses
  a work ride and loses happiness. A missed school morning waits for tomorrow's window.
- School ends between 15:00 and 15:20. A kid back home may run the day's errand from 15:30 or stroll. A school gone while
  the kid is on the way or in class sends the kid home, and the town founds a new one in time.
- Escorts (`EscortToSchool`, the `Escort` purpose): half the kids, picked by peep index, are young. A young kid walking
  to school takes the lowest index resident at home who leaves for a day job within the hour, works away from home, and
  can walk on from the school to work. The parent walks the kid's way, then on to work (`ArriveWithKid`). About 1 kid
  walk in 5 had a parent in the play test.
- The peep window's Works row shows a kid's school, "None in town", or "Retired". Now reads "In class at", and Next
  "leaves for school" or "heads home from school".
- A save rebuilt by `make_ai4sets.sh` (seed 21) has 51,251 kids and 59,760 retired of 299,071 residents. Its AIs
  built no working transport, so no kid rode to school in the tests. Employment and crew fill
  held against the same world without ages: 47,632 and 48,800 employed, 22,469 and 22,931 industry jobs held of about
  39,800. Peep tick 69 us against 53 us average, the extra daily kid and retiree events.

## Bar culture (user, 2026-10-31)

- Retirees eat out as in a southern European town: breakfast at the bar 5 days in 7, and tapas 1 day in 2 at lunch or
  in the evening, in every settlement whatever its size.
- `GoBar` and `SitAtBar` (`peep_trip.cpp`, the `Bar` purpose, saved from v49): a retiree walks to the nearest stocked
  café, restaurant or village shop in walk of home. Breakfast leaves 8:30 to 10:15 and stays 30 to 60 minutes. Tapas
  leaves 13:00 to 14:30 or 19:30 to 21:30 and stays 30 to 90 minutes. With no eatery in walk the retiree eats at home,
  and with one in walk but none stocked the meal misses (`MissBar`). The window says "At X for breakfast" or "At X for
  tapas".
- `BarDayOf` picks the day's visits and the tapas time from a hash of the peep and the day, so nothing more is saved. A
  day's outing takes the tapas slot, and a tapas time already past is skipped, so tapas runs at about 73% of 1 in 2.
- Bar meals count in eatery room sizing (`BarMealShare` in `peep_food.cpp`). The village shop's bar share also sizes
  its Vegetables shelf.
- A dog owner loses the morning dog walk on a breakfast day.
- Fed test on the aged save at day length 28, months 1 to 4: breakfasts about 90,000 walked out a month, 620 to 3,122
  missed and about 69,000 at home, tapas 42,500 to 48,000 walked out and 34,000 to 37,000 at home, bar meals 100,000
  to 141,000 resident days a month. Peep tick 39.0, 39.1, 41.2 and 52.3 us against 41.8, 39.4 and 40.7 before.
- Town 17 on foot before and after: 9:29 62 and 106, 10:21 54 and 142, 13:31 35 and 42, 14:01 46 and 53, and 164 at
  19:25.

## Built in step 4

- School rides: a kid whose town has no school goes to the nearest school (`OtherTownSchool`) of the nearest other
  town that has one, by Manhattan distance from home. It walks there in the morning window when in walk, else rides
  any line both ways if the two rides fit the outing limit (`PEEP_OUTING_MAX_RIDE_TICKS`). Such a kid plans from 0:00
  to 0:20 and leaves the ride time, 20 minutes and up to 10 more ahead of 8:00, so a ride of half the outing limit
  arrives by 8:00. With no way there and back the kid stays home.
- `GoSchool` decides the departure on waking by the clock, not by how the kid was woken: before 7:30 a walk or a ride
  in town waits for the morning window, so a school founded overnight takes its kids at the usual time.
- A missed school day costs happiness only for the first 3 days in a row (`SCHOOL_MISSES_FELT`).
- Fixture on the aged save at day length 28, plane lines from village 36 to town 45 and from village 33 to town 51
  (`peeps_paxline`, with `station.never_expire_airports` on): 412, 395 and 206 kids rode to another town's school in
  months 1 to 3, and 412, 388 and 206 rode home. Closing town 51's school sent its kids home, and the town founded a new
  one at once. A reload from the end save kept riding (374 and 388 there). Checks ok in all.
- Peep tick on that fixture, two runs of 3 months each: 45.6 us against 41.6 us before. The cost is the daily lookup
  and ride search of the kids of towns with no school, about 4,000 a day, who before stayed home without looking.
- The nearest town with a school is picked by distance alone, the village's assigned school. If it has no line within
  the limit but a farther one does, the kid stays home (user kept it, 2026-10-31).
