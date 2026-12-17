# Line window with periods: blueprint (2026-12-17, built)

The look was picked in [timetable-periods.md](../design/timetable-periods.md), drawn by `tools/mockups/line_layout.py`.
The data behind it: [line-periods.md](../design/line-periods.md). It changes the window of
[line-board.md](line-board.md): everything that page says about the board, the pager and the diagram stays, and its
cases 1 to 40 stay in force except where a row below names them.

## Look

From top to bottom, at 175%:

1. Title bar: close, pencil (rename), the line's sign, where it goes, and the usual buttons at the right. A click on the
   sign opens the colour list.
2. Day bar: tabs Weekdays, Weekend, Festival at the left, the two view buttons at the right.
3. Top, two rows in two columns. Left: "Leave" and the box, under it "from 05:00 to 00:00". Right: the three periods side
   by side, each with its name flat on its ground over its frequency field and the vehicles it takes. With typed times
   Add time, Remove time and Mirror stand there.
4. Pager, then board, both as today. Behind the board every hour has its period's ground, and a small white pencil
   beside the hour when it was set by hand.
5. A dark strip of 10 px.
6. Route row: Route, Loop, Back and forth, Both ways, then the vehicle's picture, "8 buses", "needs 10", buy and replace.
7. Diagram and order rows, then the order tools.
8. Messages: three rows on the board's dark ground, the rest scroll. Icon, text, fix button.

## Blueprint

### Cases

Top and tabs:

| # | State | Shows |
|---|---|---|
| 1 | Opened | the tab of the day that runs now, the page it is now |
| 2 | A click on another tab | hours, periods, frequencies, departures and last records of that day kind. Nothing moves. An open text box closes, since it does not name its days |
| 3 | Festival with no date ahead | the plan, as any other. The messages name the next date when one is known |
| 4 | Freight line | no tabs, the day bar holds the view buttons alone. The Leave box has today's list: as often as possible, every 10 min to 2 h, at times I set. The right column stays empty |
| 5 | Typed times | the time tools in the right column, no grounds and no pencils on the board |
| 6 | Two periods in use, or one | all three names and fields stay. The one with no hours shows "no hours" where its vehicles stand |
| 7 | "max" | "max" in the field and the vehicles it takes, which is all of the line's or the most its round allows |
| 8 | A period takes more than the line has | its count is orange, as is "needs 10" |
| 9 | Nobody set anything | no pencil |
| 10 | Frequency set by hand | a white pencil after the period's name |
| 11 | Another company's line, or no right to edit | fields and box greyed, tabs and views still turn |
| 12 | Line with no vehicle | the half window: title, day bar, top, pager, board, strip, route row with the vehicles' part alone, stops, messages |
| 13 | Rail line, with a name and no number | the sign has the letters, the title the name |
| 14 | A long way in the title | cut at its end, the sign never is |
| 15 | Company colour grey or white | grounds in three brightnesses of grey |
| 16 | Right-to-left text | every row mirrored, the hours left to right as on the graphs |

Frequency field:

| # | Input | What happens |
|---|---|---|
| 17 | Click without a move | a text field opens on it, "max", "0" or nothing typed. Enter on the number as it is sets it by hand |
| 18 | Typed "20", Enter | 20 minutes, set by hand |
| 19 | Typed "max" or 0 | every bus out |
| 20 | Emptied, Enter | back to riders, the pencil goes |
| 21 | Typed 3, or letters | the error text of the time fields, nothing changes. 3 is under 5 |
| 22 | Drag up or down | steps through max, 5, 6, 10, 12, 15, 20, 30, 40, 60, 90, 120. The field shows the value, the command goes out once on release |
| 23 | Wheel over it | one step a notch, one command after the wheel rests, or at once when the tab changes or the window closes |
| 24 | A value off the list, such as 25 | shown, the next step goes to the neighbour on the list |
| 25 | The opening and closing fields | the same control in steps of 30 minutes. Emptied changes nothing |

Hours on the board:

| # | Input | What happens |
|---|---|---|
| 26 | Click on an hour's ground | the next period: peak, off-peak, low traffic, peak. Set by hand |
| 27 | Drag over hours | the first one's next period for all of them, painted while the button is down, one command on release |
| 28 | Drag back | hours left again get their old ground |
| 29 | Click on a departure | picks it, as today (case 14 of the board). The hour keeps its period |
| 30 | Ctrl+click on an hour | back to riders |
| 31 | An hour outside the opening hours, in the first or last hour on show | paints as any other |
| 32 | Typed times | a click on the ground picks the end, as today |
| 33 | Timetable view | an hour is a row, its ground keeps the lighter and darker rows, a click on free room paints |
| 34 | Escape or a right click while dragging, the pointer anywhere on the screen | nothing changes |
| 35 | The line or the window goes while dragging | the drag is forgotten |

Messages:

| # | State | Shows |
|---|---|---|
| 36 | All well | one row, "All departures covered, 1,240 riders yesterday" |
| 37 | Four or more | three and the scrollbar. The order is as today, the newest change first |
| 38 | An edit not running yet | "Timetable changes run from tomorrow", or "from Saturday" on the Weekend tab. With every day of its kind in the week ahead a festival, "from the next weekend without a festival" |
| 39 | A problem of another day kind than the tab's | its row names the day, "Weekend: ...", and its button goes to that plan |
| 40 | A text longer than its row | cut before its button, whole in the tooltip |
| 41 | Runs past the hours the line has drivers for | "No drivers after 01:30" with the day when it is another tab's, and those departures orange |
| 42 | A shift misses its ride on weekdays and at the weekend | a row for each, and each button sets the hours of its own plan |

Left out: copying one tab's plan to another, which nobody asked for. Painting across two pages in one drag.

### Parts

1. Title: `LineCaption`, drawn by both windows over the plain caption, with the pencil and the sign as widgets of their
   own.
2. Panel (`LineTimetablePanel`): day bar, top, pager and board, and the tab shown.
3. Field (`LineScrub`, new file `peep_line_field.cpp`): one control for minutes, with a list of steps, a text reader and
   writer, and what an empty text means. The three frequencies, the opening and the closing use it.
4. Grounds (`peep_line_day.cpp`): the three colours of a company and the fill behind hours, used by the board and the
   periods' names.
5. Painter (`peep_line_day.cpp`): the hour under the pointer, the hours of a drag, their period while it lasts.
6. Route row (`peep_line_stops_gui.cpp` for the whole window, the half window's own): takes the vehicles' part from the
   panel.
7. Messages (`LineMessages`, new file `peep_line_messages.cpp`): the rows, their scrollbar and fix buttons.

### Joins

| Join | Owner | Why both sides agree |
|---|---|---|
| The ground behind an hour and the colour of a period's name | Grounds | one function from company and period |
| Ground, stripe and text | Grounds | the stripe is a fixed step brighter or darker than any ground. White text passes 4.5 to 1 on all of them, worked out per company |
| Click on an hour or a departure | the board's marks | a mark is asked first, the hour gets only a miss, in draw, click and tooltip |
| Hour columns and their grounds | `LineBoard::MinuteX` | both read it, so the visible edge is the edge of the hour |
| Painted hours and the plan | Painter | shows its own hours only until the release. The command carries a list of hours, so a change by the friend in between loses nothing else |
| Field's value while dragged and the line's | Field | as above, one command on release |
| A period's vehicles and needs N | generator | both laid by it. N covers the day that takes the most, which its tooltip says |
| Tab and everything it heads | Panel | one value, read by every part on each rebuild |
| Periods and time tools | the right column | one fixed size for both, so a change of the Leave box moves nothing |
| Vehicles' part in both windows | Panel | the same widgets, placed by each window's route row |
| Messages and the window's bottom | Messages | fixed at three rows, the corner to resize belongs to its scrollbar |
| Width of the window | the wider of top, route row and tools | the messages no longer set it, since they have the whole width |

### Data

| Part | States | Values | Source |
|---|---|---|---|
| Hour's ground | 3, or none | `LinePeriod`, or typed times | plan, or painter |
| Pencil | by hand or not | a bit an hour, a bit a frequency | plan |
| Field | value, max, dragged, typed, greyed | minutes, drag value, open query, right to edit | plan, field |
| A period's vehicles | count, short, no hours | number, the line's count, hours of the period | generator |
| Tab | 3, or none for freight | `LineDays` | panel, not saved |
| Message | text, icon, severe, fix, day kind | `LineProblem` with a day kind | `BuildLineStatus` |

### Height at 175%

Title 21, day bar 25, top 50, pager 34, board 190, strip 10, route row 27, rows 166, tools 25, messages 71: 619.

### Invariants

- No click on a tab, view, period, hour, field, page or row moves or resizes anything. Check: widget boxes in the console
  print before and after every one.
- Every hour of the day shows one ground, and its departures stand on it. Check: print of hours against the plan.
- A drag sends one command. Check: command log of a scripted drag.
- White text on every ground of the 16 company colours is 4.5 to 1 or better, and the three grounds differ by eye. Check:
  a sheet of the 16.
- The running game matches the picked picture. Check: the same line, the same size, side by side.
- A line window open costs no more per frame than before. Check: frame rate window on the San Juan save.

### Skeleton

1. The whole window in plain controls: title, day bar, top, strip, route row, messages, on the plans that step 2 of
   [line-periods.md](../design/line-periods.md) made. One picture per kind of line beside the picked one.
2. Grounds, painter and fields. Every input row run from a script.
3. Messages by day kind, tooltips, the line list without its moon, the orders window's height.

## Decided while planning

- Right click on an hour does nothing, as anywhere else in the game.
- The tab on show is not remembered. The window opens on today's.
- The fit of hours to a shift (Set hours) changes the plan its row names. A shift missed in two plans has two rows.
