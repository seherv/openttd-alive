# Line windows: who edits what (2026-12-12)

Raised 2026-12-12 (user): the lines UI is inconsistent. A bus's orders still become a line, but the stops are not
edited in a bus's orders window. The Make line button stays in the bus's orders window. The orders themselves move to
the line window, and the bus shows something like "Following Line 1 orders". The user asked for a look at the whole lines UI, not only this. The
decisions this revises are in [lines-and-orders.md](lines-and-orders.md).

## Today (shots on the standing save, 2026-12-12)

- A line bus's orders window is the line's stop editor: `Line 1  Route [Loop] [Back and forth] [ ] Both ways` over the
  full order editor. Any member's window edits the whole line. The line window's Edit stops opens the first member's.
- A line bus's timetable window keeps JGR's whole bar: Assign Schedule, Autofill, Automate, Scheduled Dispatch, Change
  Time, speed limits, Reset Late Counter. The line refuses some at the click (an end stop's wait, a schedule).
- The scheduled dispatch window's edits pass on a line (no line check in `schdispatch_cmd.cpp`), and the line writes
  its departures over them at its next projection (`ProjectSchedules`). Two editors for one timetable, one silently lost.
- Leaving a line has no button of its own: Manage Order, Stop sharing, or a group move.
- The end row shows JGR's yellow `[scheduled dispatch]` beside the line's own `end` mark.

## Rule for every direction

A line's things are edited in the line's windows. A bus's windows show what that bus does and link to its line.

- Bus on a line, orders window: the rows stay, read-only, with the arrow at the order the bus heads for, since Skip
  and where this bus goes are about the bus. The edit bar goes, Skip stays.

```
x Puerto de la Merced bus #3 (Orders)                               Timetable  34%
[Line 1]  Stops set by the line                            [Edit stops] [Leave line]
>> 1: Go non-stop to Puerto de la Merced-Parque                                end
   2: Go non-stop to Puerto de la Merced-El Arrabal
   3: Go non-stop to Puerto de la Merced-La Ribera
   4: Go non-stop to Puerto de la Merced-Las Huertas
   5: Go non-stop to Puerto de la Merced-Avenida
   - - End of Shared Orders - -
[Skip]
```

- Bus on no line: unchanged, `[Make line]` over the full editor. A freight vehicle has a note beside the button:
  "Goes out when there is freight to carry", or in orange "No depot in reach, so it keeps driving".
- Bus on a line, timetable window: rows and the lateness line stay, read-only. Every edit button goes, Expected stays.

```
x Puerto de la Merced bus #3 (Timetable)                                    Orders
[Line 1]  Departures set by the line
   1: Go non-stop to Puerto de la Merced-Parque and stay for 0 minutes
      Travel (for 33 minutes, not timetabled)
   ...
This vehicle is currently running on time                                [Expected]
```

- The dispatch commands refuse a line's list with "the line's timetable sets when its vehicles leave the end stops".
- Leave line gives the bus a copy of the stops, and Make line comes back in its place.
- Line rows show `end` only, without `[scheduled dispatch]`.

## The line window (2026-12-15)

Decided 2026-12-15 (user): "i didn't like the tabs in the line interface, let's just put everything together at the
same time. timetables on the top, orders on the bottom". One window, no tabs. It replaces the Timetable and Stops tabs
built 2026-12-12. Code rules in [../lines-code.md](../lines-code.md) Windows.

```
x Puerto de la Merced bus
[ 1 ][3 buses] needs 9                                Rename  Buy bus  Replace fleet
# 06:10 and 40 more have no vehicle         [Buy bus] |        Parque (o)--+
# 11 left behind at Parque 22:50     [Run more often] |         Ronda  o   |
                                                      |     La Ribera  o v |
Leave [every 20 min v] from [05:30] to [23:00] [Night]|   Calle Mayor  o   |
Puerto de la Merced-Parque                            |       Mercado  o---+
05:30 49   05:50 0    06:10      06:30      06:50     |
07:30      07:50      08:10 36   08:30 46   08:50     |
[Add time] [Remove time] [Mirror]                     |
Route [Loop] [Back and forth] [ ] Both ways
   1  >> Parque                                                                end
   2  >> El Arrabal                  waits 2 min
   ...
[Go to v] [Delete] [Non-stop v] [Full load v] [Unload v] [Wait] [Refit v] [Manage v]
```

- The timetable half had a strip of the line on its right. [line-board.md](line-board.md) moved it into the order rows.
  The orders run across the whole width below both.
- A line with no buses, and another company's line, has no orders to edit, so its window is the timetable half alone.
- Both lists step by one row height (`LineListRowHeight`), so extra height is shared between them with nothing left over. It opens at about 8
  departure rows over 8 order rows.
- After a timetable edit the header row says "Timetable changes run from tomorrow", left of Rename, so the note takes
  no row of its own.
- Make line, a bus's Line 1 button and its Edit stops all open this window.

## Picks

- Waits at middle stops, set in the bus timetable today, move to the stops editor as one Wait button for the selected
  stop. Autofill, Automate and speed limits go for line buses, since the line measures its own legs.
- Banner wording: "Stops set by the line" and "Departures set by the line", the line button opening the line window.

## Blueprint (2026-12-15)

The line window is one of two window classes. The whole window is an `OrdersWindow` in line mode (`LineStops`) with the
timetable half as a panel above its Route row. The half window (`LineView`) is a frame around the same panel.

### Cases

| # | Window | State | Shows |
|---|---|---|---|
| 1 | Bus orders | own bus on no line | today's editor under `[Make line]` |
| 2 | Bus orders | own bus on a loop or back and forth | banner, rows read-only (typed, divider, made), arrow, `[Skip]` |
| 3 | Bus orders | own bus on way 1 of a loop both ways | as 2, its own way's rows (`LineShownRowsOf`) |
| 4 | Bus orders | another company's bus | today's read-only window, no banner |
| 5 | Bus timetable | bus on no line | today's |
| 6 | Bus timetable | own bus on a line | `[Line 1] Departures set by the line`, rows, summary, `[Expected]` |
| 7 | Line | own line with a bus that can edit | header, timetable half, Route row, order list, edit buttons |
| 8 | Line | no such bus, or another company's line | header and timetable half over a plain list of the stops with the diagram, and a resize box |
| 9 | Line, orders | loop | typed rows, End of orders |
| 10 | Line, orders | back and forth | typed rows, divider `Way back`, made rows grey |
| 11 | Line, orders | loop both ways, a bus on way 0 | typed rows, divider `Other way ...`, way 1's made rows, and edits go through a way 0 bus |
| 12 | Line, orders | loop both ways, buses only on way 1 | same rows, and edits go through a way 1 bus, which may edit then |
| 13 | Line, case 7 | the bus it edits through is sold, leaves or turns ways | another bus picked, rows, scroll and selection kept |
| 14 | Line, case 7 | the last bus is sold or leaves | turns to case 8 in place |
| 15 | Line, case 7 | the bus it edits through is autoreplaced | it edits through the new one |
| 16 | Line, orders | a row selected | `[Wait]` on a typed stop that stops there, not an end stop, else grey and the tooltip says why |
| 17 | Bus orders, case 1 | Make line clicked | the window turns to case 2 in place, and the line window opens |
| 18 | Line, case 8 | a first bus joins an own line | turns to case 7 in place |
| 19 | Bus windows | Line 1 or Edit stops clicked, line window open | it comes to the front |
| 20 | Bus orders, case 2 | Leave line clicked | the bus keeps a copy of the stops, the window turns to case 1 in place |
| 21 | Line | line deleted, or its company gone | the window closes |
| 22 | Dispatch window | a player edits a line bus's schedule | refused, "the line's timetable sets when its vehicles leave the end stops" |
| 23 | Any orders rows | a line's end row | `end` only, no `[scheduled dispatch]` |
| 24 | Line, orders | train or road line, or ship or air | the train or the other order editor rows, as a bus's orders window picks |
| 25 | Line, case 7 | the player takes another company | the window closes, as a construction window does |
| 26 | Bus orders | mode changes with Go To placing, a dropdown or a cargo window open | they close first |
| 27 | Line, case 7 | a text box of one half open, then one of the other half opened | the first is dropped, the second's answer reaches its own half |
| 28 | Line, case 7 | Go To placing, a row selected or a row dragged while the timetable refreshes | all three go on |
| 29 | Line, case 7 | departures switch to Times or back, or both ways turns on or off | the half's rows change and the window keeps its size if it fits |
| 30 | Line | taller, shorter, or its smallest size | the list under the timetable half grows by whole rows, with nothing blank at the bottom |
| 31 | Line, case 8 | the line becomes the player's, by a buyout or by taking its company | turns to case 7 in place |
| 32 | Line, case 7 | the last bus leaves with a text box or menu open | both close, then it turns to case 8 |
| 33 | Line, case 7 | the front engine of the train it edits through is moved off the front or sold | it edits through the engine that takes the orders, else as a bus that leaves |

Left out: a spectator sees cases 8 and 4 (no company edits). A shared-orders group that is no line is case 1. A shaded
window turns (cases 14, 18) into an unshaded one, and the turn brings it to the front. A turn also drops an open text
box, the picked departure and the scroll, since the new window starts fresh. All fine for a rare event.

### Parts

1. Line panel (`LinePanel` in `peep_line_gui.cpp`, made by `NewLinePanel`): the header row and the timetable half, with
   its picked departure, page and own text box. It draws and acts on the window that holds it, its host. Its
   widget ids start at 1000, past `WID_O_*`, and `MakeLinePanel()` is their one widget function.
2. Half window: `LineWindow`, class `LineView`. Caption, the panel, its own list of stops and its resize box.
3. Whole window: an `OrdersWindow` in line mode, class `LineStops`, number the line id, on the same order widget trees
   as a bus. Holds the panel over the Route row. Owns the pick of the bus it edits through. Every read of
   `window_number` that means a vehicle (close, autoreplace data, cargo windows, viewport) reads `vehicle->index`.
4. Window choice: `ShowLineWindow(LineID)`, the one place that opens, raises or turns one class into the other.
5. Bus orders window: `OrdersWindow` mode from its line (plain or line bus), its planes and its edit check.
6. Bus timetable window: banner plane, read-only planes and edit check for a line bus.
7. Event forward: the order change calls in `order_cmd.cpp` (`InvalidateVehicleOrder`, the order move call),
   `Train::ConsistChanged` and the line's vehicle hooks reach the whole window whose edit bus they name.
   `SetTimetableWindowsDirty` repaints any whole window whose edit bus shares the named bus's orders. No
   window.cpp hooks: a close of the bus's orders window does not mean the bus is gone.
8. Dispatch refusal: `CheckLineDispatchEdit(v)` at the top of every command in `schdispatch_cmd.cpp`, and in the
   bulk order import's schedule ops.
9. Row views: `LineShownRowsOf(v)` for bus windows, `LineStopsRowsOf(v)` for the line window.
10. Row tags: the far column of a line row, `end` at an end stop, the wait at a middle stop with one.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| Which half a widget event belongs to | part 1 | the panel takes every id from 1000 up and answers whether it did, the host handles the rest |
| Which half a text box answers | part 1 | the panel marks its text box after opening it, and opening one first drops the old one, so at most one half waits |
| Which class a line shows | part 4 | one test, `LineWindowMember`: an own line with a bus that can edit. Both windows ask it on a refresh and turn through part 4 |
| A turn while the last bus is being deleted | part 4 | the delete hook names the half window outright, as the dying bus still passes the test until the command ends. The half window asks the test only on a refresh, never as it opens |
| Who closes an open menu or child window | part 3 | `CloseOrderPopups` closes the order half's own: a text box only when the panel has none waiting, a menu only when its button's id is under 1000 |
| Which half a text box answer ends | part 1 | the host offers each answer to the panel first, and the panel forgets its button as it takes it |
| Timeout, resize and the data refresh | part 3 | the host passes each one on to the panel beside doing its own, so neither half waits on the other |
| Window position, size, sticky across a turn | part 4 | `TakeWindowPlace` copies the old window's rect and sticky flag to the new one before the first paint, rounded to the nearest row |
| Window height when the mode or view changes | part 1 | the half has one height in every mode and view, so nothing is laid out again |
| Height a resize gives | the list under the half | only it resizes, by `LineListRowHeight`, so it always shows whole rows |
| Window width | widget tree | one vertical container, so the wider half sets it |
| Resize box | parts 2 and 3 | each window has its own under its list, and the panel has none |
| Orders mode (plain, line bus, line) | part 5 `Mode()` | one function of class, owner and `LineOfSharedOrders`, read by every plane and edit check. A change closes placing and children first |
| Which bus the line window edits through | part 3 | picked in GUI scope only (ways read mid-command can be wrong). Command scope only moves off a bus that was deleted, replaced or left the line |
| Rows shown vs the line's list | part 9 | the line's own counts (`LineTypedOrders`, ways), not the edit bus's way |
| Read-only bus windows vs edit paths | part 5, 6 `CanEdit()` | one predicate guards buttons, hotkeys, drag, delete key, vehicle select and queries |
| Line edits never act on the edit bus alone | part 5 `CanEdit()` + line filter | Stop sharing, Delete all, share or copy from a vehicle are hidden and refused in line mode |
| Dispatch commands vs the line's own projection | part 8 | `LineOfOrders` is null inside `LineEditScope`, which wraps every line-made dispatch call |
| End and wait tags vs the timetable | part 10 | read from the order list and `LineEndOrder`, the same as the line's timetable reads |
| Map legs while a line window is open | part 4 | `BuildLineMapLegs` counts windows of both classes by line id |
| Line-wide refresh and close | `InvalidateLineWindows`, `CloseLineWindows` | each covers both classes. The company merger refreshes both classes itself, for every line at once |
| Order events of the edit bus | part 7 | sent where the order list changes, matched by `vehicle`, so every edit path passes |

### Data

| Part | States | Input values | Source |
|---|---|---|---|
| Orders mode | 4 (plain, competitor, line bus, line) | class x owner x line or none | `window_class`, `owner`, `LineOfSharedOrders(vehicle)` |
| Line window class | 3 (whole, half, closed) | line valid x own x edit bus or none | `Line::IsValidID`, `LineWindowMember` |
| Line row plane | 3 (Make line, banner, Route) | mode | `Mode()` |
| Edit rows | 3 (editor with Skip, editor with Wait, Skip alone) | mode | `Mode()` |
| Title buttons, panel plane | 2 (title buttons, panel) | mode | `Mode()` |
| Go To | 2 (button, blank) | mode | `Mode()` |
| Edit bus | 3 (way 0 bus, way 1 bus, none) | members by way | `LineWayCounts`, `LineVehicleWay` |
| Order rows | 3 (loop, back and forth, both ways) | shape x both ways x runs both ways | `Line` |
| Wait button | 5 (none, typed stop, end stop, made row, other order) | selection x typed or made x stops or passes x end | selection, `LineTypedOrders`, order flags, `LineEndOrder` |
| Open text box | 3 (none, panel's, orders') | `query_widget` set or not, `query_text_widget` | panel, window |
| Times buttons | 2 (shown, hidden) | timetable mode | `LineTimetable::mode` |
| Timetable window | 2 (plain, line bus) | line or none | `LineOfSharedOrders` |

### Invariants

- A line bus's orders and timetable windows post no edit command: every edit entry checks `CanEdit()`. Check: review
  over the diff, and a test clicking each hidden widget id through the console refuses.
- The whole window's `vehicle` is never freed or empty: the delete hook moves it to another bus in command scope, or
  with none left turns to the half window there, and GUI scope picks a member that may edit. Check: a test selling
  its edit bus, then its last bus.
- A bus's own orders window sizes and runs as before: the panel's plane is hidden there and no panel object exists.
  Check: its printed size before and after.
- The list fills with whole rows at every window height. Check: the test prints the blank height at three sizes
  and at GUI scale 1 and 2.
- The panel's refresh never touches the order half's selection, placing or drag. Check: case 28 by console.
- A line row never shows the dispatch tag. Check: shot of cases 2 and 9.

### Skeleton

One build step runs every changed row crudely: the panel taken out of `LineWindow`, the half window around it, the
panel in the orders trees, the window choice and the two turns. Then a shot of cases 7, 8, 10, 11 and 29 and a console
print of 13, 14, 18, 27, 28 and 30 on the standing save, before any polish.
