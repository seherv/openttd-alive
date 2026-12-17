# Loops both ways

Raised 2026-11-13 (user): a loop should run both ways, as real ones mostly do, a second bus going round the other
way. Asked: should the orders window show the other way, or is that confusing. The line model is in
[timetables-and-routes.md](timetables-and-routes.md), the orders UI in [../ui/lines-and-orders.md](../ui/lines-and-orders.md),
the code rules in [../lines-code.md](../lines-code.md).

## Premise check

- Rail rings run both ways, often as two line numbers (Berlin S41 and S42, Madrid's circular buses C1 and C2). Town
  bus loops often run one way, many through one-way streets or bay stops. So Loop stays and Both ways is a shape the
  player picks, never the bus count's doing, since a one-way loop with 3 buses for frequency is normal.

## Why one-way loops stay (user asked 2026-11-13)

- One-way roads or rails the reverse cannot drive: a town centre's one-way streets, a pair of one-way streets as the
  two sides of a route, a single-track rail or tram loop signalled one way, a tram balloon.
- A loop list that is a trunk with a turning loop (Soto Molina Cigarral Valle Molina) already serves the trunk both
  ways, and the reverse only runs the balloon backwards.
- Chained freight, where load and unload options set the direction: reversed, cargo goes to a stop that does not take it.
- Few vehicles: one bus on a 30 min ring calls every 30 min one way, or every 60 min each way. Small towns often run
  one way for the shorter wait.

## Twin loops (user, 2026-11-13)

- The user pictures two twin loops in opposite directions: one bus runs a b c d forever, the next a d c b forever.
  Rejected: one combined list a b c d a d c b, which reads as nonsense in the orders window even when it runs the same.
- With twins, both ways is an option of Loop, not a third shape: Back and forth has no twin.

## Directions (user picked 1, 2026-11-13)

- 1, one line with twin loops inside (picked): each bus runs one loop for good, and its orders window shows only
  that loop, the other way's in grey as made by the line. A new bus joins the side with fewer. One window, one
  timetable with a column per way under the end stop. Built as one shared list in two halves, so joining, sharing,
  autoreplace and the save stay as they were ([../lines-both-ways.md](../lines-both-ways.md)).
- 2, twin lines: Add twin makes a second line on the same stops the other way, like Madrid's C1 and C2. Not picked:
  two fleets and two timetables for one route.

## Picks under 1 (agreed with the pick)

- `Route [Loop] [Back and forth]  [x] Both ways`. On Back and forth the toggle greys out, its tooltip saying the way
  back already serves each stop both ways (user asked 2026-11-13), so the row keeps its shape. Switching to Back and
  forth clears it and every bus joins the one list. Back to Loop gives a one-way loop, as Make line does.
- The other way drops waypoints and depot orders, as the way back does, so a train on a double-track ring runs the
  other track. Conditional orders are refused with Both ways, and so are fewer than 3 stations.
- Its stops are edited on a bus running the typed way. A bus on the other way refuses edits and says so.
- A side left with no buses takes one from the other at the first stop, so neither way goes unserved.
- A one-way street or bay stop the other way cannot use shows as a Route row in the status strip and a red dashed leg.
- Make line still starts as a one-way loop, since the typed orders run one way.

## Naming the two ways (user picked, 2026-11-13)

Each way is named "Clockwise via Molina" and "Anticlockwise via Valle" (user, as Minecraft Transit Railway does),
not bus 1 and 2. Spanish: "Horario por Molina".

- Via names the first stop after the end, the stop where the two ways differ. A stop halfway round would be the same
  for both.
- Clockwise is read as seen on screen, from straight lines between the stops in order, not the roads. Over a grid on
  the stops' box in tiles, each point inside the loop is circled one way or the other. Clear when one way holds at
  least 3/4 of the inside: a ring, a thin out-and-back-on-a-parallel-street loop, a trunk with a turning loop (the
  trunk encloses nothing), a figure eight with a small twist. Else, as a figure eight with even lobes or stops near
  one line, only "via Molina". Plain signed area cannot tell a figure eight from a thin loop, both near zero.
- Worked out when the stops change, kept off the save, since it is display only.
- The whole name shows in the orders window's caption after the vehicle, on the divider over the other way's grey rows,
  and in a strip arrow's tooltip. A timetable column head under the end stop shows "Clockwise" alone, the whole name
  in its tooltip, since a column is too narrow for a long stop name.
