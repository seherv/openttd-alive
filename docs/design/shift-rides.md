# Rides to shifts

Settled (user, 2026-12-16): who comes late to a shift or not at all, why, what that costs, and how the player sees it.

## The goal

Most commutes take under 1 hour, 90 minutes at most. Jobs with long shifts, airports and ships may take longer. A
player whose people need more has planned poorly, and no default or rule of the game hides that (user, 2026-12-16).

## Rules

- A worker takes the latest run that gets them in on time, up to 4 hours before the shift. Nobody leaves home earlier.
- Where no run does, the company drives its site staff in, if that takes under 4 hours. An industry drives nobody, and a
  company driver with no ride walks.
- A worker with a car of their own drives where no run gets them in on time, or where the ride is much slower
  ([private-cars.md](private-cars.md)), before the company drives anyone.
- Where nothing gets them in on time they stay home. So do industry workers with no run home within 4 hours of the
  shift's end.
- A worker quits after 5 bad shifts in a row and looks for a job they can reach in time. A bad shift is one they missed
  or came in over an hour late for (user, 2026-12-17 for the late ones), and one shift on time or up to an hour late
  starts the count again. A shift missed because the worker came home too late from the last one counts too. A late
  worker finishes the fifth shift and quits at home. Company drivers are never counted.
  Nobody takes a job none of whose shifts they can reach. Shifts rotate, so a crew with rides to two of its three
  shifts stays short on the third and seldom quits.
- The timetables plan a ride with a change too, back from the shift's start along the route given to the riders, with 10
  minutes for each change of line. Where several routes are given, the worker leaves in time for the earliest of those
  that make it. Only a vehicle of no line counts by an estimate, twice the time of its ride plus 45 minutes.
- The time at each stop is measured from the line's own runs. A departure the line has no vehicle for is not planned on.
- A flight to work that gets in on time is a good commute, so it is not banned.

## What the player sees

- Industry window: "6 people missed their ride" when that is the whole reason, else "6 people didn't come to work
  today" (user, 2026-12-16). An open job reads "no ride in by shift start" when none of the site's shifts has both a
  ride in on time and a ride home.
- People news when 3 or more quit one workplace: "40 workers quit Túnido-Mota Airport, no ride gets them in on time". It
  goes out once a day passes with no more of them, or after 7 days.
- Line window: a row for each stop whose shifts the line misses, as in "51 a day miss a shift at Mercado, no run in by
  06:00, 14:00 or 22:00". A shift another line serves is left out. A depot, station or airport is listed only while its
  workers miss rides, since its shifts follow the hours of the lines there and its company drives in those it can.
- Its Set hours button mends one more industry shift and keeps those already served, from the next day. It opens earlier
  or closes later, whichever end is nearer the run that shift needs, and picks the least of the added hours and the wait
  for the workers together. A line with set times gets the departure too.
- The Problems window lists each missed day as "no ride by shift start", as before.

## Line hours

A new line runs 05:00 to 00:00. Opening stays at 05:00 (user, 2026-12-16): with commutes under an hour it reaches the
06:00 shift. It closes an hour later than before, for people out in the evening. The longest shift went from 9 hours to
9.5, so a vehicle on those hours still needs 2 shifts of drivers. Over 19 hours it needs 3.

Six peep days on the user's San Juan save, all five bus lines opening at 05:00:

| Close, longest shift | Drivers hired | Trips the employer drove | Duties missed | Rides out for leisure | Industry shifts skipped |
|---|---|---|---|---|---|
| 23:00, 9 h | 11 | 423 | 45 | 7,508 | 228 |
| 00:00, 9 h | 20 | 302 | 37 | 7,461 | 230 |
| 00:00, 9.5 h | 10 | 289 | 38 | 7,473 | 231 |

The later close took about 130 staff out of the employer's car. Evening outings did not change on that save.

### Opening hours measured

| Hours | Skip a shift, per day | Drivers hired over the run |
|---|---|---|
| As the user has it (04:30, 05:00 and 06:00 openings) | 28 | 12 |
| 05:00 to 23:00 on all, the default then | 37 | 5 |
| 04:00 to 23:00 on all | 28 | 21 |
| 03:30 to 23:00 on all | 4 | 26 |
| 03:00 to 23:00 on all | 4 | 47 |
| 03:30 on the San Juan loop, 04:00 on the Casas de la Vaca loop, 05:00 on the rest | 4 | 8 |

- All who skip are plant workers of the 06:00 shift. With buses until 23:00 nobody misses a ride home after the 22:00
  change. A close at 21:30 costs 6 a day there.
- The opening that works depends on the lap. A lap of 2 h 40 needs 03:30, one of 2 h 15 needs 04:00. So the line window
  offers the hour for its own line, and no default opens earlier.

## Why people came in late

About 170 people a day came in late on that save. Opening earlier did not help. Traced person by person over three days
(2026-12-16):

| Who | A day | Why |
|---|---|---|
| Live in Villahormiga, work at the Túnido-Mota airport 1,150 tiles away | 72 | No plane fits, see below |
| Villahormiga airport's own staff, by bus | 52 | The planner's fault |
| Factory workers, most in San Juan | 53 | The planner's fault for about half, no bus in time for the rest |

- The fault: the planner guessed when to leave (the walk, twice the ride, 45 minutes) and ignored any bus before that
  guess. A 14:00 worker in San Juan had a direct bus at 11:40, the guess said 12:11, so they took the 14:16 and came in
  at 14:54. Only plant workers looked at the timetable at all.
- With the latest run in time, late workers fell from 174 and 164 a day to 126 and 116. A limit of 8 hours in place of 4
  cut it to 99 and 87, but nobody leaves home 8 hours before an 8 hour shift.

The Túnido-Mota airport shows the rest. 120 of its 196 workers live 1,150 tiles away. The 14:00 shift's only plane in
time leaves over 4 hours before, and the 05:00 shift has none, so the employer drove them 10 hours in a car nobody sees
or pays for. Under the rules above they stay home and quit. [private-cars.md](private-cars.md) later replaces the
employer's car.

Until 2026-12-17 the planner still guessed for rides with a change. It sent people off 4 hours ahead for a ride it
guessed at 8. Every day 18 of the 05:00 workers got to the Túnido-Mota airport at 10:44. It also shared a trip's time
over the stops by distance, which was 5 to 23 minutes off on the loops. Measured stop times are within 3 minutes, and the
departures boards read them too.

32 peep days on that save, before and with all of the rules above:

| Days | In on time | Over an hour late | Quit for lateness |
|---|---|---|---|
| First 12, before | 30,795 | 434 | 27 to 32 |
| First 12, with the rules | 31,038 | 71 | 27 |
| Next 20, before | 51,484 | 460 | 24 to 29 |
| Next 20, with the rules | 51,623 | 36 | 0 |

25 of the 27 who quit had the same 05:00 shift, which no service reaches. Most who are still late wait at a full bus
between the two towns. Nobody is sent the long way round a loop any more ([rider-detours.md](rider-detours.md)).
