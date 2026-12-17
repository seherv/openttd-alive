# Lines and orders (2026-11-02)

Raised 2026-11-02 (user): the lines UX is a pain. Lines and orders live apart, the line window is crowded, the
timetable modes confuse, lines take too many clicks to reach and adding buses is awkward. Reuse the orders window as
far as possible, modding it to fit. The line model is in [../design/timetables-and-routes.md](../design/timetables-and-routes.md),
its code rules in [../lines-code.md](../lines-code.md).

## Decided (user, 2026-11-02 and 03)

- Lines are for every vehicle type: trains, road vehicles, ships and aircraft. "Bus" on this page stands for the
  line's type, and the windows use that type's word ("Buy train", "4 ships").
- What goes where: the orders window is where the bus goes (stops, their order options, the shape), the line window is
  when it goes and how the line is doing (timetable, problems, buses, name and colour).
- Orders are the master. A line is a name, colour and timetable on the shared order list of its vehicles. Its stops are
  read from the orders, never written from a stop list of its own.
- Making a line: give one vehicle its orders in the normal orders window, then press Make line there. From then on
  the stops are edited in the line's own window, and a line vehicle's orders window only reads them under a Line N
  button where Make line was (revised 2026-12-12, [line-windows.md](line-windows.md)).
- Shape: you type the stops once, a b c d e, and a `Route [Loop] [Back and forth]` switch over the order list in the
  line window decides the rest (user: "i don't wanna input e d c b manually"). Make line starts as a loop, as in the
  normal game. Back and forth adds the way back, d c b, as grey rows under a "way back, made by the line"
  divider, which follow every edit to the typed rows and cannot be edited themselves. Vehicles not on a line keep the
  normal orders window.
- End stops, where a vehicle waits for its departure: the top stop of a loop, the first and last typed stops of a back
  and forth line, each marked "end" in the list. Nothing to set.
- Conditional orders stay allowed on loops (user: "we could have those too"). Back and forth refuses them, since a jump
  has no way back.
- Goes away: the map stop picker, the line window's shape toggle, Flip and Duplicate reversed, the "change its stops in
  the line window" refusal, the Add vehicles picker and the line list's New button. A clone with shared orders joins,
  Stop sharing leaves.
- Line window, top to bottom: number on the line colour and name with Buy bus, the bus count (a button) and needs N,
  the problems strip, the timetable beside the stop strip ([line-strip.md](line-strip.md)), then the order editor
  (revised 2026-12-15, [line-windows.md](line-windows.md)).
- Timetable as one sentence: "Leave [every 20 min] from [06:00] to [22:00]", then each end stop's times with
  yesterday's riders small beside them. The dropdown runs "as often as possible" (today's Fleet), every 10, 15,
  20, 30, 60 min and so on (Headway), and "at times I set" (Times). Only the controls change, not the engine.
- Buses list: the bus count opens the game's own vehicle list of the line's group, each row saying what the vehicle
  does for the line ("loading at Ashby", "in depot until 14:00").
- Reaching a line: the orders window's Line N button, a line badge button in the vehicle's own window, a Lines entry in
  the vehicles toolbar menu, and a click on a line badge in a station's departures window.

## Picks (stated 2026-11-02, not objected to)

- A line whose last vehicle is sold keeps a copy of its stops and shape, and the next vehicle bought for it gets them.
- Wait for full load at an end stop is allowed, and the problems strip reports the late departure ("long loading").
- Conditional orders: the line acts only when a vehicle reaches an end stop order, so a jump changes which stops a run
  calls at between the ends. A jump that skips an end stop misses that departure, and the strip shows it.
- Switching a list that already comes back the same way (typed, or from Append reversed) to back and forth drops the
  typed way back and makes it grey.
- The way back copies the station orders with their options, the far end once, with no waypoint or depot orders, so
  a train finds its own path home, usually on the other track of a double line (user, 2026-11-03). A fixed return
  path is a loop with the return typed.
- Sharing orders with a line vehicle joins its line, copying them does not, so a copy starts a new line from an old one.
  A clone of a line vehicle joins, shared or copied (user, 2026-11-02).

## Built

- Built (rework step 1, 2026-11-03): the engine, commands, save (v55) and console. The orders are the master,
  `MakeLine` and `SetLineRoute` act on a vehicle's list, the way back follows typed edits, and the line window lost
  its stop picker, shape toggle, Flip, Duplicate reversed and Add vehicles, the list its New button. No new GUI yet:
  Make line and the Route switch in the orders window are step 2. Code rules in [../lines-code.md](../lines-code.md).
- Built (rework step 2, 2026-11-03): the GUI. The orders window's line row holds Make line (disabled with a reason
  under two station orders) or Line N with Route [Loop] [Back and forth]. The way back shows grey under its divider,
  selectable for Skip, every edit off. "end" marks the termini. A line badge sits in the vehicle window. Lines also
  open from the vehicles toolbar menus and from a stop board badge. The list shows a per-type empty hint, and the line
  window has Edit stops.
- Built (rework step 3, 2026-11-03): the slim line window. Header with Buy <type> and Replace fleet, a count button
  that opens the group's vehicle list, a stops row (since replaced by the strip), and the timetable as `Leave [every
  20 min] from [05:00] to [23:00]` with Night, over one column per end of times with yesterday's riders. Add time,
  Remove time and Mirror show in Times mode only. The vehicle rows moved to the group vehicle list's name line, and the words follow the type.
- Built (2026-11-12, user: "too much text", warnings unreadable): the header is one row, badge, count button, "needs
  N" only when it differs from the count, Rename, Buy and Replace fleet, with no second name. Status rows lead with
  the station and time ("Soto North 12:50 left 14 min late, late arrival"), the fix reads Show, and the button column
  is as wide as the shown rows' labels. The window opens wide enough for a late row at its longest terminus.
- Built (2026-11-13): loops both ways ([../design/two-way-loops.md](../design/two-way-loops.md)). The line row reads
  `Line N  Route [Loop] [Back and forth] [Both ways]`, each bus's window shows only its own way, a bus on the made way
  its rows in grey under "Anticlockwise via Valle, made by the line", and the line window's times head splits the end
  stop into a column per way. Code in [../lines-both-ways.md](../lines-both-ways.md) GUI.
- Decided (user, 2026-12-01): no control in the line row moves on a click. The way name sat after Line N and pushed
  the row right when it appeared, so it moved to the caption, `Line 1 #1, Anticlockwise via Valle (Orders)`, cut
  with an ellipsis rather than widening the window. The times head growing a line on both ways stays, since no
  control moves with it.
